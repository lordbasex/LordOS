/* otpfull_vm.c — a .kdbx that a phone made with a password and a YubiKey, opened with everything real but the key: lord-vault's own program in its sandbox, lord-server's
 * client and decisions (vclient.c, vplace.c, brokerotp.c), lord-sessiond's lending (monitor.c) and the kernel's hidraw, in the machine of tests/otplend_vm.sh. The key is
 * tests/otpsoft.h's, behind /dev/uhid. Passwords is a channel here; whether it is in front, and its permission, are the test's.
 * Two processes: root's, with the keys and the lending, and the person's, with the rest. */
#define OTP_FULL
#include "otplend_vm.c"

#include "vault/vclient.h"
#include "vault/vplace.h"
#include "vault/vlist.h"
#include "vault/vwire.h"
#include "vault/kdbx.h"
#include "vault/kdbxw.h"
#include "vault/smem.h"
#include "sec/broker_int.h"
#include "sec/brokerotp.h"
#include "sec/brokervaults.h"
#include "sec/restrict.h"
#include "fsops.h"

#include <signal.h>

/* ---- what brokerotp.c needs of the broker ---- */
typedef struct { Dev fido, key; volatile int lent, out; } Both;
static Both *B;                                             /* seen by the two processes */
static int here = 1, perm_ = PERM_ALLOW, lends;
const char *brokersrv_conn_app(int c) { return c == 0 ? "passwords" : NULL; }
int brokersrv_conn_system(int c) { return c == 0; }
int brokersrv_conn_vault(int c) { return c == 0; }
int brokersrv_conn_pid(int c) { (void)c; return 4242; }
int brokervaults_has(int c, unsigned no, unsigned *t) { (void)c; (void)t; return no > 0; }
int restrict_blocks_pkg(const char *id, uint32_t f) { (void)id; (void)f; return 0; }
PermState perm_get(const char *id, Perm p) { (void)id; (void)p; return (PermState)perm_; }
int brokersrv_ask_perm(int c, Perm p, void (*fn)(int)) { (void)c; (void)p; fn(1); return 0; }
static int front_(int pid) { return pid == 4242; }
static int person_(void) { return here; }
static int present_(void) { char n[16]; return otpdev_find(n, 0) >= 0; }
static int lend_(unsigned seq, int on) { unsigned m[2] = { seq, (unsigned)on }; lends += on; return send(session, m, sizeof m, 0) == sizeof m ? 0 : -1; }
static double now_(void) { return rd_now() * 1000; }
static const BrokerOtpHost host_ = { front_, person_, present_, lend_, vc_otp_key, now_ };

/* ---- Passwords' side: it asks and waits; the loop goes on meanwhile ---- */
static char last[1 << 18], home[200];
static uint32_t ids;
static int touches;
static const char *P(const char *r) { static char b[4][400]; static int i; i = (i + 1) % 4; snprintf(b[i], sizeof b[i], "%s/%s", home, r); return b[i]; }
static const char *ask(int fd, const char *json) {
    static const VwAlloc al = { malloc, realloc, free };
    uint32_t id = ++ids;
    snprintf(last, sizeof last, "{\"error\":\"never\"}");
    if (vw_send(fd, VW_REQ, id, json, strlen(json), NULL, 0)) return last;
    for (double end = rd_now() + 60; rd_now() < end;) {
        struct pollfd p[3] = { { fd, POLLIN, 0 }, { brokerotp_pollfd(), POLLIN, 0 }, { session, POLLIN, 0 } };
        poll(p, 3, 100);
        brokerotp_tick();
        if (p[2].revents & POLLIN) { unsigned n; int why, k = receive(&n, &why); brokerotp_lent(n, k, why); }
        if (!(p[0].revents & (POLLIN | POLLHUP))) continue;
        VMsg m;
        if (vw_recv(fd, &m, &al)) return last;
        int mine = m.kind == VW_REP && m.id == id;
        if (m.kind == VW_EVT && m.json && !strcmp(m.json, "{\"ev\":\"touch\"}")) touches++;
        if (m.kind == VW_EVT && m.json && strstr(m.json, "otp-")) check(0, "Passwords hears nothing of this");
        if (mine) snprintf(last, sizeof last, "%.*s", (int)m.len, m.json ? m.json : "");
        vw_msg_free(&m, &al);
        if (mine) break;
    }
    /* what lord-vault says when it has done */
    for (int i = 0; i < 50 && B->lent; i++) { usleep(20000); brokerotp_tick(); }
    return last;
}
static const char *askf(int fd, const char *f, ...) { char b[1000]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a); return ask(fd, b); }
static int ok_(const char *r) { return !strncmp(r, "{\"ok\":true", 10); }
static int err_(const char *r, const char *c) { char b[80]; snprintf(b, sizeof b, "\"error\":\"%s\"", c); return strstr(r, b) != NULL; }

