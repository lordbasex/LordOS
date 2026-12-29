/* otpfull_vm.c — a .kdbx that a phone made with a password and a YubiKey, opened with everything real but the key: lord-vault's own program in its sandbox, lord-server's
 * client and decisions (vclient.c, vplace.c, brokerotp.c), lord-sessiond's lending (monitor.c) and the kernel's hidraw, in the machine of tests/otplend_vm.sh. The key is
 * tests/otpsoft.h's, behind /dev/uhid. Passwords is a channel here; whether it is in front, and its permission, are the test's. */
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
static int lend_(unsigned seq, int on) { sd_mon_otp(seq, on); lends += on; return 0; }
static double now_(void) { return rd_now() * 1000; }
static const BrokerOtpHost host_ = { front_, person_, present_, lend_, vc_otp_key, now_ };

/* ---- Passwords' side: it asks and waits; the loop goes on meanwhile ---- */
static char last[1 << 18], home[200];
static uint32_t ids;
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
        sd_mon_otp_tick();
        if (p[2].revents & POLLIN) { unsigned n; int why, k = receive(&n, &why); brokerotp_lent(n, k, why); }
        if (!(p[0].revents & (POLLIN | POLLHUP))) continue;
        VMsg m;
        if (vw_recv(fd, &m, &al)) return last;
        int mine = m.kind == VW_REP && m.id == id;
        if (m.kind == VW_EVT && m.json && strstr(m.json, "otp-")) check(0, "Passwords hears nothing of this");
        if (mine) snprintf(last, sizeof last, "%.*s", (int)m.len, m.json ? m.json : "");
        vw_msg_free(&m, &al);
        if (mine) break;
    }
    /* what lord-vault says when it has done */
    for (int i = 0; i < 20 && otp_fd >= 0; i++) { usleep(20000); brokerotp_tick(); }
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

int main(void) {
    machine();
    signal(SIGPIPE, SIG_IGN);
    mkdir("/tmp", 01777); mkdir("/run", 0755); mkdir("/home", 0755);
    snprintf(home, sizeof home, "/home/t");
    mkdir(home, 0700);
    setenv("HOME", home, 1);
    setenv("XDG_RUNTIME_DIR", "/nonexistent", 1);
    mkdir(P("Work"), 0700);
    vplace_test_fs = "ext4";
    fsops_init(home, "tester");
    int sp[2];
    socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sp);
    conn = sp[0];
    session = sp[1];
    drm = open("/dev/null", O_RDWR | O_CLOEXEC);
    static Dev fido, key;
    brokerotp_init(&host_);
    vc_set_otp_hook(brokerotp_event);
    vc_person(1);
    check(vc_available(), "lord-vault is there");
    plug_in(&fido, 0x0407, FIDO, sizeof FIDO, 0);
    key.k.kind[0] = SOFT_OTHER;
    key.k.kind[1] = SOFT_HMAC_LT64;
    key.k.touch[1] = 1;
    key.k.touch_ms = 500;
    memcpy(key.k.secret[1], SECRET, 20);
    plug_in(&key, 0x0407, KB, sizeof KB, 1);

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
        skew += OTP_WINDOW_S + 1;
        check(err_(ask(fd, "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"another\"}"), "bad-key") && lends == 1, "another password");
        check(ok_(ask(fd, "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"pw\"}")) && lends == 2, "the password, and a touch");
        if (!ok_(last)) printf("  %s\n", last);
        check(strstr(ask(fd, "{\"op\":\"list\"}"), "from the phone") != NULL, "it is open");
        check(ok_(ask(fd, "{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"from here\",\"f\":[]}}")) && lends == 2, "and saved, without the key");
        check(otp_fd < 0, "nothing is lent any more");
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
            plug_out(&key);
            check(err_(ask(fd, "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"pw\"}"), "no-device") && lends == 4, "without the key: it is what is missing");
        }
        close(fd);
        if (no > 0) vc_app_left((unsigned)no, tag);
        check(!key.k.extra && !key.k.cmds[0], "nothing odd was sent");
        int cmds = 0;
        for (int i = 0; i < 256; i++) if (i != 0x38 && i != 0x30) cmds += key.k.cmds[i];
        check(!cmds && !fido.reports, "no other command, and nothing to its FIDO interface");
    }
    machine_ends("otpfull-vm");
}
