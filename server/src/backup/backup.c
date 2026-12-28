/* backup.c — the backup scheduler and worker thread (see backup.h).
 *
 *   ~/.config/lordos/backup.json   the configuration: destination, schedule, exclusions, battery.
 *                                  Only backup_configure writes it (lord.fs cannot: it decides
 *                                  where the data goes; it is in fsops_protected).
 *
 * The thread sleeps in pthread_cond_timedwait until the next backup (no polling). While copying:
 *   - nice 19 and "idle" I/O priority (setpriority/ioprio_set on its own tid), and
 *     posix_fadvise DONTNEED on what was copied: it does not evict the desktop's page cache;
 *   - on battery (with "pause on battery"), it stops and checks again every 60 s;
 *   - a user pause waits on the same condition variable (no polling).
 * The time of the last good backup is the newest snapshot on the destination: there is no other
 * state file. The first scheduled backup waits 5 minutes after the session starts.
 *
 * lord-server's own thread, which draws the desktop, never waits for a disk here (docs/MAIN-THREAD.md, "Backups and a
 * slow disk"). Two rules:
 *   - `mu` guards memory only: nothing touches a disk, /sys or the log while holding it. Who reads a disk copies what it
 *     needs, lets go, reads, takes `mu` again and looks whether the destination is still that one (dest_gen);
 *   - what the interface asks is answered from memory. The disk is read by "looks", short threads of their own
 *     (look_main: room, encryption, the list of backups; check_main: a destination just chosen; ls_main: a folder of a
 *     backup), and the event says when there is an answer. A disk that never answers holds its own look and nothing else:
 *     another destination can still be chosen. The backup thread waits for a look too, never for the disk, to decide. */
#include "backup.h"
#include "bkcli.h"
#include "../bgsave.h"
#include "../errcode.h"
#include "engine.h"
#include "vmmeta.h"
#include "crypt.h"
#include "../fsops.h"
#include "../safe/safelist.h"
#include "../sec/json.h"
#include "../vm/machine.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <time.h>
#include <unistd.h>

#define START_DELAY 300                 /* s after the session starts */
#define RETRY_FAIL 900                  /* s before retrying after an error */
#define RETRY_NODEST 300                /* s before checking again whether the disk is back */
#define BATTERY_RECHECK 60
#define LOOK_OLD 5.0                    /* s: somebody asks for the status and what is known is older: a new look */
#define LOOK_RUNNING 10.0               /* s between looks while a backup copies (the free space goes down) */
#define LOOK_QUIET_MS 300               /* a run waits this long for its look before the page says "checking the disk" */
#define LOOKS_MAX 8                     /* threads looking at destinations or checking one, stuck ones included */
#define CHECK_NAMED 32                  /* backups with wrong files named in the status */
#define LS_SLOTS 6                      /* folders of backups being read or just read */
#define LS_KEEP 30.0                    /* s a folder's listing is kept for whoever asked */

static const char *const default_excl[] = { ".cache", ".local/share/Trash", ".local/share/lordos/apps",
                                            ".local/share/lordos/trash", ".thumbnails",
                                            /* words the person typed (imelearn.h): they stay on this computer */
                                            ".local/share/lordos/ime/learned", ".local/share/lordos/ime/learned.tmp", NULL };

typedef enum { S_IDLE, S_RUNNING, S_PAUSED, S_NODEST, S_RESTORING, S_DELETING, S_LOCKED, S_UNLOCKING } State;
static const char *const state_names[] = { "idle", "running", "paused", "nodest", "restoring", "deleting", "locked", "unlocking" };

typedef struct {
    char dest[PATH_MAX];                /* chosen folder (real path) */
    int interval;                       /* seconds; 0 = manual */
    int battery_pause;
    int encrypt;                        /* new destination is encrypted (crypt.h) */
    int nexcl;
    char excl[BK_MAX_EXCL][256];
} Config;

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv;
static int started, efd = -1;
static char home[PATH_MAX], user[64], host[64], cfg_path[PATH_MAX];
static Config cfg;
static State state = S_IDLE;
static int want_run, user_pause, on_batt_pause;
static volatile int cancel_flag;
static time_t started_at, next_due, last_ok, last_try;
static char last_error[256];
static BkRun run;                       /* progress of the running backup */
static char cur_file[512];
static double last_emit;
/* result of the last backup */
static struct {
    uint64_t files, copied, linked, bytes, errors, vm_busy, vm_left_out;
    double secs;
    int ok, vm_nnames;
    time_t when;
    char id[BK_ID_LEN];
    char vm_names[BK_VM_NAMES][BK_VM_NAME];    /* running machines whose disks were carried over */
    int nsafes;                                 /* open safes that weren't copied */
    struct { char name[BK_VM_NAME]; time_t copied; } safes[BK_SAFES];
} last;
/* pending restore / delete */
static struct { int pending, gen; char id[BK_ID_LEN], *rels[BK_RESTORE_MAX], suffix[80], to[PATH_MAX]; int nrels, replace; } rjob;
static struct { int pending, gen; char id[BK_ID_LEN]; } djob;
/* encryption: the key lives only in memory (mlock'd), for as long as the session lasts */
static uint8_t key[BKC_KEY];
static int have_key, dest_enc;
static uint8_t run_key[BKC_KEY];        /* the backup thread's copy for one run: Lock or another destination never changes it halfway */
static struct { int pending, create, gen; char pass[256]; } ujob;
static struct { int done, ok; char error[160]; } ures;
_Static_assert(BACKUP_RESTORE_MAX == BK_RESTORE_MAX, "backup.h and engine.h agree on the list's length");
#define RRES_FAILED 8                       /* the items that failed, named in the status (the rest only counted) */
static struct {
    int done, ok, count, index, nfailed;
    uint64_t files, kept, replaced, skipped, errors, empty, links;
    int recover;                        /* BACKUP_RECOVER: into folder */
    char folder[PATH_MAX], names[BK_NAMED][256], links_file[PATH_MAX];
    char error[256], id[BK_ID_LEN], cur[PATH_MAX / 2];
    struct { char rel[PATH_MAX / 2], error[256]; } failed[RRES_FAILED];
} rres;

/* what the last look at the destination said. It is about cfg.dest only while gen == dest_gen (disk_known) */
static int dest_gen = 1;                    /* one more each time the destination changes */
static struct {
    int gen, known;                         /* known: 1 whether it is there and its room, 2 everything */
    int avail, usable;                      /* a folder; one that can be written, where backups may go */
    int doubt;                              /* encryption.json is there but can't be read: dest_enc is what was known before */
    const char *why;                        /* usable, but no backup goes there: the reason (a code) */
    double freeb, totalb, at;
    long seq;                               /* the look_want this answers */
    int n;
    char (*ids)[BK_ID_LEN], real[PATH_MAX]; /* the backups, oldest first, and their folder's real path */
} disk;
static long look_want, look_min;            /* looks asked for; an answer begun before look_min is out of date */
static long look_tell;                      /* backup_look's: its end is an event even with nothing new; 0: none */
static long run_look;                       /* the look a backup about to start waits for; 0: none */
static int looking_gen, nlooks, starved;    /* the destination being looked at; threads; one couldn't start */
static unsigned wakes, reads;               /* wake() calls; the list or a folder asked for has news (status().reads) */
/* a destination just chosen: checked on its own thread (valid_dest), then it is cfg.dest or it is refused */
static struct { int pending, done, ok, run, seq; char dest[PATH_MAX], error[160]; } choice;
static struct Ls { int st, gen, enc; char id[BK_ID_LEN], *rel, machine[PATH_MAX], *json, err[160]; double at; } lss[LS_SLOTS];
enum { LS_FREE, LS_READING, LS_READY };
/* Are the encrypted backups encrypted as they should be? (check_run: once per unlock, on its own lowest-priority thread;
 * docs/SYSTEM.md, "Backups made wrong before 0.8.10.5") */
static struct { int st, gen, stop; uint64_t files; BkCheck r; } chk;
enum { CHK_NONE, CHK_RUNNING, CHK_DONE };
static uint8_t chk_key[BKC_KEY];

/* snprintf for paths: if it does not fit, leaves the string empty and returns -1 */
__attribute__((format(printf, 3, 4)))
static int pathf(char *out, size_t n, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int r = vsnprintf(out, n, fmt, ap);
    va_end(ap);
    if (r < 0 || (size_t)r >= n) { if (n) out[0] = 0; return -1; }
    return 0;
}

static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + t.tv_nsec / 1e9; }

/* a running machine's disks and saved session aren't copied: QEMU writes them while it runs, so the copy wouldn't be
 * consistent (docs/VIRTUALIZATION.md 6.14). A machine that is off is copied as any folder. */
static int lordvm_pid_alive(long pid) {
    char p[64], comm[32] = "";
    snprintf(p, sizeof p, "/proc/%ld/comm", pid);
    int fd = pid > 0 ? open(p, O_RDONLY | O_CLOEXEC) : -1;
    ssize_t k = fd >= 0 ? read(fd, comm, sizeof comm - 1) : -1;
    if (fd >= 0) close(fd);
    return k > 0 && !strncmp(comm, "lord-vm", 7);
}
static int hold_running_machine(BkRun *r, const char *rel) {
    size_t n = vm_backup_hold(rel);
    if (!n) return 0;
    char dir[PATH_MAX];
    if ((size_t)snprintf(dir, sizeof dir, "%s/%.*s", r->home, (int)n, rel) >= sizeof dir) return 0;
    return vm_dir_active(dir, lordvm_pid_alive);
}

/* an open safe is known by its file's device and inode (safe/safelist.h, from /sys), never by its path */
static int open_safe(BkRun *r, dev_t dev, ino_t ino) {
    (void)r;
    SafeId id = { major(dev), minor(dev), ino };
    return safelist_find(&id, NULL);
}

static void emit(void) { if (efd >= 0) { uint64_t one = 1; if (write(efd, &one, sizeof one) < 0) { /* full: a notification is already pending */ } } }

/* something the backup thread decides by has changed (with mu held). It counts: a change made while the thread was
 * away from mu is seen before it sleeps (wait_for) */
static void wake(void) { wakes++; pthread_cond_broadcast(&cv); }

static void check_go(void);
static void check_forget(void);
static int disk_known(void) { return disk.gen == dest_gen ? disk.known : 0; }
static long look(void);

/* ---- configuration ---- */

static int machine_dir(const Config *c, char *out, size_t n) {
    if (!c->dest[0]) return -1;
    int r = snprintf(out, n, "%s/" BK_DIRNAME "/%s-%s", c->dest, host, user);
    return r < 0 || (size_t)r >= n ? -1 : 0;
}

