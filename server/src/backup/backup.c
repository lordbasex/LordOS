/* backup.c — the scheduler of the backups and the thread that makes them (see backup.h and docs/BACKUP-JOBS.md 16).
 *
 *   ~/.config/lordos/backup-jobs.json   the settings: jobs, what each one copies, where to and when (jobs.h). Only
 *                                       backup_configure and backup_settings_set write it (lord.fs cannot: it decides
 *                                       where the data goes; it is in fsops_protected).
 *   ~/.config/lordos/backup.json        what a LordOS from before the jobs can do of them; written after it
 *   ~/.local/state/lordos/backup-state.json   when each destination was last seen and had a good backup, for the days its
 *                                       disk isn't there. It is shown and decides nothing: the disk's own list does.
 *
 * Everything of a destination (a job on a disk) is in its Dest: what its disk said, its key, its schedule, its run. There is one
 * thread for all of them, which takes one thing at a time (thread_main): a restore, a delete, what the person asked for, what is
 * due. It sleeps in pthread_cond_timedwait until the next backup (no polling). While copying:
 *   - nice 19 and "idle" I/O priority (setpriority/ioprio_set on its own tid), and
 *     posix_fadvise DONTNEED on what was copied: it does not evict the desktop's page cache;
 *   - on battery (with "pause on battery"), it stops and checks again every 60 s;
 *   - a user pause waits on the same condition variable (no polling).
 * The first scheduled backup waits 5 minutes after the session starts (jobs.h bkj_due).
 *
 * lord-server's own thread, which draws the desktop, never waits for a disk here (docs/MAIN-THREAD.md, "Backups and a
 * slow disk"). Three rules:
 *   - `mu` guards memory only: nothing touches a disk, /sys or the log while holding it. Who reads a disk copies what it
 *     needs, lets go, reads, takes `mu` again and looks whether that destination is still there (Dest gone);
 *   - a Dest is used without `mu` only by who holds it (hold, let_go). Its place never changes: another folder is another Dest;
 *   - what the interface asks is answered from memory. The disk is read by "looks", short threads of their own
 *     (look_main: room, encryption, the list of backups; check_main: a destination or a source just chosen; ls_main: a folder of
 *     a backup; open_main: a passphrase), and the event says when there is an answer. A disk that never answers holds its own
 *     look and nothing else. The backup thread waits for a look too, never for the disk, to decide, and takes another
 *     destination meanwhile. */
#include "backup.h"
#include "bkcli.h"
#include "bkopen.h"
#include "jobs.h"
#include "runsrc.h"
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
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <time.h>
#include <unistd.h>
#define BK_GATE_ONLY       /* this file writes more than backups: only job_file goes through it by name */
#include "bkgate.h"

#define BATTERY_RECHECK 60
#define LOOK_OLD 5.0                    /* s: somebody asks for the status and what is known is older: a new look */
#define LOOK_REST 300.0                 /* the same for the destinations that nobody is looking at */
#define LOOK_RUNNING 10.0               /* s between looks while a backup copies (the free space goes down) */
#define LOOK_QUIET 0.3                  /* s a run waits for its look before the page says "checking the disk" and another goes first */
#define LOOKS_MAX 16                    /* threads looking at destinations, checking or opening one, stuck ones included */
#define CHECK_NAMED 32                  /* backups with wrong files named in the status */
#define CHECK_NAMED_EACH 8              /* the same in each destination of status().jobs */
#define LS_SLOTS 6                      /* folders of backups being read or just read */
#define FOUND_TOLD 32                   /* other backups in the status, of all the disks */
#define LS_KEEP 30.0                    /* s a folder's listing is kept for whoever asked */
#define SEEN_SAVE 3600                  /* s between two saves of "last seen" with nothing else new */
#define LATE_AWAY (7 * 86400)           /* s without a backup of a disk that isn't there */
#define LATE_CHANCE 1800                /* s on since the start, or since it woke up, before any is late: the first wait, a failure and its wait */
#define STATUS_MAX (256u << 10)         /* bytes of the status: longer, and the names of what was left out go */
#define DESTS_MAX (BKJ_JOBS * BKJ_DESTS)
#define LOOK_PATHS 16                   /* disks looked at for backups of other computers */
#define KEYS_WAIT 3.0                   /* s a backup waits for whoever has its folder's lock: a look that puts the key set there */

/* Off until the maintainer decides: what was recovered from an encrypted Cloud folder (cloud/vfsrescue.h) is readable in the home
 * folder, but it may be the only copy of a change. 1 leaves it out of every backup; nothing else to change. */
#define LEAVE_OUT_RECOVERED_ENCRYPTED 0
static const char *const default_excl[] = { ".cache", ".local/share/Trash", ".local/share/lordos/apps",
                                            ".local/share/lordos/trash", ".thumbnails",
                                            /* words the person typed (imelearn.h): they stay on this computer */
                                            ".local/share/lordos/ime/learned", ".local/share/lordos/ime/learned.tmp",
#if LEAVE_OUT_RECOVERED_ENCRYPTED
                                            "Recovered Files/Encrypted folders",
#endif
                                            /* when the disks were last seen, and the file it is written to first */
                                            ".local/state/lordos/backup-state.json", ".local/state/lordos/backup-state.json.new",
                                            /* this computer's signing keys and its copies of the key sets (AGENTS.md J5), and what the encrypted backups had */
                                            ".local/share/lordos/backup", NULL };
_Static_assert(sizeof default_excl / sizeof *default_excl - 1 + BKJ_EXCLUDES <= BK_MAX_EXCL, "no exclusion of the person's is left out for lack of room");

typedef enum { S_IDLE, S_RUNNING, S_PAUSED, S_NODEST, S_RESTORING, S_DELETING, S_LOCKED, S_UNLOCKING } State;
static const char *const state_names[] = { "idle", "running", "paused", "nodest", "restoring", "deleting", "locked", "unlocking" };

/* backup.json, and what backup_configure is given: the first job with one destination */
typedef struct {
    char dest[PATH_MAX];                /* chosen folder (real path) */
    int interval;                       /* seconds; 0 = manual */
    int battery_pause;
    int encrypt;                        /* new destination is encrypted (crypt.h) */
    int nexcl;
    char excl[BKJ_EXCLUDES][256];
} Config;

typedef struct { uint64_t files, total_files, bytes, total_bytes, copied, linked; } Progress;
/* result of the last backup */
typedef struct {
    uint64_t files, copied, linked, bytes, errors, vm_busy, vm_left_out;
    double secs;
    int ok, vm_nnames;                  /* ok: 1, 0 failed, -1 interrupted. Before the first one, when is 0 and ok 1: not known isn't failed */
    time_t when;
    char id[BK_ID_LEN];
    char vm_names[BK_VM_NAMES][BK_VM_NAME];    /* running machines whose disks were carried over */
    int nsafes;                                 /* open safes that weren't copied */
    struct { char name[BK_VM_NAME]; time_t copied; } safes[BK_SAFES];
    int nstarted;                               /* machines of other disks that were started while they were copied */
    char started[BK_VM_NAMES][BK_VM_NAME];
    int nmissing;                               /* what the job covers and wasn't there */
    char missing[BK_MISSING][256];
} Last;

/* What must not be found in memory once it isn't needed: mlock'd, one place for each destination, given back when nobody holds
 * it. run is the backup thread's copy for one run (Lock, or the destination removed, never changes it halfway: the rest of the
 * backup would be encrypted with zeros), chk the check's */
typedef struct { uint8_t key[BKC_KEY], run[BKC_KEY], chk[BKC_KEY]; char pass[256]; } Secret;
static Secret secrets[DESTS_MAX + 32];      /* 32: removed ones that somebody still holds */
static char secret_used[DESTS_MAX + 32];

typedef struct { int is, ours, open; dev_t dev; ino_t ino; struct timespec t, dam; } SealedRead;
#define DAMAGED_SHOWN 20                   /* damaged backups named in the status */

/* A destination: a job on a disk */
typedef struct Dest {
    int refs, gone;                         /* gone: removed. Whoever holds it drops what it was doing */
    int pos;                                /* its place in its job, as the person sent it: the disks answer in any order */
    long no;                                /* never used again: a listing knows whose it is */
    char job[BKJ_ID], id[BKJ_ID], path[PATH_MAX], machine[PATH_MAX];
    char uuid[64], sub[PATH_MAX];           /* one on a disk that the system opens (jobs.h): machine is no folder then, and it is only opened by machine_open */
    /* one whose backups open with a key set (docs/BACKUP-KEYS.md, bkopen.h). Making them asks for nothing, so it is never "locked": what is closed is
     * looking and restoring. keys: the set, "" for the other kinds. ours: this computer makes backups with it; else it only restores, and writes nothing there */
    char keys[33], kstate[PATH_MAX];
    const char *folder;                     /* the end of machine */
    int ours, kopen;                        /* as they were at the last news */
    uint8_t ksha[32];
    BkjJob *cj;                             /* its settings, in `set`: with mu held and only while it isn't gone */
    BkjDest *cf;
    /* encryption: the key lives only in memory, for as long as the session lasts */
    Secret *sec;
    int have_key, enc;                      /* enc: its backups are encrypted, the disk said so */
    struct { int want, create, going, no; } open;      /* a passphrase given: want until it is taken, going meanwhile */
    struct { int asked, done, ok; char error[160]; } ures;
    /* what the last look at its disk said */
    struct {
        int known;                          /* 1 whether it is there and its room, 2 everything */
        int avail, usable;                  /* a folder; one that can be written, where backups may go */
        int doubt;                          /* encryption.json is there but can't be read: enc is what was known before */
        int same;                           /* on the home's own disk */
        const char *why;                    /* usable, but no backup goes there: the reason (a code) */
        double freeb, totalb, at;
        long seq;                           /* the look_want this answers */
        int n, nfound;
        char (*ids)[BK_ID_LEN], real[PATH_MAX];     /* the backups, oldest first, and their folder's real path */
        char now[PATH_MAX];                 /* of one with a uuid: where its disk has it now, checked (place.h) */
        double used;                        /* keyed: what its folder takes */
        int nothers;                        /* keyed: backups there that no computer of the set signed */
        int ndamaged;                       /* keyed: the ones that aren't whole. While there is one no room is freed there */
        char damaged[DAMAGED_SHOWN][BK_ID_LEN];
        uint32_t opens;                     /* of those, by their bits, the ones that something can still be restored of */
        int newer;                          /* keyed: made by a LordOS that this one doesn't know yet: no room is freed there either */
        int replaced;                       /* keyed: "later" is one that this computer replaced: its copy was damaged, and there is no other one */
        int older;                          /* keyed: a set from before that may be one that was replaced here (bko_look's doubt) */
        BkjFound later;                     /* keyed: a set there that isn't this computer's (later.set) */
        SealedRead read;                    /* keyed: what its list was read from (look_sealed) */
        BkjFound *found;                    /* the folders with backups on that disk, its own too (docs/BACKUP-JOBS.md 16.3) */
    } disk;
    long look_want, look_min;               /* looks asked for; an answer begun before look_min is out of date */
    long look_tell;                         /* backup_look's: its end is an event even with nothing new; 0: none */
    long run_look;                          /* the look a backup about to start waits for; 0: none */
    int looking, slow;                      /* a thread looks at it; the page was told that it takes long */
    double look_since, quiet, screen;       /* that look's start; until when run_look is waited for; somebody asked for its backups */
    struct { time_t ok, seen, oldest, saved, made; int count; } was;    /* backup-state.json: only shown. made: the newest there was, whole or not */
    /* when */
    State state;
    int pause, batt;                        /* the person's pause; waiting for the charger */
    long asked;                             /* the person asked for one: its turn; 0 no */
    time_t next, last_ok, last_try, stopped;    /* last_ok: from the disk or a run here. stopped: by the person, so not due again at once */
    int failed;
    /* its run */
    _Atomic int cancel;                     /* the engine stops at the next chance */
    int aside;                              /* … but to go on afterwards, and nobody is told */
    int silent;                             /* its disk hasn't answered for silent_s */
    int phase;                              /* what a backup of it is doing: BKP_… */
    double beat, last_emit, batt_at;
    BkRun run;                              /* the thread's own, without mu; what others see is prog */
    Progress prog;
    char cur_file[512], last_error[256], del[BK_ID_LEN], partial[BK_ID_LEN];    /* partial: a backup without one of its sources */
    Last last;
    /* its job's folders of other disks (runsrc.h): of the run that is going, the thread's own; and what came of each in the last one, for who looks */
    BkuRun *outside;
    BkuTold *places;
    int nplaces, looked_whole, forget;      /* looked_whole: its backups were asked which was the last whole one; forget: a folder was taken off the job */
    time_t nosource;                        /* none of what it copies was there then (0: it was): not a failure, and tried again as a disk that isn't there */
    /* are its encrypted backups encrypted as they should be? (check_run: once per unlock; docs/SYSTEM.md, "Backups made wrong
     * before 0.8.10.5") */
    struct { int st, stop; uint64_t files; BkCheck r; } chk;
} Dest;
enum { CHK_NONE, CHK_RUNNING, CHK_DONE };

/* a destination or a source that the last settings brought, checked on its own thread (check_main): then it is in `set`, or refused */
typedef struct Pend {
    struct Pend *next;
    int st, source, pos;                    /* pos: where among the job's destinations */
    int legacy, run, gone;                  /* legacy: backup_configure's (choice); run: back up when it is taken */
    char job[BKJ_ID], instead[BKJ_ID];      /* instead: the destination that goes when this one is taken */
    char rel[PATH_MAX];                     /* a source: where it is in the backup (bkj_at) */
    BkpPlace *place;                        /* …of another disk, as it was chosen */
    int inside;                             /* a destination that isn't asked for by who is at this computer: only where it always could be (AGENTS.md) */
    BkjDest d;                              /* a destination; its incl is this one's own */
    char sent[PATH_MAX], folder[BKJ_FOLDER], error[160];
} Pend;
enum { P_WAIT, P_CHECKING, P_TAKEN, P_REFUSED };

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv;
static int started, efd = -1;
static char home[PATH_MAX], user[64], host[64], cfg_path[PATH_MAX], jobs_path[PATH_MAX], state_path[PATH_MAX];
static BkjSet set;                          /* the settings: what was taken, without what is being checked (pends) */
static int old_unread;                                          /* backup.json couldn't be read, and is where it was: it isn't written */
static enum { SET_OK, SET_DAMAGED, SET_NEWER, SET_UNREAD } settings;    /* NEWER, UNREAD: backup-jobs.json isn't touched */
static struct { int interval, encrypt; } first_def = { 3600, 0 };       /* the first job's, while it has no destination */
static Dest *dests[DESTS_MAX];              /* in the order of the settings; each holds one of its refs */
static int ndests;
static Pend *pends;
static struct { int pending, done, ok, run; char dest[PATH_MAX], error[160]; } choice;     /* backup_configure's destination */
static time_t started_at, batt_until;       /* batt_until: on battery, asked again then */
static time_t woke_at;                      /* the computer slept until then (woke) */
static double slept = -1;                   /* s it had slept when that was last asked; -1: never */
static Dest *working;                       /* what the thread is doing, and with which */
static enum { W_NONE, W_BACKUP, W_RESTORE, W_DELETE } work;
static long work_no, ask_no, dest_no;
static pthread_cond_t wcv = PTHREAD_COND_INITIALIZER;   /* that work ended (watch_main) */
static double silent_s = 60;
static int nlooks, starved;                 /* threads; one couldn't start */
static unsigned wakes, reads;               /* wake() calls; the list or a folder asked for has news (status().reads) */
/* pending restore */
static struct { int pending, stop; Dest *d; char id[BK_ID_LEN], *rels[BK_RESTORE_MAX], suffix[80], to[PATH_MAX]; int nrels, replace, places, into; } rjob;    /* places: what was on other disks too; into: that goes to `to` */
_Static_assert(BACKUP_RESTORE_MAX == BK_RESTORE_MAX, "backup.h and engine.h agree on the list's length");
#define RRES_FAILED 8                       /* the items that failed, named in the status (the rest only counted) */
static struct {
    int done, ok, count, index, nfailed;
    uint64_t files, kept, replaced, skipped, errors, empty, links;
    int recover;                        /* BACKUP_RECOVER: into folder */
    char folder[PATH_MAX], names[BK_NAMED][256], links_file[PATH_MAX];
    char error[256], id[BK_ID_LEN], cur[PATH_MAX / 2], job[BKJ_ID], dest[BKJ_ID];
    struct { char rel[PATH_MAX / 2], error[256]; } failed[RRES_FAILED];
} rres;
static struct Ls { int st, enc; Dest *d; BkuTo *to; char keys[33]; long no; char id[BK_ID_LEN], *rel, *json, err[160]; double at; } lss[LS_SLOTS];
enum { LS_FREE, LS_READING, LS_READY };         /* d: held while it is read. to: of the backup's top folder, its job's folders of other disks */
/* the backups on disks that no job here writes, for whoever lost the computer that did (keysLook) */
static struct { int busy, again, n; char *paths[LOOK_PATHS], *json; } rescue;
static Dest *chk_of;                        /* the one whose encrypted backups are being checked; NULL: none */
static _Thread_local Dest *mine;            /* the engine's questions that don't say of which run they are (known_wrong, check_between) */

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

static int restores(const Dest *d);
/* What this thread writes from here on is d's, or nobody's: bkgate.h asks may_still right before each write, rename and deletion there, without mu */
static int may_still(void *ud) {
    pthread_mutex_lock(&mu);
    int r = !restores(ud);
    pthread_mutex_unlock(&mu);
    return r;
}
/* …and stop: what is asked at each file of what may take minutes there (bk_stop), or NULL when it is only a moment */
static void gate_with(Dest *d, int (*stop)(void *), void *ud) { bk_gate = (BkGate){ .may = may_still, .ud = d, .stop = stop, .sud = ud }; }
static void gate(Dest *d) { if (d) gate_with(d, NULL, NULL); else bk_gate = (BkGate){ .may = NULL }; }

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
static int of_place(const char *rel) { size_t n = sizeof BK_PLACES_DIR - 1; return !strncmp(rel, BK_PLACES_DIR, n) && (!rel[n] || rel[n] == '/'); }
static int hold_running_machine(BkRun *r, const char *rel) {
    char dir[PATH_MAX], as[PATH_MAX], top[32];
    size_t cut = 0;
    int place = of_place(rel);
    if (place) { if (bku_as(((Dest *)r->ud)->outside, rel, as, sizeof as, top, &cut)) return 0; rel = as; }
    size_t n = vm_backup_hold(rel);
    if (!n || n < cut) return 0;
    if ((size_t)snprintf(dir, sizeof dir, "%s%s%.*s", place ? top : r->home, place ? "" : "/", (int)(n - cut), rel + cut) >= sizeof dir) return 0;
    return vm_dir_active(dir, lordvm_pid_alive);
}
static int src_there(BkRun *r, int i) { return bku_there(((Dest *)r->ud)->outside, i); }

/* an open safe is known by its file's device and inode (safe/safelist.h, from /sys), never by its path */
static int open_safe(BkRun *r, dev_t dev, ino_t ino) {
    (void)r;
    SafeId id = { major(dev), minor(dev), ino };
    return safelist_find(&id, NULL);
}

static void emit(void) { if (efd >= 0) { uint64_t one = 1; if (write(efd, &one, sizeof one) < 0) { /* full: a notification is already pending */ } } }

/* something the backup thread decides by has changed (with mu held). It counts: a change made while the thread was
 * away from mu is seen before it sleeps (wait_until) */
static void wake(void) { wakes++; pthread_cond_broadcast(&cv); }

/* has it slept since the last time this was asked? (with mu held) What sleeps isn't CLOCK_MONOTONIC's time */
static void woke(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_BOOTTIME, &t)) return;
    double s = (double)t.tv_sec + t.tv_nsec / 1e9 - now_s();
    if (slept >= 0 && s - slept > 5) woke_at = time(NULL);
    slept = s > 0 ? s : 0;                  /* (the two clocks aren't read at once) */
}

static void check_go(void);
static void check_forget(Dest *d);
static void threads_go(void);
static long look(Dest *d);
static int key_places(char (*out)[PATH_MAX], int max);
static void keys_news(void);

/* ---- the destinations (all with mu held) ---- */

static Dest *hold(Dest *d) { d->refs++; return d; }
static void let_go(Dest *d) {
    if (!d || --d->refs) return;
    bkc_wipe(d->sec, sizeof *d->sec);
    secret_used[d->sec - secrets] = 0;
    free(d->disk.ids);
    free(d->disk.found);
    if (d->chk.st == CHK_DONE) bk_check_free(&d->chk.r);
    free(d->places);
    free(d);
}

static int covers(const char *a, const char *b) { size_t n = strlen(a); return !n || (!strncmp(a, b, n) && (!b[n] || b[n] == '/')); }
/* is mark of the source that is at `at` in the backup? The home's "" isn't of other disks' folders (jobs.h bkj_covers) */
static int src_covers(const char *at, const char *mark) { return covers(at, mark) && (at[0] || !of_place(mark)); }
static BkjJob *job_of(const char *id) { for (int i = 0; i < set.njobs; i++) if (!strcmp(set.j[i].id, id)) return &set.j[i]; return NULL; }
static Dest *dest_of(const char *job, const char *id) {
    for (int i = 0; i < ndests; i++) if (!strcmp(dests[i]->id, id) && (!job || !strcmp(dests[i]->job, job))) return dests[i];
    return NULL;
}
static Pend *pend_of(const char *job, const char *id) {
    for (Pend *p = pends; p; p = p->next) if (p->st <= P_CHECKING && !p->source && !strcmp(p->d.id, id) && !strcmp(p->job, job)) return p;
    return NULL;
}
/* the first job and its first destination: today's functions and the lordos-backup command are about them */
static BkjJob *first_job(void) { return job_of(BKJ_FIRST); }
static Dest *first(void) {
    BkjJob *j = first_job();
    return j && j->ndests ? dest_of(j->id, j->d[0].id) : NULL;
}
static int keyed(const Dest *d) { return d->keys[0] != 0; }
/* Is it only to restore from? What was on the disk when it was chosen stays as it is (jobs.h BkjDest.only); and one of a key set that this computer isn't in
 * can't be written either. Everything that writes in a destination's folder, or takes something out of it, asks this again right before (may_write, do_delete) */
/* (with mu held; of one that is gone nothing is known but that nothing is written there) */
static int only(const Dest *d) { return d->gone || d->cf->only; }
static int restores(const Dest *d) { return only(d) || (keyed(d) && !d->ours); }
static const char *restores_why(const Dest *d) { return only(d) ? "backup.restoreOnly" : d->disk.why ? d->disk.why : "backup.notJoined"; }
static int want_enc(const Dest *d) { return d->enc || d->cf->encrypt; }
/* Are they encrypted, or was it only asked for? For what is shown and what can be done about it, never for what may be written or
 * restored: that is want_enc, which only the person takes back, and only where they were never seen encrypted (sealed) */
static int is_enc(const Dest *d) { return d->enc || d->cf->sealed; }
/* they are (with mu held): from here on, whatever becomes of the disk. 1: to be saved */
static int seal(Dest *d) {
    if (d->cf->sealed && d->cf->encrypt) return 0;
    d->cf->sealed = d->cf->encrypt = 1;
    set.rev++;
    return 1;
}
/* encrypt is asked for in the settings (with mu held): from here on nothing more is written there in the clear, what is being
 * copied included */
static void enc_asked(Dest *d, const BkjDest *c) {
    if (!c->encrypt || want_enc(d)) return;
    if (working == d && work == W_BACKUP && !d->cancel) d->cancel = d->aside = 1;
}

/* an id nobody has */
static void new_id(char out[BKJ_ID]) {
    for (;;) {
        uint8_t b[4];
        char id[BKJ_ID];                        /* (out may be one of those looked at) */
        if (bkc_random(b, sizeof b)) { uint32_t x = (uint32_t)(now_s() * 1e6) + (uint32_t)++dest_no; memcpy(b, &x, sizeof b); }
        snprintf(id, sizeof id, "%02x%02x%02x%02x", b[0], b[1], b[2], b[3]);
        int used = job_of(id) || dest_of(NULL, id);
        for (Pend *p = pends; p && !used; p = p->next) used = !strcmp(p->d.id, id) || !strcmp(p->job, id);
        for (int i = 0; i < set.njobs && !used; i++) for (int k = 0; k < set.j[i].ndests; k++) used |= !strcmp(set.j[i].d[k].id, id);
        if (!used) { memcpy(out, id, sizeof id); return; }
    }
}

static void disk_forget(Dest *d) {
    free(d->disk.ids);
    free(d->disk.found);
    memset(&d->disk, 0, sizeof d->disk);
    d->disk.freeb = d->disk.totalb = -1;
}

/* the folder of its disk a destination writes in. -1: it has no name */
static int folder_of(const BkjJob *j, const BkjDest *c, char *out, size_t n) {
    if (!c->folder[0]) {
        size_t k = bkj_folder(j, host, user, out, n) ? n : strlen(out);
        if (!c->keys[0] || k == n) return k == n ? -1 : 0;
        return (size_t)snprintf(out + k, n - k, BKJ_V2) < n - k ? 0 : -1;
    }
    return (size_t)snprintf(out, n, "%s", c->folder) < n ? 0 : -1;
}
static int same_place(const Dest *d, const BkjDest *c) { return !strcmp(d->path, c->path) && !strcmp(d->cf->folder, c->folder) && !strcmp(d->keys, c->keys); }
static int pend_place(const Pend *p, const BkjDest *c) { return !strcmp(p->sent, c->path) && !strcmp(p->folder, c->folder) && !strcmp(p->d.keys, c->keys); }
/* is that folder one that is only restored from? With itself: the new ones go beside it also when they take its place in the job */
static int only_there(const BkjSet *s, const char *path, const char *folder) {
    for (int i = 0; i < s->njobs; i++) for (int k = 0; k < s->j[i].ndests; k++)
        if (s->j[i].d[k].only && !strcmp(s->j[i].d[k].path, path) && !strcmp(s->j[i].d[k].folder, folder)) return 1;
    return 0;
}
/* the other way round: one that is there already and makes its backups in it, or another that only restores. (One that is new gets a folder of its own) */
static int writes_there(const BkjSet *s, const char *path, const char *folder, const char *but) {
    char f[256];
    for (int i = 0; i < s->njobs; i++) for (int k = 0; k < s->j[i].ndests; k++) {
        const BkjDest *c = &s->j[i].d[k];
        const Dest *d = strcmp(c->id, but) ? dest_of(s->j[i].id, c->id) : NULL;
        if (!strcmp(c->id, but) || strcmp(c->path, path) || folder_of(&s->j[i], c, f, sizeof f) || strcmp(f, folder)) continue;
        if (c->only || (c->folder[0] && !only_there(&set, path, folder)) || (d && same_place(d, c))) return 1;
    }
    return 0;
}
/* a folder of a destination's own, beside the one it would have: "<host>-<user>~<its id>[.v2]". 0 */
static int folder_beside(const char *own, const BkjDest *c, char out[BKJ_FOLDER]) {
    char base[BKJ_FOLDER];
    snprintf(base, sizeof base, "%s", own);
    base[strcspn(base, "~.")] = 0;
    return c->id[0] && (size_t)snprintf(out, BKJ_FOLDER, "%s~%s%s", base, c->id, c->keys[0] ? BKJ_V2 : "") < BKJ_FOLDER ? 0 : -1;
}
/* another destination that writes in that folder of that disk (path), but for the one of that id: two jobs in one would be one history */
static int folder_taken(const BkjSet *s, const char *path, const char *folder, const char *but) {
    char f[256];
    for (int i = 0; i < s->njobs; i++) for (int k = 0; k < s->j[i].ndests; k++) {
        const BkjDest *c = &s->j[i].d[k];
        if (strcmp(c->id, but) && !strcmp(c->path, path) && !folder_of(&s->j[i], c, f, sizeof f) && !strcmp(f, folder)) return 1;
    }
    return 0;
}

