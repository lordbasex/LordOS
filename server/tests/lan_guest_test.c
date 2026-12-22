/* lan_guest_test.c — lord-lan's "As guest" against a fake Windows server that refuses anonymous sessions and lets its
 * Guest account in (GitHub #390): LQ_SMB_GUEST tries the Guest account with an empty password after the refused
 * anonymous session and lists the shares; LQ_SMB (a pass over the network) stops at the refusal. The server's side is
 * this program, over a socket pair handed to the real helper as the connected socket. Run from server/. */
#include "../src/doc/wire.h"
#include "../src/lan/lanparse.h"
#include "../src/lan/lanproto.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

static int pass, failc;
#define CHECK(c) do { if (c) pass++; else { failc++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static void p16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void p32(uint8_t *p, uint32_t v) { p16(p, v); p16(p + 2, v >> 16); }
static void p64(uint8_t *p, uint64_t v) { p32(p, (uint32_t)v); p32(p + 4, (uint32_t)(v >> 32)); }
static uint32_t g16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }

static int rd(int fd, uint8_t *b, size_t n) {
    for (size_t o = 0; o < n;) { ssize_t r = read(fd, b + o, n - o); if (r <= 0) return -1; o += (size_t)r; }
    return 0;
}
/* one request: its SMB2 header and body in b, its length, or 0 when the helper closed the connection */
static size_t req(int fd, uint8_t *b, size_t cap) {
    uint8_t h[4];
    if (rd(fd, h, 4)) return 0;
    size_t l = (size_t)h[1] << 16 | (size_t)h[2] << 8 | h[3];
    if (l < SMB_HDR || l > cap || rd(fd, b, l)) return 0;
    return l;
}
static void send_msg(int fd, uint8_t *b, size_t n) {
    uint8_t h[4] = { 0, (uint8_t)(n >> 16), (uint8_t)(n >> 8), (uint8_t)n };
    if (write(fd, h, 4) != 4 || write(fd, b, n) != (ssize_t)n) _exit(3);
}
static size_t head(uint8_t *b, uint16_t cmd, uint32_t status, uint32_t tree, uint64_t sid) {
    memset(b, 0, SMB_HDR);
    memcpy(b, "\xfeSMB", 4);
    p16(b + 4, SMB_HDR);
    p32(b + 8, status);
    p16(b + 12, cmd);
    p32(b + 16, 1);                                 /* a response */
    p32(b + 36, tree);
    p64(b + 40, sid);
    return SMB_HDR;
}
static size_t challenge(uint8_t *b) {
    memset(b, 0, 48);
    memcpy(b, "NTLMSSP", 8);
    p32(b + 8, 2);
    p32(b + 20, 0xe2898215u);
    memcpy(b + 24, "\1\2\3\4\5\6\7\x08", 8);
    uint8_t *ti = b + 48;
    size_t o = 0;
    p16(ti, 2); p16(ti + 2, 8); memcpy(ti + 4, "W\0O\0R\0K\0", 8); o += 12;
    p16(ti + o, 1); p16(ti + o + 2, 6); memcpy(ti + o + 4, "P\0I\0E\0", 6); o += 10;
    p16(ti + o, 0); p16(ti + o + 2, 0); o += 4;
    p16(b + 40, (uint32_t)o); p16(b + 42, (uint32_t)o); p32(b + 44, 48);
    return 48 + o;
}
static size_t ndr_s(uint8_t *o, const char *s) {
    size_t l = strlen(s) + 1, t = 12;
    p32(o, (uint32_t)l); p32(o + 4, 0); p32(o + 8, (uint32_t)l);
    for (size_t i = 0; i < l; i++) { o[t++] = (uint8_t)s[i]; o[t++] = 0; }
    while (t & 3) o[t++] = 0;
    return t;
}
static size_t share_reply(uint8_t *b) {
    static const struct { const char *n, *c; uint32_t t; } e[] = { { "Public", "Open to all", 0 }, { "IPC$", "IPC", 0x80000003u }, { "Datos", "", 0 } };
    memset(b, 0, 24);
    b[0] = 5; b[2] = 2;
    size_t o = 24;
    p32(b + o, 1); p32(b + o + 4, 1); p32(b + o + 8, 0x20000); p32(b + o + 12, 3); p32(b + o + 16, 0x20004); p32(b + o + 20, 3);
    o += 24;
    for (int i = 0; i < 3; i++) { p32(b + o, 0x20008 + (uint32_t)i); p32(b + o + 4, e[i].t); p32(b + o + 8, 0x30000 + (uint32_t)i); o += 12; }
    for (int i = 0; i < 3; i++) { o += ndr_s(b + o, e[i].n); o += ndr_s(b + o, e[i].c); }
    p32(b + o, 3); p32(b + o + 4, 0); p32(b + o + 8, 0);
    return o + 12;
}