/* reads the disk: only on check_main's thread */
static int valid_dest(const char *in, char *real, size_t n, char *err, size_t en) {
    char r[PATH_MAX];
    struct stat st;
    if (!in[0]) { real[0] = 0; return 0; }
    if (in[0] != '/' || !realpath(in, r) || stat(r, &st) || !S_ISDIR(st.st_mode)) { lerr_set(err, en, "backup.destMissing", NULL); return -1; }
    if (!fsops_allowed(r) || fsops_protected(r)) { lerr_set(err, en, "backup.destOutside", NULL); return -1; }
    /* #208: not a Cloud account's folder. Snapshots hard-link what didn't change, which rclone's mount can't do (every
     * file would be copied again each time), and what was written keeps going up from rclone's queue after the backup
     * is stopped or its destination dropped: thousands of small files for hours, with the provider's rate limits */
    if (fsops_cloud_path(r)) { lerr_set(err, en, "backup.destCloud", NULL); return -1; }
    /* the home folder (or a folder of it, on its disk) is what is copied: the folder picker saved ~ itself once */
    if (bk_dest_in_source(r, home)) { lerr_set(err, en, "backup.destInHome", NULL); return -1; }
    if (bk_dest_shared(r)) { lerr_set(err, en, "fileshare.placeShared", NULL); return -1; }
    if (access(r, W_OK)) { lerr_set(err, en, "backup.destUnwritable", NULL); return -1; }
    snprintf(real, n, "%s", r);
    return 0;
}

static int parse_config(const char *text, size_t len, Config *c, char *err, size_t en, int strict) {
    JDoc d;
    char jerr[96];
    memset(c, 0, sizeof *c);
    c->interval = 3600;
    c->battery_pause = 1;
    if (json_parse(text, len, &d, jerr, sizeof jerr)) { lerr_set(err, en, "backup.badConfig", NULL); return -1; }
    const JVal *o = d.root;
    int r = 0;
    if (!o || o->type != J_OBJ) { lerr_set(err, en, "backup.badConfig", NULL); r = -1; goto out; }
    const char *dest = json_str(o, "dest");
    if (dest && strict) {               /* what the interface asks: its text only, the disk is asked later (check_main) */
        if ((dest[0] && dest[0] != '/') || strlen(dest) >= sizeof c->dest) { lerr_set(err, en, "backup.destMissing", NULL); r = -1; goto out; }
        snprintf(c->dest, sizeof c->dest, "%s", dest);
    }
    if (dest && !strict) {
        if (dest[0] != '/' || strlen(dest) >= sizeof c->dest || !bk_rel_valid(dest + 1)) { lerr_set(err, en, "backup.badDest", NULL); r = -1; goto out; }
        snprintf(c->dest, sizeof c->dest, "%s", dest);
    }
    const char *iv = json_str(o, "interval");
    if (iv) {
        if (!strcmp(iv, "hourly")) c->interval = 3600;
        else if (!strcmp(iv, "daily")) c->interval = 86400;
        else if (!strcmp(iv, "weekly")) c->interval = 7 * 86400;
        else if (!strcmp(iv, "manual")) c->interval = 0;
        else { lerr_set(err, en, "backup.badSchedule", NULL); r = -1; goto out; }
    }
    c->battery_pause = json_bool(o, "pauseOnBattery", 1);
    const JVal *ex = json_get(o, "exclude");
    if (ex && ex->type == J_ARR) {
        for (const JVal *e = ex->kid; e; e = e->next) {
            if (e->type != J_STR || !e->len || e->len > 255 || !bk_rel_valid(e->str)) { lerr_set(err, en, "backup.badExclusion", NULL); r = -1; goto out; }
            if (c->nexcl >= BK_MAX_EXCL - 8) { lerr_set(err, en, "backup.tooManyExclusions", NULL); r = -1; goto out; }
            snprintf(c->excl[c->nexcl++], sizeof c->excl[0], "%s", e->str);
        }
    }
    c->encrypt = json_bool(o, "encrypt", 0);
out:
    json_free(&d);
    return r;
}

static char *config_text(const Config *c) {
    size_t cap = 4096 + (size_t)c->nexcl * 600;
    char *s = malloc(cap), q[PATH_MAX * 2];
    if (!s) return NULL;
    json_quote(q, sizeof q, c->dest);
    const char *iv = c->interval == 0 ? "manual" : c->interval == 86400 ? "daily" : c->interval == 7 * 86400 ? "weekly" : "hourly";
    size_t o = (size_t)snprintf(s, cap, "{\n  \"dest\": %s,\n  \"interval\": \"%s\",\n  \"pauseOnBattery\": %s,\n  \"encrypt\": %s,\n  \"exclude\": [",
                                q, iv, c->battery_pause ? "true" : "false", c->encrypt ? "true" : "false");
    for (int i = 0; i < c->nexcl && o < cap; i++) {
        json_quote(q, sizeof q, c->excl[i]);
        o += (size_t)snprintf(s + o, cap - o, "%s%s", i ? ", " : "", q);
    }
    if (o < cap) snprintf(s + o, cap - o, "]\n}\n");
    return s;
}

static void load_config(void) {
    int fd = open(cfg_path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    char err[256];
    memset(&cfg, 0, sizeof cfg);
    cfg.interval = 3600;
    cfg.battery_pause = 1;
    if (fd < 0) return;
    static char buf[65536];
    ssize_t n = read(fd, buf, sizeof buf - 1);
    close(fd);
    if (n <= 0) return;
    buf[n] = 0;
    Config c;
    /* the destination need not be present (an unplugged disk): it is validated before each backup */
    if (!parse_config(buf, (size_t)n, &c, err, sizeof err, 0)) cfg = c;
    else fprintf(stderr, "backup: %s: %s\n", cfg_path, err);
}

/* backup.json as cfg is now, on bgsave.c's worker (without mu). Two threads saving at once: the last text put is always
 * the newest */
static int save_config(void) {
    char tmp[PATH_MAX + 8];
    snprintf(tmp, sizeof tmp, "%s.new", cfg_path);
    for (;;) {
        pthread_mutex_lock(&mu);
        char *t = config_text(&cfg);
        pthread_mutex_unlock(&mu);
        if (!t) return -1;
        int r = bgsave_put(cfg_path, tmp, t, strlen(t), BGS_PRIVATE);
        pthread_mutex_lock(&mu);
        char *n = config_text(&cfg);
        pthread_mutex_unlock(&mu);
        int same = n && !strcmp(n, t);
        free(n);
        free(t);
        if (r || same) return r;
    }
}

/* ---- battery ---- */

static int read_small(const char *p, char *out, size_t n) {
    int fd = open(p, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    ssize_t k = read(fd, out, n - 1);
    close(fd);
    if (k < 0) return -1;
    out[k] = 0;
    out[strcspn(out, "\n")] = 0;
    return 0;
}

/* On battery = some battery discharging and no power source connected. (A battery can take its time: never with mu held) */
static int on_battery(void) {
    DIR *d = opendir("/sys/class/power_supply");
    if (!d) return 0;
    int discharging = 0, mains = 0;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char p[320], v[64];
        snprintf(p, sizeof p, "/sys/class/power_supply/%s/type", e->d_name);
        if (read_small(p, v, sizeof v)) continue;
        /* a wireless mouse's or keyboard's battery (scope Device) is not the computer's (found with #265's tests) */
        char sc[32];
        snprintf(p, sizeof p, "/sys/class/power_supply/%s/scope", e->d_name);
        if (!read_small(p, sc, sizeof sc) && !strcmp(sc, "Device")) continue;
        if (!strcmp(v, "Battery")) {
            snprintf(p, sizeof p, "/sys/class/power_supply/%s/status", e->d_name);
            if (!read_small(p, v, sizeof v) && !strcmp(v, "Discharging")) discharging = 1;
        } else if (!strcmp(v, "Mains") || !strcmp(v, "USB") || !strcmp(v, "USB_C")) {
            snprintf(p, sizeof p, "/sys/class/power_supply/%s/online", e->d_name);
            if (!read_small(p, v, sizeof v) && !strcmp(v, "1")) mains = 1;
        }
    }
    closedir(d);
    return discharging && !mains;
}

/* ---- looks: the threads that read the disk ---- */

static void quiet_thread(void) {
    sigset_t all;
    sigfillset(&all);
    pthread_sigmask(SIG_BLOCK, &all, NULL);
}

static int detached(void *(*fn)(void *), void *arg) {
    pthread_t t;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&a, 1 << 20);           /* the walk takes about 1.3 KB per folder level (engine.c) */
    int r = pthread_create(&t, &a, fn, arg);
    pthread_attr_destroy(&a);
    return r ? -1 : 0;
}

/* the backups in machine (malloc; NULL without memory or none) */
static char (*list_of(const char *machine, int *n))[BK_ID_LEN] {
    char (*ids)[BK_ID_LEN] = malloc(BK_MAX_SNAPS * sizeof *ids);
    *n = ids ? bk_list(machine, ids, BK_MAX_SNAPS) : 0;
    if (!*n) { free(ids); return NULL; }
    char (*fit)[BK_ID_LEN] = realloc(ids, (size_t)*n * sizeof *ids);
    return fit ? fit : ids;
}

/* the list just read takes the old one's place (with mu held; ids is taken). 1: it is another */
static int put_list(char (*ids)[BK_ID_LEN], int n) {
    int news = n != disk.n || (n && memcmp(ids, disk.ids, (size_t)n * sizeof *ids));
    free(disk.ids);
    disk.ids = ids;
    disk.n = n;
    if (news) reads++;
    return news;
}

static void disk_forget(void) {
    free(disk.ids);
    memset(&disk, 0, sizeof disk);
    disk.gen = dest_gen;
    disk.freeb = disk.totalb = -1;
}

/* One look at the destination, and more while newer ones are asked for. What it finds is said in two steps: whether the
 * disk is there and its room, then its encryption and its backups, which a slow disk takes longer to list. */
