/* vclient.c — lord-server talks to lord-vault (see vclient.h). */
#include "vclient.h"
#include "vplace.h"
#include "vwire.h"
#include "fidodev.h"
#include "../fsops.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <pthread.h>
#include <pwd.h>
#include <signal.h>
#include <spawn.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/eventfd.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char **environ;

typedef struct Ev { struct Ev *next; uint32_t id, kind; char *json; size_t len; unsigned no, open; } Ev;      /* no, open: what another vault said, good while that opening of it lasts. no 0: good */

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static int sock = -1;
static pid_t pid;
static pthread_t reader;
static int reader_on;
static uint32_t next_id = 1;
/* the questions of vc_request_private_of without an answer, each with the channel it went by */
static struct { uint32_t id; int sock, save; unsigned no, open; size_t max; } asked[128];
static int nasked;
static int inflight;
static Ev *qhead, *qtail;
static char helper[PATH_MAX];
static int helper_ok = -1;
static char *pending_pass;              /* session password that arrived before lord-vault was running */

/* Private requests (the broker's keyring op, src/sec/brokerkr.c): their replies go to their own
 * queue, read by lord-server's C code (vc_take_private), never to the JS queue (vc_poll). */
#define VC_PRIV_MAX 64
static uint32_t priv_ids[VC_PRIV_MAX];
static int npriv;
static Ev *phead, *ptail;
static int priv_efd = -1;

static int priv_take_id(uint32_t id) {          /* with mu held: 1 if id was a private request */
    for (int i = 0; i < npriv; i++) if (priv_ids[i] == id) { priv_ids[i] = priv_ids[--npriv]; return 1; }
    return 0;
}
static void priv_wake(void) { if (priv_efd >= 0) { uint64_t one = 1; ssize_t r = write(priv_efd, &one, sizeof one); (void)r; } }

int vc_available(void) {
    if (helper_ok < 0) {
        char self[PATH_MAX];
        ssize_t n = readlink("/proc/self/exe", self, sizeof self - 1);
        helper_ok = 0;
        if (n > 0) {
            self[n] = 0;
            char *sl = strrchr(self, '/');
            if (sl) {
                *sl = 0;
                snprintf(helper, sizeof helper, "%.*s/lord-vault", (int)(sizeof helper - 16), self);
                struct stat st;
                /* owned by the user or root, and nobody else can replace it */
                if (stat(helper, &st) == 0 && S_ISREG(st.st_mode) && (st.st_mode & S_IXUSR) && !(st.st_mode & S_IWOTH) &&
                    (st.st_uid == 0 || st.st_uid == getuid())) helper_ok = 1;
            }
        }
    }
    return helper_ok;
}

/* Blocking private requests from a lord-server thread (Cloud's keyring items, src/cloud/cloud_kr.c): the reader
 * thread hands the reply straight to the waiting thread. One abandoned after its time keeps its slot until the
 * reply comes, which is then wiped: it never reaches a queue. */
#define VC_WAIT_MAX 8
static struct { uint32_t id; int used, done, gone; char *json; size_t len; } waiters[VC_WAIT_MAX];
static pthread_cond_t wcv = PTHREAD_COND_INITIALIZER;

static int waiter_take(uint32_t id, char *json, size_t len) {     /* with mu held: 1 if it was a waited request */
    for (int i = 0; i < VC_WAIT_MAX; i++) {
        if (!waiters[i].used || waiters[i].done || waiters[i].id != id) continue;
        if (waiters[i].gone) { explicit_bzero(json, len); free(json); waiters[i].used = 0; return 1; }
        waiters[i].json = json;
        waiters[i].len = len;
        waiters[i].done = 1;
        pthread_cond_broadcast(&wcv);
        return 1;
    }
    return 0;
}

static void push(uint32_t id, uint32_t kind, char *json, size_t len) {
    if (kind == VW_REP) {
        pthread_mutex_lock(&mu);
        int w = waiter_take(id, json, len);
        if (w && inflight > 0) inflight--;
        pthread_mutex_unlock(&mu);
        if (w) return;
    }
    Ev *e = calloc(1, sizeof *e);
    if (!e) { explicit_bzero(json, len); free(json); return; }
    e->id = id; e->kind = kind; e->json = json; e->len = len;
    pthread_mutex_lock(&mu);
    int priv = kind == VW_REP && priv_take_id(id);
    if (priv) { if (ptail) ptail->next = e; else phead = e; ptail = e; }
    else { if (qtail) qtail->next = e; else qhead = e; qtail = e; }
    if (kind == VW_REP && inflight > 0) inflight--;
    pthread_mutex_unlock(&mu);
    if (priv) priv_wake();
}

/* lord-server's own C code told of lord-vault's events (Cloud: the keyring was unlocked); they still reach JS too */
static void (*vaults_hook)(void);
static atomic_uint main_open;                         /* the principal: 0 locked, else which opening this is */
static void (*event_hook)(const char *json, size_t len);
void vc_set_event_hook(void (*fn)(const char *json, size_t len)) { event_hook = fn; }

/* lord-vault's jobs for lord-server's own C code (Mail's keys: {"ev":"mailpriv-job"} with descriptors, mail/mailkeys.c):
 * never forwarded to JS */
static int (*job_hook)(const char *json, size_t len, int *fds, int nfds);
void vc_set_job_hook(int (*fn)(const char *json, size_t len, int *fds, int nfds)) { job_hook = fn; }

