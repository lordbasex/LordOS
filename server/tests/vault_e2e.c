/* vault_e2e.c — lord-vault end to end, through the same client lord-server uses
 * (src/vault/vclient.c): create, unlock, wrong password, entries, search, report, TOTP,
 * QR, generator, import/export, attachments, slots (key file, recovery), keyring,
 * auto-lock, and that the process memory is protected (VmFlags "dd" = MADV_DONTDUMP,
 * "lo" = mlock; Dumpable 0). Uses a temporary HOME; does not touch the D-Bus bus.
 * Run with `make build/vault-e2e && build/vault-e2e` (needs build/lord-vault next to it). */
#include "test_home.h"
#include "vault/vclient.h"
#include "vault/vjson.h"
#include "vault/vwire.h"
#include "vault/smem.h"
#include "secret/secuse_app.h"
#include "secret/secvault.h"

#include "vault/vplace.h"
#include "fsops.h"
#include <signal.h>
#include <dirent.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static int fails, total;
static void check(int ok, const char *what) { total++; if (!ok) { fails++; printf("FAIL: %s\n", what); } }
static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }

static char last[1 << 22];        /* last reply */
static int events_locked;

/* sends and waits for the reply (JSON text in `last`) */
static const char *req(const char *json, int *fds, int nfds) {
    int id = vc_request(json, strlen(json), fds, nfds);
    if (id < 0) { snprintf(last, sizeof last, "{\"error\":\"send\"}"); return last; }
    double t0 = now_ms();
    while (now_ms() - t0 < 60000) {
        char *s = vc_poll();
        if (!s) { usleep(2000); continue; }
        Vj j;
        int found = 0;
        if (!vj_parse(&j, s, strlen(s))) {
            for (int i = 0, k = 1; i < j.t[0].count; i++, k = j.t[k].next) {
                int rid = (int)vj_getn(&j, k, "id", -1);
                int d = vj_get(&j, k, "data");
                if (vj_streq(&j, vj_get(&j, k, "kind"), "evt")) {
                    if (d >= 0 && strstr(j.s + j.t[d].start, "\"locked\"") && strstr(j.s + j.t[d].start, "\"locked\"") < j.s + j.t[d].end) events_locked++;
                    continue;
                }
                if (rid == id && d >= 0) {
                    size_t n = j.t[d].end - j.t[d].start;
                    if (n >= sizeof last) n = sizeof last - 1;
                    memcpy(last, j.s + j.t[d].start, n);
                    last[n] = 0;
                    found = 1;
                }
            }
            vj_free(&j);
        }
        vc_poll_free(s);
        if (found) return last;
    }
    snprintf(last, sizeof last, "{\"error\":\"timeout\"}");
    return last;
}

/* secret/secvault.c: what lord-server reads from lord-vault for a field or a native, kept here to look at */
static char sv_got[256];
static int sv_uses;
static void sv_use(const char *text, size_t bytes, void *ctx) { (void)ctx; sv_uses++; snprintf(sv_got, sizeof sv_got, "%.*s", (int)bytes, text); }
static int sv_result = -99, sv_result2 = -99;
static void sv_done(int r, const char *text, size_t bytes, void *ctx) { sv_result = r; if (r == SECVAULT_OK) sv_use(text, bytes, ctx); }
static void sv_done2(int r, const char *text, size_t bytes, void *ctx) { (void)text; (void)bytes; (void)ctx; sv_result2 = r; }
/* a save, whose answer comes later, as to the main loop */
static int sv_save(const char *en, const char *pw) {
    int asked = secvault_entry_save(en, strlen(en), pw, strlen(pw), sv_done, NULL);
    if (asked) return asked;
    sv_result = -99;
    for (double t0 = now_ms(); sv_result == -99 && now_ms() - t0 < 90000; usleep(2000)) {
        uint32_t id; size_t n; char *x;
        while ((x = vc_take_private(&id, &n))) { secvault_reply(id, x, n); free(x); }
    }
    return sv_result;
}
static void sv_drain(void) {                         /* a write's answer reaches nobody: taken off the private queue */
    double t0 = now_ms();
    while (vc_private_pending() && now_ms() - t0 < 5000) { uint32_t id; size_t n; char *x = vc_take_private(&id, &n); if (x) free(x); else usleep(2000); }
}

/* the same on the channel of the Passwords app, the only one that may choose or change how a .kdbx opens */
static int achan = -1;
static const char *areq(const char *json, int *fds, int nfds) {
    static uint32_t id;
    static const VwAlloc al = { malloc, realloc, free };
    VMsg m;
    snprintf(last, sizeof last, "{\"error\":\"send\"}");
    int r = achan < 0 || vw_send(achan, VW_REQ, ++id, json, strlen(json), fds, nfds);
    for (int i = 0; i < nfds; i++) if (fds[i] >= 0) close(fds[i]);
    while (!r && !(r = vw_recv(achan, &m, &al))) {
        int mine = m.kind == VW_REP && m.id == id;
        if (mine) snprintf(last, sizeof last, "%.*s", (int)m.len, m.json ? m.json : "");
        vw_msg_free(&m, &al);
        if (mine) break;
    }
    return last;
}

static int ok(const char *r) { return strstr(r, "\"ok\":true") != NULL; }
static int err(const char *r, const char *code) { char b[80]; snprintf(b, sizeof b, "\"error\":\"%s\"", code); return strstr(r, b) != NULL; }

static void jstr(const char *r, const char *key, char *out, size_t n) {
    out[0] = 0;
    Vj j;
    if (!vj_parse(&j, r, strlen(r))) { vj_getsbuf(&j, 0, key, out, n); vj_free(&j); }
}

static int openr(const char *p) { return open(p, O_RDONLY | O_CLOEXEC); }
static int openw(const char *p) { return open(p, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600); }

/* The vault is in a folder of the person's, and the socket on which lord-vault asks for it can't be made: nothing is started
 * that would say that there is no vault; the next request tries again. In a process and a home of its own (LORD_E2E_NOSOCK) */
int __real_socketpair(int d, int t, int p, int sv[2]);
static int sp_calls, sp_fail;
int __wrap_socketpair(int d, int t, int p, int sv[2]) { if (++sp_calls == sp_fail) { errno = EMFILE; return -1; } return __real_socketpair(d, t, p, sv); }
static void no_place_socket(void) {
    char *h = test_home("vault-e2e-place"), c[2048];
    int st = 1;
    fflush(stdout);
    pid_t p = h ? fork() : -1;
    if (!p) {
        setenv("HOME", h, 1);
        snprintf(c, sizeof c, "mkdir -p '%s/.local/share/lordos/vault' '%s/Elsewhere' && chmod 700 '%s/.local/share/lordos/vault' && printf 'a vault' > '%s/Elsewhere/v.kdbx' && printf 'lordos-vault-place 1\nkind kdbx\npath %s/Elsewhere/v.kdbx\n' > '%s/.local/share/lordos/vault/place' && chmod 600 '%s/.local/share/lordos/vault/place'", h, h, h, h, h, h, h);
        if (system(c)) _exit(2);
        for (sp_fail = 1; sp_fail <= 2; sp_fail++) { sp_calls = 0; if (!vc_start()) _exit(3); }       /* its own channel; the vault's place */
        sp_fail = 0;
        if (vc_start()) _exit(4);
        const char *r = req("{\"op\":\"status\"}", NULL, 0);
        if (!strstr(r, "\"main\":{\"exists\":false,\"unreadable\":true") || !strstr(r, "\"places\":true")) { printf("  %.300s\n", r); _exit(5); }
        if (!err(req("{\"op\":\"create\",\"method\":\"password\",\"password\":\"otra clave larga\"}", NULL, 0), "exists")) _exit(6);
        _exit(0);
    }
    check(p > 0 && waitpid(p, &st, 0) == p && WIFEXITED(st) && !WEXITSTATUS(st), "without the socket for the vault's place nothing starts, and then the vault that is elsewhere is seen");
    if (st) printf("  ended with %d\n", WIFEXITED(st) ? WEXITSTATUS(st) : -1);
    snprintf(c, sizeof c, "find '%s' -delete", h);
    if (system(c)) { /* left */ }
}

