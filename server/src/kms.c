/* kms.c — modesetting with kernel ioctls: connector, CRTC, dumb buffers, page flip. */
#include "kms.h"
#include "drmcard.h"

#include <errno.h>
#include <drm/drm_fourcc.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

static uint64_t kms_now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec; }

static int xioctl(int fd, unsigned long req, void *arg) {
    int r;
    do r = ioctl(fd, req, arg);
    while (r == -1 && (errno == EINTR || errno == EAGAIN));
    return r;
}

static int create_buffer(Kms *k, KmsBuffer *b) {
    struct drm_mode_create_dumb c = { .width = k->width, .height = k->height, .bpp = 32 };
    if (xioctl(k->fd, DRM_IOCTL_MODE_CREATE_DUMB, &c)) { perror("CREATE_DUMB"); return -1; }
    b->handle = c.handle; b->pitch = c.pitch; b->size = c.size;

    struct drm_mode_fb_cmd f = { .width = k->width, .height = k->height, .pitch = c.pitch,
                                 .bpp = 32, .depth = 24, .handle = c.handle };
    if (xioctl(k->fd, DRM_IOCTL_MODE_ADDFB, &f)) { perror("ADDFB"); return -1; }
    b->fb_id = f.fb_id;

    struct drm_mode_map_dumb m = { .handle = c.handle };
    if (xioctl(k->fd, DRM_IOCTL_MODE_MAP_DUMB, &m)) { perror("MAP_DUMB"); return -1; }
    b->map = mmap(NULL, b->size, PROT_READ | PROT_WRITE, MAP_SHARED, k->fd, m.offset);
    if (b->map == MAP_FAILED) { b->map = NULL; perror("mmap"); return -1; }
    memset(b->map, 0, b->size);
    return 0;
}

static void destroy_buffer(Kms *k, KmsBuffer *b) {
    if (b->map) munmap(b->map, b->size);
    if (b->fb_id) xioctl(k->fd, DRM_IOCTL_MODE_RMFB, &b->fb_id);
    if (b->handle) {
        struct drm_mode_destroy_dumb d = { .handle = b->handle };
        xioctl(k->fd, DRM_IOCTL_MODE_DESTROY_DUMB, &d);
    }
    memset(b, 0, sizeof *b);
}

/* ---- outputs (connectors), shared by the initial pick and Settings → Displays ---- */

/* CRTCs (bit = index in GETRESOURCES) driven by a head of this process: a second display never
 * takes the main one's CRTC (docs/DISPLAYS.md). */
static uint32_t busy_crtcs;
/* CRTCs (same bits) leased to an app (wl/drmlease.c): no head of ours takes one while the lease lasts */
static uint32_t leased_crtcs;
void kms_set_leased_crtcs(uint32_t mask) { leased_crtcs = mask; }

static KmsPicker picker;
void kms_set_picker(KmsPicker fn) { picker = fn; }

const char *kms_connector_type_name(uint32_t t) {
    static const char *const names[] = { "Unknown", "VGA", "DVI-I", "DVI-D", "DVI-A", "Composite", "SVIDEO", "LVDS",
        "Component", "DIN", "DP", "HDMI-A", "HDMI-B", "TV", "eDP", "Virtual", "DSI", "DPI", "Writeback", "SPI", "USB" };
    return t < sizeof names / sizeof names[0] ? names[t] : "Unknown";
}

/* Reads the EDID blob of a connector (property "EDID"). */
static void read_edid(int fd, uint32_t conn, KmsOutput *o) {
    uint64_t blob = 0;
    if (kms_obj_prop(fd, conn, DRM_MODE_OBJECT_CONNECTOR, "EDID", &blob, NULL) || !blob) return;
    struct drm_mode_get_blob gb = { .blob_id = (uint32_t)blob };
    if (xioctl(fd, DRM_IOCTL_MODE_GETPROPBLOB, &gb) || gb.length < 128 || gb.length > 32768) return;
    uint8_t *d = malloc(gb.length);
    if (!d) return;
    gb.data = (uintptr_t)d;
    if (xioctl(fd, DRM_IOCTL_MODE_GETPROPBLOB, &gb)) { free(d); return; }
    o->edid = d;
    o->edid_len = gb.length;
}

/* GETCONNECTOR with count_modes == 0 makes the kernel probe the connector again (detect, and the EDID read over
 * DDC: hundreds of ms on HDMI), and kms_outputs runs at every display list (display_list_json, the "display" event),
 * so each step of the brightness slider probed every monitor several times. The connectors are probed at the first
 * call and after a DRM uevent (kms_request_probe); in between, their current state is read, as libdrm's
 * drmModeGetConnectorCurrent does (one dummy mode slot: the kernel doesn't probe). */
static int probe_pending = 1;
void kms_request_probe(void) { probe_pending = 1; }

int kms_outputs(int fd, KmsOutput *out, int max) {
    int probe = probe_pending;
    probe_pending = 0;
    struct drm_mode_modeinfo dummy;
    struct drm_mode_card_res res = {0};
    if (xioctl(fd, DRM_IOCTL_MODE_GETRESOURCES, &res)) return 0;
    uint32_t *conns = calloc(res.count_connectors + 1, 4), *crtcs = calloc(res.count_crtcs + 1, 4);
    uint32_t *encs = calloc(res.count_encoders + 1, 4), *fbs = calloc(res.count_fbs + 1, 4);
    int n = 0;
    if (!conns || !crtcs || !encs || !fbs) goto out;
    res.connector_id_ptr = (uintptr_t)conns;
    res.crtc_id_ptr = (uintptr_t)crtcs;
    res.encoder_id_ptr = (uintptr_t)encs;
    res.fb_id_ptr = (uintptr_t)fbs;
    if (xioctl(fd, DRM_IOCTL_MODE_GETRESOURCES, &res)) goto out;
    for (uint32_t i = 0; i < res.count_connectors && n < max; i++) {
        struct drm_mode_get_connector c = { .connector_id = conns[i] };
        if (!probe) { c.count_modes = 1; c.modes_ptr = (uintptr_t)&dummy; }
        if (xioctl(fd, DRM_IOCTL_MODE_GETCONNECTOR, &c)) continue;
        KmsOutput *o = &out[n];
        memset(o, 0, sizeof *o);
        uint32_t nm = c.count_modes, ne = c.count_encoders;
        struct drm_mode_modeinfo *modes = nm ? calloc(nm, sizeof *modes) : NULL;
        uint32_t *cencs = calloc(ne + 1, 4);
        c.modes_ptr = (uintptr_t)modes;
        if (!nm && !probe) { c.count_modes = 1; c.modes_ptr = (uintptr_t)&dummy; }   /* 0 would probe it now */
        c.encoders_ptr = (uintptr_t)cencs;
        c.count_props = 0; c.props_ptr = 0; c.prop_values_ptr = 0;
        if ((nm && !modes) || !cencs || xioctl(fd, DRM_IOCTL_MODE_GETCONNECTOR, &c)) { free(modes); free(cencs); continue; }
        if (c.count_modes < nm) nm = c.count_modes;      /* the list can shrink between the two calls */
        if (c.count_encoders < ne) ne = c.count_encoders;
        o->id = c.connector_id;
        o->type = c.connector_type;
        o->type_id = c.connector_type_id;
        /* a non-desktop connector (a VR headset) counts as not connected: no head, no Settings choice, no mirror
         * ever lights it; only a lease the person allowed does (kms_lease_objects, wl/drmlease.c) */
        o->non_desktop = c.connection == 1 && drm_conn_non_desktop(fd, c.connector_id);
        o->connected = c.connection == 1 && !o->non_desktop;
        o->mm_w = c.mm_width;
        o->mm_h = c.mm_height;
        o->modes = modes;
        o->nmodes = (int)nm;
        o->current_crtc = 0;
        if (c.encoder_id) {
            struct drm_mode_get_encoder e = { .encoder_id = c.encoder_id };
            if (!xioctl(fd, DRM_IOCTL_MODE_GETENCODER, &e)) o->current_crtc = e.crtc_id;
        }
        for (uint32_t e_i = 0; e_i < ne; e_i++) {
            struct drm_mode_get_encoder e = { .encoder_id = cencs[e_i] };
            if (xioctl(fd, DRM_IOCTL_MODE_GETENCODER, &e)) continue;
            for (uint32_t j = 0; j < res.count_crtcs && j < 32; j++)
                if (e.possible_crtcs & (1u << j)) o->possible_crtcs |= 1u << j;
        }
        free(cencs);
        if (o->connected || o->non_desktop) read_edid(fd, o->id, o);
        n++;
    }
out:
    free(conns); free(crtcs); free(encs); free(fbs);
    return n;
}

