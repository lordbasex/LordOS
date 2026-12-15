/* wlfds.c — see wlfds.h. Everything counted here happens on the thread that dispatches Wayland (the one that called
 * wlfds_init); recvmsg() and sendmsg() from any other thread, or on a socket that is not a Wayland client's, are
 * libc's and nothing else. */
#include "wlfds.h"

#include <dlfcn.h>
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/types.h>

/* a client's dmabuf planes: held by its slot and by each of its buffers, which may outlive it (on screen) */
struct WlfdsPlanes { int n, refs; };

typedef struct {
    struct wl_listener gone;
    struct wl_list link;
    struct wl_client *c;
    int fd;
    /* files read from its socket and files its dispatched requests had as arguments; files in the events queued for
     * it and files its socket took */
    uint64_t in_read, in_taken, out_queued, out_sent;
    WlfdsPlanes *planes;
    int maps;                       /* its shm pools that are mapped here */
    const char *kill;               /* why it is disconnected; the error is posted once (told) */
    int told;
    int shared;                     /* Xwayland: every X app's pools; never the one picked for all clients' pools */
    int backed;                     /* its socket took less than libwayland sent last time: its events wait (wlfds_backed) */
} Slot;

static struct wl_list slots;
static Slot **by_fd;                /* a client's socket → its slot */
static int by_fd_n;
static int inited, ceiling, pending_max, dmabuf_max, dirty;
static int shm_max, shm_all_max, shm_all;      /* pools mapped: one client's most, every client's most, and now */
static pthread_t wl_thread;
static struct wl_protocol_logger *logger;

static const char WHY_IN[] = "too many files sent that no request takes";
static const char WHY_OUT[] = "too many files waiting to be read";
static const char WHY_SHM[] = "too many shm pools";
static const char WHY_SHM_ALL[] = "too many shm pools in all, and this client has the most";
static const char WHY_FULL[] = "the compositor's open files are nearly all in use";

int wlfds_ceiling(unsigned long long limit) {
    if (limit > 1u << 30) limit = 1u << 30;
    unsigned long long reserve = limit / WLFDS_PART;
    if (reserve > WLFDS_RESERVE_MAX) reserve = WLFDS_RESERVE_MAX;
    return (int)(limit - reserve);
}
int wlfds_dmabufs(unsigned long long limit) {
    unsigned long long n = limit / WLFDS_DMABUF_PART;
    return n > WLFDS_DMABUF_MAX ? WLFDS_DMABUF_MAX : (int)n;
}
int wlfds_shm_all(long maps) {
    long n = maps / WLFDS_SHM_ALL_PART;
    return n > (1 << 28) ? 1 << 28 : (int)n;
}
int wlfds_shm(long maps) {
    long n = maps / WLFDS_SHM_PART;
    return n > WLFDS_SHM_MAX ? WLFDS_SHM_MAX : (int)n;
}
int wlfds_pending(unsigned long long limit) {
    unsigned long long n = limit / WLFDS_PART;
    return n > WLFDS_PENDING_MAX ? WLFDS_PENDING_MAX : (int)n;
}

static Slot *slot_of_fd(int fd) { return fd >= 0 && fd < by_fd_n ? by_fd[fd] : NULL; }
static uint64_t waiting(uint64_t came, uint64_t left) { return came > left ? came - left : 0; }

/* The files of a control message: how many, whether one is past the ceiling; with shut, they are closed. */
static int cmsg_files(struct msghdr *msg, int *high, int shut) {
    int count = 0;
    for (struct cmsghdr *cm = CMSG_FIRSTHDR(msg); cm; cm = CMSG_NXTHDR(msg, cm)) {
        if (cm->cmsg_level != SOL_SOCKET || cm->cmsg_type != SCM_RIGHTS || cm->cmsg_len < CMSG_LEN(0)) continue;
        size_t k = (cm->cmsg_len - CMSG_LEN(0)) / sizeof(int);
        for (size_t i = 0; i < k; i++) {
            int f;
            memcpy(&f, CMSG_DATA(cm) + i * sizeof f, sizeof f);
            if (high && f >= ceiling) *high = 1;
            if (shut) close(f);
            count++;
        }
    }
    return count;
}

/* libc's recvmsg() for the whole process: libwayland-server reads its clients with it. The answer is libc's, except
 * that the files of a client over its bound are closed and taken out of the control message. */