/* what a safe is waiting for (vault/safevault.c): only for safe/safe.c */
static void (*safe_hook)(const char *json, size_t len);
void vc_set_safe_hook(void (*fn)(const char *json, size_t len)) { safe_hook = fn; }

static void *read_loop(void *arg) {
    int s = (int)(intptr_t)arg;
    for (;;) {
        VMsg m;
        int r = vw_recv(s, &m, &vw_malloc);
        if (r) break;
        if (m.kind == VW_EVT && m.json && m.nfds && job_hook && strstr(m.json, "\"ev\":\"mailpriv-job\"") &&
            job_hook(m.json, m.len, m.fds, m.nfds)) {
            for (int i = 0; i < m.nfds; i++) if (m.fds[i] >= 0) close(m.fds[i]);
            free(m.json);
            continue;
        }
        for (int i = 0; i < m.nfds; i++) close(m.fds[i]);
        if (m.kind == VW_EVT && m.json && !strncmp(m.json, "{\"ev\":\"safe\",", 13)) {
            if (safe_hook) safe_hook(m.json, m.len);
            free(m.json);
            continue;
        }
        int un = m.kind == VW_EVT && m.json && !strcmp(m.json, "{\"ev\":\"unlocked\",\"v\":\"main\"}"), lk = m.kind == VW_EVT && m.json && !strcmp(m.json, "{\"ev\":\"locked\",\"v\":\"main\"}");
        if (un || lk) { static unsigned times; if (un && !++times) times = 1; main_open = un ? times : 0; if (un) vplace_used(0); if (vaults_hook) vaults_hook(); }
        if (m.kind == VW_EVT && event_hook && m.json) event_hook(m.json, m.len);   /* events carry no secret */
        push(m.id, m.kind, m.json, m.len);
    }
    /* it went away: requests without a reply end with an error */
    pthread_mutex_lock(&mu);
    int lost = inflight;
    inflight = 0;
    if (sock == s) { sock = -1; main_open = 0; }
    uint32_t orphans[VC_PRIV_MAX];
    int norph = npriv;
    memcpy(orphans, priv_ids, sizeof(uint32_t) * (size_t)npriv);
    for (int i = 0; i < VC_WAIT_MAX; i++) {            /* waited requests end with "crash" too */
        if (!waiters[i].used || waiters[i].done) continue;
        if (waiters[i].gone) { waiters[i].used = 0; continue; }
        waiters[i].json = strdup("{\"error\":\"crash\"}");
        waiters[i].len = waiters[i].json ? strlen(waiters[i].json) : 0;
        waiters[i].done = 1;
    }
    pthread_cond_broadcast(&wcv);
    pthread_mutex_unlock(&mu);
    for (int i = 0; i < norph; i++) {                   /* private requests get a "crash" reply */
        char *cj = strdup("{\"error\":\"crash\"}");
        if (cj) push(orphans[i], VW_REP, cj, strlen(cj));
    }
    char *j = strdup("{\"ev\":\"crash\"}");
    if (j) push(0, VW_EVT, j, strlen(j));
    (void)lost;
    close(s);
    return NULL;
}

/* the session bus socket (unauthenticated: lord-vault does that) */
static int connect_bus(void) {
    const char *a = getenv("DBUS_SESSION_BUS_ADDRESS");
    struct sockaddr_un sa = { .sun_family = AF_UNIX };
    socklen_t sl = 0;
    if (a && !strncmp(a, "unix:", 5)) {
        const char *p = strstr(a, "path="), *ab = strstr(a, "abstract=");
        if (p) {
            p += 5;
            size_t n = strcspn(p, ",;");
            if (n >= sizeof sa.sun_path) return -1;
            memcpy(sa.sun_path, p, n);
            sl = (socklen_t)(offsetof(struct sockaddr_un, sun_path) + n + 1);
        } else if (ab) {
            ab += 9;
            size_t n = strcspn(ab, ",;");
            if (n + 1 >= sizeof sa.sun_path) return -1;
            memcpy(sa.sun_path + 1, ab, n);
            sl = (socklen_t)(offsetof(struct sockaddr_un, sun_path) + 1 + n);
        }
    }
    if (!sl) {
        const char *rt = getenv("XDG_RUNTIME_DIR");
        if (!rt) return -1;
        snprintf(sa.sun_path, sizeof sa.sun_path, "%s/bus", rt);
        sl = (socklen_t)sizeof sa;
    }
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    if (connect(fd, (struct sockaddr *)&sa, sl)) { close(fd); return -1; }
    return fd;
}

static int is_greeter(void) {
    struct passwd *pw = getpwuid(getuid());
    return pw && !strcmp(pw->pw_name, "lordos-greeter");
}

static int ctl(const char *json, int *fds, int nfds);
/* the vault's file changed, or its disk came or went (vplace.c's thread) */
static void place_told(const char *json) { ctl(json, NULL, 0); }

/* lord-vault, with its control channel as 3 and nothing else of this process */
static int launch(const char *home, int fd, pid_t *p) {
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, fd, 3);
    posix_spawnattr_t at;
    posix_spawnattr_init(&at);
    sigset_t none, all;
    sigemptyset(&none);
    sigfillset(&all);
    posix_spawnattr_setsigmask(&at, &none);
    posix_spawnattr_setsigdefault(&at, &all);
    posix_spawnattr_setflags(&at, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF);
    char henv[PATH_MAX + 8], *envp[6];
    int ne = 0;
    snprintf(henv, sizeof henv, "HOME=%s", home);
    envp[ne++] = henv;
    envp[ne++] = "LANG=C.UTF-8";
    if (getenv("LORD_VAULT_DEBUG")) envp[ne++] = "LORD_VAULT_DEBUG=1";
    envp[ne] = NULL;
    char *argv[] = { "lord-vault", NULL };
    int r = posix_spawn(p, helper, &fa, &at, argv, envp);
    posix_spawn_file_actions_destroy(&fa);
    posix_spawnattr_destroy(&at);
    return r;
}