static void *look_main(void *arg) {
    int gen = (int)(intptr_t)arg;
    quiet_thread();
    pthread_mutex_lock(&mu);
    while (gen == dest_gen && (disk.gen != gen || disk.seq < look_want)) {
        long seq = look_want;
        char dest[PATH_MAX], machine[PATH_MAX], real[PATH_MAX] = "", dreal[PATH_MAX];
        snprintf(dest, sizeof dest, "%s", cfg.dest);
        int named = !machine_dir(&cfg, machine, sizeof machine);
        pthread_mutex_unlock(&mu);
        struct stat st;
        struct statvfs v;
        double freeb = -1, totalb = -1;
        const char *why = NULL;
        /* one that can't be entered is what a disk leaves in /media, root's and closed, until it is opened again: the room and
         * the backups would be told of the system's own disk */
        int avail = !stat(dest, &st) && S_ISDIR(st.st_mode) && !access(dest, X_OK);
        if (avail && !statvfs(dest, &v)) { freeb = (double)v.f_bavail * v.f_frsize; totalb = (double)v.f_blocks * v.f_frsize; }
        int usable = avail && named && !access(dest, W_OK) && realpath(dest, dreal) && fsops_allowed(dreal) && !fsops_protected(dreal);
        /* destinations saved before these were refused (#208 since 0.8.9.5, the home folder itself since 0.8.9.6.3), or
         * shared since then: no run, and the reason in the app */
        if (usable) why = fsops_cloud_path(dreal) ? "backup.destCloud" : bk_dest_shared(dest) ? "fileshare.placeShared" :
                          bk_dest_in_source(dreal, home) ? "backup.destInHome" : NULL;
        pthread_mutex_lock(&mu);
        if (gen != dest_gen) break;
        if (disk.gen != gen) disk_forget();
        int news = !disk.known || disk.avail != avail || disk.freeb != freeb || disk.totalb != totalb;
        disk.avail = avail;
        disk.usable = usable;
        disk.why = why;
        disk.freeb = freeb;
        disk.totalb = totalb;
        if (!disk.known) disk.known = 1;
        if (usable && state == S_NODEST) { state = S_IDLE; news = 1; }     /* it is back */
        if (news) emit();
        pthread_mutex_unlock(&mu);
        uint8_t salt[BKC_SALT], chk[16];
        int enc = avail && named ? bkc_info_read(machine, salt, chk) : 1, n = 0;    /* 0 encrypted, 1 not, -1 in doubt */
        char (*ids)[BK_ID_LEN] = avail && named ? list_of(machine, &n) : NULL;
        if (n && !realpath(machine, real)) real[0] = 0;
        pthread_mutex_lock(&mu);
        if (gen != dest_gen) { free(ids); break; }
        if (seq < look_min) { free(ids); continue; }        /* the thread changed the disk meanwhile: once more */
        /* only an answer changes what is known: a disk that isn't there, or can't be read, doesn't make its backups
         * unencrypted. Once seen encrypted it is saved (encrypt), so that it isn't forgotten either */
        int was = dest_enc, doubt = enc < 0, save = 0;
        if (avail && enc >= 0) dest_enc = !enc;
        if (dest_enc && !cfg.encrypt) cfg.encrypt = save = 1;
        if (avail && !enc && have_key) {
            uint8_t mine[16];
            bkc_check(key, mine);
            if (memcmp(mine, chk, sizeof mine)) { bkc_wipe(key, sizeof key); have_key = 0; check_forget(); }     /* another disk in its place */
        }
        news = disk.known < 2 || dest_enc != was || disk.doubt != doubt || save;
        if (disk.known < 2) reads++;
        disk.known = 2;
        disk.doubt = doubt;
        snprintf(disk.real, sizeof disk.real, "%s", real);
        news |= put_list(ids, n);
        if (!last_ok && n) last_ok = bk_id_time(disk.ids[n - 1]);
        disk.seq = seq;
        disk.at = now_s();
        check_go();
        if (look_tell && seq >= look_tell) { look_tell = 0; news = 1; }
        if (news) emit();
        wake();
        if (save) {
            pthread_mutex_unlock(&mu);
            save_config();
            pthread_mutex_lock(&mu);
        }
    }
    if (looking_gen == gen) looking_gen = 0;
    nlooks--;
    if (starved) { starved = 0; wake(); }
    pthread_mutex_unlock(&mu);
    return NULL;
}

/* starts the look somebody asked for, unless one is going (with mu held) */
static void look_go(void) {
    if (!cfg.dest[0] || looking_gen == dest_gen || (disk.gen == dest_gen && disk.seq >= look_want)) return;
    if (nlooks >= LOOKS_MAX || detached(look_main, (void *)(intptr_t)dest_gen)) { starved = 1; return; }
    looking_gen = dest_gen;
    nlooks++;
}

/* asks for a look begun from now on (with mu held); its number: done when disk.seq reaches it */
static long look(void) { long n = ++look_want; look_go(); return n; }

/* somebody asks and what is known is old: a new look (with mu held) */
static void look_if_old(void) {
    if (cfg.dest[0] && looking_gen != dest_gen && (disk.gen != dest_gen || now_s() - disk.at > LOOK_OLD)) look();
}

/* another destination, or none (with mu held): nothing known, queued or going on is for it */
static void set_dest(const char *dest) {
    if (!strcmp(dest, cfg.dest)) return;
    snprintf(cfg.dest, sizeof cfg.dest, "%s", dest);
    dest_gen++;
    last_ok = 0; last.ok = 1; last_try = 0; run_look = 0;
    want_run = 0;                       /* asked for the other one, and not begun: this disk's is choice.run, or its interval's */
    if (state == S_NODEST || state == S_LOCKED) state = S_IDLE;
    if (state == S_RUNNING || state == S_PAUSED) { cancel_flag = 1; user_pause = 0; }     /* that backup was for the other */
    bkc_wipe(key, sizeof key);           /* the key belonged to another destination */
    have_key = 0;
    dest_enc = 0;
    check_forget();
    reads++;
    look();
}

/* The destination the person chose is checked (choice): then it is the destination, or the reason is in the status */
static void *check_main(void *arg) {
    int seq = (int)(intptr_t)arg, mine;
    char in[PATH_MAX], real[PATH_MAX], err[160] = "";
    quiet_thread();
    pthread_mutex_lock(&mu);
    mine = seq == choice.seq;
    snprintf(in, sizeof in, "%s", choice.dest);
    pthread_mutex_unlock(&mu);
    int r = mine ? valid_dest(in, real, sizeof real, err, sizeof err) : -1;
    pthread_mutex_lock(&mu);
    mine = seq == choice.seq;
    if (mine) {
        if (!r) { set_dest(real); if (choice.run) { want_run = 1; user_pause = 0; } }
        choice.pending = choice.run = 0;
        choice.done = 1;
        choice.ok = !r;
        snprintf(choice.error, sizeof choice.error, "%s", err);
        reads++;
    }
    nlooks--;
    starved = 0;
    wake();
    pthread_mutex_unlock(&mu);
    if (mine && !r) save_config();
    if (mine) emit();
    return NULL;
}

/* ---- the check of the encrypted backups ---- */

/* between two files, without mu: how far it got, whether to go on, and out of the way of a backup, a restore or the battery */
static int check_between(void) {
    static double said, asked;
    for (int batt = 0;;) {
        pthread_mutex_lock(&mu);
        int stop = chk.stop, wait = batt || state == S_RUNNING || state == S_RESTORING || state == S_DELETING, ask = cfg.battery_pause;
        if (!wait) chk.files++;
        double t = now_s();
        if (!stop && !wait && t - said > 2) { said = t; emit(); }
        pthread_mutex_unlock(&mu);
        if (stop) return 1;
        if (ask && t - asked > (batt ? 30 : 5)) { asked = t; batt = on_battery(); if (batt) continue; }
        else if (!ask) batt = 0;
        if (!wait) return 0;
        struct timespec ts = { 1, 0 };
        nanosleep(&ts, NULL);
    }
}

static void lowest(void) {
    pid_t tid = (pid_t)syscall(SYS_gettid);
    const char *np = getenv("LORD_BACKUP_NOPRIO");
    if (np && !strcmp(np, "1")) return;
    setpriority(PRIO_PROCESS, (id_t)tid, 19);
    /* IOPRIO_WHO_PROCESS = 1, IOPRIO_CLASS_IDLE = 3 (<< 13) */
    syscall(SYS_ioprio_set, 1, (int)tid, 3 << 13);
}

static void *check_run(void *arg) {
    int gen = (int)(intptr_t)arg;
    char machine[PATH_MAX], after[BK_ID_LEN] = "";
    uint8_t k[BKC_KEY];
    quiet_thread();
    lowest();
    pthread_mutex_lock(&mu);
    int ok = gen == dest_gen && !chk.stop && !machine_dir(&cfg, machine, sizeof machine);
    memcpy(k, chk_key, sizeof k);
    pthread_mutex_unlock(&mu);
    if (ok && (bkc_checked_read(machine, after, sizeof after, k) || !bk_id_valid(after))) after[0] = 0;
    BkCheck c = { .machine = machine, .after = after, .key = k, .between = check_between };
    int r = ok ? bk_check(&c) : 1;
    /* all right: the next session only looks at what came after. (Found wrong, it is looked for again: they may be deleted) */
    if (!r && !c.nwrong && !c.errors && c.through[0] && strcmp(c.through, after)) bkc_checked_write(machine, c.through, k);
    bkc_wipe(k, sizeof k);
    pthread_mutex_lock(&mu);
    bkc_wipe(chk_key, sizeof chk_key);
    bk_check_free(&chk.r);
    if (r || chk.stop || gen != dest_gen) { bk_check_free(&c); chk.st = CHK_NONE; }
    else { chk.r = c; chk.r.machine = chk.r.after = NULL; chk.r.key = NULL; chk.st = CHK_DONE; chk.gen = gen; chk.files = c.files; }
    int again = r > 0 || chk.stop;          /* Lock and unlock again meanwhile */
    chk.stop = 0;
    if (again) check_go();
    int told = chk.st == CHK_DONE && chk.r.nwrong;
    unsigned long long n[4] = { c.files, c.clear, c.empty, c.unknown };
    emit();
    pthread_mutex_unlock(&mu);
    if (told) fprintf(stderr, "backup: checked %llu files of the encrypted backups: %llu in the clear, %llu with an empty key, %llu that no key opens\n", n[0], n[1], n[2], n[3]);
    return NULL;
}

/* starts it when there is something to look at and the key to look with (with mu held) */
static void check_go(void) {
    if (chk.st != CHK_NONE || !have_key || !dest_enc || disk_known() < 2 || disk.doubt || !disk.n) return;
    memcpy(chk_key, key, sizeof chk_key);
    chk.stop = 0;
    chk.files = 0;
    if (detached(check_run, (void *)(intptr_t)dest_gen)) bkc_wipe(chk_key, sizeof chk_key);
    else chk.st = CHK_RUNNING;
}