#define SECRET "twenty bytes, secret"
/* as the phone does: a salt of its own, and the answer to it */
static void phone(const char *path, const char *title) {
    KdbxDoc d;
    uint8_t c[32] = { 1 }, *b, a[20];
    size_t n;
    char e[64] = "";
    kdbxw_new(&d, "Phone", 1);
    d.kdf = (KdbxKdf){ KDBX_KDF_AES, 5000, 0, 1 };
    kdbxw_str_set(kdbxw_entry_add(kdbxw_top(&d), NULL, 5), "Title", title, 0);
    if (kdbxw_write(&d, c, &b, &n, e, sizeof e)) printf("%s\n", e);
    d.kept = sm_alloc(sizeof *d.kept);
    memcpy(d.kept->salt, kdbx_challenge(b, n), 32);
    sm_free(b);
    otpsoft_answer(SOFT_HMAC_LT64, (const uint8_t *)SECRET, d.kept->salt, a);
    kdbx_composite_key("pw", NULL, 0, a, c, e, sizeof e);
    memcpy(d.kept->comp, c, 32);
    d.kept->kdf = d.kdf;
    kdbx_aes_kdf(c, d.kept->salt, 5000, d.kept->tk);
    if (kdbxw_write(&d, c, &b, &n, e, sizeof e)) printf("%s\n", e);
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (write(fd, b, n) != (ssize_t)n) printf("write\n");
    close(fd);
    sm_free(b);
    kdbxw_free(&d);
}

/* root's half: until the person's ends */
static void root_half(pid_t child) {
    for (int st, out = 0;;) {
        struct pollfd p = { conn, POLLIN, 0 };
        unsigned m[2];
        poll(&p, 1, 50);
        if (p.revents & POLLIN && recv(conn, m, sizeof m, MSG_WAITALL) == sizeof m) sd_mon_otp(m[0], (int)m[1]);
        sd_mon_otp_tick();
        B->lent = otp_fd >= 0;
        if (B->out && !out) { plug_out(&B->key); out = 1; B->out = 2; }
        if (waitpid(child, &st, WNOHANG) == child) { if (!WIFEXITED(st) || WEXITSTATUS(st)) check(0, "the person's half ended well"); return; }
    }
}