/* the turn to derive a key (vault.c kdf_turn): an empty file that nobody can write, opened again for each process so that each has
 * a lock of its own on it. -1: none, and they don't take turns */
static int turn_open(void) {
    static int file = -1;
    if (file < 0) {
        file = memfd_create("lordos-vault-turn", MFD_CLOEXEC | MFD_ALLOW_SEALING);
        if (file >= 0 && fcntl(file, F_ADD_SEALS, F_SEAL_GROW | F_SEAL_SHRINK | F_SEAL_WRITE | F_SEAL_SEAL)) { close(file); file = -1; }
    }
    char p[40];
    snprintf(p, sizeof p, "/proc/self/fd/%d", file);
    return file < 0 ? -1 : open(p, O_RDONLY | O_CLOEXEC);
}
static void others_told(unsigned no, const char *json);
static void others_lock(void);
static void others_no_key(unsigned but);
static void others_all(const char *json, unsigned but);
static int other_ctl(unsigned no, const char *json, int *fds, int nfds);

static _Atomic int here;
static const char *here_json(void) { return here ? "{\"op\":\"here\",\"yes\":true}" : "{\"op\":\"here\"}"; }
void vc_person(int yes) {
    if (here == !!yes) return;
    here = !!yes;
    pthread_mutex_lock(&mu);
    int running = sock >= 0;
    pthread_mutex_unlock(&mu);
    others_all(here_json(), 0);
    if (running) ctl(here_json(), NULL, 0);
}

int vc_start(void) {
    pthread_mutex_lock(&mu);
    int running = sock >= 0;
    pthread_mutex_unlock(&mu);
    if (running) return 0;
    if (!vc_available() || is_greeter() || getuid() == 0) return -1;
    if (pid > 0) { waitpid(pid, NULL, WNOHANG); pid = 0; }
    /* vaults folder */
    const char *home = getenv("HOME");
    if (!home) return -1;
    char dir[PATH_MAX];
    const char *parts[] = { ".local", ".local/share", ".local/share/lordos", ".local/share/lordos/vault" };
    for (int i = 0; i < 4; i++) { snprintf(dir, sizeof dir, "%s/%s", home, parts[i]); mkdir(dir, 0700); }
    int dfd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (dfd < 0) return -1;
    struct stat st;
    if (fstat(dfd, &st) || st.st_uid != getuid()) { close(dfd); return -1; }
    fchmod(dfd, 0700);
    fsops_vault_open(dfd);                      /* what lord-vault will write in: protected from lord.fs from before it starts */
    int sv[2], ps[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv)) { close(dfd); return -1; }
    /* the socket on which it asks for the vault's own file, when the person keeps it in a folder of theirs (vplace.h). Without it
     * lord-vault couldn't tell a vault that is elsewhere from none, so it isn't started: the next request tries again */
    struct passwd *pw = getpwuid(getuid());
    vplace_set_notify(others_told);
    if (vplace_init(home, pw ? pw->pw_name : NULL, place_told) || socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, ps)) { close(sv[0]); close(sv[1]); close(dfd); return -1; }
    pid_t p;
    int r = launch(home, sv[1], &p);
    close(sv[1]);
    if (r) { close(sv[0]); close(dfd); close(ps[0]); close(ps[1]); return -1; }
    pid = p;
    /* the folder; the session's bus, if there is one; that socket; and the turn. It is told how many, and ends if it gets fewer */
    int fds[4] = { dfd, connect_bus(), -1, -1 }, nf = fds[1] >= 0 ? 2 : 1, bus = nf == 2, turn = turn_open();
    fds[nf++] = ps[1];
    if (turn >= 0) fds[nf++] = turn;
    /* and whether it is the first of this session: what the ones before knew (the keys added to the vault, vkdbx.c) died with them */
    static int before;
    char init[112];
    snprintf(init, sizeof init, "{\"op\":\"init\",\"bus\":%s,\"place\":true,\"turn\":%s,\"first\":%s}", bus ? "true" : "false", turn >= 0 ? "true" : "false", before ? "false" : "true");
    before = 1;
    int sr = vw_send(sv[0], VW_CTL, 0, init, strlen(init), fds, nf);
    if (!sr) sr = vw_send(sv[0], VW_CTL, 0, here_json(), strlen(here_json()), NULL, 0);
    for (int i = 0; i < nf; i++) close(fds[i]);
    if (sr) { close(sv[0]); close(ps[0]); return -1; }
    if (vplace_serve(ps[0])) { close(sv[0]); return -1; }     /* its end closed: lord-vault ends too */
    /* the init reply also goes through the queue (id 0) */
    pthread_mutex_lock(&mu);
    sock = sv[0];
    pthread_mutex_unlock(&mu);
    ctl(here_json(), NULL, 0);                   /* again: it may have changed meanwhile, and only one that runs is told */
    if (pthread_create(&reader, NULL, read_loop, (void *)(intptr_t)sv[0]) == 0) { pthread_detach(reader); reader_on = 1; }
    fprintf(stderr, "lord-server: lord-vault started (pid %d)\n", (int)p);
    if (pending_pass) {
        vc_session_password(pending_pass);
        explicit_bzero(pending_pass, strlen(pending_pass));
        free(pending_pass);
        pending_pass = NULL;
    }
    return 0;
}