/* locked, or another destination (with mu held). What was found stays while it is the same destination */
static void check_forget(void) {
    if (chk.st == CHK_RUNNING) chk.stop = 1;
    else if (chk.st == CHK_DONE) { bk_check_free(&chk.r); chk.st = CHK_NONE; }
}

/* the engine asks about each file it would link (without mu) */
static int known_wrong(dev_t dev, ino_t ino) {
    pthread_mutex_lock(&mu);
    int r = chk.st == CHK_DONE && bk_check_wrong(&chk.r, dev, ino);
    pthread_mutex_unlock(&mu);
    return r;
}

/* ---- the thread ---- */

/* sleeps until when (0: until woken) unless something changed since `seen` was read (with mu held) */
static void wait_for(unsigned seen, time_t when) {
    if (wakes != seen) return;
    if (!when) { pthread_cond_wait(&cv, &mu); return; }
    struct timespec ts = { .tv_sec = when, .tv_nsec = 0 };
    pthread_cond_timedwait(&cv, &mu, &ts);
}

static double last_batt_check;

/* Between files: progress, user pause and battery. Called with the mutex released. */
static int checkpoint(BkRun *r) {
    (void)r;
    double t = now_s();
    pthread_mutex_lock(&mu);
    int batt = cfg.battery_pause && t - last_batt_check > 2;
    if (batt) {
        last_batt_check = t;
        pthread_mutex_unlock(&mu);
        batt = on_battery();
        pthread_mutex_lock(&mu);
    }
    if (looking_gen != dest_gen && t - disk.at > LOOK_RUNNING) look();
    while (!cancel_flag && (user_pause || batt)) {
        unsigned seen = wakes;
        if (state != S_PAUSED || on_batt_pause != batt) { on_batt_pause = batt; state = S_PAUSED; emit(); }
        wait_for(seen, batt ? time(NULL) + BATTERY_RECHECK : 0);
        if (batt && !cancel_flag && (batt = cfg.battery_pause)) {
            pthread_mutex_unlock(&mu);
            batt = on_battery();
            pthread_mutex_lock(&mu);
        }
    }
    if (state == S_PAUSED) { state = S_RUNNING; on_batt_pause = 0; emit(); }
    int c = cancel_flag;
    if (t - last_emit > 0.5) { last_emit = t; emit(); }
    pthread_mutex_unlock(&mu);
    return c;
}

static void progress(BkRun *r, const char *rel) {
    (void)r;
    pthread_mutex_lock(&mu);
    snprintf(cur_file, sizeof cur_file, "%s", rel);
    pthread_mutex_unlock(&mu);
}

/* the backup thread has changed what is on the disk and read it again: its list, before anybody is told (with mu held;
 * ids is taken). A look begun before that is out of date */
static void relisted(int gen, char (*ids)[BK_ID_LEN], int n) {
    if (gen != dest_gen) { free(ids); return; }
    if (disk.gen == gen && disk.known == 2) put_list(ids, n); else free(ids);
    look_min = look();
}

/* the copy of the key this run uses (with mu held); NULL: there is none */
static const uint8_t *take_key(void) {
    if (!have_key) return NULL;
    memcpy(run_key, key, sizeof run_key);
    return run_key;
}

/* with mu held: may a backup be written there? What was once encrypted is never written in the clear: either the disk said
 * that it isn't encrypted and nobody asked for it to be, or it is and the key is here. Asked with the same hold of mu that
 * takes the key; bk_snapshot asks the disk once more */
enum { RUN_PLAIN, RUN_ENCRYPTED, RUN_LOCKED };
static int may_write(void) {
    if (disk_known() == 2 && !disk.doubt && !dest_enc && !cfg.encrypt) return RUN_PLAIN;
    return disk_known() == 2 && !disk.doubt && dest_enc && have_key ? RUN_ENCRYPTED : RUN_LOCKED;
}

/* with the mutex held, right after a look (run_look) */
static void do_snapshot(void) {
    Config c = cfg;
    int gen = dest_gen;
    char machine[PATH_MAX], backups_dir[PATH_MAX];
    if (!disk.usable || machine_dir(&c, machine, sizeof machine) || pathf(backups_dir, sizeof backups_dir, "%s/" BK_DIRNAME, c.dest)) {
        state = S_NODEST;
        emit();
        return;
    }
    if (disk.why || disk.doubt) {
        last.ok = 0;
        last.when = last_try = time(NULL);
        snprintf(last_error, sizeof last_error, "%s", disk.why ? disk.why : "backup.encUnreadable");
        emit();
        return;
    }
    int how = may_write();
    if (how == RUN_LOCKED) { state = S_LOCKED; want_run = 1; emit(); return; }      /* it waits for the passphrase */
    memset(&run, 0, sizeof run);
    run.home = home;
    run.machine = machine;
    for (int i = 0; default_excl[i]; i++) run.excl[run.nexcl++] = default_excl[i];
    for (int i = 0; i < c.nexcl && run.nexcl < BK_MAX_EXCL; i++) run.excl[run.nexcl++] = c.excl[i];
    run.cancel = &cancel_flag;
    run.key = how == RUN_ENCRYPTED ? take_key() : NULL;
    int clean = run.key && chk.st == CHK_DONE && !chk.r.nwrong && !chk.r.errors;
    run.checkpoint = checkpoint;
    run.wrong = known_wrong;
    run.hold = hold_running_machine;
    run.in_use = open_safe;
    run.progress = progress;
    run.vm_meta = bk_vm_meta;           /* machine.json: "backup": false and the name (docs/VIRTUALIZATION.md 6.14) */
    state = S_RUNNING;
    cancel_flag = 0;
    last_try = time(NULL);
    cur_file[0] = 0;
    emit();
    pthread_mutex_unlock(&mu);

    char skip[PATH_MAX];
    double t0 = now_s();
    int r = -1, n = 0;
    if (bk_dest_shared(c.dest)) snprintf(run.error, sizeof run.error, "fileshare.placeShared");     /* asked again at the copy itself */
    else {
        mkdir(backups_dir, 0700);
        run.skip_real = realpath(backups_dir, skip) ? skip : NULL;
        r = bk_snapshot(&run, time(NULL));
    }
    double secs = now_s() - t0;
    if (!r && clean) bkc_checked_write(machine, run.id, run_key);       /* what came before it is right, and so is this one */
    char (*ids)[BK_ID_LEN] = list_of(machine, &n);

    pthread_mutex_lock(&mu);
    bkc_wipe(run_key, sizeof run_key);
    relisted(gen, ids, n);
    state = S_IDLE;
    cur_file[0] = 0;
    if (r < 0 && gen != dest_gen) r = 1;                /* what failed there says nothing about the destination chosen meanwhile */
    if (r == 0) {
        last.ok = 1;
        last_error[0] = 0;
        if (gen == dest_gen) last_ok = time(NULL);      /* another destination was chosen meanwhile: that one has no backup yet */
    } else if (r < 0) {
        last.ok = 0;
        snprintf(last_error, sizeof last_error, "%s", run.error[0] ? run.error : "sys.unknown");
    } else {
        last.ok = -1;                   /* interrupted: resumed next time */
        snprintf(last_error, sizeof last_error, "backup.interrupted");
    }
    last.files = run.files;
    last.copied = run.copied;
    last.linked = run.linked;
    last.bytes = run.copied_bytes;
    last.errors = run.errors;
    last.secs = secs;
    last.when = time(NULL);
    last.vm_busy = run.vm_busy;
    last.vm_left_out = run.vm_left_out;
    last.vm_nnames = run.vm_nnames;
    memcpy(last.vm_names, run.vm_busy_names, sizeof last.vm_names);
    last.nsafes = run.safes_open < BK_SAFES ? (int)run.safes_open : BK_SAFES;
    for (int i = 0; i < last.nsafes; i++) {
        snprintf(last.safes[i].name, sizeof last.safes[i].name, "%s", run.safes[i].name);
        last.safes[i].copied = run.safes[i].copied;
    }
    snprintf(last.id, sizeof last.id, "%s", r == 0 ? run.id : "");
    char why[256];
    snprintf(why, sizeof why, "%s", last_error);
    emit();
    pthread_mutex_unlock(&mu);
    /* the log is a file on a disk too: without mu. Its level comes from its words (lordlog_level): "errors" only when
     * there were some */
    char errs[48] = "";
    if (run.errors) snprintf(errs, sizeof errs, ", %llu errors", (unsigned long long)run.errors);
    fprintf(stderr, "backup: %s in %.1f s: %llu files, %llu copied (%llu MB), %llu linked%s%s%s\n",
            r == 0 ? "done" : r > 0 ? "interrupted" : "failed", secs, (unsigned long long)run.files, (unsigned long long)run.copied,
            (unsigned long long)(run.copied_bytes >> 20), (unsigned long long)run.linked, errs,
            r < 0 ? ": " : "", r < 0 ? why : "");
    pthread_mutex_lock(&mu);
}

static void restore_step(void *ud, int i) {
    const char *const *rels = ud;
    pthread_mutex_lock(&mu);
    rres.index = i + 1;
    snprintf(rres.cur, sizeof rres.cur, "%s", rels[i]);
    emit();
    pthread_mutex_unlock(&mu);
}

