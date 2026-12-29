/* broker_restrict_test.c — the firewall's non-network restrictions in the broker (src/sec/restrict.c,
 * brokersrv.c, brokercam.c; docs/FIREWALL.md, "Non-network restrictions").
 *
 * The real broker server code runs against a fake isolated app on a socketpair: it sends requests
 * like js_broker.c does and reads the replies. For every restriction the test checks that the
 * request goes through without it and is refused with it, without a prompt, with the code line
 * fw.restricted.<what>, even when the permission was granted before. It also checks live
 * revocation (restricting a running app stops its camera and its microphone), the "restricted
 * meanwhile" paths (prompt answered or file picked after the restriction) and the built-in apps'
 * hook (firewall id "lordos", used by js_media.c).
 *
 * Only the edges are stand-ins: the terminal's clipboard, PipeWire (maudio_*), lord-vault's FIDO
 * attach, the keyring, the keyboard and lord-media's spawn. open() is wrapped so /dev/video9 is
 * /dev/null. Temporary HOME. `make build/broker-restrict-test && build/broker-restrict-test`. */
#include "sec/broker_int.h"
#include "sec/perms.h"
#include "sec/restrict.h"
#include "fw/rules.h"
#include "media/media_int.h"
#include "errcode.h"
#include "fsops.h"
#include "vault/vplace.h"
#include "sec/brokervaults.h"
#include "vault/vclient.h"
#include "pkg/crypto.h"
#include <errno.h>
#include <limits.h>

#include "sec/brokerclip.h"
#include "hands/handsev.h"
#include <time.h>
#include <fcntl.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include <sys/wait.h>
#include <signal.h>

static int fails, total;
static void check(int ok, const char *what) { total++; printf("%s: %s\n", ok ? "ok  " : "FAIL", what); if (!ok) fails++; }

/* ---- stand-ins for the rest of lord-server ---- */
/* packaged apps: nothing here is one, so a call that reaches these is a test failure */
static int spawned;
int pkgapp_dir(const char *id, char *out, size_t n) { (void)id; (void)out; (void)n; return -1; }
int pkgapp_manifest(const char *dir, const char *id, void *m) { (void)dir; (void)id; (void)m; return -1; }
int app_companion_spawn(const char *id, int net, int share, int *fd, int *link) { (void)id; (void)net; (void)share; (void)fd; (void)link; spawned++; return -1; }
int share_companion(const char *id, int may_input) { (void)id; (void)may_input; spawned++; return -1; }
int statusitem_clean(const char *app, const char *json, size_t len, char *out, size_t n) { (void)app; (void)json; (void)len; snprintf(out, n, "{}"); return 0; }
int statusitem_id_ok(const char *id) { (void)id; return 1; }
const char *term_clipboard(void) { return "clipboard text"; }
void term_set_clipboard(const char *s, size_t n) { (void)s; (void)n; }
void term_clipboard_mark(const char *app, int secret) { (void)app; (void)secret; }
unsigned term_clipboard_gen(void) { return 1; }
unsigned wl_clip_image_gen(void) { return 0; }
void term_clipboard_wipe(void) {}
const char *kb_layouts(void) { return "us"; }
const char *kb_variants(void) { return ""; }
int kb_group(void) { return 0; }
int vc_fido_attach(char *name, size_t n) { snprintf(name, n, "test key"); return 0; }
/* the person's other vaults (vault/vclient.c, tested by build/vaults-e2e): 1 and 2 are there, 3 finds eight open */
static int v_tag, v_left, v_locked, v_removed, v_pair[2] = { -1, -1 };
static unsigned v_fido;
static void (*v_hook)(void);
int vc_fido_attach_of(unsigned no, char *name, size_t n) { v_fido = no; if (no) snprintf(name, n, "key of %u", no); else snprintf(name, n, "test key"); return 0; }
static int v_keys;
int vc_fido_state_of(unsigned no, char *name, size_t n) { v_fido = no; name[0] = 0; if (v_keys == 1) snprintf(name, n, "A \"key\""); return v_keys; }
int vc_attach_app_of(unsigned no, unsigned *tag) {
    if (no == 3) return VC_MANY;
    if (no > 3 || socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, v_pair)) return -1;
    *tag = (unsigned)++v_tag;
    return v_pair[0];
}
void vc_app_left(unsigned no, unsigned tag) { v_left = (int)(no * 100 + tag); if (v_pair[1] >= 0) close(v_pair[1]); v_pair[1] = -1; }
void vc_lock_vaults(const char *why) { (void)why; v_locked++; }
void vc_set_vaults_hook(void (*fn)(void)) { v_hook = fn; }
static int v_piped = -1;
int vc_move_pipe(unsigned from, unsigned to) { if (from == to) return -1; v_piped = (int)(from * 10 + to); return 77; }
const char *vc_vault_remove(unsigned no, int versions) { if (!no) return "main"; v_removed = (int)no * 10 + versions; return NULL; }
/* vault/vcloud.c, tested by build/vcloud-e2e */
static char v_cloud[200];
static void (*v_came)(void *, const char *);
const char *vcloud_on(unsigned no, const char *a, const char *o) { snprintf(v_cloud, sizeof v_cloud, "on %u %s %s", no, a, o); return !strcmp(a, "gone") ? "removed" : NULL; }
const char *vcloud_off(unsigned no) { snprintf(v_cloud, sizeof v_cloud, "off %u", no); return NULL; }
const char *vcloud_off_id(const char *id) { (void)id; return "off"; }
const char *vcloud_do(unsigned no, const char *w, const char *x) { snprintf(v_cloud, sizeof v_cloud, "do %u %s %s", no, w, x); return NULL; }
char *vcloud_accounts(void) { return strdup("[{\"id\":\"a\",\"address\":\"secret@example.test\"}]"); }
void vcloud_fetch(const char *a, const char *o, const char *f, void (*done)(void *, const char *), void *u) { (void)u; snprintf(v_cloud, sizeof v_cloud, "fetch %s %s %s", a, o, f); v_came = done; }
char *vc_vaults_json(void) { return strdup("{\"max\":16,\"vaults\":[{\"no\":0,\"title\":\"Secret name\"}]}"); }
void brokerkr_handle(int conn, int fd, uint32_t reqid, const char *app, char *payload, uint32_t len) { (void)conn; (void)fd; (void)reqid; (void)app; (void)payload; (void)len; }
int brokerkr_resolve(uint32_t prompt, int allow) { (void)prompt; (void)allow; return 0; }
void brokerkr_conn_closed(int conn) { (void)conn; }
void brokerkr_tick(void) {}
int brokerkr_pollfd(void) { return -1; }
void brokermail_handle(int conn, int fd, uint32_t reqid, const char *app, char *payload, uint32_t len, int *fds, int nfds) {
    (void)conn; (void)app; (void)payload; (void)len;
    for (int i = 0; i < nfds; i++) if (fds[i] >= 0) { close(fds[i]); fds[i] = -1; }
    brokersrv_reply(fd, reqid, BST_DENIED, NULL, 0, -1);
}
void brokermail_sys_open(int conn, int fd, uint32_t reqid, const char *app, char *payload, uint32_t len) { (void)conn; (void)app; (void)payload; (void)len; brokersrv_reply(fd, reqid, BST_DENIED, NULL, 0, -1); }
void brokermail_conn_closed(int conn) { (void)conn; }
void brokerspell_handle(int conn, int fd, uint32_t reqid, int op, char *payload, uint32_t len) { (void)conn; (void)fd; (void)reqid; (void)op; (void)payload; (void)len; }
void brokerspell_conn_closed(int conn) { (void)conn; }
void brokervoice_handle(int conn, int fd, uint32_t reqid, char *payload, uint32_t len) { (void)conn; (void)fd; (void)reqid; (void)payload; (void)len; }
void brokersafe_handle(int conn, int fd, uint32_t reqid, const char *payload, uint32_t len) { (void)conn; (void)fd; (void)reqid; (void)payload; (void)len; }
void brokervoice_conn_closed(int conn) { (void)conn; }
void brokermail_tick(void) {}
/* secret fields (sec/brokersecret.c, tested by build/brokersecret-test) */
static int secret_calls, secret_closed;
void brokersecret_handle(int conn, int fd, uint32_t reqid, const char *app, int pid, unsigned vault_tag, char *payload, uint32_t len, int *fds, int nfds) {
    (void)conn; (void)app; (void)pid; (void)vault_tag; (void)payload; (void)len;
    secret_calls++;
    for (int i = 0; i < nfds; i++) if (fds[i] >= 0) { close(fds[i]); fds[i] = -1; }
    brokersrv_reply(fd, reqid, BST_OK, "1", 1, -1);
}
void brokersecret_conn_closed(int conn, int pid) { (void)conn; (void)pid; secret_closed++; }
int brokermail_pollfd(void) { return -1; }
int brokermail_wants_write(int conn) { (void)conn; return 0; }
int lpk_valid_id(const char *id) { return id && id[0] && strlen(id) < 48; }