/* ---- two computers and one imported file ----
 * A file another program made has no identity: each computer gives it one. The other one saves it first, with its own inside, while
 * a change waits here: this one takes that identity, and brings what it kept under the one before (vkdbx.c, adopt_id and carry_own).
 * Each computer is a home, and each session a process with its own lord-server's client and its own lord-vault, in its sandbox.
 * The items and the file are made up. LORD_E2E_ADOPT=1: this part alone */
#define AD_PW "lordos-prueba"
#define AD_VDIR ".local/share/lordos/vault"
static int sh_ok(const char *fmt, ...) {
    char c[2048];
    va_list a;
    va_start(a, fmt);
    vsnprintf(c, sizeof c, fmt, a);
    va_end(a);
    return !system(c);
}
static int ad_open(const char *h, int first) {
    char w[1400], q[200];
    const char *why = NULL;
    setenv("HOME", h, 1);
    fsops_init(h, "tester");
    if (vc_start() || !ok(req("{\"op\":\"status\"}", NULL, 0)) || (achan = vc_attach_app(NULL)) < 0) return 0;
    if (first) {
        snprintf(w, sizeof w, "%s/Docs/i.kdbx", h);
        unsigned to = vplace_candidate(w, 1, &why, q, sizeof q);
        snprintf(q, sizeof q, "{\"op\":\"prepare\",\"what\":\"open\",\"to\":%u,\"leave\":true}", to);
        if (!to || !ok(areq(q, NULL, 0))) return 0;
    }
    return ok(areq("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"" AD_PW "\"}", NULL, 0));
}
static int ad_save(const char *title) { char q[200]; snprintf(q, sizeof q, "{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"%s\",\"f\":[]}}", title); return ok(areq(q, NULL, 0)); }
static int ad_both(void) { const char *r = areq("{\"op\":\"list\"}", NULL, 0); return strstr(r, "item-here") && strstr(r, "item-there"); }
/* one session of a computer; 0, or which step failed. here: this computer's home; there: the other one's file */
enum { AD_THERE = 1, AD_WAIT, AD_LIVE, AD_AGAIN, AD_READ };
static int ad_session(const char *h, int what, const char *there) {
    int st = 1;
    fflush(stdout);
    pid_t p = fork();
    if (!p) {
        alarm(120);
        if (!ad_open(h, what <= AD_LIVE)) { printf("  %.200s\n", last); fflush(stdout); _exit(2); }
        if (what == AD_THERE && !ad_save("item-there")) _exit(3);
        if (what == AD_WAIT || what == AD_LIVE) {
            if (!sh_ok("mv '%s/Docs' '%s/Docs-away'", h, h) || !ad_save("item-here") || !sh_ok("ls '%s/" AD_VDIR "'/v-*/pending*.kdbx >/dev/null 2>&1", h)) _exit(4);
        }
        if (what == AD_LIVE) {                           /* the folder is back, with the other computer's file: nobody asks for anything */
            if (!sh_ok("cp '%s' '%s/Docs-away/i.kdbx' && mv '%s/Docs-away' '%s/Docs'", there, h, h, h)) _exit(5);
            int i = 0;
            while (i < 150 && !(ad_both() && !sh_ok("ls '%s/" AD_VDIR "'/v-*/pending*.kdbx >/dev/null 2>&1", h))) { usleep(100000); i++; }
            if (i == 150) _exit(6);
        }
        if ((what == AD_AGAIN || what == AD_READ) && !ad_both()) { printf("  %.300s\n", last); fflush(stdout); _exit(7); }
        areq("{\"op\":\"lock\"}", NULL, 0);
        _exit(0);
    }
    if (p < 0 || waitpid(p, &st, 0) != p) return -1;
    usleep(200000);                                      /* its lord-vault ends with it */
    return WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
}
static void adopt_two(const char *home) {
    for (int k = 0; k < 4; k++) {
        int live = k & 1, both = k & 2, r;
        char a[600], b[600], f[700], id[40] = "", c[1400], what[200];
        const char *how = live ? "open" : "after a restart";
        snprintf(a, sizeof a, "%s/here%d", home, k);
        snprintf(b, sizeof b, "%s/there%d", home, k);
        snprintf(f, sizeof f, "%s/Docs/i.kdbx", b);
#define AD(cond, text) do { snprintf(what, sizeof what, "two computers, %s, %s: %s", how, both ? "both folders" : "one folder", text); check(cond, what); } while (0)
        int up = 1;
        for (int i = 0; i < 2; i++) up &= sh_ok("mkdir -p '%s/Docs' '%s/" AD_VDIR "' && chmod 700 '%s/" AD_VDIR "' && cp tests/import/kx4-aes-argon2d.kdbx '%s/Docs/i.kdbx' && chmod 600 '%s/Docs/i.kdbx'", i ? b : a, i ? b : a, i ? b : a, i ? b : a, i ? b : a);
        r = up ? ad_session(b, AD_THERE, NULL) : -1;
        snprintf(c, sizeof c, "ls '%s/" AD_VDIR "' | sed -n 's/^v-//p'", b);
        FILE *l = popen(c, "r");
        if (l) { if (fscanf(l, "%39s", id) != 1) id[0] = 0; pclose(l); }
        AD(!r && strlen(id) == 32, "the other one opens it and saves it");
        if (r) printf("  step %d\n", r);
        if (strlen(id) != 32) continue;
        if (both) AD(sh_ok("d='%s/" AD_VDIR "/v-%s' && mkdir -p \"$d/kept\" && chmod 700 \"$d\" \"$d/kept\" && printf 'a copy from then' > \"$d/kept/later-0000000000005-i.kdbx\"", a, id), "this one had a folder for that identity");
        r = ad_session(a, live ? AD_LIVE : AD_WAIT, f);
        if (!live) {
            AD(!r, "a change waits here");
            AD(sh_ok("cp '%s' '%s/Docs-away/i.kdbx' && mv '%s/Docs-away' '%s/Docs'", f, a, a, a), "and the other one's file arrives");
            if (r) printf("  step %d\n", r);
            r = ad_session(a, AD_AGAIN, NULL);
        }
        AD(!r, "what waited is joined to the other one's");
        if (r) { printf("  step %d\n", r); snprintf(c, sizeof c, "cd '%s/" AD_VDIR "' && find . | sort", a); if (system(c)) { /* shown */ } }
        AD(!r && !sh_ok("find '%s/" AD_VDIR "' -name 'pending*' | grep -q .", a), "nothing is left waiting");
        AD(sh_ok("test -d '%s/" AD_VDIR "/v-%s' && test -z \"$(find '%s/" AD_VDIR "' -path '*/v-*' -type f ! -path '*/v-%s/*')\"", a, id, a, id), "all that is kept is under the file's identity");
        if (both) AD(sh_ok("grep -qx 'a copy from then' '%s/" AD_VDIR "/v-%s/kept/later-0000000000005-i.kdbx'", a, id), "with what was there");
        r = ad_session(a, AD_READ, NULL);
        AD(!r, "and it opens again with both");
        r = sh_ok("cp '%s/Docs/i.kdbx' '%s'", a, f) ? ad_session(b, AD_READ, NULL) : -1;
        AD(!r, "and the other computer has both in its own");
        if (r) printf("  step %d\n", r);
#undef AD
    }
}