#define KEYS_DIR ".local/share/lordos/backup"           /* bkopen.c's; "index-<destination>/" is what its last encrypted backup had (store.h state) */
/* what is known of its set now. 1: it is something else than it was */
static int keys_now(Dest *d) {
    uint8_t sha[32] = { 0 };
    int ours = bko_is(d->keys), open = bko_is_open(d->keys);
    bko_sha(d->keys, sha);
    int news = ours != d->ours || open != d->kopen || memcmp(sha, d->ksha, sizeof sha);
    d->ours = ours;
    d->kopen = open;
    memcpy(d->ksha, sha, sizeof sha);
    return news;
}

/* NULL: no memory, or too many removed ones still held */
static Dest *dest_new(const BkjJob *j, const BkjDest *c) {
    int s = 0;
    while (s < DESTS_MAX + 32 && secret_used[s]) s++;
    char folder[256];
    Dest *d = s < DESTS_MAX + 32 && ndests < DESTS_MAX && !folder_of(j, c, folder, sizeof folder) ? calloc(1, sizeof *d) : NULL;
    if (!d) return NULL;
    /* (/dev/null has nothing under it: whatever forgets that this one is opened by its disk writes nowhere) */
    if (pathf(d->machine, sizeof d->machine, "%s/" BK_DIRNAME "/%s", c->uuid[0] ? "/dev/null" : c->path, folder) || pathf(d->kstate, sizeof d->kstate, "%s/" KEYS_DIR "/index-%s", home, c->id)) { free(d); return NULL; }
    d->folder = strrchr(d->machine, '/') + 1;
    snprintf(d->keys, sizeof d->keys, "%s", c->keys);
    if (keyed(d)) keys_now(d);
    secret_used[s] = 1;
    d->sec = &secrets[s];
    d->refs = 1;
    d->no = ++dest_no;
    snprintf(d->job, sizeof d->job, "%s", j->id);
    snprintf(d->id, sizeof d->id, "%s", c->id);
    snprintf(d->path, sizeof d->path, "%s", c->path);
    snprintf(d->uuid, sizeof d->uuid, "%s", c->uuid);
    snprintf(d->sub, sizeof d->sub, "%s", c->sub);
    d->last.ok = 1;
    disk_forget(d);
    dests[ndests++] = d;
    return d;
}

/* Its folder, by a descriptor, and at, a path of it while that is open: engine.h bk_open, or runsrc.h bku_dest for one on a disk that the system opens. -1: errno.
 * Without mu: what it reads of d never changes. Everything that reads or writes a destination's folder gets there by here (or by look_main) */
static int machine_open(const Dest *d, int make, char at[BK_AT]) {
    if (!d->uuid[0]) return bk_open(d->machine, make, at);
    BkuDest o;
    int fd = bku_dest(d->path, d->uuid, d->sub, d->folder, make, &o) ? -1 : o.fd, e = errno;
    memcpy(at, o.at, sizeof o.at);
    if (fd >= 0) o.fd = -1;
    bku_shut(&o);
    errno = e;
    return fd;
}
/* why one of those can't be used, for d->disk.why, which is only compared and told */
static const char *dest_why(const char *err) {
    static const char *const v[] = { "backup.diskNoId", "backup.destInHome", "backup.destNotYours", "backup.destUnwritable" };
    for (size_t i = 0; i < sizeof v / sizeof *v; i++) if (lerr_has(err, v[i])) return v[i];
    return "backup.destOutside";
}

/* what came of the folders of other disks (with mu held). Without memory for it nothing is told of them, and then it isn't a whole one either (nplaces -1) */
static void put_places(Dest *d, const BkuTold *v, int n) {
    free(d->places);
    d->places = n > 0 ? malloc((size_t)n * sizeof *v) : NULL;
    d->nplaces = n > 0 && !d->places ? -1 : n;
    if (d->places) memcpy(d->places, v, (size_t)n * sizeof *v);
}
static int places_whole(const Dest *d) { return d->nplaces >= 0 && bku_whole(d->places, d->nplaces); }
static const BkjSource *place_in(const BkjJob *j, int n) { for (int i = 0; i < j->nsrc; i++) if (!j->src[i].rel && j->src[i].n == n) return &j->src[i]; return NULL; }
static int has_places(const BkjJob *j) { for (int i = 0; i < j->nsrc; i++) if (!j->src[i].rel) return 1; return 0; }

static void key_wipe(Dest *d) {
    bkc_wipe(d->sec->key, sizeof d->sec->key);
    d->have_key = 0;
    check_forget(d);
}

static void lock_one(Dest *d) {
    key_wipe(d);
    if (d->open.want || d->open.going) {        /* a passphrase on its way opens nothing any more */
        bkc_wipe(d->sec->pass, sizeof d->sec->pass);
        if (d->open.want) { d->ures.done = 1; d->ures.ok = 0; snprintf(d->ures.error, sizeof d->ures.error, "backup.interrupted"); }
        d->open.want = 0;
        d->open.no++;
    }
}

/* it isn't in the settings any more: nothing known, asked for or going on is for it. A restore from it goes on */
static void dest_drop(Dest *d) {
    for (int i = 0; i < ndests; i++) if (dests[i] == d) { memmove(&dests[i], &dests[i + 1], (size_t)(--ndests - i) * sizeof *dests); break; }
    lock_one(d);
    d->gone = 1;
    d->cj = NULL;
    d->cf = NULL;
    d->asked = 0;
    d->del[0] = 0;
    if (working == d && work == W_BACKUP) { d->cancel = 1; d->aside = 0; }
    reads++;
    wake();
    let_go(d);
}

/* after any change of `set`: each destination by its settings, in their order */
static void dests_order(void) {
    Dest *v[DESTS_MAX];
    int n = 0;
    for (int i = 0; i < set.njobs; i++) for (int k = 0; k < set.j[i].ndests; k++) {
        Dest *d = dest_of(set.j[i].id, set.j[i].d[k].id);
        if (!d || n == DESTS_MAX) continue;
        d->cj = &set.j[i];
        d->cf = &set.j[i].d[k];
        v[n++] = d;
    }
    if (n == ndests) memcpy(dests, v, (size_t)n * sizeof *v);
}

/* ---- the settings ---- */

/* reads the disk: only on check_main's thread */
static int valid_dest(const char *in, BkpPlace *out, char *real, size_t n, char *err, size_t en) {
    char r[PATH_MAX];
    struct stat st;
    if (!in[0]) { real[0] = 0; return 0; }
    if (in[0] != '/' || !realpath(in, r) || stat(r, &st) || !S_ISDIR(st.st_mode)) { lerr_set(err, en, "backup.destMissing", NULL); return -1; }
    if (out && !fsops_allowed(r)) {     /* a disk that the system opens (AGENTS.md J2): only Backups' own folder is ever made there */
        if (bkp_choose(r, 1, out, err, en) != BKP_OK) return -1;
        if (bk_dest_shared(out->path)) { lerr_set(err, en, "fileshare.placeShared", NULL); return -1; }
        snprintf(real, n, "%s", out->path);
        return 0;
    }
    if (!fsops_allowed(r) || fsops_protected(r)) { lerr_set(err, en, "backup.destOutside", NULL); return -1; }
    /* #208: not a Cloud account's folder. Snapshots hard-link what didn't change, which rclone's mount can't do (every
     * file would be copied again each time), and what was written keeps going up from rclone's queue after the backup
     * is stopped or its destination dropped: thousands of small files for hours, with the provider's rate limits */
    if (fsops_cloud_path(r)) { lerr_set(err, en, "backup.destCloud", NULL); return -1; }
    /* the home folder (or a folder of it, on its disk) is what is copied: the folder picker saved ~ itself once */
    if (bk_dest_in_source(r, home)) { lerr_set(err, en, "backup.destInHome", NULL); return -1; }
    if (bk_dest_shared(r)) { lerr_set(err, en, "fileshare.placeShared", NULL); return -1; }
    if (access(r, W_OK)) { lerr_set(err, en, "backup.destUnwritable", NULL); return -1; }
    /* a link may lead to a name with control characters, which the settings can't have: with it in them nothing more would be saved */
    if (!bk_rel_valid(r + 1)) { lerr_set(err, en, "backup.badDest", NULL); return -1; }
    snprintf(real, n, "%s", r);
    return 0;
}

