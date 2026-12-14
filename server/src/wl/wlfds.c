/* wlfds.c — see wlfds.h. Everything counted here happens on the thread that dispatches Wayland (the one that called
 * wlfds_init); recvmsg() and sendmsg() from any other thread, or on a socket that is not a Wayland client's, are
 * libc's and nothing else. */
#include "wlfds.h"

#include <dlfcn.h>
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

typedef struct {
    struct wl_listener gone;
    struct wl_list link;
    struct wl_client *c;
    int fd;
    /* files read from its socket and files its dispatched requests had as arguments; files in the events queued for
     * it and files its socket took */
    uint64_t in_read, in_taken, out_queued, out_sent;
    int dmabufs;
    int pools;                      /* wl_shm.create_pool requests since its pools were last counted */
    const char *kill;               /* why it is disconnected; the error is posted once (told) */
    int told;
} Slot;

static struct wl_list slots;
static Slot **by_fd;                /* a client's socket → its slot */
static int by_fd_n;
static int inited, ceiling, pending_max, dmabuf_max, dirty;
static pthread_t wl_thread;

static const char WHY_IN[] = "too many files sent that no request takes";
static const char WHY_OUT[] = "too many files waiting to be read";
static const char WHY_SHM[] = "too many shm pools";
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
    if (n < 0 || !inited || !msg || !msg->msg_control || !msg->msg_controllen || !pthread_equal(pthread_self(), wl_thread)) return n;
    Slot *s = slot_of_fd(fd);
    if (s) s->out_sent += (uint64_t)cmsg_files((struct msghdr *)msg, NULL, 0);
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

static enum wl_iterator_result shm_object(struct wl_resource *r, void *data) {
    const char *k = wl_resource_get_class(r);
    if (!strcmp(k, "wl_shm_pool") || (!strcmp(k, "wl_buffer") && wl_shm_buffer_get(r))) ++*(int *)data;
    return WL_ITERATOR_CONTINUE;
}

/* every request before its handler and every event as it is queued: the files it carries */
static void on_message(void *data, enum wl_protocol_logger_type dir, const struct wl_protocol_logger_message *m) {
    (void)data;
    if (!m->message || !m->message->signature || !m->resource) return;
    Slot *s = slot_of_fd(wl_client_get_fd(wl_resource_get_client(m->resource)));
    if (!s) return;
    if (s->kill && !s->told) { tell(s); return; }      /* its read went over: no more of its requests run after this one */
    int files = 0;
    for (const char *p = m->message->signature; *p; p++) files += *p == 'h';
    if (!files) return;
    if (dir == WL_PROTOCOL_LOGGER_REQUEST) {
        s->in_taken += (uint64_t)files;
        /* a shm pool: libwayland maps it and closes the file, so it is not one of ours for long, but the mapping is
         * (a process has vm.max_map_count of them, 65530). Counted every WLFDS_SHM_EVERY pools, among the client's
         * objects: a pool lives while the client holds it or one of its buffers. */
        if (!strcmp(wl_resource_get_class(m->resource), "wl_shm") && ++s->pools >= WLFDS_SHM_EVERY) {
            int n = 0;
            s->pools = 0;
            wl_client_for_each_resource(s->c, shm_object, &n);
            if (n > WLFDS_SHM_MAX && !s->kill) { s->kill = WHY_SHM; tell(s); }
        }
        return;
    }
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
    }
    if (s->fd >= 0 && s->fd < by_fd_n && by_fd[s->fd] == s) by_fd[s->fd] = NULL;
    wl_list_remove(&s->link);
    wl_list_remove(&s->gone.link);
    free(s);
}
static Slot *slot_of(struct wl_client *c) {
    struct wl_listener *l = c ? wl_client_get_destroy_listener(c, slot_gone) : NULL;
    return l ? wl_container_of(l, (Slot *)NULL, gone) : NULL;
}

void wlfds_init(struct wl_display *dpy) {
    struct rlimit rl;
    unsigned long long limit = getrlimit(RLIMIT_NOFILE, &rl) || rl.rlim_cur == RLIM_INFINITY ? 1u << 30 : (unsigned long long)rl.rlim_cur;
    ceiling = wlfds_ceiling(limit);
    pending_max = wlfds_pending(limit);
    dmabuf_max = wlfds_dmabufs(limit);
    wl_list_init(&slots);
    wl_thread = pthread_self();
    wl_display_add_protocol_logger(dpy, on_message, NULL);
    inited = 1;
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
    if (!inited || !dirty) return;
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

int wlfds_dmabuf_hold(struct wl_client *c, int n) {
    Slot *s = slot_of(c);
    if (!s) return 0;
    if (n < 0 || s->dmabufs > dmabuf_max - n) return -1;
    s->dmabufs += n;
    return 0;
}
/* (a client being destroyed has no slot any more: its resources go after its destroy listeners) */
void wlfds_dmabuf_release(struct wl_client *c, int n) {
    Slot *s = slot_of(c);
    if (s) s->dmabufs = s->dmabufs > n ? s->dmabufs - n : 0;
}
