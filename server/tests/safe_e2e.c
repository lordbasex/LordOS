/* safe_e2e.c — a session of lord-server's for safes, without a screen: the real root helper (admin.c), the real lord-vault and
 * the real safe/safe.c, driven by its arguments. tests/safe_e2e.sh runs it as root in a throwaway virtual machine. Never
 * installed. Linked with every object of lord-server but its main (mk/safe.mk), and safe_admin.c with its test hook.
 *
 *   safe-e2e <user> <command>...          each one is done when its request has ended; commands are words joined by "|"
 *     create|path|size|password[|keep]    create-key|path|size[|pin[|password]]
 *     open|path|way[|text]                close|path        info|path        list
 *     add|path|new password|proof way|text     add-key|path|new pin|proof way|text     remove|path|id|proof way|text
 *     recovery|path|proof way|text        closing|path|sleep|lock|idle
 *     shrink|path|new file|way[|text]     cancel  the last one asked
 *     moment|lock|sleep                   begin|<any of the above>  without waiting      wait|ms        until|file  it is there        settle  until none is running
 *     vault|JSON                          a request to lord-vault as lord-server's own code (Passwords' vault)
 *     root|<safe-open's argument>         rootclose|<safe-close's>      straight to the root helper
 *     rootact|<action>|<argument>         any other of its actions: safe-freeze, safe-thaw
 *     write|path|bytes                    this thread, lord-server's own, writes a file and waits for the disk: "wrote <ms> <errno>"
 *     waits|path                          whether lord-server keeps from writing there: "waits <0|1>"
 *     backup-to|folder                    starts Backups with that destination, by hand only      backup       a backup, to its end
 *     backup-begin                        without waiting         backup-wait     prints "backup <ok> <id> <bytes> <safesOpen>"
 *     restore|id|path|replace(0, 1)       into the home folder: prints "restored <files> <kept both> <replaced> <errors>"
 *     free|path                           what lord.fs says is there and free: "free <total> <free>", in MB
 *     copy|from|folder                    Files' own copy, to its end: "copied <ms> <errno>"
 *     save|file|bytes                     as an app saves (lord.fs.writeAsync), without waiting       saved     waits for it: "save <ok|refused|failed> after <ms> ms"
 *     die                                 as if lord-server were killed: nothing is closed
 *   At the end, safe_stop() as at sign-out. Prints each event: "<id> <what> <json>", and "<id> text" of what was asked.
 *   SAFE_GROWS=0: new safes of a fixed size and no smaller copies, as LordOS makes them until docs/ENCRYPTED-DISKS.md 18.10 is done
 *   SAFE_E2E_FLOOR=MB: the most a safe with little inside keeps free (safe/safegrow.c), to measure others
 *   SAFE_E2E_KILL=n: the root action kills itself (SIGKILL) after its step n (safe_admin.c). SAFE_E2E_STEPS=file: the last step it reached, on its disk
 *
 *   safe-e2e end <user> plain|certain     what lord-sessiond does once that session has ended (safe_end_all): "left <n>"
 *   safe-e2e look                         and to what a killed keeper left frozen
 *   safe-e2e count <hex>                  how many copies of each half of it are in all the memory (/proc/kcore), as root */
#include "admin.h"
#include "backup/backup.h"
#include "disk/safe_admin.h"
#include "disk/safe_end.h"
#include "fsasync.h"
#include "fsops.h"
#include "safe/safe.h"
#include "safe/safegrow.h"
#include "safe/safelist.h"
#include "safe/saferescue.h"
#include "safe/safewait.h"
#include "sec/json.h"
#include "vault/vclient.h"

#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <poll.h>
#include <pwd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>