static void person_half(void) {
    if (setgid(1000) || setuid(1000)) exit(3);
    signal(SIGPIPE, SIG_IGN);
    snprintf(home, sizeof home, "/home/t");
    setenv("HOME", home, 1);
    setenv("XDG_RUNTIME_DIR", "/nonexistent", 1);
    mkdir(P("Work"), 0700);
    vplace_test_fs = "ext4";
    fsops_init(home, "tester");
    brokerotp_init(&host_);
    vc_set_otp_hook(brokerotp_event);
    vc_person(1);
    check(vc_available(), "lord-vault is there");
    for (int turn = 0; turn < 2; turn++) {                   /* the principal vault, and another one, whose process is its own */
        const char *why = NULL, *f = turn ? "Work/two.kdbx" : "Work/one.kdbx";
        char j[9000];
        unsigned tag = 0;
        printf("-- %s\n", turn ? "another vault" : "the principal");
        phone(P(f), "from the phone");
        int no = turn ? vplace_new("Trabajo", vlist_color_for(1), "briefcase") : 0;
        int fd = no < 0 ? -1 : vc_attach_app_of((unsigned)no, &tag);
        check(fd >= 0, "its channel");
        vc_person(0); vc_person(1);
        unsigned to = vplace_candidate(P(f), 1, &why, j, sizeof j);
        check(to && ok_(askf(fd, "{\"op\":\"prepare\",\"what\":\"open\",\"to\":%u,\"leave\":true}", to)), "chosen");
        lends = 0;
        check(err_(ask(fd, "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"another\"}"), "bad-key") && lends == 1, "another password");
        touches = 0;
        check(ok_(ask(fd, "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"pw\"}")) && lends == 2, "the password, and a touch");
        check(touches == 1, "Passwords is told to say it");
        if (!ok_(last)) printf("  %s\n", last);
        check(strstr(ask(fd, "{\"op\":\"list\"}"), "from the phone") != NULL, "it is open");
        check(ok_(ask(fd, "{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"from here\",\"f\":[]}}")) && lends == 2, "and saved, without the key");
        check(!B->lent, "nothing is lent any more");
        ask(fd, "{\"op\":\"lock\"}");
        check(err_(ask(fd, "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"another\"}"), "bad-key") && lends == 3, "locked: another password");
        here = 0;
        check(err_(ask(fd, "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"pw\"}"), "not-here") && lends == 3, "nobody is here: nothing is lent");
        here = 1;
        perm_ = PERM_DENY;
        check(err_(ask(fd, "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"pw\"}"), "fido-denied") && lends == 3, "denied: nothing is lent");
        perm_ = PERM_ASK;
        check(ok_(ask(fd, "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"pw\"}")) && lends == 4 && strstr(ask(fd, "{\"op\":\"list\"}"), "from here"), "with the prompt: open, with what was saved");
        perm_ = PERM_ALLOW;
        ask(fd, "{\"op\":\"lock\"}");
        if (turn) {
            for (B->out = 1; B->out == 1;) usleep(20000);
            check(err_(ask(fd, "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"pw\"}"), "no-device") && lends == 4, "without the key: it is what is missing");
        }
        close(fd);
        if (no > 0) vc_app_left((unsigned)no, tag);
        check(!B->key.k.extra && !B->key.k.cmds[0], "nothing odd was sent");
        int cmds = 0;
        for (int i = 0; i < 256; i++) if (i != 0x38 && i != 0x30) cmds += B->key.k.cmds[i];
        check(!cmds && !B->fido.reports, "no other command, and nothing to its FIDO interface");
    }
}

int main(void) {
    machine();
    chmod("/init", 0755);
    mkdir("/tmp", 01777); mkdir("/run", 0755); mkdir("/home", 0755); mkdir("/home/t", 0700);
    if (chown("/home/t", 1000, 1000)) return 2;
    B = mmap(NULL, sizeof *B, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    int *n = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0), sp[2];
    socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sp);
    fflush(stdout);
    pid_t c = fork();
    if (!c) { close(sp[0]); session = sp[1]; while (!B->key.fd) usleep(20000); usleep(400000); person_half(); n[0] = fails; n[1] = total; _exit(0); }
    close(sp[1]);
    conn = sp[0];
    drm = open("/dev/null", O_RDWR | O_CLOEXEC);
    plug_in(&B->fido, 0x0407, FIDO, sizeof FIDO, 0);
    B->key.k.kind[0] = SOFT_OTHER;
    B->key.k.kind[1] = SOFT_HMAC_LT64;
    B->key.k.touch[1] = 1;
    B->key.k.touch_ms = 500;
    memcpy(B->key.k.secret[1], SECRET, 20);
    plug_in(&B->key, 0x0407, KB, sizeof KB, 1);
    root_half(c);
    fails += n[0];
    total += n[1];
    check(n[1] > 20, "all of it was seen");
    machine_ends("otpfull-vm");
}