static int send_kind_p(uint32_t kind, const char *json, size_t len, int *fds, int nfds, int priv) {
    if (vc_start()) { for (int i = 0; i < nfds; i++) if (fds[i] >= 0) close(fds[i]); return -1; }
    pthread_mutex_lock(&mu);
    if (priv && npriv >= VC_PRIV_MAX) { pthread_mutex_unlock(&mu); return -1; }
    uint32_t id = next_id++;
    if (next_id > 0x7fffffff) next_id = 1;
    int s = sock;
    inflight++;
    if (priv) priv_ids[npriv++] = id;           /* registered before sending: the reply may come at once */
    pthread_mutex_unlock(&mu);
    int r = vw_send(s, kind, id, json, len, fds, nfds);
    for (int i = 0; i < nfds; i++) if (fds[i] >= 0) close(fds[i]);
    if (r) {
        pthread_mutex_lock(&mu);
        if (inflight) inflight--;
        if (priv) priv_take_id(id);
        pthread_mutex_unlock(&mu);
        return -1;
    }
    return (int)id;
}
static int send_kind(uint32_t kind, const char *json, size_t len, int *fds, int nfds) { return send_kind_p(kind, json, len, fds, nfds, 0); }

int vc_request(const char *json, size_t len, int *fds, int nfds) { return send_kind(VW_REQ, json, len, fds, nfds); }
static int ctl(const char *json, int *fds, int nfds) { return send_kind(VW_CTL, json, strlen(json), fds, nfds); }
int vc_ctl_fds(const char *json, int *fds, int nfds) { return ctl(json, fds, nfds) < 0 ? -1 : 0; }

int vc_private_fd(void) {
    pthread_mutex_lock(&mu);
    if (priv_efd < 0) priv_efd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    int f = priv_efd;
    pthread_mutex_unlock(&mu);
    return f;
}

int vc_request_wait(const char *json, size_t len, char **rep, size_t *rlen, int timeout_ms) {
    return vc_request_wait_fds(json, len, NULL, 0, rep, rlen, timeout_ms);
}

int vc_request_wait_fds(const char *json, size_t len, int *fds, int nfds, char **rep, size_t *rlen, int timeout_ms) {
    *rep = NULL;
    if (rlen) *rlen = 0;
    if (vc_start()) { for (int i = 0; i < nfds; i++) if (fds[i] >= 0) close(fds[i]); return -1; }
    pthread_mutex_lock(&mu);
    int slot = -1;
    for (int i = 0; i < VC_WAIT_MAX && slot < 0; i++) if (!waiters[i].used) slot = i;
    if (slot < 0 || sock < 0) { pthread_mutex_unlock(&mu); for (int i = 0; i < nfds; i++) if (fds[i] >= 0) close(fds[i]); return -1; }
    uint32_t id = next_id++;
    if (next_id > 0x7fffffff) next_id = 1;
    waiters[slot].id = id;
    waiters[slot].used = 1;
    waiters[slot].done = waiters[slot].gone = 0;
    waiters[slot].json = NULL;
    int s = sock;
    inflight++;
    pthread_mutex_unlock(&mu);
    /* lord-server's own code (never a JS request): VW_SREQ, the only kind that may name a sealed keyring owner */
    int sr = vw_send(s, VW_SREQ, id, json, len, fds, nfds);
    for (int i = 0; i < nfds; i++) if (fds[i] >= 0) close(fds[i]);
    if (sr) {
        pthread_mutex_lock(&mu);
        waiters[slot].used = 0;
        if (inflight) inflight--;
        pthread_mutex_unlock(&mu);
        return -1;
    }
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    t.tv_sec += timeout_ms / 1000;
    t.tv_nsec += (long)(timeout_ms % 1000) * 1000000L;
    if (t.tv_nsec >= 1000000000L) { t.tv_sec++; t.tv_nsec -= 1000000000L; }
    pthread_mutex_lock(&mu);
    while (!waiters[slot].done) if (pthread_cond_timedwait(&wcv, &mu, &t)) break;
    int r = -1;
    if (waiters[slot].done) {
        *rep = waiters[slot].json;
        if (rlen) *rlen = waiters[slot].len;
        waiters[slot].used = 0;
        r = 0;
    } else { waiters[slot].gone = 1; r = VC_TIMEOUT; }
    pthread_mutex_unlock(&mu);
    return r;
}

int vc_request_private(const char *json, size_t len) {
    vc_private_fd();
    return send_kind_p(VW_REQ, json, len, NULL, 0, 1);
}

char *vc_take_private(uint32_t *id, size_t *len) {
    pthread_mutex_lock(&mu);
    Ev *e = phead;
    if (e) { phead = e->next; if (!phead) ptail = NULL; }
    else if (priv_efd >= 0) { uint64_t v; ssize_t r = read(priv_efd, &v, sizeof v); (void)r; }   /* drained: re-arm */
    pthread_mutex_unlock(&mu);
    if (!e) return NULL;
    if (e->no && vc_vault_open(e->no) != e->open) {          /* it was locked, or another process took its place: what it said isn't used any more */
        explicit_bzero(e->json, e->len);
        free(e->json);
        e->json = strdup("{\"error\":\"locked\"}");
        e->len = e->json ? strlen(e->json) : 0;
    }
    char *j = e->json;
    if (id) *id = e->id;
    if (len) *len = e->len;
    free(e);
    return j;
}