int safe_grows = 1;
static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static int waiting;
static void say(int id, const char *what, const char *json) {
    printf("%d %s %s\n", id, what, json ? json : "");
    if (id == waiting && (!strcmp(what, "done") || !strcmp(what, "error"))) waiting = 0;
}
static int raw;
static void reply(int id, const char *kind, const char *text) {
    if (safe_admin_reply(id, kind, text)) return;
    printf("admin %d %s %s\n", id, kind, text);
    if (id == raw) raw = 0;
}
/* saves as an app makes them (lord.fs.writeAsync): one at a time, in progress while save_req > 0 */
static int save_req, saved, refused, save_bad;
static void save_refused(const char *why) { if (strstr(why, "fs.waiting") || strstr(why, "fs.growing")) refused++; else { save_bad++; printf("save: %s\n", why); } }
static void save_told(void *ud, int req, const char *json) {
    (void)ud;
    if (req != save_req) return;
    save_req = 0;
    if (json && !strcmp(json, "{\"ok\":true}")) saved++; else save_refused(json ? json : "no memory");
}
static void save_start(const char *path, const char *data, size_t n) {
    char e[256] = "";
    if ((save_req = fsasync_submit_write(path, data, n, e, sizeof e)) <= 0) { save_req = 0; save_refused(e); }
}

static void turn(void) {
    struct pollfd p[3] = { { admin_fd(), POLLIN, 0 }, { safe_fd(), POLLIN, 0 }, { fsasync_fd(), POLLIN, 0 } };
    double t = safe_timeout(now_ms());
    poll(p, 3, t >= 0 && t < 100 ? (int)t : 100);
    if (p[0].revents) admin_dispatch(reply);
    safe_dispatch();
    fsasync_dispatch(save_told, NULL);
    safe_tick(now_ms());
}