struct MAudio { int open; };
static struct MAudio mics[8];
static int mics_open, mics_closed;
MAudio *maudio_open(int capture, const char *app, const char *title, const char *src, int *ringfd) {
    (void)capture; (void)app; (void)title; (void)src;
    for (int i = 0; i < 8; i++) if (!mics[i].open) {
        mics[i].open = 1;
        mics_open++;
        *ringfd = memfd_create("ring", MFD_CLOEXEC);
        if (*ringfd >= 0 && ftruncate(*ringfd, 4096)) { close(*ringfd); *ringfd = -1; }
        return &mics[i];
    }
    return NULL;
}
void maudio_close(MAudio *a) { if (a && a->open) { a->open = 0; mics_closed++; } }
int maudio_pollfd(const MAudio *a, short *events) { (void)a; *events = 0; return -1; }
void maudio_service(MAudio *a) { (void)a; }
void maudio_playing(MAudio *a, int on) { (void)a; (void)on; }
void maudio_mic_drain(MAudio *a) { (void)a; }

static MediaSrc srcs[4];
static int srcs_closed;
MediaSrc *media_src_new(int kind, const char *app) {
    for (int i = 0; i < 4; i++) if (!srcs[i].used) {
        memset(&srcs[i], 0, sizeof srcs[i]);
        srcs[i].used = 1; srcs[i].id = i + 1; srcs[i].kind = kind; srcs[i].sock = -1; srcs[i].in_fd = -1;
        snprintf(srcs[i].app, sizeof srcs[i].app, "%s", app);
        return &srcs[i];
    }
    return NULL;
}
MediaSrc *media_src_get(int id) { return id >= 1 && id <= 4 && srcs[id - 1].used ? &srcs[id - 1] : NULL; }
void media_src_close(MediaSrc *s) { if (s && s->used) { if (s->sock >= 0) close(s->sock); s->used = 0; srcs_closed++; } }
int media_spawn(int kind, const char *params, const int *fds, int nfds, pid_t *pid) {
    (void)kind; (void)params; (void)fds; (void)nfds;
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv)) return -1;
    *pid = 0;                                        /* no real helper: nothing to kill */
    return sv[0];                                    /* sv[1] leaks on purpose: the "helper" side */
}
int media_render_fd(void) { return -1; }
const char *media_hwaccel(void) { return "none"; }
int media_cameras(char *json, size_t n) { snprintf(json, n, "[{\"dev\":\"/dev/video9\"}]"); return 1; }
/* LordOS Studio's camera (media/mstudio.c): a helper like media_spawn's, counted */
static int studio_spawns;
int mstudio_open(void *src, int w, int h, const char **code) {
    MediaSrc *s = src;
    (void)w; (void)h;
    studio_spawns++;
    *code = NULL;
    s->sock = media_spawn(MK_CAMERA, NULL, NULL, 0, &s->pid);
    s->studio = 1;
    return s->sock < 0 ? -1 : 0;
}

/* /dev/video9 → /dev/null, so the broker's camera open succeeds without a camera */
int __real_open(const char *path, int flags, ...);
static char swap_before[PATH_MAX + 60], swap_kept[PATH_MAX + 60];
static const char *swap_to, *swap_dir, *swap_hard;
int __wrap_open(const char *path, int flags, ...) {
    va_list ap;
    va_start(ap, flags);
    int mode = (flags & O_CREAT) ? va_arg(ap, int) : 0;
    va_end(ap);
    if (swap_before[0] && !strcmp(path, swap_before)) {    /* what somebody puts in its place between the choice and the opening */
        swap_before[0] = 0;
        if (swap_dir) { rename(swap_dir, swap_kept); if (symlink(swap_to, swap_dir)) return -1; }
        else { unlink(path); if (!strcmp(swap_to, "hard") ? link(swap_hard, path) : !strcmp(swap_to, "fifo") ? mkfifo(path, 0600) : symlink(swap_to, path)) return -1; }
    }
    if (!strcmp(path, "/dev/video9")) return __real_open("/dev/null", O_RDWR | O_CLOEXEC);
    return __real_open(path, flags, mode);
}

/* ---- the fake app ---- */
static int app_end, srv_end;
static uint32_t next_req = 1;
static char got[1 << 16];
static uint32_t got_len;
static int got_status, got_fd;
static char evs[64][300];
static int nevs;

static void collect_events(const char *kind, const char *json) { if (nevs < 64) snprintf(evs[nevs++], sizeof evs[0], "%s %s", kind, json); }
static int has_event(const char *needle) {
    for (int i = 0; i < nevs; i++) if (strstr(evs[i], needle)) return 1;
    return 0;
}

/* sends one request and runs the server's dispatch; 1 if a reply came back */
static int call(int op, const void *payload, uint32_t len) {
    BrokerHdr h = { .reqid = next_req++, .op = (uint16_t)op, .status = BROKER_REQ, .len = len };
    struct iovec iov[2] = { { &h, sizeof h }, { (void *)payload, len } };
    struct msghdr m = { .msg_iov = iov, .msg_iovlen = len ? 2 : 1 };
    if (sendmsg(app_end, &m, MSG_NOSIGNAL) < 0) return 0;
    struct pollfd pfd[8];
    int n = brokersrv_pollfds(pfd, 8);
    for (int i = 0; i < n; i++) pfd[i].revents = pfd[i].fd == srv_end ? POLLIN : 0;
    brokersrv_dispatch(pfd, n);
    nevs = 0;
    brokersrv_events(collect_events);
    got_fd = -1;
    for (;;) {
        BrokerHdr r;
        char cm[CMSG_SPACE(sizeof(int))];
        struct iovec riov[2] = { { &r, sizeof r }, { got, sizeof got - 1 } };
        struct msghdr rm = { .msg_iov = riov, .msg_iovlen = 2, .msg_control = cm, .msg_controllen = sizeof cm };
        ssize_t k = recvmsg(app_end, &rm, MSG_DONTWAIT);
        if (k < (ssize_t)sizeof r) return 0;
        got_len = (uint32_t)(k - (ssize_t)sizeof r);
        got[got_len] = 0;
        for (struct cmsghdr *c = CMSG_FIRSTHDR(&rm); c; c = CMSG_NXTHDR(&rm, c))
            if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS) memcpy(&got_fd, CMSG_DATA(c), sizeof got_fd);
        if (r.op == BOP_EVENT) continue;             /* unrequested events: skipped here */
        got_status = r.status;
        if (got_fd >= 0) close(got_fd);
        return r.reqid == h.reqid;
    }
}
#define CALLS(op, s) call(op, s, (uint32_t)strlen(s))