int main(void) {
    char home[180];                                       /* not /tmp: a .kdbx is refused in memory */
    const char *made = test_home("vault-e2e-pw-116");
    if (!made || strlen(made) >= sizeof home) return 1;
    snprintf(home, sizeof home, "%s", made);
    setenv("HOME", home, 1);
    setenv("XDG_RUNTIME_DIR", "/nonexistent", 1);
    unsetenv("DBUS_SESSION_BUS_ADDRESS");
    check(vc_available(), "lord-vault next to the binary");
    if (!getenv("LORD_E2E_ADOPT")) no_place_socket();
    adopt_two(home);
    if (getenv("LORD_E2E_ADOPT")) {
        sh_ok("rm -rf '%s'", home);
        printf("vault-e2e, two computers: %d/%d\n", total - fails, total);
        return fails ? 1 : 0;
    }
    check(vc_start() == 0, "launch lord-vault");
    const char *r;
    char p[512], rec[64];

    r = req("{\"op\":\"status\"}", NULL, 0);
    check(ok(r) && strstr(r, "\"exists\":false"), "initial state: no vault");
    double t0 = now_ms();
    r = req("{\"op\":\"create\",\"method\":\"password\",\"password\":\"Contraseña maestra 1\",\"targetMs\":600}", NULL, 0);
    double tcreate = now_ms() - t0;
    check(ok(r), "create vault with password");
    jstr(r, "recovery", rec, sizeof rec);
    check(strlen(rec) == 47, "8-group recovery key");
    printf("create: %.0f ms (%s)\n", tcreate, r);

    /* entries */
    r = req("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"Banco Ejemplo\",\"tags\":[\"finanzas\"],\"f\":[{\"k\":\"username\",\"t\":\"text\",\"v\":\"ana\"},"
            "{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"password\"},{\"k\":\"url\",\"t\":\"url\",\"v\":\"https://banco.example\"},"
            "{\"k\":\"totp\",\"t\":\"totp\",\"v\":\"otpauth://totp/Banco:ana?secret=JBSWY3DPEHPK3PXP&issuer=Banco\"}]}}", NULL, 0);
    check(ok(r), "save entry");
    char id1[40];
    jstr(r, "id", id1, sizeof id1);
    r = req("{\"op\":\"save\",\"entry\":{\"cat\":\"wifi\",\"title\":\"Casa\",\"f\":[{\"k\":\"ssid\",\"t\":\"text\",\"v\":\"MiRed\"},{\"k\":\"security\",\"t\":\"text\",\"v\":\"WPA2\"},{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"password\"}]}}", NULL, 0);
    check(ok(r), "save Wi-Fi");
    char id2[40];
    jstr(r, "id", id2, sizeof id2);
    r = req("{\"op\":\"list\"}", NULL, 0);
    check(ok(r) && strstr(r, "Banco Ejemplo") && !strstr(r, "JBSWY3DP") && !strstr(r, "\"password\""), "list without secrets");
    snprintf(p, sizeof p, "{\"op\":\"get\",\"id\":\"%s\"}", id1);
    r = req(p, NULL, 0);
    check(ok(r) && strstr(r, "\"has\":true") && !strstr(r, "JBSWY3DP"), "get without reveal");
    snprintf(p, sizeof p, "{\"op\":\"reveal\",\"id\":\"%s\",\"k\":\"password\"}", id1);
    r = req(p, NULL, 0);
    check(ok(r) && strstr(r, "\"value\":\"password\""), "reveal one field");
    r = req("{\"op\":\"search\",\"q\":\"banco finanzas\"}", NULL, 0);
    check(ok(r) && strstr(r, id1), "search");
    r = req("{\"op\":\"totp\"}", NULL, 0);
    check(ok(r) && strstr(r, "\"code\":\"") && strstr(r, "\"issuer\":\"Banco\"") && !strstr(r, "JBSWY3DP"), "TOTP codes without the secret");
    r = req("{\"op\":\"report\"}", NULL, 0);
    check(ok(r) && strstr(r, "\"common\":true") && strstr(r, "\"reused\":[[\""), "report: weak and reused");
    snprintf(p, sizeof p, "{\"op\":\"qr\",\"id\":\"%s\"}", id2);
    r = req(p, NULL, 0);
    check(ok(r) && strstr(r, "\"rows\":[\""), "Wi-Fi QR");
    r = req("{\"op\":\"generate\",\"length\":32,\"symbols\":true}", NULL, 0);
    check(ok(r) && strstr(r, "\"score\":4"), "generator");
    r = req("{\"op\":\"generate\",\"words\":5,\"sep\":\" \"}", NULL, 0);
    check(ok(r), "passphrase");

    /* attachments */
    char f[600];
    snprintf(f, sizeof f, "%s/lic.txt", home);
    FILE *fp = fopen(f, "w");
    fputs("CLAVE-DE-LICENCIA-1234", fp);
    fclose(fp);
    int fd = openr(f);
    snprintf(p, sizeof p, "{\"op\":\"att-add\",\"id\":\"%s\",\"name\":\"lic.txt\",\"mime\":\"text/plain\"}", id1);
    r = req(p, &fd, 1);
    check(ok(r) && strstr(r, "\"natt\":1"), "add attachment");
    snprintf(p, sizeof p, "{\"op\":\"get\",\"id\":\"%s\"}", id1);
    r = req(p, NULL, 0);
    char *a = strstr(r, "\"att\":[{\"id\":\"");
    char attid[40] = "";
    if (a) { memcpy(attid, a + 14, 32); attid[32] = 0; }
    snprintf(p, sizeof p, "{\"op\":\"att-text\",\"id\":\"%s\",\"att\":\"%s\"}", id1, attid);
    r = req(p, NULL, 0);
    check(ok(r) && strstr(r, "CLAVE-DE-LICENCIA-1234"), "read attachment");

    /* lock, wrong password, unlock */
    r = req("{\"op\":\"lock\"}", NULL, 0);
    check(ok(r), "lock");
    r = req("{\"op\":\"list\"}", NULL, 0);
    check(err(r, "locked"), "locked vault doesn't list");
    r = req("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"otra\"}", NULL, 0);
    check(err(r, "bad-key"), "wrong password");
    t0 = now_ms();
    r = req("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"Contraseña maestra 1\"}", NULL, 0);
    double tun = now_ms() - t0;
    check(ok(r), "unlock");
    printf("unlock with password: %.0f ms (%s)\n", tun, r);
    snprintf(p, sizeof p, "{\"op\":\"att-text\",\"id\":\"%s\",\"att\":\"%s\"}", id1, attid);
    r = req(p, NULL, 0);
    check(ok(r) && strstr(r, "CLAVE-DE-LICENCIA-1234"), "attachment after save and unlock");

    /* App channel (vc_attach_app): what the sandboxed Passwords process (lord-server --app) uses.
     * Same API on its own socket; a lock from the control channel reaches it as an event. */
    {
        unsigned tag = 0;
        int afd = vc_attach_app(&tag);
        check(afd >= 0, "app channel: attach");
        if (afd >= 0) {
            VMsg m;
            int got = 0, locked_ev = 0;
            vw_send(afd, VW_REQ, 7, "{\"op\":\"list\"}", 13, NULL, 0);
            while (!got && vw_recv(afd, &m, &vw_malloc) == 0) {
                if (m.kind == VW_REP && m.id == 7) got = ok(m.json) && strstr(m.json, "Banco Ejemplo") != NULL;
                vw_msg_free(&m, &vw_malloc);
            }
            check(got, "app channel: list over its own socket");
            r = req("{\"op\":\"lock\"}", NULL, 0);
            for (int k = 0; k < 8 && !locked_ev && vw_recv(afd, &m, &vw_malloc) == 0; k++) {
                if (m.kind == VW_EVT && strstr(m.json, "\"locked\"")) locked_ev = 1;
                vw_msg_free(&m, &vw_malloc);
            }
            check(locked_ev, "app channel: lock event");
            /* app-req (0.8.10): a request of the app's that lord-server put together from a secret field
             * (secret/secuse_app.c), sent on the control channel and handled as the app's own: the answer comes to the
             * app, on its channel, under the app's id. Synthetic passwords. */
            {
                const SuaVerb *v = sua_find("vault.unlock", "passwords");
                SuaArgs a;
                static char rq[SUA_REQ_MAX], ctl[2 * SUA_REQ_MAX + 128];
                check(tag > 0 && v && !sua_args(v, "{\"method\":\"password\"}", 21, &a), "app-req: the channel has a tag, the verb is the table's");
                const char *pws[] = { "no es esta", "a\"b\\c \",\"op\":\"lock", "Contraseña maestra 1" };
                int want_ok[] = { 0, 0, 1 };
                for (int k = 0; k < 3; k++) {
                    const char *t[SUA_FIELDS] = { pws[k] };
                    size_t b[SUA_FIELDS] = { strlen(pws[k]) };
                    int rn = sua_vault_request(v, &a, t, b, rq, sizeof rq);
                    int cn = rn > 0 ? sua_vault_ctl(ctl, sizeof ctl - 1, tag, 41u + (unsigned)k, rq, (size_t)rn) : -1;
                    if (cn > 0) ctl[cn] = 0;
                    check(cn > 0 && !vc_app_request(ctl, NULL, 0), "app-req: sent on the control channel");
                    int seen = 0, good = 0, badjson = 0;
                    while (!seen && vw_recv(afd, &m, &vw_malloc) == 0) {
                        if (m.kind == VW_REP && m.id == 41u + (unsigned)k) { seen = 1; good = ok(m.json); badjson = strstr(m.json, "bad-json") != NULL; }
                        vw_msg_free(&m, &vw_malloc);
                    }
                    check(seen && good == want_ok[k] && !badjson, k == 0 ? "app-req: a wrong password is answered to the app, under its id"
                          : k == 1 ? "app-req: a password with quotes and a backslash is one string (nothing of it is a member)" : "app-req: the right password unlocks, as the app's own request");
                }
                /* a tag that is no channel's: nothing is answered to anyone; the next request of the app's is the next answer */
                int cn = sua_vault_ctl(ctl, sizeof ctl - 1, tag + 1000, 50, "{\"op\":\"lock\"}", 13);
                if (cn > 0) ctl[cn] = 0;
                vc_app_request(ctl, NULL, 0);
                usleep(50000);
                vw_send(afd, VW_REQ, 51, "{\"op\":\"list\"}", 13, NULL, 0);
                int first = 0, listed = 0;
                while (!first && vw_recv(afd, &m, &vw_malloc) == 0) {
                    if (m.kind == VW_REP) { first = (int)m.id; listed = ok(m.json) && strstr(m.json, "Banco Ejemplo") != NULL; }
                    vw_msg_free(&m, &vw_malloc);
                }
                check(first == 51 && listed, "app-req: another tag reaches no channel (the vault stayed unlocked, nothing answered)");
                r = req("{\"op\":\"lock\"}", NULL, 0);
            }
            close(afd);
            r = req("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"Contraseña maestra 1\"}", NULL, 0);
            check(ok(r), "unlock again after the app channel closed");
        }
    }

    /* new key file (as on a USB stick) + unlock with it */
    snprintf(f, sizeof f, "%s/pendrive.key", home);
    fd = openw(f);
    r = req("{\"op\":\"slot-add\",\"method\":\"keyfile\",\"newkey\":true,\"label\":\"Pendrive\"}", &fd, 1);
    check(ok(r), "key file slot");
    struct stat st;
    check(stat(f, &st) == 0 && st.st_size == 64, "64-byte key file");
    req("{\"op\":\"lock\"}", NULL, 0);
    fd = openr(f);
    r = req("{\"op\":\"unlock\",\"method\":\"keyfile\"}", &fd, 1);
    check(ok(r), "unlock with the key file");
    req("{\"op\":\"lock\"}", NULL, 0);
    snprintf(p, sizeof p, "{\"op\":\"unlock\",\"method\":\"recovery\",\"recovery\":\"%s\"}", rec);
    r = req(p, NULL, 0);
    check(ok(r), "unlock with the recovery key");

    /* password + key file (two factors): replaces the password alone */
    snprintf(f, sizeof f, "%s/segundo.key", home);
    fd = openw(f);
    r = req("{\"op\":\"slot-add\",\"method\":\"passkey\",\"newkey\":true,\"password\":\"Dos factores 2\"}", &fd, 1);
    check(ok(r), "password + key file slot");
    req("{\"op\":\"lock\"}", NULL, 0);
    r = req("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"Contraseña maestra 1\"}", NULL, 0);
    check(!ok(r), "the password alone no longer unlocks");
    fd = openr(f);
    r = req("{\"op\":\"unlock\",\"method\":\"passkey\",\"password\":\"Dos factores 2\"}", &fd, 1);
    check(ok(r), "unlock with password + key file");

    /* import Chrome CSV and export CSV */
    snprintf(f, sizeof f, "%s/chrome.csv", home);
    fp = fopen(f, "w");
    fputs("name,url,username,password,note\nEjemplo,https://ejemplo.com/,bob,Xy7#kd92!aQ,\n\"Con, coma\",https://otro.com/,ana,\"pa\"\"ss\",nota\n", fp);
    fclose(fp);
    fd = openr(f);
    r = req("{\"op\":\"import\",\"name\":\"chrome.csv\"}", &fd, 1);
    check(ok(r) && strstr(r, "\"count\":2") && strstr(r, "chrome-csv"), "import Chrome CSV");
    snprintf(f, sizeof f, "%s/export.csv", home);
    fd = openw(f);
    r = req("{\"op\":\"export-csv\"}", &fd, 1);
    check(ok(r) && strstr(r, "\"count\":4"), "export CSV");
    snprintf(f, sizeof f, "%s/copia.lvault", home);
    fd = openw(f);
    r = req("{\"op\":\"export-vault\"}", &fd, 1);
    check(ok(r), "export .lvault copy");

    /* keyring: it doesn't exist without the session password; it is created with it */
    r = req("{\"op\":\"kr-set\",\"owner\":\"mail\",\"service\":\"imap.example.com\",\"account\":\"ana\",\"secret\":\"s\"}", NULL, 0);
    check(err(r, "no-keyring"), "no session keyring yet");
    check(secvault_keyring("settings", "wifi:Casa", "", sv_use, NULL) == SECVAULT_NOKEYRING && sv_uses == 0, "secvault: no keyring yet is said as such (the prompt can't open one)");
    vc_session_password("clave de la sesión");
    usleep(1500000);
    r = req("{\"op\":\"status\"}", NULL, 0);
    check(strstr(r, "\"login\":{\"exists\":true,\"unreadable\":false,\"unlocked\":true") != NULL, "keyring created and unlocked with the session");
    r = req("{\"op\":\"kr-set\",\"owner\":\"mail\",\"service\":\"imap.example.com\",\"account\":\"ana\",\"secret\":\"secreto-imap\"}", NULL, 0);
    check(ok(r), "kr-set");
    r = req("{\"op\":\"kr-get\",\"owner\":\"mail\",\"service\":\"imap.example.com\",\"account\":\"ana\"}", NULL, 0);
    check(ok(r) && strstr(r, "secreto-imap"), "kr-get from the same app");
    r = req("{\"op\":\"kr-get\",\"owner\":\"settings\",\"service\":\"imap.example.com\",\"account\":\"ana\"}", NULL, 0);
    check(err(r, "not-shared"), "another app can't see it");
    r = req("{\"op\":\"kr-list\",\"owner\":\"settings\"}", NULL, 0);
    check(ok(r) && !strstr(r, "imap"), "kr-list from another app is empty");
    char kid[40] = "";
    r = req("{\"op\":\"kr-list\",\"owner\":\"mail\"}", NULL, 0);
    char *ki = strstr(r, "\"id\":\"");
    if (ki) { memcpy(kid, ki + 6, 32); kid[32] = 0; }
    snprintf(p, sizeof p, "{\"op\":\"kr-share\",\"admin\":true,\"id\":\"%s\",\"app\":\"settings\"}", kid);
    r = req(p, NULL, 0);
    check(ok(r), "share with the user's permission");
    r = req("{\"op\":\"kr-get\",\"owner\":\"settings\",\"service\":\"imap.example.com\",\"account\":\"ana\"}", NULL, 0);
    check(ok(r) && strstr(r, "secreto-imap"), "now it can see it");

    /* ---- secret/secvault.c (stage 3 of docs/TEXT-INPUT-SECRET.md): lord-server's own reads and writes, with the real
     * lord-vault: the keyring items of the desktop's own apps, a Passwords entry's password, a login saved to Passwords ---- */
    {
        check(secvault_owner_ok("settings") && secvault_owner_ok("files") && secvault_owner_ok("databases") && secvault_owner_ok("player") && secvault_owner_ok("mail")
              && !secvault_owner_ok("cloud") && !secvault_owner_ok("machines") && !secvault_owner_ok("mail-oauth") && !secvault_owner_ok("app.mail") && !secvault_owner_ok("") && !secvault_owner_ok(NULL),
              "secvault: the owners are a closed list");
        /* written, then read back by its name */
        check(!secvault_keyring_set("settings", "wifi:Casa \"1\"", "", "Wi-Fi Casa", "cl\"a\\ve ñ €", 14), "secvault: a keyring item is written (kr-set, private)");
        sv_drain();
        sv_uses = 0; sv_got[0] = 0;
        check(secvault_keyring("settings", "wifi:Casa \"1\"", "", sv_use, NULL) == SECVAULT_OK && sv_uses == 1 && !strcmp(sv_got, "cl\"a\\ve ñ €"), "secvault: …and read back, the text as it was (quotes, a backslash, non-ASCII)");
        r = req("{\"op\":\"kr-list\",\"owner\":\"settings\"}", NULL, 0);
        check(ok(r) && strstr(r, "wifi:Casa") && strstr(r, "Wi-Fi Casa") && !strstr(r, "ve ñ"), "secvault: the item is the owner's, under its label; the list holds no secret");
        check(!secvault_keyring_set("files", "smb://10.0.0.2/", "ana", "NAS", "otra clave", 10), "secvault: another owner's item");
        sv_drain();
        sv_uses = 0;
        check(secvault_keyring("files", "smb://10.0.0.2/", "ana", sv_use, NULL) == SECVAULT_OK && !strcmp(sv_got, "otra clave") && secvault_keyring("files", "smb://10.0.0.2/", "beto", sv_use, NULL) == SECVAULT_NONE
              && secvault_keyring("files", "smb://10.0.0.3/", "ana", sv_use, NULL) == SECVAULT_NONE && sv_uses == 1, "secvault: by service and account; an item that is not there is none");
        check(secvault_keyring("settings", "smb://10.0.0.2/", "ana", sv_use, NULL) != SECVAULT_OK && sv_uses == 1, "secvault: one owner's item is not another's");
        /* the read that is not waited for: asked now, answered from the main loop's private answers */
        {
            sv_uses = 0; sv_got[0] = 0; sv_result = -99;
            check(!secvault_keyring_async("files", "smb://10.0.0.2/", "ana", sv_done, NULL) && sv_uses == 0 && sv_result == -99, "secvault: an asynchronous read returns at once, nothing given yet");
            check(!secvault_keyring_async("files", "smb://10.0.0.9/", "ana", sv_done2, NULL), "secvault: a second one beside it");
            double t0 = now_ms(); int mine = 0, other = 0;
            while (mine < 2 && now_ms() - t0 < 5000) {
                uint32_t id; size_t n; char *x = vc_take_private(&id, &n);
                if (!x) { usleep(2000); continue; }
                if (secvault_reply(id, x, n)) mine++; else other++;
                free(x);
            }
            check(mine == 2 && sv_result == SECVAULT_OK && sv_uses == 1 && !strcmp(sv_got, "otra clave") && sv_result2 == SECVAULT_NONE, "secvault: …each answered once: the text for the one that is there, none for the other");
            check(!secvault_reply(123456, "{\"ok\":true}", 11) && secvault_keyring_async("cloud", "x", "", sv_done, NULL) == -1 && secvault_keyring_async("files", "x", "", NULL, NULL) == -1, "secvault: an answer that is nobody's is left alone; a closed owner list here too");
        }
        /* an owner outside the list: nothing is asked of lord-vault at all */
        sv_uses = 0;
        check(secvault_keyring("mail-oauth", "mail-oauth:a1", "b1:00", sv_use, NULL) == SECVAULT_BAD && secvault_keyring("cloud", "cloud:x", "", sv_use, NULL) == SECVAULT_BAD
              && secvault_keyring("app.game", "s", "", sv_use, NULL) == SECVAULT_BAD && secvault_keyring_set("cloud", "cloud:x", "", "", "x", 1) == -1 && secvault_keyring_set("mail-oauth", "s", "", "", "x", 1) == -1 && sv_uses == 0,
              "secvault: an owner outside the closed list is refused, to read and to write");
        check(secvault_keyring("settings", "", "", sv_use, NULL) == SECVAULT_BAD && secvault_keyring_set("settings", "s", "", "", "", 0) == -1, "secvault: no service, or nothing to write: refused");
        /* a Passwords entry's password */
        sv_uses = 0; sv_got[0] = 0;
        check(secvault_entry(id1, sv_use, NULL) == SECVAULT_OK && sv_uses == 1 && sv_got[0], "secvault: a Passwords entry's password (reveal)");
        snprintf(p, sizeof p, "{\"op\":\"reveal\",\"id\":\"%s\",\"k\":\"password\"}", id1);
        r = req(p, NULL, 0);
        { char want[300]; snprintf(want, sizeof want, "\"value\":\"%s\"", sv_got); check(ok(r) && strstr(r, want), "secvault: …the same one a reveal gives"); }
        check(secvault_entry("00000000000000000000000000000000", sv_use, NULL) == SECVAULT_NONE && secvault_entry("not an id", sv_use, NULL) == SECVAULT_BAD && secvault_entry("", sv_use, NULL) == SECVAULT_BAD && sv_uses == 1,
              "secvault: an entry that is not there is none; what is not an id is refused");
        /* a login saved to Passwords: the entry comes with its password empty, and is saved with the kept one */
        const char *en = "{\"cat\":\"network\",\"title\":\"SMB ana@nas.example\",\"tags\":[],\"f\":[{\"k\":\"device\",\"t\":\"text\",\"v\":\"SMB\"},{\"k\":\"host\",\"t\":\"text\",\"v\":\"nas.example\"},"
                         "{\"k\":\"username\",\"t\":\"text\",\"v\":\"ana\"},{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"\"}]}";
        check(sv_save(en, "guardada \"2\"") == SECVAULT_OK, "secvault: a login is saved to Passwords");
        r = req("{\"op\":\"search\",\"q\":\"nas.example\"}", NULL, 0);
        char sid2[40] = "";
        { const char *q = strstr(r, "\"ids\":[\""); if (q) { memcpy(sid2, q + 8, 32); sid2[32] = 0; } }
        sv_uses = 0; sv_got[0] = 0;
        check(sid2[0] && secvault_entry(sid2, sv_use, NULL) == SECVAULT_OK && !strcmp(sv_got, "guardada \"2\""), "secvault: …with the password it was given, and the fields it came with");
        const char *two = "{\"cat\":\"network\",\"title\":\"x\",\"f\":[]}";
        check(sv_save(two, "x") == SECVAULT_BAD && sv_save(en, "") == SECVAULT_BAD, "secvault: an entry without the password's place, or no password: refused");
        /* a locked vault: said as locked, nothing given */
        req("{\"op\":\"lock\"}", NULL, 0);
        sv_uses = 0;
        check(secvault_entry(id1, sv_use, NULL) == SECVAULT_LOCKED && sv_save(en, "x") == SECVAULT_LOCKED && sv_uses == 0, "secvault: Passwords locked: locked, to read and to save");
        check(secvault_keyring("files", "smb://10.0.0.2/", "ana", sv_use, NULL) == SECVAULT_OK && sv_uses == 1, "secvault: …while the session keyring, which is open, still answers");
        snprintf(p, sizeof p, "{\"op\":\"unlock\",\"method\":\"recovery\",\"recovery\":\"%s\"}", rec);
        r = req(p, NULL, 0);
        check(ok(r), "unlock again after the secvault checks");
    }

    /* sealed owner "mail-oauth" (vmodel.h vm_owner_sealed): only lord-server's own C code (vc_request_wait, VW_SREQ)
     * reaches it; every request JS can write (vc_request, VW_REQ), admin requests, shares and the generic vault
     * operations do not */
    {
        char *rep = NULL;
        size_t rl = 0;
        const char *set = "{\"op\":\"kr-set\",\"owner\":\"mail-oauth\",\"service\":\"mail-oauth:a1\",\"account\":\"b1:00\","
                          "\"label\":\"Mail sign-in\",\"secret\":\"rt-sellado\"}";
        check(vc_request_wait(set, strlen(set), &rep, &rl, 10000) == 0 && rep && ok(rep), "sealed: lord-server's own code keeps the item");
        free(rep); rep = NULL;
        const char *get = "{\"op\":\"kr-get\",\"owner\":\"mail-oauth\",\"service\":\"mail-oauth:a1\",\"account\":\"b1:00\"}";
        check(vc_request_wait(get, strlen(get), &rep, &rl, 10000) == 0 && rep && ok(rep) && strstr(rep, "rt-sellado"), "sealed: and reads it back");
        free(rep); rep = NULL;
        const char *list = "{\"op\":\"kr-list\",\"owner\":\"mail-oauth\"}";
        char sid[40] = "";
        if (vc_request_wait(list, strlen(list), &rep, &rl, 10000) == 0 && rep) {
            char *q = strstr(rep, "\"id\":\"");
            if (q) { memcpy(sid, q + 6, 32); sid[32] = 0; }
        }
        free(rep); rep = NULL;
        check(sid[0] != 0, "sealed: its own listing has it");
        const char *admin_get = "{\"op\":\"kr-get\",\"admin\":true,\"owner\":\"mail-oauth\",\"service\":\"mail-oauth:a1\"}";
        check(vc_request_wait(admin_get, strlen(admin_get), &rep, &rl, 10000) == 0 && rep && err(rep, "bad-owner"), "sealed: never as admin, even from lord-server");
        free(rep); rep = NULL;
        /* what JS can send */
        r = req(get, NULL, 0);
        check(err(r, "bad-owner") && !strstr(r, "rt-sellado"), "sealed: a JS request naming the owner is refused");
        r = req(set, NULL, 0);
        check(err(r, "bad-owner"), "sealed: a JS request can't write it");
        r = req("{\"op\":\"kr-del\",\"owner\":\"mail-oauth\",\"service\":\"mail-oauth:a1\"}", NULL, 0);
        check(err(r, "bad-owner"), "sealed: a JS request can't delete it");
        r = req("{\"op\":\"kr-get\",\"owner\":\"mail\",\"service\":\"mail-oauth:a1\"}", NULL, 0);
        check(err(r, "not-found") && !strstr(r, sid), "sealed: Mail's owner gets not-found (no not-shared, no item id)");
        r = req("{\"op\":\"kr-get\",\"admin\":true,\"owner\":\"mail\",\"service\":\"mail-oauth:a1\"}", NULL, 0);
        check(err(r, "not-found") && !strstr(r, "rt-sellado"), "sealed: an admin request does not see it");
        r = req("{\"op\":\"kr-list\",\"admin\":true,\"owner\":\"mail\"}", NULL, 0);
        check(ok(r) && !strstr(r, "mail-oauth"), "sealed: not in the admin listing");
        snprintf(p, sizeof p, "{\"op\":\"kr-share\",\"admin\":true,\"id\":\"%s\",\"app\":\"mail\"}", sid);
        r = req(p, NULL, 0);
        check(err(r, "not-found"), "sealed: never shared");
        snprintf(p, sizeof p, "{\"op\":\"kr-share\",\"admin\":true,\"id\":\"%s\",\"app\":\"mail-oauth\"}", kid);
        r = req(p, NULL, 0);
        check(err(r, "not-found"), "sealed: nothing is shared with a sealed owner");
        r = req("{\"op\":\"list\",\"v\":\"login\"}", NULL, 0);
        check(ok(r) && !strstr(r, sid) && !strstr(r, "mail-oauth"), "sealed: not in the vault's own listing");
        r = req("{\"op\":\"search\",\"v\":\"login\",\"q\":\"mail sign-in\"}", NULL, 0);
        check(ok(r) && !strstr(r, sid), "sealed: not found by search");
        snprintf(p, sizeof p, "{\"op\":\"get\",\"v\":\"login\",\"id\":\"%s\",\"reveal\":true}", sid);
        r = req(p, NULL, 0);
        check(err(r, "not-found") && !strstr(r, "rt-sellado"), "sealed: get by id is refused");
        snprintf(p, sizeof p, "{\"op\":\"reveal\",\"v\":\"login\",\"id\":\"%s\",\"k\":\"password\"}", sid);
        r = req(p, NULL, 0);
        check(err(r, "not-found") && !strstr(r, "rt-sellado"), "sealed: reveal by id is refused");
        snprintf(p, sizeof p, "{\"op\":\"save\",\"v\":\"login\",\"entry\":{\"id\":\"%s\",\"cat\":\"keyring\",\"title\":\"x\",\"x\":{}}}", sid);
        r = req(p, NULL, 0);
        check(err(r, "not-found"), "sealed: can't be overwritten (or unsealed) by save");
        r = req("{\"op\":\"save\",\"v\":\"login\",\"entry\":{\"cat\":\"keyring\",\"title\":\"x\",\"f\":[{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"planted\"}],"
                "\"x\":{\"kr\":{\"owner\":\"mail-oauth\",\"service\":\"mail-oauth:a1\",\"account\":\"b1:00\"}}}}", NULL, 0);
        check(err(r, "not-found"), "sealed: can't be planted by save");
        snprintf(p, sizeof p, "{\"op\":\"purge\",\"v\":\"login\",\"id\":\"%s\"}", sid);
        r = req(p, NULL, 0);
        check(err(r, "not-found"), "sealed: can't be purged by id");
        check(vc_request_wait(get, strlen(get), &rep, &rl, 10000) == 0 && rep && ok(rep) && strstr(rep, "rt-sellado"), "sealed: still there, unchanged");
        free(rep); rep = NULL;
        /* a different binding (account) is not found: the sign-in is bound to the user and the servers */
        const char *other = "{\"op\":\"kr-get\",\"owner\":\"mail-oauth\",\"service\":\"mail-oauth:a1\",\"account\":\"b1:ff\"}";
        check(vc_request_wait(other, strlen(other), &rep, &rl, 10000) == 0 && rep && err(rep, "not-found"), "sealed: another binding is not found");
        free(rep); rep = NULL;
        const char *del = "{\"op\":\"kr-del\",\"owner\":\"mail-oauth\",\"service\":\"mail-oauth:a1\",\"account\":\"\"}";
        check(vc_request_wait(del, strlen(del), &rep, &rl, 10000) == 0 && rep && ok(rep), "sealed: lord-server's own code deletes it");
        free(rep); rep = NULL;
        check(vc_request_wait(get, strlen(get), &rep, &rl, 10000) == 0 && rep && err(rep, "not-found"), "sealed: gone");
        free(rep); rep = NULL;
    }
    /* Mail's keys (vault/mailkeys.c, docs/MAIL-SIGN-ENCRYPT.md): only lord-server's own code stores and takes them; the
     * private key never comes out of a generic operation */
    {
        char *rep = NULL;
        size_t rl = 0;
        const char *keytxt = "-----BEGIN PGP PRIVATE KEY BLOCK-----\n\nxVgEZ0secret\n-----END PGP PRIVATE KEY BLOCK-----\n";
        const char *pubtxt = "-----BEGIN PGP PUBLIC KEY BLOCK-----\n\nxjMEZ0public\n-----END PGP PUBLIC KEY BLOCK-----\n";
        int kf = memfd_create("k", MFD_CLOEXEC), pf = memfd_create("p", MFD_CLOEXEC);
        check(write(kf, keytxt, strlen(keytxt)) == (ssize_t)strlen(keytxt) && write(pf, pubtxt, strlen(pubtxt)) == (ssize_t)strlen(pubtxt), "mailkey: memfds");
        const char *put = "{\"op\":\"mailkey-put\",\"kind\":\"pgp\",\"id\":\"0123456789abcdef0123456789abcdef01234567\",\"email\":\"ana@example.test\","
                          "\"created\":1800000000,\"expires\":0,\"name\":\"Ana\"}";
        int fds[2] = { kf, pf };
        check(vc_request_wait_fds(put, strlen(put), fds, 2, &rep, &rl, 10000) == 0 && rep && ok(rep), "mailkey-put: lord-server's own code stores a key");
        char eid[40] = "";
        if (rep) jstr(rep, "eid", eid, sizeof eid);
        free(rep); rep = NULL;
        /* the same request from JS: refused */
        int kf2 = memfd_create("k", MFD_CLOEXEC), pf2 = memfd_create("p", MFD_CLOEXEC);
        int fds2[2] = { kf2, pf2 };
        r = req(put, fds2, 2);
        check(err(r, "unknown-op") || err(r, "denied"), "mailkey-put: never from a JS request");
        char q[300];
        snprintf(q, sizeof q, "{\"op\":\"get\",\"id\":\"%s\",\"reveal\":true,\"hist\":true}", eid);
        r = req(q, NULL, 0);
        check(ok(r) && strstr(r, "\"private_key\"") && !strstr(r, "xVgEZ0secret") && strstr(r, "xjMEZ0public"), "mailkey: get (even with reveal) never shows the private key");
        snprintf(q, sizeof q, "{\"op\":\"reveal\",\"id\":\"%s\",\"k\":\"private_key\"}", eid);
        r = req(q, NULL, 0);
        check(err(r, "not-found") && !strstr(r, "xVgEZ0secret"), "mailkey: reveal refuses the private key");
        snprintf(q, sizeof q, "{\"op\":\"save\",\"entry\":{\"id\":\"%s\",\"cat\":\"internet\",\"title\":\"x\",\"f\":[]}}", eid);
        r = req(q, NULL, 0);
        check(err(r, "mailkey"), "mailkey: the generic save never changes one");
        r = req("{\"op\":\"save\",\"entry\":{\"cat\":\"mailkeys\",\"title\":\"fake\",\"f\":[{\"k\":\"private_key\",\"t\":\"hidden\",\"v\":\"x\"}]}}", NULL, 0);
        check(err(r, "mailkey"), "mailkey: nor makes one");
        r = req("{\"op\":\"search\",\"q\":\"xVgEZ0secret\"}", NULL, 0);
        check(ok(r) && strstr(r, "\"ids\":[]"), "mailkey: the private key is not searchable");
        int p[2];
        check(!pipe2(p, O_CLOEXEC), "pipe");
        const char *take = "{\"op\":\"mailkey-take\",\"kind\":\"pgp\",\"email\":\"ana@example.test\"}";
        int w1 = dup(p[1]);
        r = req(take, &w1, 1);
        check(err(r, "denied"), "mailkey-take: never from a JS request");
        /* locked and opened again: what was written in the file is what there is now */
        r = req("{\"op\":\"lock\"}", NULL, 0);
        check(ok(r), "lock with a mail key inside");
        snprintf(q, sizeof q, "{\"op\":\"unlock\",\"method\":\"recovery\",\"recovery\":\"%s\"}", rec);
        r = req(q, NULL, 0);
        check(ok(r), "and open again");
        int w = p[1];
        check(vc_request_wait_fds(take, strlen(take), &w, 1, &rep, &rl, 10000) == 0 && rep && ok(rep), "mailkey-take: lord-server's own code, after locking and opening");
        free(rep); rep = NULL;
        char got[256] = "";
        ssize_t gn = read(p[0], got, sizeof got - 1);
        close(p[0]);
        check(gn == (ssize_t)strlen(keytxt) && !memcmp(got, keytxt, strlen(keytxt)), "mailkey-take: the key goes only into the pipe");
        r = req("{\"op\":\"mailkey-list\"}", NULL, 0);
        check(err(r, "denied"), "mailkey-list: not for a JS request on the system channel");
        const char *list = "{\"op\":\"mailkey-list\"}";
        check(vc_request_wait(list, strlen(list), &rep, &rl, 10000) == 0 && rep && strstr(rep, "ana@example.test") && strstr(rep, "xjMEZ0public") && !strstr(rep, "xVgEZ0secret"),
              "mailkey-list: public parts only");
        free(rep); rep = NULL;
        snprintf(q, sizeof q, "{\"op\":\"mailkey-backup\",\"eid\":\"%s\",\"pass\":\"12345678\"}", eid);
        const char *bk = q;
        check(vc_request_wait(bk, strlen(bk), &rep, &rl, 10000) == 0 && rep && err(rep, "denied"), "mailkey-backup: the Passwords app only, never lord-server");
        free(rep); rep = NULL;
        r = req("{\"op\":\"export-csv\"}", NULL, 0);
        (void)r;
    }
    vc_lock_all("screen");
    usleep(300000);
    r = req("{\"op\":\"status\"}", NULL, 0);
    check(strstr(r, "\"main\":{\"exists\":true,\"unreadable\":false,\"unlocked\":false") && strstr(r, "\"login\":{\"exists\":true,\"unreadable\":false,\"unlocked\":true"),
          "locking the screen locks Passwords but not the keyring");

    /* a vault that is there and can't be read now isn't "there is none": Mail sends unsigned only for that, and a first run would
     * offer to make another (2026-12-23) */
    {
        char f[1024], away[1040];
        snprintf(f, sizeof f, "%s/.local/share/lordos/vault/contrasenas.lvault", getenv("HOME"));
        snprintf(away, sizeof away, "%s.away", f);
        const char *list = "{\"op\":\"mailkey-list\"}";
        char *rep = NULL;
        size_t rl = 0;
        check(chmod(f, 0) == 0 && strstr(req("{\"op\":\"status\"}", NULL, 0), "\"main\":{\"exists\":false,\"unreadable\":true,\"unlocked\":false") != NULL, "one that can't be opened is told as such");
        check(!vc_request_wait(list, strlen(list), &rep, &rl, 10000) && rep && err(rep, "vault-unreadable"), "and Mail isn't told that there is none");
        free(rep); rep = NULL;
        check(err(req("{\"op\":\"create\",\"method\":\"password\",\"password\":\"otra clave larga\"}", NULL, 0), "exists"), "nor is another made");
        check(err(req("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"otra clave larga\"}", NULL, 0), "io"), "nor is it called missing when opening it");
        chmod(f, 0600);
        check(!vc_request_wait(list, strlen(list), &rep, &rl, 10000) && rep && err(rep, "locked"), "readable again: locked");
        free(rep); rep = NULL;
        check(!rename(f, away) && !vc_request_wait("{\"op\":\"mailkey-list\"}", strlen(list), &rep, &rl, 10000) && rep, "asked without the file");
        free(rep); rep = NULL;
        check(strstr(req("{\"op\":\"status\"}", NULL, 0), "\"main\":{\"exists\":false,\"unreadable\":false") != NULL && !vc_request_wait(list, strlen(list), &rep, &rl, 10000) && rep && err(rep, "no-vault"), "really gone: that is \"none\"");
        free(rep);
        rep = NULL;
        check(!symlink("/nonexistent/disk/contrasenas.lvault", f) && !vc_request_wait(list, strlen(list), &rep, &rl, 10000) && rep && err(rep, "vault-unreadable"), "a link to a disk that isn't there: not \"none\" either");
        free(rep);
        check(err(req("{\"op\":\"create\",\"method\":\"password\",\"password\":\"otra clave larga\"}", NULL, 0), "exists") && !unlink(f), "nor is one made in its place");
        check(!rename(away, f) && strstr(req("{\"op\":\"status\"}", NULL, 0), "\"main\":{\"exists\":true") != NULL, "back");
    }

    /* the same for the keyring: one that can't be opened isn't made again over the one there */
    {
        char f[1024];
        struct stat was, is;
        snprintf(f, sizeof f, "%s/.local/share/lordos/vault/login.lvault", getenv("HOME"));
        check(ok(req("{\"op\":\"lock\",\"v\":\"login\"}", NULL, 0)) && !stat(f, &was) && !chmod(f, 0), "the keyring locked, and not to be read");
        vc_session_password("clave de la sesión");
        usleep(1500000);
        check(!stat(f, &is) && is.st_size == was.st_size && is.st_ino == was.st_ino && strstr(req("{\"op\":\"status\"}", NULL, 0), "\"login\":{\"exists\":false,\"unreadable\":true") != NULL, "isn't made again");
        check(err(req("{\"op\":\"kr-set\",\"owner\":\"mail\",\"service\":\"imap.example.com\",\"account\":\"ana\",\"secret\":\"s\"}", NULL, 0), "locked"), "nor is an app told that there is none");
        chmod(f, 0600);
        vc_session_password("clave de la sesión");
        usleep(1500000);
        check(ok(req("{\"op\":\"kr-get\",\"owner\":\"mail\",\"service\":\"imap.example.com\",\"account\":\"ana\"}", NULL, 0)), "the same one, later");
    }

    /* protected process memory */
    {
        FILE *ps = popen("pgrep -n -x lord-vault", "r");
        int vpid = 0;
        if (ps) { if (fscanf(ps, "%d", &vpid) != 1) vpid = 0; pclose(ps); }
        char path[64], line[256];
        snprintf(path, sizeof path, "/proc/%d/smaps", vpid);
        FILE *sm = fopen(path, "r");
        int dd = 0, lo = 0;
        while (sm && fgets(line, sizeof line, sm)) if (!strncmp(line, "VmFlags:", 8)) { if (strstr(line, " dd")) dd++; if (strstr(line, " lo")) lo++; }
        if (sm) fclose(sm);
        printf("lord-vault %d: %d MADV_DONTDUMP regions, %d mlocked (smaps %s)\n", vpid, dd, lo, sm ? "readable" : "unreadable: not dumpable");
        check(vpid > 0, "lord-vault is running");
        check(!sm || (dd > 0 && lo > 0), "memory with DONTDUMP and mlock (or the process isn't dumpable)");
        snprintf(path, sizeof path, "/proc/%d/status", vpid);
        FILE *ss = fopen(path, "r");
        int nnp = 0, secc = 0;
        while (ss && fgets(line, sizeof line, ss)) { if (!strncmp(line, "NoNewPrivs:\t1", 13)) nnp = 1; if (!strncmp(line, "Seccomp:\t2", 10)) secc = 1; }
        if (ss) fclose(ss);
        check(nnp && secc, "sandboxed: no_new_privs and seccomp");
    }

    /* 10,000 entries through import, and search measured inside lord-vault */
    {
        snprintf(f, sizeof f, "%s/grande.csv", home);
        fp = fopen(f, "w");
        fputs("name,url,username,password\n", fp);
        for (int i = 0; i < 10000; i++) fprintf(fp, "Sitio %d,https://sitio%d.example.org/,usuario%d,Clave-%d-%d\n", i, i, i, i, i * 7);
        fclose(fp);
        r = req("{\"op\":\"unlock\",\"method\":\"recovery\",\"recovery\":\"x\"}", NULL, 0);
        snprintf(p, sizeof p, "{\"op\":\"unlock\",\"method\":\"recovery\",\"recovery\":\"%s\"}", rec);
        req(p, NULL, 0);
        fd = openr(f);
        t0 = now_ms();
        r = req("{\"op\":\"import\",\"name\":\"grande.csv\"}", &fd, 1);
        printf("import 10,000: %.0f ms (%s)\n", now_ms() - t0, r);
        check(ok(r) && strstr(r, "\"count\":10000"), "import 10,000");
        double worst = 0;
        for (int k = 0; k < 5; k++) {
            r = req(k % 2 ? "{\"op\":\"search\",\"q\":\"usuario9999\"}" : "{\"op\":\"search\",\"q\":\"sitio 42\"}", NULL, 0);
            Vj j;
            if (!vj_parse(&j, r, strlen(r))) { double ms = vj_getn(&j, 0, "ms", 99); if (ms > worst) worst = ms; vj_free(&j); }
        }
        printf("search in lord-vault with 10,004 entries: worst %.2f ms\n", worst);
        check(worst < 10, "search < 10 ms in lord-vault");
        t0 = now_ms();
        r = req("{\"op\":\"list\"}", NULL, 0);
        printf("list of 10,004 entries: %zu KB in %.0f ms (round trip)\n", strlen(r) / 1024, now_ms() - t0);
        req("{\"op\":\"lock\"}", NULL, 0);
        t0 = now_ms();
        r = req(p, NULL, 0);
        printf("unlock 10,004 entries with the recovery key: %.0f ms\n", now_ms() - t0);
    }

    /* lord-vault ends and another one starts: the keys added to a .kdbx in this session aren't known any more, so only its
     * password shows who is there */
    {
        char q[4300], w[1024];
        const char *why = NULL;
        achan = vc_attach_app(NULL);
        for (int i = 0; i < 2; i++) { snprintf(q, sizeof q, "%s/.local/share/lordos/vault/contrasenas.lvault%s", home, i ? ".bak" : ""); snprintf(w, sizeof w, "%s/away%d", home, i); if (!i) areq("{\"op\":\"lock\"}", NULL, 0); if (rename(q, w) && !i) check(0, "today's vault put away"); }
        fsops_init(home, "tester");
        unsigned to = vplace_suggested("Boveda", "v.kdbx", &why, w, sizeof w);
        snprintf(q, sizeof q, "{\"op\":\"prepare\",\"what\":\"create\",\"to\":%u,\"title\":\"T\"}", to);
        check(to && ok(areq(q, NULL, 0)) && ok(areq("{\"op\":\"create\",\"method\":\"password\",\"password\":\"otra clave larga\"}", NULL, 0)), "a .kdbx");
        snprintf(q, sizeof q, "%s/k.key", home);
        fd = open(q, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
        check(ok(areq("{\"op\":\"slot-add\",\"method\":\"keyfile\",\"newkey\":true}", &fd, 1)), "a key file added");
        int ended = 0;
        for (int again = 0; again < 2; again++) {
            const char *pw = "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"otra clave larga\"}";
            if (again) { req("{\"op\":\"status\"}", NULL, 0); close(achan); achan = vc_attach_app(NULL); } else areq("{\"op\":\"lock\"}", NULL, 0);
            check(ok(areq(pw, NULL, 0)) && ok(areq("{\"op\":\"prepare\",\"what\":\"prove\"}", NULL, 0)), "open");
            fd = openr(q);
            check(err(areq("{\"op\":\"unlock\",\"method\":\"keyfile\"}", &fd, 1), "new-key"), again ? "after a restart it doesn't count either" : "it doesn't count as showing who is there");
            check(ok(areq("{\"op\":\"prepare\",\"what\":\"prove\"}", NULL, 0)) && ok(areq(pw, NULL, 0)), "the password does");
            DIR *d = again ? NULL : opendir("/proc/self/task");      /* our own child, and no other lord-vault */
            for (struct dirent *e; d && (e = readdir(d));) {
                char c[300];
                int kid;
                snprintf(c, sizeof c, "/proc/self/task/%s/children", e->d_name);
                FILE *k = e->d_name[0] == '.' ? NULL : fopen(c, "r");
                while (k && fscanf(k, "%d", &kid) == 1) ended += !kill(kid, SIGKILL);
                if (k) fclose(k);
            }
            if (d) { closedir(d); usleep(500000); }
        }
        check(ended == 1, "lord-vault ended once");
    }

    char cmd[200];
    snprintf(cmd, sizeof cmd, "rm -rf %s", home);
    if (system(cmd)) { /* */ }
    printf("vault-e2e: %d/%d\n", total - fails, total);
    return fails ? 1 : 0;
}
