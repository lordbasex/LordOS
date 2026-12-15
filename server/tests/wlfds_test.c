/* wlfds_test.c — a client's dmabuf planes as src/wl/wlfds.c counts them, in process, under ASan and UBSan: the planes
 * of a buffer stay counted until the buffer itself is freed (wlfds_dmabuf_keep / wlfds_dmabuf_drop), not until the
 * client destroys its wl_buffer, and a buffer that outlives its client (on screen) frees the count after it.
 *   make -C server build/wlfds-test */
#include "../src/wl/wlfds.h"

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/resource.h>
#include <sys/socket.h>

static int fails;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); fails++; } } while (0)

static struct wl_client *connect_one(struct wl_display *dpy, int *peer) {
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sv)) return NULL;
    struct wl_client *c = wl_client_create(dpy, sv[0]);
    if (!c) { close(sv[0]); close(sv[1]); return NULL; }
    wlfds_client(c);                    /* what wl.c's client-created listener does */
    *peer = sv[1];
    return c;
}

int main(void) {
    struct rlimit rl;
    if (getrlimit(RLIMIT_NOFILE, &rl)) return 1;
    unsigned long long limit = rl.rlim_cur == RLIM_INFINITY ? 1u << 30 : (unsigned long long)rl.rlim_cur;
    int max = wlfds_dmabufs(limit);
    struct wl_display *dpy = wl_display_create();
    if (!dpy || max < 8) { fprintf(stderr, "wlfds-test: no display, or a limit of open files too low (%d planes)\n", max); return 1; }
    wlfds_init(dpy);
    int peer;
    struct wl_client *c = connect_one(dpy, &peer);
    CHECK(c != NULL);
    if (!c) return 1;

    /* parameter sets: one plane each, up to the bound */
    CHECK(wlfds_dmabuf_hold(c, max - 2) == 0);
    CHECK(wlfds_dmabuf_hold(c, 1) == 0);
    /* that plane becomes a buffer; the client destroys its wl_buffer, a surface still shows it: still counted */
    WlfdsPlanes *shown = wlfds_dmabuf_keep(c);
    CHECK(shown != NULL);
    CHECK(wlfds_dmabuf_hold(c, 1) == 0);           /* the last place */
    CHECK(wlfds_dmabuf_hold(c, 1) == -1);          /* full, the shown buffer included */
    /* the surface lets go of it: the plane is free again */
    wlfds_dmabuf_drop(shown, 1);
    CHECK(wlfds_dmabuf_hold(c, 1) == 0);
    CHECK(wlfds_dmabuf_hold(c, 1) == -1);
    /* parameter sets destroyed (params_gone) */
    wlfds_dmabuf_release(c, max);
    CHECK(wlfds_dmabuf_hold(c, max) == 0);
    wlfds_dmabuf_release(c, max);
    CHECK(wlfds_dmabuf_hold(c, -1) == -1);

    /* a buffer that outlives its client (the screen still scans it out): dropped after the client is gone */
    CHECK(wlfds_dmabuf_hold(c, 3) == 0);
    WlfdsPlanes *left = wlfds_dmabuf_keep(c);
    CHECK(left != NULL);
    wl_client_destroy(c);
    close(peer);
    wlfds_dmabuf_drop(left, 3);                     /* no use after free (ASan) */
    /* a new client starts at nothing */
    struct wl_client *c2 = connect_one(dpy, &peer);
    CHECK(c2 != NULL);
    if (c2) {
        CHECK(wlfds_dmabuf_hold(c2, max) == 0);
        CHECK(wlfds_dmabuf_hold(c2, 1) == -1);
        /* buffers of a client never counted (NULL) are dropped as nothing */
        wlfds_dmabuf_drop(NULL, 5);
        WlfdsPlanes *a = wlfds_dmabuf_keep(c2), *b = wlfds_dmabuf_keep(c2);
        wl_client_destroy(c2);                      /* two buffers held past their client, freed in either order */
        close(peer);
        wlfds_dmabuf_drop(b, 1);
        wlfds_dmabuf_drop(a, 1);
    }
    wlfds_fini();
    wl_display_destroy(dpy);
    if (fails) return 1;
    printf("wlfds-test: ok (%d planes a client)\n", max);
    return 0;
}