int vc_private_pending(void) {
    pthread_mutex_lock(&mu);
    int n = npriv + nasked + (phead != NULL);
    pthread_mutex_unlock(&mu);
    return n;
}

/* JSON of the text as a string inside another reply: data goes as-is (it is already JSON) */
void vc_poll_each(void (*fn)(uint32_t id, int evt, const char *json, size_t n, void *ctx), void *ctx) {
    pthread_mutex_lock(&mu);
    Ev *list = qhead;
    qhead = qtail = NULL;
    pthread_mutex_unlock(&mu);
    for (Ev *e = list, *n; e; e = n) {
        n = e->next;
        fn(e->id, e->kind == VW_EVT, e->json, e->len, ctx);
        explicit_bzero(e->json, e->len);
        free(e->json);
        free(e);
    }
}
typedef struct { char *s; size_t n; } Text;
static void text_add(uint32_t id, int evt, const char *json, size_t n, void *x) {
    Text *t = x;
    char *b = malloc(t->n + n + 80);
    if (!b) return;
    if (t->s) { memcpy(b, t->s, t->n - 1); explicit_bzero(t->s, t->n); free(t->s); }
    int o = t->n ? (int)t->n - 1 : 0;
    o += sprintf(b + o, "%s{\"id\":%u,\"kind\":\"%s\",\"data\":", o ? "," : "[", id, evt ? "evt" : "rep");
    o += sprintf(b + o, "%.*s}]", n ? (int)n : 2, n ? json : "{}");
    t->s = b;
    t->n = (size_t)o;
}
char *vc_poll(void) { Text t = { NULL, 0 }; vc_poll_each(text_add, &t); return t.s; }

void vc_poll_free(char *s) { if (s) { explicit_bzero(s, strlen(s)); free(s); } }

int vc_pending(void) {
    pthread_mutex_lock(&mu);
    int n = inflight + (qhead != NULL);
    pthread_mutex_unlock(&mu);
    return n;
}

static void (*lock_hook)(void);
void vc_set_lock_hook(void (*fn)(void)) { lock_hook = fn; }
void vc_lock_vaults(const char *why) {
    pthread_mutex_lock(&mu);
    int running = sock >= 0;
    pthread_mutex_unlock(&mu);
    others_lock();
    if (!running) return;
    char j[96];
    snprintf(j, sizeof j, "{\"op\":\"lock-all\",\"why\":\"%s\"}", !strcmp(why, "logout") ? "logout" : !strcmp(why, "switch") ? "switch" : "screen");
    ctl(j, NULL, 0);
}
void vc_lock_all(const char *why) {
    if (lock_hook) lock_hook();                 /* lord-server's own held secrets go too (Machines' keys) */
    vc_lock_vaults(why);
}

static void json_escape(char *out, size_t n, const char *s) {
    size_t o = 0;
    for (; *s && o + 7 < n; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') { out[o++] = '\\'; out[o++] = (char)c; }
        else if (c < 0x20) o += (size_t)snprintf(out + o, n - o, "\\u%04x", c);
        else out[o++] = (char)c;
    }
    out[o] = 0;
}

void vc_session_password(const char *pass) {
    if (!pass || !pass[0]) return;
    if (vc_start()) {
        /* it could not be launched yet (lord-server is just starting): saved for when it is running */
        if (!pending_pass && vc_available() && !is_greeter()) pending_pass = strdup(pass);
        return;
    }
    char esc[1024 * 6 + 8], j[sizeof esc + 64];
    json_escape(esc, sizeof esc, pass);
    snprintf(j, sizeof j, "{\"op\":\"session-password\",\"password\":\"%s\"}", esc);
    ctl(j, NULL, 0);
    explicit_bzero(esc, sizeof esc);
    explicit_bzero(j, sizeof j);
}

int vc_fido_state_of(unsigned no, char *name, size_t n) {
    FidoDev d[4];
    int k = fidodev_list(d, 4);
    return k == 1 ? vc_fido_attach_of(no, name, n) ? -1 : 1 : k < 0 ? 0 : k;
}
int vc_fido_attach(char *name, size_t n) { return vc_fido_attach_of(0, name, n); }
int vc_fido_attach_of(unsigned no, char *name, size_t n) {
    FidoDev d[4];
    int k = fidodev_list(d, 4);
    if (k <= 0) return -1;
    int fd = fidodev_open(d[0].path);
    if (fd < 0) return -2;
    char esc[300], j[400];
    json_escape(esc, sizeof esc, d[0].name);
    snprintf(j, sizeof j, "{\"op\":\"fido-device\",\"name\":\"%s\"}", esc);
    if (name && n) snprintf(name, n, "%s", d[0].name);
    /* one vault's process at a time: the others let go of theirs. One that is waiting for a touch goes on, and the new one answers
     * "busy" (the lock on the device, vault.c fido_thread) */
    others_no_key(no);
    return no ? other_ctl(no, j, &fd, 1) : ctl(j, &fd, 1) > 0 ? 0 : -1;
}

void vc_prompt_done(unsigned prompt, int ok) {
    char j[96];
    snprintf(j, sizeof j, "{\"op\":\"prompt-done\",\"prompt\":%u,\"ok\":%s}", prompt, ok ? "true" : "false");
    ctl(j, NULL, 0);
}

