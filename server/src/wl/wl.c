/* wl.c — LordOS's own Wayland compositor: Linux apps (GTK, Qt, foot…) open as LordOS
 * windows. It only uses libwayland-server (it serializes the protocol; the dependency policy
 * allows it since M1) and the code wayland-scanner generates for xdg-shell and xdg-decoration.
 *
 * Globals: wl_compositor 6, wl_subcompositor, wl_shm (from libwayland), wl_output 4, wl_seat 7
 * (pointer and keyboard with the XKB keymap from keyboard.c), wl_data_device_manager 3 (clipboard
 * shared with LordOS's, and drag and drop), xdg_wm_base 6, zxdg_decoration_manager_v1, and for dialogs over their window
 * zxdg_exporter_v2/zxdg_importer_v2 (xdg-foreign) and xdg_wm_dialog_v1.
 *
 * Each surface copies its shared-memory buffer on commit (and releases it right away):
 * the UI draws it as one more node (NODE_SURFACE) inside the theme's window frame. Windows
 * with server-side decoration (Qt, foot) use the theme's frame; those that draw their
 * own (GTK) go without a frame and the shadow is clipped with their window geometry. Popup
 * menus (xdg_popup) are drawn on top of everything.
 *
 * X11 apps go through Xwayland (xwayland.c starts it on demand, xwm.c is the X window manager):
 * its X windows are surfaces of one more client, with the toplevel or popup role given here
 * (wlx_attach), and drag and drop with them is bridged to XDND by the window manager (xwm.c).
 *
 * xdg_activation_v1: a window asks to come forward with a token; only one LordOS issued when it
 * launched the app, or one the app in front asked for, raises it; any other marks it as wanting
 * attention (xdgact.c holds the tokens).
 *
 * wp_security_context_manager_v1 (secctx.c): a sandbox's own socket; its clients count as sandboxed and don't
 * see the globals only trusted clients get. */
#include "../hands/hands.h"
#include "wl.h"
#include "../sec/viewerinput.h"
#include "keygrab.h"
#include "secctx.h"
#include "kbinhibit.h"
#include "timing.h"
#include "wlfixes.h"
#include "../keylag.h"
#include "../sec/perms.h"
#include "../apps.h"
#include "../lpk.h"

#include <errno.h>
#include <math.h>
#include <stdarg.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <sys/random.h>
#include <limits.h>
#include <time.h>
#include <signal.h>
#include <unistd.h>
#include <linux/input-event-codes.h>
#include "../inputkind.h"
#include <wayland-server-core.h>
#include <wayland-server-protocol.h>

#include "xdg-shell-protocol.h"
#include "xdg-decoration-unstable-v1-protocol.h"
#include "linux-dmabuf-v1-protocol.h"
#include "presentation-time-protocol.h"
#include "viewporter-protocol.h"
#include "relative-pointer-unstable-v1-protocol.h"
#include "pointer-constraints-unstable-v1-protocol.h"
#include "cursor-shape-v1-protocol.h"
#include "fractional-scale-v1-protocol.h"
#include "idle-inhibit-unstable-v1-protocol.h"
#include "xdg-output-unstable-v1-protocol.h"
#include "primary-selection-unstable-v1-protocol.h"
#include "xdg-activation-v1-protocol.h"
#include "xdgact.h"
#include "dndgate.h"
#include "seatbtn.h"
#include "fsfocus.h"
#include "toolkitenv.h"
#include "tkdetect.h"
#include "../gpu/dmaread.h"
#include <dirent.h>
#include <sys/sysmacros.h>
#include "../ui/gtktheme.h"
#include "urilist.h"
#include "../droid/droidshare.h"
#include "../droid/droid_admin.h"
#include "../droid/droidlink.h"
#include "../droid/droidagent.h"
#include "pastewait.h"
#include "droidlayers.h"
#include "tiutf8.h"
#include "xdg-foreign-unstable-v2-protocol.h"
#include "xdg-dialog-v1-protocol.h"
#include "single-pixel-buffer-v1-protocol.h"
#include "alpha-modifier-v1-protocol.h"
#include "keyboard-shortcuts-inhibit-unstable-v1-protocol.h"
#include "xwm.h"
#include "xwayland.h"
#include "xwscale.h"
#include "framegate.h"
#include "../outputs.h"
#include "../nofile.h"
#include "../cursor.h"
#include "ptrlock.h"
#include "outpick.h"
#include "wlcolor.h"
#include "buftf.h"
#include "idlenotify.h"
#include "drmlease.h"
#include "ext-idle-notify-v1-protocol.h"
#include "xdg-toplevel-icon-v1-protocol.h"
#include "linux-drm-syncobj-v1-protocol.h"
#include "syncobj.h"
#include "wlicon.h"
#include "wl_input.h"
#include "wl_tablet.h"
#include "wl_warp.h"
#include "../gpu/gpu.h"
#include "../media/media.h"
#include <drm/drm_fourcc.h>
#include <linux/dma-buf.h>
#include <sys/ioctl.h>
#include "../term/term.h"
#include "../ui/ui.h"
#include "../sec/broker.h"
#include "wlregion.h"
#include "wlfds.h"
#include "droidbuf.h"
#include "fifoshare.h"
#include "wlshell.h"
#include "urilist.h"

enum { R_NONE, R_TOPLEVEL, R_POPUP, R_SUB, R_CURSOR, R_DNDICON };

/* An app's dmabuf buffer (zwp_linux_dmabuf_v1). Refcounted: 1 for the wl_buffer, 1 for the
 * surface showing it and 1 while it is on screen via direct scanout. */
typedef struct Dmabuf {
    GpuDmabuf d;
    struct wl_resource *res;            /* NULL if the app already destroyed it */
    GpuTex *tex;                        /* EGLImage (GPU path); stale once its context is gone */
    int refs, scanned;
    unsigned no_import;                 /* the GPU context (generation) where EGL refused it: mapped and copied */
    /* explicit sync: release points of commits that showed it, waiting for its direct scanout to end (scanout_done) */
    SobjPoint srel[4];
    int nsrel;
    WlfdsPlanes *planes;                /* its planes stay counted against the app that sent them until it is freed */
    DmaImg *rd;                         /* off the GPU: its import on the CPU path's reader (dm_cpu_read), kept */
    int rd_bad;                         /* that import failed once: not tried again */
    int droid;                          /* Android's composer sent it (droidbuf.h) */
    uint64_t size;                      /* its first descriptor's bytes, 0 where the kernel can't tell */
} Dmabuf;

/* A commit's double-buffered state (Surf's p_* fields), moved out of the surface while the commit waits for its
 * acquire point (explicit sync, syncobj.h) and moved back when it is applied */
typedef struct Pend Pend;

typedef struct Surf Surf;
struct Surf {
    double droid_close_ms;              /* an Android window: when LordOS asked it to close (wl_close), 0 never */
    double droid_map_ms;                /* an Android window: when it first showed (droid_note_press), 0 not yet */
    int droid_pressed;                  /* its first press was logged (droid_note_press) */
    struct wl_resource *res;
    struct wl_client *client;
    int id;
    /* pending until commit */
    struct wl_resource *p_buf;
    struct wl_listener p_buf_destroy;
    int p_attached, p_gx, p_gy, p_gw, p_gh, p_geom;
    struct wl_list p_frames, frames;
    /* current */
    uint32_t *px;
    int w, h, opaque;
    int role;
    struct wl_resource *xdg, *top, *popup, *deco, *sub;
    int sent_configure, mapped, conf_w, conf_h;
    int gx, gy, gw, gh, has_geom;
    char title[256], app_id[128];
    int title_pending;              /* a new title not told to JS yet (titles_flush: at most one event a frame) */
    unsigned title_ms;              /* when its last title event went */
    int maximized, fullscreen, activated, csd;
    int max_req;                    /* set_maximized before the window mapped: in its configures until then (xdg-shell) */
    int ref_w, ref_h, ref_n;        /* a size of ours the app answered with another of its own, ref_n times in a row
                                     * (size_refused): not asked for again and again */
    int tiled;                      /* snapped by the theme: the edges against its work area (1 left, 2 right, 4 top, 8 bottom) */
    int min_w, min_h, max_w, max_h;             /* xdg_toplevel: its size limits */
    /* the window it belongs to: xdg_toplevel.set_parent, or xdg-foreign's set_parent_of (owner_by =
     * the zxdg_imported_v2 that set it); modal (xdg-dialog-v1): the owner takes no input while it is up */
    Surf *owner;
    void *owner_by;
    struct wl_resource *dlg;
    int modal;
    int kde_ssd;                    /* asked for a server frame via org_kde_kwin_server_decoration (GTK 3) */
    int fixed;                      /* locked by the theme (wl_set_fixed): no maximize offered or done (minimize stays) */
    struct wl_resource *kde;
    /* popup menu */
    Surf *parent;
    int pop_x, pop_y, grab;
    /* subsurface */
    int sx, sy, p_sx, p_sy;
    /* the subsurfaces' places a held commit of this surface (its parent) brings (Pend.kids): set by pend_put, used and
     * dropped by surface_apply; without them the places set now (each child's p_sx, p_sy) go with the commit */
    int p_kids_set, p_nkid, p_kid_id[16], p_kid_x[16], p_kid_y[16];
    Surf *kids[16];
    int nkids;
    int node;                   /* UI node that shows it (windows) */
    int top_ord;                /* a toplevel: how many toplevels its client made before it (an isolated app's window key) */
    /* content: shm buffer copied into px, or dmabuf in use (GPU path) */
    int content;
    Dmabuf *dmabuf;
    GpuTex *tex;                /* uploaded px (GPU path) */
    int tex_dirty;
    /* damage (docs/WAYLAND.md, "Frames, titles and damage"): pending until commit, surface coordinates (damage) and
     * buffer pixels (damage_buffer); the last commit's in upright buffer pixels (dmg, dmg_full: all of it), and what
     * the texture still lacks (tex_dmg, tex_full) */
    float p_ds[4];
    int p_ds_on, p_db_on;
    BufBox p_db, dmg, tex_dmg;
    int dmg_full, tex_full;
    int p_tf, tf;                   /* wl_surface.set_buffer_transform: pending and current (buftf.h) */
    int tf_px;                      /* the transform px was turned from (px is always upright) */
    /* wp_alpha_modifier_v1: its object, and the multiplier pending and current (UINT32_MAX: opaque as drawn) */
    struct wl_resource *am;
    uint32_t p_alpha, alpha;
    /* xdg_toplevel_icon_v1: the icon the app set, pending until commit (p_icon_set) and current; RGBA, square
     * (wlicon.h). The shell shows it only for a window with no installed app (sdk/apps.js windowIcon). */
    WlIcon *p_icon, *icon;
    int p_icon_set;
    int lw, lh;                 /* logical size (viewporter; otherwise the buffer's) */
    /* wp_viewporter: pending and current (vsw < 0 = no crop, vdw <= 0 = no scaling) */
    struct wl_resource *viewport;
    float p_vsx, p_vsy, p_vsw, p_vsh, vsx, vsy, vsw, vsh;
    int p_vdw, p_vdh, vdw, vdh, p_vp;
    /* wp_presentation */
    struct wl_list p_feedback, feedback;
    int bp_held;                /* its frame callbacks or feedback wait for its client to read (back-pressure) */
    int cursor_hx, cursor_hy, p_hx, p_hy;   /* cursor role: hotspot */
    int dnd_x, dnd_y, p_dnd_x, p_dnd_y;     /* drag icon role: where it goes from the pointer (attach and offset add up) */
    unsigned hole_sig;          /* GPU path: shape of the hole the UI left last time */
    unsigned lay_gen;           /* the layer its hole was painted in (lay.gen), and where in that display's pixels */
    Rect lay_px;
    float lay_x, lay_y;         /* where the window was when that layer was last shown (logical), and its hole then */
    Rect lay_at;
    unsigned fs_sig;            /* CPU path: its shape when the fullscreen copy last drew it (blit_tree_r) */
    struct wl_list sent_feedback;   /* presentation: already in a frame, flip pending */
    int fs_saved_w, fs_saved_h;     /* size before fullscreen */
    int own_w, own_h;               /* an X window's own size when it was attached (before any configure of ours) */
    uint32_t conf_serial, acked_serial;   /* xdg_surface: the last configure sent, the last one acked */
    int parked, fs_resume;          /* on a hidden desktop (wl_set_parked); fullscreen waits for its return */
    int own_desktop;                /* its fullscreen has a desktop of its own (wl_set_fs_desktop, the shell's) */
    int covered;                    /* wholly under an opaque window of its desktop (wl_set_covered) */
    int layer;                      /* 1 always on top, -1 kept below, 0 normal (wl_set_layer; an X window's is xwm's) */
    FrameGate fgate;                /* its frame callbacks while it can't be seen (framegate.h) */
    int sent_suspended;             /* the last configure said "suspended" */
    /* HiDPI (docs/DISPLAYS.md): wl_surface.set_buffer_scale, the displays it is on (wl_surface
     * enter/leave, bit = output slot) and the scale it should render at (fractional-scale-v1,
     * preferred_buffer_scale) */
    int bscale, p_bscale;
    struct wl_resource *frac;
    unsigned outmask;
    int tf_drawn;                   /* last drawn inside a transformed node (the Overview): it may be on any display */
    int fslot;                      /* its main display (output slot, outpick_main; -1 none): its frames and presentation follow it */
    int pref_scale;
    int logged_ratio;               /* buffer px per logical px ×100, last logged (docs/DISPLAYS.md) */
    /* an X11 window (Xwayland): its window manager record, and for a menu or tooltip its place */
    XWin *xw;
    int xwrole;                     /* xwayland-shell-v1 gave it the xwayland_surface role (xwshell.c) */
    int xpop, xx, xy, xmin;
    char app_alt[128];              /* X11: the WM_CLASS instance (the class is app_id) */
    /* wl_surface.set_input_region: without one the whole surface takes input */
    WlRgn input, p_input;
    int has_input, p_input_set, p_has_input;
    struct wl_resource *ksi;        /* zwp_keyboard_shortcuts_inhibitor_v1: one per surface (kbinhibit.h) */
    /* explicit sync (syncobj.h): its wp_linux_drm_syncobj_surface_v1, the points pending until commit, the current
     * buffer's release point, and the commits waiting for an acquire point (the first one's eventfd and 5 s timer) */
    struct wl_resource *sobj;
    SobjPoint p_acq, p_rel, rel;
    SobjQueue sq;
    struct wl_event_source *sq_src, *sq_timer;
    int sq_polling;                 /* past the session's eventfds: in sobj_polls, checked by one shared timer */
    int sq_fd, sq_logged;
    WlTiming *tm;                   /* fifo, commit timing, tearing and content type (timing.h); its held updates are in sq */
    int sub_sync;                   /* wl_subsurface: in synchronized mode (the default) */
    /* wl_subsurface.place_above/place_below: the first nbelow of kids[] are under this surface, the rest over it, in
     * kids[] order (bottom first). The pending order (surface ids, this surface's own id among them) is applied with
     * this surface's next commit (p_zn > 0) */
    int nbelow, p_zn, p_z[17];
    /* xdg-shell: the xdg_wm_base the xdg_surface came from (defunct_surfaces, the errors xdg-shell posts on it), the
     * configure serials sent and not acked yet (oldest first; cfg_lost: older ones dropped, up to that serial), whether
     * a configure was ever acked since the role started (unconfigured_buffer), the positioner of a reactive popup
     * (its copy, moved again when the parent changes), and that the size limits are checked at the next commit */
    struct wl_resource *wmb;
    uint32_t cfg_ser[16], cfg_lost;
    int ncfg, cfg_lost_set, xdg_acked, limits_check;
    struct XdgPos *pos;
    int pref_tf_sent;               /* wl_surface.preferred_buffer_transform told (v6) */
};

/* Shape of a surface's hole in the UI: if it changes, the UI must be repainted. */
static unsigned hole_sig(const Surf *s) {
    return (unsigned)s->lw * 2654435761u ^ (unsigned)s->lh * 40503u ^ (unsigned)(s->gx + 7 * s->gy) * 97u ^
           (unsigned)(s->gw * 13 + s->gh) * 31u ^ (unsigned)(s->sx * 5 + s->sy) ^ (unsigned)s->content << 30;
}

/* What libwayland keeps for one client that is not reading (or writing) right now: each of a connection's buffers grows
 * to this and no further (wl_display_set_default_max_buffer_size, libwayland 1.23; they shrink again as they empty).
 * libwayland's default is 4096 bytes: when lord-server was stalled for a couple of seconds, an app that went on
 * committing by its own clock (Android's composer, several windows on every frame) got all its answers at once (frame
 * callbacks, releases, delete_ids), they did not fit beside what the socket holds, and libwayland closed it ("Data too
 * big for buffer", "error in client communication"; the app sees "Connection reset by peer" and no protocol error).
 * tests/wlstall_headless.sh.
 * The bound, for a client that tries to use it: at most 256 KiB of events it does not read, then it is closed as before;
 * at most 256 KiB of its requests read in one go (the socket holds about as much anyway). Four buffers of 256 KiB per
 * connection at the very most (requests, events, and the file descriptors of each), where one surface's picture is
 * megabytes. The two buffers of file descriptors would hold 65536 each, which is every file lord-server may open:
 * libwayland has no separate limit for them, so lord-server counts a client's files itself and closes the client
 * long before (wlfds.h; tests/wlfds_headless.sh). What lord-server answers a client's frames with waits while the
 * client is not reading (back-pressure, wl_frame_done; QA N-9), so a busy app that reads late is not closed by its own
 * backlog's answers. */
#define WL_CLIENT_BUFFER_MAX (256 * 1024)

#define MAX_SURF 256
static Surf *surfs[MAX_SURF];
static int next_id = 1;

static struct wl_display *dpy;
static struct wl_client *xwl_client;    /* Xwayland (X11 apps), or NULL */
/* X pixels per 100 logical ones while Xwayland runs (xwscale.h): its surfaces, its pointer and its
 * outputs are in X pixels, everything else here in logical ones */
static int xw_pct = 100;
static int xw_scaled(struct wl_client *c) { return c && c == xwl_client && xw_pct != 100; }
static struct wl_event_loop *loop;
static char socket_name[64];

/* per-client resources */
static struct wl_list pointers, keyboards, data_devices, outputs;

static Surf *pointer_focus, *key_focus;
static int prev_focus_id;               /* the window that had the keyboard before key_focus (0: LordOS had it) */
static void key_focus_gone(Surf *s);
static int buttons_held;
static float last_x, last_y, press_x, press_y;     /* where it was pressed: base for move/resize */
static uint32_t mods_sent[4];

/* visible popup menus, bottom to top */
static Surf *popups[32];
static int npopups;

/* GPU path: what is drawn below (layer 0) and above (layer 1) the UI, in order */
/* sx, sy: a transformed window's scale. media: a media node's GPU picture (wl_paint_media) instead of a surface: the
 * source's id, its size here (mw × mh, logical) and the part of its texture (msx, msy, msw × msh, picture pixels) */
/* frost: a frosted node over that picture (wl_paint_frost): its box (fx, fy, fw × fh, logical), corner radius and blur */
/* inlay: a window in the moving window's layer: on display lview its hole is at lpx (physical px, wl_paint_layer), not
 * where x, y round to */
typedef struct { int sid; float x, y; Rect clip; float op; float sx, sy; int media; float mw, mh, msx, msy, msw, msh;
                 int frost; float fx, fy, fw, fh, frad, fblur; int inlay, lview; Rect lpx; } Draw;
static Draw draws[2][128];
static int ndraws[2];
static int need_frame;              /* an app changed its content: must present */
static int frames_held;             /* frame callbacks wait for their own display's frame (wl_frame_done) */
static unsigned new_keys;           /* the displays (WlOutput.key bits) new content must reach: wl_new_content */
typedef struct { Dmabuf *d; SobjPoint rel; } Release;
static Release to_release[64];      /* replaced: released after the next frame (with the commit's release point) */
static int nrelease;

/* fullscreen (presented by the compositor, on top of everything) */
static int oslots_used(int slot);
static void oslot_rect(int slot, float *x, float *y, float *w, float *h);
static Surf *fs_surf;
static int fs_refused;                  /* wl_fullscreen_allow: a screen share refuses fullscreen */
static void send_caps(Surf *s);
static int fs_slot = -1;                /* the display it covers (output slot), -1 = the whole space */

/* Logical rect of the display the fullscreen window covers. */
static void fs_rect(float *x, float *y, float *w, float *h) {
    if (fs_slot >= 0 && fs_slot < OUT_MAX && oslots_used(fs_slot)) { oslot_rect(fs_slot, x, y, w, h); return; }
    *x = 0; *y = 0; *w = ui.width; *h = ui.height;
}
/* Where the pointer was last (wl_pointer), for the keyboard's fullscreen rule. */
static float ptr_last_x = -1, ptr_last_y = -1;
/* A fullscreen window owns its own display only: the pointer on another display goes to what is there (the desktop
 * and its windows), and the keys go to the window chosen there (several monitors: a video full screen on one, work
 * on the others; fsfocus.h). With one display that is the whole screen, as before. */
static int on_fs(float x, float y) {
    if (!fs_surf || !fs_surf->content) return 0;
    float fx, fy, fw, fh;
    fs_rect(&fx, &fy, &fw, &fh);
    return x >= fx && x < fx + fw && y >= fy && y < fy + fh;
}
/* The same where the UI's hit test found a node of the safety band (ui.h PAINT_SAFETY_Z: Hands' banner and turn card, a
 * system prompt), which is drawn over the fullscreen window: the pointer is the band's there, not the window's. A node
 * that takes no clicks (the privacy pill) is never hit, so the window keeps those. */
/* (0.8.10) While the fullscreen window has a desktop of its own (wl_set_fs_desktop), the band starts at the Dock's
 * layer (ui.h PAINT_BAR_Z): the menu bar and Dock brought back at their edge, their menus, search and the launcher are
 * drawn over the window and are the shell's to click. Asked at each use, so it follows fs_surf wherever it changes. */
static int fs_own(void) { return fs_surf && fs_surf->content && fs_surf->own_desktop; }
static void band_sync(void) { paint_safety_from = fs_own() ? PAINT_BAR_Z : PAINT_SAFETY_Z; }
static int on_fs_hit(float x, float y, const Node *hit) { band_sync(); return on_fs(x, y) && !(hit && paint_safety_node(hit)); }
/* before the pointer ever moved, it counts as on the fullscreen window's display */
static int ptr_on_fs(void) { return ptr_last_x < 0 ? fs_surf && fs_surf->content : on_fs(ptr_last_x, ptr_last_y); }
static Surf *toplevel_of(Surf *s);
/* A window hidden under the fullscreen one: its centre on that display, or any window when it covers the whole space
 * (one display). A window with no place on screen counts as hidden. */
static int fs_hides(Surf *s) {
    Surf *top = toplevel_of(s);
    if (!fs_surf || !fs_surf->content || !top || top == fs_surf) return 0;
    float fx, fy, fw, fh;
    fs_rect(&fx, &fy, &fw, &fh);
    int whole = fx <= 0 && fy <= 0 && fw >= (float)ui.width && fh >= (float)ui.height;
    Node *n = top->node ? node_get(top->node) : NULL;
    if (!n) return 1;
    return fsf_hidden((FsfRect){ n->ax, n->ay, n->w, n->h }, (FsfRect){ fx, fy, fw, fh }, whole);
}
/* The fullscreen window takes the keys instead of s (a window, or NULL for none): fsfocus.h. The keys follow the
 * window chosen, not the pointer: one chosen on another display keeps them when the pointer comes back (issue #175). */
/* "No window" (a LordOS window or the desktop) was chosen with the pointer on the fullscreen window's display (1), on
 * another (0), or not since this fullscreen began (-1: the pointer now). Kept from that moment: a LordOS window chosen on
 * another display kept the keys only while the pointer stayed off the fullscreen display, so the person's pointer
 * resting there (or taken back there after an agent's click) gave the next key to the fullscreen window (BUG-30 of the
 * ws170 QA). */
static int none_on_fs = -1;
static int focus_none;                  /* the last wl_set_focus asked for no window (a LordOS surface holds the keys) */
static int fs_takes_keys(Surf *s) {
    if (!fs_surf || !fs_surf->content) return 0;
    /* a system prompt or Screenshots' selection is drawn over it (paint_safety) and holds the keys: a password typed
     * there never goes to the fullscreen window */
    if (!s && paint_safety_prompt()) return 0;
    return fsf_take_own(s == fs_surf, !s, s && fs_hides(s), fsf_none_ptr(s ? -1 : none_on_fs, ptr_on_fs()), fs_own());
}

/* A press on the fullscreen window (a button, a tablet's tip): the keys are its own again (fsfocus.h), and the shell is
 * told so it brings the window forward. Such a press never reaches the UI (wl_pointer answers 2 over it), so without this
 * the shell still had the window clicked before as the one in front: a click into that window, on another display,
 * changed nothing there, the shell asked lord-server for nothing, and the fullscreen window kept the keys (Space paused
 * a full-screen video while the person typed in a terminal on another monitor; maintainer's report on 0.8.10 ws229). */
static void emit(Surf *s, const char *type, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static void fs_pressed(void) {
    if (!fs_surf) return;
    if (key_focus != fs_surf) wl_set_focus(fs_surf->id);
    if (fs_surf->mapped) emit(fs_surf, "pressed", "{}");
}

/* cursor of the app with the pointer: 0 LordOS arrow, 1 app image, 2 hidden */
static Surf *cursor_surf;
static int cursor_mode;
static unsigned cursor_gen;

/* zwp_pointer_constraints / zwp_relative_pointer */
static struct wl_list rel_pointers;
/* region: the constraint's own (pointer-constraints: with the surface's input region, where it holds; none = all of
 * the surface), current and pending until the surface's commit (p_set) */
typedef struct { struct wl_resource *res; Surf *surf; int lock, active, oneshot, spent; WlRgn region, p_region; int has_region, p_has_region, p_set; } Constraint;
static Constraint *constraint;      /* the only active (or pending) one */
static void constraint_update(void);
static void constraint_escape(void);
static dev_t drm_dev;
/* linux-dmabuf feedback objects (re-sent when the GPU comes or goes), the signature of the table
 * last sent, and the formats the last GPU context imported (accepted off the GPU, see dmabuf_usable) */
static struct wl_list feedbacks;
static uint64_t feedback_sig;
static GpuFormat gpu_fmt_cache[256];
static int ngpu_fmt;

static unsigned now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (unsigned)(t.tv_sec * 1000 + t.tv_nsec / 1000000);
}

/* ---- events for JS ---- */

#define TITLE_MS 16                     /* a window's title goes to JS at most once a frame (set_title) */

typedef struct { int id; char type[16]; char json[600]; } Ev;
static Ev evq[64];
static int nev;

static void json_str(char *out, size_t size, const char *s) {
    size_t o = 0;
    for (; *s && o + 7 < size; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') { out[o++] = '\\'; out[o++] = (char)c; }
        else if (c < 0x20) o += (size_t)snprintf(out + o, size - o, "\\u%04x", c);
        else out[o++] = (char)c;
    }
    out[o] = 0;
}

static void emit(Surf *s, const char *type, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static void emit(Surf *s, const char *type, const char *fmt, ...) {
    if (nev == 64) return;
    Ev *e = &evq[nev++];
    e->id = s->id;
    snprintf(e->type, sizeof e->type, "%s", type);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(e->json, sizeof e->json, fmt, ap);
    va_end(ap);
}

/* An event that belongs to no window (id 0: LordOS's own, such as files an app dropped on it). */
static void emit_id(int id, const char *type, const char *json) {
    if (nev == 64) return;
    Ev *e = &evq[nev++];
    e->id = id;
    snprintf(e->type, sizeof e->type, "%s", type);
    snprintf(e->json, sizeof e->json, "%s", json);
}

/* The titles due (TITLE_MS since the window's last one) join the queue; the others wait for wl_title_wait. */
static void titles_flush(void) {
    unsigned t = now_ms();
    for (int i = 0; i < MAX_SURF; i++) {
        Surf *s = surfs[i];
        if (!s || !s->title_pending) continue;
        if (!s->mapped) { s->title_pending = 0; continue; }
        if (t - s->title_ms < TITLE_MS || nev == 64) continue;
        char e[520];
        json_str(e, sizeof e, s->title);
        emit(s, "title", "{\"title\":\"%s\"}", e);
        s->title_pending = 0;
        s->title_ms = t;
    }
}

/* ms until a waiting title is due (the main loop's poll), -1 if none waits */
double wl_title_wait(void) {
    unsigned t = now_ms();
    double best = -1;
    for (int i = 0; i < MAX_SURF; i++) {
        Surf *s = surfs[i];
        if (!s || !s->title_pending) continue;
        unsigned since = t - s->title_ms;
        double d = since >= TITLE_MS ? 0 : (double)(TITLE_MS - since);
        if (best < 0 || d < best) best = d;
    }
    return best;
}

void wl_events(WlEventFn fn) {
    titles_flush();
    for (int i = 0; i < nev; i++) fn(evq[i].id, evq[i].type, evq[i].json);
    nev = 0;
}

/* ---- utilities ---- */

static Surf *find(int id) {
    for (int i = 0; i < MAX_SURF; i++) if (surfs[i] && surfs[i]->id == id) return surfs[i];
    return NULL;
}

/* what cast.c asked to be told of (wl_content_track) */
static int content_on;
static Box content_box;

static void content_note(Box b) {
    if (b.x1 <= b.x0 || b.y1 <= b.y0) return;
    if (content_box.x1 <= content_box.x0 || content_box.y1 <= content_box.y0) { content_box = b; return; }
    if (b.x0 < content_box.x0) content_box.x0 = b.x0;
    if (b.y0 < content_box.y0) content_box.y0 = b.y0;
    if (b.x1 > content_box.x1) content_box.x1 = b.x1;
    if (b.y1 > content_box.y1) content_box.y1 = b.y1;
}

void wl_content_track(int on) { content_on = on; content_box = (Box){ 0, 0, 0, 0 }; }

int wl_content_take(float *x0, float *y0, float *x1, float *y1) {
    if (content_box.x1 <= content_box.x0 || content_box.y1 <= content_box.y0) return 0;
    *x0 = content_box.x0; *y0 = content_box.y0; *x1 = content_box.x1; *y1 = content_box.y1;
    content_box = (Box){ 0, 0, 0, 0 };
    return 1;
}

static unsigned box_keys(float x0, float y0, float x1, float y1);
static unsigned surf_keys(Surf *top);

/* GPU path: new content of a window, a menu or the drag icon is only a texture: the displays it is on present again
 * (wl_new_content), not every display (main.c marked them all). */
static void new_on(unsigned keys) { need_frame = 1; new_keys |= keys; }

static void source_rect(const Surf *s, float *sx, float *sy, float *sw, float *sh);
static int origin(Surf *s, float *x, float *y);

/* Where on screen a window's last commit changed it (logical), from its damage (s->dmg, upright buffer pixels): 1 with
 * *b set (empty: nothing changed), 0 when all of it must be taken (a new size or shape, a transform, fullscreen, not
 * placed yet). Toplevels only: a subsurface's place comes with its parent's commit. */
static int damage_box(Surf *s, Box *b) {
    if (s->role != R_TOPLEVEL || s->parent || s->dmg_full || s == fs_surf || !s->content || hole_sig(s) != s->hole_sig ||
        s->tf_drawn || s->lw <= 0 || s->lh <= 0)
        return 0;
    Node *n = s->node ? node_get(s->node) : NULL;
    float ox, oy;
    if (!n || n->has_tf || n->prev_box.x1 <= n->prev_box.x0 || !origin(s, &ox, &oy)) return 0;
    if (s->dmg.x1 <= s->dmg.x0 || s->dmg.y1 <= s->dmg.y0) { *b = (Box){ 0, 0, 0, 0 }; return 1; }
    float sx, sy, sw, sh;
    source_rect(s, &sx, &sy, &sw, &sh);
    if (sw <= 0 || sh <= 0) return 0;
    float kx = (float)s->lw / sw, ky = (float)s->lh / sh;
    Box r = { floorf(ox + ((float)s->dmg.x0 - sx) * kx) - 2, floorf(oy + ((float)s->dmg.y0 - sy) * ky) - 2,
              ceilf(ox + ((float)s->dmg.x1 - sx) * kx) + 2, ceilf(oy + ((float)s->dmg.y1 - sy) * ky) + 2 };
    if (r.x0 < n->prev_box.x0) r.x0 = n->prev_box.x0;
    if (r.y0 < n->prev_box.y0) r.y0 = n->prev_box.y0;
    if (r.x1 > n->prev_box.x1) r.x1 = n->prev_box.x1;
    if (r.y1 > n->prev_box.y1) r.y1 = n->prev_box.y1;
    *b = r.x1 > r.x0 && r.y1 > r.y0 ? r : (Box){ 0, 0, 0, 0 };
    return 1;
}

/* who repaints the desktop, for the log's busy line (busywatch.h): a few apps, the commonest reason of each */
enum { RP_FRAME, RP_SHAPE, RP_WHOLE };          /* its new frame (CPU path); drawn with another shape than painted; a subsurface */
static struct { char app[64]; long n, why[3]; } rp_app[8];
static long rp_n;
static void repaint_note(const Surf *top, int why) {
    char id[sizeof rp_app[0].app];
    int i = 0, low = 0;
    snprintf(id, sizeof id, "%.63s", top->app_id[0] ? top->app_id : "?");
    for (char *c = id; *c; c++) if ((unsigned char)*c < 0x20 || *c == 0x7f) *c = '?';     /* the app's own text, in one line */
    rp_n++;
    for (; i < 8 && rp_app[i].n; i++) {
        if (!strcmp(rp_app[i].app, id)) break;
        if (rp_app[i].n < rp_app[low].n) low = i;
    }
    if (i == 8) { i = low; rp_app[i].n = 0; }
    if (!rp_app[i].n) { memset(&rp_app[i], 0, sizeof rp_app[i]); memcpy(rp_app[i].app, id, sizeof id); }
    rp_app[i].n++;
    rp_app[i].why[why]++;
}
long wl_repaints_take(char *out, size_t n) {
    static const char *const say[] = { "its frames", "its shape changed", "a subsurface changed" };
    long all = rp_n;
    size_t len = 0;
    if (n) out[0] = 0;
    for (int k = 0; k < 3; k++) {
        int b = -1, w = 0;
        for (int i = 0; i < 8; i++) if (rp_app[i].n && (b < 0 || rp_app[i].n > rp_app[b].n)) b = i;
        if (b < 0) break;
        for (int i = 1; i < 3; i++) if (rp_app[b].why[i] > rp_app[b].why[w]) w = i;
        int l = snprintf(out + len, n - len, "%s%s %ld (%s)", len ? ", " : "", rp_app[b].app, rp_app[b].n, say[w]);
        if (l < 0 || (size_t)l >= n - len) { out[len] = 0; break; }
        len += (size_t)l;
        rp_app[b].n = 0;
    }
    memset(rp_app, 0, sizeof rp_app);
    rp_n = 0;
    return all;
}

/* whole: all of the window, never its own last damage, and on the GPU path painted again (its draw list changes: a
 * subsurface came, moved or went) */
static void damage_node_ex(Surf *s, int whole) {
    Surf *top = s;
    while (top->parent && top->role != R_TOPLEVEL) top = top->parent;
    Box part;
    int have_part = !whole && top == s && damage_box(s, &part);
    if (content_on) {               /* a menu or a fullscreen app may be anywhere: all of it */
        Node *tn = top->node ? node_get(top->node) : NULL;
        if (have_part) content_note(part);
        else if (top->role == R_POPUP || top == fs_surf || !tn) content_note((Box){ 0, 0, ui.width, ui.height });
        else content_note(tn->prev_box);
    }
    /* GPU path: if only the content changed, presenting again is enough */
    if (!whole && gpu_active() && (top->role == R_POPUP || top == fs_surf || hole_sig(s) == s->hole_sig)) { new_on(surf_keys(top)); return; }
    repaint_note(top, whole ? RP_WHOLE : hole_sig(s) != s->hole_sig ? RP_SHAPE : RP_FRAME);
    Node *n = top->node ? node_get(top->node) : NULL;
    if (have_part) { if (part.x1 > part.x0) damage_add(part); }     /* CPU path: only what the app damaged */
    else if (n && n->prev_box.x1 > n->prev_box.x0) damage_add(n->prev_box);
    ui.dirty = 1;
}
static void damage_node(Surf *s) { damage_node_ex(s, 0); }

static void popup_box_damage(Surf *s);
static void fs_box(float *x, float *y, float *sx, float *sy);
/* A subsurface changed on its own: a commit of a desync one (GTK 3 maps Firefox's <select> lists and its tooltips as
 * desync subsurfaces of the window), or it came, moved, was unmapped or destroyed (whole). The window's own last damage
 * (damage_box) says nothing of it: such a list stayed on screen after it closed and the next one never showed. Its own
 * box when it has the shape it was painted with; else (whole, new, moved, resized, unmapped) all of the window.
 * A fullscreen window's too, within its display: Firefox draws its page in a desync subsurface, and each frame of a
 * fullscreen video repainted all of the window's place in the desktop under it (uploaded again on the GPU path), where
 * the same video in a window only presented the new frame (GitHub #232; tests/fsub_client.c). */
static void damage_sub(Surf *s, int whole) {
    Surf *root = s;
    while (root->role == R_SUB && root->parent) root = root->parent;
    if (root == s) return;                      /* a subsurface of nothing is not on screen */
    if (root->role == R_POPUP) { popup_box_damage(root); return; }
    Node *n = root->node ? node_get(root->node) : NULL;
    float x, y;
    /* fullscreen: only at its own size (fs_box scales a window of another size), and on the CPU path with the shape
     * the fullscreen copy last drew it with; the GPU path draws the fullscreen window whole at every present */
    int fs = root == fs_surf, same = hole_sig(s) == s->hole_sig;
    if (fs) {
        float bx, by, ksx = 0, ksy = 0;
        fs_box(&bx, &by, &ksx, &ksy);
        same = ksx == 1.0f && ksy == 1.0f && (gpu_active() || hole_sig(s) == s->fs_sig);
    }
    if (whole || root->role != R_TOPLEVEL || root->tf_drawn || !n || n->has_tf || !s->content ||
        s->lw <= 0 || s->lh <= 0 || !same || !origin(s, &x, &y)) {
        damage_node_ex(root, 1);
        return;
    }
    Box lim = n->prev_box;                      /* where the window is; fullscreen, its display */
    if (fs) { float fx, fy, fw, fh; fs_rect(&fx, &fy, &fw, &fh); lim = (Box){ fx, fy, fx + fw, fy + fh }; }
    Box b = { floorf(x) - 2, floorf(y) - 2, ceilf(x + (float)s->lw) + 2, ceilf(y + (float)s->lh) + 2 };
    if (b.x0 < lim.x0) b.x0 = lim.x0;
    if (b.y0 < lim.y0) b.y0 = lim.y0;
    if (b.x1 > lim.x1) b.x1 = lim.x1;
    if (b.y1 > lim.y1) b.y1 = lim.y1;
    if (b.x1 <= b.x0 || b.y1 <= b.y0) return;   /* outside the window: not shown */
    if (content_on) content_note(b);
    if (gpu_active()) { new_on(surf_keys(root)); return; }
    damage_add(b);
    ui.dirty = 1;
}

/* On-screen origin of a surface's buffer (window or menu). 0 if unknown. */
/* The recursive walks of a surface tree (origin, paint_tree, draw_tree, blit_tree, surface_at) go no deeper than
 * WALK_MAX levels, all of them together: the requests that link surfaces refuse cycles (surf_reaches), and this is
 * the safety net if one is ever missed: the tree is cut there (said once) instead of the stack running out. */
#define WALK_MAX 64
static int walk_depth;
static int walk_enter(void) {
    if (walk_depth >= WALK_MAX) {
        static int said;
        if (!said) { said = 1; fprintf(stderr, "wayland: a surface tree deeper than %d levels: cut there\n", WALK_MAX); }
        return 0;
    }
    walk_depth++;
    return 1;
}
static int origin_r(Surf *s, float *x, float *y);
static int origin(Surf *s, float *x, float *y) {
    if (!walk_enter()) return 0;
    int r = origin_r(s, x, y);
    walk_depth--;
    return r;
}
static int origin_r(Surf *s, float *x, float *y) {
    if (s == fs_surf) {
        float fx, fy, fw, fh;
        fs_rect(&fx, &fy, &fw, &fh);
        *x = fx - (float)s->gx;
        *y = fy - (float)s->gy;
        return 1;
    }
    if (s->role == R_TOPLEVEL) {
        Node *n = s->node ? node_get(s->node) : NULL;
        if (!n || n->prev_box.x1 <= n->prev_box.x0) return 0;
        *x = n->ax - s->gx;
        *y = n->ay - s->gy;
        return 1;
    }
    if (s->role == R_POPUP && s->xpop) {      /* an X11 menu or tooltip: where X put it */
        *x = (float)s->xx;
        *y = (float)s->xy;
        return 1;
    }
    if (s->role == R_POPUP && s->parent) {
        float px, py;
        if (!origin(s->parent, &px, &py)) return 0;
        *x = px + s->parent->gx + s->pop_x - s->gx;
        *y = py + s->parent->gy + s->pop_y - s->gy;
        return 1;
    }
    if (s->role == R_SUB && s->parent) {
        float px, py;
        if (!origin(s->parent, &px, &py)) return 0;
        *x = px + s->sx;
        *y = py + s->sy;
        return 1;
    }
    return 0;
}

static void popup_box_damage(Surf *s) {
    float x, y;
    if (gpu_active()) { new_on(surf_keys(s)); return; }    /* menus go above the UI */
    if (s->lw > 0 && origin(s, &x, &y)) damage_add((Box){ x - 2, y - 2, x + s->lw + 2, y + s->lh + 2 });
    ui.dirty = 1;
}

/* resource of the same client in a resource list */
#define FOR_CLIENT(list, client, r) wl_resource_for_each(r, list) if (wl_resource_get_client(r) == (client))

/* ---- configure ---- */

/* An X11 window: its size (and in fullscreen its place) is set through the window manager. */
static void x_configure(Surf *s) {
    if (s == fs_surf && s->fullscreen) {
        float fx, fy, fw, fh;
        fs_rect(&fx, &fy, &fw, &fh);
        xwm_place(s->xw, (int)fx, (int)fy);
    }
    if (s->conf_w > 0 && s->conf_h > 0) xwm_resize(s->xw, s->conf_w, s->conf_h, !s->maximized && !s->fullscreen);
    xwm_set_state(s->xw, s->maximized, s->fullscreen, s->xmin);
    s->sent_configure = 1;
}

/* An xdg_surface.configure: its serial is kept until acked (xs_ack checks an ack against them: invalid_serial).
 * Sixteen unacked at most; older ones are dropped, and an ack of one of them is still taken (cfg_lost). */
static uint32_t xdg_configure(Surf *s) {
    uint32_t serial = wl_display_next_serial(dpy);
    if (s->ncfg == (int)(sizeof s->cfg_ser / sizeof s->cfg_ser[0])) {
        s->cfg_lost = s->cfg_ser[0];
        s->cfg_lost_set = 1;
        memmove(s->cfg_ser, s->cfg_ser + 1, sizeof s->cfg_ser - sizeof s->cfg_ser[0]);
        s->ncfg--;
    }
    s->cfg_ser[s->ncfg++] = serial;
    xdg_surface_send_configure(s->xdg, serial);
    return serial;
}

static void work_bounds(Surf *s, int *w, int *h);
/* The theme's frame decides a window's size and the app is asked for it (wl_paint, wl_sync_sizes); an app that acks and
 * then commits another size has that size told to the theme ("geometry"), whose frame follows it. When the frame does
 * not follow (it would pass the work area, sdk/desktopmodel.js ownSizeFrame; a maximized or locked window), the frame's
 * size differs from the app's for good: asked again at every frame, an app that answers each configure with a commit
 * of its own size kept the two going round with nothing on screen changing, and an Android app's resize (hook N2,
 * debounced) never left. So a size the app refused SIZE_REFUSED_MAX times in a row is not asked for again until another
 * size is (a transient commit of the old size, once or twice, still gets it again). */
#define SIZE_REFUSED_MAX 3
static int size_refused(const Surf *s, int w, int h) { return s->ref_n >= SIZE_REFUSED_MAX && s->ref_w == w && s->ref_h == h; }
/* A size refused fewer than SIZE_REFUSED_MAX times is asked again where a frame is laid out or painted (wl_sync_sizes,
 * wl_paint). A window that isn't painted (nobody watching a headless session, the displays off) is laid out only when
 * something changes the tree, and a frame that doesn't follow the app changes nothing: the second and third asks waited
 * for something else, the clock's next minute, and an app that refused once only on the way to the size asked kept the
 * wrong one until then. So a refusal also asks for a sync RESYNC_MS later (the main loop, wl_resync_wait): past the
 * theme's turn with the "geometry" event, so a frame that does follow the app is the size compared. */
#define RESYNC_MS 40
static unsigned resync_at;
static int resync_pending;
static void size_refusal(Surf *s, int w, int h) {
    if (s->ref_n > 0 && s->ref_w == w && s->ref_h == h) { if (s->ref_n < SIZE_REFUSED_MAX) s->ref_n++; }
    else { s->ref_w = w; s->ref_h = h; s->ref_n = 1; }
    if (s->ref_n < SIZE_REFUSED_MAX && !resync_pending) { resync_pending = 1; resync_at = now_ms() + RESYNC_MS; }
}
/* ms until the sync a refusal asked for (0: now, and it is taken), -1 if none waits */
double wl_resync_wait(void) {
    if (!resync_pending) return -1;
    int left = (int)(resync_at - now_ms());
    if (left > 0) return left;
    resync_pending = 0;
    return 0;
}
/* The frame asked an X11 window for a size its WM_NORMAL_HINTS do not allow (xwm_resize keeps it within them): the
 * window may already be at its limit and answer nothing, so the size it has is told to the theme here, as an app's own
 * size is at its commit, and the frame follows it (a frame dragged past the maximum, a remembered place larger than
 * it). Counted as a refusal: a frame that does not follow is not asked again and again. Only where the frame's size
 * is asked (wl_paint, wl_sync_sizes), not at a change of state, whose size is still the old one. */
static void x_limits_note(Surf *s) {
    if (!s->xw || !s->mapped || s->maximized || s->fullscreen) return;
    int w = s->conf_w, h = s->conf_h;
    if (!xwm_limits(s->xw, &w, &h) || (w == s->conf_w && h == s->conf_h)) return;
    size_refusal(s, s->conf_w, s->conf_h);
    s->conf_w = w;
    s->conf_h = h;
    emit(s, "geometry", "{\"width\":%d,\"height\":%d}", w, h);
}
static void send_toplevel_configure(Surf *s) {
    if (s->conf_w != s->ref_w || s->conf_h != s->ref_h) s->ref_n = 0;       /* another size is asked for: a new count */
    if (s->xw) { x_configure(s); return; }
    if (!s->top || !s->xdg || !wl__input(s->client, DROIDAGENT_STATE)) return;
    struct wl_array states;
    wl_array_init(&states);
    uint32_t *p;
    /* before it maps the theme has no frame for it yet: a set_maximized asked for then is answered here, at the work
     * area's size (premap_size); from the map on, the theme's maximize decides (wl_set_state) */
    int maximized = s->maximized || (s->max_req && !s->mapped && !s->fullscreen);
    if (maximized && (p = wl_array_add(&states, sizeof *p))) *p = XDG_TOPLEVEL_STATE_MAXIMIZED;
    if (s->fullscreen && (p = wl_array_add(&states, sizeof *p))) *p = XDG_TOPLEVEL_STATE_FULLSCREEN;
    if (s->activated && (p = wl_array_add(&states, sizeof *p))) *p = XDG_TOPLEVEL_STATE_ACTIVATED;
    /* minimized, on a hidden desktop or covered: the app may stop drawing (framegate.h) */
    s->sent_suspended = (s->xmin || s->parked || s->covered) && wl_resource_get_version(s->top) >= XDG_TOPLEVEL_STATE_SUSPENDED_SINCE_VERSION;
    if (s->sent_suspended && (p = wl_array_add(&states, sizeof *p))) *p = XDG_TOPLEVEL_STATE_SUSPENDED;
    /* maximized: every edge against the work area's; snapped (wl_set_tiled): the edges the theme says. Tiled from
     * xdg-shell 2, and from 7 also constrained (the app should not offer a resize from that edge) */
    int ver = wl_resource_get_version(s->top), edges = maximized ? 15 : s->tiled;
    if (edges && ver >= 2) {
        static const uint32_t tiled[] = { XDG_TOPLEVEL_STATE_TILED_LEFT, XDG_TOPLEVEL_STATE_TILED_RIGHT,
                                          XDG_TOPLEVEL_STATE_TILED_TOP, XDG_TOPLEVEL_STATE_TILED_BOTTOM };
        static const uint32_t constrained[] = { XDG_TOPLEVEL_STATE_CONSTRAINED_LEFT, XDG_TOPLEVEL_STATE_CONSTRAINED_RIGHT,
                                                XDG_TOPLEVEL_STATE_CONSTRAINED_TOP, XDG_TOPLEVEL_STATE_CONSTRAINED_BOTTOM };
        for (int i = 0; i < 4; i++) if ((edges >> i & 1) && (p = wl_array_add(&states, sizeof *p))) *p = tiled[i];
        if (ver >= XDG_TOPLEVEL_STATE_CONSTRAINED_LEFT_SINCE_VERSION)
            for (int i = 0; i < 4; i++) if ((edges >> i & 1) && (p = wl_array_add(&states, sizeof *p))) *p = constrained[i];
    }
    /* the largest a window can be: the work area (menu bar and Dock out, wl_set_work_areas) of its display */
    if (ver >= XDG_TOPLEVEL_CONFIGURE_BOUNDS_SINCE_VERSION) {
        int bw, bh;
        work_bounds(s, &bw, &bh);
        if (bw > 0 && bh > 0) xdg_toplevel_send_configure_bounds(s->top, bw, bh);
    }
    xdg_toplevel_send_configure(s->top, s->conf_w, s->conf_h, &states);
    wl_array_release(&states);
    s->conf_serial = xdg_configure(s);
    s->sent_configure = 1;
}

/* ---- wl_buffer → own pixels ---- */

static void buffer_destroyed(struct wl_listener *l, void *data) {
    (void)data;
    Surf *s = wl_container_of(l, s, p_buf_destroy);
    s->p_buf = NULL;
    wl_list_remove(&l->link);
    wl_list_init(&l->link);
}

/* The shared-memory buffer into px, upright (buftf.h). Only the damaged box when the buffer keeps its size, format and
 * transform (a caret blinking in foot copied the whole window, every blink); s->dmg says what was copied. */
static void copy_buffer(Surf *s, struct wl_resource *buf, BufBox dmg) {
    struct wl_shm_buffer *b = buf ? wl_shm_buffer_get(buf) : NULL;
    if (!b) {                               /* no buffer (or one that is not shared memory) */
        free(s->px);
        s->px = NULL;
        s->w = s->h = 0;
        s->content = 0;
        s->dmg_full = 1;
        if (buf) wl_buffer_send_release(buf);
        return;
    }
    s->content = 1;
    int bw = wl_shm_buffer_get_width(b), bh = wl_shm_buffer_get_height(b), stride = wl_shm_buffer_get_stride(b);
    uint32_t fmt = wl_shm_buffer_get_format(b);
    if (bw <= 0 || bh <= 0 || bw > 8192 || bh > 8192 || stride < bw * 4 || stride % 4) { wl_buffer_send_release(buf); return; }
    int tf = s->tf, w = buftf_swaps(tf) ? bh : bw, h = buftf_swaps(tf) ? bw : bh;
    int opaque = fmt == WL_SHM_FORMAT_XRGB8888;
    /* a part only into a px of the same size and format, upright already (no transform), with damage inside */
    int part = s->px && w == s->w && h == s->h && opaque == s->opaque && !tf && s->tf_px == tf && buftf_partial(dmg, w, h, &dmg);
    if (!part && (w != s->w || h != s->h || !s->px)) {
        uint32_t *np = realloc(s->px, (size_t)w * (size_t)h * 4);
        if (!np) { wl_buffer_send_release(buf); return; }
        s->px = np;
        s->w = w;
        s->h = h;
    }
    s->opaque = opaque;
    s->tf_px = tf;
    wl_shm_buffer_begin_access(b);
    const uint8_t *d = wl_shm_buffer_get_data(b);
    if (part) {
        size_t n = (size_t)(dmg.x1 - dmg.x0) * 4;
        for (int y = dmg.y0; y < dmg.y1; y++) {
            uint32_t *dst = s->px + (size_t)y * w + dmg.x0;
            memcpy(dst, d + (size_t)y * stride + (size_t)dmg.x0 * 4, n);
            if (opaque) for (int x = 0; x < dmg.x1 - dmg.x0; x++) dst[x] |= 0xff000000u;
        }
        s->dmg = dmg;
        s->dmg_full = 0;
    } else if (tf) {
        buftf_copy(tf, (const uint32_t *)d, bw, bh, stride / 4, s->px, opaque ? 0xff000000u : 0);
        s->dmg_full = 1;
    } else {
        for (int y = 0; y < h; y++) {
            uint32_t *dst = s->px + (size_t)y * w;
            memcpy(dst, d + (size_t)y * stride, (size_t)w * 4);
            if (opaque) for (int x = 0; x < w; x++) dst[x] |= 0xff000000u;
        }
        s->dmg_full = 1;
    }
    wl_shm_buffer_end_access(b);
    wl_buffer_send_release(buf);
}

/* A buffer's pixels read back (a dmabuf's texture) turned upright for its transform, in place of *px (buftf.h); on no
 * memory it stays as it was. */
static void upright(uint32_t **px, int *w, int *h, int tf) {
    if (!tf || !*px) return;
    int uw = buftf_swaps(tf) ? *h : *w, uh = buftf_swaps(tf) ? *w : *h;
    uint32_t *u = malloc((size_t)uw * (size_t)uh * 4);
    if (!u) return;
    buftf_copy(tf, *px, *w, *h, *w, u, 0);
    free(*px);
    *px = u;
    *w = uw;
    *h = uh;
}

/* ---- dmabuf ---- */

static void dm_unref(Dmabuf *d) {
    if (!d || --d->refs > 0) return;
    for (int i = 0; i < d->nsrel; i++) sobj_release_after(&d->srel[i], d->d.fd[0]);
    gpu_tex_free(d->tex);
    dmaread_free(d->rd);                /* (before its fds close) */
    for (int i = 0; i < d->d.nplanes; i++) if (d->d.fd[i] >= 0) close(d->d.fd[i]);
    wlfds_dmabuf_drop(d->planes, d->d.nplanes);
    free(d);
}

static const struct wl_buffer_interface dmabuf_buffer_impl;
static Dmabuf *dmabuf_of(struct wl_resource *buf) {
    return buf && wl_resource_instance_of(buf, &wl_buffer_interface, &dmabuf_buffer_impl) ? wl_resource_get_user_data(buf) : NULL;
}

/* The buffer's texture in the live GPU context. The import is cached per wl_buffer, but only for
 * one context: after the GPU is re-created (the session back on the monitor, a remote viewer
 * leaving, a display change) the old texture is dropped and the buffer imported again. */
static GpuTex *dm_tex(Dmabuf *d) {
    if (!gpu_active()) return NULL;
    if (d->tex && !gpu_tex_current(d->tex)) { gpu_tex_free(d->tex); d->tex = NULL; }
    if (!d->tex && d->no_import != gpu_generation()) {
        GpuDmabuf g = d->d;
        if (!d->droid || droidbuf_planes(&d->d, d->size, &g) >= 0) d->tex = gpu_tex_dmabuf(&g);
        if (d->tex && droidbuf_opaque(g.fourcc)) gpu_tex_set_opaque(d->tex, 1);
        if (!d->tex) d->no_import = gpu_generation();
    }
    return d->tex;
}

/* Linear ARGB/XRGB8888 in one plane: the CPU path can map and copy it. */
static int dm_linear(const Dmabuf *d) {
    const GpuDmabuf *g = &d->d;
    return g->nplanes == 1 && (g->modifier == DRM_FORMAT_MOD_LINEAR || g->modifier == DRM_FORMAT_MOD_INVALID) &&
           (g->fourcc == DRM_FORMAT_ARGB8888 || g->fourcc == DRM_FORMAT_XRGB8888);
}

/* CPU path: a linear dmabuf (ARGB/XRGB8888, one plane) is mapped and copied to px. */
static int map_linear(Surf *s, Dmabuf *d) {
    const GpuDmabuf *g = &d->d;
    if (g->nplanes != 1 || (g->modifier != DRM_FORMAT_MOD_LINEAR && g->modifier != DRM_FORMAT_MOD_INVALID) ||
        (g->fourcc != DRM_FORMAT_ARGB8888 && g->fourcc != DRM_FORMAT_XRGB8888) || g->width > 8192 || g->height > 8192 ||
        g->stride[0] < (uint32_t)g->width * 4)
        return -1;
    size_t size = (size_t)g->offset[0] + (size_t)g->stride[0] * (size_t)g->height;
    uint8_t *m = mmap(NULL, size, PROT_READ, MAP_SHARED, g->fd[0], 0);
    if (m == MAP_FAILED) return -1;
    struct dma_buf_sync sync = { .flags = DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ };
    ioctl(g->fd[0], DMA_BUF_IOCTL_SYNC, &sync);
    int tf = s->tf, w = buftf_swaps(tf) ? g->height : g->width, h = buftf_swaps(tf) ? g->width : g->height;
    if (w != s->w || h != s->h || !s->px) {
        uint32_t *np = realloc(s->px, (size_t)w * (size_t)h * 4);
        if (!np) { munmap(m, size); return -1; }
        s->px = np;
        s->w = w;
        s->h = h;
    }
    s->opaque = g->fourcc == DRM_FORMAT_XRGB8888;
    s->tf_px = tf;
    s->dmg_full = 1;
    if (tf && g->stride[0] % 4 == 0 && g->offset[0] % 4 == 0)       /* turned upright (buftf.h) */
        buftf_copy(tf, (const uint32_t *)(m + g->offset[0]), g->width, g->height, (int)(g->stride[0] / 4), s->px, s->opaque ? 0xff000000u : 0);
    else
        for (int y = 0; y < g->height && y < h; y++) {
            uint32_t *dst = s->px + (size_t)y * s->w;
            memcpy(dst, m + g->offset[0] + (size_t)y * g->stride[0], (size_t)(s->w < g->width ? s->w : g->width) * 4);
            if (s->opaque) for (int x = 0; x < s->w; x++) dst[x] |= 0xff000000u;
        }
    sync.flags = DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ;
    ioctl(g->fd[0], DMA_BUF_IOCTL_SYNC, &sync);
    munmap(m, size);
    return 0;
}

/* ---- the CPU path's reader of GPU buffers (GitHub #398) ----
 * Off the GPU (a session in the background that a remote viewer watches, the monitor locked, screen recording, protected
 * windows with a viewer, LORD_GPU=0) an app that renders on the GPU still sends tiled dmabufs: Chromium and Brave ignore
 * the feedback's linear formats. They used to be refused at creation ("could not import": the app died, and would not
 * start) or held unshown until the GPU came back (the window froze: its picture stayed, its buffers were never
 * released, its clicks seemed lost). Now they are imported on a render node by gpu/dmaread.c's own surfaceless EGL
 * context and read back as pixels, as map_linear copies a linear one. The same EGL import the GPU path makes of every
 * client dmabuf; one plane of a 32-bit RGB format, at most 8192 × 8192, as map_linear. LORD_CPU_DMAREAD=0 turns it off, and
 * so does LORD_GPU=0 (the way out of a broken GPU driver keeps lord-server off the driver altogether). */
static int cpu_read_off = -1;
static int cpu_read_is_off(void) {
    if (cpu_read_off < 0) {
        const char *e = getenv("LORD_CPU_DMAREAD"), *g = getenv("LORD_GPU");
        cpu_read_off = (e && !strcmp(e, "0")) || (g && !strcmp(g, "0"));
    }
    return cpu_read_off;
}

/* the render node of the card lord-server shows on (drm_dev), else the lowest-numbered one; NULL if there is none */
static const char *cpu_read_node(void) {
    static char node[32];
    static dev_t for_dev;
    static int looked;
    if (cpu_read_is_off()) return NULL;
    if (looked && for_dev == drm_dev) return node[0] ? node : NULL;
    looked = 1;
    for_dev = drm_dev;
    node[0] = 0;
    char p[80];
    /* the card's own render node first; a display-only card (the Raspberry Pi 5's vc4) has none: then any */
    for (int pass = 0; pass < 2 && !node[0]; pass++) {
        if (pass == 0 && !(drm_dev && major(drm_dev) == 226)) continue;
        if (pass == 0) snprintf(p, sizeof p, "/sys/dev/char/%u:%u/device/drm", major(drm_dev), minor(drm_dev));
        DIR *d = opendir(pass == 0 ? p : "/dev/dri");
        int best = -1;
        for (struct dirent *e; d && (e = readdir(d));) {
            char cand[32];
            if (strncmp(e->d_name, "renderD", 7) || strlen(e->d_name) > 11) continue;
            snprintf(cand, sizeof cand, "/dev/dri/%s", e->d_name);
            if (!dmaread_node_valid(cand)) continue;
            int n = atoi(e->d_name + 7);
            if (best < 0 || n < best) { best = n; snprintf(node, sizeof node, "%s", cand); }
        }
        if (d) closedir(d);
    }
    return node[0] ? node : NULL;
}

/* a dmabuf the reader may take: one plane of ARGB/XRGB/ABGR/XBGR8888, as big as the CPU path copies */
static int dm_cpu_format(const GpuDmabuf *g) {
    return g->nplanes == 1 && g->width > 0 && g->height > 0 && g->width <= 8192 && g->height <= 8192 &&
           g->stride[0] >= (uint32_t)g->width * 4 && g->stride[0] <= 65536 &&
           (g->fourcc == DRM_FORMAT_ARGB8888 || g->fourcc == DRM_FORMAT_XRGB8888 ||
            g->fourcc == DRM_FORMAT_ABGR8888 || g->fourcc == DRM_FORMAT_XBGR8888);
}

/* its import on the reader, made once (NULL: it can't be read this way) */
static DmaImg *dm_rd(Dmabuf *d) {
    if (d->rd || d->rd_bad) return d->rd;
    const GpuDmabuf *g = &d->d;
    const char *node = dm_cpu_format(g) ? cpu_read_node() : NULL;
    d->rd = node ? dmaread_import_at(node, g->fd[0], g->offset[0], g->width, g->height, (int)g->stride[0], g->fourcc, g->modifier) : NULL;
    if (!d->rd) d->rd_bad = 1;
    return d->rd;
}

/* Off the GPU: the dmabuf's picture read back into s->px (upright), its own alpha kept. 0, or -1 (nothing changed). */
static int dm_cpu_read(Surf *s, Dmabuf *d) {
    if (gpu_active()) return -1;
    DmaImg *im = dm_rd(d);
    if (!im) return -1;
    int w = d->d.width, h = d->d.height;
    uint32_t *px = malloc((size_t)w * (size_t)h * 4);
    if (!px || dmaread_rows_alpha(im, (uint8_t *)px)) { free(px); return -1; }
    upright(&px, &w, &h, s->tf);
    free(s->px);
    s->px = px;
    s->w = w;
    s->h = h;
    s->tf_px = s->tf;
    s->opaque = d->d.fourcc == DRM_FORMAT_XRGB8888 || d->d.fourcc == DRM_FORMAT_XBGR8888;
    s->content = 1;
    s->tex_dirty = 1;
    s->dmg_full = 1;
    return 0;
}

/* A commit's release point, now that the frame that replaced its buffer is done: signalled with the buffer's fences
 * (the GPU's reads of it), or once its direct scanout ends */
static void dm_release_point(Dmabuf *d, SobjPoint *p) {
    if (!p->tl) return;
    if (d->scanned && d->nsrel < 4) { d->srel[d->nsrel++] = *p; p->tl = NULL; return; }
    sobj_release_after(p, d->d.fd[0]);
}

/* d no longer shows on its surface: wl_buffer.release and its release point (*rel, taken) after the next frame */
static void queue_release(Dmabuf *d, SobjPoint *rel) {
    SobjPoint r = { 0 };
    if (rel) { r = *rel; rel->tl = NULL; }
    if (nrelease < 64) { to_release[nrelease++] = (Release){ d, r }; return; }
    if (d->res && !d->scanned) wl_buffer_send_release(d->res);
    dm_release_point(d, &r);
    dm_unref(d);
}

/* ---- wp_single_pixel_buffer_manager_v1: a buffer of one pixel (its own wl_buffer kind) ---- */
typedef struct { uint32_t argb; } Spb;
static void spb_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static const struct wl_buffer_interface spb_buffer_impl = { .destroy = spb_destroy };
static const Spb *spb_of(struct wl_resource *buf) {
    return buf && wl_resource_instance_of(buf, &wl_buffer_interface, &spb_buffer_impl) ? wl_resource_get_user_data(buf) : NULL;
}
static void spb_gone(struct wl_resource *r) { free(wl_resource_get_user_data(r)); }
/* r, g, b, a: premultiplied, 0 … UINT32_MAX each; kept as one 8-bit premultiplied ARGB pixel (a colour above its
 * alpha, which premultiplied can't be, is cut to it) */
static void spbm_create(struct wl_client *c, struct wl_resource *r, uint32_t id, uint32_t R, uint32_t G, uint32_t B, uint32_t A) {
    (void)r;
    Spb *p = calloc(1, sizeof *p);
    struct wl_resource *b = p ? wl_resource_create(c, &wl_buffer_interface, 1, id) : NULL;
    if (!b) { free(p); wl_client_post_no_memory(c); return; }
    uint32_t a = A >> 24, rr = R >> 24, gg = G >> 24, bb = B >> 24;
    if (rr > a) rr = a;
    if (gg > a) gg = a;
    if (bb > a) bb = a;
    p->argb = a << 24 | rr << 16 | gg << 8 | bb;
    wl_resource_set_implementation(b, &spb_buffer_impl, p, spb_gone);
}
static void spbm_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static const struct wp_single_pixel_buffer_manager_v1_interface spbm_impl = { .destroy = spbm_destroy, .create_u32_rgba_buffer = spbm_create };
static void bind_spbm(struct wl_client *c, void *data, uint32_t ver, uint32_t id) {
    (void)data;
    struct wl_resource *r = wl_resource_create(c, &wp_single_pixel_buffer_manager_v1_interface, (int)ver, id);
    if (!r) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(r, &spbm_impl, NULL, NULL);
}

/* ---- wp_alpha_modifier_v1: a surface's opacity, double-buffered (applied with its draw, not to its subsurfaces) ---- */
static void ams_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static void ams_set(struct wl_client *c, struct wl_resource *r, uint32_t factor) {
    (void)c;
    Surf *s = wl_resource_get_user_data(r);
    if (!s) { wl_resource_post_error(r, WP_ALPHA_MODIFIER_SURFACE_V1_ERROR_NO_SURFACE, "the wl_surface is gone"); return; }
    s->p_alpha = factor;
}
static const struct wp_alpha_modifier_surface_v1_interface ams_impl = { .destroy = ams_destroy, .set_multiplier = ams_set };
static void ams_gone(struct wl_resource *r) {       /* as set_multiplier(UINT32_MAX), from the next commit */
    Surf *s = wl_resource_get_user_data(r);
    if (s && s->am == r) { s->am = NULL; s->p_alpha = UINT32_MAX; }
}
static void am_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static void am_get(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *surface) {
    Surf *s = wl_resource_get_user_data(surface);
    if (s && s->am) { wl_resource_post_error(r, WP_ALPHA_MODIFIER_V1_ERROR_ALREADY_CONSTRUCTED, "the wl_surface has one"); return; }
    struct wl_resource *a = wl_resource_create(c, &wp_alpha_modifier_surface_v1_interface, wl_resource_get_version(r), id);
    if (!a) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(a, &ams_impl, s, ams_gone);
    if (s) s->am = a;
}
static const struct wp_alpha_modifier_v1_interface am_impl = { .destroy = am_destroy, .get_surface = am_get };
static void bind_am(struct wl_client *c, void *data, uint32_t ver, uint32_t id) {
    (void)data;
    struct wl_resource *r = wl_resource_create(c, &wp_alpha_modifier_v1_interface, (int)ver, id);
    if (!r) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(r, &am_impl, NULL, NULL);
}
static float surf_alpha(const Surf *s) { return s->alpha == UINT32_MAX ? 1.0f : (float)((double)s->alpha / (double)UINT32_MAX); }

/* color-management-v1 (wlcolor.h): a surface whose content needs converting has it as pixels, converted where they
 * changed; a dmabuf the CPU can't map is read back from its texture first. */
static void color_convert(Surf *s, const CcConv *cv) {
    if (!cv || !s->px) return;
    if (s->dmg_full) cc_convert(cv, s->px, s->w, 0, 0, s->w, s->h, s->opaque);
    else cc_convert(cv, s->px, s->w, s->dmg.x0, s->dmg.y0, s->dmg.x1, s->dmg.y1, s->opaque);
}
static int dm_read_converted(Surf *s, Dmabuf *dm, const CcConv *cv) {
    int w = dm->d.width, h = dm->d.height;
    if (!dm_tex(dm) || w <= 0 || h <= 0 || w > 8192 || h > 8192) return -1;
    uint32_t *px = malloc((size_t)w * (size_t)h * 4);
    if (!px || gpu_tex_read(dm->tex, px, w, h)) { free(px); return -1; }
    upright(&px, &w, &h, s->tf);
    free(s->px);
    s->px = px;
    s->w = w;
    s->h = h;
    s->tf_px = s->tf;
    s->opaque = droidbuf_opaque(dm->d.fourcc);
    s->content = 1;
    s->tex_dirty = 1;
    s->dmg_full = 1;
    color_convert(s, cv);
    return 0;
}

/* The buffer the app just sent becomes the surface's content. rel: its commit's release point (explicit sync), taken:
 * kept with a dmabuf held on screen, signalled at once when the buffer was copied (or refused). */
static void take_buffer(Surf *s, struct wl_resource *buf, BufBox dmg, SobjPoint *rel) {
    Dmabuf *dm = dmabuf_of(buf), *old = s->dmabuf;
    const CcConv *cv = wlcolor_conv(s->res);
    SobjPoint old_rel = s->rel;
    s->rel.tl = NULL;
    s->dmabuf = NULL;
    s->dmg_full = 1;                        /* a dmabuf or no buffer: all of it (copy_buffer says less) */
    if (dm && s->role != R_CURSOR && !cv && dm_tex(dm)) {
        dm->refs++;
        s->dmabuf = dm;
        s->rel = *rel;
        rel->tl = NULL;
        s->w = dm->d.width;
        s->h = dm->d.height;
        s->opaque = droidbuf_opaque(dm->d.fourcc);
        s->content = 1;
        free(s->px);
        s->px = NULL;
    } else if (dm && dm->droid && dm->d.modifier == DRM_FORMAT_MOD_INVALID && dm_cpu_read(s, dm) == 0) {
        /* off the GPU, Android's buffer in a layout it doesn't name: the driver's own, read through it before it is taken
         * for linear (map_linear) */
        color_convert(s, cv);
        wl_buffer_send_release(buf);
    } else if (dm && map_linear(s, dm) == 0) {
        s->content = 1;
        s->tex_dirty = 1;
        color_convert(s, cv);
        wl_buffer_send_release(buf);
    } else if (dm && dm_cpu_read(s, dm) == 0) {
        /* off the GPU, a GPU app's tiled buffer: read back on a render node and released at once (#398) */
        color_convert(s, cv);
        wl_buffer_send_release(buf);
    } else if (dm && cv && dm_read_converted(s, dm, cv) == 0) {
        wl_buffer_send_release(buf);
    } else if (dm && !gpu_active() && s->role != R_CURSOR) {
        /* Off the GPU (the session left the monitor, or a remote viewer) with a buffer the CPU
         * can't read (tiled, or a driver that doesn't map it): keep showing the last good frame
         * (px, read back from the GPU) and hold the buffer, so it is imported as soon as the GPU
         * is back without waiting for the app's next frame. */
        dm->refs++;
        s->dmabuf = dm;
        s->rel = *rel;
        rel->tl = NULL;
        s->content = s->px != NULL;
    } else if (dm) {
        s->content = 0;
        free(s->px);
        s->px = NULL;
        s->w = s->h = 0;
        wl_buffer_send_release(buf);
    } else if (spb_of(buf)) {
        /* wp_single_pixel_buffer_v1: one premultiplied pixel, its size set by a viewport (a background, a fade) */
        const Spb *p = spb_of(buf);
        uint32_t *np = s->w == 1 && s->h == 1 && s->px ? s->px : realloc(s->px, 4);
        if (np) {
            s->px = np;
            s->w = s->h = 1;
            s->px[0] = p->argb;
            s->opaque = (p->argb >> 24) == 255;
            s->content = 1;
            s->tf_px = s->tf;
            s->tex_dirty = 1;
            color_convert(s, cv);
        }
        wl_buffer_send_release(buf);
    } else {
        copy_buffer(s, buf, dmg);
        s->tex_dirty = 1;
        if (s->content) color_convert(s, cv);
    }
    if (s->dmg_full) s->tex_full = 1;
    else s->tex_dmg = buftf_union(s->tex_dmg, s->dmg);
    sobj_release(rel);                      /* not held: copied, or refused (a no-op without a point) */
    if (old) queue_release(old, &old_rel);
    else sobj_release(&old_rel);
}

/* The transform its texture is drawn with: a dmabuf's own (shared memory is copied upright, buftf.h) */
static int surf_tex_tf(const Surf *s) { return s->dmabuf && !s->px ? s->tf : 0; }

/* Logical size: the viewport destination, else the crop, else the buffer. */
static void apply_viewport(Surf *s) {
    if (s->p_vp) {
        s->vsx = s->p_vsx; s->vsy = s->p_vsy; s->vsw = s->p_vsw; s->vsh = s->p_vsh;
        s->vdw = s->p_vdw; s->vdh = s->p_vdh;
        s->p_vp = 0;
    }
    if (s->viewport && s->vdw > 0 && s->vdh > 0) { s->lw = s->vdw; s->lh = s->vdh; }
    else if (s->viewport && s->vsw > 0 && s->vsh > 0) { s->lw = (int)s->vsw; s->lh = (int)s->vsh; }
    else {
        int b = s->bscale > 0 ? s->bscale : 1, uw = s->w, uh = s->h;
        if (surf_tex_tf(s) & 1) { uw = s->h; uh = s->w; }       /* a dmabuf turned a quarter: drawn upright */
        s->lw = uw / b;
        s->lh = uh / b;
    }
    if (xw_scaled(s->client)) { s->lw = xws_from_x(s->lw, xw_pct); s->lh = xws_from_x(s->lh, xw_pct); }   /* an X window */
}

/* ---- wl_surface ---- */

static void surface_commit_role(Surf *s);
static void dnd_icon_damage(void);
static void kid_remove(Surf *p, Surf *k);
static void kids_restack(Surf *p);
static void cons_commit(Surf *s);

/* wayland.xml: the role object goes before the wl_surface (defunct_role_object, from version 6 here: older clients
 * predate the rule). The role object is the xdg_toplevel or xdg_popup, as wlroots counts it (an xdg_surface left after
 * its role object, then destroyed after the wl_surface, is accepted, as there); a wl_subsurface becomes inert when its
 * surface goes (wayland.xml), so it isn't one here. */
static void srf_destroy(struct wl_client *c, struct wl_resource *r) {
    (void)c;
    Surf *s = wl_resource_get_user_data(r);
    if (s && wl_resource_get_version(r) >= 6 && (s->top || s->popup)) {
        wl_resource_post_error(r, WL_SURFACE_ERROR_DEFUNCT_ROLE_OBJECT, "the wl_surface was destroyed before its %s",
                               s->top ? "xdg_toplevel" : "xdg_popup");
        return;
    }
    wl_resource_destroy(r);
}

static void srf_attach(struct wl_client *c, struct wl_resource *r, struct wl_resource *buf, int32_t x, int32_t y) {
    (void)c;
    Surf *s = wl_resource_get_user_data(r);
    /* from version 5 the offset is wl_surface.offset: attach's own must be 0 (invalid_offset) */
    if (wl_resource_get_version(r) >= 5 && (x || y)) {
        wl_resource_post_error(r, WL_SURFACE_ERROR_INVALID_OFFSET, "attach with offset %d,%d (use wl_surface.offset)", x, y);
        return;
    }
    if (wl_resource_get_version(r) < 5) { s->p_dnd_x += x; s->p_dnd_y += y; }   /* from version 5 that is wl_surface.offset */
    if (s->p_buf) { wl_list_remove(&s->p_buf_destroy.link); wl_list_init(&s->p_buf_destroy.link); }
    s->p_buf = buf;
    s->p_attached = 1;
    if (buf) {
        s->p_buf_destroy.notify = buffer_destroyed;
        wl_resource_add_destroy_listener(buf, &s->p_buf_destroy);
    }
}

/* Damage, kept as one box each (surface coordinates; buffer pixels): applied on commit (commit_damage). */
static void srf_damage(struct wl_client *c, struct wl_resource *r, int32_t x, int32_t y, int32_t w, int32_t h) {
    (void)c;
    Surf *s = wl_resource_get_user_data(r);
    if (!s || w <= 0 || h <= 0) return;
    float x0 = (float)x, y0 = (float)y, x1 = (float)x + (float)w, y1 = (float)y + (float)h;
    if (!s->p_ds_on) { s->p_ds[0] = x0; s->p_ds[1] = y0; s->p_ds[2] = x1; s->p_ds[3] = y1; s->p_ds_on = 1; return; }
    if (x0 < s->p_ds[0]) s->p_ds[0] = x0;
    if (y0 < s->p_ds[1]) s->p_ds[1] = y0;
    if (x1 > s->p_ds[2]) s->p_ds[2] = x1;
    if (y1 > s->p_ds[3]) s->p_ds[3] = y1;
}
static void srf_damage_buffer(struct wl_client *c, struct wl_resource *r, int32_t x, int32_t y, int32_t w, int32_t h) {
    (void)c;
    Surf *s = wl_resource_get_user_data(r);
    if (!s || w <= 0 || h <= 0) return;
    /* clamped: a client's INT32_MAX must not overflow the box (the buffer is at most 8192 px) */
    int x0 = x < -16384 ? -16384 : x > 16384 ? 16384 : x, y0 = y < -16384 ? -16384 : y > 16384 ? 16384 : y;
    int x1 = x0 + (w > 32768 ? 32768 : w), y1 = y0 + (h > 32768 ? 32768 : h);
    BufBox b = { x0, y0, x1, y1 };
    s->p_db = s->p_db_on ? buftf_union(s->p_db, b) : b;
    s->p_db_on = 1;
}

/* This commit's damage in upright buffer pixels of the new buffer (bw × bh before its transform), from what the client
 * damaged with the state this commit makes current; a full box when it can't be told (a transform, no damage at all
 * with a new buffer, a size that isn't known). */
static BufBox commit_damage(Surf *s, struct wl_resource *buf) {
    BufBox none = { 0, 0, 0, 0 };
    struct wl_shm_buffer *b = buf ? wl_shm_buffer_get(buf) : NULL;
    if (!b) return none;                        /* (not shared memory: take_buffer takes all of it anyway) */
    int uw = wl_shm_buffer_get_width(b), uh = wl_shm_buffer_get_height(b);
    if (uw <= 0 || uh <= 0) return none;
    BufBox all = { 0, 0, uw, uh };              /* the whole buffer, never past it (copy_buffer clamps again) */
    if (s->p_tf || (!s->p_ds_on && !s->p_db_on)) return all;
    BufBox r = none;
    if (s->p_db_on) r = buftf_clamp(s->p_db, uw, uh);
    if (s->p_ds_on) {
        int vp = s->viewport != NULL;
        float cx = vp ? (s->p_vp ? s->p_vsx : s->vsx) : 0, cy = vp ? (s->p_vp ? s->p_vsy : s->vsy) : 0;
        float cw = vp ? (s->p_vp ? s->p_vsw : s->vsw) : -1, ch = vp ? (s->p_vp ? s->p_vsh : s->vsh) : -1;
        int dw = vp ? (s->p_vp ? s->p_vdw : s->vdw) : 0, dh = vp ? (s->p_vp ? s->p_vdh : s->vdh) : 0;
        if (xw_scaled(s->client)) return all;          /* (an X window: Xwayland damages its buffer itself) */
        r = buftf_union(r, buftf_surface_damage(s->p_ds[0], s->p_ds[1], s->p_ds[2], s->p_ds[3], s->p_bscale, uw, uh,
                                                cx, cy, cw, ch, dw, dh));
    }
    r = buftf_clamp(r, uw, uh);
    return r.x1 > r.x0 ? r : all;
}

static void callback_gone(struct wl_resource *r) { wl_list_remove(wl_resource_get_link(r)); }

static void srf_frame(struct wl_client *c, struct wl_resource *r, uint32_t id) {
    Surf *s = wl_resource_get_user_data(r);
    struct wl_resource *cb = wl_resource_create(c, &wl_callback_interface, 1, id);
    if (!cb) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(cb, NULL, NULL, callback_gone);
    wl_list_insert(s->p_frames.prev, wl_resource_get_link(cb));
}

static void srf_opaque(struct wl_client *c, struct wl_resource *r, struct wl_resource *region) {
    (void)c; (void)r; (void)region;
}

static void srf_input(struct wl_client *c, struct wl_resource *r, struct wl_resource *region) {
    Surf *s = wl_resource_get_user_data(r);
    static const WlRgn none;
    const WlRgn *from = region ? wl_resource_get_user_data(region) : &none;
    if (wlrgn_copy(&s->p_input, from)) { wl_client_post_no_memory(c); return; }
    s->p_input_set = 1;
    s->p_has_input = region != NULL;
}

/* ---- explicit sync: linux-drm-syncobj-v1 (syncobj.h, docs/SYNCOBJ-PLAN.md) ---- */

/* The p_* fields of a Surf: a commit's state, held in the surface's one queue while its acquire point (explicit sync),
 * its fifo barrier or its target time (timing.h) isn't there yet. A new double-buffered field of Surf goes here too. Values the protocol keeps from one commit to the next (transform, scale,
 * opacity, the viewport's numbers, a subsurface's place, the cursor's hotspot) are copied; the rest is moved. */
struct Pend {
    struct wl_resource *buf;
    struct wl_listener buf_destroy;
    int attached, gx, gy, gw, gh, geom;
    struct wl_list frames, feedback;
    float ds[4];
    int ds_on, db_on;
    BufBox db;
    int tf;
    uint32_t alpha;
    WlIcon *icon;
    int icon_set;
    float vsx, vsy, vsw, vsh;
    int vdw, vdh, vp, hx, hy, dnd_x, dnd_y, sx, sy, bscale;
    WlRgn input;
    int input_set, has_input;
    SobjPoint acq, rel;
    WlcPend color;                      /* its colour state (wlcolor.h) */
    WltUpdate tu;                       /* this commit's fifo barrier, target time and hints (timing.h) */
    int nkid, kid_id[16], kid_x[16], kid_y[16];  /* its subsurfaces' places when it was committed (set_position) */
};

/* the per-client counts of the limits (syncobj.h); found by client, so a surface outliving its client's record (the
 * client's destroy signal comes before its resources go) just isn't counted any more */
typedef struct { struct wl_list link; struct wl_client *c; struct wl_listener gone; pid_t pid; int timelines, surfaces, waits; } SobjClient;
static struct wl_list sobj_clients;
static int sobj_waits;                  /* eventfds alive in the session */

static void sobj_client_gone(struct wl_listener *l, void *data) {
    (void)data;
    SobjClient *k = wl_container_of(l, k, gone);
    wl_list_remove(&k->link);
    wl_list_remove(&k->gone.link);
    free(k);
}
static SobjClient *sobj_client_find(struct wl_client *c) {
    SobjClient *k;
    wl_list_for_each(k, &sobj_clients, link) if (k->c == c) return k;
    return NULL;
}
static SobjClient *sobj_client(struct wl_client *c) {
    SobjClient *k = sobj_client_find(c);
    if (k || !(k = calloc(1, sizeof *k))) return k;
    k->c = c;
    wl_client_get_credentials(c, &k->pid, NULL, NULL);
    k->gone.notify = sobj_client_gone;
    wl_client_add_destroy_listener(c, &k->gone);
    wl_list_insert(&sobj_clients, &k->link);
    return k;
}

/* The client destroyed a buffer a held commit attaches (Mesa does, recreating a swapchain): that commit keeps what is
 * shown instead of emptying the window (attaching nothing would unmap it); its release point is still signalled. */
static void pend_buf_gone(struct wl_listener *l, void *data) {
    (void)data;
    Pend *e = wl_container_of(l, e, buf_destroy);
    e->buf = NULL;
    e->attached = 0;
    wl_list_remove(&l->link);
    wl_list_init(&l->link);
}

/* The surface's pending state into e; the surface is left with nothing pending (its kept values stay) */
static void pend_take(Surf *s, Pend *e) {
    e->buf = s->p_buf;
    e->attached = s->p_attached;
    wl_list_init(&e->buf_destroy.link);
    if (s->p_buf) {
        wl_list_remove(&s->p_buf_destroy.link);
        wl_list_init(&s->p_buf_destroy.link);
        e->buf_destroy.notify = pend_buf_gone;
        wl_resource_add_destroy_listener(e->buf, &e->buf_destroy);
    }
    s->p_buf = NULL;
    s->p_attached = 0;
    e->gx = s->p_gx; e->gy = s->p_gy; e->gw = s->p_gw; e->gh = s->p_gh; e->geom = s->p_geom;
    s->p_geom = 0;
    wl_list_init(&e->frames);
    wl_list_insert_list(&e->frames, &s->p_frames);
    wl_list_init(&s->p_frames);
    wl_list_init(&e->feedback);
    wl_list_insert_list(&e->feedback, &s->p_feedback);
    wl_list_init(&s->p_feedback);
    memcpy(e->ds, s->p_ds, sizeof e->ds);
    e->ds_on = s->p_ds_on; e->db_on = s->p_db_on; e->db = s->p_db;
    s->p_ds_on = s->p_db_on = 0;
    e->tf = s->p_tf;
    e->alpha = s->p_alpha;
    e->icon = s->p_icon; e->icon_set = s->p_icon_set;
    s->p_icon = NULL;
    s->p_icon_set = 0;
    e->vsx = s->p_vsx; e->vsy = s->p_vsy; e->vsw = s->p_vsw; e->vsh = s->p_vsh;
    e->vdw = s->p_vdw; e->vdh = s->p_vdh; e->vp = s->p_vp;
    s->p_vp = 0;
    e->hx = s->p_hx; e->hy = s->p_hy; e->sx = s->p_sx; e->sy = s->p_sy; e->bscale = s->p_bscale;
    e->dnd_x = s->p_dnd_x; e->dnd_y = s->p_dnd_y;
    s->p_dnd_x = s->p_dnd_y = 0;
    e->input = s->p_input; e->input_set = s->p_input_set; e->has_input = s->p_has_input;
    s->p_input = (WlRgn){ 0 };
    s->p_input_set = 0;
    e->acq = s->p_acq; e->rel = s->p_rel;
    s->p_acq.tl = s->p_rel.tl = NULL;
    wlcolor_pend_take(s->res, &e->color);
    e->nkid = 0;                                /* wl_subsurface.set_position goes with the parent's commit */
    for (int i = 0; i < s->nkids && e->nkid < 16; i++)
        if (s->kids[i]->role == R_SUB) {
            e->kid_id[e->nkid] = s->kids[i]->id;
            e->kid_x[e->nkid] = s->kids[i]->p_sx;
            e->kid_y[e->nkid++] = s->kids[i]->p_sy;
        }
}

/* e back into the surface's pending state (what is left there of an applied commit is dropped) */
static void pend_put(Surf *s, Pend *e) {
    if (s->p_buf) { wl_list_remove(&s->p_buf_destroy.link); wl_list_init(&s->p_buf_destroy.link); }
    s->p_buf = e->buf;
    s->p_attached = e->attached;
    if (e->buf) {
        wl_list_remove(&e->buf_destroy.link);
        s->p_buf_destroy.notify = buffer_destroyed;
        wl_resource_add_destroy_listener(e->buf, &s->p_buf_destroy);
    }
    wl_list_init(&e->buf_destroy.link);
    s->p_gx = e->gx; s->p_gy = e->gy; s->p_gw = e->gw; s->p_gh = e->gh; s->p_geom = e->geom;
    wl_list_insert_list(s->p_frames.prev, &e->frames);
    wl_list_init(&e->frames);
    wl_list_insert_list(s->p_feedback.prev, &e->feedback);
    wl_list_init(&e->feedback);
    memcpy(s->p_ds, e->ds, sizeof e->ds);
    s->p_ds_on = e->ds_on; s->p_db_on = e->db_on; s->p_db = e->db;
    s->p_tf = e->tf;
    s->p_alpha = e->alpha;
    wlicon_unref(s->p_icon);
    s->p_icon = e->icon; s->p_icon_set = e->icon_set;
    e->icon = NULL;
    s->p_vsx = e->vsx; s->p_vsy = e->vsy; s->p_vsw = e->vsw; s->p_vsh = e->vsh;
    s->p_vdw = e->vdw; s->p_vdh = e->vdh; s->p_vp = e->vp;
    s->p_hx = e->hx; s->p_hy = e->hy; s->p_sx = e->sx; s->p_sy = e->sy; s->p_bscale = e->bscale;
    s->p_dnd_x = e->dnd_x; s->p_dnd_y = e->dnd_y;
    wlrgn_free(&s->p_input);
    s->p_input = e->input; s->p_input_set = e->input_set; s->p_has_input = e->has_input;
    e->input = (WlRgn){ 0 };
    sobj_unref(s->p_acq.tl);
    sobj_unref(s->p_rel.tl);
    s->p_acq = e->acq; s->p_rel = e->rel;
    e->acq.tl = e->rel.tl = NULL;
    wlcolor_pend_put(s->res, &e->color);
    s->p_kids_set = 1;
    s->p_nkid = e->nkid;
    memcpy(s->p_kid_id, e->kid_id, sizeof e->kid_id);
    memcpy(s->p_kid_x, e->kid_x, sizeof e->kid_x);
    memcpy(s->p_kid_y, e->kid_y, sizeof e->kid_y);
}

/* A commit that will never be applied (its surface is gone): its callbacks are dropped, its presentation feedback
 * discarded, and its release point signalled (the app may wait on it) */
static void pend_free(Pend *e) {
    if (e->buf) wl_list_remove(&e->buf_destroy.link);
    struct wl_resource *cb, *tmp;
    wl_resource_for_each_safe(cb, tmp, &e->frames) wl_resource_destroy(cb);
    wl_resource_for_each_safe(cb, tmp, &e->feedback) { wp_presentation_feedback_send_discarded(cb); wl_resource_destroy(cb); }
    wlicon_unref(e->icon);
    wlrgn_free(&e->input);
    sobj_unref(e->acq.tl);
    sobj_release(&e->rel);
    wlcolor_pend_free(&e->color);
    free(e);
}

static void surface_apply(Surf *s);
static const char *app_of_client(struct wl_client *cl);

/* the eventfds every connection of k's process holds (one app can't take the session's share through many sockets) */
static int sobj_process_waits(const SobjClient *k) {
    int n = 0;
    const SobjClient *o;
    wl_list_for_each(o, &sobj_clients, link) if (o->pid == k->pid) n += o->waits;
    return n;
}

/* Surfaces whose first queued commit waits by polling (the session's eventfds are taken): at most SOBJ_MAX_POLLS, all
 * checked by one timer every SOBJ_POLL_MS. Each counts as one of its client's waits, like an eventfd. */
static Surf *sobj_polls[SOBJ_MAX_POLLS];
static int sobj_npolls;
static struct wl_event_source *sobj_poll_timer;

static void sq_disarm(Surf *s) {
    if (s->sq_polling) {
        for (int i = 0; i < sobj_npolls; i++)
            if (sobj_polls[i] == s) { sobj_polls[i] = sobj_polls[--sobj_npolls]; break; }
        s->sq_polling = 0;
        SobjClient *k = sobj_client_find(s->client);
        if (k) k->waits--;
    }
    if (s->sq_src) {
        wl_event_source_remove(s->sq_src);
        s->sq_src = NULL;
        close(s->sq_fd);
        s->sq_fd = -1;
        sobj_waits--;
        SobjClient *k = sobj_client_find(s->client);
        if (k) k->waits--;
    }
    if (s->sq_timer) wl_event_source_timer_update(s->sq_timer, 0);
}

static void sq_drain(Surf *s);
static void sq_drain_at(Surf *s, uint64_t present);
static int sq_ready(int fd, uint32_t mask, void *data) {
    (void)fd; (void)mask;
    Surf *s = data;
    sq_disarm(s);
    sq_drain(s);
    return 0;
}

/* a frame that waits 5 s: logged once per surface; it keeps waiting (the protocol has no timeout) */
static int sq_slow(void *data) {
    Surf *s = data;
    if (s->sq.n && !s->sq_logged) {
        s->sq_logged = 1;
        fprintf(stderr, "wayland: %s: a frame waits for its acquire point for %d s\n",
                s->app_id[0] ? s->app_id : app_of_client(s->client), SOBJ_WAIT_LOG_MS / 1000);
    }
    return 0;
}

/* the shared timer: every polling surface's point checked once (a bounded batch: at most SOBJ_MAX_POLLS, without
 * blocking); the ready ones are applied, and it is re-armed while any still wait */
static int sobj_polled(void *data) {
    (void)data;
    Surf *ready[SOBJ_MAX_POLLS];
    int n = 0;
    for (int i = 0; i < sobj_npolls; i++) {
        Pend *e = sobjq_front(&sobj_polls[i]->sq);
        if (!e || !e->acq.tl || sobj_signalled(e->acq) == 1) ready[n++] = sobj_polls[i];
    }
    for (int i = 0; i < n; i++) {           /* (applying never destroys a surface; it may queue one again) */
        sq_disarm(ready[i]);
        sq_drain(ready[i]);
    }
    if (sobj_npolls && sobj_poll_timer) wl_event_source_timer_update(sobj_poll_timer, SOBJ_POLL_MS);
    return 0;
}

/* Waits for the first queued commit's acquire point: 0 armed (an eventfd, or a timer when the session's eventfds are
 * taken), -1 the kernel refused (it is applied as it is), -2 past this client's (or its process's) own share: only
 * then is the client disconnected, never for what other clients hold */
static int sq_arm(Surf *s, Pend *e) {
    SobjClient *k = sobj_client(s->client);
    if (!k) return -2;
    int mode = sobj_wait_mode(k->waits, sobj_waits >= SOBJ_MAX_WAITS ? sobj_process_waits(k) : 0, sobj_waits);
    if (mode == SOBJ_WAIT_REFUSE) return -2;
    if (mode == SOBJ_WAIT_POLL) {
        /* the session's polls are taken too (many processes, each within its share): applied as it is, as when the
         * kernel refuses an eventfd; never a disconnection for what others hold */
        if (sobj_npolls >= SOBJ_MAX_POLLS) return -1;
        if (!sobj_poll_timer && !(sobj_poll_timer = wl_event_loop_add_timer(loop, sobj_polled, NULL))) return -1;
        if (!sobj_npolls) wl_event_source_timer_update(sobj_poll_timer, SOBJ_POLL_MS);
        sobj_polls[sobj_npolls++] = s;
        s->sq_polling = 1;
        k->waits++;
        static int told;
        if (!told++) fprintf(stderr, "wayland: explicit sync: the session's %d waits are taken; a frame's point is checked every %d ms\n",
                             SOBJ_MAX_WAITS, SOBJ_POLL_MS);
        if (!s->sq_logged) {
            if (!s->sq_timer) s->sq_timer = wl_event_loop_add_timer(loop, sq_slow, s);
            if (s->sq_timer) wl_event_source_timer_update(s->sq_timer, SOBJ_WAIT_LOG_MS);
        }
        return 0;
    }
    int fd = sobj_eventfd(e->acq);
    if (fd < 0) return -1;
    s->sq_src = wl_event_loop_add_fd(loop, fd, WL_EVENT_READABLE, sq_ready, s);
    if (!s->sq_src) { close(fd); return -1; }
    s->sq_fd = fd;
    k->waits++;
    sobj_waits++;
    if (!s->sq_logged) {
        if (!s->sq_timer) s->sq_timer = wl_event_loop_add_timer(loop, sq_slow, s);
        if (s->sq_timer) wl_event_source_timer_update(s->sq_timer, SOBJ_WAIT_LOG_MS);
    }
    return 0;
}

/* A queued commit applied: the state pending now (later requests of the app) is set aside around it */
static void sq_apply(Surf *s, Pend *e) {
    Pend live;
    pend_take(s, &live);
    pend_put(s, e);
    surface_apply(s);
    pend_put(s, &live);
    s->p_kids_set = 0;                          /* the places set since are the children's own (p_sx), live */
    free(e);
}

/* Applies the queued commits, in order, while the first is ready: its acquire point signalled (else it is armed and
 * waits), then its fifo barrier down and its target time come (else a latch, a frame done or the loop's timer brings it
 * back, timing.h). present: when a frame latched now is shown (0: not at a latch, now). */
static void timing_applied(Surf *s, const WltUpdate *u);
static int timing_ready(Surf *s, const WltUpdate *u, uint64_t present);
static uint64_t mono_now(void);
static int timing_kick;                 /* held updates applied outside a client's request: the loop must look again */
static void sq_drain_at(Surf *s, uint64_t present) {
    Pend *e;
    while (!s->sq_src && !s->sq_polling && (e = sobjq_front(&s->sq))) {
        if (e->acq.tl && sobj_signalled(e->acq) != 1) {
            int r = sq_arm(s, e);
            if (r == 0) return;
            if (r == -2) { wl_client_post_no_memory(s->client); return; }
            static int told;
            if (!told++) fprintf(stderr, "wayland: explicit sync: could not wait for an acquire point; applied as it is\n");
            sobj_unref(e->acq.tl);          /* (not tried again) */
            e->acq.tl = NULL;
        }
        if (!present) present = mono_now();
        if (!timing_ready(s, &e->tu, present)) return;
        sobjq_pop(&s->sq);
        WltUpdate tu = e->tu;
        sq_apply(s, e);
        timing_applied(s, &tu);
        timing_kick = 1;
    }
}
static void sq_drain(Surf *s) { sq_drain_at(s, 0); }

/* The surface goes: its waiting commits are dropped (their release points signalled), its points forgotten */
static void sobj_surface_gone(Surf *s) {
    sq_disarm(s);
    if (s->sq_timer) { wl_event_source_remove(s->sq_timer); s->sq_timer = NULL; }
    Pend *e;
    while ((e = sobjq_pop(&s->sq))) pend_free(e);
    sobj_unref(s->p_acq.tl);
    sobj_unref(s->p_rel.tl);
    s->p_acq.tl = s->p_rel.tl = NULL;
    if (s->sobj) {
        wl_resource_set_user_data(s->sobj, NULL);
        SobjClient *k = sobj_client_find(s->client);
        if (k) k->surfaces--;
        s->sobj = NULL;
    }
}

/* syncobj.h's verdict as the protocol's own error code (named, not assumed equal) */
static uint32_t sobj_wl_error(int err) {
    switch (err) {
    case SOBJ_ERR_UNSUPPORTED_BUFFER: return WP_LINUX_DRM_SYNCOBJ_SURFACE_V1_ERROR_UNSUPPORTED_BUFFER;
    case SOBJ_ERR_NO_BUFFER: return WP_LINUX_DRM_SYNCOBJ_SURFACE_V1_ERROR_NO_BUFFER;
    case SOBJ_ERR_NO_ACQUIRE_POINT: return WP_LINUX_DRM_SYNCOBJ_SURFACE_V1_ERROR_NO_ACQUIRE_POINT;
    case SOBJ_ERR_NO_RELEASE_POINT: return WP_LINUX_DRM_SYNCOBJ_SURFACE_V1_ERROR_NO_RELEASE_POINT;
    case SOBJ_ERR_CONFLICTING_POINTS: return WP_LINUX_DRM_SYNCOBJ_SURFACE_V1_ERROR_CONFLICTING_POINTS;
    default: return WP_LINUX_DRM_SYNCOBJ_SURFACE_V1_ERROR_NO_SURFACE;
    }
}
static const char *sobj_err_text(int err) {
    switch (err) {
    case SOBJ_ERR_UNSUPPORTED_BUFFER: return "the buffer is not a dmabuf";
    case SOBJ_ERR_NO_BUFFER: return "timeline points set with no buffer attached";
    case SOBJ_ERR_NO_ACQUIRE_POINT: return "a buffer attached with no acquire point";
    case SOBJ_ERR_NO_RELEASE_POINT: return "a buffer attached with no release point";
    case SOBJ_ERR_CONFLICTING_POINTS: return "the acquire point is not below the release point on the same timeline";
    default: return "explicit sync error";
    }
}

/* wp_linux_drm_syncobj_timeline_v1 */
static void sobjt_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static const struct wp_linux_drm_syncobj_timeline_v1_interface sobjt_impl = { .destroy = sobjt_destroy };
static void sobjt_gone(struct wl_resource *r) {
    sobj_unref(wl_resource_get_user_data(r));           /* points still pending keep their own reference */
    SobjClient *k = sobj_client_find(wl_resource_get_client(r));
    if (k) k->timelines--;
}

/* wp_linux_drm_syncobj_surface_v1 */
static void sobjs_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static void sobjs_point(struct wl_resource *r, struct wl_resource *timeline, uint32_t hi, uint32_t lo, int release) {
    Surf *s = wl_resource_get_user_data(r);
    if (!s) { wl_resource_post_error(r, WP_LINUX_DRM_SYNCOBJ_SURFACE_V1_ERROR_NO_SURFACE, "the wl_surface is gone"); return; }
    SobjPoint *p = release ? &s->p_rel : &s->p_acq;
    sobj_unref(p->tl);
    p->tl = sobj_ref(wl_resource_get_user_data(timeline));
    p->point = sobj_point(hi, lo);
}
static void sobjs_acquire(struct wl_client *c, struct wl_resource *r, struct wl_resource *t, uint32_t hi, uint32_t lo) {
    (void)c;
    sobjs_point(r, t, hi, lo, 0);
}
static void sobjs_release(struct wl_client *c, struct wl_resource *r, struct wl_resource *t, uint32_t hi, uint32_t lo) {
    (void)c;
    sobjs_point(r, t, hi, lo, 1);
}
static const struct wp_linux_drm_syncobj_surface_v1_interface sobjs_impl = {
    .destroy = sobjs_destroy, .set_acquire_point = sobjs_acquire, .set_release_point = sobjs_release,
};
/* the object goes: points set since the last commit are dropped; commits already made keep theirs (and still wait) */
static void sobjs_gone(struct wl_resource *r) {
    Surf *s = wl_resource_get_user_data(r);
    if (!s || s->sobj != r) return;
    s->sobj = NULL;
    sobj_unref(s->p_acq.tl);
    sobj_unref(s->p_rel.tl);
    s->p_acq.tl = s->p_rel.tl = NULL;
    SobjClient *k = sobj_client_find(s->client);
    if (k) k->surfaces--;
}

/* wp_linux_drm_syncobj_manager_v1 */
static void sobjm_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static void sobjm_get_surface(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *surface) {
    Surf *s = wl_resource_get_user_data(surface);
    if (s->sobj) {
        wl_resource_post_error(r, WP_LINUX_DRM_SYNCOBJ_MANAGER_V1_ERROR_SURFACE_EXISTS, "the wl_surface has a syncobj object");
        return;
    }
    SobjClient *k = sobj_client(c);
    if (!k || k->surfaces >= SOBJ_MAX_SURFACES) { wl_client_post_no_memory(c); return; }
    struct wl_resource *o = wl_resource_create(c, &wp_linux_drm_syncobj_surface_v1_interface, wl_resource_get_version(r), id);
    if (!o) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(o, &sobjs_impl, s, sobjs_gone);
    s->sobj = o;
    k->surfaces++;
}
static void sobjm_import(struct wl_client *c, struct wl_resource *r, uint32_t id, int32_t fd) {
    SobjClient *k = sobj_client(c);
    if (!k || k->timelines >= SOBJ_MAX_TIMELINES) { close(fd); wl_client_post_no_memory(c); return; }
    SobjTimeline *t = sobj_import(fd);
    close(fd);
    if (!t) { wl_resource_post_error(r, WP_LINUX_DRM_SYNCOBJ_MANAGER_V1_ERROR_INVALID_TIMELINE, "not a DRM syncobj"); return; }
    struct wl_resource *o = wl_resource_create(c, &wp_linux_drm_syncobj_timeline_v1_interface, wl_resource_get_version(r), id);
    if (!o) { sobj_unref(t); wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(o, &sobjt_impl, t, sobjt_gone);
    k->timelines++;
}
static const struct wp_linux_drm_syncobj_manager_v1_interface sobjm_impl = {
    .destroy = sobjm_destroy, .get_surface = sobjm_get_surface, .import_timeline = sobjm_import,
};
static void bind_sobjm(struct wl_client *c, void *data, uint32_t ver, uint32_t id) {
    (void)data;
    struct wl_resource *r = wl_resource_create(c, &wp_linux_drm_syncobj_manager_v1_interface, (int)ver, id);
    if (!r) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(r, &sobjm_impl, NULL, NULL);
}

/* wl_surface.commit: with explicit sync, the protocol's rules first; then applied now, or queued while its acquire
 * point, its fifo barrier or its target time (timing.h), or an earlier commit, isn't there yet (order). */
static uint64_t timing_present(Surf *s, uint64_t now);

/* A buffer's size in pixels (0: unknown kind) */
static int buffer_size(struct wl_resource *buf, int *w, int *h) {
    struct wl_shm_buffer *b = buf ? wl_shm_buffer_get(buf) : NULL;
    const Dmabuf *d = b ? NULL : dmabuf_of(buf);
    if (b) { *w = wl_shm_buffer_get_width(b); *h = wl_shm_buffer_get_height(b); return 1; }
    if (d) { *w = d->d.width; *h = d->d.height; return 1; }
    if (spb_of(buf)) { *w = *h = 1; return 1; }
    return 0;
}

/* The rules a commit must keep before anything of it is applied (a broken one is a protocol error, as the
 * specifications say; the client is disconnected and nothing else is touched). Xwayland is lord-server's own
 * client and keeps its own size rules (its viewport is the X server's scaling). 1 when it may go on. */
static int commit_ok(Surf *s) {
    int has_buf = s->p_attached && s->p_buf, bw = 0, bh = 0;
    int known = has_buf && buffer_size(s->p_buf, &bw, &bh);
    int tf = s->p_tf;
    if (!has_buf && s->content) {           /* the current buffer, upright (shared memory is kept turned already) */
        known = 1;
        bw = s->w; bh = s->h;
        tf = surf_tex_tf(s);
    }
    int vp = s->viewport != NULL;
    float sw = vp ? (s->p_vp ? s->p_vsw : s->vsw) : -1, sh = vp ? (s->p_vp ? s->p_vsh : s->vsh) : -1;
    float sx = vp ? (s->p_vp ? s->p_vsx : s->vsx) : 0, sy = vp ? (s->p_vp ? s->p_vsy : s->vsy) : 0;
    int dw = vp ? (s->p_vp ? s->p_vdw : s->vdw) : 0;
    if (s->client != xwl_client) {
        /* wl_surface.attach: a buffer whose size isn't a multiple of the scale (not for cursors and drag icons, whose
         * hotspot rules come first, as wlroots; nor with a viewport destination, which sets the size) */
        int sc = s->p_bscale > 0 ? s->p_bscale : 1;
        if (has_buf && known && sc > 1 && dw <= 0 && s->role != R_CURSOR && s->role != R_DNDICON && (bw % sc || bh % sc)) {
            wl_resource_post_error(s->res, WL_SURFACE_ERROR_INVALID_SIZE, "buffer %dx%d is not a multiple of the scale %d", bw, bh, sc);
            return 0;
        }
        /* wp_viewport: a source size that isn't whole needs a destination (bad_size); the source must be inside the
         * buffer (out_of_buffer), both when the state is applied with a buffer */
        if (vp && sw > 0 && sh > 0 && (has_buf || s->content)) {
            if (dw <= 0 && (sw != (float)(int)sw || sh != (float)(int)sh)) {
                wl_resource_post_error(s->viewport, WP_VIEWPORT_ERROR_BAD_SIZE, "source size %.2fx%.2f is not whole and there is no destination", sw, sh);
                return 0;
            }
            if (known) {
                int uw = (tf & 1) ? bh : bw, uh = (tf & 1) ? bw : bh;
                float lw = (float)uw / (float)sc, lh = (float)uh / (float)sc;
                if (sx + sw > lw + 0.001f || sy + sh > lh + 0.001f) {
                    wl_resource_post_error(s->viewport, WP_VIEWPORT_ERROR_OUT_OF_BUFFER, "source rectangle %.2f,%.2f %.2fx%.2f is outside the buffer (%.2fx%.2f)",
                                           sx, sy, sw, sh, lw, lh);
                    return 0;
                }
            }
        }
    }
    /* xdg-shell: no buffer before the first configure is acked */
    if (has_buf && s->xdg && (s->top || s->popup) && !s->xdg_acked) {
        wl_resource_post_error(s->xdg, XDG_SURFACE_ERROR_UNCONFIGURED_BUFFER, "a buffer was attached before the first configure was acked");
        return 0;
    }
    /* xdg_toplevel: a maximum size below the minimum one */
    if (s->top && s->limits_check) {
        s->limits_check = 0;
        if ((s->max_w > 0 && s->max_w < s->min_w) || (s->max_h > 0 && s->max_h < s->min_h)) {
            wl_resource_post_error(s->top, XDG_TOPLEVEL_ERROR_INVALID_SIZE, "maximum size %dx%d is below the minimum %dx%d", s->max_w, s->max_h, s->min_w, s->min_h);
            return 0;
        }
    }
    return 1;
}

static void srf_commit(struct wl_client *c, struct wl_resource *r) {
    Surf *s = wl_resource_get_user_data(r);
    if (keylag_enabled && key_focus && c == key_focus->client) keylag_commit();
    if (!commit_ok(s)) return;
    if (s->sobj) {
        int err = sobj_commit_error(s->p_attached, s->p_buf != NULL, dmabuf_of(s->p_buf) != NULL, s->p_acq.tl != NULL,
                                    s->p_rel.tl != NULL, s->p_acq.tl && s->p_acq.tl == s->p_rel.tl, s->p_acq.point, s->p_rel.point);
        if (err) { wl_resource_post_error(s->sobj, sobj_wl_error(err), "%s", sobj_err_text(err)); return; }
    }
    WltUpdate tu = s->tm ? wlt_take(s->tm) : (WltUpdate){ 0 };
    int act = sobj_commit_action(s->sq.n > 0, s->p_acq.tl != NULL, s->p_acq.tl ? sobj_signalled(s->p_acq) == 1 : 1);
    if (act == SOBJ_APPLY && timing_ready(s, &tu, timing_present(s, mono_now()))) {
        surface_apply(s);
        timing_applied(s, &tu);
        return;
    }
    /* full: while the first waits only for its barrier or its time, it goes now (fifo and commit timing never cost a
     * client its connection); one waiting for its acquire point keeps explicit sync's limit */
    while (s->sq.n >= SOBJ_MAX_PENDING && s->tm && !s->sq_src && !s->sq_polling) {
        Pend *f = sobjq_front(&s->sq);
        if (f->acq.tl && sobj_signalled(f->acq) != 1) break;
        int n = s->sq.n;
        s->tm->barrier = 0;
        f->tu.has_target = f->tu.wait_barrier = 0;
        sq_drain(s);
        if (s->sq.n == n) break;
    }
    Pend *e = calloc(1, sizeof *e);
    if (!e) { wl_client_post_no_memory(c); return; }
    pend_take(s, e);
    e->tu = tu;
    if (sobjq_push(&s->sq, e)) { pend_free(e); wl_client_post_no_memory(c); return; }
    if (s->sq.n == 1) sq_drain(s);
}

/* A commit's state becomes current (at wl_surface.commit, or later once its acquire point is signalled) */
static void surface_apply(Surf *s) {
    s->tf = s->p_tf;
    sobj_unref(s->p_acq.tl);                    /* waited for */
    s->p_acq.tl = NULL;
    /* color-management-v1 and color-representation-v1 (wlcolor.h): a new conversion converts all of the next buffer */
    int cc = wlcolor_commit(s->res, s->p_attached ? s->p_buf != NULL : s->content);
    if (cc < 0) return;
    if (cc > 0 && s->p_attached) { free(s->px); s->px = NULL; }
    if (s->p_attached) {
        take_buffer(s, s->p_buf, commit_damage(s, s->p_buf), &s->p_rel);
        if (s->p_buf) { wl_list_remove(&s->p_buf_destroy.link); wl_list_init(&s->p_buf_destroy.link); }
        s->p_buf = NULL;
        s->p_attached = 0;
    }
    else if (s->p_ds_on || s->p_db_on) s->dmg_full = 1;     /* damage with no new buffer: shown again as it is */
    else { s->dmg_full = 0; s->dmg = (BufBox){ 0, 0, 0, 0 }; }  /* a commit of state only */
    sobj_release(&s->p_rel);                    /* (none left: take_buffer took it, or no buffer had one) */
    s->p_ds_on = s->p_db_on = 0;
    if (s->p_alpha != s->alpha) { s->alpha = s->p_alpha; s->dmg_full = 1; }   /* a new opacity: all of it again */
    if (s->p_icon_set) {                        /* xdg_toplevel_icon_manager_v1.set_icon, double-buffered */
        wlicon_unref(s->icon);
        s->icon = s->p_icon;
        s->p_icon = NULL;
        s->p_icon_set = 0;
        if (s->mapped) emit(s, "icon", "{\"size\":%d}", s->icon ? s->icon->size : 0);
    }
    s->bscale = s->p_bscale;
    apply_viewport(s);
    if (s->p_input_set) {
        WlRgn t = s->input;                 /* the pending one is overwritten by the next request */
        s->input = s->p_input;
        s->p_input = t;
        s->has_input = s->p_has_input;
        s->p_input_set = 0;
    }
    wl_list_insert_list(s->frames.prev, &s->p_frames);
    wl_list_init(&s->p_frames);
    wl_list_insert_list(s->feedback.prev, &s->p_feedback);
    wl_list_init(&s->p_feedback);
    if (s->role == R_CURSOR) {
        s->cursor_hx = s->p_hx;
        s->cursor_hy = s->p_hy;
        if (s == cursor_surf) cursor_gen++;
        return;
    }
    if (s->role == R_DNDICON) {
        dnd_icon_damage();
        s->dnd_x += s->p_dnd_x;
        s->dnd_y += s->p_dnd_y;
        s->p_dnd_x = s->p_dnd_y = 0;
        dnd_icon_damage();
        return;
    }
    s->p_dnd_x = s->p_dnd_y = 0;
    if (s->p_geom) {
        s->gx = s->p_gx; s->gy = s->p_gy; s->gw = s->p_gw; s->gh = s->p_gh;
        s->has_geom = 1;
        s->p_geom = 0;
    }
    wlshell_commit(s->id);              /* double-buffered state of the shell extras (a blur region) */
    cons_commit(s);                     /* zwp_locked_pointer_v1 / zwp_confined_pointer_v1.set_region */
    /* wl_subsurface.set_position takes effect when the parent's commit is applied (a held one brings the places it was
     * committed with, Pend.kids); a subsurface's own commit doesn't move it */
    for (int i = 0; i < s->nkids; i++) {
        Surf *k = s->kids[i];
        if (k->role != R_SUB) continue;
        int x = k->p_sx, y = k->p_sy, known = !s->p_kids_set;
        for (int j = 0; s->p_kids_set && j < s->p_nkid; j++)
            if (s->p_kid_id[j] == k->id) { x = s->p_kid_x[j]; y = s->p_kid_y[j]; known = 1; break; }
        if (known && (k->sx != x || k->sy != y)) { k->sx = x; k->sy = y; damage_sub(k, 1); }
    }
    s->p_kids_set = 0;
    kids_restack(s);                    /* wl_subsurface.place_above/place_below */
    surface_commit_role(s);
}

static void srf_transform(struct wl_client *c, struct wl_resource *r, int32_t t) {
    (void)c;
    Surf *s = wl_resource_get_user_data(r);
    if (t < WL_OUTPUT_TRANSFORM_NORMAL || t > WL_OUTPUT_TRANSFORM_FLIPPED_270) {
        wl_resource_post_error(r, WL_SURFACE_ERROR_INVALID_TRANSFORM, "buffer transform %d is not a wl_output.transform", t);
        return;
    }
    if (s) s->p_tf = t;
}
static void srf_scale(struct wl_client *c, struct wl_resource *r, int32_t sc) {
    (void)c;
    Surf *s = wl_resource_get_user_data(r);
    if (sc < 1) { wl_resource_post_error(r, WL_SURFACE_ERROR_INVALID_SCALE, "buffer scale must be positive"); return; }
    if (s) s->p_bscale = sc > 8 ? 8 : sc;
}
static void srf_offset(struct wl_client *c, struct wl_resource *r, int32_t x, int32_t y) {
    (void)c;
    Surf *s = wl_resource_get_user_data(r);
    s->p_dnd_x += x;
    s->p_dnd_y += y;
}

static const struct wl_surface_interface surface_impl = {
    .destroy = srf_destroy, .attach = srf_attach, .damage = srf_damage, .frame = srf_frame,
    .set_opaque_region = srf_opaque, .set_input_region = srf_input, .commit = srf_commit,
    .set_buffer_transform = srf_transform, .set_buffer_scale = srf_scale, .damage_buffer = srf_damage_buffer,
    .offset = srf_offset,
};

static void unmap_popup(Surf *s) {
    for (int i = 0; i < npopups; i++)
        if (popups[i] == s) {
            popup_box_damage(s);
            memmove(popups + i, popups + i + 1, sizeof *popups * (size_t)(npopups - i - 1));
            npopups--;
            break;
        }
}

/* ---- windows that belong to another: dialogs (xdg_toplevel.set_parent, xdg-foreign-v2, xdg-dialog-v1) ----
 * JS learns each toplevel's owner and whether it is modal ("parent" event, and in "map"): the theme
 * opens a dialog over its owner, moves it with it and keeps a modal one above it (sdk/dialogmodel.js).
 * Here a modal dialog takes its owner's clicks, wheel and keyboard. */

static void emit_owner(Surf *s) {
    emit(s, "parent", "{\"parent\":%d,\"modal\":%s}", s->owner ? s->owner->id : 0, s->modal ? "true" : "false");
}

/* by: the zxdg_imported_v2 that asks (NULL: the window itself, with xdg_toplevel.set_parent). A
 * parent that would make a loop is ignored. */
static void set_owner(Surf *s, Surf *p, void *by) {
    for (Surf *q = p; q; q = q->owner) if (q == s) return;
    s->owner_by = p ? by : NULL;
    if (s->owner == p) return;
    s->owner = p;
    if (s->mapped) emit_owner(s);
}

static void set_modal(Surf *s, int on) {
    if (!s || s->modal == !!on) return;
    s->modal = !!on;
    if (s->mapped) emit_owner(s);
}

/* The modal dialog that holds this window's input (the last of a chain of them), or NULL. */
static Surf *modal_over(Surf *s) {
    Surf *m = NULL;
    for (int depth = 0; s && depth < 8; depth++) {
        Surf *next = NULL;
        for (int i = 0; i < MAX_SURF && !next; i++) {
            Surf *k = surfs[i];
            if (k && k->owner == s && k->modal && k->mapped && k->role == R_TOPLEVEL) next = k;
        }
        if (next) m = next;
        s = next;
    }
    return m;
}

/* A window that goes away leaves its dialogs to its own owner (xdg-shell's rule for set_parent). */
static void orphan_dialogs(Surf *s) {
    for (int i = 0; i < MAX_SURF; i++)
        if (surfs[i] && surfs[i] != s && surfs[i]->owner == s) set_owner(surfs[i], s->owner, NULL);
}

/* xdg-foreign-v2: an app exports its toplevel as a handle and hands it to another process (a portal's
 * file dialog, a helper of its own), which imports it and puts its window over it. The handle is 128
 * random bits in hex: it can't be guessed, and it stops working when the surface goes away. */
typedef struct { struct wl_resource *res; Surf *s; char handle[33]; struct wl_list link; } Export;
typedef struct { struct wl_resource *res; Export *e; struct wl_list link; } Import;
static struct wl_list exports, imports;

/* What an import set stops counting: its dialogs go back to having no owner. */
static void import_unset(Import *im) {
    for (int i = 0; i < MAX_SURF; i++)
        if (surfs[i] && surfs[i]->owner_by == im) set_owner(surfs[i], NULL, NULL);
}

/* The exported surface or the export is gone: every import of it is told, and is inert from then on. */
static void export_drop(Export *e) {
    Import *im;
    wl_list_for_each(im, &imports, link)
        if (im->e == e) {
            im->e = NULL;
            import_unset(im);
            zxdg_imported_v2_send_destroyed(im->res);
        }
    e->s = NULL;
}

static void foreign_surface_gone(Surf *s) {
    Export *e;
    wl_list_for_each(e, &exports, link) if (e->s == s) export_drop(e);
}

int wl_foreign_surface(const char *handle) {
    if (!dpy || !handle || !handle[0]) return 0;
    Export *e;
    wl_list_for_each(e, &exports, link)
        if (e->s && !strcmp(e->handle, handle)) return e->s->role == R_TOPLEVEL ? e->s->id : 0;
    return 0;
}

static void exported_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static const struct zxdg_exported_v2_interface exported_impl = { .destroy = exported_destroy };
static void exported_gone(struct wl_resource *r) {
    Export *e = wl_resource_get_user_data(r);
    export_drop(e);
    wl_list_remove(&e->link);
    free(e);
}
static void exporter_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static void exporter_export(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *surface) {
    Surf *s = wl_resource_get_user_data(surface);
    if (!s || s->role != R_TOPLEVEL || !s->top) {
        wl_resource_post_error(r, ZXDG_EXPORTER_V2_ERROR_INVALID_SURFACE, "surface is not an xdg_toplevel");
        return;
    }
    unsigned char rnd[16];
    Export *e = calloc(1, sizeof *e);
    struct wl_resource *x = e && getrandom(rnd, sizeof rnd, 0) == (ssize_t)sizeof rnd
        ? wl_resource_create(c, &zxdg_exported_v2_interface, wl_resource_get_version(r), id) : NULL;
    if (!x) { free(e); wl_client_post_no_memory(c); return; }
    for (int i = 0; i < 16; i++) snprintf(e->handle + 2 * i, 3, "%02x", rnd[i]);
    e->res = x;
    e->s = s;
    wl_list_insert(&exports, &e->link);
    wl_resource_set_implementation(x, &exported_impl, e, exported_gone);
    zxdg_exported_v2_send_handle(x, e->handle);
}
static const struct zxdg_exporter_v2_interface exporter_impl = { .destroy = exporter_destroy, .export_toplevel = exporter_export };
static void bind_exporter(struct wl_client *c, void *data, uint32_t ver, uint32_t id) {
    (void)data;
    struct wl_resource *r = wl_resource_create(c, &zxdg_exporter_v2_interface, (int)ver, id);
    if (!r) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(r, &exporter_impl, NULL, NULL);
}

static void imported_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static void imported_parent_of(struct wl_client *c, struct wl_resource *r, struct wl_resource *surface) {
    (void)c;
    Import *im = wl_resource_get_user_data(r);
    Surf *s = wl_resource_get_user_data(surface);
    if (!s || s->role != R_TOPLEVEL || !s->top) {
        wl_resource_post_error(r, ZXDG_IMPORTED_V2_ERROR_INVALID_SURFACE, "surface is not an xdg_toplevel");
        return;
    }
    if (im->e && im->e->s) set_owner(s, im->e->s, im);
}
static const struct zxdg_imported_v2_interface imported_impl = { .destroy = imported_destroy, .set_parent_of = imported_parent_of };
static void imported_gone(struct wl_resource *r) {
    Import *im = wl_resource_get_user_data(r);
    import_unset(im);
    wl_list_remove(&im->link);
    free(im);
}
static void importer_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static void importer_import(struct wl_client *c, struct wl_resource *r, uint32_t id, const char *handle) {
    Import *im = calloc(1, sizeof *im);
    struct wl_resource *x = im ? wl_resource_create(c, &zxdg_imported_v2_interface, wl_resource_get_version(r), id) : NULL;
    if (!x) { free(im); wl_client_post_no_memory(c); return; }
    im->res = x;
    Export *e;
    wl_list_for_each(e, &exports, link) if (e->s && !strcmp(e->handle, handle)) { im->e = e; break; }
    wl_list_insert(&imports, &im->link);
    wl_resource_set_implementation(x, &imported_impl, im, imported_gone);
    if (!im->e) zxdg_imported_v2_send_destroyed(x);    /* unknown or no longer valid: inert */
}
static const struct zxdg_importer_v2_interface importer_impl = { .destroy = importer_destroy, .import_toplevel = importer_import };
static void bind_importer(struct wl_client *c, void *data, uint32_t ver, uint32_t id) {
    (void)data;
    struct wl_resource *r = wl_resource_create(c, &zxdg_importer_v2_interface, (int)ver, id);
    if (!r) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(r, &importer_impl, NULL, NULL);
}

/* xdg-dialog-v1: the window says it is a dialog, and whether it is modal (GTK 4 and Qt 6 do). */
static void dlg_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static void dlg_modal(struct wl_client *c, struct wl_resource *r) { (void)c; set_modal(wl_resource_get_user_data(r), 1); }
static void dlg_unmodal(struct wl_client *c, struct wl_resource *r) { (void)c; set_modal(wl_resource_get_user_data(r), 0); }
static const struct xdg_dialog_v1_interface dialog_impl = { .destroy = dlg_destroy, .set_modal = dlg_modal, .unset_modal = dlg_unmodal };
static void dlg_gone(struct wl_resource *r) {
    Surf *s = wl_resource_get_user_data(r);
    if (!s || s->dlg != r) return;
    s->dlg = NULL;
    set_modal(s, 0);
}
static void wmd_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static void wmd_get(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *toplevel) {
    Surf *s = wl_resource_get_user_data(toplevel);
    if (s && s->dlg) { wl_resource_post_error(r, XDG_WM_DIALOG_V1_ERROR_ALREADY_USED, "the toplevel already has a dialog object"); return; }
    struct wl_resource *d = wl_resource_create(c, &xdg_dialog_v1_interface, wl_resource_get_version(r), id);
    if (!d) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(d, &dialog_impl, s, dlg_gone);
    if (s) s->dlg = d;
}
static const struct xdg_wm_dialog_v1_interface wm_dialog_impl = { .destroy = wmd_destroy, .get_xdg_dialog = wmd_get };
static void bind_wm_dialog(struct wl_client *c, void *data, uint32_t ver, uint32_t id) {
    (void)data;
    struct wl_resource *r = wl_resource_create(c, &xdg_wm_dialog_v1_interface, (int)ver, id);
    if (!r) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(r, &wm_dialog_impl, NULL, NULL);
}

static void dnd_surface_gone(Surf *s);
static void kbi_surface_gone(struct wl_resource *ksi);
static void surface_gone(struct wl_resource *r) {
    Surf *s = wl_resource_get_user_data(r);
    wlt_gone(s->tm);                    /* (its held updates go with explicit sync's queue: sobj_surface_gone) */
    s->tm = NULL;
    if (s->xw) { xwm_surface_gone(s->xw); s->xw = NULL; }
    if (pointer_focus == s) { pointer_focus = NULL; buttons_held = 0; }
    key_focus_gone(s);
    dnd_surface_gone(s);
    unmap_popup(s);
    if (s->role == R_TOPLEVEL && s->mapped) emit(s, "unmap", "{}");
    orphan_dialogs(s);
    foreign_surface_gone(s);
    if (s->dlg) wl_resource_set_user_data(s->dlg, NULL);
    if (s->ksi) kbi_surface_gone(s->ksi);
    if (s->parent) {
        Surf *p = s->parent;
        if (s->role == R_SUB) damage_sub(s, 1); else damage_node(p);
        kid_remove(p, s);
    }
    for (int i = 0; i < s->nkids; i++) s->kids[i]->parent = NULL;
    for (int i = 0; i < MAX_SURF; i++) {
        if (surfs[i] == s) surfs[i] = NULL;
        else if (surfs[i] && surfs[i]->parent == s) surfs[i]->parent = NULL;
    }
    if (s->p_buf) wl_list_remove(&s->p_buf_destroy.link);
    struct wl_resource *cb, *tmp;
    wl_resource_for_each_safe(cb, tmp, &s->p_frames) wl_resource_destroy(cb);
    wl_resource_for_each_safe(cb, tmp, &s->frames) wl_resource_destroy(cb);
    wl_resource_for_each_safe(cb, tmp, &s->p_feedback) { wp_presentation_feedback_send_discarded(cb); wl_resource_destroy(cb); }
    wl_resource_for_each_safe(cb, tmp, &s->feedback) { wp_presentation_feedback_send_discarded(cb); wl_resource_destroy(cb); }
    wl_resource_for_each_safe(cb, tmp, &s->sent_feedback) { wp_presentation_feedback_send_discarded(cb); wl_resource_destroy(cb); }
    if (s->viewport) wl_resource_set_user_data(s->viewport, NULL);
    if (s->sub) wl_resource_set_user_data(s->sub, NULL);
    if (s->frac) wl_resource_set_user_data(s->frac, NULL);
    if (s->am) wl_resource_set_user_data(s->am, NULL);
    wlicon_unref(s->p_icon);
    wlicon_unref(s->icon);
    free(s->pos);
    if (s->kde) wl_resource_set_user_data(s->kde, NULL);
    if (s->deco) wl_resource_set_user_data(s->deco, NULL);
    /* a client may destroy the wl_surface before its role objects: they must not keep the freed Surf, or set_parent,
     * get_xdg_dialog and the rest would read and write it (every handler takes a NULL as "gone") */
    if (s->top) wl_resource_set_user_data(s->top, NULL);
    if (s->popup) wl_resource_set_user_data(s->popup, NULL);
    if (s->xdg) wl_resource_set_user_data(s->xdg, NULL);
    if (s->node) damage_node(s);
    if (fs_surf == s) { fs_surf = NULL; ui.dirty = 1; damage_add((Box){ 0, 0, ui.width, ui.height }); }
    if (cursor_surf == s) { cursor_surf = NULL; cursor_mode = 0; cursor_gen++; }
    if (constraint && constraint->surf == s) { constraint->surf = NULL; constraint->active = 0; }
    constraint_update();                /* s may have been the window with the keyboard */
    if (s->dmabuf) queue_release(s->dmabuf, &s->rel);
    else sobj_release(&s->rel);
    sobj_surface_gone(s);
    gpu_tex_free(s->tex);
    wlrgn_free(&s->input);
    wlrgn_free(&s->p_input);
    free(s->px);
    free(s);
}

/* ---- wl_compositor / wl_region ---- */

static void rgn_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static void rgn_op(struct wl_client *c, struct wl_resource *r, int sub, int x, int y, int w, int h) {
    if (wlrgn_push(wl_resource_get_user_data(r), sub, x, y, w, h)) wl_client_post_no_memory(c);
}
static void rgn_add(struct wl_client *c, struct wl_resource *r, int32_t x, int32_t y, int32_t w, int32_t h) { rgn_op(c, r, 0, x, y, w, h); }
static void rgn_sub(struct wl_client *c, struct wl_resource *r, int32_t x, int32_t y, int32_t w, int32_t h) { rgn_op(c, r, 1, x, y, w, h); }
static const struct wl_region_interface region_impl = { .destroy = rgn_destroy, .add = rgn_add, .subtract = rgn_sub };
static void rgn_gone(struct wl_resource *r) {
    WlRgn *g = wl_resource_get_user_data(r);
    wlrgn_free(g);
    free(g);
}

static void comp_create_surface(struct wl_client *c, struct wl_resource *r, uint32_t id) {
    int slot = -1;
    for (int i = 0; i < MAX_SURF; i++) if (!surfs[i]) { slot = i; break; }
    Surf *s = slot >= 0 ? calloc(1, sizeof *s) : NULL;
    struct wl_resource *res = s ? wl_resource_create(c, &wl_surface_interface, wl_resource_get_version(r), id) : NULL;
    if (!res) { free(s); wl_client_post_no_memory(c); return; }
    s->res = res;
    s->client = c;
    s->id = next_id++;
    wl_list_init(&s->p_frames);
    wl_list_init(&s->frames);
    wl_list_init(&s->p_feedback);
    wl_list_init(&s->feedback);
    wl_list_init(&s->sent_feedback);
    wl_list_init(&s->p_buf_destroy.link);
    s->vsw = s->p_vsw = -1;
    s->bscale = s->p_bscale = 1;
    s->fslot = -1;
    s->p_alpha = s->alpha = UINT32_MAX;
    s->sq_fd = -1;
    surfs[slot] = s;
    wl_resource_set_implementation(res, &surface_impl, s, surface_gone);
    if (c == xwl_client) xwm_surface_created(id);   /* WL_SURFACE_ID may have come first */
}

static void comp_create_region(struct wl_client *c, struct wl_resource *r, uint32_t id) {
    WlRgn *g = calloc(1, sizeof *g);
    struct wl_resource *res = g ? wl_resource_create(c, &wl_region_interface, wl_resource_get_version(r), id) : NULL;
    if (!res) { free(g); wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(res, &region_impl, g, rgn_gone);
}

static const struct wl_compositor_interface compositor_impl = {
    .create_surface = comp_create_surface, .create_region = comp_create_region,
};

static void bind_compositor(struct wl_client *c, void *data, uint32_t ver, uint32_t id) {
    (void)data;
    struct wl_resource *r = wl_resource_create(c, &wl_compositor_interface, (int)ver, id);
    if (!r) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(r, &compositor_impl, NULL, NULL);
}

/* ---- wl_subcompositor ---- */

static void sub_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static void sub_position(struct wl_client *c, struct wl_resource *r, int32_t x, int32_t y) {
    (void)c;
    Surf *s = wl_resource_get_user_data(r);
    if (s) { s->p_sx = x; s->p_sy = y; }
}
/* Removes k from p's children, keeping the order (and how many are under p) */
static void kid_remove(Surf *p, Surf *k) {
    for (int i = 0; i < p->nkids; i++)
        if (p->kids[i] == k) {
            if (i < p->nbelow) p->nbelow--;
            memmove(p->kids + i, p->kids + i + 1, sizeof *p->kids * (size_t)(p->nkids - i - 1));
            p->nkids--;
            return;
        }
}
/* wl_subsurface.place_above/place_below: the reference must be the parent or a sibling, never the subsurface itself
 * (bad_surface). The order is pending until the parent's commit (surface_apply → kids_restack): p_z lists the
 * stack bottom first by surface id, the parent's own id among them. */
static void sub_place(struct wl_resource *r, struct wl_resource *sibling, int above) {
    Surf *s = wl_resource_get_user_data(r), *o = sibling ? wl_resource_get_user_data(sibling) : NULL;
    if (!s || !s->parent) return;                   /* inert: its wl_surface or its parent is gone */
    Surf *p = s->parent;
    if (!o || o == s || (o != p && (o->parent != p || o->role != R_SUB))) {
        wl_resource_post_error(r, WL_SUBSURFACE_ERROR_BAD_SURFACE, "the reference surface is neither the parent nor a sibling");
        return;
    }
    if (!p->p_zn) {                                  /* the pending order starts from the current one */
        for (int i = 0; i < p->nbelow; i++) p->p_z[p->p_zn++] = p->kids[i]->id;
        p->p_z[p->p_zn++] = p->id;
        for (int i = p->nbelow; i < p->nkids; i++) p->p_z[p->p_zn++] = p->kids[i]->id;
    }
    int n = 0;
    for (int i = 0; i < p->p_zn; i++) if (p->p_z[i] != s->id) p->p_z[n++] = p->p_z[i];
    if (n == p->p_zn) {                              /* a new one not yet in the pending order: on top */
        if (n >= (int)(sizeof p->p_z / sizeof p->p_z[0])) return;
    }
    p->p_zn = n;
    int at = n;
    for (int i = 0; i < n; i++) if (p->p_z[i] == o->id) { at = above ? i + 1 : i; break; }
    memmove(p->p_z + at + 1, p->p_z + at, sizeof p->p_z[0] * (size_t)(n - at));
    p->p_z[at] = s->id;
    p->p_zn++;
}
static void sub_above(struct wl_client *c, struct wl_resource *r, struct wl_resource *sibling) { (void)c; sub_place(r, sibling, 1); }
static void sub_below(struct wl_client *c, struct wl_resource *r, struct wl_resource *sibling) { (void)c; sub_place(r, sibling, 0); }
/* The pending order applied (the parent's commit): children not in it (new since) stay on top in their order */
static void kids_restack(Surf *p) {
    if (!p->p_zn) return;
    Surf *order[16];
    int n = 0, below = -1;
    for (int i = 0; i < p->p_zn; i++) {
        if (p->p_z[i] == p->id) { below = n; continue; }
        for (int j = 0; j < p->nkids; j++)
            if (p->kids[j]->id == p->p_z[i]) { int dup = 0; for (int k = 0; k < n; k++) dup |= order[k] == p->kids[j]; if (!dup && n < 16) order[n++] = p->kids[j]; break; }
    }
    for (int j = 0; j < p->nkids; j++) {
        int in = 0;
        for (int k = 0; k < n; k++) in |= order[k] == p->kids[j];
        if (!in && n < 16) order[n++] = p->kids[j];
    }
    p->p_zn = 0;
    if (n != p->nkids) return;                      /* (never: every child is placed once) */
    memcpy(p->kids, order, sizeof *order * (size_t)n);
    p->nbelow = below < 0 ? 0 : below;
    for (int i = 0; i < n; i++) damage_sub(p->kids[i], 1);
}
/* (its commits apply as a desynchronized one's; the mode only tells fifo-v1 to ignore wait_barrier, timing.h) */
static void sub_sync(struct wl_client *c, struct wl_resource *r) { (void)c; Surf *s = wl_resource_get_user_data(r); if (s) s->sub_sync = 1; }
static void sub_desync(struct wl_client *c, struct wl_resource *r) { (void)c; Surf *s = wl_resource_get_user_data(r); if (s) s->sub_sync = 0; }
static const struct wl_subsurface_interface subsurface_impl = {
    .destroy = sub_destroy, .set_position = sub_position, .place_above = sub_above, .place_below = sub_below,
    .set_sync = sub_sync, .set_desync = sub_desync,
};

static void sub_gone(struct wl_resource *r) {
    Surf *s = wl_resource_get_user_data(r);
    if (!s) return;
    if (s->parent) {
        Surf *p = s->parent;
        damage_sub(s, 1);                   /* unmapped at once: the window under it, before it is unlinked */
        kid_remove(p, s);
    }
    s->parent = NULL;
    s->sub = NULL;
    s->role = R_NONE;
}

/* 1 if s is a or one of a's parents (a subsurface's or a menu's). A surface made a child of itself or of its own
 * descendant would close a cycle, and the walks of the tree (origin, damage_node, paint_tree, surface_at) would
 * recurse or loop for ever: the requests that set a parent refuse it. A chain longer than MAX_SURF is a cycle. */
static int surf_in_chain(const Surf *a, const Surf *s) {
    for (int n = 0; a && n <= MAX_SURF; n++, a = a->parent) if (a == s) return 1;
    return a != NULL;
}

/* 1 if to can be reached from `from` along the edges the walks follow downwards: a surface's subsurfaces (kids[],
 * paint_tree, surface_at, ...) and its menus (popups whose parent it is, origin). Linking to as from's child (or
 * menu) would close a cycle when it is reached already. Every surface is visited once at most. */
static int surf_reaches(Surf *from, const Surf *to) {
    Surf *stack[MAX_SURF + 1], *seen[MAX_SURF + 1];
    int ns = 0, nseen = 0;
    stack[ns++] = from;
    while (ns) {
        Surf *a = stack[--ns];
        if (a == to) return 1;
        int dup = 0;
        for (int i = 0; i < nseen && !dup; i++) dup = seen[i] == a;
        if (dup) continue;
        if (nseen > MAX_SURF) return 1;             /* more than every surface: a cycle already */
        seen[nseen++] = a;
        for (int i = 0; i < a->nkids; i++) { if (ns > MAX_SURF) return 1; stack[ns++] = a->kids[i]; }
        for (int i = 0; i < MAX_SURF; i++)
            if (surfs[i] && surfs[i] != a && surfs[i]->parent == a && surfs[i]->role == R_POPUP) {
                if (ns > MAX_SURF) return 1;                /* more edges than surfaces: a cycle already */
                stack[ns++] = surfs[i];
            }
    }
    return 0;
}

static void subc_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static void subc_get(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *surface, struct wl_resource *parent) {
    Surf *s = wl_resource_get_user_data(surface), *p = wl_resource_get_user_data(parent);
    if (!s || !p) { wl_resource_post_error(r, WL_SUBCOMPOSITOR_ERROR_BAD_SURFACE, "the wl_surface is gone"); return; }
    /* one wl_subsurface per wl_surface, and not for a surface that has another role (window, menu, cursor, drag icon) or
     * an xdg_surface that may take one: a subsurface that became a menu too was linked twice (kids[] and parent) */
    if (s->sub || s->xdg || s->top || s->popup || s->role == R_TOPLEVEL || s->role == R_POPUP || s->role == R_CURSOR ||
        s->role == R_DNDICON || s->xwrole) {
        wl_resource_post_error(r, WL_SUBCOMPOSITOR_ERROR_BAD_SURFACE, "the wl_surface already has a role");
        return;
    }
    /* wayland.xml: the parent may be neither the surface itself nor one of its descendants */
    if (surf_in_chain(p, s) || surf_reaches(s, p)) {
        wl_resource_post_error(r, WL_SUBCOMPOSITOR_ERROR_BAD_PARENT, "the parent is the surface itself or one of its descendants");
        return;
    }
    struct wl_resource *res = wl_resource_create(c, &wl_subsurface_interface, wl_resource_get_version(r), id);
    if (!res) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(res, &subsurface_impl, s, sub_gone);
    s->role = R_SUB;
    s->sub = res;
    s->sub_sync = 1;
    s->parent = p;
    if (p->nkids < 16) p->kids[p->nkids++] = s;
}
static const struct wl_subcompositor_interface subcompositor_impl = { .destroy = subc_destroy, .get_subsurface = subc_get };

static void bind_subcompositor(struct wl_client *c, void *data, uint32_t ver, uint32_t id) {
    (void)data;
    struct wl_resource *r = wl_resource_create(c, &wl_subcompositor_interface, (int)ver, id);
    if (!r) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(r, &subcompositor_impl, NULL, NULL);
}

/* ---- wl_output: one per display (docs/DISPLAYS.md) ----
 * Each display is a slot with its own global. Resources keep the slot index + 1 as user data (0
 * once the display is gone). Geometry and xdg-output carry the position in the global logical
 * space; mode is the physical one; scale is the integer one for legacy clients (they render at it
 * and LordOS downscales), and fractional-scale-v1 tells the others the exact one. */
typedef struct {
    WlOutput o;
    struct wl_global *global;
    struct wl_list res, xdg;            /* wl_output and zxdg_output_v1 resources */
    int used;
} OutSlot;
static OutSlot oslots[OUT_MAX];
static int out_main;

static int int_scale(int pct) { return (pct + 99) / 100; }

static void out_release(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static const struct wl_output_interface output_impl = { .release = out_release };
static void out_gone(struct wl_resource *r) { wl_list_remove(wl_resource_get_link(r)); }

static OutSlot *slot_of(struct wl_resource *r) {
    intptr_t i = (intptr_t)wl_resource_get_user_data(r);
    return i >= 1 && i <= OUT_MAX && oslots[i - 1].used ? &oslots[i - 1] : NULL;
}

static void send_output(struct wl_resource *r, const WlOutput *o) {
    int ver = wl_resource_get_version(r);
    /* Xwayland sees the displays in X pixels, one per device pixel on the densest one: scale 1 */
    int xs = xw_scaled(wl_resource_get_client(r));
    wl_output_send_geometry(r, xs ? xws_to_x(o->x, xw_pct) : o->x, xs ? xws_to_x(o->y, xw_pct) : o->y, o->mm_w, o->mm_h, WL_OUTPUT_SUBPIXEL_UNKNOWN, "LordOS", o->desc[0] ? o->desc : "lord-server",
                            WL_OUTPUT_TRANSFORM_NORMAL);
    wl_output_send_mode(r, WL_OUTPUT_MODE_CURRENT | WL_OUTPUT_MODE_PREFERRED, o->pw, o->ph, o->refresh > 0 ? o->refresh : 60000);
    if (ver >= 2) wl_output_send_scale(r, xs ? 1 : int_scale(o->scale));
    if (ver >= 4) { wl_output_send_name(r, o->name); wl_output_send_description(r, o->desc[0] ? o->desc : o->name); }
}

static void send_xdg_output(struct wl_resource *x, const WlOutput *o) {
    if (xw_scaled(wl_resource_get_client(x))) {
        zxdg_output_v1_send_logical_position(x, xws_to_x(o->x, xw_pct), xws_to_x(o->y, xw_pct));
        zxdg_output_v1_send_logical_size(x, xws_to_x(o->w, xw_pct), xws_to_x(o->h, xw_pct));
    } else {
        zxdg_output_v1_send_logical_position(x, o->x, o->y);
        zxdg_output_v1_send_logical_size(x, o->w, o->h);
    }
    int ver = wl_resource_get_version(x);
    /* name and description from version 2 on, version 3 included (only xdg_output.done gave way to wl_output.done):
     * Qt 6 waits for the name on 2 and later before it takes the display, or it opens on a placeholder screen */
    if (ver >= 2) { zxdg_output_v1_send_name(x, o->name); zxdg_output_v1_send_description(x, o->desc[0] ? o->desc : o->name); }
    if (ver < 3) zxdg_output_v1_send_done(x);
}

static void bind_output(struct wl_client *c, void *data, uint32_t ver, uint32_t id) {
    intptr_t i = (intptr_t)data;
    struct wl_resource *r = wl_resource_create(c, &wl_output_interface, (int)ver, id);
    if (!r) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(r, &output_impl, (void *)i, out_gone);
    OutSlot *o = i >= 1 && i <= OUT_MAX ? &oslots[i - 1] : NULL;
    if (!o || !o->used) { wl_list_init(wl_resource_get_link(r)); return; }
    wl_list_insert(&o->res, wl_resource_get_link(r));
    send_output(r, &o->o);
    if (ver >= 2) wl_output_send_done(r);
    /* a surface of this client already on that display */
    for (int k = 0; k < MAX_SURF; k++)
        if (surfs[k] && surfs[k]->client == c && (surfs[k]->outmask >> (i - 1) & 1)) wl_surface_send_enter(surfs[k]->res, r);
}

/* xdg-output (zxdg_output_manager_v1 v3): logical position and size of each wl_output */
static void xo_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static const struct zxdg_output_v1_interface xdg_output_impl = { .destroy = xo_destroy };
static void xo_gone(struct wl_resource *r) { wl_list_remove(wl_resource_get_link(r)); }
static void xom_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static void xom_get(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *output) {
    struct wl_resource *x = wl_resource_create(c, &zxdg_output_v1_interface, wl_resource_get_version(r), id);
    if (!x) { wl_client_post_no_memory(c); return; }
    OutSlot *o = slot_of(output);
    wl_resource_set_implementation(x, &xdg_output_impl, wl_resource_get_user_data(output), xo_gone);
    if (!o) { wl_list_init(wl_resource_get_link(x)); return; }
    wl_list_insert(&o->xdg, wl_resource_get_link(x));
    send_xdg_output(x, &o->o);
    if (wl_resource_get_version(x) >= 3 && wl_resource_get_version(output) >= 2) wl_output_send_done(output);
}
static const struct zxdg_output_manager_v1_interface xdg_output_mgr_impl = { .destroy = xom_destroy, .get_xdg_output = xom_get };
static void bind_xdg_output_mgr(struct wl_client *c, void *data, uint32_t ver, uint32_t id) {
    (void)data;
    struct wl_resource *r = wl_resource_create(c, &zxdg_output_manager_v1_interface, (int)ver, id);
    if (!r) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(r, &xdg_output_mgr_impl, NULL, NULL);
}

/* fractional-scale-v1: the exact scale (×120) for each surface */
static void fs1_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static const struct wp_fractional_scale_v1_interface frac_impl = { .destroy = fs1_destroy };
static void frac_gone(struct wl_resource *r) {
    Surf *s = wl_resource_get_user_data(r);
    if (s) s->frac = NULL;
}
static int pointer_scale = 100;         /* the display under the pointer: where a new window opens */
/* What a client is asked to draw at: a display below 100 % (75, 80: GitHub #158) asks for 100 % and LordOS draws the
 * buffer smaller, since several toolkits don't handle a scale below 1 (docs/DISPLAYS.md). */
static int client_pct(int pct) { return pct < 100 ? 100 : pct; }
static void fsm_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static void fsm_get(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *surface) {
    Surf *s = wl_resource_get_user_data(surface);
    if (s && s->frac) { wl_resource_post_error(r, WP_FRACTIONAL_SCALE_MANAGER_V1_ERROR_FRACTIONAL_SCALE_EXISTS, "already has one"); return; }
    struct wl_resource *f = wl_resource_create(c, &wp_fractional_scale_v1_interface, wl_resource_get_version(r), id);
    if (!f) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(f, &frac_impl, s, frac_gone);
    if (!s) return;
    s->frac = f;
    int sc = client_pct(s->pref_scale ? s->pref_scale : pointer_scale);
    wp_fractional_scale_v1_send_preferred_scale(f, (uint32_t)(sc * 120 / 100));
}
static const struct wp_fractional_scale_manager_v1_interface frac_mgr_impl = { .destroy = fsm_destroy, .get_fractional_scale = fsm_get };
static void bind_frac_mgr(struct wl_client *c, void *data, uint32_t ver, uint32_t id) {
    (void)data;
    struct wl_resource *r = wl_resource_create(c, &wp_fractional_scale_manager_v1_interface, (int)ver, id);
    if (!r) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(r, &frac_mgr_impl, NULL, NULL);
}

static void surface_leave_slot(int slot);
static void fs_follow_outputs(void);
static int oslots_used(int slot) { return oslots[slot].used; }
static void oslot_rect(int slot, float *x, float *y, float *w, float *h) {
    const WlOutput *o = &oslots[slot].o;
    *x = (float)o->x; *y = (float)o->y; *w = (float)o->w; *h = (float)o->h;
}
/* The display with most of a logical box (a window going fullscreen, a menu's parent). */
static int slot_for_box(float x0, float y0, float x1, float y1) {
    int best = -1;
    float area = 0;
    for (int i = 0; i < OUT_MAX; i++) {
        if (!oslots[i].used) continue;
        const WlOutput *o = &oslots[i].o;
        float w = fminf(x1, (float)(o->x + o->w)) - fmaxf(x0, (float)o->x), h = fminf(y1, (float)(o->y + o->h)) - fmaxf(y0, (float)o->y);
        if (w > 0 && h > 0 && w * h > area) { area = w * h; best = i; }
    }
    return best;
}

/* The slots as outpick.h takes them. */
static void pick_slots(OutPickSlot *p) {
    for (int i = 0; i < OUT_MAX; i++)
        p[i] = (OutPickSlot){ oslots[i].used, oslots[i].o.key, oslots[i].o.x, oslots[i].o.y, oslots[i].o.w, oslots[i].o.h };
}
static int slot_key(int slot) {
    OutPickSlot p[OUT_MAX];
    pick_slots(p);
    return outpick_key(p, OUT_MAX, slot);
}

static unsigned box_keys(float x0, float y0, float x1, float y1) {
    OutPickSlot p[OUT_MAX];
    pick_slots(p);
    return outpick_keys(p, OUT_MAX, x0, y0, x1, y1);
}
/* The displays a window (or a menu) is on: its box now, and the displays it was on at the last frame (enter/leave);
 * fullscreen, the one it covers; drawn in the Overview or another transform, or nowhere known yet, every display. */
static unsigned surf_keys(Surf *top) {
    if (top == fs_surf) return fs_slot < 0 ? OUTPICK_ALL : slot_key(fs_slot) < 0 ? OUTPICK_ALL : 1u << slot_key(fs_slot);
    if (top->tf_drawn) return OUTPICK_ALL;
    float x, y;
    if (!origin(top, &x, &y) || top->lw <= 0) return OUTPICK_ALL;
    unsigned k = box_keys(x + (float)top->gx, y + (float)top->gy, x + (float)(top->gx + (top->gw > 0 ? top->gw : top->lw)),
                          y + (float)(top->gy + (top->gh > 0 ? top->gh : top->lh)));
    if (k == OUTPICK_ALL) return k;
    for (int i = 0; i < OUT_MAX; i++)
        if (top->outmask >> i & 1) { int key = slot_key(i); if (key < 0) return OUTPICK_ALL; k |= 1u << key; }
    return k;
}

/* The work area of each display (logical, the menu bar and the Dock left out), as the theme computes it
 * (sdk/wayland.js → lord.wayland.workAreas); w 0: not known, the display's whole rect is used. */
static struct { int x, y, w, h; } warea[OUT_MAX];

void wl_set_work_areas(const int (*r)[4], int n) {
    memset(warea, 0, sizeof warea);
    for (int j = 0; j < n; j++) {
        if (r[j][2] <= 0 || r[j][3] <= 0) continue;
        for (int i = 0; i < OUT_MAX; i++) {              /* the display holding its middle */
            const WlOutput *o = &oslots[i].o;
            int cx = r[j][0] + r[j][2] / 2, cy = r[j][1] + r[j][3] / 2;
            if (!oslots[i].used || cx < o->x || cy < o->y || cx >= o->x + o->w || cy >= o->y + o->h) continue;
            warea[i].x = r[j][0]; warea[i].y = r[j][1];
            warea[i].w = r[j][2] < o->w ? r[j][2] : o->w;
            warea[i].h = r[j][3] < o->h ? r[j][3] : o->h;
            break;
        }
    }
}

/* the display under the pointer (where a new window opens), -1 before the pointer moved */
static int pointer_slot(void) {
    if (ptr_last_x < 0) return -1;
    OutPickSlot p[OUT_MAX];
    pick_slots(p);
    return outpick_main(p, OUT_MAX, ptr_last_x, ptr_last_y, ptr_last_x + 1, ptr_last_y + 1);
}

/* configure_bounds: the work area of the window's display (a new window's: the one under the pointer, where it opens),
 * in the window's own coordinates (an X11 window's are X pixels; Xwayland gets no xdg_toplevel, so none here) */
static void work_bounds(Surf *s, int *w, int *h) {
    int slot = s->fslot >= 0 && oslots[s->fslot].used ? s->fslot : pointer_slot();
    if (slot < 0 || !oslots[slot].used) slot = out_main;
    *w = *h = 0;
    if (slot < 0 || slot >= OUT_MAX || !oslots[slot].used) return;
    *w = warea[slot].w > 0 ? warea[slot].w : oslots[slot].o.w;
    *h = warea[slot].h > 0 ? warea[slot].h : oslots[slot].o.h;
}

void wl_set_outputs(const WlOutput *list, int n, int main) {
    if (!dpy) return;
    int keep[OUT_MAX] = { 0 };
    for (int j = 0; j < n && j < OUT_MAX; j++) {
        int slot = -1;
        for (int i = 0; i < OUT_MAX && slot < 0; i++) if (oslots[i].used && !strcmp(oslots[i].o.name, list[j].name)) slot = i;
        if (slot >= 0 && keep[slot]) slot = -1;             /* two with the same name: a new slot */
        if (slot < 0) for (int i = 0; i < OUT_MAX && slot < 0; i++) if (!oslots[i].used && !keep[i]) slot = i;
        if (slot < 0) continue;
        keep[slot] = 1;
        OutSlot *o = &oslots[slot];
        if (j == main) out_main = slot;
        if (o->used && !memcmp(&o->o, &list[j], sizeof o->o)) continue;
        o->o = list[j];
        if (!o->used) {
            o->used = 1;
            wl_list_init(&o->res);
            wl_list_init(&o->xdg);
            o->global = wl_global_create(dpy, &wl_output_interface, 4, (void *)(intptr_t)(slot + 1), bind_output);
            wlcolor_set_output(slot, o->o.chroma);
            continue;
        }
        wlcolor_set_output(slot, o->o.chroma);      /* image_description_changed, before the done below */
        struct wl_resource *r;
        wl_resource_for_each(r, &o->res) send_output(r, &o->o);
        wl_resource_for_each(r, &o->xdg) send_xdg_output(r, &o->o);
        wl_resource_for_each(r, &o->res) if (wl_resource_get_version(r) >= 2) wl_output_send_done(r);
    }
    for (int i = 0; i < OUT_MAX; i++) {
        if (!oslots[i].used || keep[i]) continue;
        surface_leave_slot(i);
        wlcolor_output_gone(i);
        struct wl_resource *r, *t;
        wl_resource_for_each_safe(r, t, &oslots[i].res) { wl_resource_set_user_data(r, NULL); wl_list_remove(wl_resource_get_link(r)); wl_list_init(wl_resource_get_link(r)); }
        wl_resource_for_each_safe(r, t, &oslots[i].xdg) { wl_resource_set_user_data(r, NULL); wl_list_remove(wl_resource_get_link(r)); wl_list_init(wl_resource_get_link(r)); }
        if (oslots[i].global) wl_global_destroy(oslots[i].global);
        memset(&oslots[i], 0, sizeof oslots[i]);
    }
    fs_follow_outputs();
}

/* ---- which displays a surface is on (enter/leave, preferred scale), once per frame ---- */

static void send_enter_leave(Surf *s, unsigned mask) {
    for (int i = 0; i < OUT_MAX; i++) {
        unsigned bit = 1u << i;
        if (!oslots[i].used || (mask & bit) == (s->outmask & bit)) continue;
        struct wl_resource *r;
        FOR_CLIENT(&oslots[i].res, s->client, r) {
            if (mask & bit) wl_surface_send_enter(s->res, r);
            else wl_surface_send_leave(s->res, r);
        }
    }
    s->outmask = mask;
}

static void set_pref_scale(Surf *s, int pct) {
    pct = client_pct(pct);
    if (s->pref_scale == pct) return;
    s->pref_scale = pct;
    if (s->frac) wp_fractional_scale_v1_send_preferred_scale(s->frac, (uint32_t)(pct * 120 / 100));
    if (wl_resource_get_version(s->res) >= 6) {
        wl_surface_send_preferred_buffer_scale(s->res, int_scale(pct));
        /* the displays are never turned (wl_output.geometry says normal): told once, with the first scale */
        if (!s->pref_tf_sent) { s->pref_tf_sent = 1; wl_surface_send_preferred_buffer_transform(s->res, WL_OUTPUT_TRANSFORM_NORMAL); }
    }
}

static void surface_outputs(Surf *s, float x, float y, int depth, int fslot) {
    if (depth > 8) return;
    if (!depth && s->lw > 0) {                      /* the window's main display: its frames follow it */
        OutPickSlot p[OUT_MAX];
        pick_slots(p);
        fslot = outpick_main(p, OUT_MAX, x, y, x + s->lw, y + s->lh);
    }
    s->fslot = fslot;
    wlcolor_surface_slot(s->res, fslot);            /* its preferred image description (wlcolor.h) */
    unsigned mask = 0;
    int best = 0;
    for (int i = 0; i < OUT_MAX; i++) {
        const WlOutput *o = &oslots[i].o;
        if (!oslots[i].used || s->lw <= 0) continue;
        if (x < o->x + o->w && x + s->lw > o->x && y < o->y + o->h && y + s->lh > o->y) {
            mask |= 1u << i;
            if (o->scale > best) best = o->scale;           /* sharp on the densest display it touches */
        }
    }
    if (mask != s->outmask) send_enter_leave(s, mask);
    if (best) set_pref_scale(s, best);
    else if (!s->pref_scale) set_pref_scale(s, pointer_scale);
    for (int k = 0; k < s->nkids; k++) surface_outputs(s->kids[k], x + s->kids[k]->sx, y + s->kids[k]->sy, depth + 1, fslot);
}

static void update_surface_outputs(void) {
    for (int i = 0; i < MAX_SURF; i++) {
        Surf *s = surfs[i];
        if (!s || s->parent || (s->role != R_TOPLEVEL && s->role != R_POPUP) || !s->content) continue;
        float x, y;
        if (origin(s, &x, &y)) surface_outputs(s, x, y, 0, -1);
    }
    for (int i = 0; i < npopups; i++) {
        float x, y;
        if (origin(popups[i], &x, &y)) surface_outputs(popups[i], x, y, 0, -1);
    }
}

static void surface_leave_slot(int slot) {
    for (int i = 0; i < MAX_SURF; i++)
        if (surfs[i] && (surfs[i]->outmask >> slot & 1)) send_enter_leave(surfs[i], surfs[i]->outmask & ~(1u << slot));
}

/* ---- wl_seat: pointer and keyboard ---- */

/* App cursor: only valid if the pointer is over one of its surfaces. */
static void ptr_set_cursor(struct wl_client *c, struct wl_resource *r, uint32_t serial, struct wl_resource *surface, int32_t x, int32_t y) {
    (void)serial;
    if (!pointer_focus || pointer_focus->client != c) return;
    Surf *s = surface ? wl_resource_get_user_data(surface) : NULL;
    /* a surface with another role (a window, a menu, a subsurface, a drag icon) is the role error (wayland.xml) */
    if (s && ((s->role != R_NONE && s->role != R_CURSOR) || s->xdg || s->sub || s->xwrole)) {
        wl_resource_post_error(r, WL_POINTER_ERROR_ROLE, "the cursor surface has another role");
        return;
    }
    if (s) { s->role = R_CURSOR; s->cursor_hx = s->p_hx = x; s->cursor_hy = s->p_hy = y; }
    cursor_surf = s;
    cursor_mode = s ? 1 : 2;
    cursor_gen++;
}
static void res_release(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }

/* cursor-shape-v1: the app asks for a shape by name (Chromium, GTK 4, Qt 6) and LordOS draws its own
 * (cursor.c); cursor_mode 3. Only valid if the pointer is over a surface of that app. */
static unsigned cursor_shape;
static void csd_set_shape(struct wl_client *c, struct wl_resource *r, uint32_t serial, uint32_t shape) {
    (void)serial;
    /* 1 default … 34 zoom_out; version 2 adds 35 dnd_ask and 36 all_resize */
    if (shape < 1 || shape > (wl_resource_get_version(r) >= 2 ? WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_ALL_RESIZE : WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_ZOOM_OUT)) {
        wl_resource_post_error(r, WP_CURSOR_SHAPE_DEVICE_V1_ERROR_INVALID_SHAPE, "invalid shape %u", shape);
        return;
    }
    /* a tablet tool's device: only while that tool is over a surface of this app (wl_tablet.c) */
    struct wl_resource *tool = wl_resource_get_user_data(r);
    if (tool ? !wl_tablet_tool_over(tool, c) : !pointer_focus || pointer_focus->client != c) return;
    cursor_surf = NULL;
    cursor_mode = 3;
    cursor_shape = shape;
    cursor_gen++;
}
static const struct wp_cursor_shape_device_v1_interface csd_impl = { .destroy = res_release, .set_shape = csd_set_shape };
static void csm_device(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *tool) {
    struct wl_resource *d = wl_resource_create(c, &wp_cursor_shape_device_v1_interface, wl_resource_get_version(r), id);
    if (!d) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(d, &csd_impl, tool, NULL);   /* tool: only compared, never used (wl_tablet_tool_over) */
}
static void csm_get_pointer(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *pointer) {
    (void)pointer;
    csm_device(c, r, id, NULL);
}
static void csm_get_tablet(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *tool) {
    csm_device(c, r, id, tool);         /* a tablet tool's cursor (tablet-v2, wl_tablet.c) */
}
static const struct wp_cursor_shape_manager_v1_interface csm_impl = {
    .destroy = res_release, .get_pointer = csm_get_pointer, .get_tablet_tool_v2 = csm_get_tablet,
};
static void bind_csm(struct wl_client *c, void *data, uint32_t ver, uint32_t id) {
    (void)data;
    struct wl_resource *r = wl_resource_create(c, &wp_cursor_shape_manager_v1_interface, (int)ver, id);
    if (!r) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(r, &csm_impl, NULL, NULL);
}
static const struct wl_pointer_interface pointer_impl = { .set_cursor = ptr_set_cursor, .release = res_release };
static const struct wl_keyboard_interface keyboard_impl = { .release = res_release };
static const struct wl_touch_interface touch_impl = { .release = res_release };
static void link_gone(struct wl_resource *r) { wl_list_remove(wl_resource_get_link(r)); }

/* ---- idle-inhibit: a video player or a presentation keeps the screen on while its surface is shown ---- */
static struct wl_list inhibitors;
static void inh_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static const struct zwp_idle_inhibitor_v1_interface inh_impl = { .destroy = inh_destroy };
static void iim_create(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *surface) {
    struct wl_resource *i = wl_resource_create(c, &zwp_idle_inhibitor_v1_interface, wl_resource_get_version(r), id);
    if (!i) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(i, &inh_impl, surface, link_gone);   /* the surface, only compared below */
    wl_list_insert(&inhibitors, wl_resource_get_link(i));
}
static void iim_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static const struct zwp_idle_inhibit_manager_v1_interface iim_impl = { .destroy = iim_destroy, .create_inhibitor = iim_create };
static void bind_iim(struct wl_client *c, void *data, uint32_t ver, uint32_t id) {
    (void)data;
    struct wl_resource *r = wl_resource_create(c, &zwp_idle_inhibit_manager_v1_interface, (int)ver, id);
    if (!r) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(r, &iim_impl, NULL, NULL);
}

/* ---- xdg-activation: a window comes forward only with a token LordOS or the app in front gave (xdgact.c) ---- */
typedef struct { uint32_t serial; int has_serial, committed, surf; char app_id[128]; } ActReq;
static void tok_gone(struct wl_resource *r) { free(wl_resource_get_user_data(r)); }
static void tok_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
/* After commit the token is made: any other request on it is already_used (xdg-activation-v1, as wlroots) */
static ActReq *tok_open(struct wl_resource *r) {
    ActReq *q = wl_resource_get_user_data(r);
    if (q->committed) { wl_resource_post_error(r, XDG_ACTIVATION_TOKEN_V1_ERROR_ALREADY_USED, "the token was already committed"); return NULL; }
    return q;
}
static void tok_serial(struct wl_client *c, struct wl_resource *r, uint32_t serial, struct wl_resource *seat) {
    (void)c; (void)seat;                /* one seat */
    ActReq *q = tok_open(r);
    if (!q) return;
    q->serial = serial;
    q->has_serial = 1;
}
static void tok_app_id(struct wl_client *c, struct wl_resource *r, const char *app_id) {
    (void)c;
    ActReq *q = tok_open(r);
    if (q) snprintf(q->app_id, sizeof q->app_id, "%s", app_id);
}
/* The surface asking (its id: it may be gone by the commit) */
static void tok_surface(struct wl_client *c, struct wl_resource *r, struct wl_resource *surface) {
    (void)c;
    ActReq *q = tok_open(r);
    Surf *s = surface ? wl_resource_get_user_data(surface) : NULL;
    if (q) q->surf = s ? s->id : -1;
}
static const char *client_identity(struct wl_client *c);
/* Was the launch with this id (xact_take_launch: a .desktop id from apps.c, a Flatpak id from its launcher) for the
 * asking client? A Flatpak app by the identity lord-server checked itself (its .flatpak-info or security context); any
 * other app by a window it already shows whose app_id names that entry (apps_window_names), the same match that puts
 * its windows under the app in the Dock. Never for Xwayland (it speaks for every X11 app), an isolated LordOS app, or a
 * client of another sandbox's security context. Only beside a launch the person made, never alone: any app could set
 * any app_id, but one that did could already take the front by opening a new window. */
static int launch_was_for(const char *id, void *ctx) {
    struct wl_client *c = ctx;
    if (!c || c == xwl_client || app_of_client(c)) return 0;
    const char *who = client_identity(c);
    if (!strncmp(who, "flatpak:", 8)) return !strcmp(who + 8, id);
    if (secctx_of(c)) return 0;
    for (int i = 0; i < MAX_SURF; i++) {
        Surf *s = surfs[i];
        if (s && s->client == c && s->role == R_TOPLEVEL && s->mapped && !s->xw && apps_window_names(id, s->app_id)) return 1;
    }
    return 0;
}
/* Granted when the asking app has the keyboard (and the surface it names, if any, is that window or one of its
 * menus), or the serial it names is a click or key LordOS sent it a moment ago, or the person just launched it and
 * this copy took the launch over (launch_was_for); otherwise the token exists but only asks for attention. The grant
 * ends when the keyboard leaves that app (wl_set_focus) or after XACT_CLIENT_MS. */
static int droid_client(struct wl_client *c);
static void droid_link_ask(const ActReq *q, Surf *asker);
static void tok_commit(struct wl_client *c, struct wl_resource *r) {
    ActReq *q = wl_resource_get_user_data(r);
    if (q->committed) { wl_resource_post_error(r, XDG_ACTIVATION_TOKEN_V1_ERROR_ALREADY_USED, "token already committed"); return; }
    q->committed = 1;
    double now = xact_now();
    Surf *asker = q->surf > 0 ? find(q->surf) : NULL;
    if (!strcmp(q->app_id, DLNK_APP) && droid_client(c)) {     /* Android's Settings asks for LordOS's Bluetooth page: never a token */
        droid_link_ask(q, asker && asker->client == c ? asker : NULL);
        xdg_activation_token_v1_send_done(r, "none");
        return;
    }
    int focused = key_focus && key_focus->client == c && (!q->surf || (asker && toplevel_of(asker) == key_focus));
    int granted = focused || (q->has_serial && xact_serial_recent(q->serial, c, now));
    /* the person launched this app a moment ago and the copy already running took the launch over: Google Chrome's
     * process hands its command line to the running one and exits without using the launch's token, and the running
     * one asks here with no keyboard and no input to bring back the window it already had (its profile chooser, a
     * window on a desktop not in view). That launch's unused token grants this request instead, once. */
    if (!granted) granted = xact_take_launch(now, XACT_HANDOFF_MS, launch_was_for, c);
    const char *t = xact_issue_for(now, XACT_CLIENT_MS, granted, q->app_id, c);
    xdg_activation_token_v1_send_done(r, t ? t : "none");
}
static const struct xdg_activation_token_v1_interface tok_impl = {
    .set_serial = tok_serial, .set_app_id = tok_app_id, .set_surface = tok_surface, .commit = tok_commit, .destroy = tok_destroy,
};
static void act_get_token(struct wl_client *c, struct wl_resource *r, uint32_t id) {
    ActReq *q = calloc(1, sizeof *q);
    struct wl_resource *t = q ? wl_resource_create(c, &xdg_activation_token_v1_interface, wl_resource_get_version(r), id) : NULL;
    if (!t) { free(q); wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(t, &tok_impl, q, tok_gone);
}
static void act_activate(struct wl_client *c, struct wl_resource *r, const char *token, struct wl_resource *surface) {
    (void)c; (void)r;
    int res = xact_take(token, xact_now(), NULL, 0);
    Surf *s = wl_resource_get_user_data(surface);
    while (s && s->role != R_TOPLEVEL && s->parent) s = s->parent;     /* a menu or a subsurface: its window */
    if (!s || s->role != R_TOPLEVEL || !s->mapped) return;
    if (getenv("LORD_WL_DEBUG")) fprintf(stderr, "wayland: activate %d: %s\n", s->id, res == XACT_OK ? "granted" : "attention");
    emit(s, res == XACT_OK ? "activate" : "attention", "{}");
}
static void act_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static const struct xdg_activation_v1_interface act_impl = { .destroy = act_destroy, .get_activation_token = act_get_token, .activate = act_activate };
static void bind_activation(struct wl_client *c, void *data, uint32_t ver, uint32_t id) {
    (void)data;
    struct wl_resource *r = wl_resource_create(c, &xdg_activation_v1_interface, (int)ver, id);
    if (!r) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(r, &act_impl, NULL, NULL);
}
/* An input serial for this client: remembered so its activation requests can name it. real_input is 1 for a
 * real press (key or button), 0 for a focus enter; only real input lets the clipboard rule (xact_input_recent)
 * count it, so a focus change alone never stands in for the person pressing a key. */
static pid_t client_pid(struct wl_client *c);
static struct { pid_t pid; double at; } last_press;     /* the last one of the person's, and to whose window (wl_press_ms) */
static void press_note(struct wl_client *c) { if (!hands_injecting() && !viewer_owns_input()) { last_press.pid = client_pid(c); last_press.at = xact_now(); } }
static uint32_t input_serial(struct wl_client *c, int real_input) {
    uint32_t s = wl_display_next_serial(dpy);
    if (real_input) press_note(c);
    xact_note_serial(s, c, xact_now(), real_input);
    return s;
}
/* a real touch-down press, noted for wl_input.c (the touch focus client) */
void wl__note_real_input(struct wl_client *c, uint32_t serial) { press_note(c); xact_note_serial(serial, c, xact_now(), 1); }
/* A client that left: its serials stop counting (another one may get the same address). What is known of a
 * client from its connection, looked at once, while its pid is still the one that connected: sandboxed
 * (dndg_pid_sandboxed), and who it is for the keyboard shortcuts (kbi_identity: "" when it can't be told). */
/* tk: which GTK it draws with (client_toolkit), read once at its first toplevel's map (tk_read) */
/* eager: the client takes each selection as it is offered (a receive of an offer generation no paste was sent to it for):
 * it keeps its own copy and pastes from that (Android's composer), so a paste of ours waits until it has fetched the new
 * one (wl_send_paste). fetched: the offer generation it last asked for; pasted: the last one a paste reached it with. */
typedef struct { struct wl_listener gone; int sandboxed; char who[KBI_ID_MAX]; int ntops; int tk_read; char tk[8];
                 int eager; unsigned fetched, pasted; } ClientInfo;
static struct wl_listener client_created;
static void dnd_client_gone(struct wl_client *c);
static int droid_client(struct wl_client *c);
static void droid_client_gone(struct wl_client *c);
static void droid_window_gone(Surf *s);
static int droid_pkg(Surf *t, char *pkg, size_t n);
static double droid_mono_ms(void);
static void paste_client_gone(struct wl_client *c);
static void client_destroyed(struct wl_listener *l, void *data) {
    paste_client_gone(data);
    xact_client_gone(data);
    dnd_client_gone(data);
    droid_client_gone(data);
    wl_list_remove(&l->link);
    free(wl_container_of(l, (ClientInfo *)NULL, gone));
}
static void on_client_created(struct wl_listener *l, void *data) {
    (void)l;
    wlfds_client(data);
    ClientInfo *ci = calloc(1, sizeof *ci);
    if (!ci) return;
    ci->sandboxed = dndg_pid_sandboxed((int)client_pid(data));
    /* a connection lord-server made itself (Xwayland's socketpair) names lord-server: no one */
    int proc = client_pid(data) != getpid() ? kbi_peer_proc(wl_client_get_fd(data), (int)client_pid(data)) : -1;
    if (proc < 0 || !kbi_identity(proc, ci->who, sizeof ci->who)) ci->who[0] = 0;
    if (proc >= 0) close(proc);
    ci->gone.notify = client_destroyed;
    wl_client_add_destroy_listener(data, &ci->gone);
}
/* 1 if the client runs in a sandbox (Flatpak, or one that connected through a security context), or nothing
 * is known of it */
static ClientInfo *cinfo(struct wl_client *c) {
    struct wl_listener *l = c ? wl_client_get_destroy_listener(c, client_destroyed) : NULL;
    return l ? wl_container_of(l, (ClientInfo *)NULL, gone) : NULL;
}
static int client_sandboxed(struct wl_client *c) {
    if (secctx_of(c)) return 1;
    struct wl_listener *l = c ? wl_client_get_destroy_listener(c, client_destroyed) : NULL;
    if (!l) return 1;
    ClientInfo *ci = wl_container_of(l, (ClientInfo *)NULL, gone);
    return ci->sandboxed;
}
/* Who the client is for the keyboard shortcuts, checked when it connected ("" if it can't be told). A client of a
 * security context is the app its engine named (kbi_context_identity; the context is tagged after the client is
 * created, so it is looked at here), never a "program:" one. The result is valid until the next call. */
static const char *client_identity(struct wl_client *c) {
    struct wl_listener *l = c ? wl_client_get_destroy_listener(c, client_destroyed) : NULL;
    const char *who = l ? ((ClientInfo *)wl_container_of(l, (ClientInfo *)NULL, gone))->who : "";
    const SecMeta *sm = secctx_of(c);
    if (!sm) return who;
    static char ctx[KBI_ID_MAX];
    return kbi_context_identity(sm->engine, sm->app_id, who, ctx, sizeof ctx) ? ctx : "";
}

static void send_keymap(struct wl_resource *kb) {
    char *km = kb_keymap_string();
    if (!km) return;
    size_t size = strlen(km) + 1;
    int fd = memfd_create("lord-keymap", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (fd >= 0 && ftruncate(fd, (off_t)size) == 0) {
        void *m = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (m != MAP_FAILED) {
            memcpy(m, km, size);
            munmap(m, size);
            fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE | F_SEAL_SEAL);
            wl_keyboard_send_keymap(kb, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, fd, (uint32_t)size);
        }
    }
    if (fd >= 0) close(fd);
    free(km);
}

static void send_enter_keyboard(struct wl_resource *kb, Surf *s) {
    if (!wl__input(s->client, DROIDAGENT_STATE)) return;
    struct wl_array keys;
    wl_array_init(&keys);
    wl_keyboard_send_enter(kb, input_serial(s->client, 0), s->res, &keys);
    wl_array_release(&keys);
    uint32_t d, l, k, g;
    kb_mods(&d, &l, &k, &g);
    wl_keyboard_send_modifiers(kb, wl_display_next_serial(dpy), d, l, k, g);
    /* (0.8.10) what the window now believes: a modifier released after it got the keys (❖⌃→ coming back to it, ❖
     * and ⌃ still down) is compared with this, so its new state is sent. Before, it was compared with whatever went out
     * last, the release changed nothing there, and Chromium kept ⌃ held (F11 arrived as ⌃F11 and did nothing). */
    mods_sent[0] = d; mods_sent[1] = l; mods_sent[2] = k; mods_sent[3] = g;
}

static uint32_t enter_serial;           /* (defined with pointer_enter) */
static void seat_get_pointer(struct wl_client *c, struct wl_resource *r, uint32_t id) {
    struct wl_resource *p = wl_resource_create(c, &wl_pointer_interface, wl_resource_get_version(r), id);
    if (!p) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(p, &pointer_impl, NULL, link_gone);
    wl_list_insert(&pointers, wl_resource_get_link(p));
    /* the pointer is already over one of this client's surfaces (a second wl_seat, a toolkit's own pointer made
     * late): this wl_pointer is told so too, as a new wl_keyboard is, or its buttons would come with no enter */
    float ox, oy;
    if (pointer_focus && pointer_focus->client == c && origin(pointer_focus, &ox, &oy)) {
        float lx = last_x - ox, ly = last_y - oy;
        if (xw_scaled(c)) { lx = (float)xws_to_xf(lx, xw_pct); ly = (float)xws_to_xf(ly, xw_pct); }
        /* the enter's serial the client's other pointers got (pointer-warp names it) */
        wl_pointer_send_enter(p, enter_serial ? enter_serial : wl_display_next_serial(dpy), pointer_focus->res, wl_fixed_from_double(lx), wl_fixed_from_double(ly));
        if (wl_resource_get_version(p) >= 5) wl_pointer_send_frame(p);
    }
}

static void seat_get_keyboard(struct wl_client *c, struct wl_resource *r, uint32_t id) {
    struct wl_resource *k = wl_resource_create(c, &wl_keyboard_interface, wl_resource_get_version(r), id);
    if (!k) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(k, &keyboard_impl, NULL, link_gone);
    wl_list_insert(&keyboards, wl_resource_get_link(k));
    if (wl_resource_get_version(k) >= 4) wl_keyboard_send_repeat_info(k, 30, 500);
    send_keymap(k);
    if (key_focus && key_focus->client == c) send_enter_keyboard(k, key_focus);
}

static void seat_get_touch(struct wl_client *c, struct wl_resource *r, uint32_t id) {
    (void)touch_impl;
    wl_input_get_touch(c, r, id);       /* touchscreens: wl_input.c */
}

static const struct wl_seat_interface seat_impl = {
    .get_pointer = seat_get_pointer, .get_keyboard = seat_get_keyboard, .get_touch = seat_get_touch, .release = res_release,
};

static void bind_seat(struct wl_client *c, void *data, uint32_t ver, uint32_t id) {
    (void)data;
    struct wl_resource *r = wl_resource_create(c, &wl_seat_interface, (int)ver, id);
    if (!r) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(r, &seat_impl, NULL, NULL);
    wl_input_seat_caps(r);              /* pointer, keyboard and touch if there is a touchscreen */
    if (ver >= 2) wl_seat_send_name(r, "seat0");
}

void wl_keymap_changed(void) {
    if (!dpy) return;
    struct wl_resource *k;
    wl_resource_for_each(k, &keyboards) send_keymap(k);
}

/* ---- clipboard (wl_data_device_manager) ----
 * An app's text selection is read in full (text/plain) and goes to the LordOS
 * clipboard; if it is only an image (image/png), it is kept here, so it stays available when the app
 * closes and LordOS shows it in the history. While the owning app lives, the other apps
 * receive from it any format it offers (the request is forwarded to it). The LordOS
 * selection (terminal, text fields, an image from the history) is offered to the focused app. */

#define MAX_MIMES 32
#define CLIP_MAX (16u << 20)
typedef struct DOffer DOffer;
/* used: 1 once it was a selection, 2 once it started a drag (a source serves one of the two); actions: its
 * set_actions (drag and drop); offer: its drag offer that may still read it (the one under the pointer, or the
 * dropped one until it finishes) */
typedef struct { struct wl_resource *res; char mimes[MAX_MIMES][256]; int nmimes; uint32_t actions; int actions_set, used; DOffer *offer; } Source;
static Source *selection;           /* source of the app owning the selection, or NULL (LordOS) */
/* Bumped whenever the selection changes: an offer is only good for the selection it was made for,
 * and only while its client has the keyboard (an app can't keep an old offer to read later copies). */
static unsigned clip_offer_gen = 1;
/* bumped by every new selection (an app's, an X app's, LordOS's own), not when its source goes: a text read still
 * coming from an app that copied and quit is kept, one from a selection replaced since is dropped (reader_ready) */
static unsigned clip_sel_gen = 1;
/* nofiles: an isolated or sandboxed app's selection offered to lord-web, without its file lists (dndg_file_mime) */
typedef struct { Source *src; unsigned gen; int nofiles; } OfferRef;
static unsigned clip_seen;          /* LordOS clipboard generation already offered */
static unsigned char *clip_png;     /* last copied image */
static size_t clip_png_len;
static unsigned clip_img_gen;
static int clip_is_image;           /* the last thing copied was that image (and not text) */
static char clip_png_path[160];
static char clip_img_origin[128] = "linux";
static int clip_img_sensitive;
/* Rich text: an HTML version of the clipboard's text, valid while the text is the one it came with (its generation).
 * Read from an app that offers text/html beside its text, or set by Machines (a guest's rich text, sanitized by
 * lord-vm); offered again as text/html to Wayland and X11 apps. Never for a secret. */
static char *clip_html;
static size_t clip_html_len;
static unsigned clip_html_gen;          /* term_clipboard_gen() it belongs to (0: none) */
static char *clip_html_pend;            /* read from an app before its text arrived */
static size_t clip_html_pend_len;
static unsigned clip_html_pend_offer, clip_text_offer;
/* Files: the paths copied in Files (lord.clipboard.setFiles; its text is the paths) or in a Linux file manager
 * (its text/uri-list or x-special/gnome-copied-files, read beside its text and checked by urilist.c), valid
 * like the HTML while the text is the one it came with. Offered again in both formats. A cut counts only
 * when Files made it: what another app cut is pasted as a copy. Pasting them in Files copies real files, so
 * they are kept only from an app outside a sandbox (never an isolated LordOS app nor a Flatpak one, which could
 * name files they can't read for Files to copy where they can), and only when the selection's text is absent
 * or names exactly those paths (urilist.h uril_accept). Files asks before pasting them (apps/files/clipfiles.js).
 * X11 apps' lists are never read: an X client's sandbox can't be told, so their copy is text only (xwm.c). */
typedef struct { char *list; size_t len; int count, cut, own, src /* URIL_FROM_* */; unsigned gen; char from[256]; } ClipFiles;   /* list: urilist.h plist; from: the app's name */
static ClipFiles clip_files, clip_files_pend;
static unsigned clip_files_pend_offer;
#define MIME_URIS "text/uri-list"
#define MIME_GNOME_FILES "x-special/gnome-copied-files"

static int text_mime(const char *m) {
    return !strcmp(m, "text/plain;charset=utf-8") || !strcmp(m, "text/plain") || !strcmp(m, "UTF8_STRING") ||
           !strcmp(m, "STRING") || !strcmp(m, "TEXT");
}

static int client_from(struct wl_client *c);

static void src_offer(struct wl_client *c, struct wl_resource *r, const char *mime) {
    (void)c;
    Source *s = wl_resource_get_user_data(r);
    /* Offered back as written: an app can recognize its own selection by the whole name, so a
     * shortened one reads as someone else's and it drops the data. A name that doesn't fit is left out. */
    if (s->nmimes < MAX_MIMES && strlen(mime) < sizeof s->mimes[0]) snprintf(s->mimes[s->nmimes++], sizeof s->mimes[0], "%s", mime);
}
static void src_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
#define DND_ALL (WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY | WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE | WL_DATA_DEVICE_MANAGER_DND_ACTION_ASK)
static void src_actions(struct wl_client *c, struct wl_resource *r, uint32_t a) {
    (void)c;
    Source *s = wl_resource_get_user_data(r);
    if (a & ~(uint32_t)DND_ALL) { wl_resource_post_error(r, WL_DATA_SOURCE_ERROR_INVALID_ACTION_MASK, "invalid dnd actions 0x%x", a); return; }
    if (s->used) return;                /* only before start_drag (lenient: ignored, not an error) */
    s->actions = a;
    s->actions_set = 1;
}
static const struct wl_data_source_interface source_impl = { .offer = src_offer, .destroy = src_destroy, .set_actions = src_actions };
static void offer_to_focus(void);
static void dnd_source_gone(Source *s);
static void src_gone(struct wl_resource *r) {
    Source *s = wl_resource_get_user_data(r);
    dnd_source_gone(s);
    if (selection == s) {
        selection = NULL;
        clip_offer_gen++;
        if (clip_is_image) offer_to_focus();    /* the image stays, now LordOS offers it */
    }
    free(s);
}

/* The image is also saved as a file in $XDG_RUNTIME_DIR/lordos (user-only),
 * for the history preview; the last 10 are kept. */
static void store_png(const unsigned char *png, size_t n) {
    unsigned char *copy = malloc(n);
    if (!copy) return;
    memcpy(copy, png, n);
    free(clip_png);
    clip_png = copy;
    clip_png_len = n;
    clip_img_gen++;
    clip_is_image = 1;
    clip_png_path[0] = 0;
    const char *rt = getenv("XDG_RUNTIME_DIR");
    if (!rt) return;
    char dir[128], old[160];
    snprintf(dir, sizeof dir, "%s/lordos", rt);
    mkdir(dir, 0700);
    if (clip_img_gen > 10) { snprintf(old, sizeof old, "%s/clip-%u.png", dir, clip_img_gen - 10); unlink(old); }
    snprintf(clip_png_path, sizeof clip_png_path, "%s/clip-%u.png", dir, clip_img_gen);
    int fd = open(clip_png_path, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600);
    size_t off = 0;
    while (fd >= 0 && off < n) { ssize_t w = write(fd, png + off, n - off); if (w <= 0) break; off += (size_t)w; }
    if (fd < 0 || close(fd) || off != n) clip_png_path[0] = 0;
}

static void html_adopt(char *h, size_t n) {
    free(clip_html);
    clip_html = h;
    clip_html_len = n;
    clip_html_gen = h ? term_clipboard_gen() : 0;
}

/* takes f's list (f is left empty): it goes with the clipboard's current text */
static void files_adopt(ClipFiles *f) {
    free(clip_files.list);
    clip_files = *f;
    clip_files.gen = f->list ? term_clipboard_gen() : 0;
    memset(f, 0, sizeof *f);
}

/* the app behind a connection, for its share of the reads and writes that wait (fifoshare.h): its sandbox's app id
 * (security context), else its process */
static pid_t client_pid(struct wl_client *c);
static uint64_t paste_key(struct wl_client *c) {
    const SecMeta *m = secctx_of(c);
    return fifo_key(m ? m->engine : NULL, m ? m->app_id : NULL, (long)client_pid(c), (uintptr_t)c);
}

/* reading an app's selection into LordOS (files: 1 its text/uri-list, 2 its gnome-copied-files) */
typedef struct {
    int fd, image, sensitive, primary, html, html_only, files, files_only, full /* cut short */, from /* URIL_FROM_* */;
    pid_t pid;
    unsigned offer, sel;
    struct wl_event_source *ev;
    char *buf;
    size_t len, cap;
    char origin[128], name[256];    /* name: the app's app_id or window title, for Files' question ("" if none) */
    uint64_t owner;                 /* the app read (fifo_key: READERS_EACH); kept after its connection goes */
    struct wl_client *droid;        /* set when the source is an Android (sandboxed) client: its read is good only
                                     * while that client still holds the keyboard, and only for a short while (TOCTOU) */
    struct wl_event_source *deadline;   /* a droid read that doesn't finish in time is dropped */
} Reader;
static void prim_store(const char *t, size_t n, pid_t pid);
static unsigned prim_req;           /* bumped by each new primary selection: a slower, older read is dropped */

/* The reads still waiting for their app, oldest first. A selection asks its app for up to three formats and a primary
 * selection for one, each through a pipe. An app that never answers and never closes its end kept every one of those
 * pipes open here, one to three more for each selection it set: enough selections and lord-server had no file left
 * (tests/wlfds_headless.sh selection). Past READERS_MAX the oldest read is given up: it is of a selection replaced
 * several times since, and what it brought would be dropped on arrival anyway. And one app (not one connection: its
 * process, or its sandbox's app id) has READERS_EACH of them at most: past that its own oldest is given up, never
 * another app's (fifoshare.h), so an app that sets selection after selection it never answers can't end the read of
 * another app's primary selection, say. */
#define READERS_MAX 16
#define READERS_EACH 4
static Reader *readers[READERS_MAX];
static int nreaders;
static void reader_free(Reader *rd) {
    for (int i = 0; i < nreaders; i++)
        if (readers[i] == rd) { memmove(readers + i, readers + i + 1, (size_t)(nreaders - i - 1) * sizeof *readers); nreaders--; break; }
    if (rd->ev) wl_event_source_remove(rd->ev);
    if (rd->deadline) wl_event_source_remove(rd->deadline);
    close(rd->fd);
    free(rd->buf);
    free(rd);
}
/* an Android source's read that took too long: dropped rather than trusted (the window may have lost the keyboard,
 * or a background Android app may have changed the image's one clipboard string meanwhile) */
static int reader_deadline(void *data) { reader_free((Reader *)data); return 0; }
/* the keyboard moved: drop any pending Android read whose window no longer holds it, so its data never lands */
static void drop_stale_droid_readers(void) {
    struct wl_client *f = key_focus && key_focus->mapped ? key_focus->client : NULL;
    for (int i = nreaders - 1; i >= 0; i--)
        if (readers[i]->droid && readers[i]->droid != f) reader_free(readers[i]);
}

static int reader_ready(int fd, uint32_t mask, void *data) {
    Reader *rd = data;
    (void)mask;
    for (;;) {
        if (rd->len + 4096 > rd->cap) {
            size_t cap = rd->cap ? rd->cap * 2 : 8192;
            if (cap > CLIP_MAX) { rd->full = 1; break; }
            char *nb = realloc(rd->buf, cap);
            if (!nb) { rd->full = 1; break; }
            rd->buf = nb;
            rd->cap = cap;
        }
        ssize_t n = read(fd, rd->buf + rd->len, rd->cap - rd->len);
        if (n > 0) { rd->len += (size_t)n; continue; }
        if (n < 0 && (errno == EAGAIN || errno == EINTR)) return 0;
        if (n < 0) rd->full = 1;            /* an error: what came may be cut short (a file list is then dropped) */
        break;                              /* end (or error): done */
    }
    /* (TOCTOU) an Android source's data is taken only if that window still holds the keyboard right now: the read was
     * started while it was focused, but the keyboard may have moved before the client answered. */
    if (rd->droid && !(key_focus && key_focus->client == rd->droid && key_focus->mapped)) { reader_free(rd); return 0; }
    if (rd->primary) {
        if (rd->len && rd->offer == prim_req) prim_store(rd->buf, rd->len, rd->pid);   /* a newer selection wins */
    } else if (rd->html) {
        /* the text/html beside an app's text: kept with that text (whichever of the two arrives last) */
        char *h = rd->len && rd->offer == clip_offer_gen ? malloc(rd->len) : NULL;
        if (h) memcpy(h, rd->buf, rd->len);
        if (h && rd->html_only) {
            /* an app that offers rich text only: its text is the HTML without tags (a few entities back) */
            char *t = malloc(rd->len + 1);
            size_t k = 0;
            int tag = 0;
            for (size_t i = 0; t && i < rd->len; i++) {
                char c = rd->buf[i];
                if (tag) { if (c == '>') tag = 0; continue; }
                if (c == '<') { tag = 1; continue; }
                if (c == '&' && i + 3 < rd->len && !strncmp(rd->buf + i, "&lt;", 4)) { t[k++] = '<'; i += 3; continue; }
                if (c == '&' && i + 3 < rd->len && !strncmp(rd->buf + i, "&gt;", 4)) { t[k++] = '>'; i += 3; continue; }
                if (c == '&' && i + 4 < rd->len && !strncmp(rd->buf + i, "&amp;", 5)) { t[k++] = '&'; i += 4; continue; }
                t[k++] = c;
            }
            if (t && k) {
                term_set_clipboard(t, k);
                term_clipboard_mark(rd->origin, rd->sensitive);
                clip_seen = term_clipboard_gen();
                clip_is_image = 0;
                clip_text_offer = rd->offer;
                if (!rd->sensitive) { html_adopt(h, rd->len); h = NULL; }
            }
            free(t);
            free(h);
        } else if (h && clip_text_offer == rd->offer) html_adopt(h, rd->len);
        else if (h) { free(clip_html_pend); clip_html_pend = h; clip_html_pend_len = rd->len; clip_html_pend_offer = rd->offer; }
    } else if (rd->files) {
        /* the files beside an app's text, kept with that text like the HTML; another app's cut is a copy */
        int cut = 0, count = 0;
        size_t pl = 0;
        ClipFiles f = { 0 };
        f.list = rd->len && !rd->full && rd->offer == clip_offer_gen && !rd->sensitive ? uril_parse(rd->buf, rd->len, rd->files == 2, &cut, &pl, &count) : NULL;
        f.len = pl;
        f.count = count;
        f.src = rd->from;
        snprintf(f.from, sizeof f.from, "%s", rd->name);
        if (f.list && rd->files_only) {
            /* an app that offers only files: its text is their paths (the files too, if the app isn't sandboxed) */
            size_t tn = 0;
            char *t = uril_encode(f.list, f.len, URIL_PLAIN, 0, &tn);
            if (t) {
                term_set_clipboard(t, tn);
                term_clipboard_mark(rd->origin, 0);
                clip_seen = term_clipboard_gen();
                clip_is_image = 0;
                clip_text_offer = rd->offer;
                html_adopt(NULL, 0);
                if (uril_accept(f.src, NULL, 0, f.list, f.len)) files_adopt(&f);
            }
            free(t);
        } else if (f.list && clip_text_offer == rd->offer) {
            const char *t = term_clipboard();
            if (uril_accept(f.src, t, strlen(t), f.list, f.len)) files_adopt(&f);
        } else if (f.list) { free(clip_files_pend.list); clip_files_pend = f; clip_files_pend_offer = rd->offer; f.list = NULL; }
        free(f.list);
    } else if (rd->sel != clip_sel_gen) {
        /* an older selection's text or image that came after a newer copy (an X app's, LordOS's own, another Wayland
         * app's): dropped, as the HTML, files and primary readers are. It overwrote the newer copy, and the X window
         * manager then took the X CLIPBOARD back from the X app that had just copied: that app pasted "another text"
         * (the toolkit audit's gtk3-x11 clipboard check, docs/TOOLKIT-AUDIT.md) */
    } else if (rd->len && rd->image) {
        if (rd->len > 8 && !memcmp(rd->buf, "\x89PNG\r\n\x1a\n", 8)) {
            store_png((unsigned char *)rd->buf, rd->len);
            snprintf(clip_img_origin, sizeof clip_img_origin, "%s", rd->origin);
            clip_img_sensitive = rd->sensitive;
        }
    } else if (rd->len) {
        term_set_clipboard(rd->buf, rd->len);
        term_clipboard_mark(rd->origin, rd->sensitive);
        clip_seen = term_clipboard_gen();       /* not a change from LordOS */
        clip_is_image = 0;
        clip_text_offer = rd->offer;
        if (clip_html_pend && clip_html_pend_offer == rd->offer && !rd->sensitive) { html_adopt(clip_html_pend, clip_html_pend_len); clip_html_pend = NULL; }
        else html_adopt(NULL, 0);
        if (clip_files_pend.list && clip_files_pend_offer == rd->offer) {
            if (uril_accept(clip_files_pend.src, rd->buf, rd->len, clip_files_pend.list, clip_files_pend.len)) files_adopt(&clip_files_pend);
            else { free(clip_files_pend.list); memset(&clip_files_pend, 0, sizeof clip_files_pend); }
        }
    }
    reader_free(rd);
    return 0;
}
/* rd (its fd set) is read when its app writes. 0 if it can't be watched: rd is freed and its pipe closed. */
static int reader_watch(Reader *rd) {
    uint64_t owners[READERS_MAX];
    for (int i = 0; i < nreaders; i++) owners[i] = readers[i]->owner;
    int v = fifo_victim(owners, nreaders, READERS_MAX, rd->owner, READERS_EACH);
    if (v >= 0) reader_free(readers[v]);
    rd->ev = wl_event_loop_add_fd(loop, rd->fd, WL_EVENT_READABLE, reader_ready, rd);
    if (!rd->ev) { reader_free(rd); return 0; }
    if (rd->droid && loop) {        /* a droid read has a short deadline: past it, the data is dropped, not trusted */
        rd->deadline = wl_event_loop_add_timer(loop, reader_deadline, rd);
        if (rd->deadline) wl_event_source_timer_update(rd->deadline, 1000);
    }
    readers[nreaders++] = rd;
    return 1;
}

/* a second format of the same selection (files: 0 its HTML, else the kind of file list), kept with its text;
 * main: the reader of that text (where the selection comes from) */
static void read_beside(Source *s, const char *mime, int files, const Reader *main) {
    int p[2];
    if (pipe2(p, O_CLOEXEC | O_NONBLOCK)) return;
    wl_data_source_send_send(s->res, mime, p[1]);
    close(p[1]);
    Reader *rd = calloc(1, sizeof *rd);
    if (!rd) { close(p[0]); return; }
    rd->fd = p[0];
    rd->html = !files;
    rd->files = files;
    rd->from = main->from;
    rd->owner = main->owner;
    rd->droid = main->droid;        /* the text/html beside an Android source is as untrusted as its text */
    snprintf(rd->name, sizeof rd->name, "%s", main->name);
    rd->offer = clip_offer_gen;
    rd->sel = clip_sel_gen;
    reader_watch(rd);
}

static void read_selection(Source *s) {
    if (getenv("LORD_WL_DEBUG")) for (int i = 0; i < s->nmimes; i++) fprintf(stderr, "wayland: selection %s\n", s->mimes[i]);
    const char *mime = NULL;
    int image = 0;
    for (int i = 0; i < s->nmimes && !mime; i++) if (!strcmp(s->mimes[i], "text/plain;charset=utf-8")) mime = s->mimes[i];
    for (int i = 0; i < s->nmimes && !mime; i++) if (text_mime(s->mimes[i])) mime = s->mimes[i];
    /* files: the standard list first; the gnome one only says copy or cut, and a cut is pasted as a copy anyway */
    const char *files = NULL;
    for (int i = 0; i < s->nmimes && !files; i++) if (!strcmp(s->mimes[i], MIME_URIS)) files = s->mimes[i];
    for (int i = 0; i < s->nmimes && !files; i++) if (!strcmp(s->mimes[i], MIME_GNOME_FILES)) files = s->mimes[i];
    int files_only = !mime && files;
    if (files_only) mime = files;
    for (int i = 0; i < s->nmimes && !mime; i++) if (!strcmp(s->mimes[i], "image/png")) { mime = s->mimes[i]; image = 1; }
    int html_only = 0;
    for (int i = 0; i < s->nmimes && !mime; i++) if (!strcmp(s->mimes[i], "text/html")) { mime = s->mimes[i]; html_only = 1; }
    if (!mime) return;
    int p[2];
    if (pipe2(p, O_CLOEXEC | O_NONBLOCK)) return;
    wl_data_source_send_send(s->res, mime, p[1]);
    close(p[1]);
    Reader *rd = calloc(1, sizeof *rd);
    if (!rd) { close(p[0]); return; }
    rd->fd = p[0];
    rd->image = image;
    rd->html = rd->html_only = html_only;
    rd->files_only = files_only;
    if (files_only) rd->files = strcmp(files, MIME_URIS) ? 2 : 1;
    /* origin: the app_id of a window of that app; sensitive if it is a password manager
     * (KDE/GNOME convention: offers x-kde-passwordManagerHint = secret) */
    struct wl_client *cl = wl_resource_get_client(s->res);
    rd->droid = droid_client(cl) ? cl : NULL;       /* an Android source's read is time- and focus-bounded (TOCTOU) */
    for (int i = 0; i < MAX_SURF && !rd->origin[0]; i++)
        if (surfs[i] && surfs[i]->client == cl && surfs[i]->app_id[0]) snprintf(rd->origin, sizeof rd->origin, "%s", surfs[i]->app_id);
    if (!rd->origin[0]) snprintf(rd->origin, sizeof rd->origin, "linux");
    snprintf(rd->name, sizeof rd->name, "%s", strcmp(rd->origin, "linux") ? rd->origin : "");
    for (int i = 0; i < MAX_SURF && !rd->name[0]; i++)
        if (surfs[i] && surfs[i]->client == cl && surfs[i]->title[0]) snprintf(rd->name, sizeof rd->name, "%s", surfs[i]->title);
    rd->from = client_from(cl);
    rd->owner = paste_key(cl);
    for (int i = 0; i < s->nmimes; i++) if (!strcmp(s->mimes[i], "x-kde-passwordManagerHint")) rd->sensitive = 1;
    rd->offer = clip_offer_gen;
    rd->sel = clip_sel_gen;
    if (!reader_watch(rd)) return;
    /* rich text and files: their text/html and file list too, beside the text (not for an image, nor a secret) */
    if (image || html_only || files_only || rd->sensitive) return;
    int has_html = 0;
    for (int i = 0; i < s->nmimes; i++) if (!strcmp(s->mimes[i], "text/html")) has_html = 1;
    if (has_html) read_beside(s, "text/html", 0, rd);
    /* a sandboxed app's file list is not even read: its copy is text only */
    if (files && rd->from == URIL_FROM_APP) read_beside(s, files, strcmp(files, MIME_URIS) ? 2 : 1, rd);
}

/* writing to an app, without blocking the server if the app reads slowly */
typedef struct { int fd; struct wl_event_source *ev; unsigned char *buf; size_t len, off; uint64_t owner; int paste; } Writer;
static void paste_fetched(void);
/* The writes still waiting for their app, oldest first. An app that asks for the clipboard with a pipe it never
 * empties (or that is full already) kept the pipe and a copy of the clipboard here for good, one more for every
 * time it asked. Past WRITERS_MAX the oldest is given up, and past WRITERS_EACH for one app its own oldest, as with
 * the reads (READERS_MAX, READERS_EACH; one share per app, however many connections it opens): an app that asks
 * again and again never cuts short another app's paste (tests/wlfds_headless.sh writers). */
#define WRITERS_MAX 16
#define WRITERS_EACH 4
static Writer *writers[WRITERS_MAX];
static int nwriters;
static void writer_free(Writer *w) {
    for (int i = 0; i < nwriters; i++)
        if (writers[i] == w) { memmove(writers + i, writers + i + 1, (size_t)(nwriters - i - 1) * sizeof *writers); nwriters--; break; }
    if (w->ev) wl_event_source_remove(w->ev);
    close(w->fd);
    explicit_bzero(w->buf, w->len);       /* may be a password copied from Passwords */
    free(w->buf);
    int paste = w->paste;
    free(w);
    if (paste) paste_fetched();           /* a paste waited for this copy to be written (and the pipe closed) */
}

static int writer_ready(int fd, uint32_t mask, void *data) {
    Writer *w = data;
    (void)mask;
    while (w->off < w->len) {
        ssize_t n = write(fd, w->buf + w->off, w->len - w->off);
        if (n > 0) { w->off += (size_t)n; continue; }
        if (n < 0 && (errno == EAGAIN || errno == EINTR)) return 0;
        break;
    }
    writer_free(w);
    return 0;
}

/* to: the app that asked (NULL: an X app's, through the X window manager, which has no share of its own) */
static Writer *send_bytes_to(struct wl_client *to, int fd, const void *data, size_t n) {
    Writer *w = calloc(1, sizeof *w);
    if (!w || !(w->buf = malloc(n ? n : 1))) { free(w); close(fd); return NULL; }
    memcpy(w->buf, data, n);
    w->len = n;
    w->fd = fd;
    w->owner = to ? paste_key(to) : 0;
    int fl = fcntl(fd, F_GETFL);
    if (fl >= 0) fcntl(fd, F_SETFL, fl | O_NONBLOCK);
    uint64_t owners[WRITERS_MAX];
    for (int i = 0; i < nwriters; i++) owners[i] = writers[i]->owner;
    int v = fifo_victim(owners, nwriters, WRITERS_MAX, w->owner, WRITERS_EACH);
    if (v >= 0) writer_free(writers[v]);
    w->ev = wl_event_loop_add_fd(loop, fd, WL_EVENT_WRITABLE, writer_ready, w);
    if (!w->ev) { writer_free(w); return NULL; }
    writers[nwriters++] = w;
    return w;
}
static void send_bytes(int fd, const void *data, size_t n) { send_bytes_to(NULL, fd, data, n); }

/* A source marked secret (KDE/GNOME convention: it offers x-kde-passwordManagerHint, as a password manager does). */
static int source_sensitive(const Source *s) {
    for (int i = 0; s && i < s->nmimes; i++) if (!strcmp(s->mimes[i], "x-kde-passwordManagerHint")) return 1;
    return 0;
}
/* Whether the current selection is marked secret: an app's source that carries the hint, or, when LordOS owns the
 * clipboard, a text or image copied secret (Passwords, password fields). Used to keep secrets out of Android. */
static int clip_sensitive_now(void) {
    if (selection) return source_sensitive(selection);
    return clip_is_image ? clip_img_sensitive : term_clipboard_sensitive();
}

/* offers: from another app (forwarded) or from the LordOS clipboard (written) */
static void ofr_accept(struct wl_client *c, struct wl_resource *r, uint32_t serial, const char *mime) {
    (void)c; (void)r; (void)serial; (void)mime;
}
static void ofr_serve(struct wl_client *c, OfferRef *ref, const char *mime, int32_t fd);
static int paste_waits_for(struct wl_client *c, unsigned gen);
static void ofr_receive(struct wl_client *c, struct wl_resource *r, const char *mime, int32_t fd) {
    OfferRef *ref = wl_resource_get_user_data(r);
    if (!ref || ref->gen != clip_offer_gen || !key_focus || key_focus->client != c) { close(fd); return; }   /* stale, or not focused */
    ClientInfo *ci = cinfo(c);
    if (ci) {
        if (ci->pasted != ref->gen) ci->eager = 1;     /* it fetched without being told to paste: it keeps a copy */
        ci->fetched = ref->gen;
    }
    int waits = paste_waits_for(c, ref->gen);
    Writer *last = nwriters ? writers[nwriters - 1] : NULL;
    ofr_serve(c, ref, mime, fd);
    if (!waits) return;
    /* a paste waits for this: once what is written here is all in the pipe and it is closed, or now when someone
     * else writes it (another app's source) or nothing is */
    if (nwriters && writers[nwriters - 1] != last) writers[nwriters - 1]->paste = 1;
    else paste_fetched();
}
static void ofr_serve(struct wl_client *c, OfferRef *ref, const char *mime, int32_t fd) {
    Source *src = ref->src;
    /* LordOS's clipboard holding a secret (Passwords' copy) never goes to an app an AI agent's input is driving (Hands) */
    if (!src && term_clipboard_sensitive() && hands_active()) { close(fd); return; }
    /* (X30) a secret selection is never served to an Android client, even if the sensitive mark landed after the offer
     * was made: a password copied in LordOS stays out of Android. */
    if (clip_sensitive_now() && droid_client(c)) { close(fd); return; }
    if (ref->nofiles && dndg_file_mime(mime)) { close(fd); return; }
    if (src && src == selection) {
        /* A selection owned by an Android (sandboxed) client is served to any OTHER client from the text lord-server
         * read when the client set it, never by asking the Android client again: so a later Android write can't change
         * what another app pastes. If that copy is not ready, the other client gets nothing rather than live data.
         * The Android owner reading its own offer still goes to its own source. */
        if (droid_client(wl_resource_get_client(src->res)) && wl_resource_get_client(src->res) != c) {
            if (!clip_is_image && text_mime(mime) && clip_text_offer == ref->gen) { const char *t = term_clipboard(); send_bytes_to(c, fd, t, strlen(t)); return; }
            close(fd); return;
        }
        wl_data_source_send_send(src->res, mime, fd); close(fd); return;
    }
    if (!src && clip_is_image && clip_png && !strcmp(mime, "image/png")) { send_bytes_to(c, fd, clip_png, clip_png_len); return; }
    if (!src && !clip_is_image && text_mime(mime)) { const char *t = term_clipboard(); send_bytes_to(c, fd, t, strlen(t)); return; }
    size_t hn = 0;
    const char *html = !src ? wl_clip_html(&hn) : NULL;
    if (html && !strcmp(mime, "text/html")) { send_bytes_to(c, fd, html, hn); return; }
    int gnome = !strcmp(mime, MIME_GNOME_FILES);
    char *files = !src && (gnome || !strcmp(mime, MIME_URIS)) ? wl_clip_files_as(gnome ? URIL_GNOME : URIL_URI_LIST, &hn) : NULL;
    if (files) { send_bytes_to(c, fd, files, hn); free(files); return; }
    /* KDE/GNOME convention: clipboard managers skip an offer carrying this hint */
    if (!src && !clip_is_image && !strcmp(mime, "x-kde-passwordManagerHint") && term_clipboard_sensitive()) { send_bytes_to(c, fd, "secret", 6); return; }
    close(fd);
}
static void ofr_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
/* A selection offer is no drag-and-drop one: finish is invalid_finish and set_actions invalid_offer (wayland.xml) */
static void ofr_finish(struct wl_client *c, struct wl_resource *r) {
    (void)c;
    wl_resource_post_error(r, WL_DATA_OFFER_ERROR_INVALID_FINISH, "finish on a selection offer (not drag and drop)");
}
static void ofr_actions(struct wl_client *c, struct wl_resource *r, uint32_t a, uint32_t p) {
    (void)c; (void)a; (void)p;
    wl_resource_post_error(r, WL_DATA_OFFER_ERROR_INVALID_OFFER, "set_actions on a selection offer (not drag and drop)");
}
static const struct wl_data_offer_interface offer_impl = {
    .accept = ofr_accept, .receive = ofr_receive, .destroy = ofr_destroy, .finish = ofr_finish, .set_actions = ofr_actions,
};

static void offer_gone(struct wl_resource *r) { free(wl_resource_get_user_data(r)); }

static int dnd_contained(struct wl_client *c);
static int dnd_relays_files(struct wl_client *c);

/* An isolated LordOS app's or a sandboxed client's selection may name files that app can't reach: lord-web, which
 * opens a pasted list's local files and hands them to the page, gets its offer without the file lists (as for a
 * drag, DOffer.nofiles), so such a copy pastes there as text only. */
static void offer_selection(struct wl_resource *dev) {
    struct wl_client *c = wl_resource_get_client(dev);
    if (!wl__input(c, DROIDAGENT_PASS)) return;
    /* (X30) a selection marked secret is not offered to an Android client at all */
    if (clip_sensitive_now() && droid_client(c)) { wl_data_device_send_selection(dev, NULL); return; }
    /* the focused client gets every new selection, its own included (the protocol says so; its receive is
     * forwarded to its own source) */
    const char *t = term_clipboard();
    int image = !selection && clip_is_image && clip_png;
    if (!selection && !image && !t[0]) { wl_data_device_send_selection(dev, NULL); return; }
    struct wl_resource *o = wl_resource_create(c, &wl_data_offer_interface, wl_resource_get_version(dev), 0);
    if (!o) return;
    OfferRef *ref = malloc(sizeof *ref);
    if (!ref) { wl_resource_destroy(o); return; }
    ref->src = selection;
    ref->gen = clip_offer_gen;
    ref->nofiles = selection && dnd_contained(wl_resource_get_client(selection->res)) && dnd_relays_files(c);
    wl_resource_set_implementation(o, &offer_impl, ref, offer_gone);
    wl_data_device_send_data_offer(dev, o);
    if (selection) {
        for (int i = 0; i < selection->nmimes; i++) if (!ref->nofiles || !dndg_file_mime(selection->mimes[i])) wl_data_offer_send_offer(o, selection->mimes[i]);
    } else if (image) wl_data_offer_send_offer(o, "image/png");
    else {
        wl_data_offer_send_offer(o, "text/plain;charset=utf-8");
        wl_data_offer_send_offer(o, "text/plain");
        wl_data_offer_send_offer(o, "UTF8_STRING");
        size_t hn = 0;
        if (wl_clip_html(&hn)) wl_data_offer_send_offer(o, "text/html");
        int count, cut, own;
        if (wl_clip_files(&hn, &count, &cut, &own)) { wl_data_offer_send_offer(o, MIME_URIS); wl_data_offer_send_offer(o, MIME_GNOME_FILES); }
        /* a secret copied in LordOS (Passwords, password fields): Linux clipboard managers must not keep it */
        if (term_clipboard_sensitive()) wl_data_offer_send_offer(o, "x-kde-passwordManagerHint");
    }
    wl_data_device_send_selection(dev, o);
}

/* Clipboard image for JS (history) and copying one from the history again. */
unsigned wl_clip_image_gen(void) { return clip_img_gen; }
const char *wl_clip_image_path(void) { return clip_is_image ? clip_png_path : ""; }
int wl_clip_is_image(void) { return clip_is_image; }
const unsigned char *wl_clip_png(size_t *len) {
    *len = clip_is_image && clip_png ? clip_png_len : 0;
    return *len ? clip_png : NULL;
}
const char *wl_clip_image_origin(void) { return clip_img_origin; }
const char *wl_clip_html(size_t *len) {
    int ok = clip_html && !clip_is_image && clip_html_gen == term_clipboard_gen() && !term_clipboard_sensitive();
    *len = ok ? clip_html_len : 0;
    return ok ? clip_html : NULL;
}
void wl_clip_set_html(const char *html, size_t n) {
    char *h = html && n ? malloc(n) : NULL;
    if (h) memcpy(h, html, n);
    html_adopt(h, h ? n : 0);
    if (dpy) offer_to_focus();
}
int wl_clip_image_sensitive(void) { return clip_img_sensitive; }
const char *wl_clip_files(size_t *len, int *count, int *cut, int *own) {
    int ok = clip_files.list && !clip_is_image && clip_files.gen == term_clipboard_gen() && !term_clipboard_sensitive();
    *len = ok ? clip_files.len : 0;
    *count = ok ? clip_files.count : 0;
    *cut = ok && clip_files.own && clip_files.cut;
    *own = ok && clip_files.own;
    return ok ? clip_files.list : NULL;
}
const char *wl_clip_files_from(void) {
    size_t n;
    int count, cut, own;
    return wl_clip_files(&n, &count, &cut, &own) && !own ? clip_files.from : "";
}
char *wl_clip_files_as(int fmt, size_t *len) {
    int count, cut, own;
    size_t n;
    const char *list = wl_clip_files(&n, &count, &cut, &own);
    return list ? uril_encode(list, n, fmt, cut, len) : NULL;
}
int wl_clip_set_files(const char *list, size_t len, int count, int cut) {
    ClipFiles f = { 0 };
    if (!list || !len || count <= 0 || !(f.list = malloc(len))) return -1;
    memcpy(f.list, list, len);
    f.len = len;
    f.count = count;
    f.cut = cut != 0;
    f.own = 1;
    files_adopt(&f);
    return 0;
}

/* Only two places: the compositor's previews ($XDG_RUNTIME_DIR/lordos/clip-N.png) and the
 * saved history (~/.local/share/lordos/clipboard/img-*.png). */
static int clip_path_ok(const char *path) {
    const char *rt = getenv("XDG_RUNTIME_DIR"), *home = getenv("HOME");
    char dir[PATH_MAX];
    size_t n = strlen(path);
    if (n < 6 || strcmp(path + n - 4, ".png") || strstr(path, "..")) return 0;
    for (int k = 0; k < 2; k++) {
        if (k == 0 && rt) snprintf(dir, sizeof dir, "%s/lordos/clip-", rt);
        else if (k == 1 && home) snprintf(dir, sizeof dir, "%s/.local/share/lordos/clipboard/img-", home);
        else continue;
        size_t dl = strlen(dir);
        if (!strncmp(path, dir, dl) && n > dl + 4 && !strchr(path + dl, '/')) return 1;
    }
    return 0;
}

int wl_clip_use_image(const char *path) {
    if (!dpy || !clip_path_ok(path)) return -1;
    int fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    struct stat st;
    if (fd < 0 || fstat(fd, &st) || !S_ISREG(st.st_mode) || (size_t)st.st_size > CLIP_MAX) { if (fd >= 0) close(fd); return -1; }
    unsigned char *buf = malloc((size_t)st.st_size + 1);
    size_t got = 0;
    while (buf && got < (size_t)st.st_size) { ssize_t r = read(fd, buf + got, (size_t)st.st_size - got); if (r <= 0) break; got += (size_t)r; }
    close(fd);
    if (!buf || got != (size_t)st.st_size) { free(buf); return -1; }
    if (selection) { wl_data_source_send_cancelled(selection->res); selection = NULL; }
    clip_offer_gen++;
    clip_sel_gen++;
    store_png(buf, got);
    snprintf(clip_img_origin, sizeof clip_img_origin, "lordos");
    clip_img_sensitive = 0;
    free(buf);
    offer_to_focus();
    return 0;
}

static void offer_to_focus(void) {
    if (!key_focus) return;
    struct wl_resource *d;
    FOR_CLIENT(&data_devices, key_focus->client, d) offer_selection(d);
}

static void dev_drag(struct wl_client *c, struct wl_resource *r, struct wl_resource *src, struct wl_resource *origin_,
                     struct wl_resource *icon, uint32_t serial);
static void dev_set_selection(struct wl_client *c, struct wl_resource *r, struct wl_resource *src, uint32_t serial) {
    (void)serial;
    /* (X29) a clipboard change from an Android (sandboxed) client is taken only while that client's own window holds
     * the keyboard and lord-server delivered real input to it recently, as for the primary selection
     * (pdev_set_selection). The serial the Android composer echoes is not trusted: recency is lord-server's own record
     * of input it sent that client. So nothing is taken while no Android window has the keyboard. Placed first so a
     * NULL source (clearing) is covered too; the rejected source is cancelled so the client frees it. Ordinary Linux
     * clients are unchanged (clipboard managers set the selection without the keyboard). */
    if (droid_client(c)) {
        int focused = key_focus && key_focus->client == c && key_focus->mapped;
        if (!focused || !xact_input_recent(c, xact_now())) {
            if (src) wl_data_source_send_cancelled(src);
            return;
        }
    }
    Source *s = src ? wl_resource_get_user_data(src) : NULL;
    if (s && s->used == 2) { wl_resource_post_error(r, WL_DATA_DEVICE_ERROR_USED_SOURCE, "the source started a drag"); return; }
    /* wl_data_source.set_actions makes it a drag-and-drop source: never the selection (invalid_source, as Mutter) */
    if (s && s->actions_set) { wl_resource_post_error(src, WL_DATA_SOURCE_ERROR_INVALID_SOURCE, "a drag-and-drop source used as the selection"); return; }
    if (s && tldrag_claims(src)) return;     /* a toplevel drag's source (tldrag.c posted the error) */
    if (s) s->used = 1;
    if (selection && selection != s) wl_data_source_send_cancelled(selection->res);
    selection = s;
    clip_offer_gen++;
    clip_sel_gen++;
    if (s) read_selection(s);
    offer_to_focus();                   /* the new selection, to the client with the keyboard (the owner, usually) */
}
static void dev_gone(struct wl_resource *r);
static const struct wl_data_device_interface device_impl = { .start_drag = dev_drag, .set_selection = dev_set_selection, .release = res_release };

static void ddm_create_source(struct wl_client *c, struct wl_resource *r, uint32_t id) {
    Source *s = calloc(1, sizeof *s);
    struct wl_resource *res = s ? wl_resource_create(c, &wl_data_source_interface, wl_resource_get_version(r), id) : NULL;
    if (!res) { free(s); wl_client_post_no_memory(c); return; }
    s->res = res;
    wl_resource_set_implementation(res, &source_impl, s, src_gone);
}
static void ddm_get_device(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *seat) {
    (void)seat;
    struct wl_resource *d = wl_resource_create(c, &wl_data_device_interface, wl_resource_get_version(r), id);
    if (!d) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(d, &device_impl, NULL, dev_gone);
    wl_list_insert(&data_devices, wl_resource_get_link(d));
    if (key_focus && key_focus->client == c) offer_selection(d);
}
static const struct wl_data_device_manager_interface ddm_impl = { .create_data_source = ddm_create_source, .get_data_device = ddm_get_device };

static void bind_ddm(struct wl_client *c, void *data, uint32_t ver, uint32_t id) {
    (void)data;
    struct wl_resource *r = wl_resource_create(c, &wl_data_device_manager_interface, (int)ver, id);
    if (!r) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(r, &ddm_impl, NULL, NULL);
}

/* ---- primary selection (zwp_primary_selection_v1: select to copy, middle click to paste) ----
 * Like the clipboard, but text only and kept here: what the focused app selects is read once
 * (text/plain) and offered to the app that gets the keyboard next, and to X11 apps through
 * Xwayland's PRIMARY (xwm.c). Only the app with the keyboard may set it, with the serial of a
 * recent click or key of its own. LordOS's own text fields and the Terminal set it too
 * (wl_set_primary). With middle-click paste off (Settings → Mouse & Trackpad, wl_primary_paste)
 * it is still kept, but offered to no app. */
static struct wl_list prim_devices;
static int prim_paste = 1;
typedef struct { struct wl_resource *res; char mime[64]; int rank; } PSource;
static PSource *prim_src;
static char *prim_text;
static size_t prim_len;
static unsigned prim_gen;
static pid_t prim_pid;          /* the app that made it: ❖Esc reads it aloud only in front of that app (wl_focus_primary) */

static pid_t client_pid(struct wl_client *c) {
    pid_t pid = 0;
    uid_t uid;
    gid_t gid;
    if (c) wl_client_get_credentials(c, &pid, &uid, &gid);
    return pid;
}

/* which GTK the client draws with (tkdetect.h), from the libraries its process maps: a drawing hint for the style,
 * never used for a decision about rights. Read once per client, at its first toplevel's map (a client mapping and
 * unmapping windows, or a theme switch announcing every window again, costs nothing more), from the /proc folder of the
 * process that connected (kbi_peer_proc: its pidfd, so not a later process that got its pid), and bounded in lines
 * and bytes (a process can make its maps long). "" for lord-server itself, a client it can't read or one with no GTK. */
static void client_tk_scan(struct wl_client *c, char *out, size_t n) {
    out[0] = 0;
    pid_t pid = client_pid(c);
    if (pid <= 0 || pid == getpid()) return;
    int proc = kbi_peer_proc(wl_client_get_fd(c), (int)pid);
    if (proc < 0) return;
    int fd = openat(proc, "maps", O_RDONLY | O_CLOEXEC);
    close(proc);
    FILE *f = fd >= 0 ? fdopen(fd, "re") : NULL;
    if (!f) { if (fd >= 0) close(fd); return; }
    char *line = NULL;
    size_t cap = 0, bytes = 0;
    int bits = 0, lines = 0;
    ssize_t got;
    while (lines++ < 20000 && bytes < (4u << 20) && (got = getline(&line, &cap, f)) > 0) {
        bytes += (size_t)got;
        line[strcspn(line, "\n")] = 0;
        bits |= tk_line(line);
        if ((bits & TK_ADW) && (bits & TK_GTK4)) break;
    }
    free(line);
    fclose(f);
    snprintf(out, n, "%s", tk_name(bits));
}
static const char *client_toolkit(struct wl_client *c) {
    struct wl_listener *l = c ? wl_client_get_destroy_listener(c, client_destroyed) : NULL;
    if (!l) return "";
    ClientInfo *ci = wl_container_of(l, (ClientInfo *)NULL, gone);
    if (!ci->tk_read) { ci->tk_read = 1; client_tk_scan(c, ci->tk, sizeof ci->tk); }
    return ci->tk;
}

/* the GTK 4 window-controls sheet the client's GTK 4 loads from LordOS's user style sheet (~/.config/gtk-4.0/gtk.css,
 * ui/gtktheme.h): "round", "flat" or "" (the file is the person's own or missing, or the client is a Flatpak app or
 * any other one in a security context: it reads its own config folder and its runtime's /usr, not the person's). A
 * style draws its own lights over a libadwaita window's only on "round" (sdk/csdlights.js). Read at each map: a small
 * file, no link followed. */
static const char *client_gtk_sheet(struct wl_client *c, int flatpak) {
    if (flatpak || secctx_of(c)) return "";
    const char *home = getenv("HOME");
    if (!home || !*home) return "";
    char path[600], text[512];
    snprintf(path, sizeof path, "%s/.config/gtk-4.0/gtk.css", home);
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY);
    if (fd < 0) return "";
    struct stat st;
    ssize_t n = !fstat(fd, &st) && S_ISREG(st.st_mode) ? read(fd, text, sizeof text) : -1;
    close(fd);
    int style = n > 0 ? gtk4_css_style_of(text, (size_t)n) : -1;
    return style == GTK_BTN_ROUND ? "round" : style == GTK_BTN_FLAT ? "flat" : "";
}

static int prim_rank(const char *m) {
    return !strcmp(m, "text/plain;charset=utf-8") ? 4 : !strcmp(m, "UTF8_STRING") ? 3 : !strcmp(m, "text/plain") ? 2 : text_mime(m) ? 1 : 0;
}
static void prim_offer_to(struct wl_resource *dev);
static void prim_offer_focus(void) {
    if (!key_focus) return;
    struct wl_resource *d;
    FOR_CLIENT(&prim_devices, key_focus->client, d) prim_offer_to(d);
}
static void prim_store(const char *t, size_t n, pid_t pid) {
    char *nb = malloc(n + 1);
    if (!nb) return;
    memcpy(nb, t, n);
    nb[n] = 0;
    if (prim_text) explicit_bzero(prim_text, prim_len);
    free(prim_text);
    prim_text = nb;
    prim_len = strlen(nb);
    prim_pid = pid;
    prim_gen++;
    prim_offer_focus();
}

static void psrc_offer(struct wl_client *c, struct wl_resource *r, const char *mime) {
    (void)c;
    PSource *s = wl_resource_get_user_data(r);
    int rk = prim_rank(mime);
    if (s && rk > s->rank) { s->rank = rk; snprintf(s->mime, sizeof s->mime, "%s", mime); }
}
static const struct zwp_primary_selection_source_v1_interface psrc_impl = { .offer = psrc_offer, .destroy = res_release };
static void psrc_gone(struct wl_resource *r) {
    PSource *s = wl_resource_get_user_data(r);
    if (prim_src == s) prim_src = NULL;                     /* its text stays */
    free(s);
}

/* An offer carries the generation it was made for: it reads that selection only, and only while
 * its client has the keyboard. */
static void poffer_receive(struct wl_client *c, struct wl_resource *r, const char *mime, int32_t fd) {
    unsigned *gen = wl_resource_get_user_data(r);
    if (gen && *gen == prim_gen && prim_paste && key_focus && key_focus->client == c && prim_text && prim_rank(mime)) { send_bytes_to(c, fd, prim_text, prim_len); return; }
    close(fd);
}
static const struct zwp_primary_selection_offer_v1_interface poffer_impl = { .receive = poffer_receive, .destroy = res_release };
static void poffer_gone(struct wl_resource *r) { free(wl_resource_get_user_data(r)); }

static void prim_offer_to(struct wl_resource *dev) {
    struct wl_client *c = wl_resource_get_client(dev);
    if (!wl__input(c, DROIDAGENT_PASS)) return;
    if (!prim_text || !prim_len || !prim_paste) { zwp_primary_selection_device_v1_send_selection(dev, NULL); return; }
    struct wl_resource *o = wl_resource_create(c, &zwp_primary_selection_offer_v1_interface, wl_resource_get_version(dev), 0);
    if (!o) return;
    unsigned *gen = malloc(sizeof *gen);
    if (!gen) { wl_resource_destroy(o); return; }
    *gen = prim_gen;
    wl_resource_set_implementation(o, &poffer_impl, gen, poffer_gone);
    zwp_primary_selection_device_v1_send_data_offer(dev, o);
    zwp_primary_selection_offer_v1_send_offer(o, "text/plain;charset=utf-8");
    zwp_primary_selection_offer_v1_send_offer(o, "text/plain");
    zwp_primary_selection_offer_v1_send_offer(o, "UTF8_STRING");
    zwp_primary_selection_device_v1_send_selection(dev, o);
}

static void pdev_set_selection(struct wl_client *c, struct wl_resource *r, struct wl_resource *src, uint32_t serial) {
    (void)r;
    if (!key_focus || key_focus->client != c) return;      /* only the app with the keyboard */
    if (!xact_serial_recent(serial, c, xact_now())) return;   /* and for a click or key it got (not a made-up serial) */
    PSource *s = src ? wl_resource_get_user_data(src) : NULL;
    if (prim_src && prim_src != s) zwp_primary_selection_source_v1_send_cancelled(prim_src->res);
    prim_src = s;
    prim_req++;
    if (!s || !s->rank) return;
    int p[2];
    if (pipe2(p, O_CLOEXEC | O_NONBLOCK)) return;
    zwp_primary_selection_source_v1_send_send(s->res, s->mime, p[1]);
    close(p[1]);
    Reader *rd = calloc(1, sizeof *rd);
    if (!rd) { close(p[0]); return; }
    rd->fd = p[0];
    rd->primary = 1;
    rd->offer = prim_req;
    rd->pid = client_pid(c);
    rd->owner = paste_key(c);
    reader_watch(rd);
}
static const struct zwp_primary_selection_device_v1_interface pdev_impl = { .set_selection = pdev_set_selection, .destroy = res_release };

static void pdm_create_source(struct wl_client *c, struct wl_resource *r, uint32_t id) {
    PSource *s = calloc(1, sizeof *s);
    struct wl_resource *res = s ? wl_resource_create(c, &zwp_primary_selection_source_v1_interface, wl_resource_get_version(r), id) : NULL;
    if (!res) { free(s); wl_client_post_no_memory(c); return; }
    s->res = res;
    wl_resource_set_implementation(res, &psrc_impl, s, psrc_gone);
}
static void pdm_get_device(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *seat) {
    (void)seat;
    struct wl_resource *d = wl_resource_create(c, &zwp_primary_selection_device_v1_interface, wl_resource_get_version(r), id);
    if (!d) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(d, &pdev_impl, NULL, link_gone);
    wl_list_insert(&prim_devices, wl_resource_get_link(d));
    if (key_focus && key_focus->client == c) prim_offer_to(d);
}
static const struct zwp_primary_selection_device_manager_v1_interface pdm_impl = {
    .create_source = pdm_create_source, .get_device = pdm_get_device, .destroy = res_release,
};
static void bind_pdm(struct wl_client *c, void *data, uint32_t ver, uint32_t id) {
    (void)data;
    struct wl_resource *r = wl_resource_create(c, &zwp_primary_selection_device_manager_v1_interface, (int)ver, id);
    if (!r) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(r, &pdm_impl, NULL, NULL);
}
/* Android has no primary selection, and a LordOS secret must never ride one to it: the primary-selection manager
 * global is hidden (secctx_set_gate) from every client in the lordos.android security context. */
static int pdm_gate(struct wl_client *c, const char *iface) {
    return strcmp(iface, zwp_primary_selection_device_manager_v1_interface.name) || !droid_client(c);
}

/* ---- xdg_positioner ---- */

typedef struct XdgPos {
    int w, h, ax, ay, aw, ah, anchor, gravity, constraint, ox, oy;
    int has_rect;                       /* set_anchor_rect was called (with set_size: complete, xdg-shell) */
    int reactive, pw, ph;               /* v3: placed again when the parent changes; the parent size it was made for */
    uint32_t pserial;                   /* v3: the parent's configure it answers (kept; the place uses the parent now) */
} Positioner;

/* Each request checks its input as xdg-shell says (invalid_input): a size of zero or less, a negative anchor
 * rectangle, an anchor or gravity outside its enum, an adjustment with unknown bits, a negative parent size. */
static void pos_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static void pos_size(struct wl_client *c, struct wl_resource *r, int32_t w, int32_t h) {
    (void)c;
    if (w <= 0 || h <= 0) { wl_resource_post_error(r, XDG_POSITIONER_ERROR_INVALID_INPUT, "size %dx%d is not positive", w, h); return; }
    Positioner *p = wl_resource_get_user_data(r); p->w = w; p->h = h;
}
static void pos_rect(struct wl_client *c, struct wl_resource *r, int32_t x, int32_t y, int32_t w, int32_t h) {
    (void)c;
    if (w < 0 || h < 0) { wl_resource_post_error(r, XDG_POSITIONER_ERROR_INVALID_INPUT, "anchor rectangle %dx%d is negative", w, h); return; }
    Positioner *p = wl_resource_get_user_data(r); p->ax = x; p->ay = y; p->aw = w; p->ah = h; p->has_rect = 1;
}
static void pos_anchor(struct wl_client *c, struct wl_resource *r, uint32_t a) {
    (void)c;
    if (a > XDG_POSITIONER_ANCHOR_BOTTOM_RIGHT) { wl_resource_post_error(r, XDG_POSITIONER_ERROR_INVALID_INPUT, "anchor %u is not an xdg_positioner.anchor", a); return; }
    ((Positioner *)wl_resource_get_user_data(r))->anchor = (int)a;
}
static void pos_gravity(struct wl_client *c, struct wl_resource *r, uint32_t g) {
    (void)c;
    if (g > XDG_POSITIONER_GRAVITY_BOTTOM_RIGHT) { wl_resource_post_error(r, XDG_POSITIONER_ERROR_INVALID_INPUT, "gravity %u is not an xdg_positioner.gravity", g); return; }
    ((Positioner *)wl_resource_get_user_data(r))->gravity = (int)g;
}
static void pos_constraint(struct wl_client *c, struct wl_resource *r, uint32_t k) {
    (void)c;
    ((Positioner *)wl_resource_get_user_data(r))->constraint = (int)k;     /* (unknown bits are ignored, as Mutter does) */
}
static void pos_offset(struct wl_client *c, struct wl_resource *r, int32_t x, int32_t y) {
    (void)c; Positioner *p = wl_resource_get_user_data(r); p->ox = x; p->oy = y;
}
static void pos_reactive(struct wl_client *c, struct wl_resource *r) { (void)c; ((Positioner *)wl_resource_get_user_data(r))->reactive = 1; }
static void pos_parent_size(struct wl_client *c, struct wl_resource *r, int32_t w, int32_t h) {
    (void)c;
    if (w < 0 || h < 0) { wl_resource_post_error(r, XDG_POSITIONER_ERROR_INVALID_INPUT, "parent size %dx%d is negative", w, h); return; }
    Positioner *p = wl_resource_get_user_data(r); p->pw = w; p->ph = h;
}
static void pos_parent_conf(struct wl_client *c, struct wl_resource *r, uint32_t serial) {
    (void)c; ((Positioner *)wl_resource_get_user_data(r))->pserial = serial;
}
static const struct xdg_positioner_interface positioner_impl = {
    .destroy = pos_destroy, .set_size = pos_size, .set_anchor_rect = pos_rect, .set_anchor = pos_anchor,
    .set_gravity = pos_gravity, .set_constraint_adjustment = pos_constraint, .set_offset = pos_offset,
    .set_reactive = pos_reactive, .set_parent_size = pos_parent_size, .set_parent_configure = pos_parent_conf,
};
/* complete (xdg-shell): a size and an anchor rectangle */
static int pos_complete(const Positioner *p) { return p && p->w > 0 && p->h > 0 && p->has_rect; }
static void pos_gone(struct wl_resource *r) { free(wl_resource_get_user_data(r)); }

static int has_left(int e) { return e == XDG_POSITIONER_ANCHOR_LEFT || e == XDG_POSITIONER_ANCHOR_TOP_LEFT || e == XDG_POSITIONER_ANCHOR_BOTTOM_LEFT; }
static int has_right(int e) { return e == XDG_POSITIONER_ANCHOR_RIGHT || e == XDG_POSITIONER_ANCHOR_TOP_RIGHT || e == XDG_POSITIONER_ANCHOR_BOTTOM_RIGHT; }
static int has_top(int e) { return e == XDG_POSITIONER_ANCHOR_TOP || e == XDG_POSITIONER_ANCHOR_TOP_LEFT || e == XDG_POSITIONER_ANCHOR_TOP_RIGHT; }
static int has_bottom(int e) { return e == XDG_POSITIONER_ANCHOR_BOTTOM || e == XDG_POSITIONER_ANCHOR_BOTTOM_LEFT || e == XDG_POSITIONER_ANCHOR_BOTTOM_RIGHT; }
/* (anchor and gravity use the same values) */
static int flip_v(int e) {
    switch (e) {
    case XDG_POSITIONER_ANCHOR_TOP: return XDG_POSITIONER_ANCHOR_BOTTOM;
    case XDG_POSITIONER_ANCHOR_BOTTOM: return XDG_POSITIONER_ANCHOR_TOP;
    case XDG_POSITIONER_ANCHOR_TOP_LEFT: return XDG_POSITIONER_ANCHOR_BOTTOM_LEFT;
    case XDG_POSITIONER_ANCHOR_BOTTOM_LEFT: return XDG_POSITIONER_ANCHOR_TOP_LEFT;
    case XDG_POSITIONER_ANCHOR_TOP_RIGHT: return XDG_POSITIONER_ANCHOR_BOTTOM_RIGHT;
    case XDG_POSITIONER_ANCHOR_BOTTOM_RIGHT: return XDG_POSITIONER_ANCHOR_TOP_RIGHT;
    default: return e;
    }
}
static int flip_h(int e) {
    switch (e) {
    case XDG_POSITIONER_ANCHOR_LEFT: return XDG_POSITIONER_ANCHOR_RIGHT;
    case XDG_POSITIONER_ANCHOR_RIGHT: return XDG_POSITIONER_ANCHOR_LEFT;
    case XDG_POSITIONER_ANCHOR_TOP_LEFT: return XDG_POSITIONER_ANCHOR_TOP_RIGHT;
    case XDG_POSITIONER_ANCHOR_TOP_RIGHT: return XDG_POSITIONER_ANCHOR_TOP_LEFT;
    case XDG_POSITIONER_ANCHOR_BOTTOM_LEFT: return XDG_POSITIONER_ANCHOR_BOTTOM_RIGHT;
    case XDG_POSITIONER_ANCHOR_BOTTOM_RIGHT: return XDG_POSITIONER_ANCHOR_BOTTOM_LEFT;
    default: return e;
    }
}

static void place(const Positioner *p, int anchor, int gravity, int *x, int *y) {
    int ax = p->ax + (has_left(anchor) ? 0 : has_right(anchor) ? p->aw : p->aw / 2);
    int ay = p->ay + (has_top(anchor) ? 0 : has_bottom(anchor) ? p->ah : p->ah / 2);
    *x = ax - (has_left(gravity) ? p->w : has_right(gravity) ? 0 : p->w / 2) + p->ox;
    *y = ay - (has_top(gravity) ? p->h : has_bottom(gravity) ? 0 : p->h / 2) + p->oy;
}

/* Menu position (relative to the parent's window geometry), within the screen. */
static void position_popup(Surf *s, const Positioner *p) {
    int x, y;
    place(p, p->anchor, p->gravity, &x, &y);
    float ox = 0, oy = 0;
    if (s->parent && origin(s->parent, &ox, &oy)) {
        ox += s->parent->gx;
        oy += s->parent->gy;
        /* within the display the parent is on (its rect, in the parent's terms) */
        float bx = 0, by = 0, W = ui.width, H = ui.height;
        int pslot = slot_for_box(ox, oy, ox + 1, oy + 1);
        if (pslot >= 0) { float rw, rh; oslot_rect(pslot, &bx, &by, &rw, &rh); W = bx + rw; H = by + rh; }
        ox -= bx; oy -= by; W -= bx; H -= by;
        if ((oy + y + p->h > H || oy + y < 0) && (p->constraint & XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_FLIP_Y)) {
            int fx, fy;
            place(p, flip_v(p->anchor), flip_v(p->gravity), &fx, &fy);
            if (oy + fy >= 0 && oy + fy + p->h <= H) y = fy;
        }
        if ((ox + x + p->w > W || ox + x < 0) && (p->constraint & XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_FLIP_X)) {
            int fx, fy;
            place(p, flip_h(p->anchor), flip_h(p->gravity), &fx, &fy);
            if (ox + fx >= 0 && ox + fx + p->w <= W) x = fx;
        }
        if (ox + x + p->w > W) x = (int)(W - p->w - ox);       /* swipe */
        if (oy + y + p->h > H) y = (int)(H - p->h - oy);
        if (ox + x < 0) x = (int)-ox;
        if (oy + y < 0) y = (int)-oy;
    }
    s->pop_x = x;
    s->pop_y = y;
    s->conf_w = p->w;
    s->conf_h = p->h;
}

/* ---- xdg_toplevel ---- */

/* xdg-decoration: a toplevel destroyed before its decoration object leaves it orphaned (a protocol error, as wlroots) */
static void top_destroy(struct wl_client *c, struct wl_resource *r) {
    (void)c;
    Surf *s = wl_resource_get_user_data(r);
    if (s && s->top == r && s->deco) {
        wl_resource_post_error(s->deco, ZXDG_TOPLEVEL_DECORATION_V1_ERROR_ORPHANED, "the xdg_toplevel was destroyed before its decoration");
        return;
    }
    wl_resource_destroy(r);
}
static void top_parent(struct wl_client *c, struct wl_resource *r, struct wl_resource *p) {
    (void)c;
    Surf *s = wl_resource_get_user_data(r), *o = p ? wl_resource_get_user_data(p) : NULL;
    /* xdg-shell: the parent may be neither the window itself nor one of its descendants (invalid_parent) */
    int n = 0;
    for (Surf *q = o; s && q && n <= MAX_SURF; q = q->owner, n++)
        if (q == s) { wl_resource_post_error(r, XDG_TOPLEVEL_ERROR_INVALID_PARENT, "the parent is the toplevel itself or one of its descendants"); return; }
    if (s) set_owner(s, o && o->role == R_TOPLEVEL && o->top ? o : NULL, NULL);     /* only a live toplevel parents */
}
/* A window's title: only a different one counts, and JS hears it at most once a frame (TITLE_MS), the last one of a
 * burst: a terminal or a player that sets its title on every redraw (a spinner, a position) re-rendered the theme's
 * window list each time (docs/WAYLAND.md, "Titles"). */
static void set_title(Surf *s, const char *t) {
    char cut[sizeof s->title];
    snprintf(cut, sizeof cut, "%s", t);
    if (!strcmp(cut, s->title)) return;             /* the same (once cut to fit): nothing to tell */
    memcpy(s->title, cut, sizeof cut);
    if (s->mapped) s->title_pending = 1;
}
static void top_title(struct wl_client *c, struct wl_resource *r, const char *t) {
    (void)c;
    Surf *s = wl_resource_get_user_data(r);
    if (s) set_title(s, t);
}
/* The window's app id: the one it set, else the one the sandbox engine gave its client's security context
 * (cut to fit; "" if neither) */
static void set_app_id(Surf *s, struct wl_client *c, const char *a) {
    const SecMeta *sm = a[0] ? NULL : secctx_of(c);
    snprintf(s->app_id, sizeof s->app_id, "%.*s", (int)sizeof s->app_id - 1, sm ? sm->app_id : a);
}
static void top_app_id(struct wl_client *c, struct wl_resource *r, const char *a) {
    Surf *s = wl_resource_get_user_data(r);
    if (s) set_app_id(s, c, a);
}
/* The app's own bar asked for the window menu (right click on Chromium's tab strip, a GTK
 * headerbar): JS gets where, in screen coordinates, and the theme shows its window menu there. */
static void top_menu(struct wl_client *c, struct wl_resource *r, struct wl_resource *seat, uint32_t serial, int32_t x, int32_t y) {
    (void)c; (void)seat; (void)serial;
    Surf *s = wl_resource_get_user_data(r);
    float ox, oy;
    if (!s || !s->mapped || !origin(s, &ox, &oy)) return;
    emit(s, "menu", "{\"x\":%.0f,\"y\":%.0f}", ox + (float)x, oy + (float)y);
}
/* An interactive move or resize needs the button that started it still down (xdg-shell lets the compositor ignore
 * it otherwise). A client with its own title bar may ask after the release: Floorp, clicking Minimize while the
 * pointer moved a little, asked to move once the button was up, and the window then followed the pointer until the
 * next click (GitHub #189). */
static void top_move(struct wl_client *c, struct wl_resource *r, struct wl_resource *seat, uint32_t serial) {
    (void)c; (void)seat; (void)serial;
    Surf *s = wl_resource_get_user_data(r);
    if (s && s->mapped && buttons_held > 0) { buttons_held = 0; emit(s, "move", "{\"x\":%.0f,\"y\":%.0f}", press_x, press_y); }
}
static void top_resize(struct wl_client *c, struct wl_resource *r, struct wl_resource *seat, uint32_t serial, uint32_t edges) {
    (void)c; (void)seat; (void)serial;
    Surf *s = wl_resource_get_user_data(r);
    /* xdg_toplevel.resize_edge: none, top, bottom, left, top_left, bottom_left, right, top_right, bottom_right */
    if (edges > XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM_RIGHT || edges == 3 || edges == 7) {
        wl_resource_post_error(r, XDG_TOPLEVEL_ERROR_INVALID_RESIZE_EDGE, "resize edge %u is not an xdg_toplevel.resize_edge", edges);
        return;
    }
    if (s && s->mapped && buttons_held > 0) { buttons_held = 0; emit(s, "resize", "{\"edges\":%u,\"x\":%.0f,\"y\":%.0f}", edges, press_x, press_y); }
}
/* Size limits: a negative one is invalid_size at once; a maximum below the minimum is checked when they are committed
 * together (xdg_commit_ok), as both are double-buffered */
static void top_max_size(struct wl_client *c, struct wl_resource *r, int32_t w, int32_t h) {
    (void)c;
    Surf *s = wl_resource_get_user_data(r);
    if (w < 0 || h < 0) { wl_resource_post_error(r, XDG_TOPLEVEL_ERROR_INVALID_SIZE, "maximum size %dx%d is negative", w, h); return; }
    if (s) { s->max_w = w; s->max_h = h; s->limits_check = 1; }
}
static void top_min_size(struct wl_client *c, struct wl_resource *r, int32_t w, int32_t h) {
    (void)c;
    Surf *s = wl_resource_get_user_data(r);
    if (w < 0 || h < 0) { wl_resource_post_error(r, XDG_TOPLEVEL_ERROR_INVALID_SIZE, "minimum size %dx%d is negative", w, h); return; }
    if (s) { s->min_w = w; s->min_h = h; s->limits_check = 1; }
}
/* A refused request still gets its answer: a configure with the state as it is (xdg-shell asks for one after
 * set_maximized and unset_maximized; an app that waits for it, Google Chrome, stops responding without it). */
static void refuse_state(Surf *s) { if (s && s->xdg && s->sent_configure) send_toplevel_configure(s); }
/* A window not mapped yet has no frame in the theme, so nothing would ever paint it to a size: a maximize asked for
 * before the map gets the work area of its display (work_bounds) in the configure itself, as xdg-shell asks. Waydroid's
 * hardware composer maximizes before its first commit and waits for that size: it got it only from the theme's first
 * paint, and on a boot where that paint did not come, Android never started (lord-droid, 2026-12-07). */
static void premap_size(Surf *s) {
    if (s->mapped || s->fullscreen) return;
    if (s->max_req) {
        int w, h;
        work_bounds(s, &w, &h);
        if (w > 0 && h > 0) { s->conf_w = w; s->conf_h = h; }
    } else s->conf_w = s->conf_h = 0;              /* back to "the client chooses" */
}
static void top_maximize(struct wl_client *c, struct wl_resource *r) {
    (void)c; Surf *s = wl_resource_get_user_data(r);
    if (s && s->fixed) { refuse_state(s); return; }
    if (s && !s->mapped) {
        s->max_req = 1;
        /* before the initial commit it rides on the initial configure; after it, answered now */
        if (s->xdg && s->sent_configure) { premap_size(s); send_toplevel_configure(s); }
        return;
    }
    if (s) emit(s, "maximize", "{}");
}
static void top_unmaximize(struct wl_client *c, struct wl_resource *r) {
    (void)c; Surf *s = wl_resource_get_user_data(r);
    if (s && s->fixed) { refuse_state(s); return; }
    if (s && !s->mapped) {
        int was = s->max_req;
        s->max_req = 0;
        if (s->xdg && s->sent_configure) { if (was) premap_size(s); send_toplevel_configure(s); }
        return;
    }
    if (s) emit(s, "unmaximize", "{}");
}
/* Fullscreen: presented by the compositor on top of everything (and straight to the card if possible). */
static void leave_fullscreen(Surf *s);

/* A fullscreen surface is drawn over every layer, the sharing indicator included, so a share and a fullscreen surface can't
 * be on together: it goes back to its window, and no new one comes until the share ends. */
void wl_fullscreen_allow(int on) {
    if (fs_refused == !on) return;
    fs_refused = !on;
    if (fs_refused && dpy && fs_surf) leave_fullscreen(fs_surf);
    for (int i = 0; dpy && i < MAX_SURF; i++) {     /* the apps hide or show their fullscreen button */
        Surf *s = surfs[i];
        if (!s || !s->top || s->role != R_TOPLEVEL) continue;
        send_caps(s);
        if (s->xdg && s->sent_configure) send_toplevel_configure(s);
    }
}

/* "fullscreen" to the theme, with the display it covers: the shell keeps a Linux window's own frame (the size it comes
 * back to), and Hands' windows_context reported that small frame for a window shown over a whole display (BUG-30b of the
 * ws170 QA). */
static void emit_fullscreen(Surf *s) {
    float fx, fy, fw, fh;
    fs_rect(&fx, &fy, &fw, &fh);
    emit(s, "fullscreen", "{\"x\":%d,\"y\":%d,\"w\":%d,\"h\":%d}", (int)fx, (int)fy, (int)fw, (int)fh);
}

static void enter_fullscreen(Surf *s) {
    if (!s || (!s->top && !s->xw) || s == fs_surf) return;
    /* (0.8.10) back from a desktop not in view with its full screen kept (wl_set_parked, own_desktop): its own size is
     * the one saved when it first went full screen, not the full-screen one it kept meanwhile */
    int kept = s->fullscreen && s->own_desktop;
    if (fs_refused) { send_toplevel_configure(s); return; }
    if (s->parked || s->xmin) {      /* a hidden or minimized window is presented on nothing: it waits to come back */
        s->fs_resume = 1;
        send_toplevel_configure(s);
        return;
    }
    if (fs_surf) { fs_surf->fullscreen = 0; send_toplevel_configure(fs_surf); }
    fs_surf = s;
    none_on_fs = -1;
    s->fullscreen = 1;
    /* not configured yet (fullscreen asked for before its first frame): an X window's own size, so it comes back to it */
    if (!kept) {
        s->fs_saved_w = s->conf_w > 0 ? s->conf_w : s->own_w;
        s->fs_saved_h = s->conf_h > 0 ? s->conf_h : s->own_h;
    }
    Node *fn = s->node ? node_get(s->node) : NULL;
    fs_slot = fn ? slot_for_box(fn->ax, fn->ay, fn->ax + fn->w, fn->ay + fn->h) : out_main;
    if (fs_slot < 0) fs_slot = out_main;
    float fx, fy, fw, fh;
    fs_rect(&fx, &fy, &fw, &fh);
    s->conf_w = (int)fw;
    s->conf_h = (int)fh;
    send_toplevel_configure(s);
    if (s->mapped) emit_fullscreen(s);
    /* the keys: its own, unless they are with a window on another display (fsfocus.h) */
    if (s->mapped && key_focus != s && (key_focus ? fs_hides(key_focus) : !paint_safety_prompt())) wl_set_focus(s->id);
    damage_add((Box){ 0, 0, ui.width, ui.height });
    ui.dirty = 1;
}

static void leave_fullscreen(Surf *s) {
    if (s) s->fs_resume = 0;
    /* (0.8.10) full screen kept while away (a desktop of its own not in view, wl_set_parked): the app, or the person
     * from LordOS, ends it there; it is not presented, so only the app is told */
    if (s && s != fs_surf && s->fullscreen && s->own_desktop) {
        s->fullscreen = 0;
        if (s->fs_saved_w > 16) { s->conf_w = s->fs_saved_w; s->conf_h = s->fs_saved_h; }
        send_toplevel_configure(s);
        if (s->mapped) emit(s, "unfullscreen", "{}");
        return;
    }
    if (!s || s != fs_surf) return;
    fs_surf = NULL;
    s->fullscreen = 0;
    if (s->fs_saved_w > 16) { s->conf_w = s->fs_saved_w; s->conf_h = s->fs_saved_h; }
    send_toplevel_configure(s);
    /* away: it only waits, on a hidden desktop or minimized (wl_set_parked, wl_set_minimized), and comes back full screen
     * with the window: the shell keeps its desktop of its own for it */
    if (s->mapped) emit(s, "unfullscreen", s->parked || s->xmin ? "{\"away\":true}" : "{}");
    damage_add((Box){ 0, 0, ui.width, ui.height });
    ui.dirty = 1;
}

static void top_fullscreen(struct wl_client *c, struct wl_resource *r, struct wl_resource *out) {
    (void)c; (void)out;
    enter_fullscreen(wl_resource_get_user_data(r));
}
static void top_unfullscreen(struct wl_client *c, struct wl_resource *r) {
    (void)c;
    leave_fullscreen(wl_resource_get_user_data(r));
}
static void top_minimize(struct wl_client *c, struct wl_resource *r) {
    (void)c; Surf *s = wl_resource_get_user_data(r);
    if (s && s->mapped) emit(s, "minimize", "{}");   /* locked too: minimizing frees the slot for another app */
}
static const struct xdg_toplevel_interface toplevel_impl = {
    .destroy = top_destroy, .set_parent = top_parent, .set_title = top_title, .set_app_id = top_app_id,
    .show_window_menu = top_menu, .move = top_move, .resize = top_resize, .set_max_size = top_max_size,
    .set_min_size = top_min_size, .set_maximized = top_maximize, .unset_maximized = top_unmaximize,
    .set_fullscreen = top_fullscreen, .unset_fullscreen = top_unfullscreen, .set_minimized = top_minimize,
};
/* The role object is gone: the wl_surface is unmapped and a new xdg_surface on it starts over (xdg-shell), so its
 * first commit must get a configure again. GTK 4 keeps one wl_surface for a popover and gives it a new xdg_surface
 * and xdg_popup each time it opens: the second opening got no configure and the app froze (GitHub #159). */
static void role_reset(Surf *s) {
    s->sent_configure = 0;
    s->has_geom = s->p_geom = 0;
    s->conf_serial = s->acked_serial = 0;
    s->ncfg = s->cfg_lost_set = s->xdg_acked = 0;
    free(s->pos);
    s->pos = NULL;
}
static void top_gone(struct wl_resource *r) {
    Surf *s = wl_resource_get_user_data(r);
    if (!s || s->top != r) return;
    droid_window_gone(s);
    s->droid_close_ms = 0;
    role_reset(s);
    if (s->mapped) emit(s, "unmap", "{}");
    s->mapped = 0;
    s->top = NULL;
    orphan_dialogs(s);
    key_focus_gone(s);
}

/* ---- xdg_popup ---- */

/* xdg-shell: nested popups go in the reverse order they came; a popup with a live menu of its own isn't the topmost
 * (not_the_topmost_popup, on the xdg_wm_base, as wlroots does) */
static void pop_destroy(struct wl_client *c, struct wl_resource *r) {
    (void)c;
    Surf *s = wl_resource_get_user_data(r);
    for (int i = 0; s && i < MAX_SURF; i++)
        if (surfs[i] && surfs[i] != s && surfs[i]->parent == s && surfs[i]->role == R_POPUP && surfs[i]->popup) {
            if (s->wmb) { wl_resource_post_error(s->wmb, XDG_WM_BASE_ERROR_NOT_THE_TOPMOST_POPUP, "a popup was destroyed before its child popup"); return; }
            break;
        }
    wl_resource_destroy(r);
}
static void pop_grab(struct wl_client *c, struct wl_resource *r, struct wl_resource *seat, uint32_t serial) {
    (void)c; (void)seat; (void)serial;
    Surf *s = wl_resource_get_user_data(r);
    if (s && s->mapped) { wl_resource_post_error(r, XDG_POPUP_ERROR_INVALID_GRAB, "grab on a popup that is already mapped"); return; }
    if (s) s->grab = 1;
}
/* A popup's positioner is kept when it is reactive (xdg-shell 3): placed again when its parent changes (popups_follow) */
static void pop_keep_positioner(Surf *s, const Positioner *p) {
    if (!p->reactive) { free(s->pos); s->pos = NULL; return; }
    if (!s->pos && !(s->pos = malloc(sizeof *s->pos))) return;
    *s->pos = *p;
}
static void pop_reposition(struct wl_client *c, struct wl_resource *r, struct wl_resource *positioner, uint32_t token) {
    (void)c;
    Surf *s = wl_resource_get_user_data(r);
    Positioner *p = wl_resource_get_user_data(positioner);
    if (!pos_complete(p)) {
        if (s && s->wmb) wl_resource_post_error(s->wmb, XDG_WM_BASE_ERROR_INVALID_POSITIONER, "the positioner has no size or anchor rectangle");
        else wl_resource_post_error(r, XDG_WM_BASE_ERROR_INVALID_POSITIONER, "the positioner has no size or anchor rectangle");
        return;
    }
    if (!s || !s->xdg) return;
    popup_box_damage(s);
    position_popup(s, p);
    pop_keep_positioner(s, p);
    xdg_popup_send_repositioned(r, token);
    xdg_popup_send_configure(r, s->pop_x, s->pop_y, s->conf_w, s->conf_h);
    xdg_configure(s);
}
/* The reactive popups of a parent whose place or size changed go where their positioner now puts them */
static void popups_follow(Surf *parent) {
    for (int i = 0; i < MAX_SURF; i++) {
        Surf *k = surfs[i];
        if (!k || k->parent != parent || k->role != R_POPUP || !k->popup || !k->xdg || !k->pos || !k->sent_configure) continue;
        int x = k->pop_x, y = k->pop_y, w = k->conf_w, h = k->conf_h;
        position_popup(k, k->pos);
        if (x == k->pop_x && y == k->pop_y && w == k->conf_w && h == k->conf_h) continue;
        int nx = k->pop_x, ny = k->pop_y;
        k->pop_x = x; k->pop_y = y;
        popup_box_damage(k);                    /* where it was, then where it goes */
        k->pop_x = nx; k->pop_y = ny;
        popup_box_damage(k);
        xdg_popup_send_configure(k->popup, k->pop_x, k->pop_y, k->conf_w, k->conf_h);
        xdg_configure(k);
    }
}
static const struct xdg_popup_interface popup_impl = { .destroy = pop_destroy, .grab = pop_grab, .reposition = pop_reposition };
static void pop_gone(struct wl_resource *r) {
    Surf *s = wl_resource_get_user_data(r);
    if (!s || s->popup != r) return;
    unmap_popup(s);
    role_reset(s);
    s->popup = NULL;
    s->mapped = 0;
    if (pointer_focus == s) pointer_focus = NULL;
}

/* ---- xdg_surface / xdg_wm_base ---- */

/* xdg-shell: the role object goes first (defunct_role_object) */
static void xs_destroy(struct wl_client *c, struct wl_resource *r) {
    (void)c;
    Surf *s = wl_resource_get_user_data(r);
    if (s && s->xdg == r && (s->top || s->popup)) {
        wl_resource_post_error(r, XDG_SURFACE_ERROR_DEFUNCT_ROLE_OBJECT, "the xdg_surface was destroyed before its %s", s->top ? "xdg_toplevel" : "xdg_popup");
        return;
    }
    wl_resource_destroy(r);
}
/* What the window manager offers this toplevel (xdg-shell 5): the window menu (the theme's, at the app's own bar,
 * top_menu), maximize unless it is locked, fullscreen unless a screen share refuses it (wl_fullscreen_allow), and
 * minimize even locked. A new list takes effect with the next configure. */
static void send_caps(Surf *s) {
    if (!s || !s->top || wl_resource_get_version(s->top) < 5) return;
    struct wl_array caps;
    wl_array_init(&caps);
    uint32_t *p;
    if ((p = wl_array_add(&caps, sizeof *p))) *p = XDG_TOPLEVEL_WM_CAPABILITIES_WINDOW_MENU;
    if (!s->fixed && (p = wl_array_add(&caps, sizeof *p))) *p = XDG_TOPLEVEL_WM_CAPABILITIES_MAXIMIZE;
    if (!fs_refused && (p = wl_array_add(&caps, sizeof *p))) *p = XDG_TOPLEVEL_WM_CAPABILITIES_FULLSCREEN;
    if ((p = wl_array_add(&caps, sizeof *p))) *p = XDG_TOPLEVEL_WM_CAPABILITIES_MINIMIZE;   /* offered even locked */
    xdg_toplevel_send_wm_capabilities(s->top, &caps);
    wl_array_release(&caps);
}
static void xs_toplevel(struct wl_client *c, struct wl_resource *r, uint32_t id) {
    Surf *s = wl_resource_get_user_data(r);
    if (!s) { wl_resource_post_error(r, XDG_SURFACE_ERROR_NOT_CONSTRUCTED, "the wl_surface is gone"); return; }
    if (s->top || s->popup) { wl_resource_post_error(r, XDG_SURFACE_ERROR_ALREADY_CONSTRUCTED, "the xdg_surface already has a role object"); return; }
    if (s->sub || s->role == R_SUB) { wl_resource_post_error(r, XDG_WM_BASE_ERROR_ROLE, "the wl_surface is a subsurface"); return; }
    struct wl_resource *t = wl_resource_create(c, &xdg_toplevel_interface, wl_resource_get_version(r), id);
    if (!t) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(t, &toplevel_impl, s, top_gone);
    s->top = t;
    s->role = R_TOPLEVEL;
    /* the nth toplevel of this client: an isolated app's own window key (app/appclient.c makes one toplevel per window,
     * keys 0, 1, 2… in that order), so Hands can ask the app about this very window (wl_hands_app_ask) */
    {
        struct wl_listener *cl = wl_client_get_destroy_listener(c, client_destroyed);
        ClientInfo *ci = cl ? wl_container_of(cl, (ClientInfo *)NULL, gone) : NULL;
        s->top_ord = ci ? ci->ntops++ : -1;
    }
    s->csd = !s->kde_ssd;                   /* until it asks for server decoration */
    if (!s->app_id[0]) set_app_id(s, c, "");
    send_caps(s);
}
static void xs_popup(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *parent, struct wl_resource *positioner) {
    Surf *s = wl_resource_get_user_data(r);
    if (!s) { wl_resource_post_error(r, XDG_SURFACE_ERROR_NOT_CONSTRUCTED, "the wl_surface is gone"); return; }
    if (s->top || s->popup) { wl_resource_post_error(r, XDG_SURFACE_ERROR_ALREADY_CONSTRUCTED, "the xdg_surface already has a role object"); return; }
    if (s->sub || s->role == R_SUB) { wl_resource_post_error(r, XDG_WM_BASE_ERROR_ROLE, "the wl_surface is a subsurface"); return; }
    Positioner *pos = wl_resource_get_user_data(positioner);
    if (!pos_complete(pos)) {           /* xdg-shell: on the xdg_wm_base, as wlroots and Mutter do */
        wl_resource_post_error(s->wmb ? s->wmb : r, XDG_WM_BASE_ERROR_INVALID_POSITIONER, "the positioner has no size or anchor rectangle");
        return;
    }
    Surf *ps = parent ? wl_resource_get_user_data(parent) : NULL;
    /* a menu of itself, of its own menu or of a surface it reaches: a cycle (surf_in_chain, surf_reaches) */
    if (ps && (surf_in_chain(ps, s) || surf_reaches(s, ps))) {
        wl_resource_post_error(r, XDG_WM_BASE_ERROR_INVALID_POPUP_PARENT, "the popup's parent is the popup itself or one of its menus");
        return;
    }
    struct wl_resource *p = wl_resource_create(c, &xdg_popup_interface, wl_resource_get_version(r), id);
    if (!p) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(p, &popup_impl, s, pop_gone);
    s->popup = p;
    s->role = R_POPUP;
    s->parent = ps;
    position_popup(s, pos);
    pop_keep_positioner(s, pos);
}
static void xs_geometry(struct wl_client *c, struct wl_resource *r, int32_t x, int32_t y, int32_t w, int32_t h) {
    (void)c;
    if (w <= 0 || h <= 0) { wl_resource_post_error(r, XDG_SURFACE_ERROR_INVALID_SIZE, "window geometry %dx%d is not positive", w, h); return; }
    Surf *s = wl_resource_get_user_data(r);
    if (!s) return;
    s->p_gx = x; s->p_gy = y; s->p_gw = w; s->p_gh = h;
    s->p_geom = 1;
}
/* serial a, b in the display's order (they wrap) */
static int serial_le(uint32_t a, uint32_t b) { return (int32_t)(a - b) <= 0; }
/* An ack must name a configure sent and not acked yet (or consumed by a later ack): invalid_serial otherwise. It
 * consumes the configures before it too. */
static void xs_ack(struct wl_client *c, struct wl_resource *r, uint32_t serial) {
    (void)c;
    Surf *s = wl_resource_get_user_data(r);
    if (!s) return;
    int at = -1;
    for (int i = 0; i < s->ncfg; i++) if (s->cfg_ser[i] == serial) { at = i; break; }
    if (at < 0 && !(s->cfg_lost_set && serial_le(serial, s->cfg_lost) && (!s->xdg_acked || !serial_le(serial, s->acked_serial)))) {
        wl_resource_post_error(r, XDG_SURFACE_ERROR_INVALID_SERIAL, "serial %u is not a configure waiting for an ack", serial);
        return;
    }
    if (at >= 0) {
        s->ncfg -= at + 1;
        memmove(s->cfg_ser, s->cfg_ser + at + 1, sizeof s->cfg_ser[0] * (size_t)s->ncfg);
    }
    s->acked_serial = serial;
    s->xdg_acked = 1;
}
static const struct xdg_surface_interface xdg_surface_impl = {
    .destroy = xs_destroy, .get_toplevel = xs_toplevel, .get_popup = xs_popup,
    .set_window_geometry = xs_geometry, .ack_configure = xs_ack,
};
static void xs_gone(struct wl_resource *r) {
    Surf *s = wl_resource_get_user_data(r);
    if (s && s->xdg == r) { s->xdg = NULL; s->wmb = NULL; }
}

/* An xdg_wm_base: its ping waiting for a pong (0 none) and since when */
typedef struct { uint32_t ping; unsigned ping_ms; int told; } WmBase;

/* xdg-shell: destroying it while xdg_surfaces it made are alive is defunct_surfaces */
static void wm_destroy(struct wl_client *c, struct wl_resource *r) {
    (void)c;
    for (int i = 0; i < MAX_SURF; i++)
        if (surfs[i] && surfs[i]->wmb == r && surfs[i]->xdg) {
            wl_resource_post_error(r, XDG_WM_BASE_ERROR_DEFUNCT_SURFACES, "xdg_wm_base was destroyed before its xdg_surfaces");
            return;
        }
    wl_resource_destroy(r);
}
static void wm_gone(struct wl_resource *r) {
    for (int i = 0; i < MAX_SURF; i++) if (surfs[i] && surfs[i]->wmb == r) surfs[i]->wmb = NULL;
    free(wl_resource_get_user_data(r));
}
/* Pings the client of a window that takes the keyboard (xdg_wm_base.ping): a client that has not answered the last one
 * for 5 s is logged as not responding (once until it answers). It is never disconnected for it: xdg-shell leaves
 * that to the compositor, and like Mutter and KWin LordOS keeps the app (the unresponsive error is never raised). */
static void wm_ping(Surf *s) {
    WmBase *w = s && s->wmb ? wl_resource_get_user_data(s->wmb) : NULL;
    if (!w) return;
    unsigned now = now_ms();
    if (w->ping) {
        if (now - w->ping_ms >= 5000 && !w->told) {
            w->told = 1;
            fprintf(stderr, "wayland: %s: not answering xdg_wm_base.ping for %u s\n", s->app_id[0] ? s->app_id : "?", (now - w->ping_ms) / 1000);
        }
        return;
    }
    w->ping = wl_display_next_serial(dpy);
    w->ping_ms = now;
    xdg_wm_base_send_ping(s->wmb, w->ping);
}
static void wm_positioner(struct wl_client *c, struct wl_resource *r, uint32_t id) {
    Positioner *p = calloc(1, sizeof *p);
    struct wl_resource *res = p ? wl_resource_create(c, &xdg_positioner_interface, wl_resource_get_version(r), id) : NULL;
    if (!res) { free(p); wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(res, &positioner_impl, p, pos_gone);
}
static void wm_get_xdg_surface(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *surface) {
    Surf *s = wl_resource_get_user_data(surface);
    /* one xdg_surface per wl_surface: a second one would keep pointing at the Surf after it is freed */
    if (!s || s->xdg) { wl_resource_post_error(r, XDG_WM_BASE_ERROR_ROLE, "the wl_surface already has an xdg_surface"); return; }
    if (s->role == R_SUB || s->role == R_CURSOR || s->role == R_DNDICON || s->xwrole) { wl_resource_post_error(r, XDG_WM_BASE_ERROR_ROLE, "the wl_surface has another role"); return; }
    /* xdg-shell: not for a surface with a buffer attached or committed (Mutter's invalid_surface_state) */
    if (s->content || (s->p_attached && s->p_buf)) {
        wl_resource_post_error(r, XDG_WM_BASE_ERROR_INVALID_SURFACE_STATE, "the wl_surface already has a buffer");
        return;
    }
    struct wl_resource *x = wl_resource_create(c, &xdg_surface_interface, wl_resource_get_version(r), id);
    if (!x) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(x, &xdg_surface_impl, s, xs_gone);
    s->xdg = x;
    s->wmb = r;
}
static void wm_pong(struct wl_client *c, struct wl_resource *r, uint32_t serial) {
    (void)c;
    WmBase *w = wl_resource_get_user_data(r);
    if (!w || !w->ping || serial != w->ping) return;        /* an old or unknown serial: nothing (no error defined) */
    if (w->told) fprintf(stderr, "wayland: a client answers xdg_wm_base.ping again\n");
    w->ping = 0;
    w->told = 0;
}
static const struct xdg_wm_base_interface wm_base_impl = {
    .destroy = wm_destroy, .create_positioner = wm_positioner, .get_xdg_surface = wm_get_xdg_surface, .pong = wm_pong,
};

static void bind_wm_base(struct wl_client *c, void *data, uint32_t ver, uint32_t id) {
    (void)data;
    WmBase *w = calloc(1, sizeof *w);
    struct wl_resource *r = w ? wl_resource_create(c, &xdg_wm_base_interface, (int)ver, id) : NULL;
    if (!r) { free(w); wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(r, &wm_base_impl, w, wm_gone);
}

/* ---- xdg-decoration: the app picks who draws the frame ----
 * We prefer the theme's frame (server side) and say so in the first configure, but the client's
 * choice wins: set_mode(CLIENT_SIDE) means the app draws its own bar and buttons (Chromium with
 * «Use system title bar and borders» off, GTK 4). unset_mode and SERVER_SIDE give the theme's frame.
 * A change after the window is mapped (the user flips Chromium's switch) goes to JS as «deco», and
 * the theme switches that window between its frame and the frameless presentation (sdk/wayland.js). */

static void set_csd(Surf *s, int csd) {
    csd = !!csd;
    if (s->csd == csd) return;
    s->csd = csd;
    if (s->mapped && (s->top || s->xw)) emit(s, "deco", "{\"csd\":%s}", csd ? "true" : "false");
}

/* What the compositor answers to a requested xdg-decoration mode: what the app asked for. */
static uint32_t deco_answer(uint32_t requested) {
    return requested == ZXDG_TOPLEVEL_DECORATION_V1_MODE_CLIENT_SIDE ? ZXDG_TOPLEVEL_DECORATION_V1_MODE_CLIENT_SIDE
                                                                     : ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE;
}

static void deco_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static void deco_mode(struct wl_client *c, struct wl_resource *r, uint32_t mode) {
    (void)c;
    if (mode != ZXDG_TOPLEVEL_DECORATION_V1_MODE_CLIENT_SIDE && mode != ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE) {
        wl_resource_post_error(r, ZXDG_TOPLEVEL_DECORATION_V1_ERROR_INVALID_MODE, "mode %u is not a zxdg_toplevel_decoration_v1.mode", mode);
        return;
    }
    Surf *s = wl_resource_get_user_data(r);
    uint32_t m = deco_answer(mode);
    zxdg_toplevel_decoration_v1_send_configure(r, m);
    if (!s) return;
    set_csd(s, m == ZXDG_TOPLEVEL_DECORATION_V1_MODE_CLIENT_SIDE);
    if (s->sent_configure) send_toplevel_configure(s);    /* the decoration configure needs an xdg_surface.configure */
}
static void deco_unset(struct wl_client *c, struct wl_resource *r) { deco_mode(c, r, ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE); }
static const struct zxdg_toplevel_decoration_v1_interface deco_impl = { .destroy = deco_destroy, .set_mode = deco_mode, .unset_mode = deco_unset };
static void deco_gone(struct wl_resource *r) {
    Surf *s = wl_resource_get_user_data(r);
    if (!s || s->deco != r) return;
    s->deco = NULL;
    /* protocol: without the object the app draws its own frame again (unless GTK 3 asked us via KDE's) */
    if (s->top) set_csd(s, !s->kde_ssd);
}
static void decm_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static void decm_get(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *toplevel) {
    Surf *s = wl_resource_get_user_data(toplevel);
    if (s && s->deco) { wl_resource_post_error(r, ZXDG_TOPLEVEL_DECORATION_V1_ERROR_ALREADY_CONSTRUCTED, "the toplevel already has a decoration object"); return; }
    /* not for a toplevel with a buffer attached or committed (unconfigured_buffer) */
    if (s && (s->content || (s->p_attached && s->p_buf))) {
        wl_resource_post_error(r, ZXDG_TOPLEVEL_DECORATION_V1_ERROR_UNCONFIGURED_BUFFER, "the toplevel already has a buffer");
        return;
    }
    struct wl_resource *d = wl_resource_create(c, &zxdg_toplevel_decoration_v1_interface, wl_resource_get_version(r), id);
    if (!d) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(d, &deco_impl, s, deco_gone);
    if (s) { s->deco = d; set_csd(s, 0); }
    zxdg_toplevel_decoration_v1_send_configure(d, ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
}
static const struct zxdg_decoration_manager_v1_interface decm_impl = { .destroy = decm_destroy, .get_toplevel_decoration = decm_get };
static void bind_decm(struct wl_client *c, void *data, uint32_t ver, uint32_t id) {
    (void)data;
    struct wl_resource *r = wl_resource_create(c, &zxdg_decoration_manager_v1_interface, (int)ver, id);
    if (!r) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(r, &decm_impl, NULL, NULL);
}

/* ---- org_kde_kwin_server_decoration (KDE): the one GTK 3 uses ----
 * GTK 3 does not speak xdg-decoration: if the compositor announces this protocol with «server» mode by
 * default, windows without their own bar (Firefox with the system title bar, GTK 3 apps
 * without a headerbar) ask for the theme's frame. It is a small protocol: the interface tables are
 * written here by hand, so lord-server needs no plasma-wayland-protocols; the conformance tool checks them against KDE's
 * own XML (third_party/plasma-wayland-protocols/server-decoration.xml, tools/wl-conformance.mjs). */
enum { KDE_DECO_NONE = 0, KDE_DECO_CLIENT = 1, KDE_DECO_SERVER = 2 };
static const struct wl_interface kde_deco_interface;
static const struct wl_interface *kde_types[] = { NULL, &kde_deco_interface, &wl_surface_interface };
static const struct wl_message kde_mgr_requests[] = { { "create", "no", kde_types + 1 } };
static const struct wl_message kde_mgr_events[] = { { "default_mode", "u", kde_types } };
static const struct wl_interface kde_mgr_interface = {
    "org_kde_kwin_server_decoration_manager", 1, 1, kde_mgr_requests, 1, kde_mgr_events,
};
static const struct wl_message kde_deco_requests[] = { { "release", "", kde_types }, { "request_mode", "u", kde_types } };
static const struct wl_message kde_deco_events[] = { { "mode", "u", kde_types } };
static const struct wl_interface kde_deco_interface = {
    "org_kde_kwin_server_decoration", 1, 2, kde_deco_requests, 1, kde_deco_events,
};
/* the request tables and event opcodes under the names wayland-scanner would give them */
struct org_kde_kwin_server_decoration_interface {
    void (*release)(struct wl_client *, struct wl_resource *);
    void (*request_mode)(struct wl_client *, struct wl_resource *, uint32_t);
};
struct org_kde_kwin_server_decoration_manager_interface { void (*create)(struct wl_client *, struct wl_resource *, uint32_t, struct wl_resource *); };
#define ORG_KDE_KWIN_SERVER_DECORATION_MANAGER_DEFAULT_MODE 0
#define ORG_KDE_KWIN_SERVER_DECORATION_MODE 0

static void kde_release(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static void kde_request_mode(struct wl_client *c, struct wl_resource *r, uint32_t mode) {
    (void)c;
    Surf *s = wl_resource_get_user_data(r);
    int ssd = mode == KDE_DECO_SERVER;
    /* "The server will acknowledge this by another event with the same mode": None (an undecorated surface: no frame
     * from either side) is echoed as None; an unknown value is taken as Client (the protocol has no error for it) */
    wl_resource_post_event(r, ORG_KDE_KWIN_SERVER_DECORATION_MODE, ssd || mode == KDE_DECO_NONE ? mode : KDE_DECO_CLIENT);
    if (!s) return;
    s->kde_ssd = ssd;
    if (s->role == R_TOPLEVEL && !s->deco) set_csd(s, !ssd);   /* live too: Firefox's «Title Bar» switch */
}
static const struct org_kde_kwin_server_decoration_interface kde_deco_impl = { kde_release, kde_request_mode };
static void kde_gone(struct wl_resource *r) {
    Surf *s = wl_resource_get_user_data(r);
    if (s && s->kde == r) s->kde = NULL;
}
static void kde_create(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *surface) {
    Surf *s = wl_resource_get_user_data(surface);
    struct wl_resource *d = wl_resource_create(c, &kde_deco_interface, wl_resource_get_version(r), id);
    if (!d) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(d, &kde_deco_impl, s, kde_gone);
    if (s && s->kde) wl_resource_set_user_data(s->kde, NULL);   /* no error in this protocol: the old one is detached */
    if (s) s->kde = d;
    wl_resource_post_event(d, ORG_KDE_KWIN_SERVER_DECORATION_MODE, KDE_DECO_SERVER);
}
static const struct org_kde_kwin_server_decoration_manager_interface kde_mgr_impl = { kde_create };
static void bind_kde_deco(struct wl_client *c, void *data, uint32_t ver, uint32_t id) {
    (void)data;
    struct wl_resource *r = wl_resource_create(c, &kde_mgr_interface, (int)ver, id);
    if (!r) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(r, &kde_mgr_impl, NULL, NULL);
    wl_resource_post_event(r, ORG_KDE_KWIN_SERVER_DECORATION_MANAGER_DEFAULT_MODE, KDE_DECO_SERVER);
}

/* ---- commit by role ---- */

static void geometry(Surf *s, int *w, int *h) {
    *w = s->has_geom && s->gw > 0 ? s->gw : s->lw;
    *h = s->has_geom && s->gh > 0 ? s->gh : s->lh;
}

/* JS learns about a window: title, app id, content size and whether it draws its own frame. */
static void emit_map(Surf *s, int w, int h) {
    char t[520], a[260];
    s->title_pending = 0;                       /* the map carries it */
    json_str(t, sizeof t, s->title);
    json_str(a, sizeof a, s->app_id);
    if (s->xw) {                    /* X11: WM_CLASS class, and its instance for the .desktop match */
        char alt[260];
        json_str(alt, sizeof alt, s->app_alt);
        emit(s, "map", "{\"title\":\"%s\",\"appId\":\"%s\",\"appAlt\":\"%s\",\"x11\":true,\"width\":%d,\"height\":%d,\"csd\":%s,\"dialog\":%s,\"fixed\":%s,\"parent\":%d,\"modal\":%s,\"skipTaskbar\":%s,\"skipPager\":%s,\"layer\":%d,\"fullscreen\":%s}",
             t, a, alt, w, h, s->csd ? "true" : "false", xwm_is_dialog(s->xw) ? "true" : "false", xwm_is_fixed(s->xw) ? "true" : "false",
             s->owner ? s->owner->id : 0, s->modal ? "true" : "false", xwm_skip_taskbar(s->xw) ? "true" : "false",
             xwm_skip_pager(s->xw) ? "true" : "false", xwm_layer(s->xw), s == fs_surf ? "true" : "false");
    } else {
        int fixed = s->min_w > 0 && s->min_w == s->max_w && s->min_h > 0 && s->min_h == s->max_h;
        /* a Flatpak app's window: the app lord-server knows from the client's root-owned scope (or its security context),
         * never from the app_id it chose ("tuxocide" for an SDL game); the shell names and draws it from that */
        const char *who = client_identity(s->client);
        char fp[KBI_ID_MAX + 8] = "";
        if (!strncmp(who, "flatpak:", 8)) json_str(fp, sizeof fp, who + 8);
        /* one of lord-server's own isolated apps (`--app <id>`, known by its broker connection's pid): the shell and Hands
         * take "this is LordOS's Mail" from here, never from the app_id, which any client may set to "mail" */
        /* a dialog: one with a parent, or a modal one. Not the xdg-dialog object alone: GTK 4 makes one for every toplevel
         * (to set it modal later), so GNOME Web's main window came as a dialog, which the shell neither remembers nor
         * places as a window */
        int dialog = s->owner || (s->dlg && s->modal);
        const char *mine = brokersrv_app_of_pid((int)client_pid(s->client));
        char own[80] = "";
        if (mine && *mine) json_str(own, sizeof own, mine);
        emit(s, "map", "{\"title\":\"%s\",\"appId\":\"%s\",\"flatpak\":\"%s\",\"own\":\"%s\",\"toolkit\":\"%s\",\"gtkSheet\":\"%s\",\"width\":%d,\"height\":%d,\"csd\":%s,\"dialog\":%s,\"fixed\":%s,\"parent\":%d,\"modal\":%s,\"layer\":%d,\"fullscreen\":%s}",
             t, a, fp, own, client_toolkit(s->client), client_gtk_sheet(s->client, !!fp[0]), w, h, s->csd ? "true" : "false", dialog ? "true" : "false", fixed ? "true" : "false",
             s->owner ? s->owner->id : 0, s->modal ? "true" : "false", s->layer, s == fs_surf ? "true" : "false");
        {   /* an Android app's window mapped: a stop pending from closing its last one is dropped */
            char dpkg[DSH_PKG_MAX + 1];
            if (!droid_pkg(s, dpkg, sizeof dpkg)) {
                dsh_stop_cancel(dpkg);
                if (!s->droid_map_ms) s->droid_map_ms = droid_mono_ms();
            }
        }
    }
    wlshell_mapped(s->id);              /* its tag, a drag it follows (wlshell.h) */
}

/* A new JS context (the theme was switched live): the windows that are still mapped are announced
 * again, with their maximized state, so they come back in the new theme instead of staying
 * connected but invisible. Their node belongs to the old tree: forgotten until the next paint. */
void wl_remap_all(void) {
    for (int i = 0; i < MAX_SURF; i++) {
        Surf *s = surfs[i];
        if (!s || s->role != R_TOPLEVEL || !s->mapped) continue;
        int w, h;
        geometry(s, &w, &h);
        s->node = 0;
        emit_map(s, s == fs_surf && s->fs_saved_w > 16 ? s->fs_saved_w : w, s == fs_surf && s->fs_saved_h > 16 ? s->fs_saved_h : h);
        if (s->maximized) emit(s, "maximize", "{}");
        if (s == fs_surf) emit_fullscreen(s);
    }
}

/* The first frame of a window that asked for fullscreen before it (an X window with _NET_WM_STATE_FULLSCREEN set
 * before its map, an xdg_toplevel.set_fullscreen before its first commit): its size stays the display's, never the one
 * that frame has (X's own size on the way out, which x_configure would then send back to X: the window stayed small
 * while presented fullscreen). The theme gets the window at its normal size, the one it comes back to, and then
 * "fullscreen", as when a mapped window goes fullscreen. */
static void map_fullscreen(Surf *s, int w, int h) {
    if (s->fs_saved_w <= 16 || s->fs_saved_h <= 16) { s->fs_saved_w = w; s->fs_saved_h = h; }
    emit_map(s, s->fs_saved_w, s->fs_saved_h);
    emit_fullscreen(s);
    if (w != s->conf_w || h != s->conf_h) send_toplevel_configure(s);
    if (key_focus != s && (key_focus ? fs_hides(key_focus) : !paint_safety_prompt())) wl_set_focus(s->id);
    damage_add((Box){ 0, 0, ui.width, ui.height });
    ui.dirty = 1;
}

static void surface_commit_role(Surf *s) {
    if (s->role == R_TOPLEVEL && s->content && s->lw > 0) {   /* how the app renders for HiDPI: once per change */
        int ratio = s->w * 100 / s->lw;
        if (ratio != s->logged_ratio) {
            s->logged_ratio = ratio;
            fprintf(stderr, "wayland: %s: buffer %dx%d for %dx%d logical (%.2fx; buffer_scale %d, viewport %s, fractional %s, preferred %d%%)\n",
                    s->app_id[0] ? s->app_id : "?", s->w, s->h, s->lw, s->lh, ratio / 100.0, s->bscale, s->viewport ? "yes" : "no",
                    s->frac ? "yes" : "no", s->pref_scale);
        }
    }
    if (s->role == R_TOPLEVEL) {
        if (!s->sent_configure) {                   /* first commit: no buffer */
            if (s->max_req) premap_size(s);         /* a maximize asked for before it: with its size */
            send_toplevel_configure(s);
            return;
        }
        if (!s->has_geom) { s->gx = s->gy = 0; }
        int w, h;
        geometry(s, &w, &h);
        if (s->content && !s->mapped) {
            s->mapped = 1;
            if (s == fs_surf) map_fullscreen(s, w, h);
            else {
                emit_map(s, w, h);
                s->conf_w = w;
                s->conf_h = h;
                /* maximized before the map: the theme is asked to frame it so, and its state (wl_set_state) sends
                 * the maximized configure. One configure without the state can come first (focus); presetting
                 * maximized here made it two (the theme's first sync sent "not maximized" back) */
                if (s->max_req) { s->max_req = 0; emit(s, "maximize", "{}"); }
            }
        } else if (!s->content && s->mapped) {
            s->mapped = 0;
            emit(s, "unmap", "{}");
        } else if (s->mapped && s != fs_surf && s->acked_serial == s->conf_serial && (w != s->conf_w || h != s->conf_h)) {
            /* a commit made before the app read our last configure is its old size on the way out, not a
             * resize of its own: taken as one, the window kept the size of a maximize just undone */
            emit(s, "geometry", "{\"width\":%d,\"height\":%d}", w, h);
            size_refusal(s, s->conf_w, s->conf_h);
            s->conf_w = w;
            s->conf_h = h;
        }
        damage_node(s);
        if (s->mapped) popups_follow(s);        /* reactive menus (xdg_positioner.set_reactive) */
    } else if (s->role == R_POPUP) {
        /* its xdg_popup is gone (closed): unmapped until a new one is made. An X11 menu or tooltip (xpop) never has
         * one: X placed and sized it, and returning here left every X app's menu invisible (GitHub #209) */
        if (!s->xpop && (!s->popup || !s->xdg)) return;
        if (!s->sent_configure && !s->xpop) {
            xdg_popup_send_configure(s->popup, s->pop_x, s->pop_y, s->conf_w, s->conf_h);
            xdg_configure(s);
            s->sent_configure = 1;
            return;
        }
        if (!s->has_geom) { s->gx = s->gy = 0; }
        if (s->content && !s->mapped && npopups < 32) { s->mapped = 1; popups[npopups++] = s; }
        else if (!s->content && s->mapped) { s->mapped = 0; unmap_popup(s); }
        popup_box_damage(s);
        if (s->mapped) popups_follow(s);
    } else if (s->role == R_SUB) {
        damage_sub(s, 0);
    }
}

/* ---- drawing ----
 * CPU path: each surface's pixels are copied into the UI canvas.
 * GPU path: the UI leaves a transparent hole where each window goes and the surface is noted;
 * when presenting, their textures are drawn below the UI (layer 0). App menus and
 * fullscreen go on top (layer 1). This keeps the order between LordOS windows and
 * app windows, and app content does not go through the CPU. */

/* "Structural" clip of a node (overflow of its ancestors), without the frame's damage. */
static Rect node_clip(int node) {
    Rect r = { 0, 0, (int)ui.width, (int)ui.height };
    for (Node *n = node ? node_get(node) : NULL; n; n = n->parent) {
        if (!n->s.overflow_hidden) continue;
        int x0 = (int)floorf(n->ax), y0 = (int)floorf(n->ay), x1 = (int)ceilf(n->ax + n->w), y1 = (int)ceilf(n->ay + n->h);
        if (x0 > r.x0) r.x0 = x0;
        if (y0 > r.y0) r.y0 = y0;
        if (x1 < r.x1) r.x1 = x1;
        if (y1 < r.y1) r.y1 = y1;
    }
    return r;
}

static Rect rect_and(Rect a, Rect b) {
    Rect r = { a.x0 > b.x0 ? a.x0 : b.x0, a.y0 > b.y0 ? a.y0 : b.y0, a.x1 < b.x1 ? a.x1 : b.x1, a.y1 < b.y1 ? a.y1 : b.y1 };
    if (r.x1 < r.x0) r.x1 = r.x0;
    if (r.y1 < r.y0) r.y1 = r.y0;
    return r;
}

/* NULL: the list is full */
static Draw *add_draw(int layer, Surf *s, float x, float y, Rect clip, float op) {
    if (ndraws[layer] >= 128) return NULL;
    Draw *d = &draws[layer][ndraws[layer]++];
    *d = (Draw){ .sid = s->id, .x = x, .y = y, .clip = clip, .op = op, .sx = 1, .sy = 1 };
    return d;
}

/* Is the node (or an ancestor) a protected window? (screenshots, media/capture.c) */
static int node_protected(int node) {
    for (Node *n = node ? node_get(node) : NULL; n; n = n->parent) if (n->protect) return 1;
    return 0;
}

static Surf *toplevel_of(Surf *s) {
    while (s && s->parent) s = s->parent;
    return s;
}
static int node_hands_black(int node) {
    for (Node *n = node ? node_get(node) : NULL; n; n = n->parent) if (n->hands_black) return 1;
    return 0;
}

/* the moving window's layer (wl.h): gen tells one image of it from the next (0: none yet) */
static struct { int what, view, dx, dy; unsigned gen; } lay;
void wl_paint_layer(int what, int dx, int dy) {
    if (what == WL_LAYER_WHOLE || what == WL_LAYER_GONE) lay.gen++;
    lay.what = what == WL_LAYER_GONE ? WL_LAYER_NONE : what;
    if (what == WL_LAYER_NONE || what == WL_LAYER_GONE) return;
    lay.view = paint_view.index;
    lay.dx = dx;
    lay.dy = dy;
}

/* The canvas is the display's physical frame (paint_view): logical → physical. */
static inline float PVX(float x) { return (x - paint_view.x) * paint_view.k + paint_view.dx; }
static inline float PVY(float y) { return (y - paint_view.y) * paint_view.k + paint_view.dy; }
static Rect phys_rect(Rect r) {
    return (Rect){ (int)floorf(PVX((float)r.x0)), (int)floorf(PVY((float)r.y0)), (int)ceilf(PVX((float)r.x1)), (int)ceilf(PVY((float)r.y1)) };
}

/* The whole physical pixels of an app's content: both the hole the UI leaves for it and what the GPU draws under it. The
 * hole used to be rounded outwards and the content drawn at its fractional place, where the GPU fills only the pixels
 * whose centre it covers: at a fractional scale the hole's outer row or column often had nothing in it and the windows
 * behind showed there (GitHub #691; tests/winhole_test.c). */
static Rect pixel_box(float x, float y, float w, float h) {
    return (Rect){ (int)lroundf(PVX(x)), (int)lroundf(PVY(y)), (int)lroundf(PVX(x + w)), (int)lroundf(PVY(y + h)) };
}

/* The same for the surface being painted at x, y, noted last in draws[0] (d). In the moving window's layer the hole was
 * rounded where the layer was painted whole and has moved with its image since: rounded again at the window's place now
 * it could be a pixel off. */
static Rect hole_pixels(Surf *s, Draw *d, float x, float y) {
    Rect b = pixel_box(x, y, (float)s->lw, (float)s->lh);
    if (lay.what == WL_LAYER_NONE) {
        /* another display's list: it may be drawn on the layer's too, when that one shows a new frame of the app alone */
        if (s->lay_gen != lay.gen || !lay.gen || paint_view.index == lay.view || x != s->lay_x || y != s->lay_y) return b;
    } else {
        if (lay.what == WL_LAYER_WHOLE) { s->lay_gen = lay.gen; s->lay_px = b; }
        if (s->lay_gen != lay.gen) return b;
        s->lay_x = x;
        s->lay_y = y;
        s->lay_at = (Rect){ s->lay_px.x0 + lay.dx, s->lay_px.y0 + lay.dy, s->lay_px.x1 + lay.dx, s->lay_px.y1 + lay.dy };
        b = s->lay_at;
    }
    if (d) { d->inlay = 1; d->lview = lay.view; d->lpx = s->lay_at; }
    return b;
}

/* Source rect of a surface's buffer (the viewport crop is in surface coordinates: × buffer scale). */
static void source_rect(const Surf *s, float *sx, float *sy, float *sw, float *sh) {
    *sx = 0; *sy = 0; *sw = (float)s->w; *sh = (float)s->h;
    if (surf_tex_tf(s) & 1) { *sw = (float)s->h; *sh = (float)s->w; }    /* a dmabuf turned a quarter: upright size */
    if (s->viewport && s->vsw > 0) {
        float b = (float)(s->bscale > 0 ? s->bscale : 1);
        *sx = s->vsx * b; *sy = s->vsy * b; *sw = s->vsw * b; *sh = s->vsh * b;
    }
}

/* GPU path, a window inside a transformed node (the Overview, the minimize effect): ui/paint.c rasterizes
 * the node and blends the raster at its place, so the app's quad and its hole can't be where layout says.
 * While the raster is painted, each surface is noted at the transformed box. Its alpha 0 in the raster
 * keeps what the subtree paints over it (the Overview's hover border), and blending leaves the canvas as
 * it was, so wl_tf_open_holes clears the same box in the canvas before the raster goes over it. Quad and
 * hole are rounded to the same physical pixels. A rotation or a transform inside another one has no quad:
 * the frame is drawn at its place with nothing in the content, never the window at its full size. */
#define TF_HOLES 32
static struct { int on, skip; float sx, sy, tx, ty, op; Rect outer; } tfv;
static struct { float x, y, w, h; Rect clip; } tf_holes[TF_HOLES];
static int ntf_holes;

void wl_tf_begin(int node, float sx, float sy, float tx, float ty, float op, int skip) {
    const Node *n = node_get(node);
    tfv.on = 1; tfv.skip = skip; tfv.sx = sx; tfv.sy = sy; tfv.tx = tx; tfv.ty = ty; tfv.op = op;
    tfv.outer = n && n->parent ? node_clip(n->parent->id) : (Rect){ -65536, -65536, 65536, 65536 };
    ntf_holes = 0;
}
void wl_tf_end(void) { tfv.on = 0; }
void wl_tf_nested(int d) { tfv.skip += d; }

static Rect tf_map(Rect r) {
    float x0 = r.x0 * tfv.sx + tfv.tx, y0 = r.y0 * tfv.sy + tfv.ty, x1 = r.x1 * tfv.sx + tfv.tx, y1 = r.y1 * tfv.sy + tfv.ty;
    return rect_and(tfv.outer, (Rect){ (int)floorf(fminf(x0, x1)), (int)floorf(fminf(y0, y1)), (int)ceilf(fmaxf(x0, x1)), (int)ceilf(fmaxf(y0, y1)) });
}

void wl_tf_open_holes(Canvas *c) {
    Rect old = c->clip;
    for (int i = 0; i < ntf_holes; i++) {
        canvas_set_clip(c, rect_and(old, rect_and(phys_rect(tf_holes[i].clip), pixel_box(tf_holes[i].x, tf_holes[i].y, tf_holes[i].w, tf_holes[i].h))));
        canvas_clear(c, 0);
    }
    canvas_set_clip(c, old);
    ntf_holes = 0;
}

/* CPU path: the buffer into its logical box (x, y, lw × lh) at the display's resolution. A client
 * that rendered at exactly that size (fractional-scale) is copied 1:1; others are scaled. */
static void blit_surface(Canvas *c, const Surf *s, float x, float y, float sxk, float syk, float op) {
    float sx, sy, sw, sh;
    source_rect(s, &sx, &sy, &sw, &sh);
    float dx = PVX(x), dy = PVY(y), dw = s->lw * paint_view.k * sxk, dh = s->lh * paint_view.k * syk;
    if (sx == 0 && sy == 0 && sw == (float)s->w && sh == (float)s->h && fabsf(dw - sw) < 0.5f && fabsf(dh - sh) < 0.5f)
        canvas_blit(c, s->px, s->w, s->h, (int)lroundf(dx), (int)lroundf(dy), 0, op, s->opaque);
    else canvas_blit_scaled(c, s->px, s->w, s->w, s->h, sx, sy, sw, sh, dx, dy, dw, dh, op, s->opaque);
}

/* A screenshot while the GPU composes: a window whose content is only a dmabuf texture (a GPU app,
 * for example a browser) has no pixels on the CPU, so it is read back for the capture. Without this
 * the capture showed the theme's frame and shadow with nothing inside. malloc'd, or NULL. */
static uint32_t *capture_readback(const Surf *s) {
    if (!paint_capture_mode || s->px || !s->dmabuf || !s->content) return NULL;
    const GpuTex *t = s->dmabuf->tex;
    int w = s->dmabuf->d.width, h = s->dmabuf->d.height;
    if (!gpu_tex_current(t) || w <= 0 || h <= 0 || w > 8192 || h > 8192) return NULL;
    uint32_t *px = malloc((size_t)w * (size_t)h * 4);
    if (px && gpu_tex_read(t, px, w, h) == 0) { upright(&px, &w, &h, s->tf); return px; }
    free(px);
    return NULL;
}

static void paint_tree_r(Canvas *c, Surf *s, float x, float y, float op_tree, Rect clip);
static void paint_tree(Canvas *c, Surf *s, float x, float y, float op_tree, Rect clip) {
    if (!walk_enter()) return;
    paint_tree_r(c, s, x, y, op_tree, clip);
    walk_depth--;
}
static void paint_tree_r(Canvas *c, Surf *s, float x, float y, float op_tree, Rect clip) {
    uint32_t *tmp;
    for (int i = 0; i < s->nbelow; i++)             /* placed under it (wl_subsurface.place_below) */
        paint_tree(c, s->kids[i], x + s->kids[i]->sx, y + s->kids[i]->sy, op_tree, clip);
    float op = op_tree * surf_alpha(s);         /* wp_alpha_modifier_v1: this surface only, not its subsurfaces */
    s->hole_sig = hole_sig(s);          /* the shape it was painted with: damage_box and the GPU path compare it */
    if (gpu_active() && !paint_capture_mode) {          /* in a screenshot they are always copied */
        Surf *tt = toplevel_of(s);
        if (tt) tt->tf_drawn = tfv.on;
        if (tfv.on) {
            if (s->content && !tfv.skip && ntf_holes < TF_HOLES && ndraws[0] < 128) {
                float X = x * tfv.sx + tfv.tx, Y = y * tfv.sy + tfv.ty, W = s->lw * tfv.sx, H = s->lh * tfv.sy;
                Rect m = tf_map(clip);
                add_draw(0, s, X, Y, m, op_tree * tfv.op);   /* (its opacity at draw time: surf_alpha) */
                draws[0][ndraws[0] - 1].sx = tfv.sx;
                draws[0][ndraws[0] - 1].sy = tfv.sy;
                tf_holes[ntf_holes].x = X; tf_holes[ntf_holes].y = Y; tf_holes[ntf_holes].w = W; tf_holes[ntf_holes].h = H;
                tf_holes[ntf_holes++].clip = m;
                Rect old = c->clip;                     /* in the raster */
                canvas_set_clip(c, rect_and(rect_and(old, phys_rect(clip)),
                                            (Rect){ (int)floorf(PVX(x)), (int)floorf(PVY(y)), (int)ceilf(PVX(x + s->lw)), (int)ceilf(PVY(y + s->lh)) }));
                canvas_clear(c, 0);
                canvas_set_clip(c, old);
            }
        } else if (s->content) {
            Rect b = hole_pixels(s, add_draw(0, s, x, y, clip, op_tree), x, y);
            if (lay.what != WL_LAYER_NOTE) {            /* (there the layer's image has it already) */
                /* hole in the UI: what was painted below shows the window */
                Rect old = c->clip;
                canvas_set_clip(c, rect_and(rect_and(old, phys_rect(clip)), b));
                canvas_clear(c, 0);
                canvas_set_clip(c, old);
            }
        }
    } else if (s->px) blit_surface(c, s, x, y, 1, 1, op);
    else if ((tmp = capture_readback(s))) {
        s->px = tmp;
        blit_surface(c, s, x, y, 1, 1, op);
        s->px = NULL;
        free(tmp);
    }
    for (int i = s->nbelow; i < s->nkids; i++) paint_tree(c, s->kids[i], x + s->kids[i]->sx, y + s->kids[i]->sy, op_tree, clip);
}

void wl_paint_begin(void) { ndraws[0] = ndraws[1] = 0; }

/* What is below a moving window (ui/paint.c) is painted once: its app windows (GPU
 * path) are saved and noted again on every frame. */
static Draw kept[128];
static int nkept;
void wl_paint_keep(void) {
    nkept = ndraws[0];
    memcpy(kept, draws[0], sizeof kept[0] * (size_t)nkept);
}
void wl_paint_kept(void) {
    for (int i = 0; i < nkept && ndraws[0] < 128; i++) draws[0][ndraws[0]++] = kept[i];
}

/* LORD_PAINT_VERIFY (main.c): its check repaint notes the app windows again; the frame keeps its list. */
static Draw verify_draws[2][128];
static int verify_n[2];
void wl_paint_save(void) {
    memcpy(verify_draws, draws, sizeof verify_draws);
    memcpy(verify_n, ndraws, sizeof verify_n);
}
void wl_paint_restore(void) {
    memcpy(draws, verify_draws, sizeof draws);
    memcpy(ndraws, verify_n, sizeof ndraws);
}

/* GPU drag (ui/paint.c): whether an app window noted so far for layer 0 is drawn into r (physical px of the
 * display being painted): its box as draw_surface gives it, one pixel more on each side for the
 * filtering, cut by its clip. A window that is gone is not drawn. */
int wl_draws_meet(Rect r) {
    for (int i = 0; i < ndraws[0]; i++) {
        const Draw *d = &draws[0][i];
        const Surf *s = d->media ? NULL : find(d->sid);
        if (!s && !d->media) continue;
        float dw = d->media ? d->mw : s->lw, dh = d->media ? d->mh : s->lh;
        Rect b = rect_and(phys_rect(d->clip), (Rect){ (int)floorf(PVX(d->x)) - 1, (int)floorf(PVY(d->y)) - 1,
                                                      (int)ceilf(PVX(d->x + dw * d->sx)) + 1, (int)ceilf(PVY(d->y + dh * d->sy)) + 1 });
        if (b.x0 < r.x1 && r.x0 < b.x1 && b.y0 < r.y1 && r.y0 < b.y1) return 1;
    }
    return 0;
}

/* Hands (docs/HANDS.md "Not in an agent's screenshot"): an isolated app's handsDeny and protected boxes
 * (BOP_HANDS_MARKS) are painted black in an agent's capture, as lord-server's own marked nodes are (hands/handsmark.c).
 * wl_hands_capture_prepare (before the capture) has every such app say its boxes again, as an agent's input does; one that
 * doesn't answer in time has its windows and menus painted black whole (hc_late). */
#define HC_LATE_MAX 32
static int hc_late[HC_LATE_MAX], hc_nlate, hc_all;
static pid_t client_pid(struct wl_client *c);
static int hands_settle(struct wl_client *c);
void wl_hands_capture_prepare(void) {
    hc_nlate = hc_all = 0;
    if (!dpy) return;
    struct wl_client *cl[HC_LATE_MAX];
    int ncl = 0;
    for (int i = 0; i < MAX_SURF; i++) {
        Surf *s = surfs[i];
        if (!s || !s->client || s->role != R_TOPLEVEL || !brokersrv_is_app_pid((int)client_pid(s->client))) continue;
        int seen = 0;
        for (int k = 0; k < ncl && !seen; k++) seen = cl[k] == s->client;
        if (seen) continue;
        if (ncl >= HC_LATE_MAX) { hc_all = 1; break; }      /* more apps than can be asked: all of them black */
        cl[ncl++] = s->client;
    }
    /* every app is asked afresh, whether or not input reached it since its last answer: the boxes a capture hides are
     * never older than the capture (security review of 3fb9dcf0a) */
    brokersrv_hands_touch();
    for (int k = 0; k < ncl; k++) {
        int pid = (int)client_pid(cl[k]);
        if (hands_settle(cl[k]) < 0) hc_late[hc_nlate++] = pid;
    }
}
static int hc_is_late(int pid) {
    if (hc_all) return 1;
    for (int i = 0; i < hc_nlate; i++) if (hc_late[i] == pid) return 1;
    return 0;
}
/* 1 when anything of this app's window must be hidden from an agent's capture (a box, or boxes that may be stale) */
static int hands_app_hidden(Surf *top) {
    if (!paint_capture_mode || !paint_hands_capture || !top || !top->client) return 0;
    int pid = (int)client_pid(top->client);
    if (!brokersrv_is_app_pid(pid)) return 0;
    brokerhands_open(hands_open_now());
    return hc_is_late(pid) || brokersrv_hands_keys(pid) != 0;
}
static void hands_black_rect(Canvas *c, float x, float y, float w, float h) {
    float x0 = floorf(PVX(x)), y0 = floorf(PVY(y));
    canvas_rrect(c, x0, y0, ceilf(PVX(x + w)) - x0, ceilf(PVY(y + h)) - y0, 0, 0xff000000u);
}
/* over what was just painted of `top`'s window (or one of its menus): its app's boxes, with the window's 0,0 at (ox, oy),
 * inside the part (x, y, w, h) that was painted. The canvas clip is the caller's. */
static void hands_app_black(Canvas *c, Surf *top, float ox, float oy, float x, float y, float w, float h) {
    if (!paint_capture_mode || !paint_hands_capture || !top || !top->client || w <= 0 || h <= 0) return;
    int pid = (int)client_pid(top->client);
    if (!brokersrv_is_app_pid(pid)) return;
    static float r[BH_WINS * BH_BOXES][4];
    brokerhands_open(hands_open_now());
    int n = hc_is_late(pid) ? -1 : brokersrv_hands_rects(pid, ox, oy, x, y, w, h, r, BH_WINS * BH_BOXES);
    if (n < 0) { hands_black_rect(c, x, y, w, h); return; }
    for (int i = 0; i < n; i++) hands_black_rect(c, r[i][0], r[i][1], r[i][2], r[i][3]);
}

static void droid_resize_note(Surf *s);
void wl_paint(Canvas *c, int id, int node, float x, float y, float w, float h, float op) {
    Surf *s = find(id);
    if (!s || s->role != R_TOPLEVEL) return;
    /* a live picture of it elsewhere (the app switcher's card, <Surface preview>): painted, but its box, the window's whole
     * frame, never becomes the window's node nor its size (the app was told the frame's size while Alt+Tab showed it) */
    Node *pn = node_get(node);
    int preview = pn && pn->surface_preview;
    if (!preview) s->node = node;
    int iw = (int)(w + 0.5f), ih = (int)(h + 0.5f);
    /* the theme's frame decides the size: if it changed, the app is asked (except in fullscreen) */
    if (!preview && s->mapped && s != fs_surf && iw > 16 && ih > 16 && (iw != s->conf_w || ih != s->conf_h) && !size_refused(s, iw, ih)) {
        s->conf_w = iw;
        s->conf_h = ih;
        send_toplevel_configure(s);
        droid_resize_note(s);
        x_limits_note(s);
    }
    if (!preview && s->xw && s->mapped && s != fs_surf && !paint_capture_mode) xwm_place(s->xw, (int)lroundf(x), (int)lroundf(y));   /* X routes the pointer by it */
    if (s == fs_surf) return;                   /* presented by the compositor, on top of everything */
    Rect box = { (int)floorf(x), (int)floorf(y), (int)ceilf(x + w), (int)ceilf(y + h) };
    Rect clip = tfv.on ? box : rect_and(node_clip(node), box);  /* node_clip is the untransformed tree's */
    Rect old = canvas_push_clip(c, PVX(x), PVY(y), w * paint_view.k, h * paint_view.k);
    paint_tree(c, s, x - s->gx, y - s->gy, op, clip);
    hands_app_black(c, s, x - s->gx, y - s->gy, x, y, w, h);    /* an agent's capture: the app's person-only boxes */
    canvas_set_clip(c, old);
}

/* The content box of a surface node, as paint.c gives it to wl_paint (logical px). */
static void surface_box(const Node *n, float *w, float *h) {
    const float *pd = node_padding(n);
    *w = n->w - pd[EDGE_L] - pd[EDGE_R] - node_border(n, EDGE_L) - node_border(n, EDGE_R);
    *h = n->h - pd[EDGE_T] - pd[EDGE_B] - node_border(n, EDGE_T) - node_border(n, EDGE_B);
}
/* the <Surface> node of surface id in the tree that is the window's own (not a preview: the app switcher's card) */
static int surface_node_of(Node *n, int id) {
    if (!n || n->type == NODE_RAW) return 0;
    if (n->type == NODE_SURFACE && n->term == id && !n->surface_preview) return n->id;
    for (Node *c = n->first; c; c = c->next) { int r = surface_node_of(c, id); if (r) return r; }
    return 0;
}

/* After each layout: a window's size goes to its app as soon as the theme gave it one, never only when the window is
 * painted. wl_paint asks too, but a window that isn't painted (nothing on screen: a headless session nobody watches, the
 * displays off after idle; a window still fully transparent as it opens) kept the size its app first asked for until
 * something else drew the screen: a new Android app's window in a headless session got its configure 11 to 46 s late,
 * when a screenshot connection made it draw a frame. */
void wl_sync_sizes(Node *root) {
    if (!dpy || !root) return;
    for (int i = 0; i < MAX_SURF; i++) {
        Surf *s = surfs[i];
        if (!s || s->role != R_TOPLEVEL || !s->mapped || s == fs_surf) continue;
        Node *n = s->node ? node_get(s->node) : NULL;
        if (!n || n->type != NODE_SURFACE || n->term != s->id || n->surface_preview) {   /* not painted yet, or its node went away */
            int id = surface_node_of(root, s->id);
            n = id ? node_get(id) : NULL;
            if (!n) continue;                     /* the theme hasn't shown it yet */
            s->node = n->id;
        }
        float w, h;
        surface_box(n, &w, &h);
        int iw = (int)(w + 0.5f), ih = (int)(h + 0.5f);
        if (iw > 16 && ih > 16 && (iw != s->conf_w || ih != s->conf_h) && !size_refused(s, iw, ih)) {
            s->conf_w = iw;
            s->conf_h = ih;
            send_toplevel_configure(s);
            droid_resize_note(s);
            x_limits_note(s);
        }
    }
}

static Surf *dnd_icon_at(float *x, float *y);
void wl_paint_popups(Canvas *c) {
    if (gpu_active() && !paint_capture_mode) return;    /* GPU path: they go in layer 1 */
    for (int i = 0; i < npopups; i++) {
        float x, y;
        if (!origin(popups[i], &x, &y)) continue;
        Surf *top = toplevel_of(popups[i]);
        /* an AI agent's screenshot (paint_hands_capture, docs/HANDS.md): the menu of a window it must not see (another app's
         * under an allowlist, a person-only app's) is black like the window */
        if (paint_capture_mode && paint_hands_capture && top && node_hands_black(top->node)) {
            canvas_rrect(c, floorf(PVX(x)), floorf(PVY(y)), ceilf(popups[i]->lw * paint_view.k) + 1, ceilf(popups[i]->lh * paint_view.k) + 1, 0, 0xff000000u);
            continue;
        }
        if (paint_capture_mode && top && node_protected(top->node)) {   /* menu of a protected window */
            static const float r0[4] = { 0, 0, 0, 0 };
            paint_protected_fill(c, PVX(x), PVY(y), popups[i]->lw * paint_view.k, popups[i]->lh * paint_view.k, r0);
            continue;
        }
        paint_tree(c, popups[i], x, y, 1, (Rect){ -65536, -65536, 65536, 65536 });
        /* an isolated app's menu: the part of it over one of the app's person-only boxes (window coordinates) */
        float tx, ty;
        if (top && top != popups[i] && paint_capture_mode && paint_hands_capture) {
            if (origin(top, &tx, &ty)) hands_app_black(c, top, tx, ty, x, y, (float)popups[i]->lw, (float)popups[i]->lh);
            else if (hands_app_hidden(top)) hands_black_rect(c, x, y, (float)popups[i]->lw, (float)popups[i]->lh);
        }
    }
    float ix, iy;
    Surf *icon = dnd_icon_at(&ix, &iy);
    if (icon) paint_tree(c, icon, ix, iy, 1, (Rect){ -65536, -65536, 65536, 65536 });
}

/* Texture with a surface's current content (GPU path). */
static GpuTex *surface_tex(Surf *s) {
    if (s->dmabuf) {
        GpuTex *t = dm_tex(s->dmabuf);
        if (t || !s->px) return t;
        /* this context does not import it: the last good frame (px) is drawn instead */
    }
    if (s->px && (s->tex_dirty || !s->tex)) {
        /* only what the app damaged since the last upload (GL_EXT_unpack_subimage, gpu_tex_pixels_rect) */
        if (!s->tex || s->tex_full) s->tex = gpu_tex_pixels(s->tex, s->px, s->w, s->h, s->opaque);
        else s->tex = gpu_tex_pixels_rect(s->tex, s->px, s->w, s->h, s->opaque,
                                          (Rect){ s->tex_dmg.x0, s->tex_dmg.y0, s->tex_dmg.x1, s->tex_dmg.y1 });
        s->tex_dirty = s->tex_full = 0;
        s->tex_dmg = (BufBox){ 0, 0, 0, 0 };
    }
    return s->tex;
}

/* A surface's texture at a physical rect: its source rect (upright pixels), turned back to the buffer's own for a
 * transformed dmabuf (shared memory is already upright, buftf.h) */
static void draw_tex(Surf *s, GpuTex *t, float px, float py, float pw, float ph, Rect pclip, float op) {
    float sx, sy, sw, sh, uv[8];
    source_rect(s, &sx, &sy, &sw, &sh);
    int tf = s->dmabuf && t == s->dmabuf->tex ? s->tf : 0;
    if (!tf) { gpu_draw(t, px, py, pw, ph, sx, sy, sw, sh, pclip, op); return; }
    float uw = (float)(buftf_swaps(tf) ? s->h : s->w), uh = (float)(buftf_swaps(tf) ? s->w : s->h);
    buftf_corners(tf, uw, uh, sx, sy, sx + sw, sy + sh, uv);
    gpu_draw_uv(t, px, py, pw, ph, uv, pclip, op);
}

static void draw_surface(Surf *s, float x, float y, float dw, float dh, Rect clip, float op) {
    /* x, y, dw, dh and clip are logical; the GPU draws in the display's physical pixels (paint_view) */
    GpuTex *t = s->content ? surface_tex(s) : NULL;
    if (!t) return;
    draw_tex(s, t, PVX(x), PVY(y), dw * paint_view.k, dh * paint_view.k, phys_rect(clip), op);
}

static void draw_tree_r(Surf *s, float x, float y, float scale_x, float scale_y, Rect clip);
static void draw_tree(Surf *s, float x, float y, float scale_x, float scale_y, Rect clip) {
    if (!walk_enter()) return;
    draw_tree_r(s, x, y, scale_x, scale_y, clip);
    walk_depth--;
}
static void draw_tree_r(Surf *s, float x, float y, float scale_x, float scale_y, Rect clip) {
    for (int i = 0; i < s->nbelow; i++)             /* placed under it (wl_subsurface.place_below) */
        draw_tree(s->kids[i], x + s->kids[i]->sx * scale_x, y + s->kids[i]->sy * scale_y, scale_x, scale_y, clip);
    draw_surface(s, x, y, s->lw * scale_x, s->lh * scale_y, clip, surf_alpha(s));
    for (int i = s->nbelow; i < s->nkids; i++)
        draw_tree(s->kids[i], x + s->kids[i]->sx * scale_x, y + s->kids[i]->sy * scale_y, scale_x, scale_y, clip);
}

/* The fullscreen window takes the whole output (if its size does not match, it is scaled). */
static void fs_box(float *x, float *y, float *sx, float *sy) {
    int w, h;
    geometry(fs_surf, &w, &h);
    float fx, fy, fw, fh;
    fs_rect(&fx, &fy, &fw, &fh);                /* its display */
    *sx = w > 0 ? fw / w : 1;
    *sy = h > 0 ? fh / h : 1;
    *x = fx - fs_surf->gx * *sx;
    *y = fy - fs_surf->gy * *sy;
}

/* A media node's GPU picture, as noted by wl_paint_media; its texture is looked up now (the source may have a newer one,
 * or none: then the hole shows what is below until the next paint, except a machine's picture, whose place is filled
 * with its window's background so the window never turns see-through while the guest changes its display mode,
 * vm/vmpixel.h, GitHub #305) */
static void draw_media(const Draw *d) {
    int flip = 0;
    GpuTex *t = media_gpu_tex(d->media, &flip);
    Rect p = pixel_box(d->x, d->y, d->mw * d->sx, d->mh * d->sy);      /* the hole's pixels */
    if (!t) {
        uint32_t bg = media_gpu_backing(d->media);
        if (bg && d->op >= 0.999f) gpu_fill(rect_and(p, phys_rect(d->clip)), bg);
        return;
    }
    float sy = d->msy, sh = d->msh;
    if (flip) { sy = d->msy + d->msh; sh = -d->msh; }     /* the texture's first row is the picture's bottom */
    gpu_draw(t, (float)p.x0, (float)p.y0, (float)(p.x1 - p.x0), (float)(p.y1 - p.y0), d->msx, sy, d->msw, sh, phys_rect(d->clip), d->op);
}

/* A media node whose picture is a GPU texture (media/mview.c; docs/MACHINES-GPU.md, "A vGPU's picture without a
 * readback"): noted for layer 0 and a hole opened in the UI, as paint_tree does for an app window, so the GPU draws the
 * picture straight from its texture below the UI. Physical coordinates of the canvas being painted come in (the box of
 * the node, bx…, and where the picture goes, px…) and are noted as logical ones. 0 when it can't be drawn that way (no
 * GPU, a capture, inside a rotation): the caller paints the CPU's pixels. */
int wl_paint_media(Canvas *c, int src, int node, float bx, float by, float bw, float bh, float px, float py, float pw, float ph,
                   float sx, float sy, float sw, float sh, float op) {
    if (!gpu_active() || paint_capture_mode || paint_view.k <= 0 || pw <= 0 || ph <= 0) return 0;
    float k = paint_view.k;
    /* physical → logical, the inverse of PVX / PVY */
    float lx = (px - paint_view.dx) / k + paint_view.x, ly = (py - paint_view.dy) / k + paint_view.y;
    float lbx = (bx - paint_view.dx) / k + paint_view.x, lby = (by - paint_view.dy) / k + paint_view.y;
    Rect box = { (int)floorf(lbx), (int)floorf(lby), (int)ceilf(lbx + bw / k), (int)ceilf(lby + bh / k) };
    Draw d = { .sid = 0, .x = lx, .y = ly, .clip = tfv.on ? box : rect_and(node_clip(node), box), .op = op, .sx = 1, .sy = 1,
               .media = src, .mw = pw / k, .mh = ph / k, .msx = sx, .msy = sy, .msw = sw, .msh = sh };
    Rect old = c->clip;
    if (tfv.on) {
        if (tfv.skip || ntf_holes >= TF_HOLES || ndraws[0] >= 128) return 0;
        d.x = lx * tfv.sx + tfv.tx; d.y = ly * tfv.sy + tfv.ty; d.sx = tfv.sx; d.sy = tfv.sy;
        d.clip = tf_map(d.clip); d.op *= tfv.op;
        draws[0][ndraws[0]++] = d;
        tf_holes[ntf_holes].x = d.x; tf_holes[ntf_holes].y = d.y; tf_holes[ntf_holes].w = d.mw * tfv.sx; tf_holes[ntf_holes].h = d.mh * tfv.sy;
        tf_holes[ntf_holes++].clip = d.clip;
        canvas_set_clip(c, rect_and(rect_and(old, phys_rect(box)), (Rect){ (int)floorf(px), (int)floorf(py), (int)ceilf(px + pw), (int)ceilf(py + ph) }));
        canvas_clear(c, 0);
        canvas_set_clip(c, old);
        return 1;
    }
    if (ndraws[0] >= 128) return 0;
    draws[0][ndraws[0]++] = d;
    if (lay.what == WL_LAYER_NOTE) return 1;
    /* the hole: where the picture is, inside the node and the clip (the bands beside it keep the UI's background) */
    canvas_set_clip(c, rect_and(rect_and(old, phys_rect(d.clip)), pixel_box(d.x, d.y, d.mw, d.mh)));
    canvas_clear(c, 0);
    canvas_set_clip(c, old);
    return 1;
}

/* A frosted node (a backdrop blur) whose only backdrop is a GPU picture already noted for layer 0 on this display (ui/paint.c
 * decides that): noted after it, so the GPU blurs that picture into the node's box with each frame (gpu_draw_frosted)
 * and the CPU neither copies the picture's rows nor blurs them. Logical box, radius and blur. 0: not noted (no such
 * picture here, inside a transform, the list full): the caller blurs on the CPU. */
int wl_paint_frost(int src, int node, float x, float y, float w, float h, float rad, float blur) {
    if (!gpu_active() || paint_capture_mode || tfv.on || src <= 0 || w <= 0 || h <= 0 || ndraws[0] >= 128) return 0;
    const Draw *v = NULL;
    for (int i = ndraws[0] - 1; i >= 0 && !v; i--)
        if (draws[0][i].media == src && !draws[0][i].frost && draws[0][i].sx == 1 && draws[0][i].sy == 1) v = &draws[0][i];
    if (!v || x < v->x - 0.5f || y < v->y - 0.5f || x + w > v->x + v->mw + 0.5f || y + h > v->y + v->mh + 0.5f) return 0;
    Draw d = *v;
    d.frost = 1;
    d.fx = x; d.fy = y; d.fw = w; d.fh = h; d.frad = rad; d.fblur = blur;
    Rect box = { (int)floorf(x), (int)floorf(y), (int)ceilf(x + w), (int)ceilf(y + h) };
    d.clip = rect_and(rect_and(v->clip, node_clip(node)), box);
    draws[0][ndraws[0]++] = d;
    return 1;
}

static void draw_frost(const Draw *d) {
    int flip = 0;
    GpuTex *t = media_gpu_tex(d->media, &flip);
    if (!t) return;
    float sy = d->msy, sh = d->msh;
    if (flip) { sy = d->msy + d->msh; sh = -d->msh; }
    float k = paint_view.k;
    gpu_draw_frosted(t, PVX(d->x), PVY(d->y), d->mw * k, d->mh * k, d->msx, sy, d->msw, sh,
                     PVX(d->fx), PVY(d->fy), d->fw * k, d->fh * k, d->frad * k, (int)(d->fblur * k + 0.5f), phys_rect(d->clip));
}

/* The safety band over the fullscreen window (ui.h PAINT_SAFETY_Z): the box it draws in on the window's display, 0 when
 * it draws nothing there. */
static int safety_over_fs(Box *b) {
    Box sb;
    band_sync();
    if (!fs_surf || !fs_surf->content || !paint_safety_box(&sb)) return 0;
    float fx, fy, fw, fh;
    fs_rect(&fx, &fy, &fw, &fh);
    Box r = { sb.x0 > fx ? sb.x0 : fx, sb.y0 > fy ? sb.y0 : fy, sb.x1 < fx + fw ? sb.x1 : fx + fw, sb.y1 < fy + fh ? sb.y1 : fy + fh };
    if (b) *b = r;
    return r.x1 > r.x0 && r.y1 > r.y0;
}

/* GPU path: the band painted by the CPU into a transparent picture of its box alone (the pill is a few hundred pixels,
 * a prompt a few hundred thousand), uploaded and drawn over the fullscreen window and its menus. The scene's own copy
 * of it is below the window, so it is drawn once. */
static GpuTex *safety_tex;
static uint32_t *safety_px;
static size_t safety_cap;
static void draw_safety(void) {
    Box b;
    if (!safety_over_fs(&b)) return;
    Rect p = phys_rect((Rect){ (int)floorf(b.x0), (int)floorf(b.y0), (int)ceilf(b.x1), (int)ceilf(b.y1) });
    if (p.x0 < 0) p.x0 = 0;
    if (p.y0 < 0) p.y0 = 0;
    int w = p.x1 - p.x0, h = p.y1 - p.y0;
    if (w <= 0 || h <= 0 || w > 8192 || h > 8192) return;
    size_t need = (size_t)w * (size_t)h;
    if (need > safety_cap) {
        uint32_t *n = realloc(safety_px, need * 4);
        if (!n) return;
        safety_px = n;
        safety_cap = need;
    }
    memset(safety_px, 0, need * 4);
    Canvas c;
    canvas_init(&c, safety_px, w, h, w);
    PaintView v = paint_view;
    paint_view.dx -= (float)p.x0;                   /* the picture's (0, 0) is the box's top left */
    paint_view.dy -= (float)p.y0;
    paint_safety(&c, b);
    paint_view = v;
    safety_tex = gpu_tex_pixels(safety_tex, safety_px, w, h, 0);
    if (safety_tex) gpu_draw(safety_tex, (float)p.x0, (float)p.y0, (float)w, (float)h, 0, 0, (float)w, (float)h, p, 1);
}

int wl_gpu_layers_empty(void) { float x, y; return !ndraws[0] && !ndraws[1] && !fs_surf && !npopups && !dnd_icon_at(&x, &y); }
/* the cube's snapshots (cube/snap.c): a fullscreen surface, a menu or popup, or a drag icon is drawn over the desktop */
int wl_gpu_layer1_busy(void) { float x, y; return fs_surf != NULL || npopups > 0 || dnd_icon_at(&x, &y) != NULL; }

void wl_gpu_draw_layer(int layer) {
    Rect all = { -65536, -65536, 65536, 65536 };
    if (layer == 0) {
        for (int i = 0; i < ndraws[0]; i++) {
            Draw *d = &draws[0][i];
            if (d->media) { if (d->frost) draw_frost(d); else draw_media(d); continue; }
            Surf *s = find(d->sid);
            if (!s || !s->content) continue;
            Rect p = pixel_box(d->x, d->y, s->lw * d->sx, s->lh * d->sy), cl = phys_rect(d->clip);     /* the hole's pixels */
            if (d->inlay && d->lview == paint_view.index) {
                p = d->lpx;
                cl = (Rect){ cl.x0 - 1, cl.y0 - 1, cl.x1 + 1, cl.y1 + 1 };      /* its hole may be a pixel off the clip there */
            }
            GpuTex *t = surface_tex(s);
            if (t) draw_tex(s, t, (float)p.x0, (float)p.y0, (float)(p.x1 - p.x0), (float)(p.y1 - p.y0), cl, d->op * surf_alpha(s));
        }
        return;
    }
    if (fs_surf && fs_surf->content) {
        float x, y, sx, sy;
        fs_box(&x, &y, &sx, &sy);
        draw_tree(fs_surf, x, y, sx, sy, all);
    }
    for (int i = 0; i < npopups; i++) {
        float x, y;
        if (origin(popups[i], &x, &y)) draw_tree(popups[i], x, y, 1, 1, all);
    }
    float ix, iy;
    Surf *icon = dnd_icon_at(&ix, &iy);
    if (icon) draw_tree(icon, ix, iy, 1, 1, all);
    if (fs_surf && fs_surf->content) draw_safety();
}

/* A fullscreen window and its subsurfaces, scaled as one (the GPU path's draw_tree): a browser such as Firefox draws
 * its page in a subsurface and leaves the window's own buffer clear, so copying only the window showed nothing. */
static void blit_tree_r(Canvas *c, Surf *s, float x, float y, float sxk, float syk);
static void blit_tree(Canvas *c, Surf *s, float x, float y, float sxk, float syk) {
    if (!walk_enter()) return;
    blit_tree_r(c, s, x, y, sxk, syk);
    walk_depth--;
}
static void blit_tree_r(Canvas *c, Surf *s, float x, float y, float sxk, float syk) {
    for (int i = 0; i < s->nbelow; i++)
        blit_tree(c, s->kids[i], x + s->kids[i]->sx * sxk, y + s->kids[i]->sy * syk, sxk, syk);
    s->fs_sig = hole_sig(s);                    /* the shape it was drawn with (damage_sub) */
    if (s->content) {
        uint32_t *tmp = s->px ? NULL : capture_readback(s);      /* a GPU app in a screenshot */
        if (tmp) s->px = tmp;
        if (s->px) blit_surface(c, s, x, y, sxk, syk, surf_alpha(s));
        if (tmp) { s->px = NULL; free(tmp); }
    }
    for (int i = s->nbelow; i < s->nkids; i++)
        blit_tree(c, s->kids[i], x + s->kids[i]->sx * sxk, y + s->kids[i]->sy * syk, sxk, syk);
}

/* CPU path: fullscreen and its menus are copied over the already built frame. */
void wl_paint_fullscreen(Canvas *out) {
    band_sync();
    if (!fs_surf || !fs_surf->content) return;
    float x, y, sx, sy, fx, fy, fw, fh;
    fs_box(&x, &y, &sx, &sy);
    fs_rect(&fx, &fy, &fw, &fh);
    /* only on the display it covers (a mirror shows the same rect) */
    double vx1 = paint_view.x + (out->w - paint_view.dx) / paint_view.k, vy1 = paint_view.y + (out->h - paint_view.dy) / paint_view.k;
    if (fx >= vx1 || fy >= vy1 || fx + fw <= paint_view.x || fy + fh <= paint_view.y) return;
    if (paint_capture_mode && node_protected(fs_surf->node)) {
        /* a protected window in full screen: the protected fill over the display it covers, its menus with it; the
         * other displays of a capture of them all keep their own picture */
        static const float r0[4] = { 0, 0, 0, 0 };
        Rect oc = out->clip;
        canvas_set_clip(out, (Rect){ 0, 0, out->w, out->h });
        paint_protected_fill(out, PVX(fx), PVY(fy), fw * paint_view.k, fh * paint_view.k, r0);
        canvas_set_clip(out, oc);
        paint_safety(out, (Box){ fx, fy, fx + fw, fy + fh });
        return;
    }
    Rect oc = out->clip;
    canvas_set_clip(out, rect_and(oc, (Rect){ (int)floorf(PVX(fx)), (int)floorf(PVY(fy)), (int)ceilf(PVX(fx + fw)), (int)ceilf(PVY(fy + fh)) }));
    blit_tree(out, fs_surf, x, y, sx, sy);
    /* an agent's capture of an isolated app in full screen with a person-only box showing: its picture is scaled, so the
     * boxes aren't mapped: the whole of it black, and its menus */
    int hid = hands_app_hidden(fs_surf);
    if (hid) hands_black_rect(out, fx, fy, fw, fh);
    canvas_set_clip(out, oc);
    for (int i = 0; i < npopups; i++) {
        float px, py;
        if (!origin(popups[i], &px, &py)) continue;
        paint_tree(out, popups[i], px, py, 1, (Rect){ -65536, -65536, 65536, 65536 });
        Surf *pt = toplevel_of(popups[i]);
        if (pt == fs_surf ? hid : hands_app_hidden(pt)) hands_black_rect(out, px, py, (float)popups[i]->lw, (float)popups[i]->lh);
    }
    float ix, iy;
    Surf *icon = dnd_icon_at(&ix, &iy);
    if (icon) paint_tree(out, icon, ix, iy, 1, (Rect){ -65536, -65536, 65536, 65536 });
    /* the safety band over all of it, on the display the window covers (elsewhere the scene shows it already) */
    paint_safety(out, (Box){ fx, fy, fx + fw, fy + fh });
}

int wl_fullscreen_active(void) { return fs_surf && fs_surf->content; }
int wl_fullscreen_box(float *x, float *y, float *w, float *h) {
    if (!fs_surf || !fs_surf->content) return 0;
    fs_rect(x, y, w, h);
    return 1;
}
static int timing_due(void);
static int waits_frame(Surf *s);
static void timing_refreshed(Surf *s);
int wl_wants_frame(void) { return need_frame || frames_held || timing_due(); }
unsigned wl_new_content(void) {
    unsigned k = need_frame ? new_keys : 0;
    new_keys = 0;
    return k;
}

/* Direct scanout: the fullscreen window has a dmabuf the size of the output, there are no
 * menus on top, the safety band draws nothing over it (the privacy pill, Hands' banner, a prompt: composed while one
 * shows) and the cursor does not need to be drawn (cursor plane or hidden). A buffer the driver refuses is composed:
 * then scanout_done is never called, and the reference taken for the screen is given back here. */
static void scanout_done(void *data) {
    Dmabuf *d = data;
    d->scanned = 0;
    int current = 0;
    for (int i = 0; i < MAX_SURF && !current; i++) if (surfs[i] && surfs[i]->dmabuf == d) current = 1;
    if (d->res && !current) wl_buffer_send_release(d->res);
    for (int i = 0; i < d->nsrel; i++) sobj_release_after(&d->srel[i], d->d.fd[0]);   /* off the screen now */
    d->nsrel = 0;
    dm_unref(d);
}

int wl_try_scanout(int cursor_free) {
    float ix, iy;
    if (!gpu_active() || !fs_surf || !fs_surf->dmabuf || npopups || fs_surf->nkids || !cursor_free || dnd_icon_at(&ix, &iy)) return 0;
    if (safety_over_fs(NULL)) return 0;
    Dmabuf *d = fs_surf->dmabuf;
    int pw = 0, ph = 0, nused = 0;              /* one display, at its physical size */
    for (int i = 0; i < OUT_MAX; i++) if (oslots[i].used) { nused++; pw = oslots[i].o.pw; ph = oslots[i].o.ph; }
    if (nused != 1 || fs_surf->viewport || fs_surf->gx || fs_surf->gy || !gpu_can_scanout(&d->d, pw, ph)) return 0;
    d->refs++;
    d->scanned = 1;
    /* tearing-control-v1's "async" (a game that would rather tear than wait): this buffer, and only an app's own buffer
     * alone on the screen, flips without waiting for vblank when the driver can (kms.c); every other frame waits */
    int tear = fs_surf->tm && fs_surf->tm->hint == WLT_HINT_ASYNC;
    if (gpu_scanout_tear(&d->d, scanout_done, d, tear)) { d->scanned = 0; dm_unref(d); return 0; }
    return 1;
}

/* minimized, on a hidden desktop or covered: nothing of it is on screen (its menus and subsurfaces go with it) */
static int surf_hidden(Surf *s) {
    Surf *top = toplevel_of(s);
    return top && (top->xmin || top->parked || top->covered);
}

/* Back-pressure (QA N-9). A client that is not reading right now (wlfds_backed: libwayland's last send to it did not
 * fit) gets no more frame callbacks or presentation feedback until it reads: they stay in the surface's lists, and the
 * next frame after it read sends them, as many as its socket takes. An app that goes on committing by its own clock
 * and reads late (Android's composer asks for presentation feedback for every layer of every commit, and its reading
 * thread's wl_display_dispatch reads nothing until it has written its whole backlog), after a stall of lord-server's
 * own (a desktop style switch loads the new theme for a second or more) or of its own, got the whole backlog answered
 * at once (60 bytes for each feedback it asked for with 16), past what libwayland keeps for one client
 * (WL_CLIENT_BUFFER_MAX), and was disconnected. lord-server still reads its requests (a client blocked writing would
 * never read: libwayland-client flushes before it reads), and only what a frame sends waits; buffer releases and
 * delete_ids of what the client destroys do not, so the margin is several times larger, not unbounded.
 * The bound for a client that never reads stays: past FRAME_HOLD_MAX waiting for one client, they go anyway, and the
 * limit closes it as before (tests/wlburst_headless.sh hold; tests/wlstall_headless.sh flood). tests/wlburst_headless.sh. */
#define FRAME_HOLD_MAX 16384
static int bp_waiting;              /* some surface is bp_held (wl_dispatch looks when its client has read) */
/* its client is not reading right now */
static int client_backed(const Surf *s) { return s->client && wlfds_backed(s->client); }
/* so many frame callbacks and feedback wait for its client already (all its surfaces) that they go anyway: the limit,
 * not lord-server's memory, decides. Counted only while it does not read. */
static int hold_full(const Surf *s) {
    if (!client_backed(s)) return 0;
    int n = 0;
    for (int i = 0; i < MAX_SURF && n < FRAME_HOLD_MAX; i++) {
        const Surf *o = surfs[i];
        if (o && o->client == s->client)
            n += wl_list_length(&o->frames) + wl_list_length(&o->feedback) + wl_list_length(&o->sent_feedback);
    }
    return n >= FRAME_HOLD_MAX;
}
static void bp_hold(Surf *s) { s->bp_held = 1; bp_waiting = 1; }
/* the surface's frame callbacks done, while its client takes them; 0 when some still wait */
static int frames_send(Surf *s, unsigned t) {
    if (wl_list_empty(&s->frames)) return 1;
    int force = hold_full(s);
    struct wl_resource *cb, *tmp;
    wl_resource_for_each_safe(cb, tmp, &s->frames) {
        if (!force && client_backed(s)) { bp_hold(s); return 0; }
        wl_callback_send_done(cb, t);
        wl_resource_destroy(cb);
    }
    return 1;
}
/* the feedback of a list discarded, the same way; 0 when some still wait */
static int feedback_discard(Surf *s, struct wl_list *list) {
    if (wl_list_empty(list)) return 1;
    int force = hold_full(s);
    struct wl_resource *r, *tmp;
    wl_resource_for_each_safe(r, tmp, list) {
        if (!force && client_backed(s)) { bp_hold(s); return 0; }
        wp_presentation_feedback_send_discarded(r);
        wl_resource_destroy(r);
    }
    return 1;
}

void wl_frame_done(unsigned t, unsigned keys) {
    if (!dpy) return;
    need_frame = 0;
    frames_held = 0;
    update_surface_outputs();
    for (int i = 0; i < nrelease; i++) {
        Dmabuf *d = to_release[i].d;
        if (d->res && !d->scanned) wl_buffer_send_release(d->res);
        dm_release_point(d, &to_release[i].rel);
        dm_unref(d);
    }
    nrelease = 0;
    for (int i = 0; i < MAX_SURF; i++) {
        Surf *s = surfs[i];
        if (!s) continue;
        int hidden = surf_hidden(s);
        if (hidden && !waits_frame(s)) continue;
        if (!framegate_due(&s->fgate, hidden, t)) continue;    /* minimized, a hidden desktop: once a second */
        if (hidden) framegate_sent(&s->fgate, t);
        /* shown: with a frame of its own display, not another one's (a 60 Hz display's windows paced by a 144 Hz one's
         * frames drew frames nobody saw); while that display waits for its flip, they wait too */
        else if (!outpick_due(slot_key(s->fslot), keys)) {
            if (waits_frame(s)) frames_held = 1;
            continue;
        }
        frames_send(s, t);              /* its client not reading: the rest once it has (back-pressure, wl_dispatch) */
        wl_list_insert_list(s->sent_feedback.prev, &s->feedback);
        wl_list_init(&s->feedback);
        /* its fifo barrier: the frame was latched (timing.h); what applies now is in the next frame, feedback too */
        timing_refreshed(s);
    }
    wl_display_flush_clients(dpy);
    if (keylag_enabled) keylag_flushed();
}

/* The hidden windows' own tick (framegate.h): their waiting callbacks, once a second, when no frame of
 * lord-server's sent them; nothing of them was shown, so their presentation feedback is discarded. */
static int hidden_due(Surf *s, unsigned t, unsigned *wait) {
    if (!surf_hidden(s) || !waits_frame(s)) return 0;
    unsigned w = framegate_wait(&s->fgate, t);
    if (w && wait && w < *wait) *wait = w;
    return !w;
}

double wl_frame_hidden(unsigned t) {
    if (!dpy) return -1;
    unsigned wait = ~0u;
    int sent = 0;
    for (int i = 0; i < MAX_SURF; i++) {
        Surf *s = surfs[i];
        if (!s || !hidden_due(s, t, &wait)) continue;
        framegate_sent(&s->fgate, t);
        if (frames_send(s, t)) feedback_discard(s, &s->feedback);      /* (back-pressure: the rest a second later) */
        timing_refreshed(s);
        sent = 1;
        if (wait > FRAMEGATE_HIDDEN_MS) wait = FRAMEGATE_HIDDEN_MS;
    }
    if (sent) wl_display_flush_clients(dpy);
    return wait == ~0u ? -1 : (double)wait;
}

int wl_frame_unseen(unsigned t) {
    if (!dpy) return 0;
    int waiting = 0;
    for (int i = 0; i < MAX_SURF; i++) {
        Surf *s = surfs[i];
        if (!s) continue;
        if (!wl_list_empty(&s->frames) || !wl_list_empty(&s->feedback) || !wl_list_empty(&s->sent_feedback)) waiting = 1;
        /* (back-pressure: what its client does not take now goes at the next tick) */
        if (frames_send(s, t) && feedback_discard(s, &s->feedback)) feedback_discard(s, &s->sent_feedback);
        if (s->tm && (s->tm->barrier || s->sq.n)) { if (s->sq.n) waiting = 1; timing_refreshed(s); }   /* (fifo, timing.h) */
        feedback_discard(s, &s->feedback);
    }
    need_frame = frames_held = 0;
    if (waiting) wl_display_flush_clients(dpy);
    return waiting;
}

/* ---- fifo-v1 and commit-timing-v1 (timing.h, wltiming.h; docs/WAYLAND.md, "Frame timing") ----
 * Their held updates are the same Pend entries in the same queue as explicit sync's (s->sq): an entry applies once its
 * acquire point is signalled AND its fifo barrier is down AND its target time has come (sq_ready_now), in order. The
 * helpers here say when, and wake the loop for it. */

/* The display whose refresh paces the surface: its own, else the main one. */
static const WltClock *surf_clock(Surf *s) {
    int k = slot_key(s->fslot);
    return wlt_clock(k >= 0 ? k : slot_key(out_main));
}
static uint64_t mono_now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}
/* A frame is shown as soon as it is painted (no monitor, or a driver whose flips don't wait for vblank: main.c paces
 * them itself), not at the next vblank: wl_latch says which. */
static int timing_immediate;
/* When a frame latched at `now` is shown: at the next vblank; immediate, once painted, which takes as long as that
 * frame does (a light one well under a millisecond, the first ones of a session many): not known ahead, so `now`, and
 * an update is never shown before its time, at worst a refresh after it. */
static uint64_t timing_present(Surf *s, uint64_t now) {
    return timing_immediate ? now : wlt_next_vblank(surf_clock(s), now);
}
/* a subsurface in synchronized mode: fifo-v1 says its wait_barrier is ignored */
static int timing_nowait(const Surf *s) { return s->role == R_SUB && s->sub_sync; }

/* Is the timing part of update u ready for a frame shown at `present`? (no WlTiming: no constraint) */
static int timing_ready(Surf *s, const WltUpdate *u, uint64_t present) {
    if (!s->tm) return 1;
    return wlt_ready(u, s->tm->barrier, timing_nowait(s), present, wlt_slack(surf_clock(s)));
}

/* an update became current: its barrier and hints */
static void timing_applied(Surf *s, const WltUpdate *u) {
    if (!s->tm) return;
    wlt_applied(s->tm, u);
    /* its barrier clears with the next frame of its display: there must be one even if this update drew nothing */
    if (u->set_barrier && !surf_hidden(s)) need_frame = 1;
}

/* Its display latched a frame (or, unseen, its own tick came): the barrier clears, and what waited for it applies. */
static void timing_refreshed(Surf *s) {
    if (!s->tm) return;
    s->tm->barrier = 0;
    if (s->sq.n) sq_drain_at(s, 0);
}

/* Does the surface wait for a frame? Its frame callbacks, or a held update behind its barrier. */
static int waits_frame(Surf *s) {
    return !wl_list_empty(&s->frames) || (s->tm && s->tm->barrier && s->sq.n);
}

/* ns until the queue's first update is due by its time alone (UINT64_MAX: none, or it waits for its acquire point or
 * its barrier, which wake the loop themselves) */
static uint64_t timing_left(Surf *s, uint64_t now) {
    Pend *e = sobjq_front(&s->sq);
    if (!e || !s->tm || s->sq_src || s->sq_polling) return UINT64_MAX;
    const WltUpdate *u = &e->tu;
    if (u->wait_barrier && s->tm->barrier && !timing_nowait(s)) return UINT64_MAX;
    if (!u->has_target) return 0;
    if (timing_immediate) {                     /* the latch's frame is shown then */
        uint64_t lead = wlt_slack(surf_clock(s)), at = u->target - lead;
        return u->target <= lead || at <= now ? 0 : at - now;
    }
    return wlt_due_in(surf_clock(s), u->target, now);
}
static int timing_due(void) {
    uint64_t now = 0;
    for (int i = 0; i < MAX_SURF; i++) {
        Surf *s = surfs[i];
        if (!s || !s->tm || !s->sq.n) continue;
        if (!now) now = mono_now();
        if (timing_left(s, now) == 0) return 1;
    }
    return 0;
}

void wl_latch(unsigned keys, int immediate) {
    if (!dpy) return;
    timing_immediate = immediate;
    uint64_t now = 0;
    for (int i = 0; i < MAX_SURF; i++) {
        Surf *s = surfs[i];
        if (!s || !s->tm || !s->sq.n || !outpick_due(slot_key(s->fslot), keys)) continue;
        if (!now) now = mono_now();
        sq_drain_at(s, timing_present(s, now));
    }
}

double wl_timing_wait(int unseen) {
    if (!dpy) return -1;
    uint64_t now = 0, wait = UINT64_MAX;
    for (int i = 0; i < MAX_SURF; i++) {
        Surf *s = surfs[i];
        if (!s || !s->tm || !s->sq.n) continue;
        if (!now) now = mono_now();
        if (unseen) sq_drain_at(s, now);        /* nothing is drawn: its time came, it applies */
        uint64_t l = timing_left(s, now);
        if (l < wait) wait = l;
    }
    if (timing_kick) { timing_kick = 0; wait = 0; }
    return wait == UINT64_MAX ? -1 : (double)wait / 1e6;
}

static WlTiming **timing_slot(struct wl_resource *surface) {
    Surf *s = wl_resource_get_user_data(surface);
    return s ? &s->tm : NULL;
}

/* ---- input ---- */

static Surf *surface_at_r(Surf *s, float lx, float ly, float *ox, float *oy);
static Surf *surface_at(Surf *s, float lx, float ly, float *ox, float *oy) {
    if (!walk_enter()) return NULL;
    Surf *r = surface_at_r(s, lx, ly, ox, oy);
    walk_depth--;
    return r;
}
static Surf *surface_at_r(Surf *s, float lx, float ly, float *ox, float *oy) {
    for (int i = s->nkids - 1; i >= s->nbelow; i--) {      /* the ones over it, top first */
        Surf *k = s->kids[i];
        Surf *hit = surface_at(k, lx - k->sx, ly - k->sy, ox, oy);
        if (hit) return hit;
    }
    float rx = lx, ry = ly;                     /* the input region is in the surface's own pixels */
    if (xw_scaled(s->client)) { rx = (float)xws_to_xf(lx, xw_pct); ry = (float)xws_to_xf(ly, xw_pct); }
    if (s->content && lx >= 0 && ly >= 0 && lx < s->lw && ly < s->lh && (!s->has_input || wlrgn_has(&s->input, rx, ry))) {
        *ox = lx; *oy = ly;
        return s;
    }
    for (int i = s->nbelow - 1; i >= 0; i--) {             /* then the ones under it */
        Surf *k = s->kids[i];
        Surf *hit = surface_at(k, lx - k->sx, ly - k->sy, ox, oy);
        if (hit) return hit;
    }
    return NULL;
}

/* paint.c's question (paint_surface_takes) for the UI's hit test: a toplevel that set an input region takes the pointer
 * only inside it or one of its subsurfaces' (surface_at, the same test pointer delivery makes), so a click outside goes
 * to what lies under its box. Waydroid's multi-window mode draws every Android app as a display-sized transparent window
 * with only the task's rectangle as input; a GTK window's shadow outside its resize border is the same. Anything else
 * keeps its whole box, as before: no region, nothing drawn yet, an X11 window (X routes its own input), the fullscreen
 * one (presented above the UI, wl_paint), and a node that is not the window's own (a preview: origin() is its node's). */
static int node_surface_takes(const Node *n, float x, float y) {
    Surf *s = find(n->term);
    if (!s || s->xw || s == fs_surf || s->role != R_TOPLEVEL || !s->content || !s->has_input || s->node != n->id) return 1;
    float ox, oy, lx, ly;
    if (!origin(s, &ox, &oy)) return 1;
    return surface_at(s, x - ox, y - oy, &lx, &ly) != NULL;
}

static uint32_t enter_serial;           /* the serial of the last wl_pointer.enter (pointer-warp, wl_warp.c) */
static void pointer_enter(Surf *s, float lx, float ly) {
    if (pointer_focus == s) return;
    if (!s || !pointer_focus || s->client != pointer_focus->client) { cursor_surf = NULL; cursor_mode = 0; cursor_gen++; }
    struct wl_resource *p;
    if (pointer_focus) {
        FOR_CLIENT(&pointers, pointer_focus->client, p) {
            wl_pointer_send_leave(p, wl_display_next_serial(dpy), pointer_focus->res);
            if (wl_resource_get_version(p) >= 5) wl_pointer_send_frame(p);
        }
    }
    pointer_focus = s;
    if (s && wl__input(s->client, DROIDAGENT_MOVE)) {
        if (xw_scaled(s->client)) { lx = (float)xws_to_xf(lx, xw_pct); ly = (float)xws_to_xf(ly, xw_pct); }
        enter_serial = wl_display_next_serial(dpy);     /* one for all of the client's pointers */
        FOR_CLIENT(&pointers, s->client, p) {
            wl_pointer_send_enter(p, enter_serial, s->res, wl_fixed_from_double(lx), wl_fixed_from_double(ly));
            if (wl_resource_get_version(p) >= 5) wl_pointer_send_frame(p);
        }
    }
    constraint_update();
}

static void dismiss_popups(void) {
    for (int i = npopups - 1; i >= 0; i--) if (popups[i]->popup) xdg_popup_send_popup_done(popups[i]->popup);
}
/* The window a popup belongs to: the first of its parents that isn't a popup (a dialog's menu is the dialog's) */
static Surf *popup_owner(Surf *p) {
    while (p && p->role == R_POPUP) p = p->parent;
    return p;
}
/* The keyboard moved to keep: every menu goes but keep's own. A popup the window opened just before the keyboard
 * reached it (the focus comes back a few frames after a dialog or another app's window closes) stays open: Qt's
 * combo box list was closed at once on a real desktop (docs/TOOLKIT-AUDIT.md). */
static void dismiss_popups_but(Surf *keep) {
    for (int i = npopups - 1; i >= 0; i--)
        if (popups[i]->popup && (!keep || popup_owner(popups[i]) != keep)) xdg_popup_send_popup_done(popups[i]->popup);
}

/* The surface under the pointer, a button held or not: menus first, then fullscreen, then the window the UI's
 * hit test found. lx, ly: the point in that surface. */
static Surf *surface_under_ex(float x, float y, Node *hit, float *lx, float *ly, int skip_xicon) {
    Surf *target = NULL;
    for (int i = npopups - 1; i >= 0 && !target; i--) {
        float ox, oy;
        if (skip_xicon && popups[i]->xw && xwm_is_dnd_icon(popups[i]->xw)) continue;   /* an X app's drag icon */
        if (origin(popups[i], &ox, &oy)) target = surface_at(popups[i], x - ox, y - oy, lx, ly);
    }
    if (!target && on_fs_hit(x, y, hit)) {
        float ox, oy;
        if (origin(fs_surf, &ox, &oy)) target = surface_at(fs_surf, x - ox, y - oy, lx, ly);
    } else if (!target && hit && hit->type == NODE_SURFACE) {
        Surf *s = find(hit->term);
        float ox, oy;
        if (s && origin(s, &ox, &oy)) target = surface_at(s, x - ox, y - oy, lx, ly);
    }
    return target;
}
/* skip_xicon: an X app's drag icon (under the pointer while it drags) is not what it is over */
static Surf *surface_under(float x, float y, Node *hit, float *lx, float *ly) { return surface_under_ex(x, y, hit, lx, ly, 0); }

/* ---- drag and drop (wl_data_device.start_drag) ----
 * A Linux app starts a drag with the serial of the press it is in, on the window that got it. From then on
 * the pointer goes to no app until every button is up: the surface under it gets enter, motion and leave on its
 * data device, with a new wl_data_offer each time it enters (the source's types and, from version 3, its
 * actions). Releasing over a surface whose offer accepted a type (and agreed an action, from version 3) drops
 * there; anywhere else, or Escape, cancels. The icon (role "dnd icon") is drawn under the pointer above
 * everything. A second start_drag while one runs is cancelled.
 *
 * LordOS's Files is a source too (lord.wayland.dragFiles, wl_drag_files): while its drag is over a Linux
 * window the compositor offers the paths as text/uri-list and text/plain and writes them itself, from the event
 * loop and without blocking (send_bytes). And a target: an app's drag of files (text/uri-list) released over
 * LordOS itself is read by the compositor and handed to JS, where Files copies them into the folder under the
 * pointer (dnd_take_files). Only the UI's handling of that release may claim it (wl_drop_claim, DropGate);
 * one nobody claimed there is cancelled at once, and a claimed list has DNDG_READ_MS to arrive. The drags of
 * an isolated LordOS app or a sandboxed (Flatpak) app never hand files to LordOS: they may name files the app
 * itself can't reach (dnd_contained). Nor to a web app: lord-web opens a drop's local files itself and hands them to
 * the page, so a contained drag's offer to a lord-web client (wl_set_web_pid) leaves out its file lists
 * (dndg_file_mime; DOffer.nofiles) and the drop arrives there as text only. Isolated LordOS apps take no drop (a drop there needs a grant of its own,
 * docs/DESKTOP-PARITY.md).
 *
 * X11 apps (xwm.c, XDND): a drag over an Xwayland window goes to xwm, which is its XDND source (dnd_x_enter,
 * xdt: the drag's data is written for the X window through wlx_dnd_send). An X app's drag stays its own pointer
 * grab: the pointer keeps going to its window while a button is down; outside the X windows xwm's proxy takes
 * its XDND (xdrag_pointer) and it runs here as a drag with no Source (drag.xsrc: its types in xsrc_mimes, what a
 * Wayland window receives read by xwm). Its files reach LordOS only when xwm says its owner may hand them
 * (wlx_xdrag_trust: no sandboxed X client on the display); released over LordOS it is claimed like any other
 * (xdrag_release). */

#define DND_COPY WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY
#define DND_MOVE WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE
#define DND_ASK WL_DATA_DEVICE_MANAGER_DND_ACTION_ASK
#define DND_RECEIVES 16                 /* receive requests one offer may make */

/* src: the client source while this is its offer (Source.offer), else NULL; lord: the generation of LordOS's
 * paths it offers (0: none) */
struct DOffer {
    struct wl_resource *res;
    Source *src;
    unsigned lord, x;                   /* x: the X app's drag it offers (xsrc_gen), 0 none */
    uint32_t dest, pref, action;        /* the target's set_actions, and the action agreed */
    int accepted, dropped, finished, receives;
    int nofiles;                        /* a contained drag offered to lord-web: no file list (dndg_file_mime) */
};

static struct {
    int on;                             /* a drag is running */
    struct wl_client *client;           /* who started it (NULL: LordOS's Files) */
    Source *src;                        /* its source (NULL: LordOS's paths, or a drag inside one client) */
    int lord;
    Surf *icon, *focus;                 /* the icon, and the surface under the pointer that got enter */
    struct wl_resource *dev;            /* the data device that got enter */
    DOffer *offer;                      /* the offer made for focus */
    int over_lord;                      /* over LordOS itself, told to the source as a copy of its files */
    int contained;                      /* started by an isolated or sandboxed app: no files for LordOS */
    int xtarget;                        /* focus is an X window: the drag goes to it through XDND (xwm.c) */
    int xsrc;                           /* an X app's drag (xwm.c): no Source, its types in xsrc_mimes */
    uint32_t xacts;                     /* the actions that X app's drag allows */
    int xmoved;                         /* the pointer moved since it began: focus is where it is */
    int button;                         /* the button whose press started it: its release drops (seatbtn.h) */
    Surf *android;                      /* over an Android app's window: lord-server takes the drop itself (droid_drop) */
} drag;
/* An X app's drag: its MIME types (named by xwm), and which drag they belong to */
static char xsrc_mimes[MAX_MIMES][256];
static int nxsrc;
static unsigned xsrc_gen;
/* The Wayland drag over (or dropped on) an X window, whose data xwm asks for (wlx_dnd_send): its Source, or
 * LordOS's paths (their generation); the X window's last status. */
static struct { int on, dropped, accept; Source *src; unsigned lord; uint32_t action; } xdt;
static SeatBtn seat = { 0, -1 };        /* buttons down, wherever they were pressed (seatbtn.h: a drag ends at its button's release) */
static int shift_down;                  /* Shift held: a Files drag into a Linux app may move (it copies otherwise) */
/* the press a start_drag may name: its serials (one per wl_pointer of that client) and the surface it went to */
static uint32_t press_serials[4];
static int npress;
static Surf *press_surf;
/* LordOS's paths (wl_drag_files): kept after the drop for the offer reading them */
static char *lord_uris, *lord_text;
static size_t lord_uris_len, lord_text_len;
static unsigned lord_gen;
static const char *const lord_mimes[] = { "text/uri-list", "text/plain;charset=utf-8", "text/plain", "UTF8_STRING" };
#define NLORD_MIMES (sizeof lord_mimes / sizeof *lord_mimes)

static const char *app_of_client(struct wl_client *cl);

/* An app's files dropped on LordOS (dnd_take_files): claimed at the release, read from its source, then its
 * local paths for JS. */
static struct {
    Source *src;                        /* the source dropped (then being read), while it lives */
    DropGate gate;                      /* who may claim it: only the release that dropped it (wl_drop_claim) */
    int fd;
    struct wl_event_source *ev, *timer; /* the list's pipe, and how long it may take (DNDG_READ_MS) */
    char *buf, *paths;                  /* what the app wrote; the paths, each ended by its NUL */
    size_t len, cap;
    int npaths;
    int x;                              /* the source is an X app's drag (xwm reads it) */
    int want, kind;                     /* what the taker takes (DNDG_*), and the kind asked for (dndg_pick) */
    char mime[256];                     /* the type asked for */
    char *text, *data;                  /* once read: the text (DNDG_TEXT), or one file's bytes (DNDG_DATA) */
    size_t text_len, data_len;
    char name[DNDG_NAME_MAX + 1];       /* that file's name (dndg_data_name) */
    int done;                           /* what was read: DNDG_FILES, DNDG_TEXT or DNDG_DATA (0 nothing) */
    char droid[DSH_PKG_MAX + 1];        /* dropped on that Android app's window: its files go to droidshare, not to JS */
} in_drop = { .fd = -1 };

/* the types of the drag that may give LordOS something: its Source's, or the X app's (xsrc_mimes) */
static int drag_mimes(const Source *src, int x, const char **m) {
    int n = 0;
    if (src) for (int i = 0; i < src->nmimes && n < MAX_MIMES; i++) m[n++] = src->mimes[i];
    else if (x) for (int i = 0; i < nxsrc && n < MAX_MIMES; i++) m[n++] = xsrc_mimes[i];
    return n;
}

/* The drag icon, if one is shown, and where (under the pointer, moved by its attach and offset). */
static Surf *dnd_icon_at(float *x, float *y) {
    if (!drag.icon || !drag.icon->content) return NULL;
    *x = last_x + (float)drag.icon->dnd_x;
    *y = last_y + (float)drag.icon->dnd_y;
    return drag.icon;
}
static void dnd_icon_damage(void) {
    float x, y;
    Surf *icon = dnd_icon_at(&x, &y);
    if (!icon) return;
    if (gpu_active()) { new_on(box_keys(x, y, x + icon->lw, y + icon->lh)); return; }   /* above the UI, like the menus */
    damage_add((Box){ x - 2, y - 2, x + icon->lw + 2, y + icon->lh + 2 });
    ui.dirty = 1;
}

static int dnd_offers(const DOffer *o, const char *mime) {
    if (!mime || (o->nofiles && dndg_file_mime(mime))) return 0;
    if (o->x) {
        for (int i = 0; o->x == xsrc_gen && i < nxsrc; i++) if (!strcmp(xsrc_mimes[i], mime)) return 1;
        return 0;
    }
    if (o->src) {
        for (int i = 0; i < o->src->nmimes; i++) if (!strcmp(o->src->mimes[i], mime)) return 1;
        return 0;
    }
    if (o->lord && o->lord == lord_gen) for (size_t i = 0; i < NLORD_MIMES; i++) if (!strcmp(lord_mimes[i], mime)) return 1;
    return 0;
}

/* The action both sides take: the target's preferred one, else copy, move, ask in that order. A source without
 * set_actions (before version 3) copies. Files' own drag into a Linux app only copies: dropped on a file manager,
 * a move would take the file out of its folder without the person asking; with Shift held it may move. */
static uint32_t dnd_source_actions(void) {
    if (drag.xsrc) return drag.xacts;
    if (drag.lord) return shift_down ? DND_COPY | DND_MOVE : DND_COPY;
    return drag.src && drag.src->actions_set ? drag.src->actions : DND_COPY;
}
static void dnd_choose(DOffer *o) {
    uint32_t both = dnd_source_actions() & o->dest, want = drag.lord ? (shift_down ? DND_MOVE : DND_COPY) : 0, a = 0;
    if (o->pref & both) a = o->pref;
    else if (want & both) a = want;
    else if (both & DND_COPY) a = DND_COPY;
    else if (both & DND_MOVE) a = DND_MOVE;
    else if (both & DND_ASK) a = DND_ASK;
    if (a == o->action) return;
    o->action = a;
    if (o->x) xwm_xdrag_status(o->accepted, a);
    if (wl_resource_get_version(o->res) >= 3) wl_data_offer_send_action(o->res, a);
    if (o->src && wl_resource_get_version(o->src->res) >= 3) wl_data_source_send_action(o->src->res, a);
}

static void dnd_accept(struct wl_client *c, struct wl_resource *r, uint32_t serial, const char *mime) {
    (void)c; (void)serial;
    DOffer *o = wl_resource_get_user_data(r);
    if (!o || o != drag.offer || o->dropped) return;
    o->accepted = dnd_offers(o, mime);
    if (o->src) wl_data_source_send_target(o->src->res, o->accepted ? mime : NULL);
    if (o->x) xwm_xdrag_status(o->accepted, o->action);
}
static void dnd_receive(struct wl_client *c, struct wl_resource *r, const char *mime, int32_t fd) {
    DOffer *o = wl_resource_get_user_data(r);
    /* only the offer under the pointer, or the dropped one until it finishes, and only for a type it offered */
    if (!o || (o != drag.offer && !o->dropped) || o->finished || !dnd_offers(o, mime) || ++o->receives > DND_RECEIVES) { close(fd); return; }
    if (o->src) { wl_data_source_send_send(o->src->res, mime, fd); close(fd); return; }
    if (o->x) { xwm_xdrag_receive(mime, fd); return; }     /* read from the X app (xwm.c) */
    if (!strcmp(mime, "text/uri-list")) send_bytes_to(c, fd, lord_uris, lord_uris_len);
    else send_bytes_to(c, fd, lord_text, lord_text_len);
}
static void dnd_finish(struct wl_client *c, struct wl_resource *r) {
    (void)c;
    DOffer *o = wl_resource_get_user_data(r);
    if (!o || o->finished) return;
    if (!o->dropped || !o->accepted || !o->action || o->action == DND_ASK) {
        wl_resource_post_error(r, WL_DATA_OFFER_ERROR_INVALID_FINISH, "finish without a drop, a type or an action");
        return;
    }
    o->finished = 1;
    if (o->x) {
        if (o->x == xsrc_gen) xwm_xdrag_finished(1, o->action);
        o->x = 0;
    }
    if (o->src) {
        if (wl_resource_get_version(o->src->res) >= 3) wl_data_source_send_dnd_finished(o->src->res);
        o->src->offer = NULL;
        o->src = NULL;
    }
}
static void dnd_set_actions(struct wl_client *c, struct wl_resource *r, uint32_t actions, uint32_t pref) {
    (void)c;
    if (actions & ~(uint32_t)DND_ALL) { wl_resource_post_error(r, WL_DATA_OFFER_ERROR_INVALID_ACTION_MASK, "invalid dnd actions 0x%x", actions); return; }
    if (pref && (!(pref & actions) || (pref & (pref - 1)))) { wl_resource_post_error(r, WL_DATA_OFFER_ERROR_INVALID_ACTION, "invalid preferred action 0x%x", pref); return; }
    DOffer *o = wl_resource_get_user_data(r);
    /* after the drop only an "ask" is settled this way */
    if (!o || o->finished || (o != drag.offer && !(o->dropped && o->action == DND_ASK))) return;
    o->dest = actions;
    o->pref = pref;
    dnd_choose(o);
}
static void dnd_offer_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static const struct wl_data_offer_interface dnd_offer_impl = {
    .accept = dnd_accept, .receive = dnd_receive, .destroy = dnd_offer_destroy, .finish = dnd_finish, .set_actions = dnd_set_actions,
};
static void dnd_offer_gone(struct wl_resource *r) {
    DOffer *o = wl_resource_get_user_data(r);
    if (!o) return;
    if (drag.offer == o) drag.offer = NULL;
    /* an X app's drop never finished: before version 3 it is done, a newer offer gave up */
    if (o->x && o->x == xsrc_gen && o->dropped && !o->finished) xwm_xdrag_finished(wl_resource_get_version(r) < 3, DND_COPY);
    if (o->src) {
        /* dropped and never finished: an offer before version 3 can't finish (it is done), a newer one gave up */
        if (o->dropped && !o->finished && wl_resource_get_version(o->src->res) >= 3) {
            if (wl_resource_get_version(r) < 3) wl_data_source_send_dnd_finished(o->src->res);
            else wl_data_source_send_cancelled(o->src->res);
        }
        if (o->src->offer == o) o->src->offer = NULL;
    }
    free(o);
}

/* The surface under the pointer leaves the drag: leave, and its offer stops reading the source (unless it was
 * dropped there: then it reads until it finishes). */
static void dnd_leave(void) {
    if (drag.over_lord && drag.src) wl_data_source_send_target(drag.src->res, NULL);
    if (drag.over_lord && drag.xsrc) xwm_xdrag_status(0, 0);
    drag.over_lord = 0;
    if (drag.xtarget) {                 /* an X window: XdndLeave, unless it was dropped there */
        drag.xtarget = 0;
        if (!xdt.dropped) {
            xwm_dnd_leave();
            memset(&xdt, 0, sizeof xdt);
            if (drag.src) wl_data_source_send_target(drag.src->res, NULL);
        }
    }
    if (drag.dev) wl_data_device_send_leave(drag.dev);
    DOffer *o = drag.offer;
    if (o && !o->dropped) {
        if (o->src && o->src->offer == o) o->src->offer = NULL;
        o->src = NULL;
        o->lord = 0;
        if (o->x && drag.xsrc) xwm_xdrag_status(0, 0);
        o->x = 0;
        if (drag.src) wl_data_source_send_target(drag.src->res, NULL);
    }
    drag.focus = NULL;
    drag.dev = NULL;
    drag.offer = NULL;
}

/* The newest data device of a client (where the drag's events go). */
static struct wl_resource *dnd_device(struct wl_client *c) {
    struct wl_resource *d;
    FOR_CLIENT(&data_devices, c, d) return d;
    return NULL;
}

/* lord-server's lord-web processes (webmgr_owner, set by js_webapps.c): the clients that open a drop's files for a page */
static int (*web_pid)(int pid);
void wl_set_web_pid(int (*fn)(int pid)) { web_pid = fn; }
static int dnd_relays_files(struct wl_client *c) {
    pid_t pid = c ? client_pid(c) : 0;
    return web_pid && pid > 0 && web_pid((int)pid);
}

/* Who may take the drag: a Wayland app's surface; a drag without a source stays inside the client that started it. */
static int droid_client(struct wl_client *c);
static int dnd_takes(Surf *t) {
    if (!t || t->client == xwl_client || app_of_client(t->client)) return 0;
    if (droid_client(t->client)) return 0;     /* Android never gets a data offer: no host path or fd reaches it (S1) */
    return drag.src || drag.lord || drag.xsrc || t->client == drag.client;
}
/* An X window under a drag of Files or of a Wayland app: XDND (xwm.c). An X app's own drag icon never is. */
static int dnd_x_target(Surf *t) {
    return t && t->client == xwl_client && t->xw && !xwm_is_dnd_icon(t->xw) && (drag.src || drag.lord) && !drag.xsrc;
}
/* The action an X window is asked for: as into a Wayland app (Files copies, with Shift it moves), else the
 * source's copy, move or ask in that order. */
static uint32_t dnd_x_want(void) {
    if (drag.lord) return shift_down ? DND_MOVE : DND_COPY;
    uint32_t a = dnd_source_actions();
    return a & DND_COPY ? DND_COPY : a & DND_MOVE ? DND_MOVE : a & DND_ASK ? DND_ASK : DND_COPY;
}
static void dnd_x_enter(Surf *t) {
    const char *m[MAX_MIMES];
    int n = 0;
    if (drag.src) for (int i = 0; i < drag.src->nmimes; i++) m[n++] = drag.src->mimes[i];
    else for (size_t i = 0; i < NLORD_MIMES; i++) m[n++] = lord_mimes[i];
    xwm_dnd_enter(t->xw, m, n, (int)lroundf(last_x), (int)lroundf(last_y), dnd_x_want());   /* may end an older drop */
    memset(&xdt, 0, sizeof xdt);
    xdt.on = 1;
    xdt.src = drag.src;
    xdt.lord = drag.lord ? lord_gen : 0;
    drag.xtarget = 1;
}

/* An app's drag that may copy what it carries: LordOS itself may take it (dnd_take_files): files (Files, the desktop,
 * an app's onFilesDrop), a link or text (an app's onTextDrop: Terminal), one file's bytes (Files: a browser's image).
 * The type told to the source: the one a taker of everything would read (dndg_pick). */
static const char *dnd_lord_type(void) {
    const char *m[MAX_MIMES], *t = NULL;
    if (drag.xsrc) {                    /* an X app's: only once xwm said its files may reach LordOS */
        if (drag.contained) return NULL;
    } else {
        if (!drag.src || drag.contained || !(dnd_source_actions() & DND_COPY)) return NULL;
        if (tldrag_following()) return NULL;   /* a tab torn off is a window, not something for LordOS (tldrag.c) */
    }
    int n = drag_mimes(drag.src, drag.xsrc, m);
    return dndg_pick(m, n, DNDG_FILES | DNDG_DATA | DNDG_TEXT, &t) ? t : NULL;
}
static void dnd_over_lord(void) {
    const char *t;
    if (drag.over_lord || !(t = dnd_lord_type())) return;
    drag.over_lord = 1;
    if (drag.xsrc) { xwm_xdrag_status(1, DND_COPY); return; }
    wl_data_source_send_target(drag.src->res, t);
    if (wl_resource_get_version(drag.src->res) >= 3) wl_data_source_send_action(drag.src->res, DND_COPY);
}

static void droid_hover(Surf *t);
static void dnd_focus(Surf *t, float lx, float ly) {
    /* over an Android app's window a drag of files from Files or a Linux app is lord-server's (droid_drop) */
    if (t && (drag.lord || drag.src) && !drag.xsrc && droid_client(t->client)) {
        if (drag.focus || drag.over_lord) dnd_leave();
        droid_hover(t);
        return;
    }
    if (drag.android) droid_hover(NULL);
    if (t != drag.focus && t && !dnd_takes(t) && !dnd_x_target(t)) t = NULL;
    if (t == drag.focus) {
        if (t && drag.xtarget) xwm_dnd_motion((int)lroundf(last_x), (int)lroundf(last_y), dnd_x_want());
        else if (t && drag.dev && wl__input(t->client, DROIDAGENT_PASS)) wl_data_device_send_motion(drag.dev, now_ms(), wl_fixed_from_double(lx), wl_fixed_from_double(ly));
        if (!t) dnd_over_lord();
        return;
    }
    dnd_leave();
    if (!t) { dnd_over_lord(); return; }
    drag.focus = t;
    if (dnd_x_target(t)) { dnd_x_enter(t); return; }
    if (!(drag.dev = dnd_device(t->client)) || !wl__input(t->client, DROIDAGENT_PASS)) return;
    struct wl_resource *ores = NULL;
    if (drag.src || drag.lord || drag.xsrc) {
        DOffer *o = calloc(1, sizeof *o);
        ores = o ? wl_resource_create(t->client, &wl_data_offer_interface, wl_resource_get_version(drag.dev), 0) : NULL;
        if (!ores) { free(o); wl_client_post_no_memory(t->client); drag.dev = NULL; return; }
        o->res = ores;
        o->nofiles = drag.contained && dnd_relays_files(t->client);
        if (wl_resource_get_version(ores) < 3) o->dest = o->pref = DND_COPY;   /* before version 3 a drop copies */
        wl_resource_set_implementation(ores, &dnd_offer_impl, o, dnd_offer_gone);
        wl_data_device_send_data_offer(drag.dev, ores);
        if (drag.src) {
            o->src = drag.src;
            drag.src->offer = o;
            for (int i = 0; i < drag.src->nmimes; i++) if (dnd_offers(o, drag.src->mimes[i])) wl_data_offer_send_offer(ores, drag.src->mimes[i]);
        } else if (drag.xsrc) {
            o->x = xsrc_gen;
            for (int i = 0; i < nxsrc; i++) if (dnd_offers(o, xsrc_mimes[i])) wl_data_offer_send_offer(ores, xsrc_mimes[i]);
        } else {
            o->lord = lord_gen;
            for (size_t i = 0; i < NLORD_MIMES; i++) wl_data_offer_send_offer(ores, lord_mimes[i]);
        }
        if (wl_resource_get_version(ores) >= 3) wl_data_offer_send_source_actions(ores, dnd_source_actions());
        drag.offer = o;
    }
    wl_data_device_send_enter(drag.dev, wl_display_next_serial(dpy), t->res, wl_fixed_from_double(lx), wl_fixed_from_double(ly), ores);
    if (drag.offer) dnd_choose(drag.offer);     /* before version 3 the target copies; a newer one says so itself */
}

static void dnd_end(void) {
    dnd_icon_damage();
    tldrag_ended();
    memset(&drag, 0, sizeof drag);
}
static void dnd_cancel(void) {
    if (!drag.on) return;
    dnd_leave();
    if (drag.src) wl_data_source_send_cancelled(drag.src->res);
    dnd_end();
}

/* The app's drop on LordOS: a taker claims it while the UI handles that release (wl_drop_claim, saying what it takes);
 * only then is the type picked for it asked for and read (at most URIL_DRAG_MAX_BYTES of a file list, DNDG_TEXT_MAX of
 * text, DNDG_DATA_MAX of one file's bytes, from the event loop, within DNDG_READ_MS), and what it gave goes to JS
 * ("filesdrop" on window 0, { kind }). A drop not claimed at its release, or that takes too long or gives nothing
 * (a file list without one local path, for a taker of files only), is cancelled to its source. */
static void droid_share(const char *pkg, const char *paths, int n, int why);
static void in_drop_close(void) {
    if (in_drop.ev) wl_event_source_remove(in_drop.ev);
    if (in_drop.timer) wl_event_source_remove(in_drop.timer);
    if (in_drop.fd >= 0) close(in_drop.fd);
    free(in_drop.buf);
    in_drop.ev = in_drop.timer = NULL;
    in_drop.fd = -1;
    in_drop.buf = NULL;
    in_drop.len = in_drop.cap = 0;
}
/* what an earlier drop gave and JS didn't take */
static void in_drop_forget(void) {
    free(in_drop.paths);
    free(in_drop.text);
    free(in_drop.data);
    in_drop.paths = in_drop.text = in_drop.data = NULL;
    in_drop.npaths = 0;
    in_drop.text_len = in_drop.data_len = 0;
    in_drop.name[0] = 0;
    in_drop.done = 0;
}
/* the drop ends without files: its source (if it lives) is told cancelled */
static void in_drop_cancel(void) {
    in_drop.droid[0] = 0;
    if (in_drop.src) wl_data_source_send_cancelled(in_drop.src->res);
    in_drop.src = NULL;
    if (in_drop.x) { in_drop.x = 0; xwm_xdrag_finished(0, 0); }
    in_drop_close();
    dndg_reset(&in_drop.gate);
}
/* An isolated LordOS app or a sandboxed client: its drags may name files it can't reach, so they never hand
 * files to LordOS. Nothing known of the client counts as contained. */
static int dnd_contained(struct wl_client *c) {
    return !c || app_of_client(c) || client_sandboxed(c);
}
static int in_drop_ready(int fd, uint32_t mask, void *data) {
    (void)mask; (void)data;
    int full = 0;
    size_t max = in_drop.kind == DNDG_DATA ? DNDG_DATA_MAX : in_drop.kind == DNDG_TEXT ? DNDG_TEXT_MAX : URIL_DRAG_MAX_BYTES;
    for (;;) {
        if (in_drop.len == in_drop.cap) {
            if (in_drop.cap >= max) {       /* more than that is refused whole: a list's last line may be cut short */
                char probe;
                ssize_t more = read(fd, &probe, 1);
                if (more < 0 && (errno == EAGAIN || errno == EINTR)) return 0;
                if (more > 0) full = 1;
                break;
            }
            size_t cap = in_drop.cap ? in_drop.cap * 2 : 8192;
            if (cap > max) cap = max;
            char *nb = realloc(in_drop.buf, cap);
            if (!nb) { full = 1; break; }
            in_drop.buf = nb;
            in_drop.cap = cap;
        }
        ssize_t n = read(fd, in_drop.buf + in_drop.len, in_drop.cap - in_drop.len);
        if (n > 0) { in_drop.len += (size_t)n; continue; }
        if (n < 0 && (errno == EAGAIN || errno == EINTR)) return 0;
        break;                              /* end (or error): done */
    }
    in_drop_forget();
    int ok = 0;
    if (in_drop.gate.claimed && in_drop.len && !full) {
        if (in_drop.kind == DNDG_FILES) {
            /* the same reader as a file list on the clipboard (urilist.c): only this machine's files, good paths */
            size_t plen = 0;
            int cut = 0, count = 0;
            in_drop.paths = uril_parse(in_drop.buf, in_drop.len, 0, &cut, &plen, &count);
            in_drop.npaths = in_drop.paths && count <= URIL_MAX_PATHS ? count : 0;
            if (in_drop.npaths > 0) ok = DNDG_FILES;
            else if (in_drop.want & DNDG_TEXT) {    /* links, not files: as text, for a taker of text */
                in_drop.text = dndg_text("text/uri-list", in_drop.buf, in_drop.len, &in_drop.text_len);
                if (in_drop.text) ok = DNDG_TEXT;
            }
        } else if (in_drop.kind == DNDG_TEXT) {
            in_drop.text = dndg_text(in_drop.mime, in_drop.buf, in_drop.len, &in_drop.text_len);
            if (in_drop.text) ok = DNDG_TEXT;
        } else if (in_drop.kind == DNDG_DATA && !dndg_data_name(in_drop.mime, in_drop.name, sizeof in_drop.name)) {
            in_drop.data = in_drop.buf;     /* the bytes as they are: Files writes them under that name */
            in_drop.data_len = in_drop.len;
            in_drop.buf = NULL;
            ok = DNDG_DATA;
        }
    }
    if (getenv("LORD_WL_DEBUG")) fprintf(stderr, "wayland: drop read: %zu bytes of %s, %s%s\n", in_drop.len, in_drop.mime,
                                         ok == DNDG_FILES ? "files" : ok == DNDG_TEXT ? "text" : ok == DNDG_DATA ? "a file's data" : "nothing",
                                         full ? " (too long)" : "");
    if (in_drop.src && ok && wl_resource_get_version(in_drop.src->res) >= 3) wl_data_source_send_dnd_finished(in_drop.src->res);
    else if (in_drop.src && !ok) wl_data_source_send_cancelled(in_drop.src->res);
    in_drop.src = NULL;
    if (in_drop.x) { in_drop.x = 0; xwm_xdrag_finished(ok != 0, DND_COPY); }
    in_drop_close();
    dndg_reset(&in_drop.gate);
    if (in_drop.droid[0]) {             /* dropped on an Android app's window: copied and shared by lord-server */
        char pkg[DSH_PKG_MAX + 1];
        snprintf(pkg, sizeof pkg, "%s", in_drop.droid);
        in_drop.droid[0] = 0;
        droid_share(pkg, ok == DNDG_FILES ? in_drop.paths : NULL, ok == DNDG_FILES ? in_drop.npaths : 0, DSH_OK);
        in_drop_forget();
        return 0;
    }
    if (ok) {
        in_drop.done = ok;
        emit_id(0, "filesdrop", ok == DNDG_FILES ? "{\"kind\":\"files\"}" : ok == DNDG_TEXT ? "{\"kind\":\"text\"}" : "{\"kind\":\"data\"}");
    } else in_drop_forget();
    return 0;
}
static int in_drop_timeout(void *data) {
    (void)data;
    in_drop_cancel();                       /* the list never ended: nothing is copied */
    return 0;
}
/* The release dropped files on LordOS: claimable while the UI handles it (wl_drop_release_done right after). */
static void dnd_take_files(void) {
    Source *src = drag.src;
    in_drop_cancel();                       /* one still pending or being read gives way */
    if (drag.contained || dnd_contained(wl_resource_get_client(src->res))) { wl_data_source_send_cancelled(src->res); return; }
    in_drop.src = src;
    dndg_drop(&in_drop.gate);
}
int wl_drop_claim(int want) {
    Source *src = in_drop.src;
    const char *m[MAX_MIMES], *mime = NULL;
    int n = drag_mimes(src, in_drop.x, m);
    int kind = (src || in_drop.x) ? dndg_pick(m, n, want & (DNDG_FILES | DNDG_TEXT | DNDG_DATA), &mime) : 0;
    if (getenv("LORD_WL_DEBUG")) fprintf(stderr, "wayland: drop claimed (takes %d): %s, kind %d%s\n", want, src ? "a Wayland app's" : in_drop.x ? "an X app's" : "none",
                                         kind, in_drop.gate.pending && in_drop.gate.claimable ? "" : " (not claimable)");
    /* nothing this taker takes: the drop stays claimable for another one at the same release */
    if (!kind || (src && dnd_contained(wl_resource_get_client(src->res))) || !dndg_claim(&in_drop.gate)) return 0;
    in_drop.want = want;
    in_drop.kind = kind;
    snprintf(in_drop.mime, sizeof in_drop.mime, "%s", mime);
    int p[2];
    if (pipe2(p, O_CLOEXEC | O_NONBLOCK)) { in_drop_cancel(); return 0; }
    in_drop.fd = p[0];
    in_drop.ev = wl_event_loop_add_fd(loop, p[0], WL_EVENT_READABLE, in_drop_ready, NULL);
    in_drop.timer = wl_event_loop_add_timer(loop, in_drop_timeout, NULL);
    if (!in_drop.ev || !in_drop.timer || wl_event_source_timer_update(in_drop.timer, DNDG_READ_MS) < 0) {
        close(p[1]);
        in_drop_cancel();
        return 0;
    }
    if (in_drop.x) { xwm_xdrag_receive(in_drop.mime, p[1]); return kind; }   /* read from the X app */
    wl_data_source_send_send(src->res, in_drop.mime, p[1]);
    close(p[1]);
    if (wl_resource_get_version(src->res) >= 3) wl_data_source_send_dnd_drop_performed(src->res);
    return kind;
}
void wl_drop_release_done(void) {
    if (dpy && dndg_release_done(&in_drop.gate)) in_drop_cancel();    /* nobody took it at its release */
}
const char *wl_drop_paths(int *n) {
    *n = in_drop.done == DNDG_FILES && in_drop.paths ? in_drop.npaths : 0;
    return *n ? in_drop.paths : NULL;
}
const char *wl_drop_text(size_t *len) {
    *len = in_drop.done == DNDG_TEXT && in_drop.text ? in_drop.text_len : 0;
    return *len ? in_drop.text : NULL;
}
char *wl_drop_take_data(size_t *len, char *name, size_t n) {
    *len = 0;
    if (in_drop.done != DNDG_DATA || !in_drop.data) return NULL;
    char *d = in_drop.data;
    *len = in_drop.data_len;
    snprintf(name, n, "%s", in_drop.name);
    in_drop.data = NULL;
    in_drop.data_len = 0;
    return d;
}
void wl_drop_clear(void) { in_drop_forget(); }

/* ---- files dropped on an Android app's window (S1; droid/droidshare.h) ----
 * Android's windows are the clients that came in through the security context whose engine is "lordos.android"
 * (lord-droid's own socket for Android, X9), never an app id alone; the package is the one in that window's app id
 * ("waydroid.<package>"). No data offer ever reaches Android (dnd_takes): lord-server takes the drop itself, only at a
 * release of the person's own pointer (wl_pointer_person; never the remote desktop, Hands or a test hook) and never
 * while an AI agent's input is the last input; a drag of an isolated, sandboxed or X app is refused. The files are
 * copied by droidshare on a worker; JS hears 'androidshare' on window 0 ({ req, pkg } or { why, pkg }). */
static int ptr_person;                  /* the pointer input being handled comes from this computer's own devices */
void wl_pointer_person(int on) { ptr_person = !!on; }
static int droid_client(struct wl_client *c) {
    const SecMeta *sm = c ? secctx_of(c) : NULL;
    return sm && dsh_engine_android(sm->engine);
}
/* the package of an Android window (its toplevel's app id), 0; -1 none (the whole Android UI's window included) */
static int droid_pkg(Surf *t, char *pkg, size_t n) {
    Surf *top = t ? toplevel_of(t) : NULL;
    if (!top) top = t;
    return top && droid_client(top->client) ? dsh_app_pkg(top->app_id, pkg, n) : -1;
}
/* Hook N2 (approved 2026-12-08): Android's composer doesn't resize an app's task when its window gets a configure, so
 * when the theme's frame gives an Android app's window a new size (a resize by the person, a maximize), the app's
 * freeform task is resized too: `lord-droid-wm resize <pkg> <w> <h>` (droidshare_verb: the package must be an installed
 * app, the sizes 64..16384), once the size has stayed the same for DROID_RS_MS. The size is the window's in Android's
 * pixels (its buffer's scale over the logical size). */
#define DROID_RS_MS 400
#define DROID_RS_GAP_MS 2000                           /* at most one resize every 2 s (an Android can make each one slow) */
static struct { char pkg[DSH_PKG_MAX + 1]; int w, h; double due, last; } droid_rs;
static double droid_mono_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
/* (QA Round 10 CI-1: the first clicks on an Android window that had just opened after a cold start did nothing for 2 to
 * 10 s while keys worked) An Android window's first press, said once in compositor.log: sent to Android's composer (what
 * happens to it then is Android's) or held back by a modal dialog, with the time since the window first showed. No line
 * after a click on the window: the press never reached it (outside the input region the composer set, say). */
/* a press, a wheel step or a key goes to Android's windows: whose it is (droid/droidagent.h). A paste LordOS types and a
 * touch count too; the pointer's motion doesn't */
int wl__input(struct wl_client *c, int what) {
    if (!c || !droid_client(c)) return 1;
    if (!droidagent_gate(what)) return 0;
    /* Android's dispatcher gives an agent's only to a window of the app it is for, at the moment it is delivered */
    if (what != DROIDAGENT_STATE && what != DROIDAGENT_PASS) droidlayers_guard(c, hands_injecting(), hands_droid_passed() ? hands_droid_passed_pkg() : NULL);
    return 1;
}
static void droid_note_press(Surf *t, const char *how) {
    while (t && t->role == R_SUB) t = t->parent;
    if (!t || t->role != R_TOPLEVEL || t->droid_pressed || !t->droid_map_ms) return;
    char pkg[DSH_PKG_MAX + 1];
    if (droid_pkg(t, pkg, sizeof pkg)) return;
    t->droid_pressed = 1;
    fprintf(stderr, "wayland: android %s: first press %s, %.0f ms after its window showed\n", pkg, how, droid_mono_ms() - t->droid_map_ms);
}
/* Android's Settings → "Connected devices" (droidlink.h). The clicks are the ones lord-server sent to that window itself. */
static DroidLink droid_link;
static Surf *droid_settings(Surf *s) {
    char pkg[DSH_PKG_MAX + 1];
    Surf *top = s ? toplevel_of(s) : NULL;
    return top && top->role == R_TOPLEVEL && top->mapped && !droid_pkg(top, pkg, sizeof pkg) && !strcmp(pkg, DLNK_PKG) ? top : NULL;
}
static void droid_link_click(Surf *target, uint32_t serial) {
    Surf *top = hands_injecting() ? NULL : droid_settings(target);
    if (top) dlnk_click(&droid_link, serial, top->id, droid_mono_ms());
}
static void droid_link_ask(const ActReq *q, Surf *asker) {
    Surf *top = droid_settings(asker);
    DlnkAsk a = { .settings = top != NULL, .focused = top && key_focus == top, .agent = hands_injecting(),
        .has_serial = q->has_serial, .serial = q->serial, .surf = top ? top->id : q->surf };
    int r = dlnk_ask(&droid_link, &a, droid_mono_ms());
    if (r != DLNK_E_PROBE) fprintf(stderr, "wayland: android: Bluetooth settings: %s\n", dlnk_word(r));
    if (r == DLNK_OPEN) emit_id(0, "androidbt", "{}");
}
/* a finger let go of an app's surface (wl_input.c) */
int wl__surf_id(struct wl_resource *surface) {
    Surf *s = surface ? wl_resource_get_user_data(surface) : NULL;
    return s ? s->id : 0;
}
void wl__touch_click(int surf, uint32_t serial) {
    if (surf > 0) droid_link_click(find(surf), serial);
}
static void droid_resize_note(Surf *s) {
    char pkg[DSH_PKG_MAX + 1];
    if (!s || s->role != R_TOPLEVEL || !s->mapped || droid_pkg(s, pkg, sizeof pkg)) return;
    double k = s->lw > 0 && s->w > 0 ? (double)s->w / s->lw : 1.0;
    if (k < 0.5 || k > 4) k = 1.0;
    int w = (int)lround(s->conf_w * k), h = (int)lround(s->conf_h * k);
    if (w < DSH_DIM_MIN || h < DSH_DIM_MIN || w > DSH_DIM_MAX || h > DSH_DIM_MAX) return;
    /* the same resize asked again while it waits (the window repainted): its time stays, or an app that draws all the
     * time would push it away for ever */
    if (droid_rs.due > 0 && droid_rs.w == w && droid_rs.h == h && !strcmp(droid_rs.pkg, pkg)) return;
    /* one pending resize at a time: a newer one (of any app) replaces it, never sends it early */
    snprintf(droid_rs.pkg, sizeof droid_rs.pkg, "%s", pkg);
    droid_rs.w = w;
    droid_rs.h = h;
    droid_rs.due = droid_mono_ms() + DROID_RS_MS;
}
static double droid_stop_tick(double now);
static double droid_resize_due(double now);
/* hook N2's resize and the app stops (droid_stop_tick): the sooner of their waits */
double wl_droid_resize_tick(double now) {
    double a = droid_resize_due(now), b = droid_stop_tick(now);
    return a < 0 ? b : b < 0 ? a : a < b ? a : b;
}
static double droid_resize_due(double now) {
    if (droid_rs.due <= 0) return -1;
    if (now < droid_rs.due) return droid_rs.due - now;
    if (droid_rs.last > 0 && now - droid_rs.last < DROID_RS_GAP_MS) return droid_rs.last + DROID_RS_GAP_MS - now;
    droid_rs.due = 0;
    droid_rs.last = now;
    char words[DSH_PKG_MAX + 32];
    snprintf(words, sizeof words, "resize %s %d %d", droid_rs.pkg, droid_rs.w, droid_rs.h);
    int why = 0;
    if (droidshare_verb(words, &why) < 0) fprintf(stderr, "lord-server: android resize %s: %s\n", droid_rs.pkg, dsh_why_word(why));
    return -1;
}
/* the source is told a copy would be taken over an Android window (its files' list), and no longer once off it */
static void droid_hover(Surf *t) {
    int was = drag.android != NULL;
    drag.android = t;
    if (!drag.src || drag.contained || dnd_contained(wl_resource_get_client(drag.src->res))) return;
    if (t && !was) {
        int files = 0;
        for (int i = 0; i < drag.src->nmimes; i++) if (!strcmp(drag.src->mimes[i], MIME_URIS)) files = 1;
        if (!files) return;
        wl_data_source_send_target(drag.src->res, MIME_URIS);
        if (wl_resource_get_version(drag.src->res) >= 3) wl_data_source_send_action(drag.src->res, DND_COPY);
    } else if (!t && was) wl_data_source_send_target(drag.src->res, NULL);
}
static void droid_share(const char *pkg, const char *paths, int n, int why) {
    char json[DSH_PKG_MAX + 96];
    int req = -1;
    if (!why && (n <= 0 || !paths)) why = DSH_E_NONE;
    if (!why) droidagent_input(droidagent_asks());
    if (!why) req = droidshare_start(pkg, paths, n, &why);
    if (req > 0) snprintf(json, sizeof json, "{\"req\":%d,\"pkg\":\"%s\"}", req, pkg);
    else snprintf(json, sizeof json, "{\"why\":\"%s\",\"pkg\":\"%s\"}", dsh_why_word(why), dsh_pkg_ok(pkg) ? pkg : "");
    if (getenv("LORD_WL_DEBUG")) fprintf(stderr, "wayland: drop on Android: %s\n", json);
    emit_id(0, "androidshare", json);
}
static void droid_drop(void) {
    Surf *t = drag.android;
    char pkg[DSH_PKG_MAX + 1] = "";
    int agent = hands_agent_owns_input();
    if (droid_pkg(t, pkg, sizeof pkg)) {           /* the whole Android UI, or nothing known: nowhere to share */
        if (drag.src) wl_data_source_send_cancelled(drag.src->res);
        dnd_end();
        droid_share("", NULL, 0, DSH_E_APP);
        return;
    }
    if (drag.lord) {                                /* Files' (or the desktop's) own paths */
        size_t plen = 0;
        int cut = 0, count = 0;
        char *paths = lord_uris ? uril_parse(lord_uris, lord_uris_len, 0, &cut, &plen, &count) : NULL;
        int why = dsh_drop_gate(ptr_person, agent, 0, paths ? count : 0);
        dnd_end();
        droid_share(pkg, paths, why ? 0 : count, why);
        free(paths);
        return;
    }
    Source *src = drag.src;
    int contained = !src || drag.contained || dnd_contained(wl_resource_get_client(src->res));
    int why = dsh_drop_gate(ptr_person, agent, contained, 1);
    dnd_end();
    if (why) {
        if (src) wl_data_source_send_cancelled(src->res);
        droid_share(pkg, NULL, 0, why);
        return;
    }
    /* a Linux app's list, read as for a drop on LordOS (in_drop), then handed to droidshare instead of JS */
    in_drop_cancel();
    in_drop.src = src;
    dndg_drop(&in_drop.gate);
    snprintf(in_drop.droid, sizeof in_drop.droid, "%s", pkg);
    if (!wl_drop_claim(DNDG_FILES)) {
        in_drop_cancel();
        droid_share(pkg, NULL, 0, DSH_E_NONE);
    }
}
/* Android stopped (its last Wayland client left): every drop folder goes (S2) */
static void droid_client_gone(struct wl_client *c) {
    if (!droid_client(c)) return;
    struct wl_client *o;
    wl_client_for_each(o, wl_display_get_client_list(dpy)) if (o != c && droid_client(o)) return;
    droidshare_sweep(1);
}
/* An Android app's window closed: the drops it was handed go once no other window of that package is left (S2) */
static void droid_window_gone(Surf *s) {
    char pkg[DSH_PKG_MAX + 1], other[DSH_PKG_MAX + 1];
    if (!s || droid_pkg(s, pkg, sizeof pkg)) return;
    for (int i = 0; i < MAX_SURF; i++)
        if (surfs[i] && surfs[i] != s && surfs[i]->top && surfs[i]->client == s->client &&
            !droid_pkg(surfs[i], other, sizeof other) && !strcmp(other, pkg)) return;
    droidshare_app_closed(pkg);
    /* this window closed through LordOS (wl_close) a moment ago: the app is stopped DSH_STOP_DELAY_MS later if the person
     * chose "Stop when its window closes" for it (approved 2026-12-14; droidshare.h) */
    double closed = s->droid_close_ms;
    s->droid_close_ms = 0;
    if (dsh_stop_last_gone(pkg, droid_mono_ms(), closed) && getenv("LORD_WL_DEBUG")) fprintf(stderr, "wayland: android %s: stop due\n", pkg);
}
/* a toplevel of that package is up (a window came back: its pending stop is dropped) */
static int droid_pkg_open(const char *pkg) {
    char other[DSH_PKG_MAX + 1];
    for (int i = 0; i < MAX_SURF; i++)
        if (surfs[i] && surfs[i]->top && !droid_pkg(surfs[i], other, sizeof other) && !strcmp(other, pkg)) return 1;
    return 0;
}
/* game controllers (droid/pads.h): an Android window is open; the window with the keyboard is Android's. Known by the security
 * context's engine only, never by an app id or a title */
int wl_droid_window(void) {
    for (int i = 0; dpy && i < MAX_SURF; i++) if (surfs[i] && surfs[i]->top && surfs[i]->mapped && droid_client(surfs[i]->client)) return 1;
    return 0;
}
int wl_droid_keys(void) { return dpy && key_focus && key_focus->mapped && droid_client(key_focus->client); }
static int droid_any_client(void) {
    struct wl_client *o;
    if (!dpy) return 0;
    wl_client_for_each(o, wl_display_get_client_list(dpy)) if (droid_client(o)) return 1;
    return 0;
}
/* the stops that are due: only while Android is still connected, running and not paused, no window of the app is back,
 * and the installed lord-droid knows `stop` (its caps word app-stop); the person's choice (stopOnClose, background) is read on the worker */
static double droid_stop_tick(double now) {
    char pkg[DSH_PKG_MAX + 1];
    double wait = -1;
    while (dsh_stop_due(now, pkg, sizeof pkg, &wait)) {
        int frozen = 0;
        if (droid_pkg_open(pkg) || !droid_any_client() || !droida_running(getuid(), &frozen) || frozen) continue;
        if (!droida_prog_cap(DROIDA_PROG, "app-stop")) continue;
        int why = 0;
        if (droidshare_app_stop(pkg, &why) < 0) fprintf(stderr, "lord-server: android stop %s: %s\n", pkg, dsh_why_word(why));
        else if (getenv("LORD_WL_DEBUG")) fprintf(stderr, "wayland: android %s: stop asked\n", pkg);
    }
    return wait;
}
/* the drops the apps read (their copies gone) and those handed over an hour ago, once a minute (S2) */
static struct wl_event_source *droid_sweep_timer;
static int droid_sweep_tick(void *data) {
    (void)data;
    droidshare_sweep(0);
    if (droid_sweep_timer) wl_event_source_timer_update(droid_sweep_timer, 60000);
    return 0;
}

static void droid_drop(void);
static void dnd_drop(void) {
    if (drag.android) { droid_drop(); return; }
    if (drag.xtarget) {                 /* an X window: XdndDrop if its last status took it */
        if (!xwm_dnd_drop()) { dnd_cancel(); return; }
        xdt.dropped = 1;
        drag.xtarget = 0;
        if (drag.src && wl_resource_get_version(drag.src->res) >= 3) wl_data_source_send_dnd_drop_performed(drag.src->res);
        dnd_leave();
        dnd_end();
        return;
    }
    DOffer *o = drag.offer;
    int ok = drag.focus && drag.dev && (o ? o->accepted && (wl_resource_get_version(o->res) < 3 || o->action) : !drag.src && !drag.lord) && wl__input(drag.focus->client, DROIDAGENT_PRESS);
    if (!ok && drag.over_lord && drag.src) {   /* files on LordOS itself */
        dnd_take_files();
        drag.over_lord = 0;
        dnd_end();
        return;
    }
    /* a window following the drag (a tab torn off) let go where nothing took it: dropped there, as a move that ended,
     * not cancelled (the app would take the tab back); as Mutter and KWin do (tldrag.c) */
    if (!ok && drag.src && tldrag_following() && wl_resource_get_version(drag.src->res) >= 3) {
        Source *src = drag.src;
        dnd_leave();
        wl_data_source_send_dnd_drop_performed(src->res);
        wl_data_source_send_dnd_finished(src->res);
        dnd_end();
        return;
    }
    if (!ok) { dnd_cancel(); return; }
    wl_data_device_send_drop(drag.dev);
    if (o) o->dropped = 1;
    if (drag.src && wl_resource_get_version(drag.src->res) >= 3) wl_data_source_send_dnd_drop_performed(drag.src->res);
    dnd_leave();                        /* the session ends; the dropped offer still reads until it finishes */
    dnd_end();
}

/* Pointer input while a drag runs: no app gets it, the surface under it gets the drag. The release of the button
 * that started it drops, and so does the release that leaves no button held (seatbtn.h). */
static int dnd_pointer(float x, float y, Node *hit, int nbuttons, const int *down, const int *button) {
    float lx = 0, ly = 0;
    dnd_icon_damage();
    last_x = x;
    last_y = y;
    dnd_icon_damage();
    /* the window following the drag is no target (tldrag.c); once dropped, the pointer is over it again */
    Surf *t = surface_under(x, y, tldrag_hit(x, y, hit), &lx, &ly);
    dnd_focus(t, lx, ly);
    int released = 0;
    for (int i = 0; i < nbuttons; i++) {
        buttons_held += down[i] ? 1 : -1;
        if (sb_drag_released(&seat, drag.button, button[i], down[i])) released = 1;
    }
    if (buttons_held < 0) buttons_held = 0;
    if (released) {
        dnd_drop();
        buttons_held = 0;
        npress = 0;
        press_surf = NULL;
        t = surface_under(x, y, hit, &lx, &ly);
        pointer_enter(t, lx, ly);       /* the pointer is the app's again */
    }
    return t ? 1 : 0;
}

/* An X app's drag is its own pointer grab: the pointer stays on its window while a button is down (wl_pointer).
 * Outside the X windows xwm's proxy takes its XDND (xwm_xdrag_out), and once xwm started it here (wlx_xdrag_begin)
 * the Wayland window under the pointer gets it; back over an X window, the X app talks to that one again. */
static void xdrag_pointer(float x, float y, Node *hit) {
    float lx = 0, ly = 0;
    Surf *t = surface_under_ex(x, y, hit, &lx, &ly, 1);
    int over_x = t && t->client == xwl_client;
    xwm_xdrag_out(!over_x);
    if (!drag.on || !drag.xsrc) return;
    drag.xmoved = 1;
    if (over_x) dnd_leave();
    else dnd_focus(t, lx, ly);
}
/* Its last button is up: over a Wayland window it drops when the X app says (XdndDrop, wlx_xdrag_drop); files
 * over LordOS itself are claimable while the UI handles this release, and read from the X app once claimed. */
static void xdrag_release(void) {
    if (getenv("LORD_WL_DEBUG"))
        fprintf(stderr, "wayland: X drag released: %s%s%s%s\n", drag.on && drag.xsrc ? "running" : "not running",
                drag.focus ? ", over a Linux window" : "", drag.over_lord ? ", over LordOS with something for it" : "",
                drag.contained ? ", files kept from LordOS" : "");
    xwm_xdrag_out(0);
    if (!drag.on || !drag.xsrc || drag.focus || !drag.over_lord) return;
    in_drop_cancel();
    in_drop.x = 1;
    dndg_drop(&in_drop.gate);
    drag.over_lord = 0;
    dnd_end();
}

static void dev_drag(struct wl_client *c, struct wl_resource *r, struct wl_resource *src_res, struct wl_resource *origin_res,
                     struct wl_resource *icon_res, uint32_t serial) {
    Source *src = src_res ? wl_resource_get_user_data(src_res) : NULL;
    Surf *o = wl_resource_get_user_data(origin_res), *icon = icon_res ? wl_resource_get_user_data(icon_res) : NULL;
    if (icon && ((icon->role != R_NONE && icon->role != R_DNDICON) || icon->xwrole)) { wl_resource_post_error(r, WL_DATA_DEVICE_ERROR_ROLE, "the icon has another role"); return; }
    if (src && src->used) { wl_resource_post_error(r, WL_DATA_DEVICE_ERROR_USED_SOURCE, "the source was already used"); return; }
    if (src) src->used = 2;
    /* the press it names: this client's, current (a button still down), on the window that got it; the serial is
     * that press's or, as GTK 3 sends, a newer one given out while it is held (seatbtn.h sb_serial_ok) */
    int ok = !drag.on && o && o->client == c && buttons_held > 0 && press_surf && press_surf->client == c &&
             toplevel_of(o) == toplevel_of(press_surf);
    int known = ok && sb_serial_ok(serial, press_serials, npress, wl_display_get_serial(dpy));   /* GTK 3: its newest */
    if (!ok || !known) {
        if (src) wl_data_source_send_cancelled(src->res);
        return;
    }
    if (icon) icon->role = R_DNDICON;
    Surf *under = pointer_focus;
    pointer_enter(NULL, 0, 0);          /* no app has the pointer while it drags */
    memset(&drag, 0, sizeof drag);
    drag.on = 1;
    drag.client = c;
    drag.button = seat.last;
    drag.src = src;
    drag.icon = icon;
    drag.contained = dnd_contained(c);
    tldrag_started(src_res);            /* a window attached to this source follows the pointer (tldrag.c) */
    float ox, oy;
    if (under && origin(under, &ox, &oy)) dnd_focus(under, last_x - ox, last_y - oy);
    dnd_icon_damage();
}

/* A source, a surface, a data device or a client that went away mid-drag. */
static void dnd_source_gone(Source *s) {
    if (s->offer) s->offer->src = NULL;
    if (xdt.src == s) { xdt.src = NULL; xwm_dnd_source_gone(); }
    if (in_drop.src == s) {             /* gone before its list was asked for or read: nothing to copy */
        in_drop.src = NULL;
        if (!in_drop.gate.claimed) in_drop_cancel();
    }
    if (drag.src == s) { drag.src = NULL; dnd_cancel(); }
}
static void dnd_surface_gone(Surf *s) {
    if (press_surf == s) { press_surf = NULL; npress = 0; }
    if (drag.icon == s) { dnd_icon_damage(); drag.icon = NULL; }
    if (drag.focus == s) dnd_leave();
    if (drag.android == s) drag.android = NULL;
}
static void dev_gone(struct wl_resource *r) {
    if (drag.dev == r) drag.dev = NULL;
    link_gone(r);
}
static void dnd_client_gone(struct wl_client *c) {
    if (drag.on && drag.client == c) dnd_cancel();
}

int wl_drag_files(const char *const *paths, int n) {
    if (!dpy || drag.on || !sb_any(&seat)) return 0;
    if (n < 1 || n > URIL_MAX_PATHS) return 0;
    /* the same encoder as Files' copy to the clipboard (urilist.c) */
    size_t pl = 0, un = 0, tn = 0;
    char *list = uril_join(paths, n, &pl);
    char *u = list ? uril_encode(list, pl, URIL_URI_LIST, 0, &un) : NULL, *t = u ? uril_encode(list, pl, URIL_PLAIN, 0, &tn) : NULL;
    free(list);
    if (!u || !t) { free(u); free(t); return 0; }
    free(lord_uris);
    free(lord_text);
    lord_uris = u;
    lord_text = t;
    lord_uris_len = un;
    lord_text_len = tn;
    lord_gen++;
    memset(&drag, 0, sizeof drag);
    drag.on = drag.lord = 1;
    drag.button = seat.last;
    pointer_enter(NULL, 0, 0);          /* the window under it was only hovered: now the drag goes to it */
    return 1;
}
void wl_drag_files_end(void) {
    if (drag.on && drag.lord) dnd_cancel();
}
int wl_drag_files_taken(void) {
    if (drag.on && drag.lord && drag.xtarget) return xdt.accept ? (int)xdt.action : 0;
    return drag.on && drag.lord && drag.offer && drag.offer->accepted && drag.offer->action ? (int)drag.offer->action : 0;
}

int wl_pointer(float x, float y, Node *hit, int moved, int nbuttons, const int *down, const int *button, int wheel) {
    ptr_last_x = x; ptr_last_y = y;
    if (!dpy) return 0;
    for (int i = 0; i < nbuttons; i++) sb_event(&seat, button[i], down[i]);
    if (drag.on && !drag.xsrc) return dnd_pointer(x, y, hit, nbuttons, down, button);
    last_x = x;
    last_y = y;
    Surf *target = NULL;
    float lx = 0, ly = 0;
    int xheld = buttons_held && pointer_focus && pointer_focus->client == xwl_client;
    if (buttons_held && pointer_focus) {        /* drag: stays on the same surface */
        float ox, oy;
        target = pointer_focus;
        if (origin(target, &ox, &oy)) { lx = x - ox; ly = y - oy; }
    } else {
        target = surface_under(x, y, hit, &lx, &ly);
    }
    if (xheld) xdrag_pointer(x, y, hit);       /* an X app's drag may leave the X windows */
    if (drag.on && drag.xsrc && target && target->client != xwl_client) target = NULL;   /* until it is dropped */
    for (int i = 0; i < nbuttons; i++)          /* click outside the menus: they close */
        if (down[i] && npopups && (!target || target->role != R_POPUP)) {
            Surf *t = target;
            while (t && t->role == R_SUB) t = t->parent;
            if (!t || t->role != R_POPUP) dismiss_popups();
        }
    pointer_enter(target, lx, ly);
    if (!target) return on_fs_hit(x, y, hit) ? 2 : 0;    /* a hole in a fullscreen window: not the UI below */
    /* a window under a modal dialog gets no presses and no wheel (releases still go: a drag ends);
     * the theme still sees the click and brings the dialog forward (sdk/dialogmodel.js) */
    Surf *owner = target;
    while (owner && owner->role == R_SUB) owner = owner->parent;
    int held = owner && owner->role == R_TOPLEVEL && modal_over(owner);
    int press = 0;                              /* (droid/droidagent.h) to Android, an agent's press or wheel may not go */
    for (int i = 0; i < nbuttons; i++) press |= down[i];
    wl__input(target->client, DROIDAGENT_MOVE);     /* whose this move or release is, also with nothing pressed */
    if (press && !held) held = !wl__input(target->client, DROIDAGENT_PRESS);
    if (held || (wheel && !wl__input(target->client, DROIDAGENT_WHEEL))) wheel = 0;
    for (int i = 0; i < nbuttons; i++)          /* a new press: the one a start_drag may name */
        if (down[i] && !held) { npress = 0; press_surf = target; }
    for (int i = 0; i < nbuttons; i++)          /* a click on the fullscreen window gives it the keys back (fsfocus.h) */
        if (down[i] && !held && fs_surf && toplevel_of(target) == fs_surf) { fs_pressed(); break; }
    unsigned t = now_ms();
    struct wl_resource *p;
    if (xw_scaled(target->client)) { lx = (float)xws_to_xf(lx, xw_pct); ly = (float)xws_to_xf(ly, xw_pct); }
    FOR_CLIENT(&pointers, target->client, p) {
        if (moved && !(constraint && constraint->active && constraint->lock))
            wl_pointer_send_motion(p, t, wl_fixed_from_double(lx), wl_fixed_from_double(ly));
        for (int i = 0; i < nbuttons; i++) {
            if (held && down[i]) continue;
            uint32_t b = input_evdev_button(button[i]);     /* back and forward too (issue #159) */
            uint32_t serial = input_serial(target->client, down[i]);   /* a press is input; a release is not */
            if (down[i] && npress < (int)(sizeof press_serials / sizeof *press_serials)) press_serials[npress++] = serial;
            wl_pointer_send_button(p, serial, t, b, down[i] ? WL_POINTER_BUTTON_STATE_PRESSED : WL_POINTER_BUTTON_STATE_RELEASED);
            if (!down[i] && button[i] == 0) droid_link_click(target, serial);
        }
        if (wheel) wl_input_wheel(p, t, wheel);      /* axis + axis_source wheel + value120 (wl_input.c) */
        if (wl_resource_get_version(p) >= 5) wl_pointer_send_frame(p);
    }
    for (int i = 0; i < nbuttons; i++)
        if (down[i]) { droid_note_press(target, held ? "held back by a modal dialog" : "sent to Android's composer"); break; }
    for (int i = 0; i < nbuttons; i++) {
        buttons_held += down[i] ? 1 : -1;
        if (down[i]) { press_x = x; press_y = y; }
    }
    if (buttons_held < 0) buttons_held = 0;
    if (!buttons_held) { npress = 0; press_surf = NULL; }
    if (xheld && !buttons_held) xdrag_release();
    Surf *top = target;
    while (top && top->role == R_SUB) top = top->parent;
    if (on_fs_hit(x, y, hit)) return 2;         /* over a fullscreen window: the UI does not see the pointer */
    return top && top->role == R_POPUP ? 2 : 1;
}

void wl_pointer_grab(int nbuttons, const int *down, const int *button) {
    if (!dpy) return;
    for (int i = 0; i < nbuttons; i++) sb_event(&seat, button[i], down[i]);
    dnd_cancel();                       /* a window move took the pointer: no drop at its release */
    pointer_enter(NULL, 0, 0);
    for (int i = 0; i < nbuttons; i++) buttons_held += down[i] ? 1 : -1;
    if (buttons_held < 0) buttons_held = 0;
}

/* Pastes into the Linux app with the keyboard: a synthetic Ctrl+V only for that app (the LordOS
 * clipboard panel uses it after copying something again). Control is XKB core
 * modifier 2 in all keymaps. 1 if there was an app with the keyboard. */
int wl_has_key_focus(void) { return dpy && key_focus; }

/* The field's cursor rectangle is in surface coordinates, the same logical pixels the window is drawn
 * at (a buffer scale only changes how many pixels the app draws), so the window's origin is all it
 * takes. A rectangle outside the window is brought to its edge; without one, the window's top left. */
int wl_text_caret(float *x, float *y, float *w, float *h) {
    int r[4], in[4];
    float ox, oy;
    if (!dpy || !key_focus) return 0;
    int how = wl_textinput_rect(r);
    if (!how || !origin(key_focus, &ox, &oy)) return 0;
    if (how == 2) { r[0] = key_focus->gx; r[1] = key_focus->gy; r[2] = r[3] = 0; }
    else if (xw_scaled(key_focus->client)) for (int i = 0; i < 4; i++) r[i] = xws_from_x(r[i], xw_pct);
    tiu_rect_in(r, key_focus->lw, key_focus->lh, in);
    *x = ox + (float)in[0];
    *y = oy + (float)in[1];
    *w = (float)in[2];
    *h = (float)in[3];
    return 1;
}
/* Hands (docs/HANDS.md): an isolated LordOS app's window has no node tree here; its own engine tells the broker where its
 * handsDeny and protected nodes are (BOP_HANDS_MARKS). Before they are asked, the agent's input the app hasn't taken yet
 * is sent to it and it says its boxes again (brokersrv_hands_settle): what the agent's last click or key opened counts.
 * 0 free, 1 handsDeny, 2 protected, -1 not settled in time. */
#define HANDS_SETTLE_MS 250
static int hands_settle(struct wl_client *c) {
    int pid = (int)client_pid(c);
    if (!brokersrv_is_app_pid(pid)) return 0;
    /* its input first: the sync after it finds it waiting. A socket that can't take more (the app isn't reading) may
     * leave some of it in libwayland's buffer: then it can't be settled (fail closed). Flushed twice, so what a read
     * between the two made room for goes too, and the socket must still have room after. */
    int fd = wl_client_get_fd(c);
    for (int i = 0; i < 2; i++) {
        wl_client_flush(c);
        struct pollfd p = { .fd = fd, .events = POLLOUT };
        if (poll(&p, 1, 0) != 1 || !(p.revents & POLLOUT) || (p.revents & (POLLERR | POLLHUP))) return -1;
    }
    return brokersrv_hands_settle(pid, HANDS_SETTLE_MS) ? -1 : pid;
}
/* Hands reads an isolated system app's own tree (sec/broker.h BOP_HANDS_TREE): the surface a UI node shows is asked,
 * through its app's broker, about that very window (its ord: the app's window key). The app is settled first (its
 * input taken, its boxes said again), so the answer is about what the agent's last action left. ask: the inside of a
 * JSON object ("\"op\":…"). → the app's answer (malloc'd JSON text) and where the window's 0,0 is on the desktop, or
 * NULL: not an isolated app's window, not settled, no answer. */
char *wl_hands_app_ask(int node, const char *ask, double *ox, double *oy) {
    if (!dpy || node <= 0 || !ask) return NULL;
    Surf *top = NULL;
    for (int i = 0; i < MAX_SURF && !top; i++) {
        Surf *s = surfs[i];
        if (s && s->node == node && s->role == R_TOPLEVEL && s->mapped && s->client) top = s;
    }
    if (!top || top->top_ord < 0 || top->client == xwl_client) return NULL;
    int pid = hands_settle(top->client);
    if (pid <= 0) return NULL;
    /* the settle may have closed it */
    int alive = 0;
    for (int i = 0; i < MAX_SURF && !alive; i++) alive = surfs[i] == top && top->node == node && top->mapped;
    float fx = 0, fy = 0;
    if (!alive || (int)client_pid(top->client) != pid || !origin(top, &fx, &fy)) return NULL;
    char q[BH_ASK_MAX + 1];
    /* "open": the agent asking is at level `full` (the app's person-only surfaces are in its answer, marked) */
    int n = snprintf(q, sizeof q, "\"ord\":%d,%s%s", top->top_ord, hands_open_now() ? "\"open\":true," : "", ask);
    if (n <= 0 || (size_t)n >= sizeof q) return NULL;
    char *out = brokersrv_hands_ask(pid, q, BH_ASK_MS);
    if (!out) return NULL;
    /* where it is now (the answer's handling can't have moved it, but a resize may have been waiting) */
    if (!origin(top, &fx, &fy)) { free(out); return NULL; }
    if (ox) *ox = fx;
    if (oy) *oy = fy;
    return out;
}
/* Hands (HI-1, QA Round 13): the isolated SYSTEM app's window an agent's press lands on (keys: the one with the keyboard
 * focus), so hands.c asks that app's own tree what control is there (wl_hands_app_ask: it takes the node returned).
 * >0 its toplevel's node; 0 not such a window (the desktop's own nodes, a Linux or Xwayland app, a third-party isolated
 * app, which answers no question: its own marks are all there is, as before); -1 a system app's surface that can't be
 * asked (not its mapped toplevel with a window key): the caller refuses (fail closed). */
static int hands_app_top(Surf *t) {
    Surf *top = toplevel_of(t);
    if (!top || !top->client || top->client == xwl_client) return 0;
    int pid = (int)client_pid(top->client);
    if (!brokersrv_is_app_pid(pid) || !brokersrv_is_system_pid(pid)) return 0;
    if (t != top || top->role != R_TOPLEVEL || !top->mapped || top->top_ord < 0 || top->node <= 0) return -1;
    return top->node;
}
int wl_hands_app_window(float x, float y, struct Node *hit, int keys) {
    if (!dpy) return 0;
    if (keys) return key_focus ? hands_app_top(key_focus) : 0;
    float lx = 0, ly = 0;
    Surf *t = hit ? surface_under(x, y, hit, &lx, &ly) : NULL;
    return t ? hands_app_top(t) : 0;
}
/* Hands (2026-12-25, hands/handsdroid.h): the Android window an agent's press lands on, or that has the keyboard (keys).
 * Android's only by the security context its client came in through (droid_client: lord-droid's own socket), never by an
 * app id: 0 not Android's. A menu or subsurface of it is its window's; anything of Android's that is no app's toplevel
 * (its whole UI, the keyboard's layer, a system dialog on its own) answers is -1. */
/* every layer with a picture in an Android window: whose it is (droidlayers.h) */
static void droid_layers_of(Surf *s, DroidLayers *j) {
    for (int i = 0; i < s->nkids; i++) {
        Surf *k = s->kids[i];
        uint32_t uid = 0;
        const char *owner = NULL;
        int told = k->content && droidlayers_owner(k->id, &uid, &owner);      /* first: it fills uid and owner */
        if (k->content) droidlayers_add(j, told, uid, owner);
        droid_layers_of(k, j);
    }
    /* kids[] holds 16: one over that is drawn by nobody here, but Android has it over the window */
    int subs = 0;
    for (int i = 0; i < MAX_SURF; i++) subs += surfs[i] && surfs[i]->role == R_SUB && surfs[i]->parent == s;
    if (subs != s->nkids) droidlayers_add(j, 0, 0, NULL);
}
static int hands_droid_fill(Surf *t, HandsDroid *o) {
    Surf *top = t ? toplevel_of(t) : NULL;
    memset(o, 0, sizeof *o);
    if (!t || !droid_client(t->client)) return 0;
    o->is = -1;
    float ox = 0, oy = 0;
    if (!top || top->role != R_TOPLEVEL || !top->mapped || droid_pkg(top, o->pkg, sizeof o->pkg) || !origin(top, &ox, &oy)) { o->pkg[0] = 0; return 1; }
    o->is = 1;
    o->win = top->id;
    o->front = key_focus && toplevel_of(key_focus) == top;
    DroidLayers j;
    droidlayers_begin(&j, o->pkg, droidlayers_frame(top->id));
    droid_layers_of(top, &j);
    o->own = droidlayers_end(&j);
    if (o->own == DROIDLAYERS_OWN && !droidlayers_ready()) o->own = DROIDLAYERS_UNKNOWN;
    const Node *n = top->node > 0 ? node_get(top->node) : NULL;
    if (n) { o->node = n->id; o->x = ox; o->y = oy; o->w = n->w; o->h = n->h; }
    return 1;
}
int wl_hands_droid(float x, float y, struct Node *hit, int keys, HandsDroid *out) {
    if (!dpy) return 0;
    if (keys) return hands_droid_fill(key_focus, out);
    float lx = 0, ly = 0;
    return hands_droid_fill(hit ? surface_under(x, y, hit, &lx, &ly) : NULL, out);
}
int wl_hands_droid_win(int win, HandsDroid *out) {
    for (int i = 0; dpy && i < MAX_SURF; i++) {
        Surf *s = surfs[i];
        if (s && s->id == win && s->role == R_TOPLEVEL && s->mapped) return hands_droid_fill(s, out) && out->is == 1;
    }
    return 0;
}
#ifdef LORD_TEST_HOOKS
int wl_test_droid(char *pkg, int n) {
    HandsDroid o;
    for (int i = 0; dpy && i < MAX_SURF; i++)
        if (surfs[i] && surfs[i]->role == R_TOPLEVEL && surfs[i]->mapped && wl_hands_droid_win(surfs[i]->id, &o)) { snprintf(pkg, (size_t)n, "%s", o.pkg); return o.own; }
    return -9;
}
#endif
int wl_hands_isolated_point(float x, float y, struct Node *hit) {
    if (!dpy) return 0;
    float lx = 0, ly = 0, ox, oy;
    Surf *t = surface_under(x, y, hit, &lx, &ly), *top = toplevel_of(t);
    if (!top || !top->client) return 0;
    int pid = hands_settle(top->client);
    if (pid <= 0) return pid;
    /* after the settle (its handling may have moved or closed the window): where the point is in it now */
    t = surface_under(x, y, hit, &lx, &ly);
    top = toplevel_of(t);
    if (!top || !top->client || (int)client_pid(top->client) != pid || !origin(top, &ox, &oy)) return 1;
    brokerhands_open(hands_open_now());
    return brokersrv_hands_point(pid, x - ox, y - oy);
}
/* the window with the keyboard is an isolated app's: 1 a handsDeny surface is open in it, 2 a protected node shows, -1 not
 * settled in time */
int wl_hands_isolated_keys(void) {
    Surf *top = dpy ? toplevel_of(key_focus) : NULL;
    if (!top || !top->client) return 0;
    int pid = hands_settle(top->client);
    if (pid <= 0) return pid;
    brokerhands_open(hands_open_now());
    return brokersrv_hands_keys(pid);
}
int wl_focus_protected(void) {
    Surf *top = dpy ? toplevel_of(key_focus) : NULL;
    return top && node_protected(top->node);
}

static const char *app_of_client(struct wl_client *cl) {
    pid_t pid = 0;
    uid_t uid;
    gid_t gid;
    if (!cl) return NULL;
    wl_client_get_credentials(cl, &pid, &uid, &gid);
    return brokersrv_app_of_pid((int)pid);
}

/* Where a client's clipboard file list comes from (urilist.h URIL_FROM_*): an isolated LordOS app (the broker
 * knows its pid), a Flatpak app (its root holds /.flatpak-info, which is how xdg-desktop-portal tells one), or
 * an app outside a sandbox. The client's root is opened as a directory and only looked into, never following
 * a link out of it; a client whose root can't be looked at, now or when it connected, counts as sandboxed. */
/* Who may open a security context: only a client known to be outside any sandbox (Flatpak's launcher runs
 * outside it); an isolated LordOS app or a sandboxed client could tag connections as another app. */
static int may_secctx(struct wl_client *c) {
    return !app_of_client(c) && !client_sandboxed(c);
}
static int client_from(struct wl_client *c) {
    if (!c) return URIL_FROM_UNKNOWN;
    if (app_of_client(c)) return URIL_FROM_ISOLATED;
    const SecMeta *sm = secctx_of(c);       /* a sandbox's own socket: what its engine says it is */
    if (sm) return !strcmp(sm->engine, "org.flatpak") ? URIL_FROM_FLATPAK : URIL_FROM_UNKNOWN;
    pid_t pid = client_pid(c);
    if (pid <= 0) return URIL_FROM_UNKNOWN;
    char p[48];
    snprintf(p, sizeof p, "/proc/%d/root", (int)pid);
    int root = open(p, O_PATH | O_DIRECTORY | O_CLOEXEC);
    if (root < 0) return URIL_FROM_UNKNOWN;
    int flatpak = dndg_root_sandboxed(root);
    close(root);
    if (flatpak) return URIL_FROM_FLATPAK;
    /* fail closed: an app only on positive evidence now (same root and namespaces as ours, dndg_pid_sandboxed)
     * and when it connected, while its pid was surely its own */
    return dndg_pid_sandboxed((int)pid) || client_sandboxed(c) ? URIL_FROM_UNKNOWN : URIL_FROM_APP;
}

const char *wl_focus_app(void) { return dpy && key_focus ? app_of_client(key_focus->client) : NULL; }
double wl_press_ms(unsigned pid) { return pid && last_press.pid == (pid_t)pid ? last_press.at : 0; }
int wl_focus_pid(void) { return dpy && key_focus ? (int)client_pid(key_focus->client) : 0; }
int wl_surface_pid(int id) { Surf *s = dpy ? find(id) : NULL; return s ? (int)client_pid(s->client) : 0; }

const char *wl_node_app(int node) {
    if (!dpy || !node) return NULL;
    for (int i = 0; i < MAX_SURF; i++) if (surfs[i] && surfs[i]->node == node) return app_of_client(surfs[i]->client);
    return NULL;
}

/* A paste the person asked for, reaching an isolated LordOS app: it may read the clipboard once for it (brokerclip.h).
 * mods: the core modifiers the app sees with the key (bit 0 Shift, bit 2 Ctrl). */
static void note_paste(int code, uint32_t mods) {
    if (!key_focus) return;
    if (!((code == KEY_V && (mods & 1u << 2)) || (code == KEY_INSERT && (mods & 1u)))) return;
    ClientInfo *ci = cinfo(key_focus->client);
    if (ci) ci->pasted = clip_offer_gen;    /* its fetch of this offer from now on is for the paste, not eagerness */
    const char *app = app_of_client(key_focus->client);
    if (app) brokersrv_paste_gesture(app);
}

/* The paste is sent as a keyboard types it: Ctrl's own key goes down and up around the V, besides the modifiers
 * event. A client that takes the held modifiers from wl_keyboard.modifiers (GTK, Qt) needs only that; one that tracks
 * them from the keys it was sent (an isolated LordOS app, app/appclient.c k_mods; Android's windows) saw a bare V and
 * typed "v" (E-2, QA Round 9). When the person already holds a Ctrl the client has its press, and no second one is
 * sent (nor a release it would take as the person's). */
/* Presses of Ctrl's own key sent to the client with the keyboard for ❖ → Ctrl remaps still held (send_remapped):
 * while one is, the client already has Ctrl down and no other synthetic press or release is sent. */
static int synth_ctrl;
static void paste_keys(void) {
    if (!wl__input(key_focus->client, DROIDAGENT_PRESS)) return;
    unsigned t = now_ms();
    uint32_t d, l, lk, g;
    kb_mods(&d, &l, &lk, &g);
    int ctrl = !(d & (1u << 2)) && !synth_ctrl;    /* 1: Ctrl's key is ours to press and release */
    struct wl_resource *kb;
    note_paste(KEY_V, d | (1u << 2));
    FOR_CLIENT(&keyboards, key_focus->client, kb) {
        if (ctrl) wl_keyboard_send_key(kb, wl_display_next_serial(dpy), t, KEY_LEFTCTRL, WL_KEYBOARD_KEY_STATE_PRESSED);
        wl_keyboard_send_modifiers(kb, wl_display_next_serial(dpy), d | (1u << 2), l, lk, g);
        wl_keyboard_send_key(kb, wl_display_next_serial(dpy), t, KEY_V, WL_KEYBOARD_KEY_STATE_PRESSED);
        wl_keyboard_send_key(kb, wl_display_next_serial(dpy), t + 1, KEY_V, WL_KEYBOARD_KEY_STATE_RELEASED);
        if (ctrl) wl_keyboard_send_key(kb, wl_display_next_serial(dpy), t + 1, KEY_LEFTCTRL, WL_KEYBOARD_KEY_STATE_RELEASED);
        wl_keyboard_send_modifiers(kb, wl_display_next_serial(dpy), d, l, lk, g);
    }
    mods_sent[0] = d; mods_sent[1] = l; mods_sent[2] = lk; mods_sent[3] = g;
}

/* The panels' paste of what the person picked (E-2, QA Round 12). The pick is put on LordOS's clipboard just before, and
 * the new selection was offered to the window only at the next wl_flush, after the Ctrl+V: a client that pastes what it
 * is asked for at the time (GTK, Qt) still got the pick (its old offer is served from LordOS's clipboard as it is now),
 * but one that keeps its own copy, fetched when a selection is offered (Android's composer), pasted the one before.
 * Now the selection is offered first (clip_sync), and to a client known to fetch eagerly (ClientInfo.eager) the keys go
 * once it has asked for the new offer and LordOS's copy is written and its pipe closed (paste_fetched), not after a
 * fixed wait. Android's windows are such clients from the start; others are learned (an offer fetched unasked) and
 * PASTE_WAIT_MS bounds one that never asks: the keys go anyway, as before, and it is no longer taken for one that
 * fetches eagerly. Only to the window that had the keyboard when the paste was asked for, and only while it still has
 * it. */
#define PASTE_WAIT_MS 1000
static struct { struct wl_client *c; unsigned gen; struct wl_event_source *timer; int win, agent; } pp;  /* win: its Surf id (every Android app's window is of one client); agent: an AI agent asked for it (droidagent.h) */
static void clip_sync(void);
static void paste_clear(void) {
    if (pp.timer) wl_event_source_remove(pp.timer);
    pp.timer = NULL;
    pp.c = NULL;
    pp.agent = 0;
}
static void paste_fire(void) {
    struct wl_client *c = pp.c;
    PasteWait w = { c, pp.win, pp.gen, pp.agent };
    int was = droidagent_late(pp.agent);    /* whose it is was decided when it was asked for; whether it may go, now */
    paste_clear();
    if (key_focus && paste_goes(&w, key_focus->client, key_focus->id, clip_offer_gen, w.agent && (!hands_active() || hands_keys_refused())))
        paste_keys();                       /* sent at this turn's wl_flush */
    droidagent_back(was);
}
/* it never asked for the new offer: it does not keep a copy after all (its fetch was for a paste of its own menu, say),
 * and the next paste is not held for it */
static int paste_timeout(void *data) {
    (void)data;
    ClientInfo *ci = cinfo(pp.c);
    if (ci && ci->fetched != pp.gen && !droid_client(pp.c)) ci->eager = 0;
    fprintf(stderr, "wayland: a paste waited %d ms for a window that never asked for the new selection\n", PASTE_WAIT_MS);
    paste_fire();
    return 0;
}
static int paste_waits_for(struct wl_client *c, unsigned gen) { return pp.c && pp.c == c && pp.gen == gen; }
static void paste_fetched(void) { if (pp.c) paste_fire(); }
static void paste_client_gone(struct wl_client *c) { if (pp.c == c) paste_clear(); }

int wl_send_paste(void) {
    if (!dpy || !key_focus) return 0;
    if (!wl__input(key_focus->client, DROIDAGENT_PRESS)) return 0;
    clip_sync();                            /* the new selection reaches the window before the keys */
    ClientInfo *ci = cinfo(key_focus->client);
    paste_clear();
    /* Android's windows always keep their own copy: they are not left to be learned, as a fetch that comes after our
     * keys looks like one the paste asked for, and every pick would paste the one before */
    if (ci && (ci->eager || droid_client(key_focus->client)) && ci->fetched != clip_offer_gen) {
        pp.c = key_focus->client;
        pp.win = key_focus->id;
        pp.gen = clip_offer_gen;
        pp.agent = droidagent_asks();
        pp.timer = wl_event_loop_add_timer(loop, paste_timeout, NULL);
        if (pp.timer) { wl_event_source_timer_update(pp.timer, PASTE_WAIT_MS); return 1; }
        pp.c = NULL;
    }
    paste_keys();
    return 1;
}

static int focus_is_lord_app(void);
static int node_protected(int node);
static Surf *toplevel_of(Surf *s);

/* A menu row's shortcut (hw/gtkmenu.h): like wl_send_paste, only to window id and only while it has the keyboard,
 * never to an isolated LordOS app, an Android window or a protected window. The person's own modifiers are taken out
 * for the key and given back after it, so a held Shift doesn't turn Ctrl+W into Ctrl+Shift+W. The modifiers go only in
 * wl_keyboard.modifiers, which is where GTK reads them; the two clients that follow modifiers from their keys instead (an
 * isolated app, app/appclient.c, and Android's windows; E-2) are refused here, so a row's Ctrl+W never reaches them
 * as a bare W. The rows are only for the GTK apps of gtkmenusmodel.js's map, by app id, and an Android window's app id
 * is its package's own choice: refused by its client, not by its name. */
int wl_send_shortcut(int id, unsigned mods, int code) {
    if (!dpy || !key_focus || code <= 0 || code >= 256) return 0;
    Surf *top = toplevel_of(key_focus);
    if (!top || top->id != id || focus_is_lord_app() || droid_client(key_focus->client) || node_protected(top->node)) return 0;
    unsigned t = now_ms();
    uint32_t d, l, lk, g;
    kb_mods(&d, &l, &lk, &g);
    uint32_t held = mods & ((1u << 0) | (1u << 2) | (1u << 3));
    struct wl_resource *kb;
    FOR_CLIENT(&keyboards, key_focus->client, kb) {
        wl_keyboard_send_modifiers(kb, wl_display_next_serial(dpy), held, l, lk, g);
        wl_keyboard_send_key(kb, wl_display_next_serial(dpy), t, (uint32_t)code, WL_KEYBOARD_KEY_STATE_PRESSED);
        wl_keyboard_send_key(kb, wl_display_next_serial(dpy), t + 1, (uint32_t)code, WL_KEYBOARD_KEY_STATE_RELEASED);
        wl_keyboard_send_modifiers(kb, wl_display_next_serial(dpy), d, l, lk, g);
    }
    mods_sent[0] = d; mods_sent[1] = l; mods_sent[2] = lk; mods_sent[3] = g;
    return 1;
}
/* A window a menu row's application action may be for (hw/gtkact.c asks when the row is clicked and again just before
 * Activate is sent): a mapped Wayland toplevel without a parent, of a client that is not lord-server, Xwayland, a
 * sandboxed one (Flatpak, a security context), an isolated LordOS app or a protected window, and whose connecting
 * process is still alive with the same pid (kbi_peer_alive: a client whose process exited, its pid maybe reused by
 * another, is refused). Its client's pid, its app id copied into app; 0 refused. */
int wl_gtkmenu_window(int id, char *app, size_t n) {
    Surf *s = dpy && id > 0 ? find(id) : NULL;
    if (app && n) app[0] = 0;
    if (!s || s->role != R_TOPLEVEL || s->parent || !s->mapped || !s->client || s->client == xwl_client || s->xw) return 0;
    pid_t pid = client_pid(s->client);
    if (pid <= 0 || pid == getpid() || client_sandboxed(s->client) || brokersrv_app_of_pid((int)pid) || node_protected(s->node)) return 0;
    if (!kbi_peer_alive(wl_client_get_fd(s->client), (int)pid)) return 0;
    if (app && n) snprintf(app, n, "%s", s->app_id);
    return (int)pid;
}

/* Key latency trace (keylag.h): only keys for a Linux app, never an isolated LordOS app or a
 * protected window. */
static int keylag_traceable(void) {
    Surf *top = toplevel_of(key_focus);
    return !focus_is_lord_app() && !(top && node_protected(top->node));
}

static void send_key_to_focus(int code, int value) {
    if (!wl__input(key_focus->client, value ? DROIDAGENT_PRESS : DROIDAGENT_MOVE)) return;
    unsigned t = now_ms();
    if (keylag_enabled) keylag_sent_wl(keylag_traceable());
    uint32_t d, l, lk, g;
    kb_mods(&d, &l, &lk, &g);
    if (value == 1) note_paste(code, d);
    struct wl_resource *kb;
    FOR_CLIENT(&keyboards, key_focus->client, kb) {
        wl_keyboard_send_key(kb, input_serial(key_focus->client, value != 0), t, (uint32_t)code,
                             value ? WL_KEYBOARD_KEY_STATE_PRESSED : WL_KEYBOARD_KEY_STATE_RELEASED);
        if (d != mods_sent[0] || l != mods_sent[1] || lk != mods_sent[2] || g != mods_sent[3])
            wl_keyboard_send_modifiers(kb, wl_display_next_serial(dpy), d, l, lk, g);
    }
    mods_sent[0] = d; mods_sent[1] = l; mods_sent[2] = lk; mods_sent[3] = g;
}

/* The client with the keyboard is an isolated LordOS app (`lord-server --app`): its pid is the one
 * lord-server registered when it spawned it (brokersrv). A Linux app never matches. */
static int focus_is_lord_app(void) {
    pid_t pid = 0;
    uid_t uid;
    gid_t gid;
    if (!key_focus || !key_focus->client) return 0;
    wl_client_get_credentials(key_focus->client, &pid, &uid, &gid);
    return brokersrv_app_of_pid((int)pid) != NULL;
}

/* ❖ shortcuts that stay with LordOS even when an isolated app has the keyboard: lock (❖L, ❖⌃Q),
 * quit (❖Q), search and keyboard layout (❖Space, ❖⌥Space), clipboard history (❖V, ❖⇧V), emoji
 * (❖.), window switching (❖Tab, ❖`), screenshots (❖⇧3/4/5) and ❖Esc. */
static int system_meta_key(int code, const KeyInfo *k) {
    switch (code) {
    case KEY_L: case KEY_Q: case KEY_SPACE: case KEY_V: case KEY_DOT: case KEY_TAB: case KEY_GRAVE: case KEY_ESC:
        return 1;
    case KEY_3: case KEY_4: case KEY_5:
        return k->shift;
    default:
        return code >= KEY_F1 && code <= KEY_F12;
    }
}

/* Keys the shell keeps (keygrab.c) and the ❖ → Ctrl of Flow. grabbed[code]: its press went to
 * the shell, so its release does too. remapped[code]: its press went to the app as Ctrl+key.
 * grab_hold: the modifier of a switcher in progress; until it is released every key is the shell's,
 * while modifiers still reach the app too, so it never keeps one stuck. */
#define KEY_SLOTS 256
static unsigned char grabbed[KEY_SLOTS], remapped[KEY_SLOTS];
static unsigned grab_hold;
static int focus_terminal;

void wl_focus_terminal(int on) { focus_terminal = !!on; }

static int is_modifier_key(int code) {
    return code == KEY_LEFTSHIFT || code == KEY_RIGHTSHIFT || code == KEY_LEFTCTRL || code == KEY_RIGHTCTRL ||
           code == KEY_LEFTALT || code == KEY_RIGHTALT || code == KEY_LEFTMETA || code == KEY_RIGHTMETA;
}

/* Like wl_send_paste, for one key held down: the client repeats it on its own while Ctrl stays set.
 * Super (core modifier 6, Mod4) is taken out so the app sees plain Ctrl. As in wl_send_paste, Ctrl's own key goes down
 * with the first remapped key and up with the last one's release (synth_ctrl), for a client that follows Ctrl from its
 * keys: Android's windows get the remap (an isolated LordOS app never does, wl_key), and saw ❖C as a bare C (E-2
 * follow-up). Not when the person holds a Ctrl (the client has that press). remap_ctrl[code]: that key's press counted. */
static unsigned char remap_ctrl[KEY_SLOTS];
static int remap_ctrl_up(int code) {         /* the remapped key code is released: 1 when Ctrl's key goes up with it */
    if (code < 0 || code >= KEY_SLOTS || !remap_ctrl[code]) return 0;
    remap_ctrl[code] = 0;
    return synth_ctrl > 0 && --synth_ctrl == 0;
}
static void send_remapped(int code, int press) {
    if (!wl__input(key_focus->client, press ? DROIDAGENT_PRESS : DROIDAGENT_MOVE)) return;
    unsigned t = now_ms();
    uint32_t d, l, lk, g;
    kb_mods(&d, &l, &lk, &g);
    d &= ~(1u << 6);
    uint32_t held = d | 1u << 2 | (focus_terminal ? 1u : 0);
    int ctrl_down = 0, ctrl_up = 0;
    if (press && !(d & (1u << 2)) && code >= 0 && code < KEY_SLOTS && !remap_ctrl[code]) {
        remap_ctrl[code] = 1;
        ctrl_down = synth_ctrl++ == 0;
    } else if (!press) ctrl_up = remap_ctrl_up(code);
    uint32_t after = synth_ctrl ? held : d;  /* another remapped key still down: Ctrl stays */
    if (press) note_paste(code, held);
    struct wl_resource *kb;
    FOR_CLIENT(&keyboards, key_focus->client, kb) {
        if (ctrl_down) wl_keyboard_send_key(kb, wl_display_next_serial(dpy), t, KEY_LEFTCTRL, WL_KEYBOARD_KEY_STATE_PRESSED);
        if (press) wl_keyboard_send_modifiers(kb, wl_display_next_serial(dpy), held, l, lk, g);
        wl_keyboard_send_key(kb, input_serial(key_focus->client, press), t, (uint32_t)code,
                             press ? WL_KEYBOARD_KEY_STATE_PRESSED : WL_KEYBOARD_KEY_STATE_RELEASED);
        if (ctrl_up) wl_keyboard_send_key(kb, wl_display_next_serial(dpy), t, KEY_LEFTCTRL, WL_KEYBOARD_KEY_STATE_RELEASED);
        if (!press) wl_keyboard_send_modifiers(kb, wl_display_next_serial(dpy), after, l, lk, g);
    }
    mods_sent[0] = press ? held : after; mods_sent[1] = l; mods_sent[2] = lk; mods_sent[3] = g;
}

/* ---- zwp_keyboard_shortcuts_inhibitor_v1: VMs, remote desktops and games take LordOS's shortcuts (kbinhibit.h) ---- */

/* app: whose decision it is ("" when none can be named); never: an isolated LordOS app's or the login screen's,
 * never held whatever is saved. surf: NULL once the surface is gone (surface_gone). */
typedef struct { struct wl_resource *res; Surf *surf; char app[KBI_ID_MAX]; int never; KbiState st; } KbInhib;
static int greeter;
/* apps whose prompt is up: one per app, whatever number of its windows ask */
#define KBI_WAITING 8
static char kbi_waiting[KBI_WAITING][KBI_ID_MAX];
/* to_app[code]: its press went to an app holding the shortcuts, so its release does too (1), or it was the
 * ❖Esc that turned them off or on, whose release goes nowhere (2) */
static unsigned char to_app[KEY_SLOTS];

void wl_set_greeter(int on) { greeter = !!on; }

static void kbi_send(KbInhib *k, int what) {
    if (what == KBI_ACTIVE) zwp_keyboard_shortcuts_inhibitor_v1_send_active(k->res);
    else if (what == KBI_INACTIVE) zwp_keyboard_shortcuts_inhibitor_v1_send_inactive(k->res);
}

/* The inhibitor of the window with the keyboard, if the person allowed it (holding, or off after ❖Esc). */
static KbInhib *focus_inhibitor(void) {
    KbInhib *k = key_focus && key_focus->ksi ? wl_resource_get_user_data(key_focus->ksi) : NULL;
    return k && k->st.allowed ? k : NULL;
}

int wl_key_to_inhibitor(int code, char letter, unsigned mods) {
    KbInhib *k = dpy ? focus_inhibitor() : NULL;
    return k && kbi_route(code, letter, mods, k->st.active) != KBI_KEY_LORD;
}

static int kbi_waiting_at(const char *app) {
    for (int i = 0; i < KBI_WAITING; i++) if (kbi_waiting[i][0] && !strcmp(kbi_waiting[i], app)) return i;
    return -1;
}

/* Another live inhibitor of the same app (but k)? */
static int kbi_app_alive(const KbInhib *k) {
    for (int i = 0; i < MAX_SURF; i++) {
        KbInhib *o = surfs[i] && surfs[i]->ksi ? wl_resource_get_user_data(surfs[i]->ksi) : NULL;
        if (o && o != k && !strcmp(o->app, k->app)) return 1;
    }
    return 0;
}

static void kbi_surface_gone(struct wl_resource *ksi) {
    KbInhib *k = wl_resource_get_user_data(ksi);
    if (k) k->surf = NULL;
}

static void ksi_gone(struct wl_resource *r) {
    KbInhib *k = wl_resource_get_user_data(r);
    if (!k) return;
    if (k->surf && k->surf->ksi == r) k->surf->ksi = NULL;
    free(k);                            /* a prompt still up keeps its place: the answer goes by the app's name */
}
static void ksi_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static const struct zwp_keyboard_shortcuts_inhibitor_v1_interface ksi_impl = { .destroy = ksi_destroy };

/* A decision's name as the person reads it: the Name of the installed app whose .desktop entry runs that very
 * program (or that Flatpak app), never anything the client says; hint (a window's app_id) only says where to look
 * first. "" when no entry runs it: the shell shows the identity itself. */
void wl_shortcuts_name(const char *key, const char *hint, char *out, size_t n) {
    const char *rest = NULL;
    int kind = kbi_key_kind(key, &rest);
    if (!out || !n) return;
    out[0] = 0;
    if (kind == 'f') apps_name_of_program(NULL, rest, hint, out, n);
    else if (kind == 'p') apps_name_of_program(rest, NULL, hint, out, n);
}

static void ksim_inhibit(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *surface, struct wl_resource *seat) {
    (void)seat;                         /* one seat */
    Surf *s = wl_resource_get_user_data(surface);
    if (s && s->ksi) { wl_resource_post_error(r, ZWP_KEYBOARD_SHORTCUTS_INHIBIT_MANAGER_V1_ERROR_ALREADY_INHIBITED, "the surface already has a shortcuts inhibitor"); return; }
    KbInhib *k = calloc(1, sizeof *k);
    struct wl_resource *res = k ? wl_resource_create(c, &zwp_keyboard_shortcuts_inhibitor_v1_interface, wl_resource_get_version(r), id) : NULL;
    if (!res) { free(k); wl_client_post_no_memory(c); return; }
    k->res = res;
    k->surf = s;
    wl_resource_set_implementation(res, &ksi_impl, k, ksi_gone);
    if (!s) { k->never = 1; return; }
    s->ksi = res;
    Surf *top = toplevel_of(s);
    /* the decision goes by who the client is (checked when it connected), never by the app_id it set: any app can
     * name itself after one the person allowed. Xwayland speaks for every X11 app, so it is no one's. */
    snprintf(k->app, sizeof k->app, "%s", client_identity(c));
    int named = kbi_key_valid(k->app), isolated = app_of_client(c) != NULL || c == xwl_client;
    if (!named) k->app[0] = 0;
    int how = kbi_decide(named ? (int)perm_get(k->app, PERM_SHORTCUTS) : PERM_ASK, isolated, greeter, named);
    k->never = !named || isolated || greeter;
    if (how == KBI_GRANT) kbi_send(k, kbi_set_allowed(&k->st, 1));
    if (how != KBI_PROMPT) return;
    /* one prompt per app: another window of it that asks while it's up adds none (the shell keeps one per app too,
     * so a window that asks again after its first went away, or after a theme switch, just asks again) */
    int w = kbi_waiting_at(k->app);
    if (w >= 0 && kbi_app_alive(k)) return;
    if (w < 0) {
        static unsigned next;                                    /* unsigned and kept in range: never a negative slot */
        for (w = 0; w < KBI_WAITING && kbi_waiting[w][0]; w++) {}
        if (w == KBI_WAITING) { w = (int)next; next = (next + 1) % KBI_WAITING; }   /* full: each in turn makes room */
        snprintf(kbi_waiting[w], sizeof kbi_waiting[w], "%s", k->app);
    }
    /* the shell asks (sdk/wayland.js), showing the identity and, when an installed app's entry runs that program,
     * its name (the identity's characters need no escaping) */
    char name[160], a[380];
    wl_shortcuts_name(k->app, top->app_id, name, sizeof name);
    json_str(a, sizeof a, name);
    emit(top, "shortcuts", "{\"app\":\"%s\",\"name\":\"%s\"}", k->app, a);
}
static void ksim_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static const struct zwp_keyboard_shortcuts_inhibit_manager_v1_interface ksim_impl = { .destroy = ksim_destroy, .inhibit_shortcuts = ksim_inhibit };
static void bind_ksim(struct wl_client *c, void *data, uint32_t ver, uint32_t id) {
    (void)data;
    struct wl_resource *r = wl_resource_create(c, &zwp_keyboard_shortcuts_inhibit_manager_v1_interface, (int)ver, id);
    if (!r) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(r, &ksim_impl, NULL, NULL);
}

void wl_shortcuts_changed(void) {
    if (!dpy) return;
    for (int i = 0; i < MAX_SURF; i++) {
        KbInhib *k = surfs[i] && surfs[i]->ksi ? wl_resource_get_user_data(surfs[i]->ksi) : NULL;
        if (!k || k->never) continue;
        kbi_send(k, kbi_set_allowed(&k->st, perm_get(k->app, PERM_SHORTCUTS) == PERM_ALLOW));
    }
    wl_display_flush_clients(dpy);
}

int wl_shortcuts_answer(const char *app, int allow) {
    int w = dpy && app ? kbi_waiting_at(app) : -1;
    if (w < 0) return 0;
    kbi_waiting[w][0] = 0;
    perm_set(app, PERM_SHORTCUTS, allow ? PERM_ALLOW : PERM_DENY);
    wl_shortcuts_changed();
    return 1;
}

/* ---- xdg_toplevel_icon_manager_v1: an app's own icon for its window (wlicon.h) ----
 * Buffers are copied at add_buffer (shared memory only, square, 1…WLICON_MAX px, ARGB/XRGB8888) into lord-server's own
 * RGBA, the one closest to WLICON_WANT kept; an icon name is ignored (a name would let an app show another app's
 * icon). The shell uses the result only for a window whose app has no installed icon. */
/* The buffers given (xdg-toplevel-icon: each must outlive the icon object, else no_buffer): watched by a destroy
 * listener. The error is posted from an idle callback, never from inside the buffer's destruction (a disconnecting
 * client's objects are destroyed in any order; its icon object going first cancels it). */
#define ICON_BUFS 8
typedef struct IconObj IconObj;
typedef struct { struct wl_listener l; IconObj *o; } IconBuf;
struct IconObj {
    WlIcon *ic;
    int immutable, nbuf;
    IconBuf buf[ICON_BUFS];
    struct wl_resource *res;
    struct wl_event_source *gone_idle;
};
static void icon_no_buffer(void *data) {
    IconObj *o = data;
    o->gone_idle = NULL;
    wl_resource_post_error(o->res, XDG_TOPLEVEL_ICON_V1_ERROR_NO_BUFFER, "a buffer of the icon was destroyed before the icon");
}
static void icon_buf_gone(struct wl_listener *l, void *data) {
    (void)data;
    IconBuf *b = wl_container_of(l, b, l);
    wl_list_remove(&l->link);
    wl_list_init(&l->link);
    if (!b->o->gone_idle) b->o->gone_idle = wl_event_loop_add_idle(loop, icon_no_buffer, b->o);
}
static void icon_obj_gone(struct wl_resource *r) {
    IconObj *o = wl_resource_get_user_data(r);
    if (!o) return;
    for (int i = 0; i < o->nbuf; i++) wl_list_remove(&o->buf[i].l.link);
    if (o->gone_idle) wl_event_source_remove(o->gone_idle);
    wlicon_unref(o->ic);
    free(o);
}
static void icon_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static void icon_set_name(struct wl_client *c, struct wl_resource *r, const char *name) {
    (void)c; (void)name;
    IconObj *o = wl_resource_get_user_data(r);
    if (o && o->immutable) wl_resource_post_error(r, XDG_TOPLEVEL_ICON_V1_ERROR_IMMUTABLE, "the icon was already set");
}
static void icon_add_buffer(struct wl_client *c, struct wl_resource *r, struct wl_resource *buffer, int32_t scale) {
    (void)c;
    IconObj *o = wl_resource_get_user_data(r);
    if (!o) return;
    if (o->immutable) { wl_resource_post_error(r, XDG_TOPLEVEL_ICON_V1_ERROR_IMMUTABLE, "the icon was already set"); return; }
    struct wl_shm_buffer *b = buffer ? wl_shm_buffer_get(buffer) : NULL;
    int w = b ? wl_shm_buffer_get_width(b) : 0, h = b ? wl_shm_buffer_get_height(b) : 0;
    if (!b || w != h || w <= 0) { wl_resource_post_error(r, XDG_TOPLEVEL_ICON_V1_ERROR_INVALID_BUFFER, "not a square shared-memory buffer"); return; }
    if (o->nbuf < ICON_BUFS && !wl_resource_get_destroy_listener(buffer, icon_buf_gone)) {
        IconBuf *ib = &o->buf[o->nbuf++];
        ib->o = o;
        ib->l.notify = icon_buf_gone;
        wl_resource_add_destroy_listener(buffer, &ib->l);
    }
    uint32_t fmt = wl_shm_buffer_get_format(b);
    int stride = wl_shm_buffer_get_stride(b);
    if ((fmt != WL_SHM_FORMAT_ARGB8888 && fmt != WL_SHM_FORMAT_XRGB8888) || stride < w * 4) return;   /* not taken, no error */
    if (!wlicon_better(o->ic ? o->ic->size : 0, o->ic ? o->ic->scale : 1, w, scale)) return;
    wl_shm_buffer_begin_access(b);
    WlIcon *ic = wlicon_from_argb(wl_shm_buffer_get_data(b), w, stride, scale, fmt == WL_SHM_FORMAT_XRGB8888);
    wl_shm_buffer_end_access(b);
    if (!ic) return;                                /* past the limits (size, the total kept): not taken */
    wlicon_unref(o->ic);
    o->ic = ic;
}
static const struct xdg_toplevel_icon_v1_interface icon_impl = {
    .destroy = icon_destroy, .set_name = icon_set_name, .add_buffer = icon_add_buffer,
};
static void iconm_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static void iconm_create(struct wl_client *c, struct wl_resource *r, uint32_t id) {
    IconObj *o = calloc(1, sizeof *o);
    struct wl_resource *res = o ? wl_resource_create(c, &xdg_toplevel_icon_v1_interface, wl_resource_get_version(r), id) : NULL;
    if (!res) { free(o); wl_client_post_no_memory(c); return; }
    o->res = res;
    wl_resource_set_implementation(res, &icon_impl, o, icon_obj_gone);
}
static void iconm_set(struct wl_client *c, struct wl_resource *r, struct wl_resource *toplevel, struct wl_resource *icon) {
    (void)c; (void)r;
    Surf *s = toplevel ? wl_resource_get_user_data(toplevel) : NULL;
    IconObj *o = icon ? wl_resource_get_user_data(icon) : NULL;
    if (o) o->immutable = 1;
    if (!s || s->top != toplevel) return;
    wlicon_unref(s->p_icon);
    s->p_icon = o && o->ic ? wlicon_ref(o->ic) : NULL;     /* no pixels (or only a name): back to the default icon */
    s->p_icon_set = 1;
}
static const struct xdg_toplevel_icon_manager_v1_interface iconm_impl = { .destroy = iconm_destroy, .create_icon = iconm_create, .set_icon = iconm_set };
static void bind_iconm(struct wl_client *c, void *data, uint32_t ver, uint32_t id) {
    (void)data;
    struct wl_resource *r = wl_resource_create(c, &xdg_toplevel_icon_manager_v1_interface, (int)ver, id);
    if (!r) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(r, &iconm_impl, NULL, NULL);
    xdg_toplevel_icon_manager_v1_send_icon_size(r, 64);       /* the sizes the Dock draws at (54 to 86 px, 2x displays) */
    xdg_toplevel_icon_manager_v1_send_icon_size(r, 128);
    xdg_toplevel_icon_manager_v1_send_done(r);
}

/* The window's own icon (RGBA, side × side), or NULL: for lord.wayland.icon. */
const uint8_t *wl_window_icon(int id, int *side) {
    Surf *s = find(id);
    if (!s || !s->icon) return NULL;
    *side = s->icon->size;
    return s->icon->rgba;
}

/* ---- ext_idle_notifier_v1: told when the person is away, with their permission (idlenotify.h) ---- */
typedef struct {
    struct wl_resource *res;
    struct wl_list link;
    IdnState st;
    char app[KBI_ID_MAX];               /* whose decision: an isolated app's id or a checked identity ("" none) */
    int never, allowed;
} IdleN;
static struct wl_list idle_notes;
#define IDN_WAITING 8
static char idn_waiting[IDN_WAITING][KBI_ID_MAX];   /* apps the shell is asking ("idle" prompt), one slot each */
static int idn_waiting_at(const char *app) {
    for (int i = 0; app[0] && i < IDN_WAITING; i++) if (!strcmp(idn_waiting[i], app)) return i;
    return -1;
}
static void idn_gone(struct wl_resource *r) {
    IdleN *n = wl_resource_get_user_data(r);
    if (!n) return;
    wl_list_remove(&n->link);
    free(n);
}
static void idn_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static const struct ext_idle_notification_v1_interface idn_impl = { .destroy = idn_destroy };
static void idnm_get(struct wl_client *c, struct wl_resource *r, uint32_t id, uint32_t timeout, struct wl_resource *seat) {
    (void)seat;                         /* one seat */
    IdleN *n = calloc(1, sizeof *n);
    struct wl_resource *res = n ? wl_resource_create(c, &ext_idle_notification_v1_interface, wl_resource_get_version(r), id) : NULL;
    if (!res) { free(n); wl_client_post_no_memory(c); return; }
    n->res = res;
    n->st.timeout_ms = (double)timeout;
    wl_list_insert(&idle_notes, &n->link);
    wl_resource_set_implementation(res, &idn_impl, n, idn_gone);
    /* whose: an isolated LordOS app by its id, any other client by who lord-server checked it is, never by an app_id it
     * set; Xwayland speaks for every X11 app, so it is no one's */
    const char *iso = app_of_client(c);
    snprintf(n->app, sizeof n->app, "%s", iso ? iso : client_identity(c));
    int named = iso ? lpk_valid_id(n->app) : kbi_key_valid(n->app);
    if (!named) n->app[0] = 0;
    int how = idn_decide(named ? (int)perm_get(n->app, PERM_IDLE) : PERM_ASK, c == xwl_client, greeter, named);
    n->never = how == IDN_NEVER && (!named || c == xwl_client || greeter);
    n->allowed = how == IDN_GRANT;
    if (how != IDN_PROMPT || idn_waiting_at(n->app) >= 0) return;     /* one prompt per app */
    static unsigned next;
    int w;
    for (w = 0; w < IDN_WAITING && idn_waiting[w][0]; w++) {}
    if (w == IDN_WAITING) { w = (int)next; next = (next + 1) % IDN_WAITING; }
    snprintf(idn_waiting[w], sizeof idn_waiting[w], "%s", n->app);
    /* the shell asks (sdk/wayland.js); the name is an installed app's whose entry runs that program, never the client's */
    char name[128] = "", a[300], json[600];
    if (!iso) wl_shortcuts_name(n->app, "", name, sizeof name);
    json_str(a, sizeof a, name);
    snprintf(json, sizeof json, "{\"app\":\"%s\",\"name\":\"%s\",\"lpk\":%s}", n->app, a, iso ? "true" : "false");
    emit_id(0, "idlenotify", json);
}
static void idnm_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static const struct ext_idle_notifier_v1_interface idnm_impl = { .destroy = idnm_destroy, .get_idle_notification = idnm_get };
static void bind_idnm(struct wl_client *c, void *data, uint32_t ver, uint32_t id) {
    (void)data;
    struct wl_resource *r = wl_resource_create(c, &ext_idle_notifier_v1_interface, (int)ver, id);
    if (!r) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(r, &idnm_impl, NULL, NULL);
}

/* An "idle" decision changed (asked, or changed in Settings → Privacy): the app's notifications follow it. */
void wl_idle_changed(void) {
    if (!dpy) return;
    IdleN *n;
    wl_list_for_each(n, &idle_notes, link) if (!n->never && n->app[0]) n->allowed = perm_get(n->app, PERM_IDLE) == PERM_ALLOW;
}

int wl_idle_answer(const char *app, int allow) {
    int w = dpy && app ? idn_waiting_at(app) : -1;
    if (w < 0) return 0;
    idn_waiting[w][0] = 0;
    perm_set(app, PERM_IDLE, allow ? PERM_ALLOW : PERM_DENY);
    wl_idle_changed();
    return 1;
}

/* Every pass of the main loop: last = lord-server's last activity (display.c, idle inhibitors included). Sends what is
 * due; the ms until the next one, or -1. */
int wl_toplevels(WlTopInfo *out, int max) {
    int n = 0;
    for (int i = 0; i < MAX_SURF && n < max; i++) {
        Surf *s = surfs[i];
        if (!s || !s->top || !s->xdg || s->xw) continue;
        pid_t pid = 0;
        wl_client_get_credentials(wl_resource_get_client(s->top), &pid, NULL, NULL);
        if (pid <= 1) continue;
        out[n].pid = (int)pid;
        out[n].hidden = s->xmin || s->parked || s->covered;
        n++;
    }
    return n;
}

double wl_idle_tick(double last, double now) {
    if (!dpy) return -1;
    double wait = -1;
    int sent = 0;
    IdleN *n;
    wl_list_for_each(n, &idle_notes, link) {
        int ev = idn_step(&n->st, n->allowed && !n->never, last, now, &wait);
        if (ev == IDN_IDLED) ext_idle_notification_v1_send_idled(n->res);
        else if (ev == IDN_RESUMED) ext_idle_notification_v1_send_resumed(n->res);
        sent |= ev != IDN_NONE;
    }
    if (sent) wl_display_flush_clients(dpy);
    return wait;
}

int wl_key(int code, int value, const KeyInfo *k) {
    if (!dpy) return 0;
    unsigned char *was_grabbed = code >= 0 && code < KEY_SLOTS ? &grabbed[code] : NULL;
    unsigned char *was_remapped = code >= 0 && code < KEY_SLOTS ? &remapped[code] : NULL;
    unsigned char *was_to_app = code >= 0 && code < KEY_SLOTS ? &to_app[code] : NULL;
    unsigned mods = (k->shift ? KG_SHIFT : 0u) | (k->ctrl ? KG_CTRL : 0u) | (k->alt ? KG_ALT : 0u) | (k->meta ? KG_META : 0u);
    if (code == KEY_LEFTSHIFT || code == KEY_RIGHTSHIFT) { /* a Files drag over a Linux window: Shift moves */
        shift_down = value != 0;
        if (drag.on && drag.lord && drag.offer && wl_resource_get_version(drag.offer->res) >= 3)
            wl_data_offer_send_source_actions(drag.offer->res, dnd_source_actions());
        if (drag.on && drag.offer) dnd_choose(drag.offer);
        if (drag.on && drag.xtarget) xwm_dnd_motion((int)lroundf(last_x), (int)lroundf(last_y), dnd_x_want());
    }
    if (drag.on && !drag.xsrc && code == KEY_ESC) {        /* Escape cancels a drag (an X app's own takes it); LordOS still sees it for its own */
        int lord = drag.lord;
        if (value == 1) dnd_cancel();
        if (!lord) return 1;
    }
    if (was_grabbed && *was_grabbed) {
        if (!value) *was_grabbed = 0;
        return 0;
    }
    if (was_remapped && *was_remapped) {
        if (value) return 1;                    /* apps repeat on their own (repeat_info) */
        *was_remapped = 0;
        if (key_focus) send_remapped(code, 0);
        else remap_ctrl_up(code);               /* no window to tell: only the count */
        return 1;
    }
    if (was_to_app && *was_to_app) {
        if (value) return 1;                    /* apps repeat on their own (repeat_info) */
        int app = *was_to_app == 1;
        *was_to_app = 0;
        if (app && key_focus) send_key_to_focus(code, 0);
        return 1;
    }
    if (grab_hold) {
        if (!(mods & grab_hold)) grab_hold = 0;
        if (is_modifier_key(code)) { if (key_focus && value != 2) send_key_to_focus(code, value); }
        else if (value && was_grabbed) *was_grabbed = 1;
        else if (!value && key_focus) send_key_to_focus(code, 0);   /* pressed before the switcher opened */
        return 0;
    }
    /* the shell asked for no window while a prompt mounted (its nodes had no box yet, so the fullscreen window kept the
     * keys): the prompt drawn over it holds them from this key on */
    if (focus_none && fs_surf && key_focus == fs_surf && paint_safety_prompt()) wl_set_focus(0);
    if (fs_takes_keys(key_focus)) wl_set_focus(fs_surf->id);   /* not a window it hides (fsfocus.h) */
    /* An app holding the shortcuts gets every key but the few kbi_route keeps; ❖Esc turns that off, and with it
     * a locked pointer and fullscreen, so everything is LordOS's again; pressed again it holds again. */
    KbInhib *ki = value == 1 && was_to_app ? focus_inhibitor() : NULL;
    if (ki) {
        int to = kbi_route(code, keygrab_letter(code, k->base), mods, ki->st.active);
        if (to == KBI_KEY_TOGGLE) {
            int what = kbi_toggle(&ki->st);
            kbi_send(ki, what);
            if (what == KBI_INACTIVE && wl_pointer_locked()) constraint_escape();
            if (what == KBI_INACTIVE && fs_surf) leave_fullscreen(fs_surf);
            *was_to_app = 2;
            return 2;
        }
        if (to == KBI_KEY_APP) {
            *was_to_app = 1;
            send_key_to_focus(code, 1);
            return 1;
        }
    }
    if (k->meta && code == KEY_ESC && !k->alt && (fs_surf || wl_pointer_locked())) {   /* ❖Esc exits; the shell learns ❖ was not alone */
        if (value != 1) return 1;
        if (wl_pointer_locked()) constraint_escape();
        if (fs_surf) leave_fullscreen(fs_surf);
        return 2;
    }
    if (!key_focus) return 0;
    if (value == 1 && was_grabbed) {
        char letter = keygrab_letter(code, k->base);
        int how = keygrab_match(code, letter, mods);
        /* an Android app's window (its client's security context, never its app id) or one of LordOS's own isolated apps
         * (`--app <id>`, known by its broker connection): F4, the launcher, stays LordOS's. ws240 e2e: with Reminders or
         * Calendar in front (session restored, or the window the keyboard went back to after Settings closed) F4 went
         * to the app, which has no F4, and the launcher didn't open. */
        if (how == KG_PASS) how = keygrab_match_ours(code, letter, mods, droid_client(key_focus->client), focus_is_lord_app());
        if (how == KG_HOLD && fs_surf && fs_surf->content) how = KG_PASS;   /* presented above the switcher */
        if (how != KG_PASS) {
            *was_grabbed = 1;
            if (how == KG_HOLD) grab_hold = mods & (KG_ALT | KG_META);
            return 0;
        }
        if (keygrab_is_remap(letter, mods) && !focus_is_lord_app()) {
            *was_remapped = 1;
            send_remapped(code, 1);
            return 2;
        }
    }
    int super = code == KEY_LEFTMETA || code == KEY_RIGHTMETA;
    if (k->meta || super) {
        /* ❖ + key: LordOS shortcuts. An isolated LordOS app also gets the ones that are not the
         * system's (❖N, ❖C, ❖A, ❖W…), with the ❖ key itself so it knows the modifier, as an app in
         * the theme would; the theme still sees them (it tracks ❖ pressed alone). A Linux app only
         * gets the release of ❖, as before. */
        if (value != 2 && (focus_is_lord_app() ? super || !system_meta_key(code, k) : super && !value)) send_key_to_focus(code, value);
        return 0;
    }
    if (keygrab_system_key(code)) return 0;
    if (value == 2) return 1;                   /* apps repeat on their own (repeat_info) */
    send_key_to_focus(code, value);
    return 1;
}

/* ---- zwp_linux_dmabuf_v1 (v4): apps' GPU buffers ---- */

typedef struct { int fd[4]; uint32_t off[4], stride[4]; uint64_t mod; int set[4], used, nset; } Params;

static void dmabuf_buffer_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static const struct wl_buffer_interface dmabuf_buffer_impl = { .destroy = dmabuf_buffer_destroy };
static void dmabuf_buffer_gone(struct wl_resource *r) {
    Dmabuf *d = wl_resource_get_user_data(r);
    if (!d) return;
    d->res = NULL;
    dm_unref(d);
}

static void params_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static void params_gone(struct wl_resource *r) {
    Params *p = wl_resource_get_user_data(r);
    if (!p) return;
    for (int i = 0; i < 4; i++) if (p->set[i]) { close(p->fd[i]); wlfds_dmabuf_release(wl_resource_get_client(r), 1); }
    free(p);
}

static void params_add(struct wl_client *c, struct wl_resource *r, int32_t fd, uint32_t idx, uint32_t off, uint32_t stride,
                       uint32_t mod_hi, uint32_t mod_lo) {
    Params *p = wl_resource_get_user_data(r);
    if (p->used) { close(fd); wl_resource_post_error(r, ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_ALREADY_USED, "already used"); return; }
    if (idx >= 4) { close(fd); wl_resource_post_error(r, ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_PLANE_IDX, "invalid plane"); return; }
    if (p->set[idx]) { close(fd); wl_resource_post_error(r, ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_PLANE_SET, "repeated plane"); return; }
    uint64_t mod = (uint64_t)mod_hi << 32 | mod_lo;
    /* version 5: every plane with the same modifier (a mix was taken as the last plane's before) */
    if (p->nset && mod != p->mod && wl_resource_get_version(r) >= 5) {
        close(fd);
        wl_resource_post_error(r, ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_INVALID_FORMAT, "planes with different modifiers");
        return;
    }
    /* the planes a client holds, in parameter sets and in buffers, are bounded (wlfds.h) */
    if (wlfds_dmabuf_hold(c, 1)) { close(fd); wl_client_post_no_memory(c); return; }
    p->nset++;
    p->fd[idx] = fd;
    p->off[idx] = off;
    p->stride[idx] = stride;
    p->mod = mod;
    p->set[idx] = 1;
}

/* Can we show it? On GPU, it must import as an EGLImage; on CPU, it must be linear and mappable. */
static int gpu_format_known(const GpuDmabuf *g);
static unsigned droid_refused;           /* Android's buffers this card's driver couldn't import, since lord-server started */
unsigned wl_droid_refused(void) { return droid_refused; }
static int dmabuf_usable(Dmabuf *d) {
    if (dm_tex(d)) return 1;
    /* no GPU, or a dmabuf EGL does not import (for example udmabuf with a driver that does not
     * accept it): if it is linear it is mapped and copied, as in the CPU path. Off the GPU, a
     * format the last GPU context imported is accepted too (an app may still be allocating with
     * the old feedback): it is held and imported once the GPU is back. */
    if (dm_linear(d) || (!gpu_active() && (dm_rd(d) || gpu_format_known(&d->d)))) return 1;
    /* Android's composer (droidbuf.h): a refusal ends its connection, and with it every Android window. A layer in another
     * format than the four it is told of (a video, a 16-bit game) that can't be shown now stays empty instead: off the GPU
     * it is held and shown once the GPU is back. Those four are refused as anyone's and counted (wl_droid_refused): Android
     * can't be shown on this card at all, and the desktop starts it again on the processor (docs/ANDROID-GPU.md) */
    if (!d->droid || droidbuf_rgb32(d->d.fourcc)) return 0;
    static uint32_t told[8];
    for (int i = 0; i < 8; i++) {
        if (told[i] == d->d.fourcc) break;
        if (told[i]) continue;
        told[i] = d->d.fourcc;
        fprintf(stderr, "wayland: an Android layer in format %08x (%dx%d, modifier %llx) can't be shown %s: left empty\n", d->d.fourcc, d->d.width,
                d->d.height, (unsigned long long)d->d.modifier, gpu_active() ? "on this card" : "without the GPU");
        break;
    }
    return 1;
}

/* A dmabuf refused because the desktop is composed on the CPU (#291): the app that made it on its GPU usually stops on
 * the protocol error ("could not import"). The import isn't changed; the shell is told once per session, with why the
 * GPU path didn't start, the card's kernel driver and NVIDIA's driver version when its module is loaded, and decides
 * whether to say so (sdk/gpureport.js importNotice: NVIDIA's driver whose GPU surface couldn't be made). */
static void import_refused_cpu(const GpuDmabuf *g) {
    static int told;
    if (told) return;
    told = 1;
    GpuInfo gi;
    gpu_info(&gi);
    char ver[32] = "";
    FILE *f = fopen("/sys/module/nvidia/version", "re");
    if (f) {
        if (!fgets(ver, sizeof ver, f)) ver[0] = 0;
        fclose(f);
    }
    for (char *q = ver; *q; q++) if (!((*q >= '0' && *q <= '9') || *q == '.')) { *q = 0; break; }
    char why[24], drv[40], json[200];
    json_str(why, sizeof why, gi.why ? gi.why : "");
    json_str(drv, sizeof drv, gi.driver ? gi.driver : "");
    snprintf(json, sizeof json, "{\"why\":\"%s\",\"driver\":\"%s\",\"nvidia\":\"%s\",\"fourcc\":%u,\"modifier\":\"0x%llx\"}",
             why, drv, ver, g->fourcc, (unsigned long long)g->modifier);
    fprintf(stderr, "wayland: a GPU buffer refused on the CPU path (%s, driver %s%s%s): GPU apps may stop (#291)\n",
            gi.why ? gi.why : "", gi.driver ? gi.driver : "", ver[0] ? " " : "", ver);
    emit_id(0, "importrefused", json);
}

static void params_create_common(struct wl_client *c, struct wl_resource *r, uint32_t buffer_id, int32_t w, int32_t h,
                                 uint32_t format, uint32_t flags) {
    Params *p = wl_resource_get_user_data(r);
    if (p->used) { wl_resource_post_error(r, ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_ALREADY_USED, "already used"); return; }
    p->used = 1;
    int n = 0;
    while (n < 4 && p->set[n]) n++;
    for (int i = n; i < 4; i++)
        if (p->set[i]) { wl_resource_post_error(r, ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_INCOMPLETE, "skipped planes"); return; }
    if (!n || w <= 0 || h <= 0 || w > 16384 || h > 16384) {
        wl_resource_post_error(r, n ? ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_INVALID_DIMENSIONS : ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_INCOMPLETE, "invalid buffer");
        return;
    }
    /* out_of_bounds (as wlroots): each plane's offset and one row inside its dmabuf, and the first plane's rows
     * (the others may be subsampled); skipped where the kernel can't tell a dmabuf's size */
    for (int i = 0; i < n; i++) {
        if ((uint64_t)p->off[i] + p->stride[i] > UINT32_MAX) {
            wl_resource_post_error(r, ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_OUT_OF_BOUNDS, "plane %d: offset + stride overflows", i);
            return;
        }
        off_t size = lseek(p->fd[i], 0, SEEK_END);
        if (size <= 0) continue;
        if ((uint64_t)p->off[i] >= (uint64_t)size || (uint64_t)p->off[i] + p->stride[i] > (uint64_t)size ||
            (i == 0 && (uint64_t)p->off[i] + (uint64_t)p->stride[i] * (uint64_t)h > (uint64_t)size)) {
            wl_resource_post_error(r, ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_OUT_OF_BOUNDS, "plane %d: offset %u, stride %u and height %d go past its %lld bytes",
                                   i, p->off[i], p->stride[i], h, (long long)size);
            return;
        }
    }
    Dmabuf *d = calloc(1, sizeof *d);
    if (!d) { wl_client_post_no_memory(c); return; }
    d->d = (GpuDmabuf){ .width = w, .height = h, .nplanes = n, .fourcc = format, .modifier = p->mod };
    for (int i = 0; i < 4; i++) d->d.fd[i] = -1;
    for (int i = 0; i < n; i++) {
        d->d.fd[i] = p->fd[i];
        d->d.offset[i] = p->off[i];
        d->d.stride[i] = p->stride[i];
        p->set[i] = 0;                          /* now they belong to the Dmabuf */
    }
    d->refs = 1;
    d->droid = droid_client(c);
    off_t bytes = d->droid ? lseek(d->d.fd[0], 0, SEEK_END) : 0;
    d->size = bytes > 0 ? (uint64_t)bytes : 0;
    d->planes = wlfds_dmabuf_keep(c);           /* counted since params_add, until dm_unref frees it */
    if (flags || !dmabuf_usable(d)) {
        if (!flags && !gpu_active()) import_refused_cpu(&d->d);
        if (d->droid) {
            /* only the card's own refusals count: off the GPU for a while says nothing about it */
            if (gpu_active() && droid_refused < 1000000) droid_refused++;
            fprintf(stderr, "wayland: Android's buffer refused %s: %dx%d format %08x modifier %llx stride %u (%u on the card so far)\n",
                    gpu_active() ? "by this card's driver" : "without the GPU", w, h, format, (unsigned long long)d->d.modifier, d->d.stride[0], droid_refused);
        }
        dm_unref(d);
        if (buffer_id) wl_resource_post_error(r, ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_INVALID_WL_BUFFER, "could not import");
        else zwp_linux_buffer_params_v1_send_failed(r);
        return;
    }
    struct wl_resource *b = wl_resource_create(c, &wl_buffer_interface, 1, buffer_id);
    if (!b) { dm_unref(d); wl_client_post_no_memory(c); return; }
    d->res = b;
    wl_resource_set_implementation(b, &dmabuf_buffer_impl, d, dmabuf_buffer_gone);
    if (!buffer_id) zwp_linux_buffer_params_v1_send_created(r, b);
}

static void params_create(struct wl_client *c, struct wl_resource *r, int32_t w, int32_t h, uint32_t format, uint32_t flags) {
    params_create_common(c, r, 0, w, h, format, flags);
}
static void params_create_immed(struct wl_client *c, struct wl_resource *r, uint32_t id, int32_t w, int32_t h, uint32_t format, uint32_t flags) {
    params_create_common(c, r, id, w, h, format, flags);
}
static const struct zwp_linux_buffer_params_v1_interface params_impl = {
    .destroy = params_destroy, .add = params_add, .create = params_create, .create_immed = params_create_immed,
};

/* Advertised formats: those EGL imports (GPU) or the linear ones that can be mapped (CPU). */
static int dmabuf_formats(GpuFormat *out, int max) {
    int n = gpu_active() ? gpu_formats(out, max) : 0;
    if (n) return n;
    static const uint32_t f[] = { DRM_FORMAT_ARGB8888, DRM_FORMAT_XRGB8888 };
    for (int i = 0; i < 2 && n + 1 < max; i++) {
        out[n++] = (GpuFormat){ f[i], DRM_FORMAT_MOD_LINEAR };
        out[n++] = (GpuFormat){ f[i], DRM_FORMAT_MOD_INVALID };
    }
    return n;
}

static void feedback_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static const struct zwp_linux_dmabuf_feedback_v1_interface feedback_impl = { .destroy = feedback_destroy };
static void feedback_gone(struct wl_resource *r) { wl_list_remove(wl_resource_get_link(r)); }

static int gpu_format_known(const GpuDmabuf *g) {
    for (int i = 0; i < ngpu_fmt; i++)
        if (gpu_fmt_cache[i].fourcc == g->fourcc && gpu_fmt_cache[i].modifier == g->modifier) return 1;
    return 0;
}

/* What the feedback says right now (formats and device), to know when it must be sent again. */
static uint64_t formats_sig(const GpuFormat *f, int n, dev_t dev) {
    uint64_t h = 1469598103934665603ull ^ (uint64_t)dev;
    for (int i = 0; i < n; i++) {
        h = (h ^ f[i].fourcc) * 1099511628211ull;
        h = (h ^ f[i].modifier) * 1099511628211ull;
    }
    return h;
}

static dev_t feedback_dev(void) {
    dev_t dev = drm_dev;
    if (gpu_active()) gpu_device(&dev);
    return dev;
}

static void send_feedback(struct wl_resource *fb) {
    GpuFormat f[256];
    int n = dmabuf_formats(f, 256);
    feedback_sig = formats_sig(f, n, feedback_dev());
    size_t size = (size_t)n * 16;
    int fd = memfd_create("lord-dmabuf-formats", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (fd < 0 || ftruncate(fd, (off_t)size)) { if (fd >= 0) close(fd); return; }
    uint8_t *m = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (m == MAP_FAILED) { close(fd); return; }
    for (int i = 0; i < n; i++) {
        memcpy(m + i * 16, &f[i].fourcc, 4);
        memset(m + i * 16 + 4, 0, 4);
        memcpy(m + i * 16 + 8, &f[i].modifier, 8);
    }
    munmap(m, size);
    fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE | F_SEAL_SEAL);
    zwp_linux_dmabuf_feedback_v1_send_format_table(fb, fd, (uint32_t)size);
    close(fd);
    dev_t dev = feedback_dev();
    struct wl_array devs, idx;
    wl_array_init(&devs);
    dev_t *dp = wl_array_add(&devs, sizeof dev);
    if (dp) *dp = dev;
    zwp_linux_dmabuf_feedback_v1_send_main_device(fb, &devs);
    zwp_linux_dmabuf_feedback_v1_send_tranche_target_device(fb, &devs);
    wl_array_init(&idx);
    for (int i = 0; i < n; i++) { uint16_t *ip = wl_array_add(&idx, sizeof *ip); if (ip) *ip = (uint16_t)i; }
    zwp_linux_dmabuf_feedback_v1_send_tranche_formats(fb, &idx);
    zwp_linux_dmabuf_feedback_v1_send_tranche_flags(fb, 0);
    zwp_linux_dmabuf_feedback_v1_send_tranche_done(fb);
    zwp_linux_dmabuf_feedback_v1_send_done(fb);
    wl_array_release(&devs);
    wl_array_release(&idx);
}

static void dmabuf_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static void dmabuf_create_params(struct wl_client *c, struct wl_resource *r, uint32_t id) {
    Params *p = calloc(1, sizeof *p);
    struct wl_resource *res = p ? wl_resource_create(c, &zwp_linux_buffer_params_v1_interface, wl_resource_get_version(r), id) : NULL;
    if (!res) { free(p); wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(res, &params_impl, p, params_gone);
}
static void dmabuf_get_feedback(struct wl_client *c, struct wl_resource *r, uint32_t id) {
    struct wl_resource *fb = wl_resource_create(c, &zwp_linux_dmabuf_feedback_v1_interface, wl_resource_get_version(r), id);
    if (!fb) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(fb, &feedback_impl, NULL, feedback_gone);
    wl_list_insert(&feedbacks, wl_resource_get_link(fb));
    send_feedback(fb);
}
static void dmabuf_get_surface_feedback(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *surface) {
    (void)surface;
    dmabuf_get_feedback(c, r, id);
}
static const struct zwp_linux_dmabuf_v1_interface dmabuf_impl = {
    .destroy = dmabuf_destroy, .create_params = dmabuf_create_params,
    .get_default_feedback = dmabuf_get_feedback, .get_surface_feedback = dmabuf_get_surface_feedback,
};

static void bind_dmabuf(struct wl_client *c, void *data, uint32_t ver, uint32_t id) {
    (void)data;
    struct wl_resource *r = wl_resource_create(c, &zwp_linux_dmabuf_v1_interface, (int)ver, id);
    if (!r) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(r, &dmabuf_impl, NULL, NULL);
    if (ver >= 4) return;                       /* v4: formats go through the feedback */
    GpuFormat f[256];
    int n = dmabuf_formats(f, 256);
    for (int i = 0; i < n; i++) {
        int seen = 0;
        for (int j = 0; j < i; j++) if (f[j].fourcc == f[i].fourcc) seen = 1;
        if (ver < 3) { if (!seen) zwp_linux_dmabuf_v1_send_format(r, f[i].fourcc); }
        else zwp_linux_dmabuf_v1_send_modifier(r, f[i].fourcc, (uint32_t)(f[i].modifier >> 32), (uint32_t)f[i].modifier);
    }
}

void wl_set_drm_device(dev_t dev) { drm_dev = dev; }

/* ---- GPU context re-created (docs/GPU.md, "When the GPU context is re-created") ---- */

/* The GPU is going away (gpu_shutdown, its context still current): every window showing a dmabuf
 * keeps its last good frame as pixels for the CPU path, and textures are freed while they still can be. */
static void wl_gpu_lost(void) {
    for (int i = 0; i < MAX_SURF; i++) {
        Surf *s = surfs[i];
        if (!s) continue;
        Dmabuf *d = s->dmabuf;
        if (d && gpu_tex_current(d->tex)) {
            int w = d->d.width, h = d->d.height;
            uint32_t *px = w <= 8192 && h <= 8192 ? malloc((size_t)w * (size_t)h * 4) : NULL;
            if (px && gpu_tex_read(d->tex, px, w, h) == 0) {
                upright(&px, &w, &h, s->tf);
                free(s->px);
                s->px = px;
                s->w = w;
                s->h = h;
                s->tf_px = s->tf;
            } else {
                free(px);
                if (map_linear(s, d)) { free(s->px); s->px = NULL; }
            }
        }
        if (d) { gpu_tex_free(d->tex); d->tex = NULL; }
        gpu_tex_free(s->tex);
        s->tex = NULL;
        s->tex_dirty = s->tex_full = 1;
    }
}

/* The switch is done (GPU → CPU or a new GPU context): held buffers are imported again, pixel
 * textures re-uploaded, everything is repainted and the dmabuf feedback is re-sent if the formats
 * or the device changed, so apps reallocate buffers the new path can use. */
static void wl_gpu_changed(void) {
    if (!dpy) return;
    if (gpu_active()) ngpu_fmt = gpu_formats(gpu_fmt_cache, 256);
    for (int i = 0; i < MAX_SURF; i++) {
        Surf *s = surfs[i];
        if (!s) continue;
        if (s->dmabuf && wlcolor_conv(s->res)) {           /* converted: read back once the GPU is here (wlcolor.h) */
            Dmabuf *d = s->dmabuf;
            if (dm_read_converted(s, d, wlcolor_conv(s->res)) == 0) { s->dmabuf = NULL; queue_release(d, &s->rel); apply_viewport(s); }
            else if (dm_cpu_read(s, d) == 0) { color_convert(s, wlcolor_conv(s->res)); s->dmabuf = NULL; queue_release(d, &s->rel); apply_viewport(s); }
        } else if (s->dmabuf && !gpu_active() && dm_cpu_read(s, s->dmabuf) == 0) {
            /* now off the GPU: the buffer held on screen is read back and goes back to its app, which keeps drawing (#398) */
            Dmabuf *d = s->dmabuf;
            s->dmabuf = NULL;
            queue_release(d, &s->rel);
            apply_viewport(s);
        } else if (s->dmabuf && dm_tex(s->dmabuf)) {
            const GpuDmabuf *g = &s->dmabuf->d;
            s->w = g->width;
            s->h = g->height;
            s->opaque = droidbuf_opaque(g->fourcc);
            s->content = 1;
            free(s->px);
            s->px = NULL;
            apply_viewport(s);
        }
        s->tex_dirty = s->tex_full = 1;
        s->dmg_full = 1;
        if (s->node) damage_node(s);
    }
    new_on(OUTPICK_ALL);
    ui.dirty = 1;
    damage_add((Box){ 0, 0, ui.width, ui.height });
    bgeffect_caps_changed();            /* blur behind windows is drawn only off the GPU (bgeffect.c) */
    GpuFormat f[256];
    int n = dmabuf_formats(f, 256);
    if (formats_sig(f, n, feedback_dev()) != feedback_sig) {
        struct wl_resource *fb;
        int sent = 0;
        wl_resource_for_each(fb, &feedbacks) { send_feedback(fb); sent++; }
        if (sent) fprintf(stderr, "wayland: dmabuf feedback sent again (%s formats) to %d object(s)\n", gpu_active() ? "GPU" : "CPU", sent);
    }
}

/* ---- wp_presentation: when each frame was seen ---- */

static void pres_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static void feedback_link_gone(struct wl_resource *r) { wl_list_remove(wl_resource_get_link(r)); }
static void pres_feedback(struct wl_client *c, struct wl_resource *r, struct wl_resource *surface, uint32_t id) {
    (void)r;
    Surf *s = wl_resource_get_user_data(surface);
    struct wl_resource *fb = wl_resource_create(c, &wp_presentation_feedback_interface, wl_resource_get_version(r), id);
    if (!fb) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(fb, NULL, NULL, feedback_link_gone);
    wl_list_insert(s->p_feedback.prev, wl_resource_get_link(fb));
}
static const struct wp_presentation_interface presentation_impl = { .destroy = pres_destroy, .feedback = pres_feedback };
static void bind_presentation(struct wl_client *c, void *data, uint32_t ver, uint32_t id) {
    (void)data;
    struct wl_resource *r = wl_resource_create(c, &wp_presentation_interface, (int)ver, id);
    if (!r) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(r, &presentation_impl, NULL, NULL);
    wp_presentation_send_clock_id(r, CLOCK_MONOTONIC);
}

/* The flip finished (main.c, with the KMS time and vblank number). */
void wl_presented(int key, int main_key, uint64_t ns, unsigned seq, unsigned refresh_ns) {
    if (!dpy) return;
    /* a torn flip (tearing-control, wl_try_scanout) was shown when it completed, not at a vblank: no vsync in its
     * feedback, and the display's vblank grid (fifo, commit timing) stays the last vsync'd one's */
    int torn = gpu_flip_torn();
    if (!torn) wlt_clock_set(key, ns, refresh_ns);
    uint32_t kind = torn ? WP_PRESENTATION_FEEDBACK_KIND_HW_COMPLETION
                         : WP_PRESENTATION_FEEDBACK_KIND_VSYNC | WP_PRESENTATION_FEEDBACK_KIND_HW_CLOCK |
                           WP_PRESENTATION_FEEDBACK_KIND_HW_COMPLETION;
    for (int i = 0; i < MAX_SURF; i++) {
        Surf *s = surfs[i];
        if (!s || wl_list_empty(&s->sent_feedback) || !outpick_presents(slot_key(s->fslot), key, main_key)) continue;
        /* back-pressure (wl_frame_done): its client is not reading, so the rest is presented at a next flip */
        int force = hold_full(s);
        struct wl_resource *fb, *tmp;
        wl_resource_for_each_safe(fb, tmp, &s->sent_feedback) {
            if (!force && client_backed(s)) { bp_hold(s); break; }
            struct wl_resource *o;
            for (int k = 0; k < OUT_MAX; k++)          /* the displays it is on (the main one if none) */
                if (oslots[k].used && ((s->outmask >> k & 1) || (!s->outmask && k == out_main)))
                    FOR_CLIENT(&oslots[k].res, s->client, o) wp_presentation_feedback_send_sync_output(fb, o);
            uint64_t sec = ns / 1000000000ull;
            wp_presentation_feedback_send_presented(fb, (uint32_t)(sec >> 32), (uint32_t)sec, (uint32_t)(ns % 1000000000ull),
                                                    refresh_ns, 0, seq, kind);
            wl_resource_destroy(fb);
        }
    }
}

/* ---- wp_viewporter: crop and scale of a surface ---- */

static void vp_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static void vp_gone(struct wl_resource *r) {
    Surf *s = wl_resource_get_user_data(r);
    if (!s) return;
    s->viewport = NULL;
    s->p_vsw = -1;
    s->p_vdw = s->p_vdh = 0;
    s->p_vp = 1;
}
static void vp_source(struct wl_client *c, struct wl_resource *r, wl_fixed_t x, wl_fixed_t y, wl_fixed_t w, wl_fixed_t h) {
    (void)c;
    Surf *s = wl_resource_get_user_data(r);
    if (!s) { wl_resource_post_error(r, WP_VIEWPORT_ERROR_NO_SURFACE, "no surface"); return; }
    if (w == wl_fixed_from_int(-1)) { s->p_vsw = -1; s->p_vp = 1; return; }
    if (x < 0 || y < 0 || w <= 0 || h <= 0) { wl_resource_post_error(r, WP_VIEWPORT_ERROR_BAD_VALUE, "invalid source rectangle"); return; }
    s->p_vsx = (float)wl_fixed_to_double(x);
    s->p_vsy = (float)wl_fixed_to_double(y);
    s->p_vsw = (float)wl_fixed_to_double(w);
    s->p_vsh = (float)wl_fixed_to_double(h);
    s->p_vp = 1;
}
static void vp_destination(struct wl_client *c, struct wl_resource *r, int32_t w, int32_t h) {
    (void)c;
    Surf *s = wl_resource_get_user_data(r);
    if (!s) { wl_resource_post_error(r, WP_VIEWPORT_ERROR_NO_SURFACE, "no surface"); return; }
    if ((w == -1 && h == -1)) { s->p_vdw = s->p_vdh = 0; s->p_vp = 1; return; }
    if (w <= 0 || h <= 0) { wl_resource_post_error(r, WP_VIEWPORT_ERROR_BAD_VALUE, "invalid destination"); return; }
    s->p_vdw = w;
    s->p_vdh = h;
    s->p_vp = 1;
}
static const struct wp_viewport_interface viewport_impl = { .destroy = vp_destroy, .set_source = vp_source, .set_destination = vp_destination };
static void vpr_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static void vpr_get(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *surface) {
    Surf *s = wl_resource_get_user_data(surface);
    if (s->viewport) { wl_resource_post_error(r, WP_VIEWPORTER_ERROR_VIEWPORT_EXISTS, "already has a viewport"); return; }
    struct wl_resource *v = wl_resource_create(c, &wp_viewport_interface, 1, id);
    if (!v) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(v, &viewport_impl, s, vp_gone);
    s->viewport = v;
}
static const struct wp_viewporter_interface viewporter_impl = { .destroy = vpr_destroy, .get_viewport = vpr_get };
static void bind_viewporter(struct wl_client *c, void *data, uint32_t ver, uint32_t id) {
    (void)data;
    struct wl_resource *r = wl_resource_create(c, &wp_viewporter_interface, (int)ver, id);
    if (!r) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(r, &viewporter_impl, NULL, NULL);
}

/* ---- zwp_relative_pointer_v1 and zwp_pointer_constraints_v1 (games with a captured mouse) ---- */

static void relp_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static const struct zwp_relative_pointer_v1_interface relp_impl = { .destroy = relp_destroy };
static void relm_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static void relm_get(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *pointer) {
    (void)pointer;
    struct wl_resource *rp = wl_resource_create(c, &zwp_relative_pointer_v1_interface, wl_resource_get_version(r), id);
    if (!rp) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(rp, &relp_impl, NULL, link_gone);
    wl_list_insert(&rel_pointers, wl_resource_get_link(rp));
}
static const struct zwp_relative_pointer_manager_v1_interface relm_impl = { .destroy = relm_destroy, .get_relative_pointer = relm_get };
static void bind_relm(struct wl_client *c, void *data, uint32_t ver, uint32_t id) {
    (void)data;
    struct wl_resource *r = wl_resource_create(c, &zwp_relative_pointer_manager_v1_interface, (int)ver, id);
    if (!r) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(r, &relm_impl, NULL, NULL);
}

/* Relative motion (no acceleration or edges): main.c sends it with every motion. */
void wl_pointer_relative(double dx, double dy) {
    if (!dpy || !pointer_focus || (dx == 0 && dy == 0) || !wl__input(pointer_focus->client, DROIDAGENT_MOVE)) return;
    if (xw_scaled(pointer_focus->client)) { dx = xws_to_xf(dx, xw_pct); dy = xws_to_xf(dy, xw_pct); }   /* X pixels, like its motion */
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    uint64_t us = (uint64_t)t.tv_sec * 1000000ull + (uint64_t)t.tv_nsec / 1000;
    struct wl_resource *rp, *p;
    int sent = 0;
    FOR_CLIENT(&rel_pointers, pointer_focus->client, rp) {
        zwp_relative_pointer_v1_send_relative_motion(rp, (uint32_t)(us >> 32), (uint32_t)us, wl_fixed_from_double(dx),
                                                     wl_fixed_from_double(dy), wl_fixed_from_double(dx), wl_fixed_from_double(dy));
        sent = 1;
    }
    if (sent) FOR_CLIENT(&pointers, pointer_focus->client, p) if (wl_resource_get_version(p) >= 5) wl_pointer_send_frame(p);
}

static void constraint_send(Constraint *k, int on) {
    if (!k->res) return;
    if (k->lock) { if (on) zwp_locked_pointer_v1_send_locked(k->res); else zwp_locked_pointer_v1_send_unlocked(k->res); }
    else { if (on) zwp_confined_pointer_v1_send_confined(k->res); else zwp_confined_pointer_v1_send_unconfined(k->res); }
}

/* A point of the constrained surface (its logical coordinates) inside where the constraint holds: the surface, its
 * input region and the constraint's region (all in the surface's own pixels, X pixels for an X window) */
static int cons_inside(const Constraint *k, float lx, float ly) {
    const Surf *s = k->surf;
    if (!s || lx < 0 || ly < 0 || lx >= s->lw || ly >= s->lh) return 0;
    float rx = lx, ry = ly;
    if (xw_scaled(s->client)) { rx = (float)xws_to_xf(lx, xw_pct); ry = (float)xws_to_xf(ly, xw_pct); }
    if (s->has_input && !wlrgn_has(&s->input, rx, ry)) return 0;
    return !k->has_region || wlrgn_has(&k->region, rx, ry);
}

/* Holds while the pointer is on its surface (inside the region) and the keyboard on its app (ptrlock.h). */
static void constraint_update(void) {
    Constraint *k = constraint;
    if (!k || !k->surf) return;
    Surf *top = pointer_focus;
    int on = top && (top == k->surf || top->parent == k->surf);
    float ox, oy;
    /* activated only from inside its region; once active, the region doesn't end it (a lock keeps the pointer still,
     * a confinement keeps it inside) */
    if (on && !k->active && origin(k->surf, &ox, &oy) && !cons_inside(k, last_x - ox, last_y - oy)) on = 0;
    int kb = key_focus && key_focus->client == k->surf->client;
    int what = ptrlock_step(&k->active, &k->spent, k->oneshot, on, kb);
    if (what == PTRLOCK_SAME) return;
    constraint_send(k, what == PTRLOCK_ON);
    cursor_gen++;
}

/* ❖Esc: the way out that doesn't depend on the app. */
static void constraint_escape(void) {
    Constraint *k = constraint;
    if (!k || ptrlock_escape(&k->active, &k->spent) == PTRLOCK_SAME) return;
    constraint_send(k, 0);
    cursor_gen++;
}

static void cons_gone(struct wl_resource *r) {
    Constraint *k = wl_resource_get_user_data(r);
    if (!k) return;
    if (constraint == k) constraint = NULL;
    cursor_gen++;
    wlrgn_free(&k->region);
    wlrgn_free(&k->p_region);
    free(k);
}
static void cons_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static void cons_hint(struct wl_client *c, struct wl_resource *r, wl_fixed_t x, wl_fixed_t y) { (void)c; (void)r; (void)x; (void)y; }
/* set_region: a copy of the region (NULL: none, all of the surface), applied with the surface's next commit */
static void cons_region(struct wl_client *c, struct wl_resource *r, struct wl_resource *region) {
    Constraint *k = wl_resource_get_user_data(r);
    if (!k) return;
    WlRgn *g = region ? wl_resource_get_user_data(region) : NULL;
    if (g ? wlrgn_copy(&k->p_region, g) : (wlrgn_free(&k->p_region), 0)) { wl_client_post_no_memory(c); return; }
    k->p_has_region = g != NULL;
    k->p_set = 1;
}
/* The surface's commit: the pending region becomes the constraint's (surface_apply) */
static void cons_commit(Surf *s) {
    Constraint *k = constraint;
    if (!k || k->surf != s || !k->p_set) return;
    WlRgn t = k->region;
    k->region = k->p_region;
    k->p_region = t;
    k->has_region = k->p_has_region;
    k->p_set = 0;
    constraint_update();
}
static const struct zwp_locked_pointer_v1_interface locked_impl = { .destroy = cons_destroy, .set_cursor_position_hint = cons_hint, .set_region = cons_region };
static const struct zwp_confined_pointer_v1_interface confined_impl = { .destroy = cons_destroy, .set_region = cons_region };

static void cons_new(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *surface, struct wl_resource *region,
                     uint32_t lifetime, int lock) {
    Surf *s = wl_resource_get_user_data(surface);
    if (constraint && constraint->surf == s) { wl_resource_post_error(r, ZWP_POINTER_CONSTRAINTS_V1_ERROR_ALREADY_CONSTRAINED, "already constrained"); return; }
    Constraint *k = calloc(1, sizeof *k);
    struct wl_resource *res = k ? wl_resource_create(c, lock ? &zwp_locked_pointer_v1_interface : &zwp_confined_pointer_v1_interface, 1, id) : NULL;
    if (!res) { free(k); wl_client_post_no_memory(c); return; }
    k->res = res;
    k->surf = s;
    k->lock = lock;
    WlRgn *g = region ? wl_resource_get_user_data(region) : NULL;      /* the initial region, current at once */
    if (g && wlrgn_copy(&k->region, g)) { wl_resource_destroy(res); wl_client_post_no_memory(c); return; }
    k->has_region = g != NULL;
    k->oneshot = lifetime == ZWP_POINTER_CONSTRAINTS_V1_LIFETIME_ONESHOT;
    if (lock) wl_resource_set_implementation(res, &locked_impl, k, cons_gone);
    else wl_resource_set_implementation(res, &confined_impl, k, cons_gone);
    if (constraint) { if (constraint->active) constraint_send(constraint, 0); constraint->surf = NULL; }
    constraint = k;
    constraint_update();
}
static void cons_lock(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *surface, struct wl_resource *pointer,
                      struct wl_resource *region, uint32_t lifetime) {
    (void)pointer;
    cons_new(c, r, id, surface, region, lifetime, 1);
}
static void cons_confine(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *surface, struct wl_resource *pointer,
                         struct wl_resource *region, uint32_t lifetime) {
    (void)pointer;
    cons_new(c, r, id, surface, region, lifetime, 0);
}
static void consm_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static const struct zwp_pointer_constraints_v1_interface consm_impl = { .destroy = consm_destroy, .lock_pointer = cons_lock, .confine_pointer = cons_confine };
static void bind_consm(struct wl_client *c, void *data, uint32_t ver, uint32_t id) {
    (void)data;
    struct wl_resource *r = wl_resource_create(c, &zwp_pointer_constraints_v1_interface, (int)ver, id);
    if (!r) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(r, &consm_impl, NULL, NULL);
}

/* For main.c: pointer locked (does not move) or confined to the surface (clipped). */
int wl_pointer_locked(void) { return constraint && constraint->active && constraint->lock; }

/* For main.c, the window drag modifier (grab.h grab_mod_held): may ❖ or Alt + a press at (x, y) on node hit be the
 * window manager's? Never while a client has the pointer locked or confined (a game), while the window with the
 * keyboard holds the shortcuts (a virtual machine, a remote desktop: zwp_keyboard_shortcuts_inhibitor_v1 active), over
 * a fullscreen window, on an app's own menu or popup, or during a drag and drop: the press is the app's then. */
int wl_moddrag_allowed(float x, float y, struct Node *hit) {
    if (!dpy) return 1;
    if (constraint && constraint->active) return 0;
    KbInhib *k = focus_inhibitor();
    if (k && k->st.active) return 0;
    if (on_fs(x, y) || drag.on) return 0;
    float lx, ly;
    Surf *s = surface_under(x, y, hit, &lx, &ly);
    while (s && s->role == R_SUB) s = s->parent;
    return !(s && s->role == R_POPUP);
}
void wl_pointer_confine(int *x, int *y) {
    Constraint *k = constraint;
    if (!k || !k->active || k->lock || !k->surf) return;
    float ox, oy;
    Surf *s = k->surf;
    if (!origin(s, &ox, &oy)) return;
    int x0 = (int)ox, y0 = (int)oy, x1 = x0 + s->lw - 1, y1 = y0 + s->lh - 1;
    if (*x < x0) *x = x0;
    if (*y < y0) *y = y0;
    if (*x > x1) *x = x1;
    if (*y > y1) *y = y1;
    if (!k->has_region && !s->has_input) return;            /* the whole surface */
    if (cons_inside(k, (float)*x - ox, (float)*y - oy)) return;
    /* outside the region: the nearest point of one of its rectangles that is inside, else where it was */
    const WlRgn *g = k->has_region ? &k->region : &s->input;
    int bx = (int)last_x, by = (int)last_y;
    long best = -1;
    int xs = xw_scaled(s->client);
    for (int i = 0; i < g->n; i++) {
        const WlRgnOp *o = &g->op[i];
        if (o->sub) continue;
        float rx0 = (float)o->x, ry0 = (float)o->y, rx1 = (float)o->x + (float)o->w - 1, ry1 = (float)o->y + (float)o->h - 1;
        if (xs) { rx0 = (float)xws_from_x((int)rx0, xw_pct); ry0 = (float)xws_from_x((int)ry0, xw_pct); rx1 = (float)xws_from_x((int)rx1, xw_pct); ry1 = (float)xws_from_x((int)ry1, xw_pct); }
        float px = (float)*x - ox, py = (float)*y - oy;
        px = px < rx0 ? rx0 : px > rx1 ? rx1 : px;
        py = py < ry0 ? ry0 : py > ry1 ? ry1 : py;
        if (!cons_inside(k, px, py)) continue;
        long dx = (long)(px + ox) - *x, dy = (long)(py + oy) - *y, d = dx * dx + dy * dy;
        if (best < 0 || d < best) { best = d; bx = (int)(px + ox); by = (int)(py + oy); }
    }
    *x = bx;
    *y = by;
}

/* Cursor requested by the app with the pointer: 0 = LordOS arrow, 1 = image, 2 = hidden. */
void wl_set_pointer_scale(int pct) { if (pct != pointer_scale) { pointer_scale = pct; cursor_gen++; } }

int wl_cursor(const uint32_t **px, int *w, int *h, int *hx, int *hy, unsigned *gen) {
    *gen = cursor_gen + (cursor_size_serial() << 20);      /* the pointer size redraws own shapes */
    if (wl_pointer_locked()) return 2;
    if (cursor_mode == 1 && cursor_surf && cursor_surf->px) {
        *px = cursor_surf->px;
        *w = cursor_surf->w;
        *h = cursor_surf->h;
        *hx = cursor_surf->cursor_hx;
        *hy = cursor_surf->cursor_hy;
        return 1;
    }
    if (cursor_mode == 3) {             /* cursor-shape-v1: an own shape */
        const CursorImage *ci = cursor_image_pct(cursor_from_wayland_shape(cursor_shape), pointer_scale);
        if (ci) { *px = ci->px; *w = ci->w; *h = ci->h; *hx = ci->hx; *hy = ci->hy; return 1; }
    }
    return cursor_mode == 2 ? 2 : 0;
}

/* ---- from JS ---- */

/* A text field of the app with the keyboard took or lost focus: the on-screen keyboard's hint. */
static void text_field_report(int on, int x, int y, int w, int h) {
    if (!key_focus) return;
    emit(key_focus, "textinput", "{\"on\":%s,\"x\":%d,\"y\":%d,\"w\":%d,\"h\":%d}", on ? "true" : "false", x, y, w, h);
}

/* The window with the keyboard went away (closed, or its role or Xwayland window gone): the keyboard goes back at once
 * to the window that had it just before, as the theme will decide a frame or more later (sdk/wayland.js sync, after
 * the "unmap" event). In that gap an app whose dialog or second window had just closed opened a menu or a tooltip,
 * and the keyboard arriving then made Qt close it: Qt 6's tooltip and Qt 5's combo box list on the toolkit audit
 * (docs/TOOLKIT-AUDIT.md). Only when the keyboard came from that window: from LordOS (a LordOS window, the shell) it
 * stays with nobody until the theme says, so keys typed into a LordOS window never reach another app meanwhile.
 * The theme still decides: its focus call that follows is the same window (nothing changes) or another one. */
static void focus_back(void *data) {
    (void)data;
    int id = prev_focus_id;
    prev_focus_id = 0;
    Surf *p = id ? find(id) : NULL;
    if (key_focus || !p || !p->mapped || p->parked || p->xmin || (!p->top && !p->xw)) return;
    wl_set_focus(id);
}
static void key_focus_gone(Surf *s) {
    if (s->id == prev_focus_id) prev_focus_id = 0;
    if (key_focus != s) return;
    key_focus = NULL;
    drop_stale_droid_readers();          /* a pending Android clipboard read whose window is gone is not trusted */
    brokersecret_wl_focus(0);           /* an isolated app's secret field has the keys only while its window has the keyboard */
    wl_textinput_gone();
    if (prev_focus_id && loop) wl_event_loop_add_idle(loop, focus_back, NULL);   /* after this surface is gone */
}

void wl_set_focus(int id) {
    if (!dpy) return;
    focus_none = !id;
    if (!id) none_on_fs = fs_surf && fs_surf->content ? ptr_on_fs() : -1;   /* where "no window" was chosen (fsfocus.h) */
    Surf *s = id ? find(id) : NULL;
    if (s && s->role != R_TOPLEVEL) s = NULL;
    if (s && s->parked) s = NULL;                      /* a window on a hidden desktop never has the keyboard */
    if (s && modal_over(s)) s = modal_over(s);         /* under a modal dialog: the keys are the dialog's */
    if (fs_takes_keys(s)) s = fs_surf;     /* a window under a fullscreen one never has the keys (fsfocus.h) */
    if (s == key_focus) return;
    prev_focus_id = key_focus ? key_focus->id : 0;
    struct wl_resource *kb;
    if (key_focus) {
        FOR_CLIENT(&keyboards, key_focus->client, kb) wl_keyboard_send_leave(kb, wl_display_next_serial(dpy), key_focus->res);
        key_focus->activated = 0;
        send_toplevel_configure(key_focus);
        dismiss_popups_but(s);
    }
    wl_textinput_focus(NULL, NULL);                    /* the field's "off" goes to the window that had it */
    key_focus = s;
    drop_stale_droid_readers();          /* the keyboard moved: Android reads for a window that no longer has it are dropped */
    brokersecret_wl_focus(s ? (int)client_pid(s->client) : 0);   /* a secret field of the app left behind gives the keys back */
    xact_focus_moved(s ? s->client : NULL);           /* tokens other apps asked for stop granting */
    if (s) wl_textinput_focus(s->client, s->res);
    if (s) {
        FOR_CLIENT(&keyboards, s->client, kb) send_enter_keyboard(kb, s);
        s->activated = 1;
        send_toplevel_configure(s);
        wm_ping(s);
        offer_to_focus();
        prim_offer_focus();
        clip_seen = term_clipboard_gen();
    }
    /* X11: the X focus follows (and with it whether X apps may read LordOS's clipboard) */
    xwm_focus(s && s->xw ? s->xw : NULL);
    wl_tablet_key_focus(s ? s->res : NULL);   /* tablet pads follow the keyboard (wl_tablet.c) */
    constraint_update();                /* a pointer lock holds only with the keyboard (ptrlock.h) */
    wl_display_flush_clients(dpy);
}

void wl_close(int id) {
    Surf *s = find(id);
    char pkg[DSH_PKG_MAX + 1];
    /* an Android app's window LordOS closes (the person's close, a key, Hands): its app may be stopped once its last
     * window is gone (droid_window_gone) */
    if (s && s->top && !droid_pkg(s, pkg, sizeof pkg)) s->droid_close_ms = droid_mono_ms();
    if (s && s->top && wl__input(s->client, DROIDAGENT_STATE)) xdg_toplevel_send_close(s->top);
    else if (s && s->xw) xwm_close(s->xw);
    if (dpy) wl_display_flush_clients(dpy);
}

/* The session is ending: every window is asked to close as the user would, and the apps get up to
 * ms to do it and leave. wl_stop() alone cuts their connection, which a browser records as a crash.
 * An app that asks something back ("Save changes?") or doesn't answer is cut by wl_stop() as before. */
void wl_close_all(int ms) {
    dsh_stop_session_end();                 /* the session's end never force-stops an Android app */
    if (!dpy) return;
    struct wl_client *apps[MAX_SURF];
    int napps = 0;
    for (int i = 0; i < MAX_SURF; i++) {
        Surf *s = surfs[i];
        if (!s || !(s->xw || (s->top && s->mapped))) continue;
        if (s->top && wl__input(s->client, DROIDAGENT_STATE)) xdg_toplevel_send_close(s->top);
        else if (s->xw) xwm_close(s->xw);
        if (s->client != xwl_client) {
            int seen = 0;
            for (int k = 0; k < napps && !seen; k++) seen = apps[k] == s->client;
            if (!seen) apps[napps++] = s->client;
        }
    }
    wl_display_flush_clients(dpy);
    struct timespec t0, now;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (;;) {
        /* what is left: X11 windows, and the processes of the Wayland ones */
        int left = 0;
        for (int i = 0; i < MAX_SURF; i++) if (surfs[i] && surfs[i]->xw) left++;
        struct wl_client *c;
        wl_client_for_each(c, wl_display_get_client_list(dpy))
            for (int k = 0; k < napps; k++) if (apps[k] == c) left++;
        if (!left) break;
        clock_gettime(CLOCK_MONOTONIC, &now);
        int spent = (int)((now.tv_sec - t0.tv_sec) * 1000 + (now.tv_nsec - t0.tv_nsec) / 1000000);
        if (spent >= ms) break;
        struct pollfd p = { wl_fd(), POLLIN, 0 };
        poll(&p, 1, spent + 50 < ms ? 50 : ms - spent);
        wl_dispatch();
        wl_flush();
    }
}

/* Force Quit (the crown menu): SIGKILL to the process that owns this Wayland window, for an app that
 * stopped answering. Only a client of this session's user, never lord-server itself, never pid 1, and
 * never an X11 window (its client is Xwayland, which every X11 app shares: those are asked to close).
 * 0, or an error code for the interface. */
const char *wl_kill(int id) {
    Surf *s = find(id);
    if (!s || !s->top) return s && s->xw ? "app.forceQuitX11" : "app.notFound";
    pid_t pid = 0;
    uid_t uid = (uid_t)-1;
    gid_t gid;
    wl_client_get_credentials(wl_resource_get_client(s->top), &pid, &uid, &gid);
    if (pid <= 1 || pid == getpid() || uid != getuid()) return "app.forceQuitRefused";
    if (kill(pid, SIGKILL)) return "app.forceQuitFailed";
    fprintf(stderr, "wayland: force quit pid %d (window %d)\n", (int)pid, id);
    return NULL;
}

/* Locked by the theme (Workspaces' padlock): the app is told it can't maximize or minimize (xdg-shell 5's
 * wm_capabilities, which Chromium and GTK 4 read to hide those buttons; a new list takes effect with the next
 * configure), and its requests to do so are answered with the state as it is. Its own close button stays: closing is
 * the app's. */
void wl_set_fixed(int id, int fixed) {
    Surf *s = find(id);
    if (!s || !s->top || s->fixed == !!fixed) return;
    s->fixed = !!fixed;
    send_caps(s);
    if (s->xdg && s->sent_configure) send_toplevel_configure(s);
}

/* Snapped by the theme (a half, a quarter, a third): the edges against its work area, told as tiled (and constrained). */
void wl_set_tiled(int id, int edges) {
    Surf *s = find(id);
    edges &= 15;
    if (!s || !s->top || s->tiled == edges) return;
    s->tiled = edges;
    if (s->xdg && s->sent_configure) send_toplevel_configure(s);
}

void wl_set_state(int id, int maximized, int fullscreen) {
    Surf *s = find(id);
    (void)fullscreen;                           /* fullscreen is handled by the compositor */
    if (!s || (!s->top && !s->xw) || s->maximized == maximized) return;
    s->maximized = maximized;
    send_toplevel_configure(s);
}

/* Minimized by the theme: an X11 window goes to the bottom of X's stack (it never catches the
 * pointer there) and is marked iconic. Wayland apps aren't told (xdg-shell has no such event).
 * Fullscreen is presented above everything, so it would stay on screen with the keyboard: it stops
 * here and comes back with the window, as on a hidden desktop (wl_set_parked). */
/* minimized, parked or covered changed: a Wayland window that knows "suspended" hears it at once */
static void suspended_changed(Surf *s) {
    int want = (s->xmin || s->parked || s->covered) && s->top && wl_resource_get_version(s->top) >= XDG_TOPLEVEL_STATE_SUSPENDED_SINCE_VERSION;
    if (s->top && s->xdg && s->sent_configure && want != s->sent_suspended) send_toplevel_configure(s);
}

/* The fullscreen window goes out of sight (minimized, or parked on a desktop not in view: the shell marks a parked
 * window iconic too, and that comes first) and its full screen waits for it (fs_resume). (0.8.10) When its full screen
 * has a desktop of its own it stays full screen, only not presented, so the app never hears of a full screen it didn't
 * ask to leave (Chromium's F11 lost count of it); the shell hears "away" and keeps the desktop. Otherwise it leaves full
 * screen and gets it back on return, as before. */
static void fs_put_away(Surf *s) {
    if (s != fs_surf) return;
    if (s->own_desktop) {
        fs_surf = NULL;
        damage_add((Box){ 0, 0, ui.width, ui.height });
        ui.dirty = 1;
        if (s->mapped) emit(s, "unfullscreen", "{\"away\":true}");
    } else leave_fullscreen(s);
    s->fs_resume = 1;
}

void wl_set_minimized(int id, int minimized) {
    Surf *s = find(id);
    if (!s) return;
    s->xmin = minimized;
    if (minimized && s == fs_surf) fs_put_away(s);
    else if (!minimized && s->fs_resume && !s->parked) {
        s->fs_resume = 0;
        enter_fullscreen(s);
    }
    if (s->xw) xwm_set_state(s->xw, s->maximized, s->fullscreen, minimized);
    else suspended_changed(s);
}

/* On a hidden desktop (sdk/desktopmodel.js surfaceState; C knows nothing else about desktops). The window
 * has no node there, so it can't be painted or reached with the pointer; this takes what doesn't depend
 * on the node: the keyboard, and fullscreen, which is presented above everything and would keep both.
 * Fullscreen comes back with the window, and one the app asks for meanwhile waits for it. */
void wl_set_parked(int id, int parked) {
    Surf *s = find(id);
    if (!s || (!s->top && !s->xw) || s->parked == !!parked) return;
    s->parked = !!parked;
    if (parked) {
        int resume = s == fs_surf || s->fs_resume;      /* wl_set_minimized runs first and may have kept it */
        fs_put_away(s);                                  /* kept full screen with a desktop of its own, else left */
        s->fs_resume = resume;
        if (s == key_focus) wl_set_focus(0);
        for (int i = npopups - 1; i >= 0; i--)
            if (toplevel_of(popups[i]) == s && popups[i]->popup) xdg_popup_send_popup_done(popups[i]->popup);
    } else if (s->fs_resume && !s->xmin) {
        s->fs_resume = 0;
        enter_fullscreen(s);
    }
    if (!s->xw) suspended_changed(s);
    if (dpy) wl_display_flush_clients(dpy);
}

/* (0.8.10, full screen in its own desktop; docs/DESKTOPS.md) The shell gave window id's fullscreen a desktop of its
 * own (on) or took it back. Only what LordOS draws over the window changes: its menu bar, Dock, menus, search and
 * launcher are painted over it and take their clicks there (paint_safety_from), and a LordOS surface the shell gives the
 * keys keeps them (fsfocus.h fsf_take_own). The safety band is in it either way. */
void wl_set_fs_desktop(int id, int on) {
    Surf *s = find(id);
    if (!s || (!s->top && !s->xw) || s->own_desktop == !!on) return;
    /* its desktop went while it waited away with its full screen kept: as any window parked out of full screen, it
     * leaves full screen now and gets it back when it is shown again (wl_set_parked's way) */
    if (!on && s != fs_surf && s->fullscreen) {
        s->fullscreen = 0;
        if (s->fs_saved_w > 16) { s->conf_w = s->fs_saved_w; s->conf_h = s->fs_saved_h; }
        s->fs_resume = 1;
        send_toplevel_configure(s);
    }
    s->own_desktop = !!on;
    if (s == fs_surf) { damage_add((Box){ 0, 0, ui.width, ui.height }); ui.dirty = 1; }
}

/* The person asked LordOS to take window id out of full screen (the Overview's card of its desktop): as if the app
 * had asked, and it doesn't come back with the window. */
void wl_exit_fullscreen(int id) {
    Surf *s = find(id);
    if (!s || (!s->top && !s->xw)) return;
    s->fs_resume = 0;
    if (s == fs_surf || s->fullscreen) leave_fullscreen(s);
    if (dpy) wl_display_flush_clients(dpy);
}

/* The window's layer, as the theme stacks it (sdk/desktopmodel.js stackOrder): 1 always on top, -1 kept below, 0.
 * Kept for a theme switch (the map carries it); an X11 window's goes to xwm (its _NET_WM_STATE and X's stacking).
 * Wayland has no protocol to tell an app, so a Wayland window isn't told. */
void wl_set_layer(int id, int layer) {
    Surf *s = find(id);
    layer = layer > 0 ? 1 : layer < 0 ? -1 : 0;
    if (!s || (!s->top && !s->xw)) return;
    if (s->xw) { xwm_set_layer(s->xw, layer); return; }
    s->layer = layer;
}

/* Wholly covered by an opaque window above it on the showing desktop (sdk/desktopmodel.js coveredIds): it stays
 * where it is, with its keyboard and pointer rules unchanged, but nothing of it is on screen, so its frame callbacks
 * go out once a second and a Wayland window hears "suspended" (framegate.h). An X11 window is only paced: X has no
 * state for it, and iconic would change its stacking. */
void wl_set_covered(int id, int covered) {
    Surf *s = find(id);
    if (!s || (!s->top && !s->xw) || s->covered == !!covered) return;
    s->covered = !!covered;
    if (!s->xw) suspended_changed(s);
    if (dpy) wl_display_flush_clients(dpy);
}

/* The screen changed size (headless session, docs/SESSIONS.md): new mode for the apps
 * and the fullscreen one adapts. */
void wl_output_resized(void) {
    if (!dpy) return;
    int w = (int)ui.width, h = (int)ui.height;
    WlOutput o = { 0, 0, w, h, w, h, 60000, 100, w * 254 / 960, h * 254 / 960, "LORD-1", "LordOS display", 0, { 0 } };
    wl_set_outputs(&o, 1, 0);
}

/* The fullscreen window follows its display (resized, or unplugged: the main one). */
static void fs_follow_outputs(void) {
    if (!fs_surf) return;
    if (fs_slot < 0 || fs_slot >= OUT_MAX || !oslots[fs_slot].used) fs_slot = out_main;
    float fx, fy, fw, fh;
    fs_rect(&fx, &fy, &fw, &fh);
    if ((int)fw == fs_surf->conf_w && (int)fh == fs_surf->conf_h) return;
    fs_surf->conf_w = (int)fw;
    fs_surf->conf_h = (int)fh;
    send_toplevel_configure(fs_surf);
    damage_add((Box){ 0, 0, ui.width, ui.height });
    ui.dirty = 1;
}

int wl_count(void) {
    int n = 0;
    for (int i = 0; i < MAX_SURF; i++) if (surfs[i] && surfs[i]->role == R_TOPLEVEL && surfs[i]->mapped) n++;
    return n;
}

/* ---- drm-lease-v1 (drmlease.c): what it needs to know of a client ---- */
static int drml_trusted(struct wl_client *c) {
    return c && c != xwl_client && !greeter && client_pid(c) != getpid() && !app_of_client(c) && !client_sandboxed(c);
}
static const char *drml_identity(struct wl_client *c) {
    const char *who = client_identity(c);
    return kbi_key_valid(who) ? who : "";
}
static void drml_ask(const char *app, const char *headset) {
    /* the shell asks (sdk/wayland.js); the name is an installed app's whose entry runs that program, never the client's */
    char name[128] = "", id[400], a[160], h[160], json[600];
    wl_shortcuts_name(app, "", name, sizeof name);
    json_str(id, sizeof id, app);
    json_str(a, sizeof a, name);
    json_str(h, sizeof h, headset);
    int n = snprintf(json, sizeof json, "{\"app\":\"%s\",\"name\":\"%s\",\"headset\":\"%s\"}", id, a, h);
    if (n > 0 && n < (int)sizeof json) emit_id(0, "drmlease", json);   /* never a cut one (an event holds 600) */
    else fprintf(stderr, "wayland: drm-lease: the prompt for %s does not fit an event\n", app);
}

/* ---- startup and loop ---- */

int wl_start(void) {
    if (!getenv("XDG_RUNTIME_DIR")) {
        char dir[64];
        snprintf(dir, sizeof dir, "/run/user/%d", (int)getuid());
        if (access(dir, W_OK)) { fprintf(stderr, "wayland: no XDG_RUNTIME_DIR\n"); return -1; }
        setenv("XDG_RUNTIME_DIR", dir, 1);
    }
    wl_log_set_handler_server(nofile_wl_log);   /* as before, plus the open files when an app's file was lost (#251) */
    dpy = wl_display_create();
    if (!dpy) return -1;
    wl_display_set_default_max_buffer_size(dpy, WL_CLIENT_BUFFER_MAX);
    wlfds_init(dpy);                            /* and what a client's files may cost (wlfds.h) */
    const char *name = wl_display_add_socket_auto(dpy);
    if (!name) { wl_display_destroy(dpy); dpy = NULL; fprintf(stderr, "wayland: could not create the socket\n"); return -1; }
    snprintf(socket_name, sizeof socket_name, "%s", name);
    loop = wl_display_get_event_loop(dpy);
    wl_list_init(&pointers);
    wl_list_init(&keyboards);
    wl_list_init(&data_devices);
    wl_list_init(&outputs);
    wl_display_init_shm(dpy);
    wl_global_create(dpy, &wl_compositor_interface, 6, NULL, bind_compositor);
    wl_global_create(dpy, &wl_subcompositor_interface, 1, NULL, bind_subcompositor);
    wl_global_create(dpy, &zxdg_output_manager_v1_interface, 3, NULL, bind_xdg_output_mgr);
    wl_global_create(dpy, &wp_fractional_scale_manager_v1_interface, 1, NULL, bind_frac_mgr);
    wl_global_create(dpy, &wl_seat_interface, 9, NULL, bind_seat);    /* 8: axis_value120, 9: relative_direction */
    wl_global_create(dpy, &wl_data_device_manager_interface, 3, NULL, bind_ddm);
    wl_list_init(&prim_devices);
    wl_list_init(&inhibitors);
    wl_global_create(dpy, &zwp_primary_selection_device_manager_v1_interface, 1, NULL, bind_pdm);   /* middle-click paste */
    secctx_set_gate(pdm_gate);          /* never offered to lordos.android clients (no primary selection for Android) */
    paint_surface_takes = node_surface_takes;  /* the UI's hit test follows input regions (paint.c) */
    wl_global_create(dpy, &xdg_wm_base_interface, 7, NULL, bind_wm_base);   /* 7: constrained_* states */
    wl_global_create(dpy, &zxdg_decoration_manager_v1_interface, 1, NULL, bind_decm);
    wl_list_init(&exports);
    wl_list_init(&imports);
    wl_global_create(dpy, &zxdg_exporter_v2_interface, 1, NULL, bind_exporter);    /* a window as a handle (portal dialogs) */
    wl_global_create(dpy, &zxdg_importer_v2_interface, 1, NULL, bind_importer);
    wl_global_create(dpy, &xdg_wm_dialog_v1_interface, 1, NULL, bind_wm_dialog);   /* modal dialogs */
    wl_list_init(&rel_pointers);
    wl_list_init(&feedbacks);
    wl_list_init(&idle_notes);
    wl_global_create(dpy, &xdg_toplevel_icon_manager_v1_interface, 1, NULL, bind_iconm);   /* an app's own icon, for windows with no installed one */
    wl_global_create(dpy, &ext_idle_notifier_v1_interface, 1, NULL, bind_idnm);   /* away from the computer, if allowed */
    if (gpu_active()) ngpu_fmt = gpu_formats(gpu_fmt_cache, 256);
    gpu_set_hooks(wl_gpu_lost, wl_gpu_changed);
    wl_global_create(dpy, &zwp_linux_dmabuf_v1_interface, 5, NULL, bind_dmabuf);   /* 5: one modifier for every plane */
    /* explicit sync: only with a render node that has timeline syncobjs and SYNCOBJ_EVENTFD (syncobj.c); on both the
     * GPU and the CPU path (a commit is applied once its acquire point is signalled, so the CPU copy reads a finished
     * frame) */
    wl_list_init(&sobj_clients);
    dev_t sdev = drm_dev;
    if (gpu_active()) gpu_device(&sdev);
    if (sobj_init(sdev) == 0) wl_global_create(dpy, &wp_linux_drm_syncobj_manager_v1_interface, 1, NULL, bind_sobjm);
    wl_global_create(dpy, &wp_presentation_interface, 2, NULL, bind_presentation);
    wl_global_create(dpy, &wp_viewporter_interface, 1, NULL, bind_viewporter);
    wl_global_create(dpy, &wp_single_pixel_buffer_manager_v1_interface, 1, NULL, bind_spbm);   /* one-pixel buffers (backgrounds) */
    wl_global_create(dpy, &wp_alpha_modifier_v1_interface, 1, NULL, bind_am);                   /* a surface's opacity */
    wlcolor_init(dpy);                  /* color-management-v1 and color-representation-v1 (wlcolor.h) */
    wl_global_create(dpy, &zwp_relative_pointer_manager_v1_interface, 1, NULL, bind_relm);
    wl_global_create(dpy, &zwp_pointer_constraints_v1_interface, 1, NULL, bind_consm);
    wl_global_create(dpy, &wp_cursor_shape_manager_v1_interface, 2, NULL, bind_csm);   /* cursors by name (2: dnd_ask, all_resize) */
    wl_global_create(dpy, &zwp_idle_inhibit_manager_v1_interface, 1, NULL, bind_iim);  /* video keeps the screen on */
    wl_global_create(dpy, &zwp_keyboard_shortcuts_inhibit_manager_v1_interface, 1, NULL, bind_ksim);   /* VMs take ❖ and ⌥Tab, once allowed */
    wl_global_create(dpy, &xdg_activation_v1_interface, 1, NULL, bind_activation);   /* a window comes forward with a token */
    client_created.notify = on_client_created;
    wl_display_add_client_created_listener(dpy, &client_created);
    wl_global_create(dpy, &kde_mgr_interface, 1, NULL, bind_kde_deco);   /* theme frame for GTK 3 (Firefox) */
    wl_input_globals(dpy);              /* zwp_pointer_gestures_v1 (wl_input.c) */
    wl_tablet_globals(dpy);             /* zwp_tablet_manager_v2 (wl_tablet.c) */
    wl_warp_globals(dpy);               /* wp_pointer_warp_v1 (wl_warp.c) */
    wl_textinput_globals(dpy, text_field_report);    /* zwp_text_input_v3 (wl_textinput.c) */
    tldrag_globals(dpy);                /* shell extras (wlshell.h): a window that follows a drag, */
    tltag_globals(dpy);                 /* window tags, */
    sysbell_globals(dpy);               /* the bell, */
    xsession_globals(dpy);              /* windows back where they were, */
    bgeffect_globals(dpy);              /* and blur behind a window where it can be drawn */
    droidlayers_globals(dpy, droid_client);     /* which app drew each layer of an Android window (droidlayers.c) */
    secctx_set_gate(droidlayers_gate);          /* and nobody but Android sees it */
    xwshell_globals(dpy);               /* xwayland-shell-v1: Xwayland's windows matched to their surfaces (xwshell.c) */
    secctx_init(dpy, may_secctx);       /* a sandbox's own socket per app (secctx.c) */
    /* the clean-up of the files shared with Android apps (droid/droidshare.h, S2) */
    if (!droid_sweep_timer && (droid_sweep_timer = wl_event_loop_add_timer(loop, droid_sweep_tick, NULL)))
        wl_event_source_timer_update(droid_sweep_timer, 60000);
    wlfixes_init(dpy);                  /* wl_fixes: a client destroys a registry it no longer needs (wlfixes.c) */
    wlt_globals(dpy, timing_slot);      /* fifo, commit timing, tearing control, content type (timing.c) */
    drmlease_init(dpy, &(DrmlHooks){ drml_trusted, drml_identity, drml_ask });   /* a VR headset, if allowed (after secctx) */
    /* inherited by apps opened from the LordOS terminal */
    setenv("WAYLAND_DISPLAY", socket_name, 1);
    setenv("XDG_SESSION_TYPE", "wayland", 1);
    setenv("XDG_CURRENT_DESKTOP", "LordOS", 1);
    toolkit_env();                      /* GDK_BACKEND, QT_QPA_PLATFORM, …: Wayland first, X11 as the fallback (toolkitenv.h) */
    clip_seen = term_clipboard_gen();
    fprintf(stderr, "wayland: %s/%s\n", getenv("XDG_RUNTIME_DIR"), socket_name);
    return 0;
}

void wl_stop(void) {
    if (!dpy) return;
    paint_surface_takes = NULL;
    xwl_stop();
    wl_display_destroy_clients(dpy);
    wlfds_fini();
    wl_display_destroy(dpy);
    dpy = NULL;
}

int wl_fd(void) { return dpy ? wl_event_loop_get_fd(loop) : -1; }
const char *wl_socket(void) { return dpy ? socket_name : ""; }

/* (wlfds_check ends clients: never while one is being dispatched. Both are only called from the main loop and from
 * wl_close_all; the count is for whoever calls them from a handler one day.) */
static int wl_dispatching;
void wl_dispatch(void) {
    if (!dpy) return;
    wl_dispatching++;
    wl_event_loop_dispatch(loop, 0);
    if (!--wl_dispatching) wlfds_check();
    /* back-pressure (wl_frame_done): a client that read what waited for it gets the rest with the next frame. Never a
     * frame per refresh while it does not read (one that never does would keep lord-server painting) */
    if (bp_waiting) {
        int left = 0;
        for (int i = 0; i < MAX_SURF; i++) {
            Surf *s = surfs[i];
            if (!s || !s->bp_held) continue;
            if (client_backed(s)) { left = 1; continue; }
            s->bp_held = 0;
            frames_held = 1;
        }
        bp_waiting = left;
    }
}

/* LordOS copied something (terminal, text field): the focused app sees it as the selection */
static void clip_sync(void) {
    unsigned g = term_clipboard_gen();
    if (g != clip_seen) {
        clip_seen = g;
        clip_is_image = 0;
        if (selection) { wl_data_source_send_cancelled(selection->res); selection = NULL; }
        clip_offer_gen++;
        clip_sel_gen++;
        offer_to_focus();
    }
}

void wl_flush(void) {
    if (!dpy) return;
    clip_sync();
    xwm_tick();                         /* X11: clipboard changes, pending requests */
    if (!wl_dispatching) wlfds_check();     /* a client told to go outside its own dispatch (wlfds.h) */
    wl_display_flush_clients(dpy);
    if (keylag_enabled) keylag_flushed();
}

/* ---- for the shell extras (wlshell.h: tldrag.c, tltag.c, sysbell.c, xsession.c, bgeffect.c) ---- */
int wl__surface_id(struct wl_resource *r) {
    Surf *s = r && wl_resource_instance_of(r, &wl_surface_interface, &surface_impl) ? wl_resource_get_user_data(r) : NULL;
    return s ? s->id : 0;
}
int wl__toplevel_id(struct wl_resource *r) {
    Surf *s = r && wl_resource_instance_of(r, &xdg_toplevel_interface, &toplevel_impl) ? wl_resource_get_user_data(r) : NULL;
    return s && s->top == r ? s->id : 0;
}
int wl__window_of(int id) {
    Surf *s = find(id);
    while (s && s->role != R_TOPLEVEL && s->parent) s = s->parent;
    return s && s->role == R_TOPLEVEL ? s->id : 0;
}
int wl__surface_state(int id, int *mapped, int *committed, int *toplevel) {
    Surf *s = find(id);
    if (!s) return 0;
    *mapped = s->mapped;
    *committed = s->sent_configure;
    *toplevel = s->role == R_TOPLEVEL && s->top;
    return 1;
}
int wl__window_rect(int id, int r[4], int *maximized, int *fullscreen) {
    Surf *s = find(id);
    Node *n = s && s->role == R_TOPLEVEL && s->node ? node_get(s->node) : NULL;
    if (!n || n->prev_box.x1 <= n->prev_box.x0) return 0;
    int w, h;
    geometry(s, &w, &h);
    r[0] = (int)lroundf(n->ax); r[1] = (int)lroundf(n->ay); r[2] = w; r[3] = h;
    *maximized = s->maximized;
    *fullscreen = s->fullscreen || s == fs_surf;
    return 1;
}
int wl__surface_geom(int id, int g[4], int *lw, int *lh) {
    Surf *s = find(id);
    if (!s) return 0;
    int w, h;
    geometry(s, &w, &h);
    g[0] = s->has_geom ? s->gx : 0; g[1] = s->has_geom ? s->gy : 0; g[2] = w; g[3] = h;
    *lw = s->lw; *lh = s->lh;
    return 1;
}
int wl__surface_node(int id) { Surf *s = find(id); return s ? s->node : 0; }
struct wl_client *wl__surface_client(int id) { Surf *s = find(id); return s ? s->client : NULL; }
const char *wl__client_owner(struct wl_client *c) {
    static char out[KBI_ID_MAX + 8];
    if (!c || c == xwl_client || greeter) return "";
    const char *iso = app_of_client(c);
    if (iso) { snprintf(out, sizeof out, "app:%s", iso); return lpk_valid_id(iso) ? out : ""; }
    const char *who = client_identity(c);
    return kbi_key_valid(who) ? who : "";
}
int wl__source_used(struct wl_resource *r) {
    Source *s = r ? wl_resource_get_user_data(r) : NULL;
    return s ? s->used : 0;
}
void wl__emit(int id, const char *type, const char *json) { emit_id(id, type, json); }
void wl__pointer(float *x, float *y) { *x = last_x; *y = last_y; }
void wl__json_str(char *out, size_t size, const char *s) { json_str(out, size, s); }

/* ---- for wl_input.c (gestures, fine scrolling and touches) ---- */
struct wl_display *wl__display(void) { return dpy; }
struct wl_resource *wl__pointer_focus(void) { return dpy && pointer_focus ? pointer_focus->res : NULL; }
struct wl_list *wl__pointers(void) { return &pointers; }

/* Surface under a screen point (menus, fullscreen or the node's window). */
struct wl_resource *wl__surface_at(float x, float y, float *lx, float *ly) {
    if (!dpy) return NULL;
    Surf *target = NULL;
    for (int i = npopups - 1; i >= 0 && !target; i--) {
        float ox, oy;
        if (origin(popups[i], &ox, &oy)) target = surface_at(popups[i], x - ox, y - oy, lx, ly);
    }
    Node *hit = target ? NULL : hit_test(ui.root, x, y);
    if (!target && on_fs_hit(x, y, hit)) {
        float ox, oy;
        if (origin(fs_surf, &ox, &oy)) target = surface_at(fs_surf, x - ox, y - oy, lx, ly);
    } else if (!target) {
        if (hit && hit->type == NODE_SURFACE) {
            Surf *s = find(hit->term);
            float ox, oy;
            if (s && origin(s, &ox, &oy)) target = surface_at(s, x - ox, y - oy, lx, ly);
        }
    }
    return target ? target->res : NULL;
}

/* ---- for wl_tablet.c and wl_warp.c (tablet-v2 and pointer-warp) ---- */
static Surf *surf_of(struct wl_resource *r) {
    return r && wl_resource_instance_of(r, &wl_surface_interface, &surface_impl) ? wl_resource_get_user_data(r) : NULL;
}
/* A surface's box on screen (logical px): 0 if it isn't shown. */
int wl__surface_box(struct wl_resource *surface, float *x, float *y, float *w, float *h) {
    Surf *s = surf_of(surface);
    if (!dpy || !s || !s->content || !origin(s, x, y)) return 0;
    *w = (float)s->lw;
    *h = (float)s->lh;
    return 1;
}
/* Under a modal dialog: no presses (as wl_pointer). */
int wl__surface_held(struct wl_resource *surface) {
    Surf *t = toplevel_of(surf_of(surface));
    return t && t->role == R_TOPLEVEL && modal_over(t) != NULL;
}
/* Both surfaces are of the same window (one may be a subsurface of the other's toplevel). */
int wl__same_window(struct wl_resource *a, struct wl_resource *b) {
    Surf *x = toplevel_of(surf_of(a)), *y = toplevel_of(surf_of(b));
    return x && x == y;
}
struct wl_resource *wl__key_focus(void) { return dpy && key_focus ? key_focus->res : NULL; }
uint32_t wl__pointer_enter_serial(void) { return pointer_focus ? enter_serial : 0; }
int wl__dragging(void) { return drag.on; }
/* A tablet tool's tip on a surface or off it: a press as a button's for move, resize, a drag's start and popups
 * (the serial is the tool's down). On a press elsewhere than a menu the menus close. */
void wl__tool_press(struct wl_resource *surface, float x, float y, int down, uint32_t serial) {
    Surf *s = surf_of(surface);
    if (!dpy) return;
    if (!down) {
        if (buttons_held > 0) buttons_held--;
        if (!buttons_held) { npress = 0; press_surf = NULL; }
        return;
    }
    if (!s) return;
    if (npopups) {
        Surf *t = s;
        while (t && t->role == R_SUB) t = t->parent;
        if (!t || t->role != R_POPUP) dismiss_popups();
    }
    npress = 0;
    press_surf = s;
    press_serials[npress++] = serial;
    press_x = x;
    press_y = y;
    buttons_held++;
    if (fs_surf && toplevel_of(s) == fs_surf) fs_pressed();
}
/* The cursor a tablet tool asked for over its app (zwp_tablet_tool_v2.set_cursor): as wl_pointer.set_cursor. */
int wl__tool_cursor(struct wl_resource *surface, int32_t x, int32_t y) {
    Surf *s = surf_of(surface);
    if (s && ((s->role != R_NONE && s->role != R_CURSOR) || s->xdg || s->sub || s->xwrole)) return -1;
    if (s) { s->role = R_CURSOR; s->cursor_hx = s->p_hx = x; s->cursor_hy = s->p_hy = y; }
    cursor_surf = s;
    cursor_mode = s ? 1 : 2;
    cursor_gen++;
    return 0;
}
/* The pointer leaves the app while a tablet tool is over it: its toolkit takes the tool's events, not the mouse's. */
void wl__pointer_leave(void) { if (dpy) pointer_enter(NULL, 0, 0); }

/* ---- X11 windows (xwm.c): the role of Xwayland's surfaces ---- */

struct wl_client *wlx_client(void) { return xwl_client; }
void wlx_set_client(struct wl_client *c) { xwl_client = c; }

#ifdef LORD_TEST_HOOKS
/* build/lord-server-test only (-DLORD_TEST_HOOKS; testhooks.h, "xwl"), never in the installed lord-server: a connection lord-server makes itself, as it makes
 * Xwayland's (xwayland.c), taken as Xwayland's while no Xwayland runs, so the conformance tool can speak
 * xwayland-shell-v1 under the same rule. It stops being Xwayland's when it goes away or a real Xwayland starts. */
static void test_xwl_gone(struct wl_listener *l, void *data) {
    (void)l;
    if (xwl_client == data) xwl_client = NULL;
}
static struct wl_listener test_xwl_l = { .notify = test_xwl_gone };
int wl_test_xwl(void) {
    int sv[2];
    if (!dpy || xwl_client || socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sv)) return -1;
    struct wl_client *c = wl_client_create(dpy, sv[0]);
    if (!c) { close(sv[0]); close(sv[1]); return -1; }
    xwl_client = c;
    wl_client_add_destroy_listener(c, &test_xwl_l);
    return sv[1];
}
#endif

int wlx_begin_scale(int self) {
    int pct[OUT_MAX], n = 0;
    for (int i = 0; i < OUT_MAX; i++) if (oslots[i].used) pct[n++] = oslots[i].o.scale;
    xw_pct = xws_pick(pct, n, self);
    return xw_pct;
}
int wlx_scale(void) { return xw_pct; }
float wl__client_scale(struct wl_client *c) { return xw_scaled(c) ? xw_pct / 100.0f : 1.0f; }

static int xattach(Surf *s, XWin *w, const XWinInfo *in);
int wlx_attach(uint32_t res_id, XWin *w, const XWinInfo *in) {
    if (!dpy || !xwl_client) return 0;
    struct wl_resource *r = wl_client_get_object(xwl_client, res_id);
    if (!r || !wl_resource_instance_of(r, &wl_surface_interface, &surface_impl)) return 0;
    return xattach(wl_resource_get_user_data(r), w, in);
}
/* xwayland-shell-v1 (xwshell.c): the surface its serial named */
int wlx_attach_id(int sid, XWin *w, const XWinInfo *in) {
    Surf *s = dpy && xwl_client ? find(sid) : NULL;
    return s && s->client == xwl_client ? xattach(s, w, in) : 0;
}
/* A wl_surface of Xwayland's with no role yet (xwayland_shell_v1.get_xwayland_surface takes only those). */
int wlx_surface_free(struct wl_resource *surface) {
    if (!surface || !wl_resource_instance_of(surface, &wl_surface_interface, &surface_impl)) return 0;
    Surf *s = wl_resource_get_user_data(surface);
    return s && xwl_client && s->client == xwl_client && s->role == R_NONE && !s->xw && !s->xdg && !s->sub && !s->xwrole;
}
/* ... and from now on it has that role: no other role may be given to it (wayland.xml, wl_surface) */
void wlx_surface_role(struct wl_resource *surface) {
    Surf *s = surface && wl_resource_instance_of(surface, &wl_surface_interface, &surface_impl) ? wl_resource_get_user_data(surface) : NULL;
    if (s) s->xwrole = 1;
}
static int xattach(Surf *s, XWin *w, const XWinInfo *in) {
    if (!s || s->role != R_NONE || s->xw) return 0;
    s->xw = w;
    s->sent_configure = 1;                                  /* no xdg configure: X sizes it */
    snprintf(s->title, sizeof s->title, "%s", in->title ? in->title : "");
    snprintf(s->app_id, sizeof s->app_id, "%s", in->app_id ? in->app_id : "");
    snprintf(s->app_alt, sizeof s->app_alt, "%s", in->app_alt ? in->app_alt : "");
    s->csd = in->csd;
    s->own_w = in->width;
    s->own_h = in->height;
    if (in->popup) { s->role = R_POPUP; s->xpop = 1; s->xx = in->x; s->xy = in->y; }
    else s->role = R_TOPLEVEL;
    if (s->content) surface_commit_role(s);                 /* it already had a buffer */
    return s->id;
}

void wlx_detach(int sid) {
    Surf *s = find(sid);
    if (!s) return;
    if (s->role == R_TOPLEVEL && s->mapped) emit(s, "unmap", "{}");
    if (s->role == R_POPUP) unmap_popup(s);
    key_focus_gone(s);
    if (pointer_focus == s) { pointer_focus = NULL; buttons_held = 0; }
    if (fs_surf == s) { fs_surf = NULL; damage_add((Box){ 0, 0, ui.width, ui.height }); }
    if (s->node) damage_node(s);
    ui.dirty = 1;
    s->mapped = 0;
    s->xw = NULL;
    s->xpop = 0;
    s->role = R_NONE;
}

/* WM_TRANSIENT_FOR and _NET_WM_STATE_MODAL: the window it belongs to (0: none), as xdg_toplevel.set_parent and
 * xdg-dialog-v1 do for a Wayland window ("parent" event; a modal one takes its owner's input). Only another X
 * window's toplevel can be the owner; a loop is ignored (set_owner). */
void wlx_set_parent(int sid, int parent_sid, int modal) {
    Surf *s = find(sid), *p = parent_sid ? find(parent_sid) : NULL;
    if (!s || !s->xw || s->role != R_TOPLEVEL) return;
    if (p && (!p->xw || p->role != R_TOPLEVEL || p == s)) p = NULL;
    set_owner(s, p, NULL);
    set_modal(s, modal);
}
/* WM_HINTS urgency or _NET_WM_STATE_DEMANDS_ATTENTION ("attention"), or a _NET_ACTIVE_WINDOW request LordOS grants
 * ("activate"): what xdg_activation_v1.activate tells the theme for a Wayland window (sdk/desktopmodel.js). */
void wlx_attention(int sid, int granted) {
    Surf *s = find(sid);
    if (!s || !s->xw || s->role != R_TOPLEVEL || !s->mapped) return;
    emit(s, granted ? "activate" : "attention", "{}");
}
/* _NET_WM_STATE_SKIP_TASKBAR changed while it is shown (the map carries it the first time). */
void wlx_skip_taskbar(int sid, int skip) {
    Surf *s = find(sid);
    if (!s || !s->xw || s->role != R_TOPLEVEL || !s->mapped) return;
    emit(s, "taskbar", "{\"skip\":%s}", skip ? "true" : "false");
}
/* _NET_WM_STATE_SKIP_PAGER changed while it is shown: left out of the Overview (the map carries it the first time). */
void wlx_skip_pager(int sid, int skip) {
    Surf *s = find(sid);
    if (!s || !s->xw || s->role != R_TOPLEVEL || !s->mapped) return;
    emit(s, "pager", "{\"skip\":%s}", skip ? "true" : "false");
}
/* _NET_WM_STATE_ABOVE / _BELOW changed while it is shown: the window's layer in the theme (sdk/desktopmodel.js
 * stackOrder). The map carries it the first time. */
void wlx_layer(int sid, int layer) {
    Surf *s = find(sid);
    if (!s || !s->xw || s->role != R_TOPLEVEL || !s->mapped) return;
    emit(s, "layer", "{\"layer\":%d}", layer > 0 ? 1 : layer < 0 ? -1 : 0);
}
/* _NET_WM_ICON: the image xwm.c picked (x11_net_wm_icon_pick), copied here within wlicon.h's limits and budget, as
 * the window's own icon (what xdg_toplevel_icon_v1 gives a Wayland window); NULL clears it. */
void wlx_set_icon(int sid, const uint8_t *argb_le, int w, int h) {
    Surf *s = find(sid);
    if (!s || !s->xw || s->role != R_TOPLEVEL) return;
    WlIcon *ic = argb_le ? wlicon_from_net(argb_le, w, h) : NULL;
    if (argb_le && !ic) return;                             /* past the limits: the old one stays */
    if (!ic && !s->icon) return;
    wlicon_unref(s->icon);
    s->icon = ic;
    if (s->mapped) emit(s, "icon", "{\"size\":%d}", ic ? ic->size : 0);
}
/* _NET_WORKAREA: the work area of the first display (logical; the menu bar and Dock out, wl_set_work_areas), or
 * the display itself while the theme hasn't said. 0 if there is no display. */
int wlx_work_area(int *x, int *y, int *w, int *h) {
    for (int i = 0; i < OUT_MAX; i++) {
        if (!oslots[i].used) continue;
        const WlOutput *o = &oslots[i].o;
        if (warea[i].w > 0 && warea[i].h > 0) { *x = warea[i].x; *y = warea[i].y; *w = warea[i].w; *h = warea[i].h; }
        else { *x = o->x; *y = o->y; *w = o->w; *h = o->h; }
        return 1;
    }
    return 0;
}

void wlx_set_title(int sid, const char *t) {
    Surf *s = find(sid);
    if (!s) return;
    if (s->role == R_TOPLEVEL) set_title(s, t);
    else snprintf(s->title, sizeof s->title, "%s", t);
}

void wlx_popup_moved(int sid, int x, int y) {
    Surf *s = find(sid);
    if (!s || !s->xpop || (s->xx == x && s->xy == y)) return;
    popup_box_damage(s);
    s->xx = x;
    s->xy = y;
    popup_box_damage(s);
}

void wlx_request(int sid, int what, int arg) {
    Surf *s = find(sid);
    if (!s || s->role != R_TOPLEVEL) return;
    switch (what) {
    case XREQ_MOVE: if (s->mapped) { buttons_held = 0; emit(s, "move", "{\"x\":%.0f,\"y\":%.0f}", press_x, press_y); } break;
    case XREQ_RESIZE: if (s->mapped) { buttons_held = 0; emit(s, "resize", "{\"edges\":%d,\"x\":%.0f,\"y\":%.0f}", arg, press_x, press_y); } break;
    case XREQ_MAXIMIZE: if (s->mapped) emit(s, "maximize", "{}"); break;
    case XREQ_UNMAXIMIZE: if (s->mapped) emit(s, "unmaximize", "{}"); break;
    case XREQ_MINIMIZE: if (s->mapped) emit(s, "minimize", "{}"); break;
    case XREQ_FULLSCREEN: enter_fullscreen(s); break;
    case XREQ_UNFULLSCREEN: leave_fullscreen(s); break;
    default: break;
    }
}

void wlx_fullscreen_rect(int *x, int *y, int *w, int *h) {
    float fx, fy, fw, fh;
    fs_rect(&fx, &fy, &fw, &fh);
    *x = (int)fx; *y = (int)fy; *w = (int)fw; *h = (int)fh;
}

/* Drag and drop with X apps (xwm.c, "drag and drop"). A Wayland drag over an X window: the data of the type
 * the X window asked for, from the drag's own source or LordOS's paths, only while it's over that window or
 * dropped there. */
int wlx_dnd_send(const char *mime, int fd) {
    if (xdt.on && xdt.lord && xdt.lord == lord_gen) {
        for (size_t i = 0; i < NLORD_MIMES; i++) {
            if (strcmp(lord_mimes[i], mime)) continue;
            if (!strcmp(mime, "text/uri-list")) send_bytes(fd, lord_uris, lord_uris_len);
            else send_bytes(fd, lord_text, lord_text_len);
            return 0;
        }
    } else if (xdt.on && xdt.src) {
        for (int i = 0; i < xdt.src->nmimes; i++)
            if (!strcmp(xdt.src->mimes[i], mime)) { wl_data_source_send_send(xdt.src->res, mime, fd); close(fd); return 0; }
    }
    close(fd);
    return -1;
}
void wlx_dnd_status(int accept, uint32_t action) {
    if (!xdt.on || xdt.dropped || !drag.on) return;
    if (accept && !(action & dnd_source_actions())) action = dnd_x_want();   /* only what the source allows */
    xdt.accept = accept;
    xdt.action = accept ? action : 0;
    Source *s = xdt.src;
    if (!s) return;
    const char *mime = s->nmimes ? s->mimes[0] : NULL;     /* XDND doesn't say which type: a file list if it has one */
    for (int i = 0; i < s->nmimes; i++) if (!strcmp(s->mimes[i], "text/uri-list")) mime = s->mimes[i];
    wl_data_source_send_target(s->res, accept ? mime : NULL);
    if (wl_resource_get_version(s->res) >= 3) wl_data_source_send_action(s->res, xdt.action);
}
void wlx_dnd_finished(int accepted, uint32_t action) {
    Source *s = xdt.src;
    memset(&xdt, 0, sizeof xdt);
    if (!s) return;
    if (!accepted) { wl_data_source_send_cancelled(s->res); return; }
    if (wl_resource_get_version(s->res) >= 3) {
        wl_data_source_send_action(s->res, action);
        wl_data_source_send_dnd_finished(s->res);
    }
}

/* An X app's drag outside the X windows: a drag with no Source while its button is still down on its window.
 * Its files are kept from LordOS until xwm says otherwise (wlx_xdrag_trust). */
int wlx_xdrag_begin(const char *const *mimes, int n) {
    if (!dpy || !xwl_client || drag.on || buttons_held <= 0 || !pointer_focus || pointer_focus->client != xwl_client) return 0;
    memset(&drag, 0, sizeof drag);
    drag.on = drag.xsrc = 1;
    drag.client = xwl_client;
    drag.contained = 1;
    drag.xacts = DND_COPY;
    xsrc_gen++;
    nxsrc = 0;
    for (int i = 0; i < n && nxsrc < MAX_MIMES; i++)
        if (strlen(mimes[i]) < sizeof xsrc_mimes[0]) snprintf(xsrc_mimes[nxsrc++], sizeof xsrc_mimes[0], "%s", mimes[i]);
    if (getenv("LORD_WL_DEBUG")) for (int i = 0; i < nxsrc; i++) fprintf(stderr, "wayland: X drag type %s\n", xsrc_mimes[i]);
    return 1;
}
void wlx_xdrag_action(uint32_t actions) {
    actions &= DND_ALL;
    if (!drag.on || !drag.xsrc || !actions || actions == drag.xacts) return;
    drag.xacts = actions;
    if (drag.offer && wl_resource_get_version(drag.offer->res) >= 3) wl_data_offer_send_source_actions(drag.offer->res, actions);
    if (drag.offer) dnd_choose(drag.offer);
}
void wlx_xdrag_trust(int ok) {
    if (!drag.on || !drag.xsrc) return;
    drag.contained = !ok;
    if (ok && drag.xmoved && !drag.focus) dnd_over_lord();    /* over LordOS already */
}
int wlx_xdrag_drop(void) {
    if (!dpy) return 0;
    if (!drag.on || !drag.xsrc) return in_drop.x ? 2 : 0;
    DOffer *o = drag.offer;
    int ok = drag.focus && drag.dev && o && o->accepted && (wl_resource_get_version(o->res) < 3 || o->action) && wl__input(drag.focus->client, DROIDAGENT_PRESS);
    if (ok) {
        wl_data_device_send_drop(drag.dev);
        o->dropped = 1;
    }
    dnd_leave();                        /* the session ends; the dropped offer still reads until it finishes */
    dnd_end();
    return ok;
}
void wlx_xdrag_end(void) {
    if (dpy && drag.on && drag.xsrc) { dnd_leave(); dnd_end(); }
    if (in_drop.x) in_drop_cancel();
}
void wlx_send_bytes(int fd, const void *data, size_t n) { send_bytes(fd, data, n); }

/* What an X11 app copied: LordOS's clipboard (the next wl_flush offers it to the focused Wayland app
 * and cancels a Wayland app's selection). */
void wlx_clip_text(const char *t, size_t n, const char *origin, int sensitive) {
    term_set_clipboard(t, n);
    term_clipboard_mark(origin && origin[0] ? origin : "x11", sensitive != 0);
}

void wlx_clip_png(const unsigned char *png, size_t n, const char *origin, int sensitive) {
    if (n < 8 || memcmp(png, "\x89PNG\r\n\x1a\n", 8)) return;
    if (selection) { wl_data_source_send_cancelled(selection->res); selection = NULL; }
    clip_offer_gen++;
    clip_sel_gen++;
    store_png(png, n);
    snprintf(clip_img_origin, sizeof clip_img_origin, "%s", origin && origin[0] ? origin : "x11");
    clip_img_sensitive = sensitive != 0;
    offer_to_focus();
}

void wlx_primary_text(const char *t, size_t n) {
    if (prim_src) { zwp_primary_selection_source_v1_send_cancelled(prim_src->res); prim_src = NULL; }
    prim_req++;
    prim_store(t, n, key_focus ? client_pid(key_focus->client) : 0);     /* an X11 app's: Xwayland has the keyboard */
}

/* LordOS's own selection (a text field, the Terminal): the app that had it is told it no longer does. Empty or
 * over CLIP_MAX: nothing changes. */
int wl_set_primary(const char *t, size_t n) {
    if (!t || !n || n > CLIP_MAX) return -1;
    if (prim_text && prim_len == n && !memcmp(prim_text, t, n) && !prim_pid) return 0;   /* the same selection again */
    if (prim_src) { zwp_primary_selection_source_v1_send_cancelled(prim_src->res); prim_src = NULL; }
    prim_req++;
    prim_store(t, n, 0);
    if (dpy) wl_display_flush_clients(dpy);
    return 0;
}

const char *wl_primary(size_t *n) {
    *n = prim_text ? prim_len : 0;
    return prim_text ? prim_text : "";
}

void wl_primary_paste(int on) {
    if (prim_paste == !!on) return;
    prim_paste = !!on;
    prim_offer_focus();                 /* the app with the keyboard gets the selection back, or loses it */
    if (dpy) wl_display_flush_clients(dpy);
}
int wl_primary_paste_on(void) { return prim_paste; }

const char *wl_focus_primary(size_t *n) {
    if (!dpy || !key_focus || !prim_text || !prim_len || !prim_pid || client_pid(key_focus->client) != prim_pid) return NULL;
    *n = prim_len;
    return prim_text;
}

const char *wlx_primary(size_t *n, unsigned *gen) {
    *n = prim_paste && prim_text ? prim_len : 0;          /* middle-click paste off: X apps get none either */
    *gen = prim_gen;
    return prim_text && prim_paste ? prim_text : "";
}

int wl_idle_inhibited(void) {
    if (!inhibitors.next) return 0;     /* before wl_start */
    struct wl_resource *r;
    wl_resource_for_each(r, &inhibitors) {
        struct wl_resource *sr = wl_resource_get_user_data(r);
        for (int i = 0; i < MAX_SURF; i++) if (surfs[i] && surfs[i]->res == sr && surfs[i]->mapped) return 1;
    }
    return 0;
}