void kms_outputs_free(KmsOutput *o, int n) {
    for (int i = 0; i < n; i++) { free(o[i].modes); free(o[i].edid); o[i].modes = NULL; o[i].edid = NULL; }
}

uint32_t kms_unused_crtc(const KmsOutput *o, int n, int i, const uint32_t *keep, int nkeep) {
    if (!o[i].connected || !o[i].current_crtc) return 0;
    for (int j = 0; j < nkeep; j++) {
        if (keep[j] == o[i].id) return 0;
        for (int k = 0; k < n; k++) if (o[k].id == keep[j] && o[k].current_crtc == o[i].current_crtc) return 0;
    }
    return o[i].current_crtc;
}

void kms_off_unused(int fd, const KmsOutput *o, int n, const uint32_t *keep, int nkeep) {
    uint32_t crtcs[32];
    struct drm_mode_card_res res = { .crtc_id_ptr = (uintptr_t)crtcs, .count_crtcs = 32 };
    int read = 0;
    for (int i = 0; i < n; i++) {
        uint32_t crtc = kms_unused_crtc(o, n, i, keep, nkeep);
        if (!crtc) continue;
        if (!read++ && (xioctl(fd, DRM_IOCTL_MODE_GETRESOURCES, &res) || res.count_crtcs > 32)) return;
        for (uint32_t j = 0; j < res.count_crtcs; j++) {
            if (crtcs[j] != crtc || ((busy_crtcs | leased_crtcs) >> j & 1)) continue;
            struct drm_mode_crtc off = { .crtc_id = crtc };
            int r = xioctl(fd, DRM_IOCTL_MODE_SETCRTC, &off);
            fprintf(stderr, "kms: connector %u was left lit and isn't used: %s\n", o[i].id, r ? strerror(errno) : "off");
        }
    }
}

/* CRTC id (and index) able to drive `conn`: the one it already has, else `prefer` if possible,
 * else the first free in possible_crtcs. CRTCs of other heads (busy_crtcs, except `mine`) are
 * skipped. 0 if none. */
static uint32_t crtc_for(int fd, const KmsOutput *o, uint32_t prefer, int *index, int mine) {
    struct drm_mode_card_res res = {0};
    if (xioctl(fd, DRM_IOCTL_MODE_GETRESOURCES, &res) || !res.count_crtcs) return 0;
    uint32_t *crtcs = calloc(res.count_crtcs, 4);
    if (!crtcs) return 0;
    struct drm_mode_card_res r2 = { .crtc_id_ptr = (uintptr_t)crtcs, .count_crtcs = res.count_crtcs };
    uint32_t got = 0;
    if (!xioctl(fd, DRM_IOCTL_MODE_GETRESOURCES, &r2)) {
        uint32_t n = r2.count_crtcs < res.count_crtcs ? r2.count_crtcs : res.count_crtcs;
        uint32_t want[3] = { o->current_crtc, prefer, 0 };
        uint32_t busy = (busy_crtcs & ~(mine >= 0 ? 1u << mine : 0)) | leased_crtcs;
        for (int w = 0; w < 2 && !got; w++)
            for (uint32_t j = 0; j < n && j < 32 && want[w]; j++)
                if (crtcs[j] == want[w] && (o->possible_crtcs >> j & 1) && !(busy >> j & 1)) { got = crtcs[j]; *index = (int)j; }
        for (uint32_t j = 0; j < n && j < 32 && !got; j++)
            if ((o->possible_crtcs >> j & 1) && !(busy >> j & 1)) { got = crtcs[j]; *index = (int)j; }
    }
    free(crtcs);
    return got;
}

/* Picks a connected connector and its mode (Settings' choice through the picker, else the first
 * connected one with its preferred mode) and a CRTC that can drive it. */
static int pick_output(Kms *k) {
    KmsOutput outs[KMS_MAX_OUTPUTS];
    int n = kms_outputs(k->fd, outs, KMS_MAX_OUTPUTS), sel = -1, ret = -1;
    struct drm_mode_modeinfo mode;
    if (picker && picker(outs, n, &sel, &mode) == 0 && sel >= 0 && sel < n && outs[sel].connected) {
        /* the picker's choice */
    } else {
        sel = -1;
        for (int i = 0; i < n && sel < 0; i++) {
            if (!outs[i].connected || !outs[i].nmodes) continue;
            sel = i;
            mode = outs[i].modes[0];
            for (int m = 0; m < outs[i].nmodes; m++)
                if (outs[i].modes[m].type & DRM_MODE_TYPE_PREFERRED) { mode = outs[i].modes[m]; break; }
        }
    }
    int idx = 0;
    uint32_t crtc = sel >= 0 ? crtc_for(k->fd, &outs[sel], 0, &idx, -1) : 0;
    if (crtc) {
        k->conn_id = outs[sel].id;
        k->crtc_id = crtc;
        k->crtc_index = idx;
        k->mode = mode;
        k->width = mode.hdisplay;
        k->height = mode.vdisplay;
        ret = 0;
    }
    kms_outputs_free(outs, n);
    if (ret) fprintf(stderr, "kms: no monitor connected\n");
    return ret;
}