static int kill_step;
static const char *steps_to;
static void killer(int step) {
    if (steps_to) {
        char t[16];
        int n = snprintf(t, sizeof t, "%d\n", step), f = open(steps_to, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
        if (f >= 0) { if (write(f, t, (size_t)n) != n || fsync(f)) { /* only for whoever looks at where a cut fell */ } close(f); }
    }
    if (step == kill_step) kill(getpid(), SIGKILL);
}

/* what root says of the folders shared on the network, without Samba: SAFE_E2E_SHARES, one path */
static const char *shares_said;
void __real_fileshare_act_status(const AdminReq *r, const char *arg, size_t len);
void __wrap_fileshare_act_status(const AdminReq *r, const char *arg, size_t len);
void __wrap_fileshare_act_status(const AdminReq *r, const char *arg, size_t len) {
    const char *p = shares_said;
    if (!p) { __real_fileshare_act_status(r, arg, len); return; }
    admin_say("LOG", "fileshare {\"installed\":true,\"on\":true,\"active\":true,\"broken\":%s,\"devices\":\"recent\",\"passwords\":[]}", p[0] == '/' ? "false" : "true");
    if (p[0] == '/') admin_say("LOG", "share {\"name\":\"Shared\",\"owner\":\"ana\",\"mine\":true,\"access\":\"rw\",\"guests\":false,\"state\":\"ok\",\"path\":\"%s\",\"people\":{}}", p);
    admin_say("OK", "fileshare.saved");
}

static int count_key(const char *hex) {
    uint8_t want[64], *b = malloc((1 << 20) + 64);
    long n[2] = { 0, 0 };
    /* kept inverted here, so that this process doesn't count itself */
    for (int i = 0; i < 64; i++) { unsigned v; if (sscanf(hex + 2 * i, "%2x", &v) != 1) return 1; want[i] = (uint8_t)~v; }
    int fd = open("/proc/kcore", O_RDONLY);
    Elf64_Ehdr e;
    if (fd < 0 || pread(fd, &e, sizeof e, 0) != sizeof e) return 1;
    for (int i = 0; i < e.e_phnum; i++) {
        Elf64_Phdr p;
        if (pread(fd, &p, sizeof p, (off_t)(e.e_phoff + (uint64_t)i * e.e_phentsize)) != sizeof p || p.p_type != PT_LOAD) continue;
        if (p.p_paddr == (Elf64_Addr)-1 || p.p_filesz > (1ull << 40)) continue;     /* only the memory itself, once */
        for (uint64_t o = 0; o < p.p_filesz; o += 1 << 20) {
            size_t k = p.p_filesz - o < (1 << 20) + 32 ? (size_t)(p.p_filesz - o) : (1 << 20) + 32;
            ssize_t r = pread(fd, b, k, (off_t)(p.p_offset + o));
            for (ssize_t x = 0; x + 32 <= r && x < 1 << 20; x++) for (int h = 0; h < 2; h++) {
                if (b[x] != (uint8_t)~want[h * 32]) continue;
                int m = 1;
                while (m < 32 && b[x + m] == (uint8_t)~want[h * 32 + m]) m++;
                n[h] += m == 32;
            }
        }
        explicit_bzero(b, (1 << 20) + 64);
    }
    printf("%ld %ld\n", n[0], n[1]);
    return 0;
}

static int secret(SafeSecret *s, int n, const char *name, const char *text) { if (text && text[0]) s[n++] = (SafeSecret){ name, text, strlen(text) }; return n; }

/* what Backups says when it is done: with its real thread, its real list of open safes and its real status */
static double backup_since;
static void backup_done(int restore) {
    for (double e = now_ms() + 600000; now_ms() < e; turn()) {
        char *j = backup_status_json();
        JDoc d;
        if (!j || json_parse(j, strlen(j), &d, NULL, 0)) { free(j); continue; }
        const JVal *l = json_get(d.root, restore ? "restore" : "last");
        const char *st = json_str(d.root, "state");
        int end = st && !strcmp(st, "idle") && (restore ? json_bool(l, "done", 0) : json_num(l, "when", 0) > backup_since);
        if (end && restore) printf("restored %.0f %.0f %.0f %.0f %s\n", json_num(l, "files", 0), json_num(l, "keptBoth", 0), json_num(l, "replaced", 0), json_num(l, "errors", 0), json_str(l, "error"));
        else if (end) {
            const char *o = strstr(j, "\"safesOpen\":");
            backup_since = json_num(l, "when", 0);
            printf("backup %.0f %s %.0f %.*s\n", json_num(l, "ok", 0), json_str(l, "id"), json_num(l, "bytes", 0), o ? (int)strcspn(o + 12, "]") + 1 : 0, o ? o + 12 : "");
        }
        json_free(&d);
        free(j);
        if (end) return;
    }
    printf("backup: no end\n");
}

static int last_id;
static int run(char *cmd) {
    char *a[8] = { 0 };
    int n = 0;
    for (char *p = cmd; p && n < 8; n++) { a[n] = p; p = strchr(p, '|'); if (p) *p++ = 0; }
    SafeSecret s[4];
    SafeReq r = { .path = a[1], .secret = s };
    int k = 0;
    if (!strcmp(a[0], "create")) { r.what = SAFE_CREATE; r.size = atof(a[2]); r.password = 1; r.keep = a[4] != NULL; k = secret(s, k, "password", a[3]); }
    else if (!strcmp(a[0], "create-key")) { r.what = SAFE_CREATE; r.size = atof(a[2]); r.key = 1; k = secret(s, k, "pin", a[3]); r.password = a[4] != NULL; k = secret(s, k, "password", a[4]); }
    else if (!strcmp(a[0], "open")) { r.what = SAFE_OPEN; r.way = a[2]; k = secret(s, k, !strcmp(a[2], "key") ? "pin" : a[2], a[3]); }
    else if (!strcmp(a[0], "close")) r.what = SAFE_CLOSE;
    else if (!strcmp(a[0], "shrink")) { r.what = SAFE_SHRINK; r.to = a[2]; r.way = a[3]; k = secret(s, k, !strcmp(a[3], "key") ? "pin" : a[3], a[4]); }
    else if (!strcmp(a[0], "rescue") || !strcmp(a[0], "rescue-cloud") || !strcmp(a[0], "rescue-unknown")) { r.what = SAFE_RESCUE; r.cloud = !strcmp(a[0], "rescue-cloud"); r.unknown = !strcmp(a[0], "rescue-unknown"); r.to = a[2]; r.way = a[3]; k = secret(s, k, !strcmp(a[3], "key") ? "pin" : a[3], a[4]); }
    else if (!strcmp(a[0], "drop")) r.what = SAFE_DROP;
    else if (!strcmp(a[0], "info")) r.what = SAFE_INFO;
#define PROOF(w, t) do { r.proof = w; k = secret(s, k, !strcmp(w, "key") ? "proofPin" : !strcmp(w, "recovery") ? "proofRecovery" : "proofPassword", t); } while (0)
    else if (!strcmp(a[0], "add")) { r.what = SAFE_ADD; r.way = "password"; k = secret(s, k, "password", a[2]); PROOF(a[3], a[4]); }
    else if (!strcmp(a[0], "add-key")) { r.what = SAFE_ADD; r.way = "key"; r.label = "The blue one"; k = secret(s, k, "pin", a[2]); PROOF(a[3], a[4]); }
    else if (!strcmp(a[0], "remove")) { r.what = SAFE_REMOVE; r.id = a[2]; PROOF(a[3], a[4]); }
    else if (!strcmp(a[0], "recovery")) { r.what = SAFE_NEWRECOVERY; PROOF(a[2], a[3]); }
    if (r.what) { r.nsecret = k; int id = last_id = safe_request(&r); printf("%d %s %s\n", id, a[0], a[1]); return id; }
    char err[512] = "";
    if (!strcmp(a[0], "backup-to")) {
        char j[5000], user[64], home[4096];
        snprintf(user, sizeof user, "%s", getpwuid(getuid())->pw_name);
        snprintf(home, sizeof home, "%s", fsops_home());
        snprintf(j, sizeof j, "{\"dest\":\"%s\",\"interval\":\"manual\",\"exclude\":[]}", a[1]);
        if (backup_start(home, user) || backup_configure(j, err, sizeof err)) printf("backup-to: %s\n", err);
        return 0;
    }
    if (!strcmp(a[0], "backup") || !strcmp(a[0], "backup-begin")) {
        for (double e = now_ms() + (backup_since ? 1100 : 0); now_ms() < e;) turn();        /* its end is known by its second */
        if (backup_run_now(err, sizeof err)) { printf("backup: %s\n", err); return 0; }
        if (!a[0][6]) backup_done(0);
        return 0;
    }
    if (!strcmp(a[0], "backup-wait")) { backup_done(0); return 0; }
    if (!strcmp(a[0], "restore")) {
        if (backup_restore(a[1], a[2], atoi(a[3]), " (restored)", NULL, err, sizeof err)) printf("restore: %s\n", err); else backup_done(1);
        return 0;
    }
    if (!strcmp(a[0], "cancel")) { printf("cancel %d\n", safe_cancel_person(last_id)); return 0; }
    if (!strcmp(a[0], "list")) { char *j = safe_list_json(); printf("list %s\n", j); free(j); }
    else if (!strcmp(a[0], "rescued")) { char *j = saferescue_json(); printf("rescued %s\n", j); free(j); }
    else if (!strcmp(a[0], "closing")) printf("closing %d\n", safe_set_closing(a[1], atoi(a[2]), atoi(a[3]), atof(a[4])));
    else if (!strcmp(a[0], "moment")) printf("moment %s %d\n", a[1], safe_moment(a[1]));
    else if (!strcmp(a[0], "wait")) for (double e = now_ms() + atof(a[1]); now_ms() < e;) turn();
    else if (!strcmp(a[0], "until")) while (access(a[1], F_OK)) turn();
    else if (!strcmp(a[0], "settle")) { double b = now_ms(); while (safe_closing() && now_ms() - b < 240000) turn(); if (now_ms() - b > 5000) printf("settled in %.0f ms%s\n", now_ms() - b, safe_closing() ? ", NOT" : ""); }
    else if (!strcmp(a[0], "vault")) { char *rep = NULL; size_t l; printf("vault %s\n", vc_request_wait(a[1], strlen(a[1]), &rep, &l, 60000) ? "-" : rep); free(rep); }
    else if (!strcmp(a[0], "root") || !strcmp(a[0], "rootclose")) {     /* root by itself: its raw argument, "~" for a line end, with a key that is noise */
        for (char *c = a[1]; *c; c++) if (*c == '~') *c = '\n';
        int p[2] = { -1, -1 };
        if (a[0][4] ? 0 : pipe2(p, O_CLOEXEC) || write(p[1], "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef", 64) != 64) exit(1);
        if (p[1] >= 0) close(p[1]);
        raw = a[0][4] ? admin_send("safe-close", a[1], strlen(a[1])) : admin_send_fd("safe-open", a[1], strlen(a[1]), p[0]);
        for (double e = now_ms() + 15000; raw > 0 && now_ms() < e;) turn();
    }
    else if (!strcmp(a[0], "rootact")) { raw = admin_send(a[1], a[2], strlen(a[2])); for (double e = now_ms() + 15000; raw > 0 && now_ms() < e;) turn(); }
    else if (!strcmp(a[0], "free")) {
        struct statvfs v;
        double more = fsops_more(a[1]);
        if (statvfs(a[1], &v)) printf("free: %s\n", strerror(errno));
        else printf("free %.0f %.0f\n", ((double)v.f_blocks * (double)v.f_frsize + more) / 1048576, ((double)v.f_bavail * (double)v.f_frsize + more) / 1048576);
    }
    else if (!strcmp(a[0], "copy")) {
        double t = now_ms();
        int id = fsjob_start(a[1], a[2], 0, err, sizeof err);
        const FsJob *j = NULL;
        for (int i = 0; id > 0 && i < FSJOB_MAX; i++) if (fsjob_get(i) && fsjob_get(i)->id == id) j = fsjob_get(i);
        /* meanwhile the desktop's own thread goes on, and saves a small file beside it, as an app would: how long it stood still, and how often it was refused */
        double worst = 0; int slow = 0;
        char small[PATH_MAX + 16];
        snprintf(small, sizeof small, "%s.small", a[2]);
        saved = refused = 0;
        while (j && !j->done) {
            double b = now_ms();
            if (!save_req) save_start(small, "x", 1);
            turn();                                         /* up to 100 ms of it is waiting for something to do */
            double w = now_ms() - b;
            if (w > worst) worst = w;
            slow += w > 200;
        }
        for (double e = now_ms() + 60000; save_req && now_ms() < e;) turn();
        if (save_req) printf("save: no answer\n");
        printf("copied %.0f %s\n", now_ms() - t, j && !j->failed ? "0" : j ? j->error : err);
        printf("desktop %.0f ms still at most, %d saved, %d refused, %d over 200 ms\n", worst, saved, refused, slow);
    }
    else if (!strcmp(a[0], "save")) {                       /* save|FILE|BYTES: asked for, and what comes next doesn't wait for it */
        char *b = calloc(1, (size_t)atol(a[2]) + 1);
        saved = refused = 0;
        if (b) save_start(a[1], b, (size_t)atol(a[2]));
        free(b);
    }
    else if (!strcmp(a[0], "saved")) {
        double t = now_ms();
        while (save_req && now_ms() - t < 60000) turn();
        printf("save %s after %.0f ms\n", save_req ? "NOT answered" : saved ? "ok" : refused ? "refused" : "failed", now_ms() - t);
    }
    else if (!strcmp(a[0], "waits")) printf("waits %d\n", safewait_is(a[1]));
    else if (!strcmp(a[0], "write")) {
        double t = now_ms();
        long n = atol(a[2]);
        char *b = calloc(1, (size_t)n);
        int f = open(a[1], O_WRONLY | O_CREAT | O_TRUNC, 0600), e = f < 0 || write(f, b, (size_t)n) != n || fsync(f) ? errno : 0;
        printf("wrote %.0f %d\n", now_ms() - t, e);
        if (f >= 0) close(f);
        free(b);
    }
    else if (!strcmp(a[0], "die")) { printf("died\n"); fflush(NULL); kill(getpid(), SIGKILL); }
    else { printf("? %s\n", a[0]); exit(2); }
    return 0;
}

static void look_one(unsigned uid, const SafeId *id) { struct passwd *p = getpwuid(uid); printf("thaw %d\n", p ? safe_thaw(uid, p->pw_name, id, 0) : 1); }

int main(int argc, char **argv) {
    steps_to = getenv("SAFE_E2E_STEPS");
    if (getenv("SAFE_GROWS")) safe_grows = atoi(getenv("SAFE_GROWS"));
    shares_said = getenv("SAFE_E2E_SHARES") ? strdup(getenv("SAFE_E2E_SHARES")) : NULL;
    if (getenv("SAFE_E2E_PAUSE")) { extern uint64_t safe_grow_little; safe_grow_little = strtoull(getenv("SAFE_E2E_PAUSE"), NULL, 10) << 20; }
    if (getenv("SAFE_E2E_LITTLE")) safegrow_little = strtoull(getenv("SAFE_E2E_LITTLE"), NULL, 10) << 20;
    if (getenv("SAFE_E2E_FLOOR")) safegrow_floor = strtoull(getenv("SAFE_E2E_FLOOR"), NULL, 10) << 20;
    if (getenv("SAFE_E2E_KILL") || steps_to) { kill_step = getenv("SAFE_E2E_KILL") ? atoi(getenv("SAFE_E2E_KILL")) : -1; safe_test_step = killer; }
    if (argc == 4 && !strcmp(argv[1], "end")) { struct passwd *p = getpwnam(argv[2]); printf("left %d\n", p ? safe_end_all(p->pw_uid, argv[2], !strcmp(argv[3], "certain") ? SAFE_CERTAIN : SAFE_PLAIN) : -1); return 0; }
    if (argc == 2 && !strcmp(argv[1], "look")) { safe_frozen_left(look_one); return 0; }
    if (argc == 3 && !strcmp(argv[1], "count")) return count_key(argv[2]);
    struct passwd *pw = argc > 2 ? getpwnam(argv[1]) : NULL;
    if (!pw || getuid()) { fprintf(stderr, "safe-e2e: as root: safe-e2e <user> <command>...\n"); return 2; }
    setvbuf(stdout, NULL, _IOLBF, 0);
    signal(SIGPIPE, SIG_IGN);
    char home[4096], user[64];
    snprintf(home, sizeof home, "%s", pw->pw_dir);
    snprintf(user, sizeof user, "%s", argv[1]);
    if (admin_start(user)) return 1;
    if (initgroups(user, pw->pw_gid) || setgid(pw->pw_gid) || setuid(pw->pw_uid)) return 1;
    prctl(PR_SET_DUMPABLE, 0);
    setenv("HOME", home, 1);
    unsetenv("DBUS_SESSION_BUS_ADDRESS");
    fsops_init(home, user);
    safe_set_before_close(fsasync_wait_below);                /* as js_safe.c */
    if (safe_start(say)) { fprintf(stderr, "safe-e2e: no lord-vault next to this program, or no helper\n"); return 1; }
    for (int i = 2; i < argc; i++) {
        char c[9000];
        int nowait = !strncmp(argv[i], "begin|", 6);
        snprintf(c, sizeof c, "%s", argv[i] + (nowait ? 6 : 0));
        /* a command line can be read by anybody: this program's own has the passwords of the test, lord-server's never */
        waiting = run(c);
        if (nowait) { waiting = 0; continue; }
        for (double e = now_ms() + 900000; waiting && now_ms() < e;) turn();
    }
    double t0 = now_ms();
    safe_stop();
    printf("stopped %.0f ms\n", now_ms() - t0);
    fflush(NULL);
    _exit(0);
}