/* The fake server: what it was asked, in order, as letters: N negotiate, n NTLM negotiate, a anonymous sign-in,
 * g the Guest account's sign-in, T tree connect, C create, B bind, E share enumeration, ? anything else. */
static void server(int fd, char *seen, size_t cap) {
    static uint8_t in[16384], out[8192];
    size_t k = 0, l;
    uint64_t next_sid = 0x11;
    while (k + 1 < cap && (l = req(fd, in, sizeof in))) {
        uint16_t cmd = (uint16_t)g16(in + 12);
        const uint8_t *body = in + SMB_HDR;
        uint64_t sid = (uint64_t)g16(in + 40) | (uint64_t)g16(in + 42) << 16;
        size_t n;
        char c = '?';
        if (cmd == 0) {
            c = 'N';
            n = head(out, 0, 0, 0, 0);
            memset(out + n, 0, 65); p16(out + n, 65); p16(out + n + 2, 1); p16(out + n + 4, 0x0302); n += 65;
        } else if (cmd == 1) {
            size_t bo = g16(body + 12), bl = g16(body + 14);
            const uint8_t *blob = bo >= SMB_HDR && bo - SMB_HDR + bl <= l - SMB_HDR ? in + bo : NULL;
            uint32_t type = blob && bl >= 12 ? (uint32_t)blob[8] : 0;
            if (type == 1) {                         /* NEGOTIATE: a challenge on a new session */
                c = 'n';
                n = head(out, 1, SMB_STATUS_MORE, 0, next_sid);
                memset(out + n, 0, 8); p16(out + n, 9); p16(out + n + 4, SMB_HDR + 8);
                size_t cl = challenge(out + n + 8);
                p16(out + n + 6, (uint32_t)cl); n += 8 + cl;
                next_sid += 0x11;
            } else {
                /* AUTHENTICATE: the user name's field (offset 36) is empty for the anonymous session */
                size_t ul = bl >= 44 ? g16(blob + 36) : 0, uo = bl >= 44 ? g16(blob + 40) | g16(blob + 42) << 16 : 0;
                int guest = ul == 10 && uo + ul <= bl && !memcmp(blob + uo, "G\0u\0e\0s\0t\0", 10);
                c = guest ? 'g' : ul == 0 ? 'a' : '?';
                n = head(out, 1, guest ? 0 : 0xc000006du, 0, sid);   /* STATUS_LOGON_FAILURE to anything but the Guest */
                memset(out + n, 0, 8); p16(out + n, 9); p16(out + n + 2, guest ? 1 : 0); n += 8;
            }
        } else if (cmd == 3) {
            c = 'T';
            n = head(out, 3, 0, 5, sid);
            memset(out + n, 0, 16); p16(out + n, 16); n += 16;
        } else if (cmd == 5) {
            c = 'C';
            n = head(out, 5, 0, 5, sid);
            memset(out + n, 0, 88); p16(out + n, 89); memset(out + n + 64, 0x42, 16); n += 88;
        } else if (cmd == 11) {
            n = head(out, 11, 0, 5, sid);
            memset(out + n, 0, 48); p16(out + n, 49); p32(out + n + 32, SMB_HDR + 48);
            uint8_t *o = out + n + 48;
            size_t ol;
            if (k && seen[k - 1] == 'C') {
                c = 'B';
                memset(o, 0, 60); o[0] = 5; o[2] = 12; p16(o + 24, 4); memcpy(o + 26, "135", 4); o[32] = 1; ol = 60;
            } else { c = 'E'; ol = share_reply(o); }
            p32(out + n + 36, (uint32_t)ol);
            n += 48 + ol;
        } else n = head(out, cmd, 0xc0000022u, 0, sid);
        seen[k++] = c;
        send_msg(fd, out, n);
    }
    seen[k] = 0;
}