static void do_restore(void) {
    Config c = cfg;
    char machine[PATH_MAX];
    int same = rjob.gen == dest_gen;
    rjob.pending = 0;
    char id[BK_ID_LEN], suffix[80], to[PATH_MAX], real[PATH_MAX];
    char *rels[BK_RESTORE_MAX];
    int n = rjob.nrels;
    memcpy(rels, rjob.rels, sizeof rels);            /* this thread owns them now: freed below */
    memset(rjob.rels, 0, sizeof rjob.rels);
    rjob.nrels = 0;
    snprintf(id, sizeof id, "%s", rjob.id);
    snprintf(suffix, sizeof suffix, "%s", rjob.suffix);
    snprintf(to, sizeof to, "%s", rjob.to);
    int replace = rjob.replace;
    memset(&rres, 0, sizeof rres);
    snprintf(rres.id, sizeof rres.id, "%s", id);
    rres.count = n;
    state = S_RESTORING;
    cancel_flag = 0;
    const uint8_t *k = take_key();
    int was_enc = dest_enc || cfg.encrypt;
    rres.recover = replace == BACKUP_RECOVER;
    emit();
    pthread_mutex_unlock(&mu);
    /* everything that asks a disk is asked here, where nobody waits: backup_restore_list only checked the words */
    uint8_t salt[BKC_SALT], chk[16];
    int enc = 0;
    BkItem *items = calloc((size_t)(n > 0 ? n : 1), sizeof *items);
    const char *no = !items ? "backup.restoreStartFailed" : !same || machine_dir(&c, machine, sizeof machine) ? "backup.noDestination" :
                     bk_dest_shared(c.dest) ? "fileshare.placeShared" : NULL;
    if (!no && to[0] && (!realpath(to, real) || !fsops_allowed(real) || fsops_protected(real))) no = "backup.destNotAllowed";
    if (!no) {
        int info = bkc_info_read(machine, salt, chk);
        enc = !info;
        /* encrypted files are never put back as if they were the person's own; and where backups are encrypted, one that says
         * it isn't, with encryption.json gone, is anybody's (until the person says Don't Encrypt) */
        if (info < 0 || (info > 0 && was_enc)) no = "backup.encUnreadable";
        else if (enc && !k) no = "backup.locked";
    }
    BkRestore o = { .cancel = &cancel_flag, .key = enc ? k : NULL };
    char folder[PATH_MAX] = "";
    int r = no ? -1 : replace == BACKUP_RECOVER ? bk_recover(machine, id, (const char *const *)rels, n, home, &o, folder, sizeof folder) :
            bk_restore_list(machine, id, (const char *const *)rels, n, to[0] ? real : home, replace, suffix, &o, items, restore_step, rels);
    if (no) snprintf(o.error, sizeof o.error, "%s", no);
    pthread_mutex_lock(&mu);
    bkc_wipe(run_key, sizeof run_key);
    state = S_IDLE;
    rres.done = 1;
    rres.ok = r == 0 && !o.errors;
    rres.files = o.files;
    rres.kept = o.kept_both;
    rres.replaced = o.replaced;
    rres.skipped = o.skipped;
    rres.errors = o.errors;
    rres.empty = o.empty;
    rres.links = o.links;
    memcpy(rres.names, o.names, sizeof rres.names);
    snprintf(rres.links_file, sizeof rres.links_file, "%s", o.links_file);
    snprintf(rres.folder, sizeof rres.folder, "%s", folder);
    rres.cur[0] = 0;
    for (int i = 0; i < n && r >= 0 && !rres.recover; i++) {
        if (items[i].r != -1) continue;
        if (rres.nfailed < RRES_FAILED) {
            snprintf(rres.failed[rres.nfailed].rel, sizeof rres.failed[0].rel, "%s", rels[i]);
            snprintf(rres.failed[rres.nfailed].error, sizeof rres.failed[0].error, "%s",
                     items[i].error[0] ? items[i].error : "backup.someFilesFailed");
        }
        rres.nfailed++;
    }
    snprintf(rres.error, sizeof rres.error, "%s", r > 0 ? "backup.interrupted" : o.error);
    int nfailed = rres.nfailed;
    look();                                 /* the room left, when it was restored onto that disk */
    emit();
    pthread_mutex_unlock(&mu);
    char rerrs[80] = "";
    if (o.errors || nfailed)
        snprintf(rerrs, sizeof rerrs, ", %llu errors, %d item(s) failed", (unsigned long long)o.errors, nfailed);
    if (o.empty || o.links)
        fprintf(stderr, "backup: not restored of %s: %llu files that aren't protected in it, %llu links\n", id, (unsigned long long)o.empty, (unsigned long long)o.links);
    if (no) fprintf(stderr, "backup: nothing restored of %s: %s\n", id, no);
    else if (replace == BACKUP_RECOVER) fprintf(stderr, "backup: recovered %llu unprotected files of %s into a folder of their own\n", (unsigned long long)o.files, id);
    else fprintf(stderr, "backup: restored %d item(s) of %s: %llu files, %llu kept alongside, %llu replaced%s\n",
            n, id, (unsigned long long)o.files, (unsigned long long)o.kept_both, (unsigned long long)o.replaced, rerrs);
    free(items);
    for (int i = 0; i < n; i++) free(rels[i]);
    pthread_mutex_lock(&mu);
}

static void do_delete(void) {
    Config c = cfg;
    char machine[PATH_MAX], id[BK_ID_LEN];
    int gen = dest_gen, n = 0;
    djob.pending = 0;
    snprintf(id, sizeof id, "%s", djob.id);
    if (djob.gen != gen || machine_dir(&c, machine, sizeof machine)) return;
    state = S_DELETING;
    emit();
    pthread_mutex_unlock(&mu);
    bk_delete(machine, id);
    char (*ids)[BK_ID_LEN] = list_of(machine, &n);
    pthread_mutex_lock(&mu);
    relisted(gen, ids, n);
    for (int i = 0; i < LS_SLOTS; i++) if (lss[i].st == LS_READY) lss[i].at = 0;
    state = S_IDLE;
    emit();
}

/* Unlock (or set up) encryption: Argon2 is slow, so it runs in this thread, never in the compositor. */
static void do_unlock(void) {
    char machine[PATH_MAX], pass[256];
    int create = ujob.create, gen = dest_gen;
    snprintf(pass, sizeof pass, "%s", ujob.pass);
    bkc_wipe(ujob.pass, sizeof ujob.pass);
    ujob.pending = 0;
    memset(&ures, 0, sizeof ures);
    if (ujob.gen != gen || machine_dir(&cfg, machine, sizeof machine)) { bkc_wipe(pass, sizeof pass); ures.done = 1; snprintf(ures.error, sizeof ures.error, "backup.noDestination"); emit(); return; }
    State before = state;
    state = S_UNLOCKING;
    emit();
    pthread_mutex_unlock(&mu);
    uint8_t salt[BKC_SALT], chk[16], k[BKC_KEY];
    int info = bkc_info_read(machine, salt, chk), r, save = 0;
    static char ids[4][BK_ID_LEN];
    DIR *md = info > 0 && create ? opendir(machine) : NULL;
    int unseen = info > 0 && create && !md && errno != ENOENT;
    if (md) closedir(md);
    if (info < 0 || unseen) r = -6;                       /* never a new encryption.json over one that can't be read */
    else if (!info) { r = bkc_unlock(machine, pass, k); if (r == -3) r = -6; }
    else if (!create) r = -2;
    else if (bk_list(machine, ids, 4) > 0) r = -3;           /* unencrypted backups already exist here */
    else {
        char m2[PATH_MAX + 4];
        snprintf(m2, sizeof m2, "%s", machine);
        for (char *p = m2 + 1; *p; p++) if (*p == '/') { *p = 0; mkdir(m2, 0700); *p = '/'; }
        mkdir(m2, 0700);
        r = bkc_setup(machine, pass, k);
    }
    bkc_wipe(pass, sizeof pass);
    pthread_mutex_lock(&mu);
    if (gen != dest_gen) r = -5;             /* the key of a destination that isn't it any more */
    ures.done = 1;
    ures.ok = r == 0;
    if (r == 0) { memcpy(key, k, sizeof key); have_key = 1; dest_enc = 1; check_go(); save = !cfg.encrypt; cfg.encrypt = 1; look_min = look(); }
    else snprintf(ures.error, sizeof ures.error, "%s", r == -1 ? "backup.wrongPassphrase" : r == -2 ? "backup.notEncrypted" :
                  r == -3 ? "backup.plainBackupsExist" : r == -5 ? "backup.interrupted" : r == -6 ? "backup.encUnreadable" : "backup.setupFailed");   /* code lines: the UI translates them */
    bkc_wipe(k, sizeof k);
    state = before == S_UNLOCKING ? S_IDLE : before;
    if (state == S_LOCKED || gen != dest_gen) state = S_IDLE;
    emit();
    if (save) {
        pthread_mutex_unlock(&mu);
        save_config();
        pthread_mutex_lock(&mu);
    }
}

static void *thread_main(void *arg) {
    (void)arg;
    quiet_thread();
    lowest();
    pthread_mutex_lock(&mu);
    for (;;) {
        unsigned seen = wakes;              /* read first: whatever changes from here on, away from mu too, is seen by wait_for */
        if (rjob.pending) { do_restore(); continue; }
        if (djob.pending) { do_delete(); continue; }
        if (ujob.pending) { do_unlock(); continue; }
        time_t now = time(NULL);
        if (!cfg.dest[0]) {
            next_due = 0; want_run = 0; run_look = 0;
            if (state != S_IDLE) { state = S_IDLE; emit(); }
            wait_for(seen, 0);
            continue;
        }
        look_go();                          /* one that couldn't start before */
        if (disk_known() < 2) { wait_for(seen, starved ? now + BATTERY_RECHECK : 0); continue; }
        time_t due = 0;
        if (want_run) due = now;
        else if (cfg.interval > 0) {
            due = last_ok ? last_ok + cfg.interval : now;
            if (last.ok == 0 && last_try && due < last_try + RETRY_FAIL) due = last_try + RETRY_FAIL;
            if (state == S_NODEST && due < last_try + RETRY_NODEST) due = last_try + RETRY_NODEST;
            if (due < started_at + START_DELAY) due = started_at + START_DELAY;
        }
        int told = next_due == due;
        next_due = due;
        if (due && due <= now) {
            /* a backup starts from what the disk says now, not when it was last looked at: whether it is there, whether
             * its backups are encrypted */
            if (!run_look) {
                run_look = look();
                struct timespec ts;
                clock_gettime(CLOCK_REALTIME, &ts);
                ts.tv_nsec += LOOK_QUIET_MS * 1000000L;
                if (ts.tv_nsec >= 1000000000L) { ts.tv_sec++; ts.tv_nsec -= 1000000000L; }
                while (wakes == seen && !pthread_cond_timedwait(&cv, &mu, &ts)) { }
                if (wakes == seen) emit();          /* a slow disk: the page says it is being checked */
                continue;
            }
            if (disk.seq < run_look) { wait_for(seen, starved ? now + BATTERY_RECHECK : 0); continue; }
            /* the key was for encrypted backups that aren't there any more: nothing is copied unencrypted instead */
            if (disk.usable && !disk.doubt && !dest_enc && have_key) { bkc_wipe(key, sizeof key); have_key = 0; }
            /* (a disk that isn't there, or can't be told encrypted or not, is do_snapshot's to say) */
            if (disk.usable && !disk.why && !disk.doubt && may_write() == RUN_LOCKED) {
                /* encrypted and no passphrase: wait for the user to enter it (never copy unencrypted) */
                run_look = 0;
                state = S_LOCKED;
                emit();
                wait_for(seen, 0);
                continue;
            }
            int batt = cfg.battery_pause && !user_pause;
            if (batt) {
                pthread_mutex_unlock(&mu);
                batt = on_battery();
                pthread_mutex_lock(&mu);
                if (wakes != seen) continue;
            }
            run_look = 0;
            want_run = 0;
            last_try = now;
            if (batt) {
                /* on battery: do not start; check again in a minute */
                on_batt_pause = 1;
                state = S_PAUSED;
                emit();
                want_run = 1;
                wait_for(seen, now + BATTERY_RECHECK);
                continue;
            }
            on_batt_pause = 0;
            do_snapshot();
            continue;
        }
        if (run_look) { run_look = 0; told = 0; }           /* cancelled while it waited for the disk */
        if (state != S_NODEST && state != S_IDLE) { state = S_IDLE; told = 0; }
        if (!told) emit();
        wait_for(seen, due);
    }
    return NULL;
}