ssize_t recvmsg(int fd, struct msghdr *msg, int flags) {
    static ssize_t (*next)(int, struct msghdr *, int);
    if (!next) next = (ssize_t (*)(int, struct msghdr *, int))dlsym(RTLD_NEXT, "recvmsg");
    ssize_t n = next ? next(fd, msg, flags) : syscall(SYS_recvmsg, fd, msg, flags);
    if (n < 0 || !inited || !msg || !msg->msg_control || !msg->msg_controllen || (flags & MSG_PEEK) || !pthread_equal(pthread_self(), wl_thread)) return n;
    Slot *s = slot_of_fd(fd);
    if (!s) return n;
    int high = 0, count = cmsg_files(msg, &high, 0);
    if (!count) return n;
    if (!s->kill) s->kill = high ? WHY_FULL : waiting(s->in_read + (uint64_t)count, s->in_taken) > (uint64_t)pending_max ? WHY_IN : NULL;
    if (!s->kill) { s->in_read += (uint64_t)count; return n; }
    dirty = 1;
    cmsg_files(msg, NULL, 1);
    msg->msg_controllen = 0;        /* libwayland sees a read with no files */
    return n;
}

/* and libc's sendmsg(): the files that left for a client */
ssize_t sendmsg(int fd, const struct msghdr *msg, int flags) {
    static ssize_t (*next)(int, const struct msghdr *, int);
    if (!next) next = (ssize_t (*)(int, const struct msghdr *, int))dlsym(RTLD_NEXT, "sendmsg");
    ssize_t n = next ? next(fd, msg, flags) : syscall(SYS_sendmsg, fd, msg, flags);
    if (!inited || !msg || !pthread_equal(pthread_self(), wl_thread)) return n;
    Slot *s = slot_of_fd(fd);
    if (!s) return n;
    int err = errno;
    /* libwayland sends all it holds for the client in one call (its flush): less taken, or nothing (EAGAIN), and the
     * rest waits in its buffer until the client reads (wlfds_backed) */
    if (n < 0) {
        if (err == EAGAIN || err == EWOULDBLOCK) s->backed = 1;
        return n;
    }
    size_t want = 0;
    for (size_t i = 0; msg->msg_iov && i < msg->msg_iovlen; i++) want += msg->msg_iov[i].iov_len;
    s->backed = (size_t)n < want;
    if (msg->msg_control && msg->msg_controllen) s->out_sent += (uint64_t)cmsg_files((struct msghdr *)msg, NULL, 0);
    errno = err;
    return n;
}


/* The client learns why (once). Called from inside libwayland's dispatch or from one of our handlers: the error only
 * marks the client, which libwayland destroys when its dispatch ends, or wlfds_check does. */
static void tell(Slot *s) {
    if (s->told) return;
    s->told = 1;
    dirty = 1;
    wl_client_post_implementation_error(s->c, "%s", s->kill);
}

/* ---- shm pools: lord-server keeps no file of one (libwayland maps it and closes the file) but the mapping, and a
 * process has only vm.max_map_count mappings. libwayland keeps a pool mapped while the client holds the pool or one
 * of its buffers, and tells nobody; the same is followed here with destroy listeners on those objects. ---- */

typedef struct { struct wl_listener gone; struct wl_client *c; int refs; } Pool;
typedef struct { struct wl_listener gone; Pool *pool; } PoolBuf;
/* the request whose new object exists only once its handler has run: looked for at the next message, or at the check */
static struct { Slot *s; uint32_t id; Pool *pool; } pend;