/* backup.json's text as what the interface asks: its shape only, the disk is asked later (check_main) */
static int parse_config(const char *text, size_t len, Config *c, char *err, size_t en) {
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
    if (dest) {
        if ((dest[0] && dest[0] != '/') || strlen(dest) >= sizeof c->dest) { lerr_set(err, en, "backup.destMissing", NULL); r = -1; goto out; }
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
            if (c->nexcl >= BKJ_EXCLUDES) { lerr_set(err, en, "backup.tooManyExclusions", NULL); r = -1; goto out; }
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

/* the first job with its first destination, as backup.json says them (with mu held) */
static void first_config(Config *c) {
    const BkjJob *j = first_job();
    const Dest *d = first();
    memset(c, 0, sizeof *c);
    c->battery_pause = set.battery;
    c->interval = d ? d->cf->interval : first_def.interval;
    c->encrypt = d ? d->cf->encrypt : first_def.encrypt;
    if (d) snprintf(c->dest, sizeof c->dest, "%s", d->path);
    for (int i = 0; j && i < j->nexcl && c->nexcl < BKJ_EXCLUDES; i++) snprintf(c->excl[c->nexcl++], sizeof c->excl[0], "%s", j->excl[i]);
}

/* The texts of the two files as the settings are now (with mu held). What waits for a check isn't in them, nor what only makes
 * sense with it: a new job without a source yet, a mark under a source that isn't taken (without any left it copies nothing, it
 * isn't "everything"). A job whose sources are being changed is there with the ones it had (settle): a power cut finds it whole.
 * -1: no memory */
static int texts(char **jobs, char **old) {
    BkjSet v = set;
    int r = -1;
    *jobs = *old = NULL;
    if (!(v.j = calloc((size_t)set.njobs + 1, sizeof *v.j))) return -1;
    v.njobs = 0;
    for (int i = 0; i < set.njobs; i++) {
        const BkjJob *a = &set.j[i];
        if (!a->nsrc) continue;
        BkjJob *b = &v.j[v.njobs++];
        *b = *a;
        b->ndests = b->nsrc = 0;
        memset(b->d, 0, sizeof b->d);
        if (!(b->src = calloc((size_t)a->nsrc, sizeof *b->src))) goto out;
        for (int s = 0; s < a->nsrc; s++) if (a->src[s].st != BKJ_SRC_NEW) b->src[b->nsrc++] = a->src[s];
        for (int s = 0; s < a->nsrc; s++) if (a->src[s].st == BKJ_SRC_NEW && b->nsrc < BKJ_SOURCES) b->src[b->nsrc++] = a->src[s];
        for (int k = 0; k < a->ndests; k++) {
            BkjDest *e = &b->d[b->ndests];
            *e = a->d[k];
            e->incl = e->want = NULL;
            e->nincl = e->nwant = 0;
            if (a->d[k].incl) {
                if (!(e->incl = calloc((size_t)a->d[k].nincl + 1, sizeof *e->incl))) goto out;
                for (int m = 0; m < a->d[k].nincl; m++)
                    for (int s = 0; s < b->nsrc; s++) if (bkj_covers(&b->src[s], a->d[k].incl[m])) { e->incl[e->nincl++] = a->d[k].incl[m]; break; }
            }
            b->ndests++;
        }
    }
    *jobs = bkj_text(&v);
    *old = bkj_old_text(&v);
    r = *jobs && *old ? 0 : -1;
out:
    for (int i = 0; i < v.njobs; i++) {
        for (int k = 0; k < v.j[i].ndests + (r && i == v.njobs - 1); k++) if (k < BKJ_DESTS) free(v.j[i].d[k].incl);
        free(v.j[i].src);
    }
    free(v.j);
    if (r) { free(*jobs); free(*old); *jobs = *old = NULL; }
    return r;
}

/* on bgsave.c's worker, for backup.json: the jobs first, whole on the disk, and only then what an older LordOS can do of them
 * (docs/BACKUP-JOBS.md 16.2: a cut between the two is put right at the next start). data: both texts, with a 0 between */
static char *write_both(const char *dst, const char *was, size_t waslen, const char *data, size_t len, size_t *outlen) {
    (void)dst; (void)was; (void)waslen;
    size_t n = strnlen(data, len);
    char tmp[PATH_MAX + 8], dir[PATH_MAX];
    snprintf(tmp, sizeof tmp, "%s.new", jobs_path);
    snprintf(dir, sizeof dir, "%s", jobs_path);
    for (char *p = dir + strlen(home) + 1; *p; p++) if (*p == '/') { *p = 0; mkdir(dir, 0700); *p = '/'; }
    if (n >= len || bgsave_write_now(jobs_path, tmp, data, n, BGS_PRIVATE | BGS_FSYNC | BGS_SYNCDIR)) {
        fprintf(stderr, "backup: %s not saved: %s\n", jobs_path, strerror(errno));
        return NULL;
    }
    char *t = malloc(len - n);
    if (t) { memcpy(t, data + n + 1, len - n - 1); *outlen = len - n - 1; }
    return t;
}

/* Two threads saving at once: each text has its number from when it was made (with mu held), and an older one is never put after a
 * newer one, which has all that it says. Nobody makes its text again because others go on changing things */
static pthread_mutex_t putting = PTHREAD_MUTEX_INITIALIZER;     /* only for the moment that queueing takes */
typedef struct { long made, put; } Turns;                       /* made: with mu; put: with putting */

/* The settings as they are now, on bgsave.c's worker (without mu). With a backup-jobs.json that isn't ours to write there is only
 * the first job, and backup.json is what it always was */
static int save_config(void) {
    static Turns turns;
    char tmp[PATH_MAX + 8], *jobs = NULL, *old = NULL, *both = NULL;
    snprintf(tmp, sizeof tmp, "%s.new", cfg_path);
    Config *c = malloc(sizeof *c);
    int r = 0;
    pthread_mutex_lock(&mu);
    if (settings < SET_NEWER) r = texts(&jobs, &old);
    else if (c) { first_config(c); old = config_text(c); }
    long no = ++turns.made;
    pthread_mutex_unlock(&mu);
    free(c);
    size_t a = jobs ? strlen(jobs) + 1 : 0, b = old ? strlen(old) : 0;
    if (!old) r = -1;
    if (!r && jobs) {
        if ((both = malloc(a + b + 1))) { memcpy(both, jobs, a); memcpy(both + a, old, b + 1); }
        else r = -1;
    }
    if (!r) {
        pthread_mutex_lock(&putting);
        if (no > turns.put) {
            r = both ? bgsave_edit(cfg_path, tmp, write_both, both, a + b, BGS_PRIVATE | BGS_FSYNC | BGS_SYNCDIR)
                     : bgsave_put(cfg_path, tmp, old, b, BGS_PRIVATE | BGS_FSYNC | BGS_SYNCDIR);
            if (!r) turns.put = no;
        }
        pthread_mutex_unlock(&putting);
    }
    free(jobs);
    free(old);
    free(both);
    return r;
}

/* a file's text, whole: its bytes; -1 with *there: whether there is a file at all; -2 longer than max */
static ssize_t read_whole(const char *path, size_t max, char **out, int *there) {
    int fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    struct stat st;
    *out = NULL;
    *there = fd >= 0 || errno != ENOENT;
    if (fd < 0) return -1;
    char *b = !fstat(fd, &st) && S_ISREG(st.st_mode) ? malloc(max + 2) : NULL;
    size_t n = 0;
    ssize_t k = -1;
    while (b && n <= max && (k = read(fd, b + n, max + 1 - n)) != 0) {
        if (k < 0 && errno == EINTR) continue;
        if (k < 0) break;
        n += (size_t)k;
    }
    close(fd);
    if (!b || k < 0) { free(b); return -1; }
    if (n > max) { free(b); return -2; }
    b[n] = 0;
    *out = b;
    return (ssize_t)n;
}

/* ~/.local/state/lordos/backup-state.json: read at the start and written by the threads, never by the interface's */
static void state_load(void) {
    char *t, err[96];
    int there;
    ssize_t n = read_whole(state_path, BKJ_TEXT, &t, &there);
    JDoc doc;
    if (n < 0 || json_parse(t, (size_t)n, &doc, err, sizeof err)) { free(t); return; }
    const JVal *a = json_get(doc.root, "dests");
    double now = (double)time(NULL);
#define WHEN(o, k) ({ double v_ = json_num(o, k, 0); v_ > 0 && v_ <= now ? (time_t)v_ : (time_t)0; })
    for (const JVal *o = a && a->type == J_ARR ? a->kid : NULL; o; o = o->next) {
        const char *id = json_str(o, "id"), *e = json_str(o, "error");
        Dest *d = id ? dest_of(NULL, id) : NULL;
        if (!d) continue;
        d->was.ok = WHEN(o, "ok");
        d->was.seen = WHEN(o, "seen");
        d->was.oldest = WHEN(o, "oldest");
        double c = json_num(o, "count", 0);
        d->was.count = c > 0 && c <= BK_MAX_SNAPS ? (int)c : 0;
        d->was.made = WHEN(o, "made");
        d->stopped = WHEN(o, "stopped");
        BkuTold told[BK_PLACES];
        put_places(d, told, bku_parse(json_get(o, "places"), (time_t)now, told));
        time_t f = WHEN(o, "failed");
        if (f && e && lerr_is(e)) { d->last.ok = 0; d->last.when = f; snprintf(d->last_error, sizeof d->last_error, "%s", e); }
    }
#undef WHEN
    json_free(&doc);
    free(t);
}

static void state_save(void) {
    size_t cap = 64 + DESTS_MAX * 2048, o = 0, each = 0;
    char *s, q[1600], dir[PATH_MAX], tmp[PATH_MAX + 8];
    static Turns turns;
    pthread_mutex_lock(&mu);
    for (int i = 0; i < ndests; i++) if (dests[i]->nplaces > 0) each += (size_t)dests[i]->nplaces * 260;
    if (each < BKJ_TEXT / 2) cap += each; else each = 0;        /* (more than what is read at the start: without them) */
    if (settings >= SET_NEWER || !(s = malloc(cap))) { pthread_mutex_unlock(&mu); return; }     /* the ids are only of this session */
    long no = ++turns.made;
    o += (size_t)snprintf(s, cap, "{\"version\":1,\"dests\":[");
    for (int i = 0; i < ndests; i++) {
        Dest *d = dests[i];
        int bad = !d->last.ok && d->last.when;
        json_quote(q, sizeof q, bad ? d->last_error : "");
        o += (size_t)snprintf(s + o, cap - o, "%s\n{\"id\":\"%s\",\"ok\":%lld,\"seen\":%lld,\"count\":%d,\"oldest\":%lld,\"stopped\":%lld,\"failed\":%lld,\"error\":%s,\"made\":%lld,\"places\":", i ? "," : "", d->id,
                              (long long)d->was.ok, (long long)d->was.seen, d->was.count, (long long)d->was.oldest, (long long)d->stopped, bad ? (long long)d->last.when : 0, q, (long long)d->was.made);
        int k = bku_text(d->places, each && d->nplaces > 0 ? d->nplaces : 0, s + o, cap - o);
        o += k > 0 ? (size_t)k : 0;
        o += (size_t)snprintf(s + o, cap - o, k > 0 ? "}" : "[]}");
        d->was.saved = time(NULL);
    }
    pthread_mutex_unlock(&mu);
    o += (size_t)snprintf(s + o, cap - o, "]}\n");
    snprintf(dir, sizeof dir, "%s", state_path);
    for (char *p = dir + strlen(home) + 1; *p; p++) if (*p == '/') { *p = 0; mkdir(dir, 0700); *p = '/'; }
    snprintf(tmp, sizeof tmp, "%s.new", state_path);
    pthread_mutex_lock(&putting);
    if (no > turns.put && !bgsave_put(state_path, tmp, s, o, BGS_PRIVATE)) turns.put = no;
    pthread_mutex_unlock(&putting);
    free(s);
}

/* a file that can't be understood is kept under another name, never written over, nor over one kept before. 0 it is out of the way */
static int keep_bad(const char *path) {
    char bad[PATH_MAX + 16];
    for (int i = 1; i < 1000; i++) {
        if (i == 1) snprintf(bad, sizeof bad, "%s.bad", path); else snprintf(bad, sizeof bad, "%s.bad-%d", path, i);
        int r = renameat2(AT_FDCWD, path, AT_FDCWD, bad, RENAME_NOREPLACE);
        struct stat st;
        if (r && errno == EINVAL) r = !lstat(bad, &st) ? (errno = EEXIST, -1) : errno == ENOENT ? rename(path, bad) : -1;    /* a file system without it */
        if (r && errno == EEXIST) continue;
        if (!r) fprintf(stderr, "backup: %s can't be understood: kept as %s\n", path, strrchr(bad, '/') + 1);
        return r;
    }
    return -1;
}

/* At the start, before the desktop is drawn (docs/BACKUP-JOBS.md 16.2, jobs.h bkj_start). 1: the files are to be written again */
static int load_config(void) {
    char *jt, *ot;
    int jthere, othere, said = BKJ_OK, save = 0;
    ssize_t jn = read_whole(jobs_path, BKJ_TEXT, &jt, &jthere), on = read_whole(cfg_path, 65535, &ot, &othere);
    int todo = bkj_start(jthere ? jt ? jt : "" : NULL, jn > 0 ? (size_t)jn : 0, othere ? ot ? ot : "" : NULL, on > 0 ? (size_t)on : 0, &set, &said);
    if (todo < 0) { memset(&set, 0, sizeof set); set.battery = 1; settings = SET_UNREAD; old_unread = othere; }       /* no memory: nothing is written over */
    else {
        settings = said == BKJ_NEWER ? SET_NEWER : said == BKJ_DAMAGED ? SET_DAMAGED : SET_OK;
        /* one that couldn't be read at all may be right: it isn't ours to rename nor to write over */
        if ((jthere && jn == -1) || (othere && on == -1 && todo & BKJ_KEEP_OLD)) settings = SET_UNREAD;
        else if ((todo & BKJ_KEEP_JOBS && settings != SET_NEWER && keep_bad(jobs_path)) || (todo & BKJ_KEEP_OLD && settings != SET_NEWER && keep_bad(cfg_path))) settings = SET_UNREAD;
        save = settings < SET_NEWER && todo & (BKJ_WRITE_JOBS | BKJ_WRITE_OLD);
        old_unread = othere && on == -1;
        /* the jobs are right, and what an older LordOS says there can't be known: it is put aside, not written over */
        if (old_unread && settings < SET_NEWER && !(todo & BKJ_KEEP_OLD)) { if (keep_bad(cfg_path)) save = 0; else old_unread = 0; }
    }
    free(jt);
    free(ot);
    for (int i = 0; i < set.njobs; i++) for (int k = 0; k < set.j[i].ndests; k++) { Dest *d = dest_new(&set.j[i], &set.j[i].d[k]); if (d) d->pos = k; }
    dests_order();
    state_load();
    return save;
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

/* the same of a folder whose backups open with a key set: the ones that a computer of the set signed, when this one knows which they are; else what the names say,
 * which is only shown. -1: it can't be read, and what was known stays */
static char (*list_sealed(const Dest *d, int fd, int *n, int *others, int *ndam, char (*dam)[BK_ID_LEN], uint32_t *opens, int *newer))[BK_ID_LEN] {
    char (*ids)[BK_ID_LEN] = malloc(BK_MAX_SNAPS * sizeof *ids);
    BkoUse *u = bko_use(d->keys, d->folder, NULL, BKO_TO_LIST);
    if (!u) u = bko_use(d->keys, d->folder, NULL, BKO_OPENED);
    BstOne *all = u ? malloc(BK_MAX_SNAPS * sizeof *all) : NULL;
    *others = 0;
    *n = !ids || (u && !all) ? -1 : u ? bst_list(fd, &u->k, all, BK_MAX_SNAPS, others) : bst_names(fd, ids, BK_MAX_SNAPS);
    for (int i = 0; u && i < *n; i++) memcpy(ids[i], all[i].id, BK_ID_LEN);
    if (ndam) {
        const BkSealed any = { .state = d->kstate };
        int in_others;
        *ndam = bst_damaged(fd, &any, dam, DAMAGED_SHOWN, newer, &in_others);
        *opens = 0;
        for (int i = 0; i < *ndam; i++) *opens |= (uint32_t)bst_opens(fd, u ? &u->k : NULL, dam[i]) << i;
        if (u) *others -= in_others < *others ? in_others : *others;
    }
    free(all);
    bko_done(u);
    if (*n > 0) return ids;
    free(ids);
    return NULL;
}
static char (*list_now(const Dest *d, const char *at, int *n))[BK_ID_LEN] {
    int others, fd = -1;
    char p[BK_AT];
    if (!keyed(d)) return list_of(at, n);
    *n = 0;
    char (*ids)[BK_ID_LEN] = (fd = bk_open(at, 0, p)) >= 0 ? list_sealed(d, fd, n, &others, NULL, NULL, NULL, NULL) : NULL;
    if (fd >= 0) close(fd);
    return ids;
}

/* The rest of a look at one of those: its list, what it takes, and its key set, which is put there again when it changed here since (a change of how
 * they open gets to each disk like this; never over one that another computer changed: that one is told, and only opening it says whose it is) */
typedef struct { char (*ids)[BK_ID_LEN]; int n, others, same, older, ndamaged, newer, replaced; char damaged[DAMAGED_SHOWN][BK_ID_LEN]; uint32_t opens; double used; BkjFound later; const char *why; SealedRead read; } Sealed;
/* (without mu: nothing of its settings is read here. writes: this computer writes there, asked with mu right before) */
static void look_sealed(Dest *d, int fd, int writes, const SealedRead *was, Sealed *o) {
    BkfSet v[BKF_FILES];
    struct stat st;
    int n = bkf_list(fd, v, BKF_FILES), at = -1, doubt = -1, other = 0, unread = bko_unread(d->keys);
    SealedRead *q = &o->read;
    q->ours = bko_is(d->keys);
    q->open = bko_is_open(d->keys);
    for (int i = 0; i < n; i++) { char hex[33]; bkf_hex(v[i].set, hex); other |= strcmp(hex, d->keys) != 0; }
    if (other) o->why = "backup.keysOther";
    else if (q->ours) {
        if (bko_look(d->keys, v, n, &at, &doubt) && n >= 0 && writes && !bk_lock(fd)) {
            gate(d);                    /* and again at each thing it writes: it may have been removed, or only restore, since */
            if (bko_put(d->keys, fd, NULL) < 0 && errno != ECANCELED) fprintf(stderr, "backup: the key set wasn't written on a destination: %s\n", strerror(errno));
            gate(NULL);
            flock(fd, LOCK_UN);
        }
        o->older = doubt >= 0;
        if (writes && bko_outside(d->keys)) o->why = "backup.keysLeftOut";      /* (said before a backup fails for it) */
    } else if (n > 0) {
        at = bko_pick(d->keys, v, n, &o->replaced);
        if (unread || at < 0) o->why = "backup.keysUnread";
        else if (writes) o->why = "backup.keysLost";         /* it was making backups there: it had a copy, and it is gone. Opening them there gives it back */
    }
    else if (n == 0) o->why = unread ? "backup.keysUnread" : "backup.keysGone";
    if (at >= 0) {
        snprintf(o->later.set, sizeof o->later.set, "%s", d->keys);
        o->later.kn = v[at].n;
        o->later.mode = v[at].mode;
        o->later.nw = v[at].nw;
        for (int i = 0; i < v[at].nw; i++) { o->later.w[i].kind = v[at].w[i].kind; o->later.w[i].pin = v[at].w[i].pin; }
    }
    for (int i = 0; i < n; i++) bkf_free(&v[i]);
    /* nothing went in or out of the list since it was read: it isn't read again */
    int b = openat(fd, "backups", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (b >= 0 && !fstat(b, &st)) { q->is = 1; q->dev = st.st_dev; q->ino = st.st_ino; q->t = st.st_mtim; }
    if (b >= 0) close(b);
    char dam[PATH_MAX + 16];
    snprintf(dam, sizeof dam, "%s/damaged", d->kstate);
    if (!lstat(dam, &st)) q->dam = st.st_mtim;
    o->same = q->is && was->is && was->ours == q->ours && was->open == q->open && was->dev == q->dev && was->ino == q->ino && was->t.tv_sec == q->t.tv_sec && was->t.tv_nsec == q->t.tv_nsec && was->dam.tv_sec == q->dam.tv_sec && was->dam.tv_nsec == q->dam.tv_nsec;
    if (o->same) return;
    o->ids = list_sealed(d, fd, &o->n, &o->others, &o->ndamaged, o->damaged, &o->opens, &o->newer);
    o->used = (double)bst_used(fd);
    if (o->n < 0) { o->n = 0; if (!o->why) o->why = "backup.readFailed"; }
}

/* the list just read takes the old one's place (with mu held; ids is taken). 1: it is another */
static int put_list(Dest *d, char (*ids)[BK_ID_LEN], int n) {
    int news = n != d->disk.n || (n && memcmp(ids, d->disk.ids, (size_t)n * sizeof *ids));
    free(d->disk.ids);
    d->disk.ids = ids;
    d->disk.n = n;
    if (news) reads++;
    return news;
}

/* what is remembered of it for when it isn't there (with mu held). 1: worth saving now */
static int remember(Dest *d) {
    if (!d->disk.avail || d->disk.known < 2) return 0;
    time_t now = time(NULL), oldest = d->disk.n ? bk_id_time(d->disk.ids[0]) : 0, newest = d->disk.n ? bk_id_time(d->disk.ids[d->disk.n - 1]) : 0;
    int news = d->was.count != d->disk.n || d->was.made != newest || d->was.oldest != oldest || d->was.ok != d->last_ok || now - d->was.saved > SEEN_SAVE;
    d->was.count = d->disk.n;
    d->was.oldest = oldest;
    d->was.ok = d->last_ok;
    d->was.made = newest;
    d->was.seen = now;
    return news;
}

/* one of the short threads ends (with mu held): somebody who had no room for its own may start */
static void thread_ends(void) {
    nlooks--;
    int s = starved;
    starved = 0;
    threads_go();
    if (s) wake();
}

/* One look at a destination, and more while newer ones are asked for. What it finds is said in two steps: whether the
 * disk is there and its room, then its encryption and its backups, which a slow disk takes longer to list. */
static void *look_main(void *arg) {
    Dest *d = arg;                              /* held */
    quiet_thread();
    pthread_mutex_lock(&mu);
    while (!d->gone && d->disk.seq < d->look_want) {
        long seq = d->look_want;
        SealedRead was_read = d->disk.read;
        d->look_since = now_s();
        int was_there = d->disk.known && d->disk.avail, others = d->disk.known < 2 || !was_there || d->look_tell || !d->disk.found;
        int ask_whole = !d->last_ok && !d->looked_whole && has_places(d->cj);
        pthread_mutex_unlock(&mu);
        const int outside = d->uuid[0] != 0;        /* on a disk that the system opens: found by what it is, and looked at by what was opened */
        BkuDest o = { .top = -1, .fd = -1 };
        int e = 0;
        if (outside) { bku_dest(d->path, d->uuid, d->sub, d->folder, 0, &o); e = errno; }
        const char *path = outside ? o.path : d->path;
        char real[PATH_MAX] = "", dreal[PATH_MAX];
        struct stat st;
        struct statvfs v;
        double freeb = -1, totalb = -1;
        const char *why = NULL;
        /* one that can't be entered is what a disk leaves in /media, root's and closed, until it is opened again: the room and
         * the backups would be told of the system's own disk */
        int avail = outside && o.top < 0 ? o.refused : !stat(path, &st) && S_ISDIR(st.st_mode) && !access(path, X_OK);
        if (avail && path[0] && !statvfs(path, &v)) { freeb = (double)v.f_bavail * v.f_frsize; totalb = (double)v.f_blocks * v.f_frsize; }
        int usable = avail && (o.refused || (!access(path, W_OK) && realpath(path, dreal) && (outside || (fsops_allowed(dreal) && !fsops_protected(dreal)))));
        /* destinations saved before these were refused (#208 since 0.8.9.5, the home folder itself since 0.8.9.6.3), or
         * shared since then: no run, and the reason in the app */
        if (usable) why = o.refused ? dest_why(o.why) : fsops_cloud_path(dreal) ? "backup.destCloud" : bk_dest_shared(outside ? dreal : d->path) ? "fileshare.placeShared" :
                          bk_dest_in_source(dreal, home) ? "backup.destInHome" : NULL;
        int same = avail && !was_there && !o.refused ? bkj_same_disk(home, outside ? dreal : d->path) > 0 : -1;      /* asked when a disk comes */
        /* everything of ours is read by this descriptor: a folder that is a link isn't ours, and nothing is read nor written there */
        if (!outside && avail) { o.fd = bk_open(d->machine, 0, o.at); e = errno; }
        const char *at = o.at;
        int mfd = o.fd, link = mfd < 0 && avail && e == ELOOP, none = mfd < 0 && e == ENOENT;
        if (link && usable && !why) why = "backup.folderIsLink";
        pthread_mutex_lock(&mu);
        if (d->gone) { bku_shut(&o); break; }
        snprintf(d->disk.now, sizeof d->disk.now, "%s", outside && usable && !o.refused ? dreal : "");
        const char *so_far = keyed(d) && !why && usable && d->disk.known == 2 ? d->disk.why : why;       /* what its key set says is known after it is read */
        int writes = usable && !why && !only(d);            /* (also without its keys: those are lost, and it is told so) */
        int news = !d->disk.known || d->disk.avail != avail || d->disk.freeb != freeb || d->disk.totalb != totalb || d->disk.why != so_far;
        d->disk.avail = avail;
        d->disk.usable = usable;
        d->disk.why = so_far;
        d->disk.freeb = freeb;
        d->disk.totalb = totalb;
        if (same >= 0) d->disk.same = same;
        if (!d->disk.known) d->disk.known = 1;
        if (usable && d->state == S_NODEST) { d->state = S_IDLE; news = 1; }     /* it is back */
        if (news) emit();
        pthread_mutex_unlock(&mu);
        uint8_t salt[BKC_SALT], chk[16];
        int sealed = keyed(d), enc = sealed ? 0 : mfd >= 0 ? bkc_info_read(at, salt, chk) : !avail || link || none ? 1 : -1, n = 0;    /* 0 encrypted, 1 not, -1 in doubt */
        Sealed k = { .n = 0 };
        if (sealed && mfd >= 0) { look_sealed(d, mfd, writes, &was_read, &k); n = k.n; }
        char (*ids)[BK_ID_LEN] = sealed ? k.ids : mfd >= 0 ? list_of(at, &n) : NULL;
        if (n && !sealed && !realpath(at, real)) real[0] = 0;
        /* which was the last with everything, when nobody remembers it: one without a folder of another disk isn't it. (Of closed ones it can't be told) */
        time_t whole_at = ask_whole && mfd >= 0 && ids ? bku_last_whole(at, ids, n, NULL, sealed || enc <= 0) : -1;
        /* and the other backups there are, when the disk comes or somebody looks at the window */
        BkjFound *found = usable && others && !o.refused ? calloc(BKJ_FOUND, sizeof *found) : NULL;
        int nfound = found ? bkj_found(outside ? dreal : d->path, found, BKJ_FOUND) : 0;
        bku_shut(&o);
        pthread_mutex_lock(&mu);
        if (d->gone) { free(ids); free(found); break; }
        if (seq < d->look_min) { free(ids); free(found); continue; }        /* the thread changed the disk meanwhile: once more */
        /* only an answer changes what is known: a disk that isn't there, or can't be read, doesn't make its backups
         * unencrypted. Once seen encrypted it is saved (encrypt), so that it isn't forgotten either */
        int was = d->enc, doubt = enc < 0, save = 0;
        if (avail && !link && enc >= 0) d->enc = !enc;
        if (d->enc) save = seal(d);
        if (avail && !enc && d->have_key) {
            uint8_t its[16];
            bkc_check(d->sec->key, its);
            if (memcmp(its, chk, sizeof its)) key_wipe(d);      /* another disk in its place */
        }
        news = d->disk.known < 2 || d->enc != was || d->disk.doubt != doubt || save;
        if (found) {
            news |= nfound != d->disk.nfound || (nfound && memcmp(found, d->disk.found, (size_t)nfound * sizeof *found));
            free(d->disk.found);
            d->disk.found = found;
            d->disk.nfound = nfound;
        }
        if (d->disk.known < 2) reads++;
        d->disk.known = 2;
        d->disk.doubt = doubt;
        snprintf(d->disk.real, sizeof d->disk.real, "%s", real);
        if (sealed) {
            news |= d->disk.why != (why ? why : k.why) || memcmp(&d->disk.later, &k.later, sizeof k.later) || d->disk.older != k.older || d->disk.replaced != k.replaced;
            d->disk.older = k.older;
            d->disk.why = why ? why : k.why;
            d->disk.later = k.later;
            d->disk.replaced = k.replaced;
            if (keys_now(d)) { news = 1; wake(); look(d); }         /* what couldn't be read before was read by this look (bko_unread): it goes on, and it is looked at with it */
            if (!k.same) {
                news |= d->disk.used != k.used || d->disk.nothers != k.others || d->disk.newer != k.newer || d->disk.ndamaged != k.ndamaged || d->disk.opens != k.opens || memcmp(d->disk.damaged, k.damaged, sizeof k.damaged);
                d->disk.ndamaged = k.ndamaged;
                d->disk.opens = k.opens;
                d->disk.newer = k.newer;
                memcpy(d->disk.damaged, k.damaged, sizeof k.damaged);
                d->disk.used = k.used;
                d->disk.nothers = k.others;
                d->disk.read = k.read;
            }
        }
        if (k.same) n = d->disk.n; else news |= put_list(d, ids, n);
        int whole = n && !strcmp(d->disk.ids[n - 1], d->partial) ? n - 1 : n;       /* the last good one */
        time_t newest = whole ? bk_id_time(d->disk.ids[whole - 1]) : 0;
        if (!d->last_ok && newest > 0) d->last_ok = !has_places(d->cj) ? newest : whole_at >= 0 ? whole_at : d->was.ok;
        if (ask_whole && avail) d->looked_whole = 1;
        /* the failure of another session (state_load), and a backup made since then by another LordOS */
        if (!d->last_try && !d->last.ok && newest > d->last.when) { d->last.ok = 1; d->last.when = 0; d->last_error[0] = 0; news = 1; }
        d->disk.seq = seq;
        d->disk.at = now_s();
        int tell = remember(d);
        check_go();
        if (d->look_tell && seq >= d->look_tell) { d->look_tell = 0; news = 1; }
        if (news) emit();
        wake();
        if (save || tell) {
            pthread_mutex_unlock(&mu);
            if (save) save_config();
            if (tell) state_save();
            pthread_mutex_lock(&mu);
        }
    }
    d->looking = 0;
    let_go(d);
    thread_ends();
    pthread_mutex_unlock(&mu);
    return NULL;
}

/* starts the look somebody asked for, unless one is going (with mu held) */
static void look_go(Dest *d) {
    if (d->looking || d->disk.seq >= d->look_want) return;
    if (nlooks >= LOOKS_MAX || detached(look_main, d)) { starved = 1; return; }
    hold(d);                                    /* (the thread waits for mu) */
    d->look_since = now_s();
    d->looking = 1;
    nlooks++;
}

/* asks for a look begun from now on (with mu held); its number: done when disk.seq reaches it */
static long look(Dest *d) { long n = ++d->look_want; look_go(d); return n; }

/* somebody asks and what is known is old: a new look (with mu held) */
static void look_if_old(Dest *d, double old) {
    if (!d->looking && (!d->disk.seq || now_s() - d->disk.at > old)) look(d);
}

/* ---- what the settings brought and only the disk can say ---- */

static void rels_free(char **v, int n) { for (int i = 0; v && i < n; i++) free(v[i]); free(v); }
static int strs_same(char *const *a, int na, char *const *b, int nb) {
    if (!a != !b || na != nb) return 0;
    for (int i = 0; i < na; i++) if (strcmp(a[i], b[i])) return 0;
    return 1;
}
/* its own copy of some rels: the settings may change while who needs them is using them */
static char **rels_copy(const char *const *v, int n) {
    char **o = calloc((size_t)n + 1, sizeof *o);
    for (int i = 0; o && i < n; i++) if (!(o[i] = strdup(v[i]))) { while (i) free(o[--i]); free(o); return NULL; }
    return o;
}
static void marks_free(BkjDest *c) {
    rels_free(c->incl, c->nincl);
    rels_free(c->want, c->nwant);
    c->incl = c->want = NULL;
    c->nincl = c->nwant = c->edit = 0;
}
static void pend_free(Pend *p) { marks_free(&p->d); free(p->place); free(p); }

/* out of the list; a thread that is on it frees it when its disk answers */
static void pend_drop(Pend *p) {
    for (Pend **q = &pends; *q; q = &(*q)->next) if (*q == p) { *q = p->next; break; }
    if (p->legacy && p->st <= P_CHECKING) { choice.pending = choice.run = 0; }
    if (p->st == P_CHECKING) p->gone = 1; else pend_free(p);
}

static void src_free(BkjSource *s) { free(s->rel); free(s->path); free(s->uuid); free(s->sub); }
/* j has one more, the same as s. -1: no memory */
static int src_add(BkjJob *j, const BkjSource *s, int st) {
    BkjSource *v = realloc(j->src, (size_t)(j->nsrc + 1) * sizeof *v);
    if (!v) return -1;
    j->src = v;
    BkjSource n = { .rel = s->rel ? strdup(s->rel) : NULL, .n = s->n, .empty = s->empty, .file = s->file, .path = s->path ? strdup(s->path) : NULL,
                    .uuid = s->uuid ? strdup(s->uuid) : NULL, .sub = s->sub ? strdup(s->sub) : NULL, .st = st };
    if (!n.rel != !s->rel || !n.path != !s->path || !n.uuid != !s->uuid || !n.sub != !s->sub) { src_free(&n); return -1; }
    v[j->nsrc++] = n;
    return 0;
}
static void src_remove(BkjJob *j, int i) { src_free(&j->src[i]); memmove(&j->src[i], &j->src[i + 1], (size_t)(--j->nsrc - i) * sizeof *j->src); }
static void dest_conf_remove(BkjJob *j, int i) {
    marks_free(&j->d[i]);
    memmove(&j->d[i], &j->d[i + 1], (size_t)(--j->ndests - i) * sizeof *j->d);
}

/* An edit of the sources. Only the disk says whether a new source can be copied, and until it has said it of all of them the job
 * goes on as it was: here, in what is copied and in the files. So while a job has a source being checked,
 *   - what the edit takes out is still in it (BKJ_SRC_LEAVING), and what it brought and was taken is BKJ_SRC_NEW;
 *   - each destination's `want` is what the edit marks there, and `incl` what it had, which is what is copied (edit 1; 2: a
 *     destination that is new too, and had nothing).
 * With the last answer (settle) all of it is done, or, if one was refused, nothing is taken out: a source given in the place of
 * another doesn't leave the job without both. The window is told of the edit, as the person sent it (backup_settings_json). */

static int src_being(const BkjJob *j) {
    for (const Pend *p = pends; p; p = p->next) if (p->source && p->st <= P_CHECKING && !strcmp(p->job, j->id)) return 1;
    return 0;
}
/* is there a source for that mark, taken or being checked? leaving: 1 also one that the edit takes out, 2 only those */
static int has_source(const BkjJob *j, const char *mark, int leaving) {
    for (int i = 0; i < j->nsrc; i++)
        if ((j->src[i].st == BKJ_SRC_LEAVING ? leaving : leaving < 2) && bkj_covers(&j->src[i], mark)) return 1;
    for (Pend *p = pends; p && leaving < 2; p = p->next) if (p->source && p->st <= P_CHECKING && !strcmp(p->job, j->id) && src_covers(p->rel, mark)) return 1;
    return 0;
}
static void marks_left(const BkjJob *j, BkjDest *c) {
    int n = 0;
    for (int m = 0; m < c->nincl; m++) if (has_source(j, c->incl[m], 1)) c->incl[n++] = c->incl[m]; else free(c->incl[m]);
    c->nincl = n;                               /* none left: that destination copies nothing, never everything */
}
/* c is of a job with an edit going, and has just what the person sent: from now on that is `want`. had: what it copies until then;
 * NULL: it is new, and copies what is there already of it. -1: no memory, and c is as it was */
static int edit_begin(const BkjJob *j, BkjDest *c, const BkjDest *had) {
    int old = had && had->edit != 2;
    const BkjDest *o = old ? had : c;
    char **v = o->incl ? rels_copy((const char *const *)o->incl, o->nincl) : NULL;
    if (o->incl && !v) return -1;
    int n = o->nincl;
    if (c != had || !c->edit) { c->want = c->incl; c->nwant = c->nincl; }
    c->incl = v;
    c->nincl = n;
    c->edit = old ? 1 : 2;
    if (!old) marks_left(j, c);
    return 0;
}
/* the edit is done, or undone, in one destination. bad: a source was refused, and those that were leaving stay. Without memory for
 * it, it goes on with what it had. 1: it copies something else now */
static int edit_end(const BkjJob *j, BkjDest *c, int bad) {
    char **was = c->edit && c->incl ? rels_copy((const char *const *)c->incl, c->nincl) : NULL;
    int nwas = c->nincl, all_was = !c->incl, changed = 0;
    if (c->edit && bad && c->edit == 1 && c->want) {        /* the marks that still have where, and what it had of those that stay */
        char **v = calloc((size_t)(c->nwant + c->nincl + j->nsrc) + 1, sizeof *v), *t;
        int n = 0, no = !v;
        for (int i = 0; !no && i < c->nwant; i++) if (has_source(j, c->want[i], 0)) { if ((t = strdup(c->want[i]))) v[n++] = t; else no = 1; }
        int all = !c->incl && !n;                           /* none is left of the edit: everything, as it was */
        for (int i = 0; !no && !all && !c->incl && i < j->nsrc; i++) if (j->src[i].st == BKJ_SRC_LEAVING) { char b[32]; if ((t = strdup(bkj_at(&j->src[i], b)))) v[n++] = t; else no = 1; }
        for (int i = 0; !no && c->incl && i < c->nincl; i++) if (has_source(j, c->incl[i], 2)) { if ((t = strdup(c->incl[i]))) v[n++] = t; else no = 1; }
        if (no || all || n > BKJ_MARKS) rels_free(v, n);
        else { rels_free(c->incl, c->nincl); c->incl = v; c->nincl = n; }
    } else if (c->edit) {
        rels_free(c->incl, c->nincl);
        c->incl = c->want;
        c->nincl = c->nwant;
        c->want = NULL;
    }
    rels_free(c->want, c->nwant);
    c->want = NULL;
    c->nwant = 0;
    marks_left(j, c);
    if (c->edit) changed = all_was ? c->incl != NULL : !strs_same(was, nwas, c->incl, c->nincl);
    c->edit = 0;
    rels_free(was, nwas);
    return changed;
}

/* a source is taken (with mu held) */
static const char *source_taken(BkjJob *j, Pend *p) {
    int n = 0;
    for (int i = 0; i < j->nsrc; i++) n += j->src[i].st != BKJ_SRC_LEAVING;
    if (n >= BKJ_SOURCES) return "backup.tooManyJobs";
    if (!p->place) return src_add(j, &(BkjSource){ .rel = p->rel }, BKJ_SRC_NEW) ? "backup.busy" : NULL;
    BkpPlace *w = p->place;                     /* as its disk says it is (check_main) */
    int had = bkj_place_find(j, w->uuid, w->sub);
    if (had >= 0 && j->src[had].st != BKJ_SRC_LEAVING) return "backup.sourceElsewhere";
    BkjSource s = { .n = w->n, .empty = w->empty };
    if (bkj_place_set(&s, w->path, w->uuid, w->sub, w->file)) return "backup.badPath";
    int no = src_add(j, &s, BKJ_SRC_NEW);
    src_free(&s);
    return no ? "backup.busy" : NULL;
}

/* out of the settings, with its destinations and what was being checked for it (with mu held) */
static void job_remove(BkjJob *j) {
    for (Pend *p = pends, *q; p; p = q) { q = p->next; if (!p->source && p->st <= P_CHECKING && !strcmp(p->job, j->id)) pend_drop(p); }
    while (j->ndests) { Dest *d = dest_of(j->id, j->d[0].id); if (d) dest_drop(d); dest_conf_remove(j, 0); }
    BkjSet one = { .njobs = 1, .j = malloc(sizeof *j) };
    int at = (int)(j - set.j);
    if (one.j) { *one.j = *j; bkj_free(&one); }
    memmove(&set.j[at], &set.j[at + 1], (size_t)(--set.njobs - at) * sizeof *set.j);
    dests_order();
}

/* The folders of other disks that this job doesn't have any more are forgotten in the home too, by the backup thread (with mu held) */
static void places_forget(const BkjJob *j) { for (int i = 0; i < ndests; i++) if (!strcmp(dests[i]->job, j->id)) { dests[i]->forget = keyed(dests[i]); dests[i]->nosource = 0; } }

/* a source was answered, or couldn't be asked about (bad), with mu held: with the last one the edit ends. Only a new job, which never
 * had a source, goes when all of its own are refused */
static void settle(BkjJob *j, int bad) {
    if (src_being(j)) return;
    bad |= j->refused;
    j->refused = 0;
    if (!j->nsrc) { job_remove(j); return; }
    int less = 0;
    for (int i = j->nsrc; i-- > 0 && !bad;) if (j->src[i].st == BKJ_SRC_LEAVING) { src_remove(j, i); less = 1; }
    for (int i = j->nsrc; i-- > 0;) {           /* one inside another is in it already; and a file with too many isn't written */
        int in = 0, new = j->src[i].st == BKJ_SRC_NEW;
        char b[32];
        for (int k = 0; k < j->nsrc && !in; k++) in = k != i && j->src[k].rel && j->src[i].rel && covers(j->src[k].rel, j->src[i].rel);
        if (!in && (!new || j->nsrc <= BKJ_SOURCES)) continue;
        for (Pend *p = pends; p && !in; p = p->next)
            if (p->source && !strcmp(p->job, j->id) && !strcmp(p->rel, bkj_at(&j->src[i], b))) { p->st = P_REFUSED; snprintf(p->error, sizeof p->error, "backup.tooManyJobs"); }
        src_remove(j, i);
    }
    for (int i = 0; i < j->ndests; i++) {
        int other = edit_end(j, &j->d[i], bad) || less;
        /* what was being copied of what isn't in it any more isn't wanted: again, with what there is now */
        if (other && working && work == W_BACKUP && working->cf == &j->d[i] && !working->cancel) working->cancel = working->aside = 1;
    }
    for (Pend *p = pends; p; p = p->next) if (!p->source && p->st <= P_CHECKING && !strcmp(p->job, j->id)) edit_end(j, &p->d, bad);
    for (int i = 0; i < j->nsrc; i++) j->src[i].st = BKJ_SRC;
    places_forget(j);
}

/* a destination is taken (with mu held): in its place, or in the one of the destination that it was chosen instead of */
static const char *dest_taken(BkjJob *j, Pend *p, const char *real, const BkpPlace *w) {
    /* the same folder of the same disk has one path in the settings, wherever that disk is opened now: they are compared by it */
    for (int i = 0; i < set.njobs && w; i++) for (int k = 0; k < set.j[i].ndests; k++)
        if (!strcmp(set.j[i].d[k].uuid, w->uuid) && !strcmp(set.j[i].d[k].sub, w->sub)) real = set.j[i].d[k].path;
    int at = -1;
    char folder[256];
    if (folder_of(j, &p->d, folder, sizeof folder)) return "sys.unknown";
    if (!p->d.only && only_there(&set, real, folder)) {     /* never mixed with those */
        if (p->folder[0]) return "backup.restoreOnly";
        if (folder_beside(folder, &p->d, p->d.folder)) return "sys.unknown";
        snprintf(folder, sizeof folder, "%s", p->d.folder);
    }
    if (folder_taken(&set, real, folder, p->instead)) return p->folder[0] ? "backup.folderInUse" : "backup.destTwice";
    for (int i = 0; i < j->ndests; i++) {
        if (p->instead[0] && !strcmp(j->d[i].id, p->instead)) at = i;
        else if (!strcmp(j->d[i].path, real) && !strcmp(j->d[i].folder, p->d.folder) && !j->d[i].keys[0] == !p->d.keys[0]) return "backup.destTwice";
    }
    Dest *old = at >= 0 ? dest_of(j->id, p->instead) : NULL;
    if (old && !strcmp(old->path, real) && !strcmp(old->cf->folder, p->d.folder) && !strcmp(old->keys, p->d.keys)) { if (p->run) old->asked = ++ask_no; return NULL; }     /* the same by another name */
    if (at < 0 && j->ndests >= BKJ_DESTS) return "backup.tooManyJobs";
    if (p->legacy) {                            /* the rest of the settings were taken when they were given */
        const BkjDest *o = at >= 0 ? &j->d[at] : NULL;
        p->d.interval = o ? o->interval : first_def.interval;
        p->d.at = o ? o->at : -1;
        p->d.encrypt = o ? o->encrypt : first_def.encrypt;
        if (o && o->incl) {
            if (!(p->d.incl = rels_copy((const char *const *)o->incl, o->nincl))) return "backup.busy";
            p->d.nincl = o->nincl;
        }
        if (o && o->want) {
            if (!(p->d.want = rels_copy((const char *const *)o->want, o->nwant))) return "backup.busy";
            p->d.nwant = o->nwant;
        }
        if (o) p->d.edit = o->edit;
    }
    snprintf(p->d.path, sizeof p->d.path, "%s", real);
    snprintf(p->d.uuid, sizeof p->d.uuid, "%s", w ? w->uuid : "");
    snprintf(p->d.sub, sizeof p->d.sub, "%s", w ? w->sub : "");
    int pause = old && old->pause, pos = old && p->legacy ? old->pos : p->pos;
    if (old) dest_drop(old);                    /* first, so that there is room for this one */
    if (at >= 0) dest_conf_remove(j, at);
    else for (at = 0; at < j->ndests; at++) { const Dest *o = dest_of(j->id, j->d[at].id); if (o && o->pos > p->pos) break; }
    Dest *d = dest_new(j, &p->d);
    if (!d) { dests_order(); return "backup.busy"; }
    memmove(&j->d[at + 1], &j->d[at], (size_t)(j->ndests++ - at) * sizeof *j->d);
    j->d[at] = p->d;
    p->d.incl = p->d.want = NULL;
    p->d.nincl = p->d.nwant = 0;
    dests_order();
    d->pause = pause;
    d->pos = pos;
    if (p->run) d->asked = ++ask_no;
    look(d);
    return NULL;
}

/* The folder of one that opens with a key set, on a disk where there may be others (without mu). own: its job's own, by name. One of another set isn't written
 * in: it may be this same computer's from before it was installed again, whose backups are only restored; the new ones go in a folder of the destination's own */
static int keys_folder(const Pend *p, const char *keys, const char *real, const char *own, char folder[BKJ_FOLDER], char *err, size_t en) {
    char has[33];
    const char *f = p->folder[0] ? p->folder : own;
    int there = bkj_set_in(real, f, has), e = errno, ours = bko_is(keys);
    if (there < 0 && e == ELOOP) { lerr_set(err, en, "backup.folderIsLink", NULL); return -1; }
    if (there == 1 && !strcmp(has, keys)) return 0;
    if (!ours || (p->folder[0] && there != 0)) { lerr_set(err, en, "backup.folderGone", NULL); return -1; }        /* (one without a set: ours goes back there) */
    if (there != 1) return 0;
    pthread_mutex_lock(&mu);
    int no = folder_beside(own, &p->d, folder);
    pthread_mutex_unlock(&mu);
    if (no) { lerr_set(err, en, "sys.unknown", NULL); return -1; }
    return 0;
}

static void *check_main(void *arg) {
    Pend *p = arg;                              /* its place and what it is don't change while it is being checked; the rest of its settings may (p->d: with mu) */
    char real[PATH_MAX], err[160] = "", keys[sizeof p->d.keys], place[PATH_MAX] = "";
    BkpPlace w = { .n = 0 };
    pthread_mutex_lock(&mu);
    memcpy(keys, p->d.keys, sizeof keys);
    if (p->place) snprintf(place, sizeof place, "%s", p->place->path);
    int inside = p->inside || p->legacy;
    pthread_mutex_unlock(&mu);
    quiet_thread();
    int r = place[0] ? (bkp_choose(place, 0, &w, err, sizeof err) == BKP_OK ? 0 : -1) : p->source ? bkj_source_check(home, p->rel, err, sizeof err) :
            valid_dest(p->sent, inside ? NULL : &w, real, sizeof real, err, sizeof err);
    /* a folder of other backups to go on with: they are there now, whatever was told when it was chosen */
    BkjFound f = { .n = 0 };
    char own[BKJ_FOLDER] = "", other[BKJ_FOLDER] = "";
    if (!r && !p->source && keys[0]) {
        pthread_mutex_lock(&mu);
        const BkjJob *j = job_of(p->job);
        BkjDest c = p->d;
        c.folder[0] = 0;
        if (!j || folder_of(j, &c, own, sizeof own)) own[0] = 0;
        pthread_mutex_unlock(&mu);
        r = own[0] ? keys_folder(p, keys, real, own, other, err, sizeof err) : -1;
    } else if (!r && !p->source && p->folder[0] && (r = bkj_found_in(real, p->folder, &f)))
        lerr_set(err, sizeof err, errno == ELOOP ? "backup.folderIsLink" : "backup.folderGone", NULL);
    pthread_mutex_lock(&mu);
    if (!r && other[0]) memcpy(p->d.folder, other, sizeof other);
    if (!r && f.n) {
        snprintf(p->d.from, sizeof p->d.from, "%s", f.last);
        if (f.enc) p->d.encrypt = p->d.sealed = 1;
    }
    int here = !p->gone, legacy = p->legacy;
    if (here && !r && p->place) { w.n = p->place->n; w.empty = p->place->empty; *p->place = w; }
    if (here) {
        BkjJob *j = job_of(p->job);
        const char *no = r ? (err[0] ? err : "sys.unknown") : !j ? "backup.noSuchJob" : p->source ? source_taken(j, p) : dest_taken(j, p, real, w.uuid[0] ? &w : NULL);
        p->st = no ? P_REFUSED : P_TAKEN;
        snprintf(p->error, sizeof p->error, "%s", no ? no : "");
        if (legacy) { choice.pending = choice.run = 0; choice.done = 1; choice.ok = !no; snprintf(choice.error, sizeof choice.error, "%s", p->error); }
        if (p->source && j) { if (no) j->refused = 1; settle(j, 0); }
        set.rev++;
        reads++;
    } else pend_free(p);
    thread_ends();
    wake();
    pthread_mutex_unlock(&mu);
    if (here) { save_config(); emit(); }
    return NULL;
}

/* ---- opening an encrypted one ---- */

/* what became of a passphrase (with mu held) */
static void opened(Dest *d, int no, int r, const uint8_t *k) {
    if (d->open.no != no) r = -5;               /* Lock meanwhile, or it isn't a destination any more */
    d->open.going = 0;
    d->ures.done = 1;
    d->ures.ok = r == 0;
    if (r == 0) {
        memcpy(d->sec->key, k, sizeof d->sec->key);
        d->have_key = 1;
        d->enc = 1;
        d->ures.error[0] = 0;
        check_go();
        d->look_min = look(d);
    } else snprintf(d->ures.error, sizeof d->ures.error, "%s", r == -1 ? "backup.wrongPassphrase" : r == -2 ? "backup.notEncrypted" :
                    r == -3 ? "backup.plainBackupsExist" : r == -5 ? "backup.interrupted" : r == -6 ? "backup.encUnreadable" :
                    r == -7 ? "backup.destBusy" : r == -8 ? "backup.folderIsLink" : "backup.setupFailed");   /* code lines: the UI translates them */
    if (d->state == S_LOCKED && r == 0) d->state = S_IDLE;
    wake();
    emit();
}

/* It only reads, and Argon2 is slow: a thread of its own, so that it doesn't wait for a copy to another disk. The key is derived
 * one at a time (64 MB each), and a disk that doesn't answer isn't waited for with that turn taken */
static void *open_main(void *arg) {
    static pthread_mutex_t turn = PTHREAD_MUTEX_INITIALIZER;
    Dest *d = arg;                              /* held */
    char pass[256];
    uint8_t salt[BKC_SALT], chk[16], got[16], k[BKC_KEY];
    quiet_thread();
    pthread_mutex_lock(&mu);
    int no = d->open.no, r;
    memcpy(pass, d->sec->pass, sizeof pass);
    bkc_wipe(d->sec->pass, sizeof d->sec->pass);
    pthread_mutex_unlock(&mu);
    char at[BK_AT];
    int fd = pass[0] ? machine_open(d, 0, at) : -1, info = fd >= 0 ? bkc_info_read(at, salt, chk) : errno == ENOENT ? 1 : -1;
    if (fd >= 0) close(fd);
    if (!pass[0]) r = -5;                       /* Lock was first */
    else if (info) r = info < 0 ? -6 : -2;
    else {
        pthread_mutex_lock(&turn);
        r = bkc_derive(pass, salt, k) ? -4 : 0;
        pthread_mutex_unlock(&turn);
        if (!r) {
            bkc_check(k, got);
            int diff = 0;
            for (int i = 0; i < 16; i++) diff |= got[i] ^ chk[i];
            if (diff) r = -1;
        }
    }
    bkc_wipe(pass, sizeof pass);
    pthread_mutex_lock(&mu);
    int save = 0;
    if (d->gone) d->open.going = 0;
    else { opened(d, no, r, k); save = !r && seal(d); }
    bkc_wipe(k, sizeof k);
    let_go(d);
    thread_ends();
    pthread_mutex_unlock(&mu);
    if (save) save_config();
    return NULL;
}

/* starts what waits for a thread (with mu held): what the person has just chosen or typed first */
static void threads_go(void) {
    for (Pend *p = pends; p; p = p->next) {
        if (p->st != P_WAIT) continue;
        if (nlooks >= LOOKS_MAX || detached(check_main, p)) { starved = 1; return; }
        p->st = P_CHECKING;                     /* (the thread waits for mu before it says anything) */
        nlooks++;
    }
    for (int i = 0; i < ndests; i++) {
        Dest *d = dests[i];
        if (!d->open.want || d->open.create || d->open.going) continue;
        if (nlooks >= LOOKS_MAX || detached(open_main, d)) { starved = 1; return; }
        hold(d);
        d->open.want = 0;
        d->open.going = 1;
        nlooks++;
    }
    for (int i = 0; i < ndests; i++) look_go(dests[i]);
}

/* ---- the check of the encrypted backups ---- */

/* between two files, without mu: how far it got, whether to go on, and out of the way of a backup, a restore or the battery */
static int check_between(void) {
    static double said, asked;              /* one check at a time */
    for (int batt = 0;;) {
        pthread_mutex_lock(&mu);
        int stop = mine->chk.stop, wait = batt || work != W_NONE, ask = set.battery;
        if (!wait) mine->chk.files++;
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
    Dest *d = mine = arg;                       /* held */
    char after[BK_ID_LEN] = "";
    uint8_t k[BKC_KEY];
    quiet_thread();
    lowest();
    pthread_mutex_lock(&mu);
    int ok = !d->gone && !d->chk.stop;
    memcpy(k, d->sec->chk, sizeof k);
    pthread_mutex_unlock(&mu);
    char at[BK_AT];
    int fd = ok ? machine_open(d, 0, at) : -1;
    ok = ok && fd >= 0;
    if (ok && (bkc_checked_read(at, after, sizeof after, k) || !bk_id_valid(after))) after[0] = 0;
    BkCheck c = { .machine = at, .after = after, .key = k, .between = check_between };
    int r = ok ? bk_check(&c) : 1;
    /* all right: the next session only looks at what came after. (Found wrong, it is looked for again: they may be deleted.) One that only restores is
     * looked at whole each time: its folder stays as it was, also when it became one in the hours this took */
    gate(d);
    if (!r && !c.nwrong && !c.errors && c.through[0] && strcmp(c.through, after)) bkc_checked_write(at, c.through, k);
    gate(NULL);
    if (fd >= 0) close(fd);
    bkc_wipe(k, sizeof k);
    pthread_mutex_lock(&mu);
    bkc_wipe(d->sec->chk, sizeof d->sec->chk);
    bk_check_free(&d->chk.r);
    if (r || d->chk.stop || d->gone) { bk_check_free(&c); d->chk.st = CHK_NONE; }
    else { d->chk.r = c; d->chk.r.machine = d->chk.r.after = NULL; d->chk.r.key = NULL; d->chk.st = CHK_DONE; d->chk.files = c.files; }
    d->chk.stop = 0;
    int told = d->chk.st == CHK_DONE && d->chk.r.nwrong;
    unsigned long long n[4] = { c.files, c.clear, c.empty, c.unknown };
    chk_of = NULL;
    if (r >= 0) check_go();                     /* the next one; or this, when it was locked and opened again meanwhile */
    let_go(d);
    emit();
    pthread_mutex_unlock(&mu);
    if (told) fprintf(stderr, "backup: checked %llu files of the encrypted backups: %llu in the clear, %llu with an empty key, %llu that no key opens\n", n[0], n[1], n[2], n[3]);
    return NULL;
}

/* starts the check of one that has something to look at and the key to look with, unless one is going (with mu held) */
static void check_go(void) {
    for (int i = 0; i < ndests && !chk_of; i++) {
        Dest *d = dests[i];
        if (d->chk.st != CHK_NONE || !d->have_key || !d->enc || d->disk.known < 2 || d->disk.doubt || !d->disk.n) continue;
        memcpy(d->sec->chk, d->sec->key, sizeof d->sec->chk);
        d->chk.stop = 0;
        d->chk.files = 0;
        if (detached(check_run, d)) { bkc_wipe(d->sec->chk, sizeof d->sec->chk); return; }
        chk_of = hold(d);
        d->chk.st = CHK_RUNNING;
    }
}

/* locked, or removed (with mu held). What was found stays while it is open */
static void check_forget(Dest *d) {
    if (d->chk.st == CHK_RUNNING) d->chk.stop = 1;
    else if (d->chk.st == CHK_DONE) { bk_check_free(&d->chk.r); d->chk.st = CHK_NONE; }
}

/* the engine asks about each file it would link (without mu) */
static int known_wrong(dev_t dev, ino_t ino) {
    pthread_mutex_lock(&mu);
    int r = mine && mine->chk.st == CHK_DONE && bk_check_wrong(&mine->chk.r, dev, ino);
    pthread_mutex_unlock(&mu);
    return r;
}

/* ---- the thread ---- */

/* sleeps until then (CLOCK_REALTIME, 0: until woken) unless something changed since `seen` was read (with mu held) */
static void wait_until(unsigned seen, double when) {
    if (wakes != seen) return;
    if (when <= 0) { pthread_cond_wait(&cv, &mu); return; }
    struct timespec ts = { .tv_sec = (time_t)when, .tv_nsec = (long)((when - (double)(time_t)when) * 1e9) };
    pthread_cond_timedwait(&cv, &mu, &ts);
}

/* It says when a disk stops answering in the middle of something, for then nobody else can: the thread is waiting for it. No news
 * for a while may also be a long count of the home, so the disk is asked by a look: it is silent when that one waits too */
static void *watch_main(void *arg) {
    long no = (long)(intptr_t)arg;
    quiet_thread();
    pthread_mutex_lock(&mu);
    while (working && work_no == no) {
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        double t = (double)ts.tv_sec + ts.tv_nsec / 1e9 + silent_s / 3;
        ts.tv_sec = (time_t)t;
        ts.tv_nsec = (long)((t - (double)ts.tv_sec) * 1e9);
        pthread_cond_timedwait(&wcv, &mu, &ts);
        if (!working || work_no != no) break;
        Dest *d = working;
        t = now_s();
        int quiet = d->state != S_PAUSED && t - d->beat > silent_s / 2, s = quiet && t - d->beat >= silent_s && d->looking && t - d->look_since >= silent_s / 4;
        if (quiet && !d->looking && !d->gone) look(d);
        if (s != d->silent) { d->silent = s; emit(); }
    }
    pthread_mutex_unlock(&mu);
    return NULL;
}

/* something begins and ends with one (with mu held). The thread holds it meanwhile: it may be removed */
static void work_begin(Dest *d, int what, State s) {
    working = hold(d);
    work = what;
    work_no++;
    d->state = s;
    d->silent = 0;
    d->beat = now_s();
    detached(watch_main, (void *)(intptr_t)work_no);
}
static void work_end(void) {
    Dest *d = working;
    d->state = S_IDLE;
    d->silent = 0;
    working = NULL;
    work = W_NONE;
    pthread_cond_broadcast(&wcv);
    let_go(d);
}

/* the copy of the key this run uses (with mu held); NULL: there is none */
static const uint8_t *take_key(Dest *d) {
    if (!d->have_key) return NULL;
    memcpy(d->sec->run, d->sec->key, sizeof d->sec->run);
    return d->sec->run;
}

/* with mu held: may a backup be written there? What was once encrypted is never written in the clear: either the disk said
 * that it isn't encrypted and nobody asked for it to be, or it is and the key is here. Asked with the same hold of mu that
 * takes the key; bk_snapshot asks the disk once more */
enum { RUN_PLAIN, RUN_ENCRYPTED, RUN_LOCKED, RUN_SEALED, RUN_RESTORES };
static int may_write(const Dest *d) {
    if (restores(d)) return RUN_RESTORES;
    if (keyed(d)) return RUN_SEALED;       /* sealed to a public key: nothing is asked for. Never in the clear, whatever the disk says */
    if (d->disk.known == 2 && !d->disk.doubt && !want_enc(d)) return RUN_PLAIN;
    return d->disk.known == 2 && !d->disk.doubt && d->enc && d->have_key ? RUN_ENCRYPTED : RUN_LOCKED;
}

/* The one to back up now, among those whose disk has answered (with mu held): what the person asked for in the order they asked, then
 * what is due, the one that waits longest first. Each one's disk is asked before (run_look), and nobody waits for one that takes
 * long. NULL: none yet; *until: when to ask again (CLOCK_REALTIME; 0: when something changes). It also puts right what the
 * others say they are doing, but for `but`, the one that is copying */
static Dest *pick(const Dest *but, double *until) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    double wall = (double)ts.tv_sec + ts.tv_nsec / 1e9, t = now_s();
    time_t now = ts.tv_sec;
    Dest *best = NULL;
    int ready = 0, news = 0;
    woke();
    *until = 0;
#define UNTIL(w) do { double w_ = (w); if (!*until || w_ < *until) *until = w_; } while (0)
    for (int i = 0; i < ndests; i++) {
        Dest *d = dests[i];
        if (d == but) continue;
        look_go(d);                             /* one that couldn't start before */
        if (d->disk.known < 2) { d->next = 0; if (starved) UNTIL(wall + BATTERY_RECHECK); continue; }
        time_t from = d->stopped > d->last_ok ? d->stopped : d->last_ok;
        time_t due = set.off || !d->cj->nsrc || restores(d) ? 0 : bkj_due(d->cf->interval, d->cf->at, from, d->last_try, d->failed, d->state == S_NODEST || d->nosource, started_at, now);
        if (due && due <= now && d->next && d->next <= now) due = d->next;      /* since when it waits */
        if (restores(d)) d->asked = 0;     /* it only restores (backup_run_now_at says it) */
        if (d->asked && (!due || due > now)) due = d->next && d->next <= now ? d->next : now;
        news |= due != d->next;
        d->next = due;
        int go = due && due <= now && d->cj->nsrc && !d->pause;
        if (go && d->state == S_LOCKED) {
            if (d->disk.usable && !d->disk.why && !d->disk.doubt && may_write(d) == RUN_LOCKED) { d->run_look = 0; continue; }     /* it waits for the passphrase */
            d->state = S_IDLE;
        }
        if (go && (d->open.want || d->open.going)) continue;
        if (!go) {
            if (d->run_look) { d->run_look = 0; news = 1; }     /* cancelled while it waited for the disk */
            if (d->state != S_NODEST && d->state != S_IDLE) { d->state = S_IDLE; news = 1; }
            d->batt = 0;
            if (due > now) UNTIL((double)due);
            continue;
        }
        if (batt_until) continue;
        if (!d->run_look) { d->run_look = look(d); d->quiet = t + LOOK_QUIET; d->slow = 0; }
        int has = d->disk.seq >= d->run_look;
        if (!has && t >= d->quiet) {            /* a slow disk: the page says it is being checked, and another one goes first */
            if (!d->slow) { d->slow = 1; news = 1; }
            if (starved) UNTIL(wall + BATTERY_RECHECK);
            continue;
        }
        if (!has) UNTIL(wall + (d->quiet - t) + 0.001);
        if (best && (best->asked ? !d->asked || best->asked < d->asked : !d->asked && best->next <= d->next)) continue;
        best = d;
        ready = has;
    }
    if (batt_until) UNTIL((double)batt_until);
#undef UNTIL
    if (news) emit();
    return ready ? best : NULL;
}

/* Between files: progress, the person's pause, the battery, and whether something else goes first. Without mu. != 0: stop */
static int checkpoint(BkRun *r) {
    Dest *d = r->ud;
    double t = now_s();
    pthread_mutex_lock(&mu);
    d->beat = t;
    if (d->silent) { d->silent = 0; emit(); }
    d->prog = (Progress){ r->files, r->total_files, r->bytes, r->total_bytes, r->copied, r->linked };
    if (d->phase != r->phase) { d->phase = r->phase; d->last_emit = t; emit(); }        /* told at once */
    int batt = set.battery && t - d->batt_at > 2;
    if (batt) {
        d->batt_at = t;
        pthread_mutex_unlock(&mu);
        batt = on_battery();
        pthread_mutex_lock(&mu);
    }
    if (!d->gone && !d->looking && t - d->disk.at > LOOK_RUNNING) look(d);
    double until;
    while (!d->cancel && !rjob.pending && (d->pause || batt)) {
        unsigned seen = wakes;
        if (d->state != S_PAUSED || d->batt != batt) { d->batt = batt; d->state = S_PAUSED; emit(); }
        until = 0;
        const Dest *o = batt ? NULL : pick(d, &until);      /* there is one thread: whoever can go doesn't wait for this pause */
        if (o && o->disk.usable && !o->disk.why && may_write(o) != RUN_LOCKED) { d->cancel = d->aside = 1; break; }
        wait_until(seen, batt ? (double)time(NULL) + BATTERY_RECHECK : until);
        if (batt && !d->cancel && (batt = set.battery)) {
            pthread_mutex_unlock(&mu);
            batt = on_battery();
            pthread_mutex_lock(&mu);
        }
    }
    if (rjob.pending && !d->cancel) d->cancel = d->aside = 1;       /* a restore never waits for a backup */
    if (d->state == S_PAUSED) { d->state = S_RUNNING; d->batt = 0; emit(); }
    d->beat = now_s();
    int c = d->cancel;
    if (t - d->last_emit > 0.5) { d->last_emit = t; emit(); }
    pthread_mutex_unlock(&mu);
    return c;
}

static int run_stop(void *r) { return checkpoint(r); }
/* a backup that is being deleted: it is in no list any more, and what is left of it goes after the next one */
static int delete_stop(void *ud) {
    Dest *d = ud;
    pthread_mutex_lock(&mu);
    d->beat = now_s();
    int c = d->cancel;
    pthread_mutex_unlock(&mu);
    return c;
}

static void progress(BkRun *r, const char *rel) {
    Dest *d = r->ud;
    pthread_mutex_lock(&mu);
    snprintf(d->cur_file, sizeof d->cur_file, "%s", rel);
    d->beat = now_s();
    pthread_mutex_unlock(&mu);
}

/* the backup thread has changed what is on the disk and read it again: its list, before anybody is told (with mu held;
 * ids is taken). A look begun before that is out of date */
static void relisted(Dest *d, char (*ids)[BK_ID_LEN], int n) {
    if (d->gone) { free(ids); return; }
    d->disk.read.is = 0;
    if (n < 0) { free(ids); d->look_min = look(d); return; }        /* it couldn't be read: the look says why */
    if (d->disk.known == 2) put_list(d, ids, n); else free(ids);
    d->look_min = look(d);
}

/* when the last one ended, which is also how whoever waits for one knows that it has ended (`lordos-backup now --wait`): never the same second as the one before */
static int64_t ended(const Dest *d) {
    int64_t t = time(NULL);
    return t <= d->last.when && d->last.when - t < 10 ? d->last.when + 1 : t;      /* (further ahead: the clock was put back) */
}
static void failed(Dest *d, const char *why) {
    d->last.when = ended(d);
    d->last.ok = 0;
    d->failed = 1;
    snprintf(d->last_error, sizeof d->last_error, "%s", why);
}

/* (with mu held) there is something to copy, and the exclusions leave all of it out: the job's, or LordOS's own */
static int out_of(const BkjJob *j, const char *rel) {
    int out = 0;
    for (int k = 0; k < j->nexcl && !out; k++) out = covers(j->excl[k], rel);
    for (int k = 0; default_excl[k] && !out; k++) out = covers(default_excl[k], rel);
    return out;
}
static int all_excluded(const BkjJob *j, const BkjDest *c) {
    int n = c->incl ? c->nincl : j->nsrc, in = 0;
    for (int i = 0; i < n && !in; i++) { char b[32]; in = !out_of(j, c->incl ? c->incl[i] : bkj_at(&j->src[i], b)); }
    return n > 0 && !in;
}

/* <machine>/job.json: whose this folder is, for whoever finds the disk. The first job's folder has none, as always */
static void job_file(const char *machine, const char *id, const char *name) {
    char q[BKJ_NAME * 24 + 8], t[sizeof q + 80], was[sizeof t] = "", p[PATH_MAX], tmp[PATH_MAX];
    json_quote(q, sizeof q, name);
    int n = snprintf(t, sizeof t, "{\"v\":1,\"id\":\"%s\",\"name\":%s}\n", id, q);
    if (pathf(p, sizeof p, "%s/job.json", machine) || pathf(tmp, sizeof tmp, "%s/job.json.new", machine)) return;
    int fd = open(p, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    ssize_t k = fd >= 0 ? read(fd, was, sizeof was - 1) : 0;
    if (fd >= 0) close(fd);
    if (k == n && !memcmp(was, t, (size_t)n)) return;
    bk_unlink(tmp);
    fd = bk_open2(tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) return;
    int ok = bk_write(fd, t, (size_t)n) == n;
    if (close(fd)) ok = 0;
    if (!ok || bk_rename(tmp, p)) bk_unlink(tmp);
}

/* The sources of a run that can't be copied as what they were chosen for: one that is a link now, is behind one or on another disk, or
 * can't be told. They go to the end of v, and how many is answered. (One that isn't there is the engine's to say.) A mark inside a source may
 * be a link that was always one: only when what was copied of it last isn't. after: once more, and those of v that were right before */
static int sources_changed(const char *at, const BkSealed *k, char **v, char *strict, int n, int after) {
    int bad = 0;
    char why[160];
    for (int i = n; i-- > 0;) {
        if (of_place(v[i])) { strict[i] |= 2; continue; }       /* another disk's: opened and asked by runsrc.c */
        if (!bkj_source_check(home, v[i], why, sizeof why) || lerr_has(why, "backup.sourceMissing") || lerr_has(why, "backup.badPath")) { if (!after) strict[i] |= 2; continue; }
        if (after ? !(strict[i] & 2) : !(strict[i] & 1) && (k ? bst_last_as(k, v[i]) : bk_last_as(at, v[i])) != 1) continue;
        char *t = v[i], s = strict[i];
        memmove(&v[i], &v[i + 1], (size_t)(n - 1 - i) * sizeof *v);
        memmove(&strict[i], &strict[i + 1], (size_t)(n - 1 - i));
        v[n - 1] = t;
        strict[n - 1] = s;
        n--;
        bad++;
    }
    return bad;
}
/* which ones, as far as they fit */
static void changed_text(char *out, size_t n, char *const *v, int nv) {
    char names[150] = "";
    size_t o = 0;
    for (int i = 0; i < nv; i++) {
        size_t k = strlen(v[i]), sep = o ? 2 : 0;
        if (o + sep + k + 4 > sizeof names) {
            if (!o) { for (k = sizeof names - 5; k && ((unsigned char)v[i][k] & 0xc0) == 0x80; k--) {} o = (size_t)snprintf(names, sizeof names, "%.*s", (int)k, v[i]); }
            snprintf(names + o, sizeof names - o, "…");
            break;
        }
        o += (size_t)snprintf(names + o, sizeof names - o, "%s%s", sep ? ", " : "", v[i]);
    }
    lerr_set(out, n, "backup.sourceChanged", "path", names, NULL);
    if (!strstr(out, " path=")) lerr_set(out, n, "backup.sourceChanged", "path", "…", NULL);
}

/* What the last backup there had isn't known (the home was restored, or its index was lost) and the backups are closed, so all would be copied once more. By
 * itself only when there is room for that beside the ones there are; else the person opens them once, and it is known again (docs/BACKUP-KEYS.md 3.5) */
static int all_again(BkRun *r) {
    BstOne *all = malloc(BK_MAX_SNAPS * sizeof *all);
    char at[BK_AT];
    struct statvfs v;
    int fd = bk_open(r->machine, 0, at), n = all && fd >= 0 ? bst_list(fd, r->sealed, all, BK_MAX_SNAPS, NULL) : -1, no = n < 0;
    if (n > 0) no = fstatvfs(fd, &v) || (uint64_t)v.f_bavail * v.f_frsize < all[n - 1].bytes + (1u << 30);
    if (fd >= 0) close(fd);
    free(all);
    return no;
}
/* Before a sealed run, with its folder open: the lock, this computer's key set beside the backups, and the index when it was lost and they are open. 0; 1 stopped */
static int sealed_ready(const Dest *d, int fd, char *err, size_t n) {
    double t0 = now_s();
    struct timespec ts = { 0, 50000000 };
    while (bk_lock(fd)) {
        if (bk_stop()) return 1;
        if (now_s() - t0 > KEYS_WAIT) { lerr_set(err, n, "backup.destBusy", NULL); return -1; }
        nanosleep(&ts, NULL);
    }
    /* first: a backup without a way to open it isn't one */
    int r = bko_put(d->keys, fd, NULL), e = errno;
    if (r < 0) {
        if (r == -2) lerr_set(err, n, "backup.keysOther", NULL);
        else if (e == ENOSPC || e == EDQUOT) lerr_set(err, n, "backup.noSpace", NULL);
        else lerr_set(err, n, "backup.destUnwritable", "errno", lerr_errno(e), NULL);
        return -1;
    }
    char p[PATH_MAX + 8], seg[PATH_MAX + 8], no[256];
    snprintf(p, sizeof p, "%s/index", d->kstate);
    snprintf(seg, sizeof seg, "%s/seg", d->kstate);
    mkdir(d->kstate, 0700);
    if (access(p, F_OK) || access(seg, F_OK)) {
        BkoUse *u = bko_use(d->keys, d->folder, d->kstate, BKO_OPENED);
        if (u) { bst_reindex(fd, &u->k, no, sizeof no); bko_done(u); }
    }
    return bk_stop();
}
/* (with mu held, and as it ends) it failed before copying anything: the next session has to know it too */
static void failed_early(Dest *d, const char *why) {
    failed(d, why);
    pthread_mutex_unlock(&mu);              /* d isn't used from here on */
    state_save();
    emit();
    pthread_mutex_lock(&mu);
}

/* is it in a folder that is shared on the network now? */
static int dest_shared(const Dest *d) {
    if (!d->uuid[0]) return bk_dest_shared(d->path);
    BkuDest o;
    bku_dest(d->path, d->uuid, d->sub, d->folder, 0, &o);
    bku_shut(&o);
    return o.real[0] && bk_dest_shared(o.real);
}
/* the folder that path is in, in its place. 1 */
static int dirname_cut(char *path) { char *s = strrchr(path, '/'); if (!s || s == path) return 0; *s = 0; return 1; }

/* with the mutex held, right after a look (run_look). asked: the turn it had, for when it steps aside */
static void do_snapshot(Dest *d, long asked) {
    char backups_dir[PATH_MAX], id[BKJ_ID], name[sizeof d->cj->name];
    if (!d->disk.usable || pathf(backups_dir, sizeof backups_dir, "%s/" BK_DIRNAME, d->path)) {
        d->state = S_NODEST;
        emit();
        return;
    }
    if (d->disk.why || d->disk.doubt) { failed_early(d, d->disk.why ? d->disk.why : "backup.encUnreadable"); return; }
    int how = may_write(d);
    if (how == RUN_RESTORES) { failed(d, restores_why(d)); emit(); return; }
    if (how == RUN_LOCKED) { d->state = S_LOCKED; d->asked = asked ? asked : ++ask_no; emit(); return; }      /* it waits for the passphrase */
    /* what it copies, of its own */
    const char **marks = NULL;
    int nmarks = 0, what = bkj_effective(d->cj, d->cf, &marks, &nmarks);
    char **incl = !what && nmarks ? rels_copy(marks, nmarks) : NULL, **excl = rels_copy((const char *const *)d->cj->excl, d->cj->nexcl);
    int nexcl = d->cj->nexcl;
    free(marks);
    int out = all_excluded(d->cj, d->cf);
    char *strict = incl ? calloc((size_t)nmarks, 1) : NULL;                 /* the ones that are a source itself */
    for (int i = 0; strict && i < nmarks; i++) for (int k = 0; k < d->cj->nsrc; k++) strict[i] |= d->cj->src[k].rel && !strcmp(d->cj->src[k].rel, incl[i]);
    if (what || out || (nmarks && (!incl || !strict)) || !excl) {        /* without memory for the marks: never the engine's "no marks", which is the whole home */
        rels_free(incl, nmarks);
        rels_free(excl, nexcl);
        free(strict);
        failed_early(d, out ? "backup.allExcluded" : what ? "backup.sourceMissing" : "sys.unknown");
        return;
    }
    /* whose folder it is: another job's, when it goes on with that one's backups */
    char folder[256] = "", from[BK_ID_LEN];
    const char *tilde = folder_of(d->cj, d->cf, folder, sizeof folder) ? NULL : strchr(folder, '~');
    snprintf(id, sizeof id, "%.*s", BKJ_ID - 1, tilde ? tilde + 1 : "");
    snprintf(name, sizeof name, "%s", d->cj->name);
    snprintf(from, sizeof from, "%s", d->cf->from);
    BkRun *run = &d->run;
    memset(run, 0, sizeof *run);
    run->home = home;
    run->machine = d->machine;
    for (int i = 0; default_excl[i]; i++) run->excl[run->nexcl++] = default_excl[i];
    for (int i = 0; i < nexcl && run->nexcl < BK_MAX_EXCL; i++) run->excl[run->nexcl++] = excl[i];
    run->incl = (const char *const *)incl;
    run->nincl = incl ? nmarks : 0;
    run->cancel = NULL;                     /* checkpoint says it, with mu: asked at the same places */
    run->key = how == RUN_ENCRYPTED ? take_key(d) : NULL;
    BkoUse *use = how == RUN_SEALED ? bko_use(d->keys, d->folder, d->kstate, BKO_TO_MAKE) : NULL;
    const int why_none = use ? 0 : errno;
    if (how == RUN_SEALED && !use) {        /* never the other kind instead */
        rels_free(incl, nmarks);
        rels_free(excl, nexcl);
        free(strict);
        failed_early(d, why_none == EKEYREJECTED ? "backup.keysLeftOut" : why_none == EIO ? "backup.keysUnread" : why_none == ENOENT ? "backup.keysLost" : "sys.unknown");
        return;
    }
    BkuRun *u = d->outside = bku_take(d->cj, d->cf);       /* the folders of other disks */
    if (!u) {
        bko_done(use);
        bkc_wipe(d->sec->run, sizeof d->sec->run);
        run->key = NULL;
        run->incl = NULL;
        run->nincl = 0;
        rels_free(incl, nmarks);
        rels_free(excl, nexcl);
        free(strict);
        failed_early(d, "sys.unknown");
        return;
    }
    run->src_there = src_there;
    run->sealed = use ? &use->k : NULL;
    run->all_again = all_again;
    int clean = run->key && d->chk.st == CHK_DONE && !d->chk.r.nwrong && !d->chk.r.errors;
    run->checkpoint = checkpoint;
    run->wrong = known_wrong;
    run->hold = hold_running_machine;
    run->in_use = open_safe;
    run->progress = progress;
    run->vm_meta = bk_vm_meta;           /* machine.json: "backup": false and the name (docs/VIRTUALIZATION.md 6.14) */
    run->ud = d;
    d->cancel = d->aside = 0;
    d->phase = run->phase = BKP_START;
    d->last_try = time(NULL);
    d->cur_file[0] = 0;
    memset(&d->prog, 0, sizeof d->prog);
    work_begin(d, W_BACKUP, S_RUNNING);
    mine = d;
    emit();
    pthread_mutex_unlock(&mu);

    char skip[PATH_MAX];
    double t0 = now_s();
    gate_with(d, run_stop, run);
    int r = -1, n = 0, fd = -1, nbad = 0;
    char at[BK_AT] = "";
    int nosource = !bku_open(u) && bku_alone(u);            /* and then nothing is made, nor said to have failed */
    bku_give(u, run);
    if (nosource) {}
    else if (dest_shared(d)) snprintf(run->error, sizeof run->error, "fileshare.placeShared");     /* asked again at the copy itself */
    else {
        /* all of it by one descriptor, which has the lock too (bk_snapshot takes it), until the list is read again */
        if ((fd = machine_open(d, 1, at)) >= 0) {
            run->machine = at;
            if (d->uuid[0]) run->skip_real = realpath(at, skip) && dirname_cut(skip) ? skip : NULL;
            else run->skip_real = realpath(backups_dir, skip) ? skip : NULL;
            int no = use ? sealed_ready(d, fd, run->error, sizeof run->error) : 0, ready = !no;
            /* what the source was when it was chosen is asked again (docs/BACKUP-JOBS.md 3.1), and once more at the end: it may have
             * changed in the hours a copy takes. Without it the rest is copied, and no old backup that still has it goes */
            nbad = incl && ready ? sources_changed(at, run->sealed, incl, strict, run->nincl, 0) : 0;
            run->nincl -= nbad;
            run->keep = (const char *const *)(incl ? incl + run->nincl : NULL);
            run->nkeep = nbad;
            run->keep_id = from[0] ? from : NULL;
            run->thin_later = 1;
            time_t t = time(NULL);
            r = no > 0 ? 1 : !ready || (nbad && !run->nincl) ? -1 : bk_snapshot(run, t);
            if (!r && incl) {
                int more = sources_changed(at, run->sealed, incl, strict, run->nincl, 1);
                nbad += more;
                run->keep = (const char *const *)incl + nmarks - nbad;
            }
            if (nbad && r <= 0 && !run->error[0]) changed_text(run->error, sizeof run->error, incl + nmarks - nbad, nbad);
            /* it is made. What is old, and what was left of others, goes now: stopped here, it is a backup all the same */
            if (!r) run->phase = BKP_CLEAN;
            /* the last one that has a folder which isn't in this one stays, too. Without memory for them, all stay */
            char kept[BK_PLACES][32];
            int nkept = r ? 0 : bk_places_keep(run, kept, BK_PLACES);
            const char **stay = r ? NULL : calloc((size_t)(nbad + nkept) + 1, sizeof *stay);
            for (int i = 0; stay && i < nbad + nkept; i++) stay[i] = i < nbad ? run->keep[i] : kept[i - nbad];
            if (stay && use) bst_thin(fd, &use->k, t, 0, stay, nbad + nkept, run->keep_id);
            else if (stay) bk_thin(at, t, 0, stay, nbad + nkept, run->keep_id);
            free(stay);
        } else if (errno == ELOOP) snprintf(run->error, sizeof run->error, "backup.folderIsLink");
        else if (d->uuid[0]) snprintf(run->error, sizeof run->error, "%s", errno == ENOENT ? "backup.destMissing" : "backup.destUnwritable");
        else lerr_set(run->error, sizeof run->error, "backup.createFailed", "path", d->machine, "errno", lerr_errno(errno), NULL);
    }
    /* what became of the folders of other disks. All of them away since it began, and nothing else to copy: as when it hadn't */
    BkuTold told[BK_PLACES];
    int ntold = !r ? bku_told(u, run, told) : 0, filled[BK_PLACES], nfilled = !r ? bku_filled(u, run, filled) : 0;
    if (r < 0 && bku_alone(u) && !nosource && fd >= 0) nosource = !bku_open(u);
    /* there, but not to be copied now (a running machine's): not "they aren't there" */
    if (r < 0 && !nbad && lerr_has(run->error, "backup.sourceMissing") && run->missing < (uint64_t)run->nincl) snprintf(run->error, sizeof run->error, "backup.sourceUnreadable");
    double secs = now_s() - t0;
    if (!r && clean) bkc_checked_write(at, run->id, d->sec->run);       /* what came before it is right, and so is this one */
    if (!r && id[0] && name[0]) job_file(at, id, name);
    gate(NULL);
    if (fd < 0 && d->uuid[0]) n = -1;           /* its disk isn't there any more: a look says so */
    char (*ids)[BK_ID_LEN] = fd < 0 && (nosource || d->uuid[0]) ? NULL : list_now(d, fd >= 0 ? at : d->machine, &n);
    if (fd >= 0) close(fd);
    run->sealed = NULL;
    bko_done(use);
    run->machine = d->machine;
    rels_free(incl, nmarks);
    rels_free(excl, nexcl);
    free(strict);
    run->keep = NULL;
    run->nkeep = 0;
    run->keep_id = NULL;

    pthread_mutex_lock(&mu);
    mine = NULL;
    d->outside = NULL;
    run->srcs = NULL;
    run->nsrcs = 0;
    bkc_wipe(d->sec->run, sizeof d->sec->run);
    run->key = NULL;
    run->incl = NULL;
    if (r < 0 && only(d)) r = 1;            /* it became one that only restores, or was removed, and what was being written was refused: nothing failed */
    int aside = r > 0 && d->aside && !d->gone, stopped = r > 0 && !aside;
    d->prog = (Progress){ run->files, run->total_files, run->bytes, run->total_bytes, run->copied, run->linked };
    d->cur_file[0] = 0;
    d->next = 0;                            /* since when it waited: that was for this one */
    char why[256] = "";
    int first_time = nosource && !d->gone && !d->nosource, save = 0;
    if (nosource) {                         /* nothing was made, and nothing failed: it is asked again soon, and the last one is what it was */
        if (!d->gone) {
            d->failed = 0;
            d->nosource = time(NULL);
            ntold = bku_away(u, d->places, d->nplaces > 0 ? d->nplaces : 0, told);
            put_places(d, told, ntold);
        }
    } else if (!d->gone) {                  /* else what happened there says nothing about any that there is */
        Last *l = &d->last;
        d->nosource = 0;
        if (!r) put_places(d, told, ntold);
        /* it had nothing because that was right, and has something again: emptied once more, it is asked about */
        for (int i = 0; i < nfilled; i++) for (int k = 0; k < d->cj->nsrc; k++)
            if (!d->cj->src[k].rel && d->cj->src[k].n == filled[i] && d->cj->src[k].empty) { d->cj->src[k].empty = 0; set.rev++; save = 1; }
        d->failed = r < 0;
        if (aside) { if (!d->asked) d->asked = asked; }      /* it goes on, linking, when it is its turn again; nobody is told */
        else {
            int64_t when = ended(d);
            memset(l, 0, sizeof *l);
            int part = !r && nbad;                           /* made, but without one of its sources: it isn't a good one */
            l->ok = part ? 0 : r == 0 ? 1 : r < 0 ? 0 : -1;  /* -1: interrupted: resumed next time */
            snprintf(d->last_error, sizeof d->last_error, "%s", part ? run->error : !r ? "" : r > 0 ? "backup.interrupted" : run->error[0] ? run->error : "sys.unknown");
            snprintf(d->partial, sizeof d->partial, "%s", part ? run->id : "");
            /* the next one is at its time, not at once. (Without a folder of another disk it isn't the last whole one) */
            if (part || r > 0 || (!r && !places_whole(d))) d->stopped = time(NULL);
            else if (!r) { d->last_ok = time(NULL); d->stopped = 0; }
            l->files = run->files;
            l->copied = run->copied;
            l->linked = run->linked;
            l->bytes = run->copied_bytes;
            l->errors = run->errors;
            l->secs = secs;
            l->when = when;
            l->vm_busy = run->vm_busy;
            l->vm_left_out = run->vm_left_out;
            l->vm_nnames = run->vm_nnames;
            memcpy(l->vm_names, run->vm_busy_names, sizeof l->vm_names);
            l->nsafes = run->safes_open < BK_SAFES ? (int)run->safes_open : BK_SAFES;
            for (int i = 0; i < l->nsafes; i++) {
                snprintf(l->safes[i].name, sizeof l->safes[i].name, "%s", run->safes[i].name);
                l->safes[i].copied = run->safes[i].copied;
            }
            l->nstarted = run->vm_started < BK_VM_NAMES ? (int)run->vm_started : BK_VM_NAMES;
            memcpy(l->started, run->vm_started_names, sizeof l->started);
            l->nmissing = run->missing < BK_MISSING ? (int)run->missing : BK_MISSING;
            memcpy(l->missing, run->missing_names, sizeof l->missing);
            snprintf(l->id, sizeof l->id, "%s", r == 0 && !part ? run->id : "");
        }
        snprintf(why, sizeof why, "%s", d->last_error);
    } else if (r < 0) snprintf(why, sizeof why, "%s", run->error);
    if (!nosource || ids) relisted(d, ids, n);
    int tell = !d->gone && (nosource ? first_time : remember(d) || r || nbad || ntold), left = 0;
    for (int i = 0; i < ntold && !r; i++) left += told[i].state != BKS_COPIED;
    unsigned long long c[5] = { run->files, run->copied, run->copied_bytes >> 20, run->linked, run->errors };
    work_end();                             /* the last use of d */
    pthread_mutex_unlock(&mu);
    bku_free(u);                            /* those disks can be ejected again */
    if (save) save_config();
    if (tell) state_save();                 /* before anybody is told: lord-server ends with what was queued written (bgsave_flush) */
    emit();
    if (nosource) {
        if (first_time) fprintf(stderr, "backup: nothing made: none of the %d folders on other disks is there\n", ntold);
        pthread_mutex_lock(&mu);
        return;
    }
    /* the log is a file on a disk too: without mu. Its level comes from its words (lordlog_level): "errors" only when
     * there were some */
    char errs[120] = "";
    if (c[4]) snprintf(errs, sizeof errs, ", %llu errors", c[4]);
    if (left) snprintf(errs + strlen(errs), sizeof errs - strlen(errs), ", %d of %d folders on other disks not copied now", left, ntold);
    fprintf(stderr, "backup: %s in %.1f s: %llu files, %llu copied (%llu MB), %llu linked%s%s%s\n",
            r == 0 && nbad ? "done without all of its sources" : r == 0 ? "done" : stopped ? "interrupted" : r > 0 ? "stepped aside" : "failed", secs, c[0], c[1], c[2], c[3], errs,
            r < 0 || (!r && nbad) ? ": " : "", r < 0 || (!r && nbad) ? why : "");
    pthread_mutex_lock(&mu);
}

static void restore_step(void *ud, int i) {
    const char *const *rels = ud;
    pthread_mutex_lock(&mu);
    rres.index = i + 1;
    snprintf(rres.cur, sizeof rres.cur, "%s", rels[i]);
    working->beat = now_s();
    emit();
    pthread_mutex_unlock(&mu);
}
/* does something else of what is restored have that name, in the folder that the person chose? */
typedef struct { char *const *rels; int n; const char *at, *id; BkView *view; } Named;
static int named(void *ud, const char *name) {
    const Named *w = ud;
    char p[PATH_MAX];
    struct stat st;
    for (int i = 0; i < w->n; i++) {
        const char *last = strrchr(w->rels[i], '/');
        size_t first = strcspn(w->rels[i], "/");
        if (!w->rels[i][0]) return w->view ? !bst_stat(w->view, name, &st) : pathf(p, sizeof p, "%s/%s/%s", w->at, w->id, name) || !lstat(p, &st);
        if (!of_place(w->rels[i]) && (!strcasecmp(last ? last + 1 : w->rels[i], name) || (strlen(name) == first && !strncasecmp(w->rels[i], name, first)))) return 1;
    }
    return 0;
}
static void do_restore(void) {
    Dest *d = rjob.d;                                /* held since it was asked; NULL: there was no destination */
    int same = d && !d->gone, stop = rjob.stop;
    static volatile int never = 0;
    volatile int *cancel = d ? (volatile int *)&d->cancel : &never;
    rjob.pending = rjob.stop = 0;
    rjob.d = NULL;
    char id[BK_ID_LEN], suffix[80], to[PATH_MAX], real[PATH_MAX];
    char *rels[BK_RESTORE_MAX];
    int n = rjob.nrels;
    memcpy(rels, rjob.rels, sizeof rels);            /* this thread owns them now: freed below */
    memset(rjob.rels, 0, sizeof rjob.rels);
    rjob.nrels = 0;
    snprintf(id, sizeof id, "%s", rjob.id);
    snprintf(suffix, sizeof suffix, "%s", rjob.suffix);
    snprintf(to, sizeof to, "%s", rjob.to);
    int replace = rjob.replace, into = rjob.into;
    BkuTo *outside = same && rjob.places ? bku_to_take(d->cj, (const char *const *)rels, n) : NULL;      /* where the folders of other disks go: by the settings of now */
    int no_memory = same && rjob.places && !outside;
    memset(&rres, 0, sizeof rres);
    snprintf(rres.id, sizeof rres.id, "%s", id);
    rres.count = n;
    if (d) {
        snprintf(rres.job, sizeof rres.job, "%s", d->job);
        snprintf(rres.dest, sizeof rres.dest, "%s", d->id);
        d->cancel = stop;
        d->aside = 0;
        work_begin(d, W_RESTORE, S_RESTORING);
    }
    const uint8_t *k = same ? take_key(d) : NULL;
    int was_enc = same && want_enc(d), sealed = same && is_enc(d);
    rres.recover = replace == BACKUP_RECOVER;
    emit();
    pthread_mutex_unlock(&mu);
    /* everything that asks a disk is asked here, where nobody waits: backup_restore_list only checked the words */
    uint8_t salt[BKC_SALT], chk[16];
    int enc = 0;
    BkItem *items = calloc((size_t)(n > 0 ? n : 1), sizeof *items);
    const char *no = !items || no_memory ? "backup.restoreStartFailed" : !same ? "backup.noDestination" : stop ? "backup.interrupted" :
                     dest_shared(d) ? "fileshare.placeShared" : NULL;
    if (!no && to[0] && (!realpath(to, real) || !fsops_allowed(real) || fsops_protected(real))) no = "backup.destNotAllowed";
    char at[BK_AT] = "";
    int fd = no ? -1 : machine_open(d, 0, at);
    if (!no && fd < 0) no = d->uuid[0] && errno == ENOENT ? "backup.destMissing" : errno == ELOOP ? "backup.folderIsLink" : "backup.noSuchBackup";
    /* one of a key set: what opens it is wiped under us by Lock, and then it stops (keys_news). What isn't signed by a computer of the set isn't there */
    BkoUse *use = !no && keyed(d) ? bko_use(d->keys, d->folder, NULL, BKO_OPENED) : NULL;
    BkView *view = NULL;
    char vno[256] = "";
    if (!no && keyed(d)) {
        if (!use) no = "backup.openFirst";
        else if (replace == BACKUP_RECOVER) no = "backup.destNotAllowed";
        else if (!(view = bst_view(fd, &use->k, id, vno, sizeof vno))) no = *use->stop ? "backup.interrupted" : vno;
    } else if (!no) {
        int info = bkc_info_read(at, salt, chk);
        enc = !info;
        /* encrypted files are never put back as if they were the person's own; and where backups are encrypted, one that says
         * it isn't, with encryption.json gone, is anybody's. Where it was only asked for, the person says first (Leave It Without One) */
        if (info < 0 || (info > 0 && was_enc)) no = info < 0 || sealed ? "backup.encUnreadable" : "backup.encAsked";
        else if (enc && !k) no = "backup.locked";
    }
    BkRestore o = { .cancel = cancel, .key = enc ? k : NULL, .view = view };
    if (!no && outside) {
        /* what the backup says of them is only a name for a folder of the place that the person chose */
        BkSaid *said = into ? malloc(BK_PLACES * sizeof *said) : NULL;
        Named names = { rels, n, at, id, view };
        int ns = said ? bk_places_said(at, id, enc ? k : NULL, view, said, BK_PLACES) : 0;
        bku_to_open(outside, into ? real : NULL, said, ns, named, &names);
        bku_to_give(outside, &o);
        free(said);
    }
    char folder[PATH_MAX] = "";
    int r = no ? -1 : replace == BACKUP_RECOVER ? bk_recover(at, id, (const char *const *)rels, n, home, &o, folder, sizeof folder) :
            bk_restore_list(at, id, (const char *const *)rels, n, to[0] ? real : home, replace, suffix, &o, items, restore_step, rels);
    if (no) snprintf(o.error, sizeof o.error, "%s", no);
    if (use && *use->stop && !no && (r < 0 || o.errors)) {      /* closed in the middle: what could be read is there, and nothing wrong was written */
        r = 1;
        for (int i = 0; i < n; i++) if (items[i].r == -1) items[i].r = 1;
    }
    bku_to_free(outside);
    bst_view_free(view);
    bko_done(use);
    if (fd >= 0) close(fd);
    pthread_mutex_lock(&mu);
    if (d) bkc_wipe(d->sec->run, sizeof d->sec->run);
    rres.done = 1;
    rres.ok = r == 0 && !o.errors && !o.nleft;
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
    for (int i = 0; i < o.nleft && r >= 0; i++) {           /* of all of the backup, what has nowhere to go: its disk isn't there, or only the person can say where */
        if (rres.nfailed < RRES_FAILED) {
            bk_place_rel(o.left[i], rres.failed[rres.nfailed].rel);
            snprintf(rres.failed[rres.nfailed].error, sizeof rres.failed[0].error, "backup.placeAway");
        }
        rres.nfailed++;
    }
    snprintf(rres.error, sizeof rres.error, "%s", r > 0 ? "backup.interrupted" : o.error);
    int nfailed = rres.nfailed;
    if (d && !d->gone) look(d);             /* the room left, when it was restored onto that disk */
    if (d) { work_end(); let_go(d); }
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

/* one of its backups (with mu held) */
static void do_delete(Dest *d) {
    char id[BK_ID_LEN];
    int n = 0;
    snprintf(id, sizeof id, "%s", d->del);
    d->del[0] = 0;
    int no = restores(d);                       /* asked when it was asked for; and again now, right before */
    d->cancel = d->aside = 0;
    work_begin(d, W_DELETE, S_DELETING);
    emit();
    pthread_mutex_unlock(&mu);
    char at[BK_AT];
    BkoUse *use = keyed(d) && !no ? bko_use(d->keys, d->folder, d->kstate, BKO_TO_LIST) : NULL;
    int fd = machine_open(d, 0, at);
    gate_with(d, delete_stop, d);
    if (use && fd >= 0 && !bk_lock(fd) && !bst_delete(fd, &use->k, id)) bst_sweep(fd, &use->k);
    bko_done(use);
    if (!keyed(d) && !no && fd >= 0) bk_delete(at, id);
    gate(NULL);
    n = -1;                                     /* its disk isn't there any more: a look says so */
    char (*ids)[BK_ID_LEN] = fd >= 0 ? list_now(d, at, &n) : NULL;
    if (fd >= 0) close(fd);
    pthread_mutex_lock(&mu);
    relisted(d, ids, n);
    for (int i = 0; i < LS_SLOTS; i++) if (lss[i].st == LS_READY && lss[i].no == d->no) lss[i].at = 0;
    work_end();
    emit();
}

/* What was noted down in the home of the folders of other disks that aren't its job's any more goes (store.h; with mu held). It isn't of the destination */
static void do_forget(Dest *d) {
    int ns[BK_PLACES], n = 0;
    BkSealed k = { .state = d->kstate };
    d->forget = 0;
    for (int i = 0; i < d->cj->nsrc && n < BK_PLACES; i++) if (!d->cj->src[i].rel) ns[n++] = d->cj->src[i].n;
    hold(d);
    pthread_mutex_unlock(&mu);
    if (bst_places_forget(&k, ns, n)) fprintf(stderr, "backup: the names of folders that aren't copied any more weren't forgotten: %s\n", strerror(errno));
    pthread_mutex_lock(&mu);
    let_go(d);
}

/* Sets encryption up, or opens it when it is there (with mu held). It writes, so it is this thread's, in its turn */
static void do_setup(Dest *d) {
    char pass[256];
    int no = d->open.no;
    memcpy(pass, d->sec->pass, sizeof pass);
    bkc_wipe(d->sec->pass, sizeof d->sec->pass);
    d->open.want = 0;
    d->open.going = 1;
    hold(d);
    emit();
    pthread_mutex_unlock(&mu);
    uint8_t salt[BKC_SALT], chk[16], k[BKC_KEY];
    char ids[4][BK_ID_LEN], at[BK_AT] = "";
    /* the folder is made now, and nobody else writes there meanwhile */
    gate(d);
    int fd = machine_open(d, 1, at), e = errno, r;
    int info = fd >= 0 ? bkc_info_read(at, salt, chk) : -1;
    DIR *md = info > 0 ? opendir(at) : NULL;
    int unseen = info > 0 && !md;
    if (md) closedir(md);
    if (fd < 0) r = e == ELOOP ? -8 : -4;
    else if (bk_lock(fd)) r = -7;
    else if (info < 0 || unseen) r = -6;                  /* never a new encryption.json over one that can't be read */
    else if (!info) { r = bkc_unlock(at, pass, k); if (r == -3) r = -6; }
    else if (bk_list(at, ids, 4) > 0) r = -3;             /* unencrypted backups already exist here */
    else if (bk_drop_partial(at)) r = -4;                 /* one that was interrupted isn't a backup, and it is in the clear */
    else r = bkc_setup(at, pass, k) ? -4 : 0;
    gate(NULL);
    if (fd >= 0) close(fd);
    bkc_wipe(pass, sizeof pass);
    pthread_mutex_lock(&mu);
    int save = 0;
    if (d->gone) d->open.going = 0;
    else {
        opened(d, no, r, k);
        if (!r) save = seal(d);             /* also when it was locked meanwhile: it is encrypted */
    }
    bkc_wipe(k, sizeof k);
    let_go(d);
    if (save) {
        pthread_mutex_unlock(&mu);
        save_config();
        pthread_mutex_lock(&mu);
    }
}

/* what was remembered of the backups of destinations that aren't in the settings any more. Only two levels of plain files, by descriptor */
static void index_drop(int top, const char *name) {
    int fd = openat(top, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC), in = fd >= 0 ? openat(fd, "seg", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC) : -1, v[2] = { in, fd };
    for (int i = 0; i < 2; i++) {
        DIR *d = v[i] >= 0 ? fdopendir(v[i]) : NULL;
        for (struct dirent *e; d && (e = readdir(d));) if (e->d_name[0] != '.' || (strcmp(e->d_name, ".") && strcmp(e->d_name, ".."))) unlinkat(dirfd(d), e->d_name, 0);
        if (d && !i) unlinkat(fd, "seg", AT_REMOVEDIR);
        if (d) closedir(d); else if (v[i] >= 0) close(v[i]);
    }
    unlinkat(top, name, AT_REMOVEDIR);
}
static void indexes_sweep(void) {
    char p[PATH_MAX];
    int top = pathf(p, sizeof p, "%s/" KEYS_DIR, home) ? -1 : open(p, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    DIR *d = top >= 0 ? fdopendir(top) : NULL;
    if (!d && top >= 0) close(top);
    for (struct dirent *e; d && (e = readdir(d));) {
        if (strncmp(e->d_name, "index-", 6)) continue;
        pthread_mutex_lock(&mu);
        int stays = settings != SET_OK || dest_of(NULL, e->d_name + 6);
        pthread_mutex_unlock(&mu);
        if (!stays) index_drop(top, e->d_name);
    }
    if (d) closedir(d);
}

static void *thread_main(void *arg) {
    (void)arg;
    quiet_thread();
    lowest();
    indexes_sweep();
    pthread_mutex_lock(&mu);
    for (;;) {
        unsigned seen = wakes;              /* read first: whatever changes from here on, away from mu too, is seen by wait_until */
        if (rjob.pending) { do_restore(); continue; }
        Dest *d = NULL;
        for (int i = 0; i < ndests && !d; i++) if (dests[i]->del[0]) d = dests[i];
        if (d) { do_delete(d); continue; }
        for (int i = 0; i < ndests && !d; i++) if (dests[i]->forget) d = dests[i];
        if (d) { do_forget(d); continue; }
        for (int i = 0; i < ndests && !d; i++) if (dests[i]->open.want && dests[i]->open.create) d = dests[i];
        if (d) { do_setup(d); continue; }
        if (batt_until && (batt_until <= time(NULL) || !set.battery)) batt_until = 0;
        double until;
        if (!(d = pick(NULL, &until))) { wait_until(seen, until); continue; }
        /* a backup starts from what the disk says now, not when it was last looked at: whether it is there, whether
         * its backups are encrypted. The key was for encrypted backups that aren't there any more: nothing is copied unencrypted instead */
        if (d->disk.usable && !d->disk.doubt && !d->enc && d->have_key) key_wipe(d);
        /* (a disk that isn't there, or can't be told encrypted or not, is do_snapshot's to say) */
        if (d->disk.usable && !d->disk.why && !d->disk.doubt && may_write(d) == RUN_LOCKED) {
            /* encrypted and no passphrase: wait for the user to enter it (never copy unencrypted). The others go on */
            d->run_look = 0;
            d->state = S_LOCKED;
            emit();
            continue;
        }
        int batt = set.battery;
        if (batt) {
            pthread_mutex_unlock(&mu);
            batt = on_battery();
            pthread_mutex_lock(&mu);
            if (wakes != seen) continue;        /* d may be gone */
        }
        if (batt) {
            /* on battery: none starts; asked again in a minute, or when the person does something */
            batt_until = time(NULL) + BATTERY_RECHECK;
            for (int i = 0; i < ndests; i++) {
                Dest *w = dests[i];
                if (w->run_look) { w->run_look = 0; w->batt = 1; w->state = S_PAUSED; }
            }
            emit();
            continue;
        }
        long asked = d->asked;
        d->run_look = 0;
        d->asked = 0;
        d->batt = 0;
        d->last_try = time(NULL);
        if (d->state == S_PAUSED) d->state = S_IDLE;
        do_snapshot(d, asked);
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
    if (pathf(cfg_path, sizeof cfg_path, "%s/.config/lordos/backup.json", home) || pathf(jobs_path, sizeof jobs_path, "%s/.config/lordos/backup-jobs.json", home) ||
        pathf(state_path, sizeof state_path, "%s/.local/state/lordos/backup-state.json", home)) return -1;
    pthread_condattr_t ca;
    pthread_condattr_init(&ca);
    pthread_cond_init(&cv, &ca);        /* CLOCK_REALTIME: backups follow wall-clock time */
    efd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    mlock(secrets, sizeof secrets);     /* no key goes to swap */
    /* before the settings: which sets this computer has. (hn: what the other computers of a set call this one) */
    bkp_person(home, u);
    bkj_outside = 1;
    bko_places(key_places);
    bko_start(home, hn, keys_news);
    int save = load_config();           /* (nobody else is here yet: without mu) */
    started_at = time(NULL);
    pthread_mutex_lock(&mu);
    for (int i = 0; i < ndests; i++) look(dests[i]);        /* begun here, not by the thread: at the desktop's priority, not at the lowest */
    int r = detached(thread_main, NULL);
    if (!r) { started = 1; emit(); }        /* the settings are known from here on */
    else { while (ndests) dest_drop(dests[0]); close(efd); efd = -1; }
    pthread_mutex_unlock(&mu);
    if (!r && save) save_config();
    return r;
}

int backup_fd(void) { return efd; }

static char *status_text(void);

void backup_dispatch(void (*fn)(const char *json)) {
    uint64_t v;
    if (efd < 0 || read(efd, &v, sizeof v) != sizeof v) return;
    char *j = started ? status_text() : NULL;           /* not backup_status_json: an answer never asks for another look */
    if (j) { fn(j); free(j); }
}

/* ---- API (main thread): memory only, never a disk ---- */

/* the first one is on the screen of today's window; the others when somebody asked for their backups a moment ago */
char *backup_status_json(void) {
    if (!started) return NULL;
    pthread_mutex_lock(&mu);
    Dest *f = first();
    double t = now_s();
    for (int i = 0; i < ndests; i++) look_if_old(dests[i], dests[i] == f || (dests[i]->screen > 0 && t - dests[i]->screen < 60) ? LOOK_OLD : LOOK_REST);
    pthread_mutex_unlock(&mu);
    return status_text();
}

/* text that grows; out of memory, and it is none */
typedef struct { char *s; size_t n, cap; int bad; } Text;
static int room(Text *t, size_t more) {
    if (t->bad || t->n + more + 1 <= t->cap) return t->bad;
    size_t cap = (t->cap ? t->cap * 2 : 4096) + more;
    char *s = realloc(t->s, cap);
    if (!s) { t->bad = 1; return 1; }
    t->s = s;
    t->cap = cap;
    return 0;
}
__attribute__((format(printf, 2, 3)))
static void add(Text *t, const char *fmt, ...) {
    va_list ap, aq;
    va_start(ap, fmt);
    va_copy(aq, ap);
    int n = vsnprintf(NULL, 0, fmt, aq);
    va_end(aq);
    if (n >= 0 && !room(t, (size_t)n)) t->n += (size_t)vsnprintf(t->s + t->n, t->cap - t->n, fmt, ap);
    va_end(ap);
}
static void quote(Text *t, const char *s) {
    size_t most = strlen(s) * 6 + 3;
    if (!room(t, most)) t->n += json_quote(t->s + t->n, most, s);
}
static char *text_end(Text *t) { if (!t->bad && t->s) return t->s; free(t->s); return NULL; }
static const char *tf(int v) { return v ? "true" : "false"; }
#define U(v) ((unsigned long long)(v))

static int listed(const Dest *d, const char *id) {
    if (d->disk.known < 2) return 0;
    for (int i = 0; i < d->disk.n; i++) if (!strcmp(d->disk.ids[i], id)) return 1;
    return 0;
}

/* the person said Stop, and it hasn't ended yet */
static int stopping(const Dest *d) { return working == d && d->cancel && !d->aside; }
static void add_progress(Text *t, const Dest *d) {
    static const Progress none;
    static const char *const phases[] = { "start", "count", "copy", "clean", "save" };
    const Progress *p = d ? &d->prog : &none;
    add(t, "{\"phase\":\"%s\",\"stopping\":%s,", d && working == d && work == W_BACKUP ? phases[d->phase] : "", tf(d && stopping(d)));
    add(t, "\"files\":%llu,\"totalFiles\":%llu,\"bytes\":%llu,\"totalBytes\":%llu,\"copied\":%llu,\"linked\":%llu,\"file\":",
        U(p->files), U(p->total_files), U(p->bytes), U(p->total_bytes), U(p->copied), U(p->linked));
    quote(t, d ? d->cur_file : "");
    add(t, "}");
}

/* names: 0, without the ones of what was left out (STATUS_MAX). missing: status().jobs has them too */
static void add_last(Text *t, const Dest *d, int names, int missing) {
    static const Last none = { .ok = 1 };
    const Last *l = d ? &d->last : &none;
    add(t, "{\"when\":%lld,\"ok\":%d,\"id\":\"%s\",\"files\":%llu,\"copied\":%llu,\"linked\":%llu,\"bytes\":%llu,\"errors\":%llu,\"secs\":%.1f,\"error\":",
        (long long)l->when, l->ok, l->id, U(l->files), U(l->copied), U(l->linked), U(l->bytes), U(l->errors), l->secs);
    quote(t, d ? d->last_error : "");
    add(t, ",\"machinesBusy\":%llu,\"machinesBusyNames\":[", U(l->vm_busy));
    for (int i = 0; names && i < l->vm_nnames && i < BK_VM_NAMES; i++) { if (i) add(t, ","); quote(t, l->vm_names[i]); }     /* clean UTF-8 (engine.c) */
    add(t, "],\"machinesLeftOut\":%llu,\"safesOpen\":[", U(l->vm_left_out));
    for (int i = 0; names && i < l->nsafes; i++) { add(t, "%s{\"name\":", i ? "," : ""); quote(t, l->safes[i].name); add(t, ",\"copied\":%lld}", (long long)l->safes[i].copied); }
    add(t, "]");
    if (missing) {
        add(t, ",\"machinesStarted\":[");
        for (int i = 0; names && i < l->nstarted; i++) { if (i) add(t, ","); quote(t, l->started[i]); }
        add(t, "]");
        add(t, ",\"missing\":[");
        for (int i = 0; names && i < l->nmissing; i++) { if (i) add(t, ","); quote(t, l->missing[i]); }
        add(t, "]");
    }
    add(t, "}");
}

/* what was found, but for the backups deleted since; at most `most` of them named, the newest. Its count */
static int check_bad(const Dest *d) {
    int n = 0;
    for (int i = 0; d && d->chk.st == CHK_DONE && i < d->chk.r.nbackups; i++) n += listed(d, d->chk.r.backups[i].id);
    return n;
}
static void add_check(Text *t, const Dest *d, int most) {
    int bad = check_bad(d), done = d && d->chk.st == CHK_DONE, n = 0;
    const BkCheck *r = done ? &d->chk.r : NULL;
    add(t, "{\"state\":\"%s\",\"files\":%llu,\"clear\":%llu,\"empty\":%llu,\"unknown\":%llu,\"errors\":%llu,\"count\":%d,\"backups\":[",
        done ? "done" : d && d->chk.st == CHK_RUNNING ? "running" : "none", U(d ? d->chk.files : 0), U(bad ? r->clear : 0), U(bad ? r->empty : 0), U(bad ? r->unknown : 0),
        U(done ? r->errors : 0), bad);
    for (int i = done ? r->nbackups - 1 : -1; i >= 0 && n < most; i--) {
        const BkCheckOne *b = &r->backups[i];
        if (listed(d, b->id)) add(t, "%s{\"id\":\"%s\",\"clear\":%llu,\"empty\":%llu,\"unknown\":%llu}", n++ ? "," : "", b->id, U(b->clear), U(b->empty), U(b->unknown));
    }
    add(t, "]}");
}

static void add_unlock(Text *t, const Dest *d) {
    add(t, "{\"done\":%s,\"ok\":%s,\"error\":\"%s\"}", tf(d && d->ures.done), tf(d && d->ures.ok), d ? d->ures.error : "");
}

static int opening(const Dest *d) { return d->open.want || d->open.going; }
static int is_locked(const Dest *d) { return want_enc(d) && !d->have_key && !keyed(d); }
static int checking(const Dest *d) { return d->disk.known < 2 || (d->run_look && d->disk.seq < d->run_look); }

/* None of the folders of other disks that it copies was there, and there is nothing else to copy. While it is asked again, too: that isn't a backup that is
 * running. By hand it is only said for a while, for nothing asks again */
#define NOSOURCE_TOLD 300
static int begins(const Dest *d) { return working == d && work == W_BACKUP && d->phase == BKP_START && d->state == S_RUNNING; }
static int no_source(const Dest *d, time_t now) { return d->nosource && (working != d || begins(d)) && (d->cf->interval || now - d->nosource < NOSOURCE_TOLD); }

/* one line of what is wrong or going on with one, the first that is true (docs/BACKUP-JOBS.md 16.5) */
static const char *shown(const Dest *d, time_t now, const char **why) {
    int still = no_source(d, now), going = working == d && !still, due = !still && (d->asked || (d->next && d->next <= now));
    *why = "";
    if (going && work != W_BACKUP) return state_names[work == W_RESTORE ? S_RESTORING : S_DELETING];
    if (going) { if (d->state == S_PAUSED && d->batt && !d->pause) *why = "battery"; return state_names[d->state == S_PAUSED ? S_PAUSED : S_RUNNING]; }
    if (opening(d)) return "unlocking";
    if (d->disk.known && !d->disk.avail) return "nodest";
    if (d->disk.known && !d->disk.usable) { *why = "backup.destUnwritable"; return "refused"; }
    if (d->disk.why) { *why = d->disk.why; return "refused"; }
    if (keyed(d) && !d->ours && d->cf->interval) { *why = "backup.notJoined"; return "refused"; }       /* it should make backups, and can't: its keys aren't in this home any more */
    if (d->pause) return "paused";
    if (d->disk.known == 2 && is_locked(d)) return "locked";
    if (d->batt && due) { *why = "battery"; return "paused"; }
    if (due && working) return "waiting";
    if (still) return "nosource";
    return d->last.when && !d->last.ok ? "failed" : "idle";
}

/* 7.3 of BACKUP-JOBS.md: a disk that lives in a drawer isn't a fault for a week; one that is there, three times its schedule. While the
 * computer was off or asleep none could be made: it has to have been on for a while, and this one not waiting behind another */
static int late(const Dest *d, time_t now, time_t ok) {
    int lacks = d->nplaces < 0, still = no_source(d, now);
    for (int i = 0; i < d->nplaces; i++) lacks |= d->places[i].state != BKS_COPIED && place_in(d->cj, d->places[i].n) != NULL;
    if (lacks && d->was.made > ok) ok = d->was.made;            /* they are made, and which folder isn't in them is told apart */
    if (!d->disk.known || !d->cf->interval || set.off || !ok || (working == d && !still)) return 0;
    if (now < (woke_at > started_at ? woke_at : started_at) + LATE_CHANCE) return 0;
    if (!d->disk.avail || still) return now - ok > LATE_AWAY;
    return now - ok > 3 * (time_t)d->cf->interval && !(working && d->next && d->next <= now);
}

/* what a disk says of a key set */
static void add_ways(Text *t, const BkjFound *f) {
    static const char *const kinds[] = { "", "password", "key", "both", "recovery" };
    add(t, "{\"id\":\"%s\",\"n\":%u,\"mode\":\"%s\",\"ways\":[", f->set, f->kn, kinds[f->mode]);
    for (int i = 0; i < f->nw; i++) add(t, "%s{\"kind\":\"%s\",\"pin\":%s}", i ? "," : "", kinds[f->w[i].kind], tf(f->w[i].pin));
    add(t, "]}");
}

static void add_dest(Text *t, const Dest *d, time_t now, int names) {
    const char *why, *st = shown(d, now, &why);
    int k = d->disk.known, here = k == 2 && d->disk.avail;
    time_t ok = d->last_ok ? d->last_ok : here ? 0 : d->was.ok;
    add(t, "{\"id\":\"%s\",\"state\":\"%s\",\"why\":\"%s\",\"available\":%s,\"checking\":%s,\"free\":%.0f,\"total\":%.0f,"
           "\"encrypted\":%s,\"locked\":%s,\"unreadable\":%s,\"sameDisk\":%s,\"restoreOnly\":%s,\"next\":%lld,\"lastOk\":%lld,\"seen\":%lld,\"made\":%lld,\"late\":%s,\"count\":%d,\"oldest\":%lld,\"progress\":",
        d->id, st, why, k ? tf(d->disk.avail) : "null", tf(checking(d)), d->disk.freeb, d->disk.totalb,
        tf(is_enc(d)), tf(is_locked(d)), tf(k == 2 && d->disk.doubt), tf(d->disk.same), tf(d->cf->only), no_source(d, now) ? 0 : (long long)d->next, (long long)ok, (long long)d->was.seen, (long long)(here ? d->disk.n ? bk_id_time(d->disk.ids[d->disk.n - 1]) : 0 : d->was.made), tf(late(d, now, ok)),
        here ? d->disk.n : d->was.count, (long long)(here ? d->disk.n ? bk_id_time(d->disk.ids[0]) : 0 : d->was.oldest));
    if (working == d && work == W_BACKUP && !no_source(d, now)) add_progress(t, d); else add(t, "null");
    add(t, ",\"stopping\":%s,\"places\":[", tf(stopping(d)));
    for (int i = 0, m = 0; i < d->nplaces; i++) {
        char one[600];
        if (!place_in(d->cj, d->places[i].n) || bku_text(&d->places[i], 1, one, sizeof one) < 3) continue;
        one[strlen(one) - 1] = 0;                   /* without the list's own brackets */
        add(t, "%s%s", m++ ? "," : "", one + 1);
    }
    add(t, "]");
    if (keyed(d)) {
        const BkjFound *l = &d->disk.later;
        add(t, ",\"keys\":\"%s\",\"used\":%.0f,\"others\":%d,\"newer\":%d,\"replaced\":%s,\"older\":%s,\"damaged\":[", d->keys, here ? d->disk.used : -1, here ? d->disk.nothers : 0, here ? d->disk.newer : 0, tf(here && d->disk.replaced), tf(here && d->disk.older));
        for (int i = 0; here && i < d->disk.ndamaged; i++) add(t, "%s{\"id\":\"%s\",\"readable\":%s}", i ? "," : "", d->disk.damaged[i], d->disk.opens >> i & 1 ? "true" : "false");
        add(t, "],\"later\":");
        if (!here || !l->set[0]) add(t, "null");
        else add_ways(t, l);
    }
    add(t, ",\"last\":");
    add_last(t, d, names, 1);
    add(t, ",\"unlock\":");
    if (d->ures.asked) add_unlock(t, d); else add(t, "null");
    add(t, ",\"check\":");
    if (check_bad(d)) add_check(t, d, CHECK_NAMED_EACH); else add(t, "null");
    add(t, "}");
}

/* with mu held */
static char *status_build(int names) {
    Text o = { 0 }, *t = &o;
    static const char *const how[] = { "ok", "damaged", "newer", "damaged" }, *const kinds[] = { "", "backup", "restore", "delete" };
    const Dest *f = first();
    time_t now = time(NULL);
    woke();
    /* what the disk last said: null and "checking" until it answers, never "it isn't there" */
    int any = choice.pending || f, known = choice.pending || !f ? 0 : f->disk.known;
    add(t, "{\"state\":\"%s\",\"battery\":%s,\"userPause\":%s,\"dest\":", !f ? "idle" : f->open.going && working != f ? "unlocking" : no_source(f, now) && (f->state == S_IDLE || begins(f)) ? "nosource" : state_names[f->state], tf(f && f->batt), tf(f && f->pause));
    quote(t, choice.pending ? choice.dest : f ? f->path : "");
    add(t, ",\"destAvailable\":%s,\"destFree\":%.0f,\"destTotal\":%.0f,\"checking\":%s,\"reads\":%u,\"choice\":{\"pending\":%s,\"done\":%s,\"ok\":%s,\"error\":\"%s\"},",
        any && !known ? "null" : tf(known && f->disk.avail), known ? f->disk.freeb : -1, known ? f->disk.totalb : -1, tf(any && (known < 2 || checking(f))), reads,
        tf(choice.pending), tf(choice.done), tf(choice.ok), choice.error);
    add(t, "\"next\":%lld,\"lastOk\":%lld,\"progress\":", (long long)(f && !no_source(f, now) ? f->next : 0),
        (long long)(!f ? 0 : f->last_ok ? f->last_ok : f->disk.known == 2 && f->disk.avail ? 0 : f->was.ok));
    add_progress(t, f);
    add(t, ",\"last\":");
    add_last(t, f, 1, 0);
    add(t, ",\"restore\":{\"done\":%s,\"ok\":%s,\"id\":\"%s\",\"files\":%llu,\"keptBoth\":%llu,\"replaced\":%llu,\"skipped\":%llu,\"errors\":%llu,\"emptyKey\":%llu,\"links\":%llu,\"recover\":%s,\"folder\":",
        tf(rres.done), tf(rres.ok), rres.id, U(rres.files), U(rres.kept), U(rres.replaced), U(rres.skipped), U(rres.errors), U(rres.empty), U(rres.links), tf(rres.recover));
    quote(t, rres.folder);
    add(t, ",\"unprotected\":[");
    for (uint64_t i = 0; i < rres.empty && i < BK_NAMED; i++) { if (i) add(t, ","); quote(t, rres.names[i]); }
    add(t, "],\"linksFile\":");
    quote(t, rres.links_file);
    add(t, ",\"error\":");
    quote(t, rres.error);
    add(t, ",\"count\":%d,\"index\":%d,\"current\":", rres.count, rres.index);
    quote(t, rres.cur);
    add(t, ",\"failedCount\":%d,\"failed\":[", rres.nfailed);
    for (int i = 0; i < rres.nfailed && i < RRES_FAILED; i++) {
        add(t, "%s{\"rel\":", i ? "," : "");
        quote(t, rres.failed[i].rel);
        add(t, ",\"error\":");
        quote(t, rres.failed[i].error);
        add(t, "}");
    }
    add(t, "],\"job\":\"%s\",\"dest\":\"%s\"},\"check\":", rres.job, rres.dest);
    add_check(t, f, CHECK_NAMED);
    int enc = f ? want_enc(f) : first_def.encrypt;
    add(t, ",\"encryption\":true,\"encryptionUnreadable\":%s,\"destEncrypted\":%s,\"encrypted\":%s,\"locked\":%s,\"unlock\":", tf(known == 2 && f->disk.doubt), tf(f && f->enc), tf(enc),
        tf(enc && !(f && f->have_key)));
    add_unlock(t, f);
    /* how encrypted backups open (bkopen.h): never what opens them, nor a recovery key (backup_keys_op) */
    char *sets = bko_sets_json();
    add(t, ",\"keySets\":%s,\"fromTerminal\":%u,\"look\":", sets ? sets : "[]", bko_from_terminal());
    free(sets);
    if (rescue.busy || rescue.json) add(t, "{\"busy\":%s,\"list\":%s}", tf(rescue.busy), rescue.json ? rescue.json : "[]"); else add(t, "null");
    /* and all the jobs */
    add(t, ",\"rev\":%d,\"off\":%s,\"settings\":\"%s\",\"now\":[", set.rev, tf(set.off), how[settings]);
    if (working && !working->gone && !(begins(working) && no_source(working, now))) add(t, "{\"kind\":\"%s\",\"job\":\"%s\",\"dest\":\"%s\",\"silent\":%s}", kinds[work], working->job, working->id, tf(working->silent));
    add(t, "],\"choices\":[");
    int n = 0;
    for (const Pend *p = pends; p; p = p->next) {
        add(t, "%s{\"job\":\"%s\",\"path\":", n++ ? "," : "", p->job);
        quote(t, p->place ? p->place->path : p->source ? p->rel : p->sent);
        add(t, ",\"source\":%s,\"pending\":%s,\"ok\":%s,\"error\":\"%s\"}", tf(p->source), tf(p->st <= P_CHECKING), tf(p->st == P_TAKEN), p->error);
    }
    /* other backups on the same disks, which nobody here writes: a job can go on with them */
    add(t, "],\"found\":[");
    n = 0;
    for (int i = 0; i < ndests; i++) for (int k = 0; k < dests[i]->disk.nfound && n < FOUND_TOLD; k++) {
        const Dest *d = dests[i];
        const BkjFound *b = &d->disk.found[k];
        if (!d->disk.avail || folder_taken(&set, d->path, b->folder, "")) continue;
        add(t, "%s{\"dest\":\"%s\",\"folder\":\"%s\",\"name\":", n++ ? "," : "", d->id, b->folder);
        quote(t, b->name);
        add(t, ",\"count\":%d,\"last\":%lld,\"encrypted\":%s", b->n, (long long)bk_id_time(b->last), tf(b->enc));
        if (b->set[0]) { add(t, ",\"keys\":"); add_ways(t, b); }
        add(t, "}");
    }
    add(t, "],\"jobs\":[");
    for (int i = 0; i < set.njobs; i++) {
        add(t, "%s{\"id\":\"%s\",\"dests\":[", i ? "," : "", set.j[i].id);
        for (int k = 0, m = 0; k < set.j[i].ndests; k++) {
            const Dest *d = dest_of(set.j[i].id, set.j[i].d[k].id);
            if (!d) continue;
            if (m++) add(t, ",");
            add_dest(t, d, now, names);
        }
        add(t, "]}");
    }
    add(t, "]}");
    return text_end(t);
}

static char *status_text(void) {
    pthread_mutex_lock(&mu);
    char *s = status_build(1);
    if (s && strlen(s) > STATUS_MAX) { free(s); s = status_build(0); }
    pthread_mutex_unlock(&mu);
    return s;
}

/* the settings as the person left them: a destination still being checked is already the one they see */
char *backup_config_json(void) {
    if (!started) return NULL;
    Config *c = malloc(sizeof *c);
    if (!c) return NULL;
    pthread_mutex_lock(&mu);
    first_config(c);
    if (choice.pending) snprintf(c->dest, sizeof c->dest, "%s", choice.dest);
    pthread_mutex_unlock(&mu);
    char *t = config_text(c);
    free(c);
    return t;
}

/* what the last settings brought and is known by now isn't told any more (with mu held) */
static void choices_clear(void) { for (Pend *p = pends, *q; p; p = q) { q = p->next; if (p->st > P_CHECKING) pend_drop(p); } }

/* a new thing to be checked, last in the list (with mu held). NULL: no memory */
static Pend *pend_new(const char *job) {
    Pend *p = calloc(1, sizeof *p), **q = &pends;
    if (!p) return NULL;
    while (*q) q = &(*q)->next;
    *q = p;
    snprintf(p->job, sizeof p->job, "%s", job);
    return p;
}

int backup_configure(const char *json, char *err, size_t n) {
    if (!started) { lerr_set(err, n, "backup.notRunning", NULL); return -1; }
    if (strlen(json) > 60000) { lerr_set(err, n, "backup.configTooLarge", NULL); return -1; }
    Config *c = malloc(sizeof *c);
    if (!c) { lerr_set(err, n, "backup.saveFailed", NULL); return -1; }
    if (parse_config(json, strlen(json), c, err, n)) { free(c); return -1; }
    const char *no = NULL;
    BkjSet made = { 0 };
    char **excl = NULL;
    int nexcl = 0;
    pthread_mutex_lock(&mu);
    BkjJob *j = first_job();
    Dest *f = first();
    int check = c->dest[0] && strcmp(c->dest, f ? f->path : ""), other = !choice.pending || strcmp(c->dest, choice.dest);
    /* everything that can be refused, before anything changes */
    if (old_unread) no = "backup.saveFailed";
    if (!no && other && check && nlooks >= LOOKS_MAX) no = "backup.busy";
    for (int i = 0; other && check && j && !no && i < j->ndests; i++) if ((!f || strcmp(j->d[i].id, f->id)) && !strcmp(j->d[i].path, c->dest)) no = "backup.destTwice";
    if (!no && !j && (c->dest[0] || c->nexcl)) {        /* somebody removed it: a new one, of the whole home */
        BkjJob *v = set.njobs < BKJ_JOBS ? realloc(set.j, (size_t)(set.njobs + 1) * sizeof *v) : NULL;
        if (v) set.j = v;
        if (!v) no = set.njobs < BKJ_JOBS ? "backup.saveFailed" : "backup.tooManyJobs";
        else if (bkj_from_old("{}", 2, &made) || made.njobs != 1) no = "backup.saveFailed";
        else {
            memmove(&set.j[1], &set.j[0], (size_t)set.njobs++ * sizeof *set.j);
            set.j[0] = made.j[0];
            made.njobs = 0;
            j = &set.j[0];
        }
        dests_order();
    }
    if (!no && j) {
        const char *v[BKJ_EXCLUDES];
        for (int i = 0; i < c->nexcl; i++) v[i] = c->excl[i];
        if (!(excl = rels_copy(v, c->nexcl))) no = "backup.saveFailed"; else nexcl = c->nexcl;
    }
    if (!no && other && check) {
        Pend *p = pend_new(BKJ_FIRST);
        if (!p) no = "backup.saveFailed";
        else {
            snprintf(p->sent, sizeof p->sent, "%s", c->dest);
            snprintf(p->d.path, sizeof p->d.path, "%s", c->dest);
            new_id(p->d.id);
            if (f) snprintf(p->instead, sizeof p->instead, "%s", f->id);
            p->st = P_CHECKING;
            if (detached(check_main, p)) { p->st = P_REFUSED; pend_drop(p); no = "backup.busy"; }
            else {
                nlooks++;
                p->st = P_TAKEN;                /* not to be cleared as another one below */
                for (Pend *o = pends, *q; o; o = q) { q = o->next; if (o != p && (o->st > P_CHECKING || o->legacy)) pend_drop(o); }
                p->st = P_CHECKING;
                p->legacy = 1;
            }
        }
    }
    if (no) {
        pthread_mutex_unlock(&mu);
        bkj_free(&made);
        rels_free(excl, nexcl);
        free(c);
        lerr_set(err, n, no, NULL);
        return -1;
    }
    if (other) {        /* (the one being checked: only the rest changes) */
        /* the one in use is not asked for again: every backup looks at it before it starts */
        if (!check) {
            for (Pend *o = pends, *q; o; o = q) { q = o->next; if (o->st > P_CHECKING || o->legacy) pend_drop(o); }
            if (!c->dest[0] && f) {
                dest_drop(f);
                dest_conf_remove(j, 0);
                f = NULL;
                dests_order();
            }
        }
        choice.pending = check;
        choice.done = choice.ok = !check;
        choice.run = 0;
        choice.error[0] = 0;
        snprintf(choice.dest, sizeof choice.dest, "%s", check ? c->dest : "");
        reads++;
    }
    /* everything but the destination, at once */
    if (j) {
        char **was = j->excl;
        int nwas = j->nexcl;
        j->excl = excl;
        j->nexcl = nexcl;
        excl = was;
        nexcl = nwas;
    }
    set.battery = c->battery_pause;
    if (f) {
        f->cf->interval = c->interval;
        if (c->interval < 86400) f->cf->at = -1;
        BkjDest now = { .encrypt = c->encrypt || is_enc(f) };   /* backups that are encrypted stay so */
        enc_asked(f, &now);
        f->cf->encrypt = now.encrypt;
        first_def.encrypt = 0;
    } else first_def.encrypt = c->encrypt;
    first_def.interval = c->interval;
    set.rev++;
    batt_until = 0;
    wake();
    emit();
    pthread_mutex_unlock(&mu);
    bkj_free(&made);
    rels_free(excl, nexcl);
    free(c);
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

/* the destination being checked isn't waited for any more (with mu held) */
static void choice_lost(void) {
    choice.pending = choice.run = choice.ok = 0;
    choice.done = 1;
    snprintf(choice.error, sizeof choice.error, "backup.destMissing");
    reads++;
}

void backup_choice_drop(void) {
    pthread_mutex_lock(&mu);
    if (choice.pending) {
        for (Pend *p = pends, *q; p; p = q) { q = p->next; if (p->legacy) pend_drop(p); }
        choice_lost();
        emit();
    }
    pthread_mutex_unlock(&mu);
}

/* ---- several jobs (backup.h, docs/BACKUP-JOBS.md 16.5) ---- */

static const char *interval_name(int s) { return s == 0 ? "manual" : s == 86400 ? "daily" : s == 7 * 86400 ? "weekly" : "hourly"; }

static void add_conf(Text *t, const BkjDest *c, int pending, int *n) {
    char *const *v = c->edit ? c->want : c->incl;               /* as the person sent it */
    int nv = c->edit ? c->nwant : c->nincl;
    add(t, "%s{\"id\":\"%s\",\"path\":", (*n)++ ? "," : "", c->id);
    quote(t, c->path);
    if (c->folder[0]) add(t, ",\"folder\":\"%s\"", c->folder);
    if (c->keys[0]) add(t, ",\"keys\":\"%s\"", c->keys);
    if (c->only) add(t, ",\"restoreOnly\":true");
    add(t, ",\"include\":");
    if (!v) add(t, "null");
    else {
        add(t, "[");
        for (int i = 0; i < nv; i++) { if (i) add(t, ","); quote(t, v[i]); }
        add(t, "]");
    }
    add(t, ",\"interval\":\"%s\",\"at\":", interval_name(c->interval));
    if (c->at < 0) add(t, "null"); else add(t, "\"%02d:%02d\"", c->at / 60 % 24, c->at % 60);
    add(t, ",\"encrypt\":%s%s}", tf(c->encrypt), pending ? ",\"pending\":true" : "");
}

/* a folder of another disk (which file system it is of is only this computer's to know: bkj_fill) */
static void add_place(Text *t, int n, const char *path, int file, int empty) {
    add(t, "{\"n\":%d,\"path\":", n);
    quote(t, path);
    add(t, "%s%s}", file ? ",\"file\":true" : "", empty ? ",\"empty\":true" : "");
}

char *backup_settings_json(void) {
    if (!started) return NULL;
    Text o = { 0 }, *t = &o;
    pthread_mutex_lock(&mu);
    add(t, "{\"version\":%d,\"rev\":%d,\"pauseOnBattery\":%s,\"off\":%s,\"jobs\":[", BKJ_VERSION, set.rev, tf(set.battery), tf(set.off));
    for (int i = 0; i < set.njobs; i++) {
        const BkjJob *j = &set.j[i];
        int n = 0;
        add(t, "%s{\"id\":\"%s\",\"name\":", i ? "," : "", j->id);
        quote(t, j->name);
        add(t, ",\"icon\":\"%s\",\"sources\":[", j->icon);
        for (int k = 0; k < j->nsrc; k++) if (j->src[k].st != BKJ_SRC_LEAVING) {
            const BkjSource *q = &j->src[k];
            if (n++) add(t, ",");
            if (q->rel) quote(t, q->rel); else add_place(t, q->n, q->path, q->file, q->empty);
        }
        n = 0;
        for (const Pend *p = pends; p; p = p->next) if (p->source && p->st <= P_CHECKING && !strcmp(p->job, j->id)) {
            add(t, n++ ? "," : "],\"pending\":[");
            if (p->place) add_place(t, p->place->n, p->place->path, 0, p->place->empty); else quote(t, p->rel);
        }
        add(t, "],\"exclude\":[");
        for (int k = 0; k < j->nexcl; k++) { if (k) add(t, ","); quote(t, j->excl[k]); }
        add(t, "],\"dests\":[");
        n = 0;
        for (int k = 0, from = 0; k <= j->ndests; k++) {        /* each where it will be */
            const Dest *d = k < j->ndests ? dest_of(j->id, j->d[k].id) : NULL;
            int to = d ? d->pos : INT_MAX;
            for (const Pend *p = pends; p; p = p->next)
                if (!p->source && p->st <= P_CHECKING && !strcmp(p->job, j->id) && p->pos >= from && p->pos < to) add_conf(t, &p->d, 1, &n);
            if (k < j->ndests) add_conf(t, &j->d[k], 0, &n);
            from = to;
        }
        add(t, "]}");
    }
    add(t, "]}");
    pthread_mutex_unlock(&mu);
    return text_end(t);
}

/* the settings with what is being checked in them, for bkj_fill and bkj_ids: whose ids and numbers are known (with mu held). Only its arrays are its own */
static void pending_free(BkjSet *v) { for (int i = 0; v->j && i < v->njobs; i++) free(v->j[i].src); free(v->j); v->j = NULL; }
static int with_pending(BkjSet *v) {
    int waits = 0;
    for (const Pend *p = pends; p; p = p->next) waits++;
    *v = set;
    if (!(v->j = calloc((size_t)set.njobs + 1, sizeof *v->j))) return -1;
    if (set.njobs) memcpy(v->j, set.j, (size_t)set.njobs * sizeof *v->j);
    for (int i = 0; i < v->njobs; i++) v->j[i].src = NULL;
    for (int i = 0; i < v->njobs; i++) {
        if (!(v->j[i].src = calloc((size_t)(set.j[i].nsrc + waits) + 1, sizeof *v->j[i].src))) { pending_free(v); return -1; }
        if (set.j[i].nsrc) memcpy(v->j[i].src, set.j[i].src, (size_t)set.j[i].nsrc * sizeof *v->j[i].src);
    }
    for (const Pend *p = pends; p; p = p->next) for (int i = 0; i < v->njobs && p->st <= P_CHECKING; i++) {
        BkjJob *j = &v->j[i];
        if (strcmp(j->id, p->job)) continue;
        if (p->place) j->src[j->nsrc++] = (BkjSource){ .n = p->place->n, .empty = p->place->empty, .path = p->place->path };
        else if (!p->source && j->ndests < BKJ_DESTS) j->d[j->ndests++] = p->d;
    }
    return 0;
}

static Pend *pend_source(const char *job, const char *rel) {
    for (Pend *p = pends; p; p = p->next) if (p->st <= P_CHECKING && p->source && !strcmp(p->job, job) && !strcmp(p->rel, rel)) return p;
    return NULL;
}
/* the one that is at `at` in the backup (bkj_at: also one of another disk, by its number) */
static const BkjSource *src_of(const BkjJob *j, const char *at) {
    char b[32];
    for (int i = 0; j && i < j->nsrc; i++) if (!strcmp(bkj_at(&j->src[i], b), at)) return &j->src[i];
    return NULL;
}
static int src_has(const BkjJob *j, const char *at) { return src_of(j, at) != NULL; }
/* do they copy the same to that destination? */
static int same_content(const BkjJob *a, const BkjDest *x, const BkjJob *b, const BkjDest *y) {
    if (a->nsrc != b->nsrc || !strs_same(a->excl, a->nexcl, b->excl, b->nexcl) || !strs_same(x->incl, x->nincl, y->incl, y->nincl)) return 0;
    char at[32];
    for (int i = 0; i < a->nsrc; i++) { const BkjSource *o = src_of(b, bkj_at(&a->src[i], at)); if (!o || o->empty != a->src[i].empty) return 0; }
    return 1;
}

int backup_settings_set(const char *json, char *err, size_t n) { return backup_settings_set_by(0, json, err, n); }
int backup_settings_set_by(int who, const char *json, char *err, size_t n) {
    if (n) err[0] = 0;
    if (!started) { lerr_set(err, n, "backup.notRunning", NULL); return -1; }
    size_t len = strlen(json);
    if (len > BKJ_TEXT) { lerr_set(err, n, "backup.configTooLarge", NULL); return -1; }
    BkjSet s, v;
    char e[256] = "";
    int r = bkj_parse(json, len, 1, &s, e, sizeof e);
    if (r) { lerr_set(err, n, "backup.badConfig", NULL); if (e[0]) snprintf(err, n, "%s", e); return -1; }
    const char *no = NULL;
    pthread_mutex_lock(&mu);
    if (settings >= SET_NEWER) no = "backup.saveFailed";        /* the file isn't ours to write */
    else if (s.rev != set.rev) no = "backup.changedMeanwhile";
    else if (with_pending(&v)) no = "backup.saveFailed";
    else {
        if (bkj_fill(&s, &v, e, sizeof e)) no = e[0] ? e : "backup.badConfig";
        else if (bkj_ids(&s, &v)) no = "backup.noSuchJob";
        pending_free(&v);
    }
    /* its own folder by its name is its own folder; and one can only be of one */
    char own[256];
    for (int i = 0; !no && i < s.njobs; i++) for (int k = 0; k < s.j[i].ndests; k++) {
        BkjDest *c = &s.j[i].d[k];
        BkjDest plain = *c;
        plain.folder[0] = 0;
        if (c->folder[0] && !c->only && !only_there(&set, c->path, c->folder) && !folder_of(&s.j[i], &plain, own, sizeof own) && !strcmp(own, c->folder)) c->folder[0] = 0;
    }
    for (int i = 0; !no && i < s.njobs; i++) for (int k = 0; k < s.j[i].ndests && !no; k++) {
        const BkjDest *c = &s.j[i].d[k];
        const Dest *d = dest_of(s.j[i].id, c->id);
        if (folder_of(&s.j[i], c, own, sizeof own)) continue;
        if (!c->only && !(d && same_place(d, c)) && only_there(&set, c->path, own)) { if (c->folder[0]) no = "backup.restoreOnly"; }    /* (its own: it gets another, dest_taken) */
        else if (c->only ? writes_there(&s, c->path, own, c->id) : folder_taken(&s, c->path, own, c->id)) no = "backup.folderInUse";
    }
    /* all that can be refused is asked before anything changes */
    int fresh = 0;
    for (int i = 0; !no && i < s.njobs; i++) {
        BkjJob *j = &s.j[i];
        const BkjJob *o = job_of(j->id);
        int swaps = 0;
        for (int k = 0; k < j->nsrc && !no; k++) {
            const BkjSource *q = &j->src[k];
            char b[32];
            const char *at = bkj_at(q, b);
            const BkjSource *had = src_of(o, at);
            const Pend *p = had ? NULL : pend_source(j->id, at);
            fresh += !had && !p;
            /* a folder of another disk, and that it is right for it to be empty, are only the person's to say, here (AGENTS.md) */
            if (who && !q->rel && ((!had && !p) || q->empty > (had ? had->empty : p && p->place && p->place->empty))) no = who == 1 ? "backup.keys.afar" : "hands.refused";
        }
        for (int k = 0; k < j->ndests && !no; k++) {
            const BkjDest *c = &j->d[k];
            for (int m = 0; m < k; m++) if (bkj_same(&j->d[m], c)) no = "backup.destTwice";
            const Dest *d = dest_of(j->id, c->id);
            const Pend *p = pend_of(j->id, c->id);
            int new = !(d && same_place(d, c)) && !(p && pend_place(p, c));
            fresh += new;
            swaps += new && d;
            if (!new && !c->only && c->interval && (d ? d->cf : &p->d)->only) no = "backup.restoreOnly";      /* it stays so, below */
            if (new && c->keys[0] && !bko_is(c->keys) && !(c->only && bko_is_open(c->keys))) no = "backup.openFirst";      /* open is enough to restore; to make backups it has to be this computer's too */
            /* what a refused source can leave (marks_left), and only that goes back as it came: it copies nothing */
            const BkjDest *had = d ? d->cf : p ? &p->d : NULL;
            if (c->incl && !c->nincl && !(had && (had->edit ? had->want && !had->nwant : had->incl && !had->nincl))) no = "backup.badConfig";
        }
        if (j->ndests + swaps > BKJ_DESTS) no = "backup.tooManyJobs";        /* the one it takes the place of stays until it is taken */
    }
    if (!no && fresh && nlooks >= LOOKS_MAX) no = "backup.busy";
    if (no) { pthread_mutex_unlock(&mu); bkj_free(&s); lerr_set(err, n, no, NULL); return -1; }

    choices_clear();
    Pend *was = pends;                          /* being checked since before: kept if they are asked for again */
    pends = NULL;
#define KEEP(cond) ({ Pend *k_ = NULL; for (Pend **q_ = &was; *q_; q_ = &(*q_)->next) { Pend *p = *q_; if (cond) { k_ = p; *q_ = p->next; break; } } \
        if (k_) { Pend **e_ = &pends; while (*e_) e_ = &(*e_)->next; *e_ = k_; k_->next = NULL; } k_; })
    int lost = 0;                               /* no memory: not taken, and said */
    for (int i = 0; i < s.njobs; i++) {
        BkjJob *j = &s.j[i];
        BkjJob *o = job_of(j->id);
        for (int k = 0; k < j->nsrc;) {
            char b[32];
            const char *rel = bkj_at(&j->src[k], b);
            const BkjSource *had = src_of(o, rel);
            if (had) {
                if (had->st == BKJ_SRC_NEW) j->src[k].st = BKJ_SRC_NEW;
                k++;
                continue;
            }
            Pend *p = KEEP(p->source && !strcmp(p->job, j->id) && !strcmp(p->rel, rel));
            if (!p) {
                BkpPlace *w = j->src[k].rel ? NULL : calloc(1, sizeof *w);
                if ((j->src[k].rel || w) && (p = pend_new(j->id))) {
                    p->source = 1;
                    snprintf(p->rel, sizeof p->rel, "%s", rel);
                    if ((p->place = w)) { w->n = j->src[k].n; snprintf(w->path, sizeof w->path, "%s", j->src[k].path); }
                } else free(w);
            }
            if (p && p->place) p->place->empty = j->src[k].empty;
            lost |= !p;
            src_remove(j, k);
        }
        /* while one is being checked, what the edit takes out is still in the job (settle) */
        int edit = src_being(j);
        for (int k = 0; o && k < o->nsrc && edit; k++) {
            char b[32];
            if (o->src[k].st == BKJ_SRC_NEW || src_has(j, bkj_at(&o->src[k], b))) continue;
            lost |= src_add(j, &o->src[k], BKJ_SRC_LEAVING) != 0;
        }
        for (int k = 0; k < j->nsrc && !edit; k++) j->src[k].st = BKJ_SRC;
        for (int k = 0, at = 0; k < j->ndests; at++) {
            BkjDest *c = &j->d[k];
            Dest *d = dest_of(j->id, c->id);
            if (d && same_place(d, c)) {
                c->encrypt |= is_enc(d);
                c->sealed = d->cf->sealed;
                c->only |= d->cf->only;         /* the person can take it out of the list, and never write there */
                memcpy(c->from, d->cf->from, sizeof c->from);
                enc_asked(d, c);
                d->pos = at;
                lost |= edit && edit_begin(j, c, d->cf);
                k++;
                continue;
            }
            Pend *p = KEEP(!p->source && !strcmp(p->job, j->id) && !strcmp(p->d.id, c->id) && pend_place(p, c));
            if (p) {
                marks_free(&p->d);
                if (p->legacy) { p->legacy = 0; choice_lost(); }        /* now it is these settings' */
            } else if ((p = pend_new(j->id))) {
                snprintf(p->sent, sizeof p->sent, "%s", c->path);
                p->inside = who != 0;
                memcpy(p->folder, c->folder, sizeof p->folder);
                if (d) snprintf(p->instead, sizeof p->instead, "%s", d->id);
                if (d || dest_of(NULL, c->id)) new_id(c->id);
            }
            if (p) {
                c->only |= p->d.only;
                p->d = *c;
                p->pos = at;
                c->incl = NULL;
                c->nincl = 0;
                const Dest *in = p->instead[0] ? dest_of(j->id, p->instead) : NULL;
                lost |= edit && edit_begin(j, &p->d, in ? in->cf : NULL);
            } else lost = 1;
            if (d) {                            /* the one it is instead of: as it was, until then */
                marks_free(c);
                *c = *d->cf;
                d->cf->incl = d->cf->want = NULL;           /* (it goes with the settings there were) */
                d->cf->nincl = d->cf->nwant = 0;
                if (!edit && c->edit) edit_end(j, c, 0);
                else if (edit && !c->edit) lost |= edit_begin(j, c, c);
                k++;
            } else dest_conf_remove(j, k);
        }
    }
#undef KEEP
    /* what isn't in them is forgotten */
    for (Pend *p = was, *q; p; p = q) {
        q = p->next;
        if (p->legacy) choice_lost();
        if (p->st == P_CHECKING) p->gone = 1; else pend_free(p);
    }
    for (int i = ndests; i-- > 0;) {
        Dest *d = dests[i];
        const BkjJob *j = NULL;
        const BkjDest *c = NULL;
        for (int a = 0; a < s.njobs && !c; a++) for (int k = 0; k < s.j[a].ndests; k++)
            if (!strcmp(s.j[a].id, d->job) && !strcmp(s.j[a].d[k].id, d->id)) { j = &s.j[a]; c = &j->d[k]; break; }
        if (!c) { dest_drop(d); continue; }
        /* what it copies has changed: it stops, and goes on with the new settings */
        if (!same_content(j, c, d->cj, d->cf)) d->nosource = 0;
        if (has_places(d->cj)) d->forget = keyed(d);
        if (working == d && work == W_BACKUP && !d->cancel && (c->only || !same_content(j, c, d->cj, d->cf))) d->cancel = d->aside = 1;
    }
    s.rev = set.rev + 1;
    s.version = BKJ_VERSION;
    v = set;
    set = s;
    dests_order();
    for (int i = set.njobs; i-- > 0;) settle(&set.j[i], lost);        /* those whose sources couldn't be asked about, too */
    for (int i = 0; i < LS_SLOTS; i++) if (lss[i].st == LS_READY) lss[i].at = 0;        /* where the folders of other disks can go back to is of the settings */
    if (settings == SET_DAMAGED) settings = SET_OK;             /* the person has saved: what there was is behind */
    batt_until = 0;
    reads++;
    threads_go();
    wake();
    emit();
    pthread_mutex_unlock(&mu);
    bkj_free(&v);
    if (save_config() || lost) { lerr_set(err, n, "backup.saveFailed", NULL); return -1; }
    return 0;
}

/* Which ones an `at` is about (with mu held; NULL: as each function says). An id that isn't there is an error, never the first one. */
typedef struct { Dest *d[DESTS_MAX]; int n, waits; const char *job; const Pend *p; } Which;       /* waits: being checked yet; p: that one */
static int which(const BkAt *at, int many, Which *w, char *err, size_t n) {
    memset(w, 0, sizeof *w);
    if (n) err[0] = 0;
    if (!at) {
        if (many) { memcpy(w->d, dests, sizeof w->d); w->n = ndests; return 0; }
        w->job = BKJ_FIRST;
        if (choice.pending) { w->waits = 1; return 0; }
        if ((w->d[0] = first())) w->n = 1;
        return 0;
    }
    if (at->all && many && !at->job && !at->dest) { memcpy(w->d, dests, sizeof w->d); w->n = ndests; return 0; }
    const BkjJob *j = at->all || !at->job ? NULL : job_of(at->job);
    if (j && at->dest) {
        w->job = j->id;
        if ((w->d[0] = dest_of(j->id, at->dest))) w->n = 1;
        else if ((w->p = pend_of(j->id, at->dest))) w->waits = 1;
        if (w->n || w->waits) return 0;
        j = NULL;
    }
    if (!j) { lerr_set(err, n, "backup.noSuchJob", NULL); return -1; }
    w->job = j->id;
    for (int i = 0; i < ndests && (many || !w->n); i++) if (!strcmp(dests[i]->job, j->id)) w->d[w->n++] = dests[i];
    for (const Pend *p = pends; p && !w->n && !w->waits; p = p->next) if (!p->source && p->st <= P_CHECKING && !strcmp(p->job, j->id)) w->waits = 1;
    return 0;
}

static long look_for(Which *w) {
    Dest *d = w->n && !w->waits ? w->d[0] : NULL;
    if (!d) return 0;
    d->screen = now_s();
    return d->look_tell = look(d);
}

long backup_look(void) { return backup_look_at(NULL, NULL, 0); }
long backup_look_at(const BkAt *at, char *err, size_t n) {
    Which w;
    pthread_mutex_lock(&mu);
    long l = !which(at, 0, &w, err, n) && started ? look_for(&w) : 0;
    pthread_mutex_unlock(&mu);
    return l;
}

int backup_looked(long look_no) { return backup_looked_at(NULL, look_no); }
int backup_looked_at(const BkAt *at, long look_no) {
    Which w;
    pthread_mutex_lock(&mu);
    int r = which(at, 0, &w, NULL, 0) || !started || (!w.waits && (!w.n || (w.d[0]->disk.known == 2 && w.d[0]->disk.seq >= look_no)));
    pthread_mutex_unlock(&mu);
    return r;
}

/* the person asks for one now (with mu held) */
static void ask(Dest *d) {
    if (!d->asked) d->asked = ++ask_no;
    d->pause = 0;
    if (d->state == S_NODEST) d->state = S_IDLE;
    d->last_try = d->stopped = d->nosource = 0;         /* (whatever is told from now on is of this one) */
    d->failed = 0;
    if (!d->run_look) { d->run_look = look(d); d->quiet = now_s() + LOOK_QUIET; d->slow = 0; }
}

int backup_run_now(char *err, size_t n) { return backup_run_now_at(NULL, err, n); }
int backup_run_now_at(const BkAt *at, char *err, size_t n) {
    if (!started) { lerr_set(err, n, "backup.notRunning", NULL); return -1; }
    Which w;
    pthread_mutex_lock(&mu);
    int r = which(at, at != NULL, &w, err, n), going = 0, asked = 0;
    const char *others = NULL;
    if (!r) {
        /* the ones that aren't taken yet: as soon as they are */
        if (!at && choice.pending) { choice.run = 1; asked = 1; }
        for (Pend *p = pends; p; p = p->next)
            if (!p->source && p->st <= P_CHECKING && (at ? at->all || (w.p ? p == w.p : !at->dest && !strcmp(p->job, w.job)) : p->legacy)) p->run = asked = 1;
        for (int i = 0; i < w.n; i++) {
            Dest *d = w.d[i];
            if (restores(d)) { others = restores_why(d); continue; }
            if (working == d && work != W_DELETE && !d->cancel) {
                if (d->state == S_PAUSED && d->pause) { d->pause = 0; asked = 1; } else going = 1;
                continue;
            }
            ask(d);
            asked = 1;
        }
        if (!asked) { lerr_set(err, n, going ? "backup.alreadyRunning" : others ? others : "backup.noDestination", NULL); r = -1; }
        else { batt_until = 0; wake(); emit(); }
    }
    pthread_mutex_unlock(&mu);
    return r;
}

static void pause_one(Dest *d, int on) { d->pause = on != 0; }
void backup_pause(int on) {
    if (!started) return;
    pthread_mutex_lock(&mu);
    if (first()) pause_one(first(), on);
    wake();
    emit();
    pthread_mutex_unlock(&mu);
}
int backup_pause_at(const BkAt *at, int on, char *err, size_t n) {
    if (!started) { lerr_set(err, n, "backup.notRunning", NULL); return -1; }
    Which w;
    pthread_mutex_lock(&mu);
    int r = which(at, 1, &w, err, n);
    for (int i = 0; !r && i < w.n; i++) pause_one(w.d[i], on);
    if (!r) { wake(); emit(); }
    pthread_mutex_unlock(&mu);
    return r;
}

/* Stop (with mu held): what it does, and what it was going to do. One that was due isn't due again at once */
static void cancel_one(Dest *d) {
    time_t now = time(NULL);
    int going = working == d;
    if (going) { d->cancel = 1; d->aside = 0; }
    if (rjob.pending && rjob.d == d) rjob.stop = 1;
    if ((going && work == W_BACKUP) || d->asked || (d->next && d->next <= now)) d->stopped = now;
    d->pause = 0;
    d->asked = 0;
}
void backup_cancel(void) {
    if (!started) return;
    pthread_mutex_lock(&mu);
    if (first()) cancel_one(first());
    if (working && working != first()) cancel_one(working);         /* what is going on, whose ever it is */
    choice.run = 0;
    for (Pend *p = pends; p; p = p->next) if (p->legacy) p->run = 0;
    wake();
    emit();
    pthread_mutex_unlock(&mu);
}
int backup_cancel_at(const BkAt *at, char *err, size_t n) {
    if (!started) { lerr_set(err, n, "backup.notRunning", NULL); return -1; }
    Which w;
    pthread_mutex_lock(&mu);
    int r = which(at, 1, &w, err, n), all = !at || at->all;
    for (int i = 0; !r && i < w.n; i++) cancel_one(w.d[i]);
    if (!r && all) {
        choice.run = 0;
        if (working) { working->cancel = 1; working->aside = 0; }       /* also of one that was removed meanwhile */
        if (rjob.pending) rjob.stop = 1;
    }
    for (Pend *p = pends; !r && p; p = p->next) if (all || (w.p ? p == w.p : !at->dest && !strcmp(p->job, w.job))) p->run = 0;
    if (!r) { wake(); emit(); }
    pthread_mutex_unlock(&mu);
    return r;
}

/* the backups the last look found; NULL while it isn't known yet (the event says when: status().reads) */
char *backup_list_json(void) { return backup_list_json_at(NULL, NULL, 0); }
char *backup_list_json_at(const BkAt *at, char *err, size_t n) {
    if (n) err[0] = 0;
    if (!started) { if (at) lerr_set(err, n, "backup.notRunning", NULL); return NULL; }
    Which w;
    Text t = { 0 };
    pthread_mutex_lock(&mu);
    int r = which(at, 0, &w, err, n);
    Dest *d = !r && w.n ? w.d[0] : NULL;
    if (d) { d->screen = now_s(); look_if_old(d, LOOK_OLD); }
    if (r || w.waits || (d && d->disk.known < 2)) { pthread_mutex_unlock(&mu); return NULL; }
    add(&t, "[");
    for (int i = 0; d && i < d->disk.n; i++) add(&t, "%s{\"id\":\"%s\",\"time\":%lld}", i ? "," : "", d->disk.ids[i], (long long)bk_id_time(d->disk.ids[i]));
    add(&t, "]");
    pthread_mutex_unlock(&mu);
    return text_end(&t);
}

int backup_snapshot_path(const char *id, char *out, size_t n) { return backup_snapshot_path_at(NULL, id, out, n, NULL, 0); }
int backup_snapshot_path_at(const BkAt *at, const char *id, char *out, size_t n, char *err, size_t en) {
    if (en) err[0] = 0;
    if (!started) return -1;
    Which w;
    pthread_mutex_lock(&mu);
    int r = which(at, 0, &w, err, en);
    const Dest *d = !r && !w.waits && w.n ? w.d[0] : NULL;
    r = d && bk_id_valid(id) && listed(d, id) && d->disk.real[0] ? pathf(out, n, "%s/%s", d->disk.real, id) : -1;      /* bk_list takes no links */
    pthread_mutex_unlock(&mu);
    return r;
}

typedef struct { char *name; int dir, link; double size, mtime; } Ent;
typedef struct { Ent *v; size_t n, cap; const char *rel; } Ents;
static int ent_add(Ents *l, const char *name, const struct stat *st, double size) {
    if (l->n == l->cap) { size_t nc = l->cap ? l->cap * 2 : 128; Ent *nv = realloc(l->v, nc * sizeof *nv); if (!nv) return -1; l->v = nv; l->cap = nc; }
    l->v[l->n] = (Ent){ strdup(name), S_ISDIR(st->st_mode), S_ISLNK(st->st_mode), size, (double)st->st_mtim.tv_sec };
    if (l->v[l->n].name) l->n++;
    return l->n >= 20000;
}
static int ent_cmp(const void *a, const void *b) {
    const Ent *x = a, *y = b;
    if (x->dir != y->dir) return y->dir - x->dir;
    return strcmp(x->name, y->name);
}

static char *ents_json(Ents *l, char *err, size_t en) {
    Ent *v = l->v;
    size_t n = l->n;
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

/* the folder that what was on other disks is in is LordOS's own, and isn't listed */
static int own_name(const char *rel, const char *name) { return !rel[0] && !strcmp(name, BK_PLACES_DIR); }
/* the same of one that opens with a key set, while it is open */
static int ent_under(void *ud, const char *name, const struct stat *st) { return !own_name(((Ents *)ud)->rel, name) && ent_add(ud, name, st, (double)st->st_size) != 0; }
/* what is at the top of a backup, l, and the folders of other disks after it: more, bku_entries's (freed) */
static char *with_places(char *l, char *more, char *err, size_t en) {
    size_t a = l ? strlen(l) : 0, b = more ? strlen(more) : 0;
    char *s = l && more && a > 1 ? realloc(l, a + b + 2) : NULL;
    if (s) { int none = a == 2; memcpy(s + a - 1, more + (none && b), b - (none && b)); snprintf(s + a - 1 + b - (none && b), 2, "]"); }
    else { free(l); if (l) lerr_set(err, en, "backup.readFailed", NULL); }
    free(more);
    return s;
}
typedef struct { BkView *view; const char *at, *id; int enc; } Seen;
static int seen(void *ud, const char *rel, struct stat *st) {
    const Seen *w = ud;
    char p[PATH_MAX];
    if (w->view) return bst_stat(w->view, rel, st);
    if (pathf(p, sizeof p, "%s/%s/%s", w->at, w->id, rel) || lstat(p, st)) return -1;
    uint64_t size;
    if (w->enc && S_ISREG(st->st_mode)) st->st_size = bkc_plain_size((uint64_t)st->st_size, &size) ? 0 : (off_t)size;
    return 0;
}
static char *places_json(BkuTo *to, const char *at, const char *id, const uint8_t *key, int enc, BkView *view) {
    BkSaid *said = malloc(BK_PLACES * sizeof *said);
    Seen w = { view, at, id, enc };
    int n = said ? bk_places_said(at, id, key, view, said, BK_PLACES) : 0;
    bku_to_open(to, NULL, NULL, 0, NULL, NULL);
    char *s = said ? bku_entries(to, said, n, seen, &w) : NULL;
    free(said);
    return s;
}
static char *ls_sealed(const Dest *d, const char *id, const char *rel, BkuTo *to, char *err, size_t en) {
    char at[BK_AT], no[256] = "";
    Ents l = { .rel = rel };
    struct stat st;
    BkoUse *u = bko_use(d->keys, d->folder, NULL, BKO_OPENED);
    if (!u) { lerr_set(err, en, "backup.openFirst", NULL); return NULL; }
    int fd = machine_open(d, 0, at), r = 0;
    BkView *v = fd >= 0 ? bst_view(fd, &u->k, id, no, sizeof no) : NULL;
    if (!v) lerr_set(err, en, "backup.noSuchBackup", NULL);
    else if (bst_stat(v, rel, &st) || !S_ISDIR(st.st_mode)) lerr_set(err, en, errno == ENOENT ? "backup.badPath" : "backup.readFailed", NULL);
    else if ((r = bst_under(v, rel, ent_under, &l)) < 0) lerr_set(err, en, "backup.readFailed", NULL);
    else r = 1;
    if (*u->stop) { lerr_set(err, en, "backup.openFirst", NULL); r = 0; }
    char *j = r > 0 ? ents_json(&l, err, en) : NULL;
    if (r <= 0) { for (size_t i = 0; i < l.n; i++) free(l.v[i].name); free(l.v); }
    if (j && to) j = with_places(j, places_json(to, at, id, NULL, 1, v), err, en);
    bst_view_free(v);
    if (fd >= 0) close(fd);
    bko_done(u);
    return j;
}

/* a folder of a backup, read from the disk (ls_main's thread) */
static char *ls_read(const char *machine, const char *id, const char *rel, int enc, char *err, size_t en) {
    char p0[PATH_MAX], snap[PATH_MAX], dir[PATH_MAX], real[PATH_MAX];
    struct stat sst;
    if (!machine[0] || pathf(p0, sizeof p0, "%s/%s", machine, id) || lstat(p0, &sst) || !S_ISDIR(sst.st_mode) || !realpath(p0, snap)) { lerr_set(err, en, "backup.noSuchBackup", NULL); return NULL; }
    if (pathf(dir, sizeof dir, "%s%s%s", snap, rel[0] ? "/" : "", rel)) { lerr_set(err, en, "backup.badPath", NULL); return NULL; }
    size_t sl = strlen(snap);
    if (!realpath(dir, real) || strncmp(real, snap, sl) || (real[sl] && real[sl] != '/')) { lerr_set(err, en, "backup.badPath", NULL); return NULL; }
    DIR *d = opendir(real);
    if (!d) { lerr_set(err, en, "backup.readFailed", NULL); return NULL; }
    Ents l = { 0 };
    struct dirent *e;
    while (l.n < 20000 && (e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || own_name(rel, e->d_name)) continue;
        char p[PATH_MAX];
        struct stat st;
        if ((size_t)snprintf(p, sizeof p, "%s/%s", real, e->d_name) >= sizeof p || lstat(p, &st)) continue;
        uint64_t size = (uint64_t)st.st_size;
        if (enc && S_ISREG(st.st_mode) && bkc_plain_size((uint64_t)st.st_size, &size)) size = 0;
        if (ent_add(&l, e->d_name, &st, (double)size) < 0) break;
    }
    closedir(d);
    return ents_json(&l, err, en);
}

static void *ls_main(void *arg) {
    struct Ls *l = arg;                     /* nobody else writes a slot being read */
    quiet_thread();
    char err[160] = "", at[BK_AT], *j;
    if (keyed(l->d)) j = ls_sealed(l->d, l->id, l->rel, l->to, err, sizeof err);
    else {
        uint8_t key[BKC_KEY];
        pthread_mutex_lock(&mu);
        int have = l->to && l->enc && l->d->have_key;           /* only for what it says of the folders of other disks */
        if (have) memcpy(key, l->d->sec->key, sizeof key);
        pthread_mutex_unlock(&mu);
        int fd = machine_open(l->d, 0, at);
        j = fd >= 0 ? ls_read(at, l->id, l->rel, l->enc, err, sizeof err) : NULL;
        if (fd < 0) lerr_set(err, sizeof err, "backup.noSuchBackup", NULL);
        else if (j && l->to) j = with_places(j, places_json(l->to, at, l->id, have ? key : NULL, l->enc, NULL), err, sizeof err);
        if (fd >= 0) close(fd);
        bkc_wipe(key, sizeof key);
    }
    bku_to_free(l->to);
    l->to = NULL;
    pthread_mutex_lock(&mu);
    if (keyed(l->d) && !bko_is_open(l->d->keys) && j) { bkc_wipe(j, strlen(j)); free(j); j = NULL; snprintf(err, sizeof err, "backup.openFirst"); }     /* locked meanwhile */
    let_go(l->d);
    l->d = NULL;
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
char *backup_ls_json(const char *id, const char *rel, char *err, size_t en) { return backup_ls_json_at(NULL, id, rel, err, en); }
char *backup_ls_json_at(const BkAt *at, const char *id, const char *rel, char *err, size_t en) {
    if (en) err[0] = 0;
    Which w;
    if (!bk_rel_valid(rel)) { lerr_set(err, en, "backup.badPath", NULL); return NULL; }
    if (!started || !bk_id_valid(id)) { lerr_set(err, en, "backup.noSuchBackup", NULL); return NULL; }
    char *out = NULL;
    double t = now_s();
    struct Ls *l = NULL;
    pthread_mutex_lock(&mu);
    if (which(at, 0, &w, err, en) || w.waits) goto done;
    Dest *d = w.n ? w.d[0] : NULL;
    if (d) d->screen = t;
    if (d && d->disk.known < 2) goto done;
    if (!d || !listed(d, id)) { lerr_set(err, en, "backup.noSuchBackup", NULL); goto done; }
    if (keyed(d) && !bko_is_open(d->keys)) { lerr_set(err, en, "backup.openFirst", NULL); goto done; }
    for (int i = 0; i < LS_SLOTS; i++) {
        struct Ls *x = &lss[i];
        if (x->st != LS_FREE && x->no == d->no && !strcmp(x->id, id) && !strcmp(x->rel, rel) && (x->st == LS_READING || t - x->at < LS_KEEP)) {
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
    l->no = d->no;
    l->enc = d->enc;
    snprintf(l->id, sizeof l->id, "%s", id);
    snprintf(l->keys, sizeof l->keys, "%s", d->keys);
    l->rel = strdup(rel);
    /* at the top, also the folders of other disks: what the backup says, and whether they can go back where they were */
    l->to = rel[0] ? NULL : bku_to_take(d->cj, (const char *const[]){ "" }, 1);
    if (l->rel && (l->to || rel[0])) l->st = LS_READING;
    if (l->st == LS_READING) l->d = hold(d);
    if (l->st == LS_READING && detached(ls_main, l)) { l->st = LS_FREE; let_go(l->d); l->d = NULL; }
    if (l->st == LS_FREE) { bku_to_free(l->to); l->to = NULL; }
    if (l->st == LS_FREE) lerr_set(err, en, "backup.readFailed", NULL);
done:
    pthread_mutex_unlock(&mu);
    return out;
}

/* own: backup_restore_list's, which refuses while that same destination copies. The rest makes whoever copies step aside */
static int restore_queue(const BkAt *at, int own, const char *id, const char *const *rels, int nrels, int replace, const char *suffix, const char *to,
                        const char *into, char *err, size_t n) {
    int places = into != NULL;
    if (into && into[0]) {
        if (to && to[0]) { lerr_set(err, n, "backup.destNotAllowed", NULL); return -1; }
        to = into;
    } else into = NULL;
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
    Which w;
    int r = which(at, 0, &w, err, n);
    Dest *d = !r && w.n ? w.d[0] : NULL;
    if (r) { }
    else if (work == W_RESTORE || rjob.pending || w.waits || (d && (d->del[0] || (working == d && (work == W_DELETE || (own && d->state == S_RUNNING)))))) { lerr_set(err, n, "backup.busy", NULL); r = -1; }
    else if (d && keyed(d) && !bko_is_open(d->keys)) { lerr_set(err, n, "backup.openFirst", NULL); r = -1; }
    else {
        for (int i = 0; i < rjob.nrels; i++) free(rjob.rels[i]);
        snprintf(rjob.id, sizeof rjob.id, "%s", id);
        memcpy(rjob.rels, copy, sizeof rjob.rels);
        rjob.nrels = nrels;
        snprintf(rjob.suffix, sizeof rjob.suffix, "%s", suffix);
        snprintf(rjob.to, sizeof rjob.to, "%s", to ? to : "");
        rjob.replace = replace;
        rjob.places = places;
        rjob.into = into != NULL;
        rjob.d = d ? hold(d) : NULL;
        rjob.stop = 0;
        rjob.pending = 1;
        rres.done = 0;
        if (work == W_BACKUP && !working->cancel) working->cancel = working->aside = 1;
        wake();
    }
    pthread_mutex_unlock(&mu);
    if (r) for (int i = 0; i < nrels; i++) free(copy[i]);
    return r;
}

int backup_restore_list(const char *id, const char *const *rels, int nrels, int replace, const char *suffix, const char *to,
                        char *err, size_t n) {
    return restore_queue(NULL, 1, id, rels, nrels, replace, suffix, to, NULL, err, n);
}
int backup_restore_list_at(const BkAt *at, const char *id, const char *const *rels, int nrels, int replace, const char *suffix,
                           const char *to, char *err, size_t n) {
    return restore_queue(at, 0, id, rels, nrels, replace, suffix, to, NULL, err, n);
}
int backup_restore_places_at(const BkAt *at, const char *id, const char *const *rels, int nrels, int replace, const char *suffix,
                             const char *to, const char *into, char *err, size_t n) {
    return restore_queue(at, 0, id, rels, nrels, replace, suffix, to, into ? into : "", err, n);
}

int backup_restore(const char *id, const char *rel, int replace, const char *suffix, const char *to, char *err, size_t n) {
    const char *one[1] = { rel };
    return backup_restore_list(id, one, 1, replace, suffix, to, err, n);
}

int backup_delete(const char *id, char *err, size_t n) { return backup_delete_at(NULL, id, err, n); }
int backup_delete_at(const BkAt *at, const char *id, char *err, size_t n) {
    if (!started) { lerr_set(err, n, "backup.notRunning", NULL); return -1; }
    if (!bk_id_valid(id)) { lerr_set(err, n, "backup.badId", NULL); return -1; }
    Which w;
    pthread_mutex_lock(&mu);
    int r = which(at, 0, &w, err, n);
    Dest *d = !r && w.n ? w.d[0] : NULL;
    if (r) { }
    else if (w.waits || (d && (working == d || d->del[0] || opening(d) || (rjob.pending && rjob.d == d) || (d->state != S_IDLE && d->state != S_NODEST)))) { lerr_set(err, n, "backup.busy", NULL); r = -1; }
    else if (d && restores(d)) { lerr_set(err, n, restores_why(d), NULL); r = -1; }
    else if (d) { snprintf(d->del, sizeof d->del, "%s", id); wake(); }
    pthread_mutex_unlock(&mu);
    return r;
}

int backup_unlock(const char *pass, int create, char *err, size_t n) { return backup_unlock_at(NULL, pass, create, err, n); }
int backup_unlock_at(const BkAt *at, const char *pass, int create, char *err, size_t n) {
    if (!started) { lerr_set(err, n, "backup.notRunning", NULL); return -1; }
    size_t len = strlen(pass);
    if (len < (create ? 8u : 1u) || len >= sizeof secrets[0].pass) { lerr_set(err, n, create ? "backup.passphraseShort" : "backup.badPassphrase", NULL); return -1; }
    Which w;
    pthread_mutex_lock(&mu);
    int all = at && at->all && !create, r = which(at, all, &w, err, n), busy = w.waits, asked = 0;
    for (int i = 0; !r && i < w.n; i++) {
        Dest *d = w.d[i];
        if (all && !(is_locked(d) && d->disk.known == 2 && d->disk.avail)) continue;
        if (keyed(d)) { lerr_set(err, n, "backup.notEncrypted", NULL); r = -1; break; }        /* it has no passphrase of its own (backup_keys_ask) */
        if (create && d->cf->only) { lerr_set(err, n, "backup.restoreOnly", NULL); r = -1; break; }
        /* the key of what is copying isn't changed. (One in the clear that stops because encryption was asked for: it is set up next) */
        int stops = working == d && work == W_BACKUP && d->cancel && create && !is_enc(d);
        if ((working == d && !stops) || opening(d)) { busy = 1; continue; }
        snprintf(d->sec->pass, sizeof d->sec->pass, "%s", pass);
        d->open.create = create != 0;
        d->open.want = 1;
        memset(&d->ures, 0, sizeof d->ures);
        d->ures.asked = asked = 1;
    }
    if (!r && !asked && !err[0]) { lerr_set(err, n, busy ? "backup.busy" : all && w.n ? "backup.notEncrypted" : "backup.noDestination", NULL); r = -1; }
    if (!r) { threads_go(); wake(); emit(); }
    pthread_mutex_unlock(&mu);
    return r;
}

void backup_lock(void) {
    if (!started) return;
    pthread_mutex_lock(&mu);
    int sets = first() && keyed(first());
    if (first()) lock_one(first());
    wake();                                 /* a backup about to start asks again */
    emit();
    pthread_mutex_unlock(&mu);
    if (sets) bko_lock();
}
int backup_lock_at(const BkAt *at, char *err, size_t n) {
    if (!started) { lerr_set(err, n, "backup.notRunning", NULL); return -1; }
    Which w;
    pthread_mutex_lock(&mu);
    int r = which(at, 1, &w, err, n), sets = !at || at->all;
    for (int i = 0; !r && i < w.n; i++) { lock_one(w.d[i]); sets |= keyed(w.d[i]); }
    if (!r) { wake(); emit(); }
    pthread_mutex_unlock(&mu);
    if (!r && sets) bko_lock();
    return r;
}

/* ---- how encrypted backups open (bkopen.h, docs/BACKUP-KEYS.md) ---- */

/* Something of a key set changed, or of a question about one (bkopen.c's threads, with nothing held). A set that was closed takes what was read with it */
static void keys_news(void) {
    pthread_mutex_lock(&mu);
    for (int i = 0; i < ndests; i++) {
        Dest *d = dests[i];
        if (!keyed(d) || !keys_now(d)) continue;
        look(d);                            /* its list, and the set onto its disk when it is another one now */
        reads++;
        wake();
    }
    if (working && keyed(working) && work == W_RESTORE && !bko_is_open(working->keys)) { working->cancel = 1; working->aside = 0; }
    for (int i = 0; i < LS_SLOTS; i++) {
        struct Ls *l = &lss[i];
        if (l->st != LS_READY || !l->keys[0] || bko_is_open(l->keys)) continue;
        if (l->json) bkc_wipe(l->json, strlen(l->json));
        free(l->json);
        free(l->rel);
        memset(l, 0, sizeof *l);
    }
    emit();
    pthread_mutex_unlock(&mu);
}

void backup_away(void) { if (started) bko_lock(); }

/* the disks named, one after the other: a folder that isn't the person's to read is as one without backups */
static void *rescue_main(void *arg) {
    (void)arg;
    quiet_thread();
    pthread_mutex_lock(&mu);
    do {
        char *paths[LOOK_PATHS];
        int n = rescue.n;
        memcpy(paths, rescue.paths, sizeof paths);
        memset(rescue.paths, 0, sizeof rescue.paths);
        rescue.n = rescue.again = 0;
        pthread_mutex_unlock(&mu);
        Text o = { 0 }, *t = &o;
        int told = 0;
        add(t, "[");
        BkjFound *f = malloc(BKJ_FOUND * sizeof *f);
        for (int i = 0; i < n; i++) {
            char real[PATH_MAX];
            int k = f && realpath(paths[i], real) && fsops_allowed(real) && !fsops_protected(real) && !fsops_cloud_path(real) ? bkj_found(real, f, BKJ_FOUND) : 0;
            for (int j = 0; j < k; j++) {
                add(t, "%s{\"path\":", told++ ? "," : "");
                quote(t, paths[i]);
                add(t, ",\"folder\":\"%s\",\"name\":", f[j].folder);
                quote(t, f[j].name);
                add(t, ",\"count\":%d,\"last\":%lld,\"encrypted\":%s", f[j].n, (long long)bk_id_time(f[j].last), tf(f[j].enc));
                if (f[j].set[0]) { add(t, ",\"keys\":"); add_ways(t, &f[j]); }
                add(t, "}");
            }
            free(paths[i]);
        }
        add(t, "]");
        free(f);
        pthread_mutex_lock(&mu);
        if (!rescue.again) { free(rescue.json); rescue.json = text_end(t); } else free(o.s);
    } while (rescue.again);
    rescue.busy = 0;
    thread_ends();
    emit();
    pthread_mutex_unlock(&mu);
    return NULL;
}
int backup_keys_look(const char *const *paths, int n, char *err, size_t en) {
    if (!started) { lerr_set(err, en, "backup.notRunning", NULL); return -1; }
    int bad = n < 0 || n > LOOK_PATHS, r = 0;
    for (int i = 0; i < n && !bad; i++) bad = paths[i][0] != '/' || strlen(paths[i]) >= PATH_MAX || !bk_rel_valid(paths[i] + 1);
    if (bad) { lerr_set(err, en, "backup.badPath", NULL); return -1; }
    pthread_mutex_lock(&mu);
    for (int i = 0; i < LOOK_PATHS; i++) { free(rescue.paths[i]); rescue.paths[i] = NULL; }
    rescue.n = 0;
    for (int i = 0; i < n; i++) if ((rescue.paths[rescue.n] = strdup(paths[i]))) rescue.n++;
    if (rescue.busy) rescue.again = 1;
    else {
        free(rescue.json);                  /* what another look said isn't these disks' answer */
        rescue.json = NULL;
        if (nlooks >= LOOKS_MAX || detached(rescue_main, NULL)) { lerr_set(err, en, "backup.busy", NULL); r = -1; }
        else { rescue.busy = 1; nlooks++; }
    }
    emit();
    pthread_mutex_unlock(&mu);
    return r;
}

/* is that a folder which the last look found there? (with mu held) What is told is the disks' answer, and the page asks with it */
static int look_found(const char *path, const char *folder) {
    JDoc d;
    int hit = 0;
    if (!rescue.json || json_parse(rescue.json, strlen(rescue.json), &d, NULL, 0)) return 0;
    for (const JVal *o = d.root && d.root->type == J_ARR ? d.root->kid : NULL; o && !hit; o = o->next) {
        const char *p = json_str(o, "path"), *f = json_str(o, "folder");
        hit = p && f && !strcmp(p, path) && !strcmp(f, folder);
    }
    json_free(&d);
    return hit;
}

static int may_look(const char *path) {
    char real[PATH_MAX];
    return realpath(path, real) && fsops_allowed(real) && !fsops_protected(real) && !fsops_cloud_path(real);
}
/* bko_places: every folder with encrypted backups of the disks that are in, a destination's or not (from a question's thread, without mu) */
static int key_places(char (*out)[PATH_MAX], int max) {
    enum { ROOTS = 32 };
    char (*root)[PATH_MAX] = malloc(ROOTS * sizeof *root);
    int n = 0, k = 0;
    char of[ROOTS] = "";                    /* a destination on a disk that the system opens, looked at and found right (look_main) */
    if (!root) return 0;
    pthread_mutex_lock(&mu);
    for (int i = 0; i < ndests && n < ROOTS; i++) {
        const Dest *d = dests[i];
        int had = d->disk.known < 2 || !d->disk.avail;          /* (one that doesn't answer isn't waited for) */
        const char *p = d->uuid[0] ? d->disk.now : d->path;     /* (where its disk has it now) */
        had |= !p[0];
        for (int j = 0; j < n && !had; j++) had = !strcmp(root[j], p);
        if (!had) { of[n] = d->uuid[0] != 0; memcpy(root[n++], p, strlen(p) + 1); }
    }
    pthread_mutex_unlock(&mu);
    int own = n;
    n += bkj_disks(may_look, root + n, ROOTS - n);
    for (int i = 0; i < n; i++) if ((i < own && of[i]) || may_look(root[i])) k += bkj_key_folders(root[i], out + k, max - k);
    free(root);
    return k;
}

/* a destination's folder, to be read there */
static void folder_now(const Dest *d, char out[PATH_MAX]) {
    if (!d->uuid[0]) snprintf(out, PATH_MAX, "%s", d->machine);
    else if (!d->disk.now[0] || pathf(out, PATH_MAX, "%s/" BK_DIRNAME "/%s", d->disk.now, d->folder)) out[0] = 0;
}

/* its number, or -1. Where the disk's own key files are looked at is only a folder of a destination, or of what a look found: never a path that is given */
int backup_keys_ask(const BackupKeysAsk *q, char *err, size_t n) {
    static const struct { const char *word; int what; } whats[] = { { "make", BKO_MAKE }, { "open", BKO_OPEN }, { "change", BKO_CHANGE }, { "join", BKO_JOIN } };
    BkoAsk a = { .change = q->change, .mode = q->mode, .proof = q->proof, .set = q->set, .way = q->way, .with_key = q->with_key, .out = q->out, .seen = q->seen, .terminal = q->terminal, .key_name = q->key_name, .proof_password = q->proof_password,
                 .proof_pin = q->proof_pin, .proof_recovery = q->proof_recovery, .password = q->password, .pin = q->pin, .replaced = q->replaced };
    char folder[PATH_MAX] = "", set_[33] = "";
    int bad = 0;
    for (size_t i = 0; q->what && i < sizeof whats / sizeof *whats; i++) if (!strcmp(q->what, whats[i].word)) a.what = whats[i].what;
    if (!started) { lerr_set(err, n, "backup.notRunning", NULL); return -1; }
    if (!a.what) { lerr_set(err, n, "sys.badArgument", NULL); return -1; }
    pthread_mutex_lock(&mu);
    if (q->path) {
        bad = !q->folder || !bkj_folder_ok(q->folder) || !bkj_is_v2(q->folder) || q->path[0] != '/' || pathf(folder, sizeof folder, "%s/" BK_DIRNAME "/%s", q->path, q->folder) ||
              (!look_found(q->path, q->folder) && !bko_where(folder));         /* or where a change was told that another computer made one */
    } else if (q->job || q->dest) {
        const Dest *d = q->job && q->dest ? dest_of(q->job, q->dest) : NULL;
        bad = !d || !keyed(d);
        if (!bad && d->disk.known == 2 && d->disk.avail) folder_now(d, folder);
        if (!bad) snprintf(set_, sizeof set_, "%s", d->keys);
        if (!bad) a.lost = !d->cf->only;
    }
    /* any disk that has a later one, or that is here: a change is refused when another computer made one before (bkopen.h "changed") */
    for (int i = 0; !bad && a.what == BKO_CHANGE && i < ndests; i++) {
        const Dest *d = dests[i];
        if (!keyed(d) || !q->set || strcmp(d->keys, q->set) || d->disk.known < 2 || !d->disk.avail) continue;
        if (!folder[0] || d->disk.later.set[0]) folder_now(d, folder);
    }
    pthread_mutex_unlock(&mu);
    if (bad) { lerr_set(err, n, "backup.noSuchJob", NULL); return -1; }
    if (set_[0] || !a.set) a.set = set_;
    if (a.what == BKO_OPEN && a.set[0] && !bko_is(a.set)) a.set = "";          /* only a disk's */
    if (a.what == BKO_JOIN || a.what == BKO_MAKE) a.set = "";
    a.folder = folder[0] ? folder : NULL;
    int id = bko_ask(&a);
    if (id < 0) lerr_set(err, n, errno == EBUSY ? "backup.busy" : errno == ENOENT ? "backup.noSuchJob" : errno == EINVAL ? "sys.badArgument" : "sys.unknown", NULL);
    return id;
}
int   backup_keys_noted(int id) { return bko_noted(id); }
void  backup_keys_cancel(int id) { bko_cancel(id); }
char *backup_keys_op(void) { return bko_op_json(); }
int   backup_keys_accept(int id) { return bko_accept(id); }
void  backup_keys_told(unsigned n) { bko_told(n); }