int vc_attach_app(unsigned *tag) {
    static unsigned next_tag;
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv)) return -1;
    int give = sv[1];
    char j[64];
    unsigned t = ++next_tag;
    snprintf(j, sizeof j, "{\"op\":\"attach\",\"tag\":%u}", t);
    if (ctl(j, &give, 1) < 0) { close(sv[0]); return -1; }
    if (tag) *tag = t;
    return sv[0];
}

int vc_app_request(const char *json, int *fds, int nfds) { return ctl(json, fds, nfds) < 0 ? -1 : 0; }

/* ================= the other vaults (docs/PASSWORDS-VAULTS.md 10; AGENTS.md "Several vaults", V2) =================
 * One lord-vault for each one that is open, or that the person is about to open. It gets its control channel, its own folder, the
 * socket for its own file and the turn; no bus, and nothing of the session. What it says is about its own vault, and a file made to
 * do harm may be what it has open: its reader takes two events, "unlocked" and "locked", and the answer to what lord-server itself asked it
 * (vc_request_private_of: the Terminal and the sign-ins); nothing else gets to lord-server, to the interface, to Mail nor to the safes. Passwords talks to it over a channel of its own (vc_attach_app_of). */
typedef struct { unsigned no, held[4], open; int sock, reading; pid_t pid; double at; } Other;      /* no 0: a free place; open: which opening it is; held: Passwords' channels to it */
/* with mu held: it has said something that isn't known yet (reading: its thread is at it). It may be that it is open: Passwords hears that from it first */
static int says(const Other *o) { struct pollfd p = { o->sock, POLLIN, 0 }; return o->reading || poll(&p, 1, 0) != 0; }
static int looked_at(const Other *o) { return o->held[0] || o->held[1] || o->held[2] || o->held[3]; }
static Other others[VC_OPEN_MAX - 1];
void vc_set_vaults_hook(void (*fn)(void)) { vaults_hook = fn; vplace_set_list(fn); }
static void vaults_changed(void) { if (vaults_hook) vaults_hook(); }
static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
static Other *other_of(unsigned no) { for (int i = 0; no && i < VC_OPEN_MAX - 1; i++) if (others[i].no == no) return &others[i]; return NULL; }
/* with mu held: it ends by itself when its channel closes, locking what it has. Its place is free from now on */
static void other_end(Other *o) { shutdown(o->sock, SHUT_RDWR); o->no = 0; o->open = o->reading = 0; }
static void other_reads(unsigned no, int s, int on) { pthread_mutex_lock(&mu); Other *o = other_of(no); if (o && o->sock == s) o->reading = on; pthread_mutex_unlock(&mu); }

/* with mu held: was that asked by this channel? Its place, or -1. The first answer is the only one */
static int asked_at(uint32_t id, int s) { for (int i = 0; i < nasked; i++) if (asked[i].id == id && asked[i].sock == s) return i; return -1; }
static void asked_reply(uint32_t id, unsigned no, unsigned open, char *json, size_t len) {
    Ev *e = json ? calloc(1, sizeof *e) : NULL;
    if (!e) { if (json) explicit_bzero(json, len); free(json); return; }
    *e = (Ev){ .id = id, .kind = VW_REP, .json = json, .len = len, .no = no, .open = open };
    pthread_mutex_lock(&mu);
    if (ptail) ptail->next = e; else phead = e;
    ptail = e;
    pthread_mutex_unlock(&mu);
    priv_wake();
}
enum { BAD_FAILED, BAD_LOCKED, BAD_GONE };                /* gone: it was to save something and ended without a word: it may have saved it */
static void asked_bad(uint32_t id, int why) {
    static const char *const say[] = { "{\"error\":\"failed\"}", "{\"error\":\"locked\"}", "{\"error\":\"gone\"}" };
    char *j = strdup(say[why]);
    asked_reply(id, 0, 0, j, j ? strlen(j) : 0);
}