/* one request to a fresh lord-lan; what it answered (op and JSON) and what the server was asked */
static int ask(uint16_t op, char *json, size_t jn, char *seen, size_t sn) {
    int sv[2], net[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET, 0, sv) || socketpair(AF_UNIX, SOCK_STREAM, 0, net)) return -1;
    pid_t h = fork();
    if (!h) { close(sv[0]); close(net[0]); close(net[1]); dup2(sv[1], 3); execl("build/lord-lan", "lord-lan", (char *)NULL); _exit(9); }
    close(sv[1]);
    pid_t s = fork();
    if (!s) { close(sv[0]); close(net[1]); char buf[64]; server(net[0], buf, sizeof buf); FILE *f = fopen("build/lan-guest-seen", "w"); if (f) { fputs(buf, f); fclose(f); } _exit(0); }
    close(net[0]);
    doc_send(sv[0], op, 1, "10.1.2.3", 8, &net[1], 1);
    close(net[1]);
    DocMsg m;
    int op_back = -1;
    json[0] = 0;
    if (!doc_recv(sv[0], &m)) { op_back = m.h.op; snprintf(json, jn, "%.*s", (int)m.len, m.json ? m.json : ""); doc_msg_free(&m); }
    doc_send(sv[0], LQ_END, 0, "{}", 2, NULL, 0);
    close(sv[0]);
    waitpid(h, NULL, 0);
    waitpid(s, NULL, 0);
    seen[0] = 0;
    FILE *f = fopen("build/lan-guest-seen", "r");
    if (f) { if (!fgets(seen, (int)sn, f)) seen[0] = 0; fclose(f); }
    unlink("build/lan-guest-seen");
    return op_back;
}

int main(void) {
    signal(SIGPIPE, SIG_IGN);
    char json[4096], seen[64];
    /* "As guest": the anonymous session refused, then the Guest account, then the list */
    int op = ask(LQ_SMB_GUEST, json, sizeof json, seen, sizeof seen);
    printf("  guest: %s  [%s]\n", json, seen);
    CHECK(op == LR_SMB);
    CHECK(!strcmp(seen, "NnangTCBE"));
    CHECK(strstr(json, "\"session\":\"guest\"") && strstr(json, "\"listed\":1"));
    CHECK(strstr(json, "\"Public\"") && strstr(json, "\"Datos\"") && !strstr(json, "IPC$"));
    CHECK(strstr(json, "\"name\":\"PIE\""));
    /* a pass over the network never signs in as anyone: it stops at the refused anonymous session */
    op = ask(LQ_SMB, json, sizeof json, seen, sizeof seen);
    printf("  pass:  %s  [%s]\n", json, seen);
    CHECK(op == LR_SMB);
    CHECK(!strcmp(seen, "Nna"));
    CHECK(strstr(json, "\"session\":\"refused\"") && strstr(json, "\"listed\":0"));
    printf("lan-guest-test: %d passed, %d failed\n", pass, failc);
    return failc ? 1 : 0;
}