/* a client's slot, by its socket (O(1)); none while it is being destroyed (slot_gone took it out) */
static Slot *slot_of(struct wl_client *c) {
    Slot *s = c ? slot_of_fd(wl_client_get_fd(c)) : NULL;
    return s && s->c == c ? s : NULL;
}
int wlfds_backed(struct wl_client *c) {
    Slot *s = inited ? slot_of(c) : NULL;
    return s && s->backed;
}
static void pool_unref(Pool *p) {
    if (--p->refs > 0) return;
    Slot *s = slot_of(p->c);            /* none while its client is being destroyed: slot_gone took them all off */
    if (s) { s->maps--; shm_all--; }
    free(p);
}
static void pool_gone(struct wl_listener *l, void *data) {
    (void)data;
    Pool *p = wl_container_of(l, p, gone);
    wl_list_remove(&l->link);
    pool_unref(p);
}
static void poolbuf_gone(struct wl_listener *l, void *data) {
    (void)data;
    PoolBuf *b = wl_container_of(l, b, gone);
    wl_list_remove(&l->link);
    pool_unref(b->pool);
    free(b);
}
static void pend_resolve(void) {
    Slot *s = pend.s;
    if (!s) return;
    pend.s = NULL;
    struct wl_resource *r = wl_client_get_object(s->c, pend.id);
    const char *k = r ? wl_resource_get_class(r) : "";
    if (pend.pool) {                    /* wl_shm_pool.create_buffer: one more holder of its pool */
        if (!r || strcmp(k, "wl_buffer") || !wl_shm_buffer_get(r) || wl_resource_get_destroy_listener(r, poolbuf_gone)) return;
        PoolBuf *b = calloc(1, sizeof *b);
        if (!b) { if (!s->kill) s->kill = "no memory"; dirty = 1; return; }
        b->pool = pend.pool;
        b->pool->refs++;
        b->gone.notify = poolbuf_gone;
        wl_resource_add_destroy_listener(r, &b->gone);
        return;
    }
    /* wl_shm.create_pool, counted when it was asked for: not made (an error), or the number is an older object's */
    if (!r || strcmp(k, "wl_shm_pool") || wl_resource_get_destroy_listener(r, pool_gone)) { s->maps--; shm_all--; return; }
    Pool *p = calloc(1, sizeof *p);
    if (!p) { if (!s->kill) s->kill = "no memory"; dirty = 1; return; }     /* it stays counted until its client is gone */
    p->c = s->c;
    p->refs = 1;
    p->gone.notify = pool_gone;
    wl_resource_add_destroy_listener(r, &p->gone);
}
static void tell(Slot *s);
/* A request for a new pool, or for a buffer of one, before its handler. */
static void shm_request(Slot *s, const struct wl_protocol_logger_message *m) {
    const char *k = wl_resource_get_class(m->resource);
    if (m->arguments_count < 1) return;
    if (!strcmp(k, "wl_shm_pool") && !strcmp(m->message->name, "create_buffer")) {
        struct wl_listener *l = wl_resource_get_destroy_listener(m->resource, pool_gone);
        if (l) { pend.s = s; pend.id = m->arguments[0].n; pend.pool = wl_container_of(l, (Pool *)NULL, gone); }
        return;
    }
    if (strcmp(k, "wl_shm") || strcmp(m->message->name, "create_pool")) return;
    pend.s = s;
    pend.id = m->arguments[0].n;
    pend.pool = NULL;
    s->maps++;
    shm_all++;
    if (s->maps > shm_max && !s->kill) { s->kill = WHY_SHM; tell(s); }
    if (shm_all <= shm_all_max) return;
    /* every client's pools together are too many: the one with the most goes (this one, or another at the check).
     * Not Xwayland, which holds the pools of every X app: connections that each keep a little fewer pools than it
     * would otherwise pick it and end them all (its own bound above still holds). */
    Slot *o, *most = NULL;
    int leaving = 0;                    /* of clients already told to go, which the check ends after this dispatch */
    wl_list_for_each(o, &slots, link) {
        if (o->kill) leaving += o->maps;
        else if (o->shared) continue;
        else if (!most || o->maps > most->maps) most = o;
    }
    if (!most || shm_all - leaving <= shm_all_max) return;
    most->kill = WHY_SHM_ALL;
    dirty = 1;
    if (most == s) tell(s);
}

/* every request before its handler and every event as it is queued: the files it carries */
static void on_message(void *data, enum wl_protocol_logger_type dir, const struct wl_protocol_logger_message *m) {
    (void)data;
    if (!m->message || !m->message->signature || !m->resource) return;
    pend_resolve();
    Slot *s = slot_of_fd(wl_client_get_fd(wl_resource_get_client(m->resource)));
    if (!s) return;
    if (s->kill && !s->told) { tell(s); return; }      /* its read went over: no more of its requests run after this one */
    if (dir == WL_PROTOCOL_LOGGER_REQUEST) shm_request(s, m);
    int files = 0;
    for (const char *p = m->message->signature; *p; p++) files += *p == 'h';
    if (!files) return;
    if (dir == WL_PROTOCOL_LOGGER_REQUEST) { s->in_taken += (uint64_t)files; return; }
    s->out_queued += (uint64_t)files;
    if (!s->kill && waiting(s->out_queued, s->out_sent) > (uint64_t)pending_max) { s->kill = WHY_OUT; tell(s); }
}

static void slot_gone(struct wl_listener *l, void *data) {
    (void)data;
    Slot *s = wl_container_of(l, s, gone);
    if (s->kill) {
        pid_t pid = 0;
        wl_client_get_credentials(s->c, &pid, NULL, NULL);
        fprintf(stderr, "wayland: client disconnected (pid %d): %s (%llu not taken, %llu not read)\n", (int)pid, s->kill,
                (unsigned long long)waiting(s->in_read, s->in_taken), (unsigned long long)waiting(s->out_queued, s->out_sent));
        if (s->kill == WHY_SHM || s->kill == WHY_SHM_ALL) fprintf(stderr, "wayland: it had %d shm pools mapped of %d in all\n", s->maps, shm_all);
    }
    if (s->fd >= 0 && s->fd < by_fd_n && by_fd[s->fd] == s) by_fd[s->fd] = NULL;
    if (pend.s == s) pend.s = NULL;
    shm_all -= s->maps;             /* its pools go with it (their listeners find no slot) */
    wlfds_dmabuf_drop(s->planes, 0);    /* its buffers still held keep the count until they are freed */
    wl_list_remove(&s->link);
    wl_list_remove(&s->gone.link);
    free(s);
}