/* reads the unrequested events the server sent to the app ("revoke", "cam" …) */
static int app_event(const char *needle) {
    int found = 0;
    for (;;) {
        BrokerHdr r;
        char buf[2048];
        struct iovec riov[2] = { { &r, sizeof r }, { buf, sizeof buf - 1 } };
        struct msghdr rm = { .msg_iov = riov, .msg_iovlen = 2 };
        ssize_t k = recvmsg(app_end, &rm, MSG_DONTWAIT);
        if (k < (ssize_t)sizeof r) return found;
        size_t pl = (size_t)k - sizeof r;
        for (size_t i = 0; i < pl; i++) if (!buf[i]) buf[i] = ' ';
        buf[pl] = 0;
        if (r.op == BOP_EVENT && strstr(buf, needle)) found = 1;
    }
}

/* the next reply (not an event) that is already waiting: its status, payload in got */
static int read_reply(void) {
    for (;;) {
        BrokerHdr r;
        struct iovec iov[2] = { { &r, sizeof r }, { got, sizeof got - 1 } };
        struct msghdr m = { .msg_iov = iov, .msg_iovlen = 2 };
        ssize_t k = recvmsg(app_end, &m, MSG_DONTWAIT);
        if (k < (ssize_t)sizeof r) { got[0] = 0; return got_status = -1; }
        got[k - sizeof r] = 0;
        if (r.op != BOP_EVENT) return got_status = r.status;
    }
}

static int denied_with(const char *code) { return got_status == BST_DENIED && lerr_has(got, code); }

static FwStore *store;
static void restrict_app(const char *fwid, uint32_t flags) {
    uint32_t before = fw_restricted(store, fwid);
    fw_set_restricted(store, fwid, flags);
    restrict_changed(fwid, before, fw_restricted(store, fwid));
}

static uint32_t local_added;
static void local_hook(uint32_t added) { local_added |= added; }

/* Hands (hands/hands.h) and the clipboard's secret mark (term.c): not under test here; no agent is connected */
int hands_injecting(void) { return 0; }
int hands_active(void) { return 0; }
static int agent_owns;                  /* the paste gesture's test sets it */
int hands_agent_owns_input(void) { return agent_owns; }
int term_clipboard_sensitive(void) { return 0; }