/* ---- primary plane formats (IN_FORMATS) ---- */

#define PLANE_TYPE_PRIMARY 1        /* the kernel's enum drm_plane_type (not in the uapi) */

/* Value (and property id) of property `name` of a KMS object. 0 if found. */
int kms_obj_prop(int fd, uint32_t obj, uint32_t type, const char *name, uint64_t *val, uint32_t *prop_id) {
    struct drm_mode_obj_get_properties op = { .obj_id = obj, .obj_type = type };
    if (xioctl(fd, DRM_IOCTL_MODE_OBJ_GETPROPERTIES, &op) || !op.count_props) return -1;
    uint32_t ids[64], n = op.count_props > 64 ? 64 : op.count_props;
    uint64_t vals[64];
    op.count_props = n;
    op.props_ptr = (uintptr_t)ids;
    op.prop_values_ptr = (uintptr_t)vals;
    if (xioctl(fd, DRM_IOCTL_MODE_OBJ_GETPROPERTIES, &op)) return -1;
    if (op.count_props < n) n = op.count_props;
    for (uint32_t i = 0; i < n; i++) {
        struct drm_mode_get_property pr = { .prop_id = ids[i] };
        if (xioctl(fd, DRM_IOCTL_MODE_GETPROPERTY, &pr)) continue;
        pr.name[DRM_PROP_NAME_LEN - 1] = 0;
        if (!strcmp(pr.name, name)) { *val = vals[i]; if (prop_id) *prop_id = ids[i]; return 0; }
    }
    return -1;
}
static int obj_prop(int fd, uint32_t obj, uint32_t type, const char *name, uint64_t *val) { return kms_obj_prop(fd, obj, type, name, val, NULL); }

static int rgb32(uint32_t f) {
    return f == DRM_FORMAT_XRGB8888 || f == DRM_FORMAT_ARGB8888 || f == DRM_FORMAT_XBGR8888 || f == DRM_FORMAT_ABGR8888;
}

/* Reads the IN_FORMATS blob (struct drm_format_modifier_blob) and keeps the 32-bit RGB pairs. */
static void parse_in_formats(Kms *k, uint32_t blob_id) {
    struct drm_mode_get_blob gb = { .blob_id = blob_id };
    if (xioctl(k->fd, DRM_IOCTL_MODE_GETPROPBLOB, &gb) || gb.length < sizeof(struct drm_format_modifier_blob) || gb.length > (1u << 20)) return;
    uint8_t *d = malloc(gb.length);
    if (!d) return;
    gb.data = (uintptr_t)d;
    if (xioctl(k->fd, DRM_IOCTL_MODE_GETPROPBLOB, &gb)) { free(d); return; }
    struct drm_format_modifier_blob h;
    memcpy(&h, d, sizeof h);
    uint64_t len = gb.length;
    if ((uint64_t)h.formats_offset + (uint64_t)h.count_formats * 4 > len ||
        (uint64_t)h.modifiers_offset + (uint64_t)h.count_modifiers * sizeof(struct drm_format_modifier) > len) { free(d); return; }
    k->nscan = 0;
    for (uint32_t m = 0; m < h.count_modifiers; m++) {
        struct drm_format_modifier fm;
        memcpy(&fm, d + h.modifiers_offset + (size_t)m * sizeof fm, sizeof fm);
        for (int b = 0; b < 64; b++) {
            if (!(fm.formats >> b & 1)) continue;
            uint64_t idx = (uint64_t)fm.offset + (uint64_t)b;
            if (idx >= h.count_formats) break;
            uint32_t f;
            memcpy(&f, d + h.formats_offset + idx * 4, 4);
            if (!rgb32(f) || k->nscan >= (int)(sizeof k->scan / sizeof k->scan[0])) continue;
            k->scan[k->nscan].fourcc = f;
            k->scan[k->nscan].modifier = fm.modifier;
            k->nscan++;
        }
    }
    k->scan_known = 1;
    free(d);
}

/* Finds the CRTC's primary plane and what it accepts. Without IN_FORMATS (old drivers)
 * scan_known stays 0 and direct scanout is tried with ADDFB2 as before. */
static void read_scanout_formats(Kms *k) {
    struct drm_version v;
    memset(&v, 0, sizeof v);
    v.name = k->driver;
    v.name_len = sizeof k->driver - 1;
    if (xioctl(k->fd, DRM_IOCTL_VERSION, &v)) snprintf(k->driver, sizeof k->driver, "?");
    else k->driver[v.name_len < sizeof k->driver - 1 ? v.name_len : sizeof k->driver - 1] = 0;
    struct drm_set_client_cap cap = { .capability = DRM_CLIENT_CAP_UNIVERSAL_PLANES, .value = 1 };
    if (xioctl(k->fd, DRM_IOCTL_SET_CLIENT_CAP, &cap)) return;
    struct drm_mode_get_plane_res pr = {0};
    if (xioctl(k->fd, DRM_IOCTL_MODE_GETPLANERESOURCES, &pr) || !pr.count_planes) return;
    uint32_t planes[64], np = pr.count_planes > 64 ? 64 : pr.count_planes;
    pr.count_planes = np;
    pr.plane_id_ptr = (uintptr_t)planes;
    if (xioctl(k->fd, DRM_IOCTL_MODE_GETPLANERESOURCES, &pr)) return;
    if (pr.count_planes < np) np = pr.count_planes;
    for (uint32_t i = 0; i < np; i++) {
        struct drm_mode_get_plane gp = { .plane_id = planes[i] };
        if (xioctl(k->fd, DRM_IOCTL_MODE_GETPLANE, &gp) || !(gp.possible_crtcs >> k->crtc_index & 1)) continue;
        uint64_t type = 0, blob = 0;
        if (obj_prop(k->fd, planes[i], DRM_MODE_OBJECT_PLANE, "type", &type) || type != PLANE_TYPE_PRIMARY) continue;
        if (!obj_prop(k->fd, planes[i], DRM_MODE_OBJECT_PLANE, "IN_FORMATS", &blob) && blob) parse_in_formats(k, (uint32_t)blob);
        break;
    }
    if (!k->scan_known) { fprintf(stderr, "kms: card %s, the primary plane reports no modifiers\n", k->driver); return; }
    fprintf(stderr, "kms: card %s, XRGB8888 on the primary plane with modifiers:", k->driver);
    for (int i = 0; i < k->nscan; i++)
        if (k->scan[i].fourcc == DRM_FORMAT_XRGB8888) fprintf(stderr, " 0x%llx", (unsigned long long)k->scan[i].modifier);
    fputc('\n', stderr);
}

