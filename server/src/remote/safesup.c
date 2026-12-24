/* safesup.c — see safesup.h. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "safesup.h"
#include "sessiond.h"
#include "../disk/safe_end.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define BACK_S 15.0         /* a lord-server that died: for the person to be in again */
#define AGAIN_S 10.0
#define ALONE_S 60.0        /* without a session and without anybody closing them */
#define TICK_S 5.0
#define END_MS 30000
#define USERS 32

/* The lock is a record lock (F_SETLK), which belongs to the process that took it: no child has it, whatever it inherits or runs, and it ends
 * with that process. And who looks only asks (F_GETLK): it never has it, so two that look can't take each other for a session */
static int record(uid_t uid, int make) {
    char p[96];
    struct stat st;
    snprintf(p, sizeof p, SD_SAFES_DIR "/session-%u", (unsigned)uid);
    int fd = open(p, O_RDWR | (make ? O_CREAT : 0) | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC, 0600);
    /* ours alone: nobody else can open it, and so nobody else can lock it (the folder is root's too) */
    if (fd >= 0 && (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_uid != geteuid() || (st.st_mode & 077))) { close(fd); return -1; }
    return fd;
}
int sd_safes_session(uid_t uid) {
    int fd = record(uid, 1);
    struct flock l = { .l_type = F_RDLCK, .l_whence = SEEK_SET };                 /* shared: they can have two */
    if (fd >= 0 && fcntl(fd, F_SETLK, &l)) { close(fd); return -1; }
    return fd;
}
void sd_safes_session_over(int fd) { if (fd >= 0) close(fd); }
/* nothing here waits: this is asked in lord-sessiond's own loop, where everybody signs in */
static int k_running(uid_t uid) {
    int fd = record(uid, 0);
    struct flock l = { .l_type = F_WRLCK, .l_whence = SEEK_SET };
    if (fd < 0) return 0;
    int r = !fcntl(fd, F_GETLK, &l) && l.l_type == F_RDLCK;
    close(fd);
    return r;
}
/* sess.c's own, held while a session starts: a person who comes back waits for the closing, and then finds them closed */
static int k_lock(uid_t uid) {
    char p[96];
    snprintf(p, sizeof p, SD_RUN_DIR "/spawn-%u.lock", (unsigned)uid);
    int fd = open(p, O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600);
    for (int i = 0; fd >= 0 && flock(fd, LOCK_EX | LOCK_NB); i++) {
        if ((errno != EWOULDBLOCK && errno != EINTR) || i > 600) { close(fd); return -1; }
        usleep(50000);
    }
    return fd;
}
static void k_unlock(int fd) { flock(fd, LOCK_UN); close(fd); }     /* (a child that hangs has it too) */
/* in a child: a disk that doesn't answer holds that one, not the person's next session */
static int k_end(uid_t uid, const char *user, int certain) {
    pid_t p = fork();
    if (p < 0) return 1;
    if (!p) _exit(safe_end_all(uid, user, certain ? SAFE_CERTAIN : SAFE_PLAIN) ? 1 : 0);
    for (int i = 0, st; i < END_MS / 20; i++) {
        pid_t r = waitpid(p, &st, WNOHANG);
        if (r == p) return !WIFEXITED(st) || WEXITSTATUS(st);
        if (r < 0 && errno != EINTR) return 1;
        usleep(20000);
    }
    sd_log("safes: closing one takes too long; it goes on by itself");
    return 1;
}
static void k_nap(double s) { usleep((useconds_t)(s * 1e6)); }
static void thaw_one(unsigned uid, const SafeId *id) {
    struct passwd *pw = getpwuid(uid);
    int e = pw ? safe_thaw(uid, pw->pw_name, id, 0) : 0;
    if (e != -EBUSY && e != -ENXIO) sd_log("safes: one was left waiting for room by a process that died: %s", e ? strerror(-e) : "it goes on");
}
static void k_look(void) { safe_frozen_left(thaw_one); }
static const SdSafesSys kernel = { safe_users, k_running, k_lock, k_unlock, k_end, rd_now, k_nap, k_look };
const SdSafesSys *sd_safes_sys = &kernel;

static int has(uid_t uid) {
    unsigned u[USERS];
    int n = sd_safes_sys->users(u, USERS);
    for (int i = 0; i < n; i++) if (u[i] == uid) return 1;
    return 0;
}

void sd_safes_ended(uid_t uid, const char *user, int signed_out) {
    const SdSafesSys *s = sd_safes_sys;
    if (!has(uid)) return;
    if (!signed_out) for (double end = s->now() + BACK_S; s->now() < end; s->nap(1)) if (s->running(uid)) return;
    for (int round = 0; has(uid); round++) {
        int lk = s->lock(uid), left = 1;
        if (lk >= 0) {
            int back = s->running(uid);
            if (!back) left = s->end(uid, user, signed_out);
            s->unlock(lk);
            if (back) return;                                   /* its lord-server found them, and they are its own again */
        }
        if (!left) { sd_log("safes: %s's are closed", user); return; }
        if (!round) sd_log("safes: one of %s's is still in use%s", user, signed_out ? "" : "; it is closed as soon as it isn't");
        s->nap(AGAIN_S);
    }
}

/* since when each one has been without a session */
static struct { unsigned uid; double since; } alone[USERS];

int sd_safes_due(double now, unsigned *uids, int max) {
    unsigned u[USERS];
    int n = sd_safes_sys->users(u, USERS), due = 0;
    for (int i = 0; i < USERS; i++) {
        if (!alone[i].uid) continue;
        int k = 0;
        while (k < n && u[k] != alone[i].uid) k++;
        if (k == n || sd_safes_sys->running(alone[i].uid)) alone[i].uid = 0;
    }
    for (int k = 0; k < n; k++) {
        int i = 0, free_ = -1;
        for (; i < USERS && alone[i].uid != u[k]; i++) if (!alone[i].uid && free_ < 0) free_ = i;
        if (i < USERS) { if (now - alone[i].since >= ALONE_S && due < max) { uids[due++] = u[k]; alone[i].since = now; } continue; }
        if (free_ >= 0 && u[k] && !sd_safes_sys->running(u[k])) { alone[free_].uid = u[k]; alone[free_].since = now; }
    }
    return due;
}

static pid_t child = -1;
static int marks;
static void count(unsigned uid, const SafeId *id) { (void)uid; (void)id; marks++; }

void sd_safes_tick(void) {
    static double next;
    double now = sd_safes_sys->now();
    if (now < next || child > 0) return;
    next = now + TICK_S;
    unsigned u[USERS];
    int n = sd_safes_due(now, u, USERS);
    marks = 0;
    safe_frozen_left(count);
    if (!n && !marks) return;
    child = fork();
    if (child) return;
    signal(SIGTERM, SIG_DFL);
    if (marks) sd_safes_sys->look();
    for (int i = 0; i < n; i++) {
        struct passwd *pw = getpwuid(u[i]);
        int lk = pw ? sd_safes_sys->lock(u[i]) : -1;
        if (lk < 0) continue;
        if (!sd_safes_sys->running(u[i])) sd_log("safes: %s's were open without a session: %s", pw->pw_name, sd_safes_sys->end(u[i], pw->pw_name, 0) ? "one is in use" : "closed");
        sd_safes_sys->unlock(lk);
    }
    _exit(0);
}
int sd_safes_reaped(pid_t pid) { if (pid != child) return 0; child = -1; return 1; }