int backup_start(const char *h, const char *u) {
    if (started || !h || !h[0] || !u) return -1;
    if (!realpath(h, home)) return -1;
    /* the snapshots' folder's name, <host>-<user>: the same rules as the lordos-backup command reading it (bkcli.h) */
    bkcli_user_part(u, user, sizeof user);
    char hn[64] = "lordos";
    gethostname(hn, sizeof hn - 1);
    hn[sizeof hn - 1] = 0;
    bkcli_host_part(hn, host, sizeof host);
    if (pathf(cfg_path, sizeof cfg_path, "%s/.config/lordos/backup.json", home)) return -1;
    pthread_condattr_t ca;
    pthread_condattr_init(&ca);
    pthread_cond_init(&cv, &ca);        /* CLOCK_REALTIME: backups follow wall-clock time */
    efd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    mlock(key, sizeof key);              /* the key never goes to swap */
    mlock(run_key, sizeof run_key);
    mlock(chk_key, sizeof chk_key);
    load_config();
    started_at = time(NULL);
    pthread_mutex_lock(&mu);
    if (cfg.dest[0]) look();                /* begun here, not by the thread: at the desktop's priority, not at the lowest */
    int r = detached(thread_main, NULL);
    if (!r) started = 1;
    else { dest_gen++; close(efd); efd = -1; }
    pthread_mutex_unlock(&mu);
    return r;
}

int backup_fd(void) { return efd; }

static char *status_text(void);
static int listed(const char *id);

void backup_dispatch(void (*fn)(const char *json)) {
    uint64_t v;
    if (efd < 0 || read(efd, &v, sizeof v) != sizeof v) return;
    char *j = started ? status_text() : NULL;           /* not backup_status_json: an answer never asks for another look */
    if (j) { fn(j); free(j); }
}

/* ---- API (main thread): memory only, never a disk ---- */

char *backup_status_json(void) {
    if (!started) return NULL;
    pthread_mutex_lock(&mu);
    look_if_old();
    pthread_mutex_unlock(&mu);
    return status_text();
}

static char *status_text(void) {
    pthread_mutex_lock(&mu);
    static char qf[1100], qe[600], qd[PATH_MAX * 2], qr[600], qn[BK_VM_NAMES * (BK_VM_NAME * 6 + 4) + 4],
                qs[BK_SAFES * (BK_VM_NAME * 6 + 48) + 4];
    json_quote(qf, sizeof qf, cur_file);
    {   /* last.machinesBusyNames: the names are clean UTF-8 (engine.c); json_quote escapes the rest */
        size_t o = 0;
        qn[o++] = '[';
        for (int i = 0; i < last.vm_nnames && i < BK_VM_NAMES; i++) {
            if (i) qn[o++] = ',';
            o += json_quote(qn + o, sizeof qn - o - 2, last.vm_names[i]);
        }
        qn[o++] = ']';
        qn[o] = 0;
    }
    {   /* last.safesOpen: [{ name, copied }] (names clean, as above) */
        size_t o = 0;
        qs[o++] = '[';
        for (int i = 0; i < last.nsafes; i++) {
            o += (size_t)snprintf(qs + o, sizeof qs - o, "%s{\"name\":", i ? "," : "");
            o += json_quote(qs + o, sizeof qs - o - 2, last.safes[i].name);
            o += (size_t)snprintf(qs + o, sizeof qs - o, ",\"copied\":%lld}", (long long)last.safes[i].copied);
        }
        qs[o++] = ']';
        qs[o] = 0;
    }
    json_quote(qe, sizeof qe, last_error);
    json_quote(qd, sizeof qd, choice.pending ? choice.dest : cfg.dest);
    json_quote(qr, sizeof qr, rres.error);
    /* restore.current (the item going) and restore.failed: [{ rel, error }] (file names: quoted) */
    static char qc[PATH_MAX * 3], qfail[RRES_FAILED * (PATH_MAX * 3 + 600) + 4];
    json_quote(qc, sizeof qc, rres.cur);
    {
        size_t o = 0;
        qfail[o++] = '[';
        for (int i = 0; i < rres.nfailed && i < RRES_FAILED; i++) {
            if (i) qfail[o++] = ',';
            o += (size_t)snprintf(qfail + o, sizeof qfail - o, "{\"rel\":");
            o += json_quote(qfail + o, sizeof qfail - o, rres.failed[i].rel);
            o += (size_t)snprintf(qfail + o, sizeof qfail - o, ",\"error\":");
            o += json_quote(qfail + o, sizeof qfail - o, rres.failed[i].error);
            qfail[o++] = '}';
        }
        qfail[o++] = ']';
        qfail[o] = 0;
    }
    /* check: what was found, but for the backups deleted since; at most CHECK_NAMED of them named, the newest */
    static char qk[CHECK_NAMED * 120 + 4];
    int nbad = 0;
    {
        size_t o = 0;
        qk[o++] = '[';
        for (int i = chk.st == CHK_DONE ? chk.r.nbackups - 1 : -1; i >= 0; i--) {
            const BkCheckOne *b = &chk.r.backups[i];
            if (!listed(b->id) || nbad++ >= CHECK_NAMED) continue;
            o += (size_t)snprintf(qk + o, sizeof qk - o, "%s{\"id\":\"%s\",\"clear\":%llu,\"empty\":%llu,\"unknown\":%llu}", nbad > 1 ? "," : "", b->id,
                                  (unsigned long long)b->clear, (unsigned long long)b->empty, (unsigned long long)b->unknown);
        }
        qk[o++] = ']';
        qk[o] = 0;
    }
    int found = chk.st == CHK_DONE && nbad;
    static char qfo[PATH_MAX * 2], qun[BK_NAMED * 1600 + 4];
    json_quote(qfo, sizeof qfo, rres.folder);
    {
        size_t o = 0;
        qun[o++] = '[';
        for (uint64_t i = 0; i < rres.empty && i < BK_NAMED; i++) {
            if (i) qun[o++] = ',';
            o += json_quote(qun + o, sizeof qun - o - 2, rres.names[i]);
        }
        qun[o++] = ']';
        qun[o] = 0;
    }
    static char qll[PATH_MAX * 2];
    json_quote(qll, sizeof qll, rres.links_file);
    size_t cap = 2048 + strlen(qfo) + strlen(qll) + strlen(qun) + strlen(qk) + strlen(qf) + strlen(qe) + strlen(qd) + strlen(qr) + strlen(qn) + strlen(qs) + strlen(qc) + strlen(qfail);
    char *s = malloc(cap);
    if (!s) { pthread_mutex_unlock(&mu); return NULL; }
    /* what the disk last said: null and "checking" until it answers, never "it isn't there" */
    int any = choice.pending || cfg.dest[0], known = choice.pending || !cfg.dest[0] ? 0 : disk_known();
    int checking = any && (known < 2 || (run_look && disk.seq < run_look));
    const char *avail = any && !known ? "null" : known && disk.avail ? "true" : "false";
    double freeb = known ? disk.freeb : -1, totalb = known ? disk.totalb : -1;
    snprintf(s, cap,
             "{\"state\":\"%s\",\"battery\":%s,\"userPause\":%s,\"dest\":%s,\"destAvailable\":%s,\"destFree\":%.0f,\"destTotal\":%.0f,"
             "\"checking\":%s,\"reads\":%u,\"choice\":{\"pending\":%s,\"done\":%s,\"ok\":%s,\"error\":\"%s\"},"
             "\"next\":%lld,\"lastOk\":%lld,"
             "\"progress\":{\"files\":%llu,\"totalFiles\":%llu,\"bytes\":%llu,\"totalBytes\":%llu,\"copied\":%llu,\"linked\":%llu,\"file\":%s},"
             "\"last\":{\"when\":%lld,\"ok\":%d,\"id\":\"%s\",\"files\":%llu,\"copied\":%llu,\"linked\":%llu,\"bytes\":%llu,\"errors\":%llu,\"secs\":%.1f,\"error\":%s,"
             "\"machinesBusy\":%llu,\"machinesBusyNames\":%s,\"machinesLeftOut\":%llu,\"safesOpen\":%s},"
             "\"restore\":{\"done\":%s,\"ok\":%s,\"id\":\"%s\",\"files\":%llu,\"keptBoth\":%llu,\"replaced\":%llu,\"skipped\":%llu,\"errors\":%llu,\"emptyKey\":%llu,\"links\":%llu,\"recover\":%s,\"folder\":%s,\"unprotected\":%s,\"linksFile\":%s,\"error\":%s,"
             "\"count\":%d,\"index\":%d,\"current\":%s,\"failedCount\":%d,\"failed\":%s},"
             "\"check\":{\"state\":\"%s\",\"files\":%llu,\"clear\":%llu,\"empty\":%llu,\"unknown\":%llu,\"errors\":%llu,\"count\":%d,\"backups\":%s},"
             "\"encryption\":true,\"encryptionUnreadable\":%s,\"destEncrypted\":%s,\"encrypted\":%s,\"locked\":%s,\"unlock\":{\"done\":%s,\"ok\":%s,\"error\":\"%s\"}}",
             state_names[state], on_batt_pause ? "true" : "false", user_pause ? "true" : "false", qd, avail, freeb, totalb,
             checking ? "true" : "false", reads, choice.pending ? "true" : "false", choice.done ? "true" : "false", choice.ok ? "true" : "false", choice.error,
             (long long)next_due, (long long)last_ok,
             (unsigned long long)run.files, (unsigned long long)run.total_files, (unsigned long long)run.bytes,
             (unsigned long long)run.total_bytes, (unsigned long long)run.copied, (unsigned long long)run.linked, qf,
             (long long)last.when, last.ok, last.id, (unsigned long long)last.files, (unsigned long long)last.copied,
             (unsigned long long)last.linked, (unsigned long long)last.bytes, (unsigned long long)last.errors, last.secs, qe,
             (unsigned long long)last.vm_busy, qn, (unsigned long long)last.vm_left_out, qs,
             rres.done ? "true" : "false", rres.ok ? "true" : "false", rres.id, (unsigned long long)rres.files, (unsigned long long)rres.kept,
             (unsigned long long)rres.replaced, (unsigned long long)rres.skipped, (unsigned long long)rres.errors, (unsigned long long)rres.empty,
             (unsigned long long)rres.links, rres.recover ? "true" : "false", qfo, qun, qll, qr,
             rres.count, rres.index, qc, rres.nfailed, qfail,
             chk.st == CHK_RUNNING ? "running" : chk.st == CHK_DONE ? "done" : "none", (unsigned long long)chk.files,
             found ? (unsigned long long)chk.r.clear : 0, found ? (unsigned long long)chk.r.empty : 0, found ? (unsigned long long)chk.r.unknown : 0,
             chk.st == CHK_DONE ? (unsigned long long)chk.r.errors : 0, nbad, qk,
             known == 2 && disk.doubt ? "true" : "false", dest_enc ? "true" : "false", dest_enc || cfg.encrypt ? "true" : "false", (dest_enc || cfg.encrypt) && !have_key ? "true" : "false",
             ures.done ? "true" : "false", ures.ok ? "true" : "false", ures.error);
    pthread_mutex_unlock(&mu);
    return s;
}