/* A lease's objects (kms.h): the connector, a CRTC no head drives or that is leased already (busy_crtcs, leased_crtcs,
 * avoid), and that CRTC's primary plane (UNIVERSAL_PLANES is set on the card's fd by read_scanout_formats; with it the
 * kernel wants the plane named). */
int kms_lease_objects(int fd, const KmsOutput *o, uint32_t avoid, uint32_t objs[3], uint32_t *crtc_bit) {
    if (!o || !o->non_desktop) return -1;
    struct drm_mode_card_res res = {0};
    if (xioctl(fd, DRM_IOCTL_MODE_GETRESOURCES, &res) || !res.count_crtcs) return -1;
    uint32_t crtcs[32], nc = res.count_crtcs > 32 ? 32 : res.count_crtcs;
    struct drm_mode_card_res r2 = { .crtc_id_ptr = (uintptr_t)crtcs, .count_crtcs = nc };
    if (xioctl(fd, DRM_IOCTL_MODE_GETRESOURCES, &r2)) return -1;
    if (r2.count_crtcs < nc) nc = r2.count_crtcs;
    uint32_t busy = busy_crtcs | leased_crtcs | avoid;
    struct drm_mode_get_plane_res pr = {0};
    if (xioctl(fd, DRM_IOCTL_MODE_GETPLANERESOURCES, &pr) || !pr.count_planes) return -1;
    uint32_t planes[64], np = pr.count_planes > 64 ? 64 : pr.count_planes;
    pr.count_planes = np;
    pr.plane_id_ptr = (uintptr_t)planes;
    if (xioctl(fd, DRM_IOCTL_MODE_GETPLANERESOURCES, &pr)) return -1;
    if (pr.count_planes < np) np = pr.count_planes;
    for (uint32_t j = 0; j < nc; j++) {
        if (!(o->possible_crtcs >> j & 1) || (busy >> j & 1)) continue;
        for (uint32_t i = 0; i < np; i++) {
            struct drm_mode_get_plane gp = { .plane_id = planes[i] };
            uint64_t type = 0;
            if (xioctl(fd, DRM_IOCTL_MODE_GETPLANE, &gp) || !(gp.possible_crtcs >> j & 1)) continue;
            if (gp.crtc_id && gp.crtc_id != crtcs[j]) continue;        /* a plane another CRTC shows now */
            if (obj_prop(fd, planes[i], DRM_MODE_OBJECT_PLANE, "type", &type) || type != PLANE_TYPE_PRIMARY) continue;
            objs[0] = o->id;
            objs[1] = crtcs[j];
            objs[2] = planes[i];
            *crtc_bit = 1u << j;
            return 0;
        }
    }
    return -1;
}

int kms_scanout_ok(const Kms *k, uint32_t fourcc, uint64_t modifier) {
    if (!k->scan_known) return 1;
    uint64_t m = modifier == DRM_FORMAT_MOD_INVALID ? DRM_FORMAT_MOD_LINEAR : modifier;
    for (int i = 0; i < k->nscan; i++)
        if (k->scan[i].fourcc == fourcc && k->scan[i].modifier == m) return 1;
    return 0;
}

/* Does the driver flip without waiting for vblank when asked (DRM_MODE_PAGE_FLIP_ASYNC on the legacy ioctl)? */
static int async_flip_cap(int fd) {
    struct drm_get_cap c = { .capability = DRM_CAP_ASYNC_PAGE_FLIP };
    return !xioctl(fd, DRM_IOCTL_GET_CAP, &c) && c.value;
}

static int kms_setup(Kms *k, int keep) {
    if (pick_output(k)) return -1;
    read_scanout_formats(k);
    k->async_cap = async_flip_cap(k->fd);
    k->saved.crtc_id = k->crtc_id;
    xioctl(k->fd, DRM_IOCTL_MODE_GETCRTC, &k->saved);
    if (create_buffer(k, &k->buf[0]) || create_buffer(k, &k->buf[1])) return -1;
    /* the first frame in black (not what the previous session left) */
    memset(k->buf[0].map, 0, k->buf[0].size);
    memset(k->buf[1].map, 0, k->buf[1].size);
    k->front = 0;
    if (keep) {
        /* the boot splash stays on the screen until our first frame (the modeset is done there) */
        k->modeset_pending = 1;
    } else {
        struct drm_mode_crtc set = {
            .crtc_id = k->crtc_id, .fb_id = k->buf[0].fb_id,
            .set_connectors_ptr = (uintptr_t)&k->conn_id, .count_connectors = 1,
            .mode = k->mode, .mode_valid = 1,
        };
        if (xioctl(k->fd, DRM_IOCTL_MODE_SETCRTC, &set)) { perror("SETCRTC"); return -1; }
        k->presented = 1;
    }
    busy_crtcs |= 1u << k->crtc_index;
    fprintf(stderr, "kms: %ux%u@%u on connector %u, crtc %u\n",
            k->width, k->height, k->mode.vrefresh, k->conn_id, k->crtc_id);
    return 0;
}

int kms_head_open(Kms *k, int fd, uint32_t conn_id, const struct drm_mode_modeinfo *mode) {
    memset(k, 0, sizeof *k);
    k->fd = fd;
    k->shared = 1;
    k->borrowed = 1;
    KmsOutput outs[KMS_MAX_OUTPUTS];
    int n = kms_outputs(fd, outs, KMS_MAX_OUTPUTS), sel = -1, idx = 0;
    for (int i = 0; i < n; i++) if (outs[i].id == conn_id && outs[i].connected) sel = i;
    uint32_t crtc = sel >= 0 ? crtc_for(fd, &outs[sel], 0, &idx, -1) : 0;
    kms_outputs_free(outs, n);
    if (!crtc) { fprintf(stderr, "kms: no free CRTC for connector %u\n", conn_id); k->fd = -1; return -1; }
    k->conn_id = conn_id;
    k->crtc_id = crtc;
    k->crtc_index = idx;
    k->mode = *mode;
    k->width = mode->hdisplay;
    k->height = mode->vdisplay;
    read_scanout_formats(k);
    k->async_cap = async_flip_cap(fd);
    k->saved.crtc_id = k->crtc_id;
    xioctl(fd, DRM_IOCTL_MODE_GETCRTC, &k->saved);
    if (create_buffer(k, &k->buf[0]) || create_buffer(k, &k->buf[1])) { kms_close(k); return -1; }
    struct drm_mode_crtc set = { .crtc_id = k->crtc_id, .fb_id = k->buf[0].fb_id,
        .set_connectors_ptr = (uintptr_t)&k->conn_id, .count_connectors = 1, .mode = k->mode, .mode_valid = 1 };
    if (xioctl(fd, DRM_IOCTL_MODE_SETCRTC, &set)) { perror("kms: SETCRTC (second display)"); kms_close(k); return -1; }
    busy_crtcs |= 1u << k->crtc_index;
    fprintf(stderr, "kms: display %ux%u@%u on connector %u, crtc %u\n", k->width, k->height, k->mode.vrefresh, conn_id, crtc);
    return 0;
}

