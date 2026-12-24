/* droidbuf_client.c — the dma-bufs of Android's composer on the graphics card, as far as a computer without one can check
 * (tests/droidbuf_headless.sh; docs/ANDROID-GPU.md): zwp_linux_dmabuf_v1 version 3, one plane, create_immed, as Waydroid's
 * hwcomposer sends them. The descriptor is a memfd: lord-server, off the GPU, can't import it either way, and what is
 * checked is whether it ends the connection.
 *
 *   droidbuf-client android|plain FOURCC      android: over a security context with lord-droid's engine
 * Exit 0: the connection lives after the buffer was attached and committed; 3: ended by a protocol error; 2: no display */
#include <drm/drm_fourcc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <wayland-client.h>
#include "client/linux-dmabuf-v1-client-protocol.h"
#include "client/security-context-v1-client-protocol.h"

static struct wl_compositor *comp;
static struct zwp_linux_dmabuf_v1 *dmabuf;
static struct wp_security_context_manager_v1 *secman;
static int dmabuf_ver;

static void reg_global(void *d, struct wl_registry *r, uint32_t name, const char *iface, uint32_t ver) {
    (void)d;
    if (!strcmp(iface, wl_compositor_interface.name)) comp = wl_registry_bind(r, name, &wl_compositor_interface, 4);
    else if (!strcmp(iface, zwp_linux_dmabuf_v1_interface.name)) { dmabuf_ver = (int)ver; dmabuf = wl_registry_bind(r, name, &zwp_linux_dmabuf_v1_interface, ver < 3 ? ver : 3); }
    else if (!strcmp(iface, wp_security_context_manager_v1_interface.name)) secman = wl_registry_bind(r, name, &wp_security_context_manager_v1_interface, 1);
}
static void reg_remove(void *d, struct wl_registry *r, uint32_t n) { (void)d; (void)r; (void)n; }
static const struct wl_registry_listener reg_l = { reg_global, reg_remove };
static void reg(struct wl_display *d) {
    struct wl_registry *r = wl_display_get_registry(d);
    wl_registry_add_listener(r, &reg_l, NULL);
    wl_display_roundtrip(d);
}

int main(int argc, char **argv) {
    if (argc != 3 || strlen(argv[2]) != 4) { fprintf(stderr, "usage: droidbuf-client android|plain FOURCC\n"); return 1; }
    uint32_t fourcc = fourcc_code(argv[2][0], argv[2][1], argv[2][2], argv[2][3]);
    struct wl_display *dpy = wl_display_connect(NULL), *first = dpy;
    if (!dpy) return 2;
    reg(dpy);
    if (!strcmp(argv[1], "android")) {
        if (!secman) { fprintf(stderr, "no security context\n"); return 2; }
        char path[108];
        struct sockaddr_un a = { .sun_family = AF_UNIX };
        snprintf(path, sizeof path, "%.80s/droidbuf-%d", getenv("XDG_RUNTIME_DIR"), (int)getpid());
        snprintf(a.sun_path, sizeof a.sun_path, "%s", path);
        int l = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0), p[2];
        if (l < 0 || bind(l, (struct sockaddr *)&a, sizeof a) || listen(l, 4) || pipe(p)) { perror("socket"); return 2; }
        struct wp_security_context_v1 *sc = wp_security_context_manager_v1_create_listener(secman, l, p[0]);
        wp_security_context_v1_set_sandbox_engine(sc, "lordos.android");
        wp_security_context_v1_set_app_id(sc, "org.lordos.android");
        wp_security_context_v1_set_instance_id(sc, "test");
        wp_security_context_v1_commit(sc);
        wl_display_roundtrip(first);
        comp = NULL;
        dmabuf = NULL;
        int c = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (c < 0 || connect(c, (struct sockaddr *)&a, sizeof a) || !(dpy = wl_display_connect_to_fd(c))) { perror("connect"); return 2; }
        unlink(path);
        reg(dpy);
    }
    if (!comp || !dmabuf || dmabuf_ver < 3) { fprintf(stderr, "no compositor or dmabuf\n"); return 2; }
    int w = 320, h = 240, fd = memfd_create("droidbuf", MFD_CLOEXEC);
    if (fd < 0 || ftruncate(fd, w * h * 4)) return 2;
    struct zwp_linux_buffer_params_v1 *pr = zwp_linux_dmabuf_v1_create_params(dmabuf);
    zwp_linux_buffer_params_v1_add(pr, fd, 0, 0, (uint32_t)(fourcc == DRM_FORMAT_ABGR8888 ? w * 4 : fourcc == DRM_FORMAT_RGB565 ? w * 2 : w), 0x00ffffff, 0xffffffff);
    struct wl_buffer *b = zwp_linux_buffer_params_v1_create_immed(pr, w, h, fourcc, 0);
    struct wl_surface *s = wl_compositor_create_surface(comp);
    wl_surface_attach(s, b, 0, 0);
    wl_surface_damage(s, 0, 0, w, h);
    wl_surface_commit(s);
    int alive = wl_display_roundtrip(dpy) >= 0 && wl_display_roundtrip(dpy) >= 0;
    printf("%s %s: %s\n", argv[1], argv[2], alive ? "alive" : "ended");
    return alive ? 0 : 3;
}