typedef struct { int s; unsigned no; pid_t pid; } OtherArg;
static void *other_loop(void *arg) {
    OtherArg a = *(OtherArg *)arg;
    int shut = 0;                                        /* the last it said is that it is locked */
    free(arg);
    for (;;) {
        VMsg m;
        struct pollfd p = { a.s, POLLIN, 0 };
        if (poll(&p, 1, -1) < 0 && errno == EINTR) continue;
        other_reads(a.no, a.s, 1);
        if (vw_recv(a.s, &m, &vw_malloc)) break;
        for (int i = 0; i < m.nfds; i++) close(m.fds[i]);
        if (m.kind == VW_REP) {
            pthread_mutex_lock(&mu);
            Other *o = other_of(a.no);
            int at = asked_at(m.id, a.s), save = at >= 0 && asked[at].save;      /* "saved" is true whatever came later: it isn't dropped */
            int same = save || (at >= 0 && o && o->sock == a.s && o->open == asked[at].open), fits = same && at >= 0 && m.json && m.len <= asked[at].max;
            unsigned open = at >= 0 ? asked[at].open : 0, whose = save ? 0 : a.no;
            if (at >= 0) asked[at] = asked[--nasked];
            pthread_mutex_unlock(&mu);
            if (fits) { asked_reply(m.id, whose, open, m.json, m.len); other_reads(a.no, a.s, 0); continue; }
            if (at >= 0) asked_bad(m.id, save ? BAD_GONE : same ? BAD_FAILED : BAD_LOCKED);
        }
        int un = m.kind == VW_EVT && m.json && !strcmp(m.json, "{\"ev\":\"unlocked\",\"v\":\"main\"}"), lk = m.kind == VW_EVT && m.json && !strcmp(m.json, "{\"ev\":\"locked\",\"v\":\"main\"}");
        if (m.json) explicit_bzero(m.json, m.len);
        free(m.json);
        if (!un && !lk) { other_reads(a.no, a.s, 0); continue; }
        shut = lk;
        pthread_mutex_lock(&mu);
        Other *o = other_of(a.no);
        if (o && o->sock == a.s) { static unsigned times; if (un && !++times) times = 1; o->open = un ? times : 0; o->reading = 0; if (lk && !looked_at(o)) other_end(o); }
        pthread_mutex_unlock(&mu);
        if (un) vplace_used(a.no);
        vaults_changed();
    }
    pthread_mutex_lock(&mu);
    Other *o = other_of(a.no);
    if (o && o->sock == a.s) o->no = 0; else shut = 1;       /* ended from here (other_end) */
    struct { uint32_t id; int save; } left[128];
    int nleft = 0;
    for (int i = nasked - 1; i >= 0; i--) if (asked[i].sock == a.s) { left[nleft].id = asked[i].id; left[nleft++].save = asked[i].save; asked[i] = asked[--nasked]; }
    close(a.s);
    pthread_mutex_unlock(&mu);
    while (nleft--) asked_bad(left[nleft].id, left[nleft].save ? BAD_GONE : shut ? BAD_LOCKED : BAD_FAILED);
    waitpid(a.pid, NULL, 0);
    vaults_changed();
    return NULL;
}

static int other_start(unsigned no) {
    static struct { unsigned no; } seen[64];             /* those that had one in this session (vkdbx.c "since") */
    static int nseen;
    if (vc_start() || !vplace_known(no)) return -1;
    pthread_mutex_lock(&mu);
    if (other_of(no)) { other_of(no)->at = now_s(); pthread_mutex_unlock(&mu); return 0; }
    Other *o = NULL, *idle = NULL;
    for (int i = 0; i < VC_OPEN_MAX - 1; i++) {
        if (!others[i].no) o = &others[i];
        else if (!others[i].open && !says(&others[i]) && (!idle || others[i].at < idle->at)) idle = &others[i];
    }
    if (!o && idle) { other_end(idle); o = idle; }       /* one that is locked makes room */
    pthread_mutex_unlock(&mu);
    if (!o) return VC_MANY;
    int first = 1;
    for (int i = 0; i < nseen; i++) first &= seen[i].no != no;
    const char *home = getenv("HOME");
    int sv[2], ps[2], dfd = home ? vplace_folder(no) : -1, turn = -1;
    pid_t p = 0;
    if (dfd < 0) return -1;
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv)) { close(dfd); return -1; }
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, ps)) { close(sv[0]); close(sv[1]); close(dfd); return -1; }
    int r = launch(home, sv[1], &p);
    close(sv[1]);
    if (r) { close(sv[0]); close(ps[0]); close(ps[1]); close(dfd); return -1; }
    char init[128];
    turn = turn_open();
    int fds[3] = { dfd, ps[1], turn };
    snprintf(init, sizeof init, "{\"op\":\"init\",\"bus\":false,\"place\":true,\"other\":%d,\"turn\":%s,\"first\":%s}", (int)(o - others) + 1, turn >= 0 ? "true" : "false", first ? "true" : "false");
    r = vw_send(sv[0], VW_CTL, 0, init, strlen(init), fds, turn >= 0 ? 3 : 2);
    if (!r) r = vw_send(sv[0], VW_CTL, 0, here_json(), strlen(here_json()), NULL, 0);
    close(dfd);
    close(ps[1]);
    if (turn >= 0) close(turn);
    if (vplace_serve_of(no, ps[0])) r = -1;              /* its end closed: lord-vault ends too */
    OtherArg *a = r ? NULL : malloc(sizeof *a);
    pthread_t t;
    if (a) *a = (OtherArg){ sv[0], no, p };
    pthread_mutex_lock(&mu);
    if (a) { memset(o, 0, sizeof *o); o->no = no; o->sock = sv[0]; o->pid = p; o->at = now_s(); }
    pthread_mutex_unlock(&mu);
    if (!a || pthread_create(&t, NULL, other_loop, a)) {
        free(a);
        pthread_mutex_lock(&mu);
        if (o->no == no) o->no = 0;
        pthread_mutex_unlock(&mu);
        close(sv[0]);
        waitpid(p, NULL, 0);
        return -1;
    }
    pthread_detach(t);
    if (first && nseen < 64) seen[nseen++].no = no;
    fprintf(stderr, "lord-server: lord-vault started (pid %d)\n", (int)p);
    return 0;
}