int kms_open(Kms *k, const char *path) {
    memset(k, 0, sizeof *k);
    k->fd = open(path, O_RDWR | O_CLOEXEC);
    if (k->fd < 0) { perror(path); return -1; }
    if (xioctl(k->fd, DRM_IOCTL_SET_MASTER, NULL))
        fprintf(stderr, "kms: warning, we are not DRM master (%s)\n", strerror(errno));
    if (kms_setup(k, 0)) { kms_close(k); return -1; }
    return 0;
}

int kms_attach(Kms *k, int fd, int keep) {
    memset(k, 0, sizeof *k);
    k->fd = fd;
    k->borrowed = 1;
    if (kms_setup(k, keep)) { kms_close(k); return -1; }
    return 0;
}

/* ---- the modeset after a dropped flip, on a thread (kms.h) ---- */
enum { RC_RUNNING = 1, RC_OK, RC_FAILED, RC_ORPHAN };
struct recover {
    int fd, state;              /* state: __atomic; the thread's answer, or RC_ORPHAN when nobody waits any more */
    uint32_t conn_id;
    struct drm_mode_crtc set;
};
static int recover_running;     /* __atomic */
#ifdef KMS_TEST
int (*kms_test_setcrtc)(int fd, struct drm_mode_crtc *set);
#endif

static void *recover_thread(void *arg) {
    struct recover *r = arg;
    r->set.set_connectors_ptr = (uintptr_t)&r->conn_id;
#ifdef KMS_TEST
    int bad = kms_test_setcrtc ? kms_test_setcrtc(r->fd, &r->set) : xioctl(r->fd, DRM_IOCTL_MODE_SETCRTC, &r->set);
#else
    int bad = xioctl(r->fd, DRM_IOCTL_MODE_SETCRTC, &r->set);
#endif
    int want = RC_RUNNING;
    __atomic_sub_fetch(&recover_running, 1, __ATOMIC_SEQ_CST);
    if (!__atomic_compare_exchange_n(&r->state, &want, bad ? RC_FAILED : RC_OK, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST))
        free(r);                /* orphaned (kms_close): the answer is nobody's */
    return NULL;
}

int kms_recover_busy(void) { return __atomic_load_n(&recover_running, __ATOMIC_SEQ_CST); }

/* the modeset done (ok) or failed: as a flip's event would, or as kms_flip_abandon does */
static void recover_finish(Kms *k, int ok) {
    struct recover *r = k->recover;
    k->recover = NULL;
    free(r);
    k->flip_pending = 0;
    k->flip_ns = kms_now_ns();
    k->flip_seq++;
    if (ok) { k->modeset_pending = 0; k->presented = 1; k->recover_bg = 0; }
    else fprintf(stderr, "lord-server: kms: the modeset after a dropped page flip failed; the next frame tries again\n");
    if (k->custom) { if (k->on_flip) k->on_flip(k->recover_data); }
    else if (ok) k->front = k->recover_back;
}

void kms_recover_poll(Kms *k) {
    struct recover *r = k->recover;
    if (!r) return;
    int st = __atomic_load_n(&r->state, __ATOMIC_SEQ_CST);
    if (st == RC_OK || st == RC_FAILED) recover_finish(k, st == RC_OK);
}

/* 0 shown now, 1 still running (a flip pending until kms_recover_poll), -1 not started or failed at once */
static int recover_modeset(Kms *k, uint32_t fb, void *data, int back) {
    if (k->recover) return 1;   /* one at a time (callers see flip_pending first) */
    struct recover *r = calloc(1, sizeof *r);
    if (!r) return -1;
    r->fd = k->fd;
    r->conn_id = k->conn_id;
    r->state = RC_RUNNING;
    r->set = (struct drm_mode_crtc){ .crtc_id = k->crtc_id, .fb_id = fb, .count_connectors = 1, .mode = k->mode, .mode_valid = 1 };
    pthread_t th;
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&at, 64 * 1024);
    sigset_t all, old;
    sigfillset(&all);
    pthread_sigmask(SIG_BLOCK, &all, &old);             /* signals stay with the main thread */
    __atomic_add_fetch(&recover_running, 1, __ATOMIC_SEQ_CST);
    int e = pthread_create(&th, &at, recover_thread, r);
    pthread_sigmask(SIG_SETMASK, &old, NULL);
    pthread_attr_destroy(&at);
    if (e) { __atomic_sub_fetch(&recover_running, 1, __ATOMIC_SEQ_CST); free(r); return -1; }
    k->recover = r;
    k->recover_data = data;
    k->recover_back = back;
    k->flip_pending = 1;
    k->flip_async = 0;
    k->flip_submit_ns = kms_now_ns();
    for (int ms = 0; ms < KMS_RECOVER_WAIT_MS; ms++) {
        int st = __atomic_load_n(&r->state, __ATOMIC_SEQ_CST);
        if (st != RC_RUNNING) {
            k->recover = NULL;
            free(r);
            k->flip_pending = 0;
            if (st == RC_FAILED) return -1;
            k->modeset_pending = 0;
            k->presented = 1;
            k->recover_bg = 0;
            return 0;
        }
        struct timespec t = { 0, 1000000 };
        nanosleep(&t, NULL);
    }
    fprintf(stderr, "lord-server: kms: the modeset after a dropped page flip is taking over %d ms; the desktop goes on meanwhile\n",
            KMS_RECOVER_WAIT_MS);
    return 1;
}