/* a child forked from lord-server (one that has not exec'd yet) has the same thread and the same table: there its
 * recvmsg() and sendmsg() are libc's alone, whatever socket a number now names */
static void forked(void) { inited = 0; }

void wlfds_init(struct wl_display *dpy) {
    struct rlimit rl;
    unsigned long long limit = getrlimit(RLIMIT_NOFILE, &rl) || rl.rlim_cur == RLIM_INFINITY ? 1u << 30 : (unsigned long long)rl.rlim_cur;
    ceiling = wlfds_ceiling(limit);
    pending_max = wlfds_pending(limit);
    dmabuf_max = wlfds_dmabufs(limit);
    long maps = 0;
    FILE *f = fopen("/proc/sys/vm/max_map_count", "r");
    if (!f || fscanf(f, "%ld", &maps) != 1 || maps < 1024) maps = 65530;      /* the kernel's default */
    if (f) fclose(f);
    shm_all_max = wlfds_shm_all(maps);
    shm_max = wlfds_shm(maps);
    shm_all = 0;
    pend.s = NULL;
    wl_list_init(&slots);
    wl_thread = pthread_self();
    logger = wl_display_add_protocol_logger(dpy, on_message, NULL);
    static int atfork;
    if (!atfork) atfork = !pthread_atfork(NULL, NULL, forked);
    inited = 1;
}

void wlfds_fini(void) {
    if (logger) wl_protocol_logger_destroy(logger);
    logger = NULL;
    inited = 0;
}

void wlfds_client(struct wl_client *c) {
    if (!inited) return;
    Slot *s = calloc(1, sizeof *s);
    if (!s) return;
    s->c = c;
    s->fd = wl_client_get_fd(c);
    wl_list_insert(&slots, &s->link);
    s->gone.notify = slot_gone;
    wl_client_add_destroy_listener(c, &s->gone);
    s->planes = calloc(1, sizeof *s->planes);
    if (s->planes) s->planes->refs = 1;
    else { s->kill = "no memory"; dirty = 1; return; }
    /* not destroyed here (whoever created it still holds it): at the next check */
    if (s->fd >= ceiling) { s->kill = WHY_FULL; dirty = 1; return; }
    if (s->fd >= by_fd_n) {
        int n = by_fd_n ? by_fd_n : 256;
        while (n <= s->fd) n *= 2;
        Slot **t = realloc(by_fd, (size_t)n * sizeof *t);
        if (!t) { s->kill = "no memory"; dirty = 1; return; }
        memset(t + by_fd_n, 0, (size_t)(n - by_fd_n) * sizeof *t);
        by_fd = t;
        by_fd_n = n;
    }
    if (s->fd >= 0) by_fd[s->fd] = s;
}

void wlfds_check(void) {
    if (!inited) return;
    pend_resolve();
    if (!dirty) return;
    dirty = 0;
    /* one at a time, looking again after each: a client's end tells others (a selection cancelled, a focus that
     * moves), which may put one of those over its own bound */
    for (;;) {
        Slot *s, *go = NULL;
        wl_list_for_each(s, &slots, link) if (s->kill) { go = s; break; }
        if (!go) break;
        struct wl_client *c = go->c;
        tell(go);
        wl_client_flush(c);         /* the error, if its socket takes it */
        wl_client_destroy(c);       /* frees its slot (slot_gone) and closes the files libwayland still held for it */
    }
    dirty = 0;
}

void wlfds_shared(struct wl_client *c) {
    Slot *s = slot_of(c);
    if (s) s->shared = 1;
}

int wlfds_dmabuf_hold(struct wl_client *c, int n) {
    Slot *s = slot_of(c);
    if (!s) return 0;
    if (!s->planes) return 0;
    if (n < 0 || s->planes->n > dmabuf_max - n) return -1;
    s->planes->n += n;
    return 0;
}
/* (a client being destroyed has no slot any more: its resources go after its destroy listeners) */
void wlfds_dmabuf_release(struct wl_client *c, int n) {
    Slot *s = slot_of(c);
    if (s && s->planes) s->planes->n = s->planes->n > n ? s->planes->n - n : 0;
}
WlfdsPlanes *wlfds_dmabuf_keep(struct wl_client *c) {
    Slot *s = slot_of(c);
    if (!s || !s->planes) return NULL;
    s->planes->refs++;
    return s->planes;
}
void wlfds_dmabuf_drop(WlfdsPlanes *p, int n) {
    if (!p) return;
    p->n = p->n > n ? p->n - n : 0;
    if (--p->refs <= 0) free(p);
}