/* a control message for one that is running (it isn't started for this). The files are taken. 0 sent */
static int other_ctl(unsigned no, const char *json, int *fds, int nfds) {
    static uint32_t id = 1;
    pthread_mutex_lock(&mu);
    Other *o = other_of(no);
    int r = o ? vw_send(o->sock, VW_CTL, ++id, json, strlen(json), fds, nfds) : -1;
    if (o) o->at = now_s();
    pthread_mutex_unlock(&mu);
    for (int i = 0; i < nfds; i++) if (fds[i] >= 0) close(fds[i]);
    return r ? -1 : 0;
}
static void others_told(unsigned no, const char *json) { other_ctl(no, json, NULL, 0); }
static void others_all(const char *json, unsigned but) {
    unsigned v[VC_OPEN_MAX];
    int n = 0;
    pthread_mutex_lock(&mu);
    for (int i = 0; i < VC_OPEN_MAX - 1; i++) if (others[i].no && others[i].no != but) v[n++] = others[i].no;
    pthread_mutex_unlock(&mu);
    while (n) other_ctl(v[--n], json, NULL, 0);
}
static void others_lock(void) { others_all("{\"op\":\"lock-all\",\"why\":\"screen\"}", 0); }
static void others_no_key(unsigned but) {
    int any = 0;
    pthread_mutex_lock(&mu);
    for (int i = 0; i < VC_OPEN_MAX - 1; i++) any |= others[i].no != 0;
    int running = sock >= 0;
    pthread_mutex_unlock(&mu);
    others_all("{\"op\":\"fido-device\"}", but);
    if (but && any && running) ctl("{\"op\":\"fido-device\"}", NULL, 0);
}

int vc_attach_app_of(unsigned no, unsigned *tag) {
    if (!no) return vc_attach_app(tag);
    static unsigned next_tag;
    int r = other_start(no), sv[2];
    if (r) return r;
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv)) return -1;
    char j[64];
    unsigned t = ++next_tag;
    snprintf(j, sizeof j, "{\"op\":\"attach\",\"tag\":%u}", t);
    if (other_ctl(no, j, &sv[1], 1)) { close(sv[0]); return -1; }
    pthread_mutex_lock(&mu);
    Other *o = other_of(no);
    int k = 0;
    while (o && k < 4 && o->held[k]) k++;
    if (o && k < 4) o->held[k] = t;
    pthread_mutex_unlock(&mu);
    if (!o || k == 4) { close(sv[0]); return -1; }
    if (tag) *tag = t;
    return sv[0];
}
void vc_app_left(unsigned no, unsigned tag) {
    pthread_mutex_lock(&mu);
    Other *o = other_of(no);
    for (int i = 0; o && i < 4; i++) if (o->held[i] == tag) o->held[i] = 0;
    int none = !o || (!looked_at(o) && !o->open);
    if (o && none) other_end(o);
    pthread_mutex_unlock(&mu);
    if (none && vplace_is_fresh(no)) vplace_remove(no, 1);    /* it was being added, and the person left */
}
int vc_app_request_of(unsigned no, const char *json, int *fds, int nfds) { return no ? other_ctl(no, json, fds, nfds) : vc_app_request(json, fds, nfds); }

unsigned vc_vault_open(unsigned no) {
    if (!no) return main_open;
    pthread_mutex_lock(&mu);
    Other *o = other_of(no);
    unsigned r = o ? o->open : 0;
    pthread_mutex_unlock(&mu);
    return r;
}
int vc_request_private_of(unsigned no, const char *json, size_t len, size_t max, int save) {
    if (!no) return vc_vault_open(0) ? vc_request_private(json, len) : -1;
    vc_private_fd();
    pthread_mutex_lock(&mu);
    Other *o = other_of(no);
    int r = -1;
    uint32_t id = 0;
    if (o && o->open && nasked < (int)(sizeof asked / sizeof *asked)) {
        id = next_id++;
        if (next_id > 0x7fffffff) next_id = 1;
        asked[nasked].id = id;                               /* before it is sent: the answer may come at once */
        asked[nasked].no = no;
        asked[nasked].open = o->open;
        asked[nasked].max = max;
        asked[nasked].save = save;
        asked[nasked++].sock = o->sock;
        r = vw_send_now(o->sock, VW_REQ, id, json, len, NULL, 0);
        if (r) nasked--;
    }
    pthread_mutex_unlock(&mu);
    return r ? -1 : (int)id;
}
void vc_forget(uint32_t id) {
    pthread_mutex_lock(&mu);
    for (int i = 0; i < nasked; i++) if (asked[i].id == id) { asked[i] = asked[--nasked]; break; }
    pthread_mutex_unlock(&mu);
}
int vc_move_pipe(unsigned from, unsigned to) {
    static unsigned next = 1;
    unsigned no[2] = { from, to };
    int p[2];
    if (from == to) return -1;
    for (int i = 0; i < 2; i++) if (!vc_vault_open(no[i])) return -1;
    if (pipe2(p, O_CLOEXEC | O_NONBLOCK)) return -1;
    int n = (int)next++, bad = 0;
    if (next > 0x7fffffff) next = 1;
    for (int i = 0; i < 2; i++) {                            /* from: the end that is written */
        char j[64];
        int fd = p[!i];
        snprintf(j, sizeof j, "{\"op\":\"move-pipe\",\"n\":%d,\"end\":\"%s\"}", n, i ? "take" : "give");
        bad |= no[i] ? other_ctl(no[i], j, &fd, 1) != 0 : ctl(j, &fd, 1) < 0;      /* the end is closed here either way */
    }
    return bad ? -1 : n;
}
static void open_too(unsigned no, char *out, size_t n) { snprintf(out, n, ",\"open\":%s", vc_vault_open(no) ? "true" : "false"); }
char *vc_vaults_json(void) { return vc_start() ? NULL : vplace_list_json(open_too); }

const char *vc_vault_remove(unsigned no, int versions) {
    if (!no) return "main";
    pthread_mutex_lock(&mu);
    Other *o = other_of(no);
    if (o) other_end(o);
    pthread_mutex_unlock(&mu);
    return vplace_remove(no, versions);
}