void kms_close(Kms *k) {
    if (k->recover) {                          /* a recovery modeset still running: its thread frees it */
        struct recover *r = k->recover;
        int want = RC_RUNNING;
        if (!__atomic_compare_exchange_n(&r->state, &want, RC_ORPHAN, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) free(r);
        k->recover = NULL;
    }
    if (k->fd <= 0) return;
    if (k->crtc_id) busy_crtcs &= ~(1u << k->crtc_index);
    if (k->cursor_handle) {
        struct drm_mode_cursor2 c = { .flags = DRM_MODE_CURSOR_BO, .crtc_id = k->crtc_id };
        xioctl(k->fd, DRM_IOCTL_MODE_CURSOR2, &c);
        if (k->cursor_map) munmap(k->cursor_map, k->cursor_size);
        struct drm_mode_destroy_dumb d = { .handle = k->cursor_handle };
        xioctl(k->fd, DRM_IOCTL_MODE_DESTROY_DUMB, &d);
        k->cursor_handle = 0;
    }
    if (k->saved.mode_valid && k->saved.fb_id && !k->borrowed) {
        struct drm_mode_crtc r = k->saved;
        r.set_connectors_ptr = (uintptr_t)&k->conn_id;
        r.count_connectors = 1;
        xioctl(k->fd, DRM_IOCTL_MODE_SETCRTC, &r);
    }
    /* borrowed (kms_attach): the next one to show puts up its frame; lord-sessiond handles
     * master. The dumb buffers are destroyed after another one took the screen. */
    if (k->shared && k->crtc_id) {             /* a second display: its CRTC stops scanning out */
        struct drm_mode_crtc off = { .crtc_id = k->crtc_id };
        xioctl(k->fd, DRM_IOCTL_MODE_SETCRTC, &off);
    }
    destroy_buffer(k, &k->buf[0]);
    destroy_buffer(k, &k->buf[1]);
    if (k->shared) { k->fd = -1; return; }     /* the fd belongs to the main head */
    if (!k->borrowed) xioctl(k->fd, DRM_IOCTL_DROP_MASTER, NULL);
    close(k->fd);
    k->fd = -1;
}

KmsBuffer *kms_back(Kms *k) { return &k->buf[k->front ^ 1]; }

int kms_flip(Kms *k) {
    int back = k->front ^ 1;
    if (k->modeset_pending && k->recover_bg) {      /* after a dropped flip: on a thread, bounded (kms.h) */
        int r = recover_modeset(k, k->buf[back].fb_id, NULL, back);
        if (r < 0) { perror("SETCRTC"); return -1; }
        if (!r) k->front = back;
        return 0;
    }
    if (k->modeset_pending) {               /* the first frame after the boot splash: modeset */
        if (kms_set_fb(k, k->buf[back].fb_id)) { perror("SETCRTC"); return -1; }
        k->front = back;
        return 0;
    }
    struct drm_mode_crtc_page_flip pf = {
        .crtc_id = k->crtc_id, .fb_id = k->buf[back].fb_id,
        .flags = DRM_MODE_PAGE_FLIP_EVENT,
    };
    if (xioctl(k->fd, DRM_IOCTL_MODE_PAGE_FLIP, &pf) == 0) {
        k->flip_pending = 1;
        k->flip_async = 0;
        k->flip_submit_ns = kms_now_ns();
        return 0;
    }
    /* Synchronous fallback if the driver does not support page flip. */
    struct drm_mode_crtc set = {
        .crtc_id = k->crtc_id, .fb_id = k->buf[back].fb_id,
        .set_connectors_ptr = (uintptr_t)&k->conn_id, .count_connectors = 1,
        .mode = k->mode, .mode_valid = 1,
    };
    if (xioctl(k->fd, DRM_IOCTL_MODE_SETCRTC, &set)) { perror("SETCRTC"); return -1; }
    k->front = back;
    return 0;
}

void kms_dispatch(Kms *k) { kms_dispatch_heads(&k, 1); }

/* Flip events of every head on the card's fd, routed by CRTC (drm_event_vblank.crtc_id, Linux
 * 4.12+; without it the first head waiting for a flip takes it). */
void kms_dispatch_heads(Kms **heads, int nh) {
    if (nh < 1 || heads[0]->fd < 0) return;
    /* aligned: events carry 64-bit fields (user_data) and are read with a cast */
    char buf[1024] __attribute__((aligned(8)));
    ssize_t n = read(heads[0]->fd, buf, sizeof buf);
    for (ssize_t off = 0; n > 0 && off + (ssize_t)sizeof(struct drm_event) <= n;) {
        struct drm_event *e = (struct drm_event *)(buf + off);
        Kms *k = NULL;
        if (e->type == DRM_EVENT_FLIP_COMPLETE && e->length >= sizeof(struct drm_event_vblank)) {
            const struct drm_event_vblank *v = (const struct drm_event_vblank *)e;
            for (int i = 0; i < nh && !k; i++) if (v->crtc_id && heads[i]->crtc_id == v->crtc_id) k = heads[i];
            for (int i = 0; i < nh && !k; i++) if (heads[i]->flip_pending) k = heads[i];
        }
        if (!k) { if (e->length == 0) break; off += e->length; continue; }
        if (e->type == DRM_EVENT_FLIP_COMPLETE && e->length >= sizeof(struct drm_event_vblank)) {
            const struct drm_event_vblank *v = (const struct drm_event_vblank *)e;
            k->flip_ns = (uint64_t)v->tv_sec * 1000000000ull + (uint64_t)v->tv_usec * 1000ull;
            k->flip_seq = v->sequence;
        }
        if (e->type == DRM_EVENT_FLIP_COMPLETE && k->flip_pending) {
            k->flip_pending = 0;
            if (k->custom) {
                const struct drm_event_vblank *v = (const struct drm_event_vblank *)e;
                if (k->on_flip) k->on_flip((void *)(uintptr_t)v->user_data);
            } else k->front ^= 1;
        }
        if (e->length == 0) break;
        off += e->length;
    }
}

/* ---- our own framebuffers (GPU and direct scanout) ---- */

int kms_add_fb2(Kms *k, uint32_t w, uint32_t h, uint32_t fourcc, const uint32_t handles[4],
                const uint32_t pitches[4], const uint32_t offsets[4], uint64_t modifier, uint32_t *fb) {
    struct drm_mode_fb_cmd2 f = { .width = w, .height = h, .pixel_format = fourcc };
    for (int i = 0; i < 4; i++) {
        f.handles[i] = handles[i];
        f.pitches[i] = pitches[i];
        f.offsets[i] = offsets[i];
        if (handles[i] && modifier != DRM_FORMAT_MOD_INVALID) f.modifier[i] = modifier;
    }
    if (modifier != DRM_FORMAT_MOD_INVALID) f.flags = DRM_MODE_FB_MODIFIERS;
    if (xioctl(k->fd, DRM_IOCTL_MODE_ADDFB2, &f)) return -1;
    *fb = f.fb_id;
    return 0;
}

void kms_rm_fb(Kms *k, uint32_t fb) { if (fb) xioctl(k->fd, DRM_IOCTL_MODE_RMFB, &fb); }

int kms_set_fb(Kms *k, uint32_t fb) {
    struct drm_mode_crtc set = {
        .crtc_id = k->crtc_id, .fb_id = fb,
        .set_connectors_ptr = (uintptr_t)&k->conn_id, .count_connectors = 1,
        .mode = k->mode, .mode_valid = 1,
    };
    if (xioctl(k->fd, DRM_IOCTL_MODE_SETCRTC, &set)) return -1;
    k->modeset_pending = 0;
    k->presented = 1;
    return 0;
}

int kms_flip_fb(Kms *k, uint32_t fb, void *data) {
    struct drm_mode_crtc_page_flip pf = {
        .crtc_id = k->crtc_id, .fb_id = fb, .flags = DRM_MODE_PAGE_FLIP_EVENT, .user_data = (uintptr_t)data,
    };
    k->custom = 1;
    k->flip_data = data;
    int async = k->async_next && k->async_cap && !k->modeset_pending;
    k->async_next = 0;
    /* a torn flip the driver refuses (amdgpu: a buffer of another format, modifier or pitch than the one shown, as the
     * first one after a composed frame) goes at vblank instead */
    if (async) {
        pf.flags |= DRM_MODE_PAGE_FLIP_ASYNC;
        if (xioctl(k->fd, DRM_IOCTL_MODE_PAGE_FLIP, &pf) == 0) { k->flip_async = k->flip_pending = 1; k->flip_submit_ns = kms_now_ns(); return 0; }
        pf.flags &= ~(uint32_t)DRM_MODE_PAGE_FLIP_ASYNC;
    }
    k->flip_async = 0;
    if (!k->modeset_pending && xioctl(k->fd, DRM_IOCTL_MODE_PAGE_FLIP, &pf) == 0) { k->flip_pending = 1; k->flip_submit_ns = kms_now_ns(); return 0; }
    /* after a dropped flip: the modeset on a thread, bounded (kms.h) */
    if (k->modeset_pending && k->recover_bg) {
        int r = recover_modeset(k, fb, data, 0);
        if (r) return r < 0 ? -1 : 0;
        struct timespec t;
        clock_gettime(CLOCK_MONOTONIC, &t);
        k->flip_ns = (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
        k->flip_seq++;
        if (k->on_flip) k->on_flip(data);
        return 0;
    }
    /* no page flip: synchronous modeset and notify right away */
    if (kms_set_fb(k, fb)) return -1;
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    k->flip_ns = (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
    k->flip_seq++;
    if (k->on_flip) k->on_flip(data);
    return 0;
}

int kms_flip_stuck(const Kms *k, uint64_t now_ns, uint64_t limit_ns) {
    return !k->recover && k->flip_pending && k->flip_submit_ns && now_ns > k->flip_submit_ns + limit_ns;
}

void kms_flip_abandon(Kms *k) {
    if (!k->flip_pending || k->recover) return;     /* the recovery's own modeset is never dropped */
    k->flip_pending = 0;
    k->flip_async = 0;
    k->flip_ns = kms_now_ns();
    k->flip_seq++;
    if (k->custom) { if (k->on_flip) k->on_flip(k->flip_data); }
    else k->front ^= 1;
    k->modeset_pending = 1;
    k->recover_bg = 1;
}

/* when a flip pending may be dropped: past its limit, and past the grace after displays that were off came back */
static uint64_t flip_watch_at(const Kms *k, uint64_t lit_ns, uint64_t limit_ns, uint64_t grace_ns) {
    uint64_t at = k->flip_submit_ns + limit_ns + 1;
    if (lit_ns > k->flip_submit_ns && lit_ns + grace_ns > at) at = lit_ns + grace_ns;
    return at;
}

uint64_t kms_flip_watch_due(const KmsFlipWatch *w, const Kms *k, int on, int dark, uint64_t lit_ns, uint64_t limit_ns, uint64_t grace_ns) {
    if (!on || dark || !k->flip_pending || k->recover || !k->flip_submit_ns || w->tried == k->flip_submit_ns) return 0;
    return flip_watch_at(k, lit_ns, limit_ns, grace_ns);
}

int kms_flip_watch(KmsFlipWatch *w, Kms *k, int on, int dark, uint64_t now_ns, uint64_t lit_ns, uint64_t limit_ns, uint64_t grace_ns,
                   int *recovers, int max) {
    if (!on || !k->flip_pending) { w->told = w->tried = 0; return 0; }
    if (!kms_flip_stuck(k, now_ns, limit_ns)) return 0;
    int r = 0;
    if (w->told != k->flip_submit_ns) { w->told = k->flip_submit_ns; r |= KMS_FW_SAY; }
    if (dark || w->tried == k->flip_submit_ns || now_ns < flip_watch_at(k, lit_ns, limit_ns, grace_ns)) return r;
    w->tried = k->flip_submit_ns;
    if (*recovers >= max) {
        if ((*recovers)++ == max) r |= KMS_FW_GIVEUP;
        return r;
    }
    (*recovers)++;
    kms_flip_abandon(k);
    return r | KMS_FW_RECOVER;
}

/* ---- hardware cursor ---- */

/* The cursor plane's size: the driver's DRM_CAP_CURSOR_WIDTH/HEIGHT (64 when it doesn't say). Some
 * drivers scan the plane at that size whatever the ioctl says: amdgpu on a Radeon RX 580 (cap 128) read a
 * 64×64 buffer as 128×128, squashing the arrow and showing colored stripes from past the buffer below it. */
static uint32_t cursor_cap(int fd, uint64_t cap) {
    struct drm_get_cap c = { .capability = cap };
    if (xioctl(fd, DRM_IOCTL_GET_CAP, &c) || c.value < 64) return 64;
    return c.value > 256 ? 256 : (uint32_t)c.value;
}

int kms_cursor_image(Kms *k, const uint32_t *argb, int w, int h, int hot_x, int hot_y) {
    if (!k->cursor_handle) {
        uint32_t cw = cursor_cap(k->fd, DRM_CAP_CURSOR_WIDTH), ch = cursor_cap(k->fd, DRM_CAP_CURSOR_HEIGHT);
        struct drm_mode_create_dumb c = { .width = cw, .height = ch, .bpp = 32 };
        if (xioctl(k->fd, DRM_IOCTL_MODE_CREATE_DUMB, &c)) return -1;
        struct drm_mode_map_dumb m = { .handle = c.handle };
        void *map = xioctl(k->fd, DRM_IOCTL_MODE_MAP_DUMB, &m) ? MAP_FAILED
                  : mmap(NULL, c.size, PROT_READ | PROT_WRITE, MAP_SHARED, k->fd, m.offset);
        if (map == MAP_FAILED) {
            struct drm_mode_destroy_dumb d = { .handle = c.handle };
            xioctl(k->fd, DRM_IOCTL_MODE_DESTROY_DUMB, &d);
            return -1;
        }
        k->cursor_handle = c.handle;
        k->cursor_map = map;
        k->cursor_size = c.size;
        k->cursor_pitch = c.pitch / 4;
        k->cursor_w = cw;
        k->cursor_h = ch;
    }
    memset(k->cursor_map, 0, k->cursor_size);
    for (int y = 0; y < h && y < (int)k->cursor_h; y++)
        for (int x = 0; x < w && x < (int)k->cursor_w; x++) k->cursor_map[(size_t)y * k->cursor_pitch + x] = argb[(size_t)y * w + x];
    if (k->recover) return k->cursor_ok ? 0 : -1;  /* the CRTC is the recovery's (kms.h): the picture is in the buffer */
    struct drm_mode_cursor2 c = { .flags = DRM_MODE_CURSOR_BO, .crtc_id = k->crtc_id, .width = k->cursor_w, .height = k->cursor_h,
                                  .handle = k->cursor_handle, .hot_x = hot_x, .hot_y = hot_y };
    k->cursor_ok = xioctl(k->fd, DRM_IOCTL_MODE_CURSOR2, &c) == 0;
    k->cursor_visible = k->cursor_ok;
    return k->cursor_ok ? 0 : -1;
}

int kms_cursor_fits(const Kms *k, int w, int h) {
    return k->cursor_handle && w > 0 && h > 0 && (uint32_t)w <= k->cursor_w && (uint32_t)h <= k->cursor_h;
}

void kms_cursor_move(Kms *k, int x, int y) {
    if (!k->cursor_ok || !k->cursor_visible || k->recover) return;     /* the CRTC is the recovery's (kms.h) */
    struct drm_mode_cursor c = { .flags = DRM_MODE_CURSOR_MOVE, .crtc_id = k->crtc_id, .x = x, .y = y };
    xioctl(k->fd, DRM_IOCTL_MODE_CURSOR, &c);
}

void kms_cursor_show(Kms *k, int visible) {
    if (!k->cursor_ok || k->cursor_visible == visible || k->recover) return;
    struct drm_mode_cursor2 c = { .flags = DRM_MODE_CURSOR_BO, .crtc_id = k->crtc_id, .width = k->cursor_w, .height = k->cursor_h,
                                  .handle = visible ? k->cursor_handle : 0 };
    xioctl(k->fd, DRM_IOCTL_MODE_CURSOR2, &c);
    k->cursor_visible = visible;
}

/* ---- Settings → Displays: change the mode at runtime, gamma, DPMS ---- */

int kms_modeset(Kms *k, uint32_t conn_id, const struct drm_mode_modeinfo *mode) {
    if (k->fd < 0 || k->flip_pending) return -1;
    KmsOutput outs[KMS_MAX_OUTPUTS];
    int n = kms_outputs(k->fd, outs, KMS_MAX_OUTPUTS), sel = -1;
    for (int i = 0; i < n; i++) if (outs[i].id == conn_id && outs[i].connected) sel = i;
    int idx = k->crtc_index;
    uint32_t crtc = sel >= 0 ? crtc_for(k->fd, &outs[sel], k->crtc_id, &idx, k->crtc_id ? k->crtc_index : -1) : 0;
    kms_outputs_free(outs, n);
    if (!crtc) return -1;
    Kms old = *k;
    destroy_buffer(k, &k->buf[0]);
    destroy_buffer(k, &k->buf[1]);
    k->conn_id = conn_id;
    k->crtc_id = crtc;
    k->crtc_index = idx;
    k->mode = *mode;
    k->width = mode->hdisplay;
    k->height = mode->vdisplay;
    k->custom = 0;
    k->front = 0;
    int ok = create_buffer(k, &k->buf[0]) == 0 && create_buffer(k, &k->buf[1]) == 0;
    if (ok && crtc != old.crtc_id) {           /* the old CRTC stops scanning out */
        struct drm_mode_crtc off = { .crtc_id = old.crtc_id };
        xioctl(k->fd, DRM_IOCTL_MODE_SETCRTC, &off);
        busy_crtcs = (busy_crtcs & ~(1u << old.crtc_index)) | 1u << idx;
    }
    if (ok) {
        struct drm_mode_crtc set = { .crtc_id = k->crtc_id, .fb_id = k->buf[0].fb_id,
            .set_connectors_ptr = (uintptr_t)&k->conn_id, .count_connectors = 1, .mode = k->mode, .mode_valid = 1 };
        ok = xioctl(k->fd, DRM_IOCTL_MODE_SETCRTC, &set) == 0;
        if (!ok) perror("kms: SETCRTC (new mode)");
        else { k->modeset_pending = 0; k->presented = 1; }
    }
    if (!ok) {                                  /* back to the previous mode */
        destroy_buffer(k, &k->buf[0]);
        destroy_buffer(k, &k->buf[1]);
        k->conn_id = old.conn_id; k->crtc_id = old.crtc_id; k->crtc_index = old.crtc_index;
        k->mode = old.mode; k->width = old.width; k->height = old.height;
        if (create_buffer(k, &k->buf[0]) == 0 && create_buffer(k, &k->buf[1]) == 0) {
            struct drm_mode_crtc set = { .crtc_id = k->crtc_id, .fb_id = k->buf[0].fb_id,
                .set_connectors_ptr = (uintptr_t)&k->conn_id, .count_connectors = 1, .mode = k->mode, .mode_valid = 1 };
            xioctl(k->fd, DRM_IOCTL_MODE_SETCRTC, &set);
        }
        return -1;
    }
    if (crtc != old.crtc_id) { k->scan_known = 0; k->nscan = 0; read_scanout_formats(k); k->cursor_ok = 0; }
    fprintf(stderr, "kms: mode %ux%u@%u on connector %u, crtc %u\n", k->width, k->height, k->mode.vrefresh, k->conn_id, k->crtc_id);
    return 0;
}

int kms_gamma_size(Kms *k) {
    struct drm_mode_crtc c = { .crtc_id = k->crtc_id };
    if (k->fd < 0 || xioctl(k->fd, DRM_IOCTL_MODE_GETCRTC, &c)) return 0;
    return (int)c.gamma_size;
}

int kms_set_gamma(Kms *k, int n, const uint16_t *r, const uint16_t *g, const uint16_t *b) {
    struct drm_mode_crtc_lut l = { .crtc_id = k->crtc_id, .gamma_size = (uint32_t)n,
        .red = (uintptr_t)r, .green = (uintptr_t)g, .blue = (uintptr_t)b };
    return k->fd < 0 || n <= 0 ? -1 : xioctl(k->fd, DRM_IOCTL_MODE_SETGAMMA, &l);
}

int kms_dpms(Kms *k, int on) {
    uint64_t v = 0;
    uint32_t id = 0;
    if (k->fd < 0 || kms_obj_prop(k->fd, k->conn_id, DRM_MODE_OBJECT_CONNECTOR, "DPMS", &v, &id)) return -1;
    struct drm_mode_connector_set_property sp = { .value = on ? DRM_MODE_DPMS_ON : DRM_MODE_DPMS_OFF, .prop_id = id, .connector_id = k->conn_id };
    return xioctl(k->fd, DRM_IOCTL_MODE_SETPROPERTY, &sp);
}