/* ---- Hands: an isolated app settling after an agent's input (brokersrv_hands_settle, BOP_HANDS_MARKS "ack N") ---- */
static double mono(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
/* the fake app's side: waits for the next "hands-sync" event (at most ms) and returns its number, 0 none */
static uint32_t app_sync_seq(int ms) {
    for (double until = mono() + ms / 1000.0; mono() < until;) {
        struct pollfd p = { .fd = app_end, .events = POLLIN };
        if (poll(&p, 1, 20) <= 0) continue;
        BrokerHdr r;
        char buf[512];
        struct iovec riov[2] = { { &r, sizeof r }, { buf, sizeof buf - 1 } };
        struct msghdr rm = { .msg_iov = riov, .msg_iovlen = 2 };
        ssize_t k = recvmsg(app_end, &rm, MSG_DONTWAIT);
        if (k < (ssize_t)sizeof r) continue;
        buf[k - sizeof r] = 0;
        if (r.op == BOP_EVENT && !strcmp(buf, "hands-sync")) { const char *q = strstr(buf + 11, "\"seq\":"); return q ? (uint32_t)atoi(q + 6) : 0; }
    }
    return 0;
}
static void app_send(const char *msg) {
    BrokerHdr h = { .reqid = next_req++, .op = BOP_HANDS_MARKS, .status = BROKER_REQ, .len = (uint32_t)strlen(msg) };
    struct iovec iov[2] = { { &h, sizeof h }, { (void *)msg, strlen(msg) } };
    struct msghdr m = { .msg_iov = iov, .msg_iovlen = 2 };
    if (sendmsg(app_end, &m, MSG_NOSIGNAL) < 0) {}
}
/* a fake app process that answers the next sync with "ack N" (or "busy N"), then reads its reply and ends */
static pid_t app_answers(const char *word) {
    pid_t c = fork();
    if (c == 0) {
        uint32_t seq = app_sync_seq(3000);
        char msg[32];
        snprintf(msg, sizeof msg, "%s %u", word, seq);
        if (seq) app_send(msg);
        struct pollfd p = { .fd = app_end, .events = POLLIN };
        poll(&p, 1, 1000);
        _exit(seq ? 0 : 1);
    }
    return c;
}
static void hands_settle_tests(void) {
    int apps0 = brokersrv_count();
    check(brokersrv_hands_settle(4242, 200) == 0, "settle: no agent input since the last ack: settled at once, nothing sent");
    check(brokersrv_hands_settle(999, 200) == 0, "settle: not an isolated app's pid: nothing to wait for");
    /* an app that acks */
    brokersrv_hands_touch();
    pid_t c = app_answers("ack");
    double t0 = mono();
    int r = brokersrv_hands_settle(4242, 2000);
    int st = 1;
    waitpid(c, &st, 0);
    check(r == 0 && mono() - t0 < 1.5 && WIFEXITED(st) && WEXITSTATUS(st) == 0, "settle: the app acks the sync it was sent: settled");
    /* busy: refused at once, and the next action sends a new sync */
    brokersrv_hands_touch();
    c = app_answers("busy");
    t0 = mono();
    r = brokersrv_hands_settle(4242, 2000);
    waitpid(c, &st, 0);
    check(r == -1 && mono() - t0 < 1.5, "settle: \"busy N\" (input or work still pending) is not settled: refused");
    c = app_answers("ack");
    r = brokersrv_hands_settle(4242, 2000);
    waitpid(c, &st, 0);
    check(r == 0, "settle: after busy, the next action asks again with a new sync, and its ack settles");
    /* a fake app that never acks: the compositor waits once, at most the timeout, then refuses at once */
    brokersrv_hands_touch();
    t0 = mono();
    r = brokersrv_hands_settle(4242, 150);
    double took = mono() - t0;
    uint32_t seq = app_sync_seq(200);
    check(r == -1 && took >= 0.12 && took < 0.6 && seq > 0, "settle: an app that never acks: refused after the timeout (not waiting forever)");
    t0 = mono();
    r = brokersrv_hands_settle(4242, 150);
    check(r == -1 && mono() - t0 < 0.05 && app_sync_seq(50) == 0, "settle: still owing that ack: refused at once, no new wait or sync");
    char wrong[32];
    snprintf(wrong, sizeof wrong, "ack %u", seq + 1);
    app_send(wrong);
    check(brokersrv_hands_settle(4242, 150) == -1, "settle: an ack of a number never sent settles nothing");
    char late[32];
    snprintf(late, sizeof late, "ack %u", seq);
    app_send(late);
    check(brokersrv_hands_settle(4242, 150) == 0, "settle: its late ack of that sync, already waiting, settles it");
    /* a poll's revents gone stale after a settle read the socket: dispatch must not block on an empty socket */
    while (read_reply() != -1) {}
    struct pollfd pfd[8];
    int n = brokersrv_pollfds(pfd, 8);
    for (int i = 0; i < n; i++) pfd[i].revents = pfd[i].fd == srv_end ? POLLIN : 0;
    alarm(5);                               /* a blocking read would hang here: the test dies instead of passing */
    t0 = mono();
    brokersrv_dispatch(pfd, n);
    alarm(0);
    check(mono() - t0 < 0.5 && brokersrv_count() == apps0, "dispatch: POLLIN on an empty socket (stale after a settle) neither blocks nor drops the app");
}

int main(void) {
    char home[] = "/tmp/broker-restrict-XXXXXX";
    if (!mkdtemp(home)) { perror("mkdtemp"); return 1; }
    setenv("HOME", home, 1);
    perm_init(home);
    store = fw_store_new();
    restrict_set_store(store);
    restrict_set_local_hook(local_hook);

    int sv[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv)) { perror("socketpair"); return 1; }
    app_end = sv[0]; srv_end = sv[1];
    brokersrv_add(srv_end, "game", 4242);
    brokersrv_set_vault(srv_end, 0);                    /* lets the test reach the FIDO op too */
    const char *perms_on[] = { "camera", "microphone", "clipboard", "usb", "files", "screen", "bluetooth", "notifications" };
    for (size_t i = 0; i < sizeof perms_on / sizeof *perms_on; i++) perm_set("game", (Perm)perm_from_name(perms_on[i]), PERM_ALLOW);

    /* ---- clipboard ---- */
    check(call(BOP_COMPANION, NULL, 0) && got_status == BST_DENIED && !spawned, "companion: an app from the home folder is refused, nothing started");
    check(call(BOP_STATUS, "{}", 2) && got_status == BST_DENIED, "status item: refused without the permission");
    /* lord.fs.watch has no broker operation (docs/DESKTOP-ICONS.md 5.1): any op outside the closed list is an error */
    check(call(99, "Desktop", 7) && got_status == BST_ERROR && got_len == 0, "fs.watch: an op outside the broker's list is refused");
    check(call(BOP_CLIP_GET, NULL, 0) && got_status == BST_OK && !strcmp(got, "clipboard text"), "clipboard: read with the permission");
    restrict_app("lpk:game", FW_R_NO_CLIPBOARD);
    check(call(BOP_CLIP_GET, NULL, 0) && denied_with("fw.restricted.clipboard"), "clipboard: no-clipboard refuses it with fw.restricted.clipboard");
    check(strstr(got, "app=game") != NULL, "clipboard: the code line names the app");
    restrict_app("lpk:game", 0);

    /* ---- permissions: refused without a prompt ---- */
    for (size_t i = 0; i < sizeof perms_on / sizeof *perms_on; i++) {
        Perm p = (Perm)perm_from_name(perms_on[i]);
        uint32_t f = restrict_flag_of(p);
        char what[128];
        CALLS(BOP_PERM, perms_on[i]);
        snprintf(what, sizeof what, "permission %s: granted without a restriction", perms_on[i]);
        check(got_status == BST_OK && got[0] == '1', what);
        restrict_app("lpk:game", f);
        CALLS(BOP_PERM, perms_on[i]);
        snprintf(what, sizeof what, "permission %s: restricted → \"0\" with %s, no prompt", perms_on[i], restrict_code(f));
        check(got_status == BST_OK && got[0] == '0' && lerr_has(got + 2, restrict_code(f)) && !has_event("prompt"), what);
        perm_set("game", p, PERM_ASK);               /* never asked: still no prompt */
        CALLS(BOP_PERM, perms_on[i]);
        snprintf(what, sizeof what, "permission %s: restricted and never asked → no prompt either", perms_on[i]);
        check(got[0] == '0' && !has_event("prompt"), what);
        perm_set("game", p, PERM_ALLOW);
        restrict_app("lpk:game", 0);
    }

    /* a prompt answered "allow" after the app was restricted meanwhile still gets "0" */
    perm_set("game", PERM_CAMERA, PERM_ASK);
    CALLS(BOP_PERM, "camera");
    unsigned ui = 0;
    for (int i = 0; i < nevs; i++) { const char *q = strstr(evs[i], "\"reqid\":"); if (strstr(evs[i], "prompt") && q) ui = (unsigned)strtoul(q + 8, NULL, 10); }
    check(ui != 0, "camera: without a restriction an undecided permission prompts");
    restrict_app("lpk:game", FW_R_NO_CAMERA);
    brokersrv_resolve(ui, 1);
    read_reply();
    check(got[0] == '0', "camera: a prompt allowed after the restriction still answers \"0\"");
    restrict_app("lpk:game", 0);
    perm_set("game", PERM_CAMERA, PERM_ALLOW);

    /* ---- device indicator ---- */
    CALLS(BOP_DEVICE, "camera 1");
    check(has_event("\"kind\":\"camera\",\"on\":true"), "camera: the indicator lights with the permission");
    restrict_app("lpk:game", FW_R_NO_CAMERA);
    CALLS(BOP_DEVICE, "camera 1");
    check(!has_event("\"kind\":\"camera\",\"on\":true"), "camera: a restricted app cannot light the camera indicator");
    restrict_app("lpk:game", 0);

    /* ---- microphone, and live revocation ---- */
    check(call(BOP_MIC, "1", 1) && got_status == BST_OK, "microphone: the ring is handed over with the permission");
    int closed0 = mics_closed;
    app_event("");                                   /* drain */
    restrict_app("lpk:game", FW_R_NO_MIC);
    check(mics_closed == closed0 + 1, "microphone: restricting the running app closes its stream now");
    check(app_event("revoke {\"perm\":\"microphone\"}"), "microphone: the app is told (revoke event)");
    nevs = 0; brokersrv_events(collect_events);
    check(has_event("\"kind\":\"microphone\",\"on\":false"), "microphone: the indicator goes off");
    check(call(BOP_MIC, "1", 1) && denied_with("fw.restricted.microphone"), "microphone: no-mic refuses it with fw.restricted.microphone");
    restrict_app("lpk:game", 0);

    /* ---- camera, and live revocation ---- */
    check(CALLS(BOP_CAMERA, "list") && strstr(got, "video9"), "camera: listed with the permission");
    restrict_app("lpk:game", FW_R_NO_CAMERA);
    check(CALLS(BOP_CAMERA, "list") && !strcmp(got, "[]"), "camera: a restricted app sees no cameras");
    check(CALLS(BOP_CAMERA, "open /dev/video9 640 480") && denied_with("fw.restricted.camera"), "camera: no-camera refuses open with fw.restricted.camera");
    /* LordOS Studio's camera is a camera like any other: the same restriction, before any helper starts */
    check(CALLS(BOP_CAMERA, "open studio 1280 720") && denied_with("fw.restricted.camera") && studio_spawns == 0,
          "camera: no-camera refuses LordOS Studio's camera too");
    restrict_app("lpk:game", 0);
    check(CALLS(BOP_CAMERA, "open studio 1280 720") && got_status == BST_OK && studio_spawns == 1, "camera: LordOS Studio's camera opens through lord-studio");
    {
        int st_sid = atoi(got), st_closed = srcs_closed;
        restrict_app("lpk:game", FW_R_NO_CAMERA);
        check(srcs_closed == st_closed + 1 && !media_src_get(st_sid), "camera: restricting the app ends its LordOS Studio stream now");
        restrict_app("lpk:game", 0);
        app_event("");
    }
    check(CALLS(BOP_CAMERA, "open studiox 1280 720") && got_status == BST_ERROR && studio_spawns == 1, "camera: only the exact name \"studio\"");
    check(CALLS(BOP_CAMERA, "open /dev/video9 640 480") && got_status == BST_OK, "camera: opens without the restriction");
    int sid = atoi(got);
    int sclosed0 = srcs_closed;
    app_event("");
    restrict_app("lpk:game", FW_R_NO_CAMERA);
    check(srcs_closed == sclosed0 + 1 && !media_src_get(sid), "camera: restricting the running app ends its stream now");
    char needle[64];
    snprintf(needle, sizeof needle, "closed %d revoked", sid);
    check(app_event(needle), "camera: the app gets \"closed … revoked\"");
    restrict_app("lpk:game", 0);

    /* ---- Hands: the camera and the microphone are never turned on by an AI agent's input (2026-12-04) ---- */
    {
        agent_owns = 1;
        int sp0 = studio_spawns;
        check(CALLS(BOP_CAMERA, "open /dev/video9 640 480") && denied_with("hands.refused"), "hands: an agent's input opens no camera");
        check(CALLS(BOP_CAMERA, "open studio 1280 720") && denied_with("hands.refused") && studio_spawns == sp0, "hands: nor LordOS Studio's camera");
        check(call(BOP_MIC, "1", 1) && denied_with("hands.refused"), "hands: nor the microphone");
        check(CALLS(BOP_CAMERA, "list") && strstr(got, "video9"), "hands: the list of cameras is still answered");
        agent_owns = 0;
        check(CALLS(BOP_CAMERA, "open /dev/video9 640 480") && got_status == BST_OK, "hands: the person's own input opens the camera");
        int hsid = atoi(got);
        char hc[64];
        agent_owns = 1;
        snprintf(hc, sizeof hc, "photo %d 0 shot.jpg", hsid);
        check(CALLS(BOP_CAMERA, hc) && denied_with("hands.refused") && !has_event("shot.jpg"), "hands: an agent's input takes no photo of a camera the person opened");
        snprintf(hc, sizeof hc, "record %d 0 1 clip.mp4", hsid);
        check(CALLS(BOP_CAMERA, hc) && denied_with("hands.refused"), "hands: nor starts a video");
        check(call(BOP_MIC, "0", 1) && got_status == BST_OK, "hands: letting go of the microphone is never refused");
        snprintf(hc, sizeof hc, "close %d", hsid);
        check(CALLS(BOP_CAMERA, hc) && got_status == BST_OK, "hands: nor closing a camera");
        agent_owns = 0;
        check(call(BOP_MIC, "1", 1) && got_status == BST_OK, "hands: the person's own input turns the microphone on");
        call(BOP_MIC, "0", 1);
        app_event("");
    }

    /* ---- files: the picker and the camera's save dialog ---- */
    check(call(BOP_PICK, "0\0x.txt", 7) == 0 && has_event("pick"), "files: the picker opens without the restriction");
    unsigned pick = 0;
    for (int i = 0; i < nevs; i++) { const char *q = strstr(evs[i], "\"reqid\":"); if (strstr(evs[i], "pick") && q) pick = (unsigned)strtoul(q + 8, NULL, 10); }
    restrict_app("lpk:game", FW_R_NO_FILES);
    char picked[600];
    snprintf(picked, sizeof picked, "%s/picked.txt", home);
    { int f = open(picked, O_WRONLY | O_CREAT | O_TRUNC, 0644); if (f >= 0) close(f); }
    brokersrv_pick_result(pick, picked);
    read_reply();
    check(got_status == BST_DENIED, "files: a file picked after the restriction is not handed over");
    check(call(BOP_PICK, "0\0x.txt", 7) && denied_with("fw.restricted.files"), "files: no-files refuses the picker with fw.restricted.files");
    check(!has_event("pick"), "files: and no dialog is shown");
    restrict_app("lpk:game", 0);
    CALLS(BOP_CAMERA, "open /dev/video9 640 480");
    sid = atoi(got);
    restrict_app("lpk:game", FW_R_NO_FILES);
    char ph[64];
    snprintf(ph, sizeof ph, "photo %d 0 shot.jpg", sid);
    check(CALLS(BOP_CAMERA, ph) && denied_with("fw.restricted.files"), "files: no-files refuses saving a camera photo");
    restrict_app("lpk:game", 0);
    snprintf(ph, sizeof ph, "close %d", sid);
    CALLS(BOP_CAMERA, ph);

    /* ---- what is picked is what is opened: something put in its place meanwhile isn't ---- */
    {
        char rh[PATH_MAX], victim[PATH_MAX + 40], pick_[PATH_MAX + 40], dir[PATH_MAX + 40], vdir[PATH_MAX + 40];
        struct stat st;
        if (!realpath(home, rh)) return 1;
        fsops_init(rh, "nobody-here");
        snprintf(victim, sizeof victim, "%s/victim.txt", rh);
        snprintf(pick_, sizeof pick_, "%s/chosen.txt", rh);
        #define FILL(p, t) do { int f_ = __real_open(p, O_WRONLY | O_CREAT | O_TRUNC, 0600); if (write(f_, t, strlen(t)) < 0) fails++; close(f_); } while (0)
        FILL(victim, "precious"); FILL(pick_, "old text");
        int f = brokersrv_open_picked(pick_, 1);
        check(f >= 0 && !fstat(f, &st) && st.st_size == 0 && write(f, "new", 3) == 3, "picked: a file saved over is emptied and written");
        close(f);
        f = brokersrv_open_picked(pick_, 0);
        char b[16] = "";
        check(f >= 0 && read(f, b, 15) == 3 && !strcmp(b, "new"), "picked: and read");
        close(f);
        for (int save = 0; save < 2; save++) {
            snprintf(swap_before, sizeof swap_before, "%s", pick_);
            swap_to = victim;
            f = brokersrv_open_picked(pick_, save);
            check(f < 0 && !stat(victim, &st) && st.st_size == 8, save ? "picked: a link put in its place doesn't empty another file" : "picked: nor hands it over to be read");
            if (f >= 0) close(f);
            unlink(pick_); FILL(pick_, "old text"); FILL(victim, "precious");
        }
        snprintf(swap_before, sizeof swap_before, "%s", pick_);
        swap_to = "fifo";
        f = brokersrv_open_picked(pick_, 0);
        check(f < 0, "picked: a FIFO put in its place is refused, and holds nobody");
        unlink(pick_);
        /* a folder on the way */
        snprintf(dir, sizeof dir, "%s/folder", rh); snprintf(vdir, sizeof vdir, "%s/other", rh); snprintf(swap_kept, sizeof swap_kept, "%s/folder-away", rh);
        mkdir(dir, 0700); mkdir(vdir, 0700);
        snprintf(pick_, sizeof pick_, "%s/other/a.txt", rh); FILL(pick_, "precious");
        snprintf(pick_, sizeof pick_, "%s/folder/a.txt", rh); FILL(pick_, "old");
        snprintf(swap_before, sizeof swap_before, "%s", pick_);
        swap_to = vdir; swap_dir = dir;
        f = brokersrv_open_picked(pick_, 1);
        swap_dir = NULL;
        snprintf(pick_, sizeof pick_, "%s/other/a.txt", rh);
        check(f < 0 && !stat(pick_, &st) && st.st_size == 8, "picked: nor a folder on its way turned into a link");
        if (f >= 0) close(f);
        /* a new one, a link the person picked, and what nobody writes */
        snprintf(pick_, sizeof pick_, "%s/brand-new.txt", rh);
        f = brokersrv_open_picked(pick_, 1);
        check(f >= 0, "picked: a new file");
        close(f);
        snprintf(pick_, sizeof pick_, "%s/link", rh);
        check(!symlink(victim, pick_) && (f = brokersrv_open_picked(pick_, 0)) >= 0, "picked: a link that was there is followed to the file it names");
        close(f);
        f = brokersrv_open_picked(pick_, 1);
        check(f < 0 && !stat(victim, &st) && st.st_size == 8, "picked: but saving doesn't follow it, and the file it names keeps its text");
        if (f >= 0) close(f);
        snprintf(pick_, sizeof pick_, "%s/.config", rh); mkdir(pick_, 0700);
        snprintf(pick_, sizeof pick_, "%s/.config/autostart", rh); mkdir(pick_, 0700);
        snprintf(pick_, sizeof pick_, "%s/.config/autostart/x.desktop", rh);
        check(brokersrv_open_picked(pick_, 1) == -1 && stat(pick_, &st), "picked: a protected place isn't written");
        /* the same with ~/.config moved elsewhere and a link left in its place */
        snprintf(dir, sizeof dir, "%s/.config", rh); snprintf(vdir, sizeof vdir, "%s/moved-config", rh);
        check(!rename(dir, vdir) && !symlink(vdir, dir), "picked: (~/.config behind a link)");
        check(brokersrv_open_picked(pick_, 1) == -1 && stat(pick_, &st), "picked: nor by the name it goes by");
        snprintf(pick_, sizeof pick_, "%s/moved-config/autostart/x.desktop", rh);
        check(brokersrv_open_picked(pick_, 1) == -1 && stat(pick_, &st), "picked: nor by its real one");
    }

    /* ---- the Passwords vault (AGENTS.md "Passwords on a .kdbx", K2, K3) ---- */
    {
        char real[PATH_MAX], v[900], l[900];
        snprintf(v, sizeof v, "%s/vault.kdbx", home);
        snprintf(l, sizeof l, "%s/other-name", home);
        { int f = open(v, O_WRONLY | O_CREAT | O_TRUNC, 0644); if (f >= 0) { if (write(f, "vault", 5) != 5) fails++; close(f); } }
        fsops_init(home, "nobody-here");
        fsops_protect_file(FSOPS_PF_VAULT, v);
        check(symlink(v, l) == 0, "vault: a link to it");
        for (int save = 0; save < 2; save++) for (int i = 0; i < 2; i++) {
            check(call(BOP_PICK, save ? "1\0x.txt" : "0\0x.txt", 7) == 0 && has_event("pick"), "vault: the picker opens");
            unsigned id = 0;
            for (int q = 0; q < nevs; q++) { const char *w = strstr(evs[q], "\"reqid\":"); if (strstr(evs[q], "pick") && w) id = (unsigned)strtoul(w + 8, NULL, 10); }
            brokersrv_pick_result(id, i ? l : v);
            read_reply();
            check(got_status == BST_DENIED, "vault: not handed over to an app, picked by its name or through a link");
        }
        struct stat st;
        check(!stat(v, &st) && st.st_size == 5, "vault: and saving over it didn't empty it");
        snprintf(real, sizeof real, "%s/vault.kdbx.lordos-tmp", home);
        check(brokersrv_open_picked(real, 1) == -1 && access(real, F_OK), "vault: nor its temporary");
        /* put in the place of what was picked, under another name of the same file */
        snprintf(real, sizeof real, "%s/chosen-one", home);
        { int f = open(real, O_WRONLY | O_CREAT, 0600); close(f); }
        char rr[PATH_MAX];
        if (!realpath(real, rr)) fails++;
        snprintf(swap_before, sizeof swap_before, "%s", rr);
        swap_to = "hard"; swap_hard = v;
        check(brokersrv_open_picked(real, 1) == -1 && !stat(v, &st) && st.st_size == 5, "vault: nor another name of it, put there meanwhile");
        vplace_init(home, "nobody-here", NULL);
        check(call(BOP_VAULT_PLACE, "suggested\0Folder\0a.kdbx", 23) && ((got_status == BST_OK && strstr(got, "\"to\":")) || (got_status == BST_ERROR && !strcmp(got, "temp"))), "vault: Passwords gets a number for a place, or why not (a home in /tmp)");
        check(!strstr(got, home), "vault: and no path");
        check(call(BOP_VAULT_PLACE, "read\0/etc/passwd", 16) && got_status == BST_ERROR, "vault: nothing else can be asked");
        check(brokersrv_hands_refuses(BOP_VAULT_PLACE, 1, 1, 0) && !brokersrv_hands_refuses(BOP_VAULT_PLACE, 0, 0, 0), "vault: never on an AI agent's input");
        fsops_protect_file(FSOPS_PF_VAULT, "");
    }

    /* ---- USB (the FIDO2 key of Passwords) ---- */
    check(call(BOP_VAULT_FIDO, NULL, 0) && got_status == BST_OK && !strcmp(got, "test key"), "usb: the key is attached with the permission");
    restrict_app("lpk:game", FW_R_NO_USB);
    check(call(BOP_VAULT_FIDO, NULL, 0) && denied_with("fw.restricted.usb"), "usb: no-usb refuses it with fw.restricted.usb");
    restrict_app("lpk:game", 0);

    /* ---- other apps and ids ---- */
    restrict_app("lpk:other", FW_R_ALL);
    check(call(BOP_CLIP_GET, NULL, 0) && got_status == BST_OK, "another app's restriction does not touch this one");
    restrict_app("lpk:other", 0);
    check(restrict_perm_pkg("game", PERM_CAMERA) == PERM_ALLOW, "restrict_perm_pkg: the permission when not restricted");
    restrict_app("lpk:game", FW_R_NO_CAMERA);
    check(restrict_perm_pkg("game", PERM_CAMERA) == PERM_DENY, "restrict_perm_pkg: DENY when restricted, over an allow");
    restrict_app("lpk:game", 0);

    /* ---- built-in apps: firewall id "lordos" (js_media.c) ---- */
    check(!restrict_blocks("lordos", FW_R_NO_CAMERA), "lordos: not restricted by default");
    restrict_app("lordos", FW_R_NO_CAMERA | FW_R_NO_MIC);
    check(restrict_blocks("lordos", FW_R_NO_CAMERA) && restrict_blocks("lordos", FW_R_NO_MIC) && !restrict_blocks("lordos", FW_R_NO_SCREEN),
          "lordos: js_media.c sees exactly the restrictions set");
    check(local_added == (FW_R_NO_CAMERA | FW_R_NO_MIC), "lordos: the live hook gets what was just added (stops camera and recordings)");
    local_added = 0;
    restrict_app("lordos", FW_R_NO_CAMERA | FW_R_NO_MIC | FW_R_NO_SCREEN);
    check(local_added == FW_R_NO_SCREEN, "lordos: only the new restriction is passed on");
    restrict_app("lordos", 0);
    check(!restrict_blocks_pkg("lordos", FW_R_NO_CAMERA), "a package named \"lordos\" is lpk:lordos, not the built-in apps");
    restrict_set_store(NULL);
    check(!restrict_blocks("lpk:game", FW_R_NO_CAMERA), "no store: no restrictions (and no crash)");

    char cmd[600];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", home);
    if (system(cmd)) {}
    fw_store_free(store);
    /* Hands: an AI agent's input (as long as it owns the input) is never a paste gesture of the person's */
    {
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        double now = (double)ts.tv_sec + ts.tv_nsec / 1e9;
        agent_owns = 1;
        brokersrv_paste_gesture("mail");
        check(!bclip_paste_take("mail", now), "an agent's Ctrl+V is no paste gesture (it owns the input)");
        agent_owns = 0;
        brokersrv_paste_gesture("mail");
        check(bclip_paste_take("mail", now + 0.1), "the person's Ctrl+V is one");
    }
    hands_settle_tests();

    /* ---- Hands' events bus: what an app may tell it (BOP_HANDS_EVENT, hands/handsapp.c) ---- */
    {
        int old_app = app_end, old_srv = srv_end, hv[2];
        check(call(BOP_HANDS_EVENT, "sync-finished acct=0", 20) && got_status == BST_DENIED, "hands event: an app that isn't a system app is refused");
        brokersrv_set_system(srv_end);
        handsev_enable(1);
        check(call(BOP_HANDS_EVENT, "sync-finished acct=0", 20) && got_status == BST_DENIED, "hands event: a system app with no vocabulary is refused");
        if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, hv)) { perror("socketpair"); return 1; }
        app_end = hv[0]; srv_end = hv[1];
        brokersrv_add(srv_end, "mail", 4343);
        check(call(BOP_HANDS_EVENT, "sync-finished acct=0", 20) && got_status == BST_DENIED, "hands event: \"mail\" from outside the system packages is refused");
        brokersrv_set_system(srv_end);
        handsev_enable(0);
        check(call(BOP_HANDS_EVENT, "sync-finished acct=0", 20) && got_status == BST_OK && got_len == 3 && !memcmp(got, "off", 3), "hands event: Hands not recording → \"off\", nothing kept");
        check(call(BOP_HANDS_EVENT, "anything at all", 15) && got_status == BST_OK && got_len == 3, "hands event: while off nothing is even looked at");
        handsev_enable(1);
        unsigned long long before = handsev_last();
        check(call(BOP_HANDS_EVENT, "sync-finished acct=0", 20) && got_status == BST_OK && got_len == 2 && !memcmp(got, "on", 2), "hands event: recorded → \"on\"");
        char *js = handsev_since(before, 0);
        check(js && strstr(js, "\"src\":\"mail\",\"kind\":\"sync-finished\",\"detail\":\"acct=0\""), "hands event: the source is the connection's own id");
        free(js);
        before = handsev_last();
        check(call(BOP_HANDS_EVENT, "sync-failed acct=ana@example.com", 32) && got_status == BST_DENIED, "hands event: an address where a number goes is refused");
        check(call(BOP_HANDS_EVENT, "subject Hello", 13) && got_status == BST_DENIED, "hands event: a kind outside Mail's table is refused");
        check(call(BOP_HANDS_EVENT, "folder-loaded count=1", 21) && got_status == BST_DENIED, "hands event: another app's kind is refused");
        check(call(BOP_HANDS_EVENT, NULL, 0) && got_status == BST_DENIED, "hands event: an empty message is refused");
        check(handsev_last() == before, "hands event: none of those reached the ring");
        check(call(BOP_HANDS_EVENT, "messages-deleted count=2,by=person", 34) && got_status == BST_OK, "hands event: by=person, the person's input last");
        js = handsev_since(before, 0);
        check(js && strstr(js, "count=2,by=person"), "hands event: recorded as the person's");
        free(js);
        check(call(BOP_HANDS_EVENT, "messages-deleted count=2,by=hands", 33) && got_status == BST_DENIED, "hands event: an app that says by=hands is refused");
        agent_owns = 1;
        before = handsev_last();
        check(call(BOP_HANDS_EVENT, "messages-deleted count=3,by=person", 34) && got_status == BST_OK && call(BOP_HANDS_EVENT, "compose-opened mode=new", 23) && got_status == BST_OK,
              "hands event: the agent's input last: taken");
        js = handsev_since(before, 0);
        check(js && strstr(js, "count=3,by=hands") && strstr(js, "mode=new,by=hands") && !strstr(js, "by=person"), "hands event: lord-server stamps by=hands, replacing person or adding it");
        free(js);
        check(call(BOP_HANDS_EVENT, "messages-deleted count=2,by=hands", 33) && got_status == BST_DENIED, "hands event: still refused from the app under the agent's input");
        agent_owns = 0;
        int oks = 0, limited = 0;
        for (int i = 0; i < 120; i++) { if (call(BOP_HANDS_EVENT, "draft-saved", 11) && got_status == BST_OK) oks++; else if (got_status == BST_ERROR) limited++; }
        check(oks >= 30 && oks <= 60 && limited >= 60, "hands event: a flood is limited per app");
        handsev_enable(0);
        close(hv[0]);
        app_end = old_app; srv_end = old_srv;
    }
    /* ---- the person's several vaults (AGENTS.md "Several vaults", V2; brokervaults.c) ---- */
    {
        int old_app = app_end, old_srv = srv_end, pv[2];
        #define V(s) call(BOP_VAULTS, s, sizeof(s) - 1)
        check(V("list") && got_status == BST_DENIED && !strstr(got, "Secret"), "vaults: another app gets no name");
        vplace_set_alone(1);
        check(V("cloud-accounts") && got_status == BST_DENIED && !strstr(got, "secret@") && V("cloud-on\0" "0\0" "a\0" "Passwords/v.kdbx") && got_status == BST_DENIED && !v_cloud[0], "vaults: nor an account, nor sends one anywhere");
        check(V("open\0" "1") && got_status == BST_DENIED && got_fd < 0 && !v_tag, "vaults: nor a channel");
        if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, pv)) { perror("socketpair"); return 1; }
        app_end = pv[0]; srv_end = pv[1];
        brokersrv_add(srv_end, "passwords", 4344);
        check(V("list") && got_status == BST_DENIED, "vaults: nor one called \"passwords\" from outside the system packages");
        brokersrv_set_system(srv_end);
        check(V("list") && got_status == BST_DENIED, "vaults: nor one that was given no vault");
        brokersrv_set_vault(srv_end, 1);
        perm_set("passwords", PERM_USB, PERM_ALLOW);
        check(V("list") && got_status == BST_OK && strstr(got, "Secret name"), "vaults: Passwords gets the list");
        check(call(BOP_VAULT_FIDO, "1", 1) && got_status != BST_OK && !v_fido, "vaults: the key isn't lent to a vault it has no channel to");
        check(V("open\0" "1") && got_status == BST_OK && got_fd >= 0, "vaults: and the channel of one of it");
        if (got_fd >= 0) close(got_fd);
        check(call(BOP_VAULT_FIDO, "1", 1) && got_status == BST_OK && v_fido == 1 && !strcmp(got, "key of 1"), "vaults: with it, the key is that vault's");
        brokersrv_keys_changed();
        check(!app_event("vault-key"), "vaults: nobody is told of keys who hasn't asked");
        check(call(BOP_VAULT_FIDO, "state", 5) && got_status == BST_OK && !v_fido && !strcmp(got, "{\"keys\":0}"), "vaults: no key is plugged in");
        v_keys = 1;
        check(call(BOP_VAULT_FIDO, "state 1", 7) && got_status == BST_OK && v_fido == 1 && !strcmp(got, "{\"keys\":1,\"name\":\"A \\\"key\\\"\"}"), "vaults: one, by its product's name, and nothing else of it");
        v_keys = 2;
        check(call(BOP_VAULT_FIDO, "state", 5) && got_status == BST_OK && !strcmp(got, "{\"keys\":2}"), "vaults: two: which one isn't said");
        v_keys = 1; v_fido = 7;
        check(call(BOP_VAULT_FIDO, "state 2", 7) && got_status != BST_OK && call(BOP_VAULT_FIDO, "statex", 6) && got_status != BST_OK && call(BOP_VAULT_FIDO, "state 1x", 8) && got_status != BST_OK && v_fido == 7, "vaults: not for one it has no channel to, nor half asked");
        vplace_set_alone(0);
        check(call(BOP_VAULT_FIDO, "state", 5) && got_status == BST_DENIED && v_fido == 7, "vaults: nor while a remote viewer is here");
        vplace_set_alone(1);
        agent_owns = 1;
        check(call(BOP_VAULT_FIDO, "state", 5) && got_status == BST_DENIED && v_fido == 7, "vaults: nor to an agent");
        agent_owns = 0;
        brokersrv_keys_changed();
        check(app_event("vault-key"), "vaults: it is told when a key comes or goes");
        check(V("pipe\0" "1\0" "0") && got_status == BST_OK && !strcmp(got, "77") && got_fd < 0 && v_piped == 10, "vaults: a pipe between two of its own: a number, and no end of it");
        v_piped = -1;
        check(V("pipe\0" "1\0" "2") && got_status == BST_ERROR && V("pipe\0" "2\0" "0") && got_status == BST_ERROR && v_piped == -1, "vaults: not with one it has no channel to");
        check(V("pipe\0" "1\0" "1") && got_status == BST_ERROR && V("pipe\0" "1\0" "x") && got_status == BST_ERROR && V("pipe\0" "1") && got_status == BST_ERROR && v_piped == -1, "vaults: nor with itself, nor half asked");
        check(V("open\0" "3") && got_status == BST_ERROR && !strcmp(got, "vaults.many") && got_fd < 0, "vaults: eight are open: said");
        check(V("open\0" "9") && got_status == BST_ERROR && got_fd < 0, "vaults: one that isn't there");
        check(V("open\0" "0") && got_status == BST_ERROR && got_fd < 0, "vaults: the first one's isn't given here");
        check(V("open\0" "01") && got_status == BST_ERROR && V("open\0" "1x") && got_status == BST_ERROR && V("open\0") && got_status == BST_ERROR, "vaults: a number, or nothing");
        check(V("read\0" "1") && got_status == BST_ERROR && V("open\0" "1\0" "/etc") && got_status == BST_ERROR && V("") && got_status == BST_ERROR, "vaults: nothing else can be asked");
        /* in step with an account (V5) */
        check(V("cloud-accounts") && got_status == BST_OK && strstr(got, "secret@example.test"), "vaults: Passwords gets the accounts, to choose");
        check(V("cloud-on\0" "1\0" "a\0" "Passwords/v.kdbx") && got_status == BST_OK && !strcmp(v_cloud, "on 1 a Passwords/v.kdbx"), "vaults: one goes to the account the person chose");
        check(V("cloud-on\0" "1\0" "gone\0" "v.kdbx") && got_status == BST_ERROR && !strcmp(got, "removed"), "vaults: or why not");
        check(V("cloud-do\0" "1\0" "send\0" "ab") && got_status == BST_OK && !strcmp(v_cloud, "do 1 send ab") && V("cloud-off\0" "1") && got_status == BST_OK && !strcmp(v_cloud, "off 1"), "vaults: and what they answer");
        check(V("cloud-fetch\0" "a\0" "v.kdbx\0" "Passwords") && got_status == BST_OK && !strcmp(v_cloud, "fetch a v.kdbx Passwords"), "vaults: one that another computer sends");
        check(V("cloud-fetch\0" "a\0" "w.kdbx\0" "Passwords") && got_status == BST_ERROR && !strcmp(got, "busy") && !app_event("vault-came"), "vaults: one at a time, and nothing is said until it comes");
        if (v_came) v_came(NULL, "{\"to\":7}");
        brokervaults_tick();
        check(app_event("vault-came"), "vaults: then it is told");
        v_cloud[0] = 0;
        check(V("cloud-x\0" "1") && got_status == BST_ERROR && V("cloud-on\0" "1\0" "a") && got_status == BST_ERROR && V("cloud-off\0" "x") && got_status == BST_ERROR && !v_cloud[0], "vaults: nothing else, nor half asked");
        #define CLOUD_NONE (V("cloud-accounts") && got_status == BST_DENIED && !strstr(got, "secret@") && V("cloud-on\0" "1\0" "a\0" "v.kdbx") && got_status == BST_DENIED && V("cloud-off\0" "1") && got_status == BST_DENIED \
            && V("cloud-do\0" "1\0" "use\0" "ab") && got_status == BST_DENIED && V("cloud-fetch\0" "a\0" "v.kdbx\0" "P") && got_status == BST_DENIED && !v_cloud[0])
        vplace_set_alone(0);
        check(CLOUD_NONE, "vaults: none of it while a remote viewer is here");
        vplace_set_alone(1);
        agent_owns = 1;
        check(CLOUD_NONE, "vaults: nor to an agent");
        v_tag = 40;
        check(V("list") && got_status == BST_DENIED && !strstr(got, "Secret"), "vaults: an AI agent's input gets no name");
        check(V("open\0" "2") && got_status == BST_DENIED && got_fd < 0 && v_tag == 40, "vaults: nor a channel");
        check(V("remove\0" "2\0" "1") && got_status == BST_DENIED && !v_removed && V("lock") && got_status == BST_DENIED && !v_locked, "vaults: nor changes the list");
        check(V("pipe\0" "1\0" "0") && got_status == BST_DENIED && v_piped == -1, "vaults: nor moves an item");
        check(V("left\0" "1") && got_status == BST_OK && v_left == 101, "vaults: only letting go of one");
        agent_owns = 0;
        check(call(BOP_VAULT_FIDO, "1", 1) && got_status != BST_OK, "vaults: closed, the key isn't its any more");
        check(V("remove\0" "2\0" "1") && got_status == BST_OK && v_removed == 21 && V("remove\0" "0\0" "0") && got_status == BST_ERROR && !strcmp(got, "main"), "vaults: one is taken out, never the first");
        check(V("lock") && got_status == BST_OK && v_locked == 1, "vaults: all of them are locked");
        close(pv[0]);
        app_end = old_app; srv_end = old_srv;
    }

    printf("%d/%d %s\n", total - fails, total, fails ? "FAILED" : "passed");
    return fails ? 1 : 0;
}