/* the settings as the person left them: a destination still being checked is already the one they see */
char *backup_config_json(void) {
    if (!started) return NULL;
    pthread_mutex_lock(&mu);
    Config c = cfg;
    if (choice.pending) snprintf(c.dest, sizeof c.dest, "%s", choice.dest);
    pthread_mutex_unlock(&mu);
    return config_text(&c);
}

int backup_configure(const char *json, char *err, size_t n) {
    if (!started) { lerr_set(err, n, "backup.notRunning", NULL); return -1; }
    if (strlen(json) > 60000) { lerr_set(err, n, "backup.configTooLarge", NULL); return -1; }
    Config c;
    if (parse_config(json, strlen(json), &c, err, n, 1)) return -1;
    pthread_mutex_lock(&mu);
    if (!choice.pending || strcmp(c.dest, choice.dest)) {       /* the one being checked: only the rest changes */
        /* the one in use is not asked for again: every backup looks at it before it starts */
        int check = c.dest[0] && strcmp(c.dest, cfg.dest), was = choice.seq++;
        if (check && (nlooks >= LOOKS_MAX || detached(check_main, (void *)(intptr_t)choice.seq))) {
            choice.seq = was;
            pthread_mutex_unlock(&mu);
            lerr_set(err, n, "backup.busy", NULL);
            return -1;
        }
        choice.pending = check;
        choice.done = choice.ok = !check;
        choice.run = 0;
        choice.error[0] = 0;
        snprintf(choice.dest, sizeof choice.dest, "%s", check ? c.dest : "");
        if (check) nlooks++;
        else set_dest(c.dest);
        reads++;
    }
    /* everything but the destination, at once */
    snprintf(c.dest, sizeof c.dest, "%s", cfg.dest);
    if (dest_enc) c.encrypt = 1;            /* backups that are encrypted stay so */
    cfg = c;
    wake();
    emit();
    pthread_mutex_unlock(&mu);
    if (save_config()) { lerr_set(err, n, "backup.saveFailed", NULL); return -1; }
    return 0;
}

int backup_choice(char *err, size_t n) {
    pthread_mutex_lock(&mu);
    int r = choice.pending ? 1 : choice.done && !choice.ok ? -1 : 0;
    if (n) snprintf(err, n, "%s", r < 0 ? choice.error : "");
    pthread_mutex_unlock(&mu);
    return r;
}

void backup_choice_drop(void) {
    pthread_mutex_lock(&mu);
    if (choice.pending) { choice.seq++; choice.pending = choice.run = choice.ok = 0; choice.done = 1; snprintf(choice.error, sizeof choice.error, "backup.destMissing"); reads++; emit(); }
    pthread_mutex_unlock(&mu);
}

long backup_look(void) {
    pthread_mutex_lock(&mu);
    long n = started && !choice.pending && cfg.dest[0] ? look() : 0;
    if (n) look_tell = n;
    pthread_mutex_unlock(&mu);
    return n;
}

int backup_looked(long look_no) {
    pthread_mutex_lock(&mu);
    int r = !started || (!choice.pending && (!cfg.dest[0] || (disk_known() == 2 && disk.seq >= look_no)));
    pthread_mutex_unlock(&mu);
    return r;
}

int backup_run_now(char *err, size_t n) {
    if (!started) { lerr_set(err, n, "backup.notRunning", NULL); return -1; }
    pthread_mutex_lock(&mu);
    int r = 0;
    if (choice.pending) choice.run = 1;                         /* as soon as that destination is taken */
    else if (!cfg.dest[0]) { lerr_set(err, n, "backup.noDestination", NULL); r = -1; }
    else if (state == S_RUNNING || state == S_RESTORING) { lerr_set(err, n, "backup.alreadyRunning", NULL); r = -1; }
    else { want_run = 1; user_pause = 0; if (state == S_NODEST) state = S_IDLE; last_try = 0; if (!run_look) run_look = look(); wake(); emit(); }
    pthread_mutex_unlock(&mu);
    return r;
}

void backup_pause(int on) {
    if (!started) return;
    pthread_mutex_lock(&mu);
    user_pause = on != 0;
    wake();
    emit();
    pthread_mutex_unlock(&mu);
}

void backup_cancel(void) {
    if (!started) return;
    pthread_mutex_lock(&mu);
    cancel_flag = 1;
    user_pause = 0;
    want_run = 0;
    choice.run = 0;
    wake();
    pthread_mutex_unlock(&mu);
}

/* the backups the last look found; NULL while it isn't known yet (the event says when: status().reads) */
char *backup_list_json(void) {
    if (!started) return NULL;
    pthread_mutex_lock(&mu);
    look_if_old();
    if (choice.pending || (cfg.dest[0] && disk_known() < 2)) { pthread_mutex_unlock(&mu); return NULL; }
    int n = cfg.dest[0] ? disk.n : 0;
    size_t cap = 64 + (size_t)n * 64;
    char *s = malloc(cap);
    size_t o = s ? (size_t)snprintf(s, cap, "[") : 0;
    for (int i = 0; s && i < n && o < cap; i++)
        o += (size_t)snprintf(s + o, cap - o, "%s{\"id\":\"%s\",\"time\":%lld}", i ? "," : "", disk.ids[i], (long long)bk_id_time(disk.ids[i]));
    if (s && o < cap) snprintf(s + o, cap - o, "]");
    pthread_mutex_unlock(&mu);
    return s;
}

/* with mu held */
static int listed(const char *id) {
    if (choice.pending || disk_known() < 2) return 0;
    for (int i = 0; i < disk.n; i++) if (!strcmp(disk.ids[i], id)) return 1;
    return 0;
}

int backup_snapshot_path(const char *id, char *out, size_t n) {
    if (!started || !bk_id_valid(id)) return -1;
    pthread_mutex_lock(&mu);
    int r = listed(id) && disk.real[0] ? pathf(out, n, "%s/%s", disk.real, id) : -1;      /* bk_list takes no links */
    pthread_mutex_unlock(&mu);
    return r;
}

typedef struct { char *name; int dir, link; double size, mtime; } Ent;
static int ent_cmp(const void *a, const void *b) {
    const Ent *x = a, *y = b;
    if (x->dir != y->dir) return y->dir - x->dir;
    return strcmp(x->name, y->name);
}

/* a folder of a backup, read from the disk (ls_main's thread) */
static char *ls_read(const char *machine, const char *id, const char *rel, int enc, char *err, size_t en) {
    char p0[PATH_MAX], snap[PATH_MAX], dir[PATH_MAX], real[PATH_MAX];
    if (pathf(p0, sizeof p0, "%s/%s", machine, id) || !realpath(p0, snap)) { lerr_set(err, en, "backup.noSuchBackup", NULL); return NULL; }
    if (pathf(dir, sizeof dir, "%s%s%s", snap, rel[0] ? "/" : "", rel)) { lerr_set(err, en, "backup.badPath", NULL); return NULL; }
    size_t sl = strlen(snap);
    if (!realpath(dir, real) || strncmp(real, snap, sl) || (real[sl] && real[sl] != '/')) { lerr_set(err, en, "backup.badPath", NULL); return NULL; }
    DIR *d = opendir(real);
    if (!d) { lerr_set(err, en, "backup.readFailed", NULL); return NULL; }
    Ent *v = NULL;
    size_t n = 0, cap = 0;
    struct dirent *e;
    while ((e = readdir(d)) && n < 20000) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char p[PATH_MAX];
        struct stat st;
        if ((size_t)snprintf(p, sizeof p, "%s/%s", real, e->d_name) >= sizeof p || lstat(p, &st)) continue;
        if (n == cap) { size_t nc = cap ? cap * 2 : 128; Ent *nv = realloc(v, nc * sizeof *nv); if (!nv) break; v = nv; cap = nc; }
        uint64_t size = (uint64_t)st.st_size;
        if (enc && S_ISREG(st.st_mode) && bkc_plain_size((uint64_t)st.st_size, &size)) size = 0;
        v[n] = (Ent){ strdup(e->d_name), S_ISDIR(st.st_mode), S_ISLNK(st.st_mode), (double)size, (double)st.st_mtim.tv_sec };
        if (v[n].name) n++;
    }
    closedir(d);
    if (n) qsort(v, n, sizeof *v, ent_cmp);
    size_t scap = 64 + n * 160;
    for (size_t i = 0; i < n; i++) scap += strlen(v[i].name) * 6;
    char *s = malloc(scap);
    size_t o = s ? (size_t)snprintf(s, scap, "[") : 0;
    for (size_t i = 0; i < n; i++) {
        if (s && o < scap) {
            char *q = malloc(strlen(v[i].name) * 6 + 3);
            if (q) {
                json_quote(q, strlen(v[i].name) * 6 + 3, v[i].name);
                o += (size_t)snprintf(s + o, scap - o, "%s{\"name\":%s,\"dir\":%s,\"link\":%s,\"size\":%.0f,\"mtime\":%.0f}", i ? "," : "", q,
                                      v[i].dir ? "true" : "false", v[i].link ? "true" : "false", v[i].size, v[i].mtime);
                free(q);
            }
        }
        free(v[i].name);
    }
    free(v);
    if (s && o < scap) snprintf(s + o, scap - o, "]");
    if (!s) lerr_set(err, en, "backup.readFailed", NULL);
    return s;
}

