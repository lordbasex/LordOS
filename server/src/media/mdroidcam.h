/* mdroidcam.h — the computer's camera for Android apps, lord-server's side (LordOS-bridge docs/PHASES.md X19–X24,
 * approved 2026-12-07; docs/ANDROID-CAMERA.md; AGENTS.md).
 *
 * Android sees one camera: the person's "LordOS Android <uid>" v4l2loopback device, which root's lord-droid lends to
 * their container (admin.c android-camera, asked by sdk/androidcam.js). Here one lord-media (MK_DROIDCAM) writes that
 * device, and gets the real camera's fd only while all of this holds: the person's switch is on (the camera permission
 * of "android"), no "no camera" restriction, not a QA desktop, Android runs and isn't paused, the device is lent to it,
 * somebody streams from it, and that somebody is Android and not another program of the session. When any of it stops
 * holding the camera is closed. */
#ifndef LORD_MEDIA_MDROIDCAM_H
#define LORD_MEDIA_MDROIDCAM_H

#include <stddef.h>
#include <stdint.h>

/* the app id the camera permission is saved under */
#define DROIDCAM_APP "android"

/* MediaSrc.studio of the writer (mstudio.h's STUDIO_SRC_* go to 3) */
#define DROIDCAM_SRC 4

/* from the main loop (media_reap), at most once a second: starts, stops and drives the writer; ms to the next look, -1 none */
void   mdroidcam_tick(void);
double mdroidcam_timeout(void);
/* look now: the permission, a restriction or the camera chosen changed */
void   mdroidcam_changed(void);
/* the writer's MM_STUDIO_READERS (values checked) */
void   mdroidcam_readers(int src_id, const int64_t v[6]);
/* the real camera is open for Android, or about to be (droid/droidagent.h) */
int    mdroidcam_open(void);
/* it can't be closed or driven from JS (lord.media.close) */
int    mdroidcam_is_writer(int src_id);
/* sdk/androidcam.js after root's android-camera answered: lent to the Android that runs now, or returned */
void   mdroidcam_lent(int on);
/* the camera chosen, by its name ("" the first one). 0, or -1 for a name that isn't one */
int    mdroidcam_choose(const char *name);
const char *mdroidcam_chosen(void);
/* lord.android.camera(): { on, lend, lent, writer, device, missing, why, camera, chosen, trouble } as JSON:
 *   on       the real camera is open for Android right now (the capture indicator's row)
 *   camera   the real camera's name while on
 *   lend     root should lend the device now; lent: it is lent to the Android that runs now; writer: the device has a picture
 *   missing  "" | "restart" (installed, the module was loaded before) | "account" (a person without a device) | "driver"
 *   why      droidcamhub.h droidcam_why
 *   trouble  "" | "none" (no camera) | "busy" | "gone" | "format": the camera Android asked for didn't open; tried again
 * 0, or -1 when it doesn't fit */
int    mdroidcam_status(char *json, size_t n);
/* hw event "android-camera", the same JSON, on every change (hw.c) */
void   mdroidcam_on_change(void (*emit)(const char *kind, const char *json));

#endif
