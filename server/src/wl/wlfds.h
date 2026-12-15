/* wlfds.h — what one Wayland client's file descriptors may cost lord-server (wlfds.c).
 *
 * A client sends files with its requests (SCM_RIGHTS): a shm pool, a dmabuf's planes, a pipe to receive a selection.
 * Each is an open file of lord-server from the moment its socket is read, whether or not a request ever takes it, and
 * a file lord-server sends (a keymap, a format table, the pipe of a paste) stays open here until the client's socket
 * takes it. libwayland keeps both kinds in buffers per client, as large as the client's data buffer: 1024 files each
 * with its default 4096 bytes, 65536 with WL_CLIENT_BUFFER_MAX (wl.c), which is every file lord-server may have open
 * (nofile.h). One client could take the whole table; then the kernel drops the files the other apps send, and those
 * apps are disconnected.
 *
 * libwayland has no limit of its own for the files and does not say how many it holds, so lord-server counts them, per
 * client, at the only two places they pass: its own recvmsg() and sendmsg(), which take the place of libc's for
 * libwayland too and look at the control message, and a protocol logger, which sees each request and event with a
 * file argument. Files received minus files its requests took are the ones waiting here; files in events minus files
 * sent are the ones waiting to leave.
 *   - more than a sixteenth of the files lord-server may open, and never more than WLFDS_PENDING_MAX, waiting in
 *     either direction (wlfds_pending: 4096 of 65536; libwayland's default buffer held 1024, and an app that was
 *     stalled, or whose compositor was, may have a few seconds of buffers on the way): the client gets a wl_display
 *     error and is disconnected; the files of the read that went over are closed there and then, before libwayland
 *     stores them;
 *   - a file that arrives with a number in the last sixteenth (at most WLFDS_RESERVE_MAX numbers) of what lord-server
 *     may open: the kernel gives the lowest free number, so everything below is taken. It is closed and its sender
 *     disconnected, and a new connection whose socket got such a number is closed: those numbers stay for
 *     lord-server's own files, whatever many clients hold together. (Whoever sends at that moment pays, which need
 *     not be the one that filled the table: the bounds above are per client, the table is one, and enough clients
 *     that each stay under their bound still fill it, as they always could.)
 *   - more dmabuf planes in one client's parameter sets and buffers (each a file kept open) than a quarter of the
 *     files lord-server may open, and never more than WLFDS_DMABUF_MAX (wlfds_dmabufs: 16384 of 65536): the plane is
 *     refused ("no memory", which disconnects it). A buffer's planes count until lord-server frees the buffer, not
 *     until the client destroys its wl_buffer: a surface showing it, or the screen, may keep its files open longer.
 *   - shm pools: lord-server keeps no file of one but a mapping, and a process has only vm.max_map_count of them
 *     (65530): past that nobody's pool can be mapped, nor lord-server's own memory. Every pool mapped is counted, per
 *     client and in all, from its request until the client has let go of the pool and of every buffer made from it
 *     (which is when libwayland unmaps it). A client with more than an eighth of the mappings (WLFDS_SHM_MAX at the
 *     most) is disconnected at the request that goes over; and when all clients together have more than half of
 *     them, the client with the most pools (not Xwayland) is disconnected, whoever asked: the other half stays
 *     lord-server's.
 * lord-server's log says who was disconnected and why. */
#ifndef LORD_WLFDS_H
#define LORD_WLFDS_H

#include <wayland-server-core.h>

#define WLFDS_PART 16               /* a sixteenth of the open files allowed: a client's bound, and the reserve */
#define WLFDS_PENDING_MAX 4096      /* files waiting for a request to take them, or for the client to read them */
#define WLFDS_RESERVE_MAX 4096      /* numbers that are never a client's */
#define WLFDS_SHM_PART 8            /* an eighth of the mappings of a process, */
#define WLFDS_SHM_MAX 8192          /* or this: the shm pools of one client that are mapped */
#define WLFDS_SHM_ALL_PART 2        /* half of the mappings: every client's shm pools together */
#define WLFDS_DMABUF_PART 4         /* a quarter of the open files allowed, */
#define WLFDS_DMABUF_MAX 16384      /* or this: the planes of one client's dmabuf parameter sets and buffers */

/* once, after wl_display_create (the limit of open files is the one in force now) */
void wlfds_init(struct wl_display *dpy);
/* after every client is gone, before wl_display_destroy */
void wlfds_fini(void);
/* a client connected: counted from now on */
void wlfds_client(struct wl_client *c);
/* after the clients' requests were dispatched, and before flushing: the clients over a bound are destroyed (the ones
 * libwayland did not destroy already when it saw their error) */
void wlfds_check(void);
/* libwayland's last send to the client's socket did not all fit (the client is not reading right now): its events wait in
 * lord-server's buffer for it (wl.c's frame callbacks and presentation feedback wait too: "back-pressure"). Cleared by
 * the next send that fits whole. */
int wlfds_backed(struct wl_client *c);
/* the client is Xwayland (the pools of every X app): never the one disconnected for all clients' pools together, only
 * for its own bound */
void wlfds_shared(struct wl_client *c);
/* n more dmabuf planes kept open for the client (-1: it has too many, none is counted), n fewer */
int wlfds_dmabuf_hold(struct wl_client *c, int n);
void wlfds_dmabuf_release(struct wl_client *c, int n);
/* a buffer made of planes already held: they stay counted, against the client that sent them, until the buffer itself
 * is freed (wlfds_dmabuf_drop with its number of planes), whether or not the client still holds its wl_buffer or is
 * still connected; a surface or the screen may keep it longer. NULL: not counted (drop does nothing). */
typedef struct WlfdsPlanes WlfdsPlanes;
WlfdsPlanes *wlfds_dmabuf_keep(struct wl_client *c);
void wlfds_dmabuf_drop(WlfdsPlanes *p, int n);
/* pure, from the limit of open files: the first number a client's file may not get, and how many of a client's files
 * may wait in one direction */
int wlfds_ceiling(unsigned long long limit);
int wlfds_pending(unsigned long long limit);
int wlfds_dmabufs(unsigned long long limit);
/* and from vm.max_map_count: the pools of one client, and of all */
int wlfds_shm(long maps);
int wlfds_shm_all(long maps);

#endif