static void *ls_main(void *arg) {
    struct Ls *l = arg;                     /* nobody else writes a slot being read */
    quiet_thread();
    char err[160] = "", *j = ls_read(l->machine, l->id, l->rel, l->enc, err, sizeof err);
    pthread_mutex_lock(&mu);
    l->json = j;
    snprintf(l->err, sizeof l->err, "%s", err);
    l->at = now_s() - (j ? 0 : LS_KEEP - 3);        /* a failure is asked again soon */
    l->st = LS_READY;
    reads++;
    emit();
    pthread_mutex_unlock(&mu);
    return NULL;
}

/* A folder of a backup. NULL with err: why not. NULL with err empty: it is being read; ask again when status().reads
 * changes (js_backup.c gives JS null) */
char *backup_ls_json(const char *id, const char *rel, char *err, size_t en) {
    if (en) err[0] = 0;
    if (!bk_rel_valid(rel)) { lerr_set(err, en, "backup.badPath", NULL); return NULL; }
    if (!started || !bk_id_valid(id)) { lerr_set(err, en, "backup.noSuchBackup", NULL); return NULL; }
    char *out = NULL;
    double t = now_s();
    struct Ls *l = NULL;
    pthread_mutex_lock(&mu);
    if (choice.pending || (cfg.dest[0] && disk_known() < 2)) goto done;
    if (!listed(id)) { lerr_set(err, en, "backup.noSuchBackup", NULL); goto done; }
    for (int i = 0; i < LS_SLOTS; i++) {
        struct Ls *x = &lss[i];
        if (x->st != LS_FREE && x->gen == dest_gen && !strcmp(x->id, id) && !strcmp(x->rel, rel) && (x->st == LS_READING || t - x->at < LS_KEEP)) {
            if (x->st == LS_READING) goto done;
            out = x->json ? strdup(x->json) : NULL;
            if (!out) snprintf(err, en, "%s", x->err[0] ? x->err : "backup.readFailed");
            goto done;
        }
        if (x->st != LS_READING && (!l || (l->st != LS_FREE && (x->st == LS_FREE || x->at < l->at)))) l = x;
    }
    if (!l) goto done;                      /* every slot waits for a disk: the next to end says so, and it is asked again */
    free(l->rel);
    free(l->json);
    memset(l, 0, sizeof *l);
    l->gen = dest_gen;
    l->enc = dest_enc;
    snprintf(l->id, sizeof l->id, "%s", id);
    l->rel = strdup(rel);
    if (l->rel && !machine_dir(&cfg, l->machine, sizeof l->machine)) l->st = LS_READING;
    if (l->st == LS_READING && detached(ls_main, l)) l->st = LS_FREE;
    if (l->st == LS_FREE) lerr_set(err, en, "backup.readFailed", NULL);
done:
    pthread_mutex_unlock(&mu);
    return out;
}

int backup_restore_list(const char *id, const char *const *rels, int nrels, int replace, const char *suffix, const char *to,
                        char *err, size_t n) {
    if (!started) { lerr_set(err, n, "backup.notRunning", NULL); return -1; }
    /* the whole list is checked before anything is queued: every item as one restore is (bk_restore checks it again) */
    if (!bk_id_valid(id) || !bk_restore_list_valid(rels, nrels)) { lerr_set(err, n, "backup.badPath", NULL); return -1; }
    size_t sl = strlen(suffix);
    if (!sl || sl >= sizeof rjob.suffix || strchr(suffix, '/')) { lerr_set(err, n, "backup.badSuffix", NULL); return -1; }
    /* where it goes, and whether other computers have the backups open, are asked when it begins (do_restore): both read a disk */
    if (replace < 0 || replace > BACKUP_RECOVER || (replace == BACKUP_RECOVER && to && to[0])) { lerr_set(err, n, "backup.destNotAllowed", NULL); return -1; }
    if (to && to[0] && (to[0] != '/' || strlen(to) >= sizeof rjob.to)) { lerr_set(err, n, "backup.destNotAllowed", NULL); return -1; }
    char *copy[BK_RESTORE_MAX] = { 0 };
    for (int i = 0; i < nrels; i++)
        if (!(copy[i] = strdup(rels[i]))) { for (int k = 0; k < i; k++) free(copy[k]); lerr_set(err, n, "backup.restoreStartFailed", NULL); return -1; }
    pthread_mutex_lock(&mu);
    int r = 0;
    if (state == S_RUNNING || state == S_RESTORING || state == S_DELETING || rjob.pending || choice.pending) { lerr_set(err, n, "backup.busy", NULL); r = -1; }
    else {
        for (int i = 0; i < rjob.nrels; i++) free(rjob.rels[i]);
        snprintf(rjob.id, sizeof rjob.id, "%s", id);
        memcpy(rjob.rels, copy, sizeof rjob.rels);
        rjob.nrels = nrels;
        snprintf(rjob.suffix, sizeof rjob.suffix, "%s", suffix);
        snprintf(rjob.to, sizeof rjob.to, "%s", to ? to : "");
        rjob.replace = replace;
        rjob.gen = dest_gen;
        rjob.pending = 1;
        rres.done = 0;
        wake();
    }
    pthread_mutex_unlock(&mu);
    if (r) for (int i = 0; i < nrels; i++) free(copy[i]);
    return r;
}

int backup_restore(const char *id, const char *rel, int replace, const char *suffix, const char *to, char *err, size_t n) {
    const char *one[1] = { rel };
    return backup_restore_list(id, one, 1, replace, suffix, to, err, n);
}

int backup_delete(const char *id, char *err, size_t n) {
    if (!started) { lerr_set(err, n, "backup.notRunning", NULL); return -1; }
    if (!bk_id_valid(id)) { lerr_set(err, n, "backup.badId", NULL); return -1; }
    pthread_mutex_lock(&mu);
    int r = 0;
    if ((state != S_IDLE && state != S_NODEST) || choice.pending) { lerr_set(err, n, "backup.busy", NULL); r = -1; }
    else { snprintf(djob.id, sizeof djob.id, "%s", id); djob.gen = dest_gen; djob.pending = 1; wake(); }
    pthread_mutex_unlock(&mu);
    return r;
}

int backup_unlock(const char *pass, int create, char *err, size_t n) {
    if (!started) { lerr_set(err, n, "backup.notRunning", NULL); return -1; }
    size_t len = strlen(pass);
    if (len < (create ? 8u : 1u) || len >= sizeof ujob.pass) { lerr_set(err, n, create ? "backup.passphraseShort" : "backup.badPassphrase", NULL); return -1; }
    pthread_mutex_lock(&mu);
    int r = 0;
    if (!cfg.dest[0]) { lerr_set(err, n, "backup.noDestination", NULL); r = -1; }
    else if (state == S_RUNNING || state == S_RESTORING || state == S_UNLOCKING || ujob.pending || choice.pending) { lerr_set(err, n, "backup.busy", NULL); r = -1; }
    else {
        snprintf(ujob.pass, sizeof ujob.pass, "%s", pass);
        ujob.create = create != 0;
        ujob.gen = dest_gen;
        ujob.pending = 1;
        ures.done = 0;
        wake();
    }
    pthread_mutex_unlock(&mu);
    return r;
}

void backup_lock(void) {
    if (!started) return;
    pthread_mutex_lock(&mu);
    bkc_wipe(key, sizeof key);
    have_key = 0;
    check_forget();
    wake();                                 /* a backup about to start asks again */
    emit();
    pthread_mutex_unlock(&mu);
}

/* ---- several jobs (backup.h, docs/BACKUP-JOBS.md 16.5): not written yet. Without `at`, what there is today; with one, never the
 * first destination instead of the one that was asked for ---- */

static int no_jobs_yet(const BkAt *at, char *err, size_t n) {
    if (n) err[0] = 0;
    if (!at) return 0;
    lerr_set(err, n, "backup.notRunning", NULL);
    return 1;
}

char *backup_settings_json(void) { return NULL; }

int backup_settings_set(const char *json, char *err, size_t n) {
    (void)json;
    lerr_set(err, n, "backup.notRunning", NULL);
    return -1;
}

int backup_run_now_at(const BkAt *at, char *err, size_t n) { return no_jobs_yet(at, err, n) ? -1 : backup_run_now(err, n); }

int backup_pause_at(const BkAt *at, int on, char *err, size_t n) {
    if (no_jobs_yet(at, err, n)) return -1;
    backup_pause(on);
    return 0;
}

int backup_cancel_at(const BkAt *at, char *err, size_t n) {
    if (no_jobs_yet(at, err, n)) return -1;
    backup_cancel();
    return 0;
}

int backup_lock_at(const BkAt *at, char *err, size_t n) {
    if (no_jobs_yet(at, err, n)) return -1;
    backup_lock();
    return 0;
}

long backup_look_at(const BkAt *at, char *err, size_t n) { return no_jobs_yet(at, err, n) ? 0 : backup_look(); }

int backup_looked_at(const BkAt *at, long look_no) { return at ? 1 : backup_looked(look_no); }

char *backup_list_json_at(const BkAt *at, char *err, size_t n) { return no_jobs_yet(at, err, n) ? NULL : backup_list_json(); }

char *backup_ls_json_at(const BkAt *at, const char *id, const char *rel, char *err, size_t n) {
    return no_jobs_yet(at, err, n) ? NULL : backup_ls_json(id, rel, err, n);
}

int backup_restore_list_at(const BkAt *at, const char *id, const char *const *rels, int nrels, int replace, const char *suffix,
                           const char *to, char *err, size_t n) {
    return no_jobs_yet(at, err, n) ? -1 : backup_restore_list(id, rels, nrels, replace, suffix, to, err, n);
}

int backup_delete_at(const BkAt *at, const char *id, char *err, size_t n) { return no_jobs_yet(at, err, n) ? -1 : backup_delete(id, err, n); }

int backup_unlock_at(const BkAt *at, const char *pass, int create, char *err, size_t n) {
    return no_jobs_yet(at, err, n) ? -1 : backup_unlock(pass, create, err, n);
}

int backup_snapshot_path_at(const BkAt *at, const char *id, char *out, size_t n, char *err, size_t en) {
    return no_jobs_yet(at, err, en) ? -1 : backup_snapshot_path(id, out, n);
}
