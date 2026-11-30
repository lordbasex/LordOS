/* vmpixel.h — how a machine's picture is composited: always opaque (GitHub #305).
 *
 * A machine's picture is what its display shows: QEMU's scanout, the guest's primary plane. A monitor shows a primary
 * plane opaque, whatever its pixel format says, so a guest is free to leave the 4th byte at 0 (a fresh KMS buffer, the
 * console between the boot and the greeter, a greeter's first frame); and QEMU's 3D (virgl) scanouts may come as
 * ARGB8888 / ABGR8888 dmabufs (the format the guest's resource or Mesa's export names) with that byte undefined.
 * Composited with that byte as alpha, the window turned see-through each time the guest changed its display mode (just
 * before the login screen, at logout, after the password): the desktop's GPU drew such a dmabuf with blending, into
 * the hole the UI leaves for the picture, so what was behind the window showed. The CPU path (also taken while the screen
 * is recorded) already forced alpha 255 (MediaSrc.xrgb): a recording shows black there instead.
 *
 * Two rules, both for the GPU path (wl.c draw_media, js_vm.c db_read):
 *   - every 32-bit RGB format a machine's picture may have (vmproto.h) is drawn opaque, the X formats and the A ones;
 *   - the picture's place is never left empty: when there is no texture to draw at that moment (a new size from the
 *     guest, a dmabuf torn down, QEMU's 2D "Display output is not active" placeholder replacing a 3D picture, a lost
 *     GPU context), it is filled with the window's own background (VMPIX_BACKING, the '#000' of the VM window in
 *     apps/machines/vmwindow.jsx) until the next frame paints the picture.
 * Pure: no I/O, tested by vmpixel-test. */
#ifndef LORDOS_VMPIXEL_H
#define LORDOS_VMPIXEL_H

#include <stdint.h>

#include "vmproto.h"

#define VMPIX_BACKING 0xff000000u       /* opaque black: the VM window's background */

/* 1: a picture in this format is drawn opaque (its 4th byte is never alpha). Every format a machine's picture may come
 * in (vd_msg_valid, vmdisplay.c's dmabuf_fmt_ok and fmt_ok) is; anything else isn't a machine's picture. */
static inline int vmpix_opaque(uint32_t fourcc) {
    return fourcc == VD_FOURCC_XRGB8888 || fourcc == VD_FOURCC_ARGB8888 || fourcc == VD_FOURCC_XBGR8888 ||
           fourcc == VD_FOURCC_ABGR8888;
}

/* What fills a picture's place on the GPU path when it has no texture to draw: VMPIX_BACKING for a machine's picture
 * (vm_picture: MediaSrc.xrgb), 0 (nothing: what is below shows, as for a Linux app's window) for anything else or
 * when there is a texture. */
static inline uint32_t vmpix_backing(int vm_picture, int have_texture) {
    return vm_picture && !have_texture ? VMPIX_BACKING : 0;
}

#endif
