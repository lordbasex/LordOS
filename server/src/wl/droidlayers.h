/* droidlayers.h — which Android app drew what an Android window shows (protocols/lordos-layer-source-v1.xml).
 *
 * A window of Android's keeps the name of the task's app, even while another package's screen is drawn in it: a permission
 * question, the package installer, the share sheet. Android's composer (LordOS's image, from the patch
 * "hwcomposer-layer-owner") says with each layer's buffer which app owns it, by the uid SurfaceFlinger recorded, never by
 * a name an app can give. An AI agent's input goes to an Android window only while EVERY layer in it is the allowed app's
 * (hands.c droid_gate, and again at the very moment it is sent: droidagent_gate). What isn't told is refused, so with an
 * image that doesn't speak this protocol no agent acts in any Android app.
 *
 * That is what the refusal and its words come from. Who decides is Android's input dispatcher: an agent's input goes out
 * marked with the allowed app (guard), and the dispatcher gives it to a window of that app's uid or to nobody. Until
 * Android has said that it does so (ready), no agent acts there and Settings doesn't offer it. */
#ifndef LORD_WL_DROIDLAYERS_H
#define LORD_WL_DROIDLAYERS_H

#include <stdint.h>

struct wl_client;
struct wl_display;

enum { DROIDLAYERS_UNKNOWN = 0, DROIDLAYERS_OWN = 1, DROIDLAYERS_OTHER = -1 };
#define DROIDLAYERS_PKG 255

/* one window being judged: begin, each of its layers with a picture, end */
typedef struct { const char *pkg; int frame, n, unknown, other; uint32_t uid; } DroidLayers;
void droidlayers_begin(DroidLayers *j, const char *pkg, int frame);
/* told: the composer named its owner */
void droidlayers_add(DroidLayers *j, int told, uint32_t uid, const char *owner);
int  droidlayers_end(const DroidLayers *j);

#ifndef DROIDLAYERS_PURE
void droidlayers_globals(struct wl_display *dpy, int (*android)(struct wl_client *));
/* secctx_set_gate's: 0 hides the global from this client (anyone but Android) */
int droidlayers_gate(struct wl_client *c, const char *iface);
void droidlayers_commit(int id);                                /* a surface's pending owner and frame are its own now */
int  droidlayers_frame(int id);                                 /* a window's root surface: 1 every layer is told */
int  droidlayers_owner(int id, uint32_t *uid, const char **pkg);    /* a layer's surface: 1 told */
int  droidlayers_ready(void);                                   /* Android, connected now, keeps an agent's input to the app it is for */
int  droidlayers_spoken(void);                                  /* it does, or did in this session: Settings offers the switch */
/* from here on what this client is sent is an agent's (for pkg only; NULL: allowed nothing now) or a person's */
void droidlayers_guard(struct wl_client *c, int agent, const char *pkg);
#endif
#endif
