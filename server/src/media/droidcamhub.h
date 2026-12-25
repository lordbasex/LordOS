/* droidcamhub.h — the computer's camera for Android apps, the parts that are plain logic (LordOS-bridge docs/PHASES.md
 * X19–X24, approved 2026-12-07; docs/ANDROID-CAMERA.md). mdroidcam.c runs the one lord-media job that writes the
 * person's "LordOS Android" v4l2loopback device; this file says which devices are Android's, what the job shows and why
 * the camera is or isn't open. No lord-server state here, so build/droidcam-test checks it alone. */
#ifndef LORD_MEDIA_DROIDCAMHUB_H
#define LORD_MEDIA_DROIDCAMHUB_H

#include <stddef.h>
#include <sys/types.h>

/* the loopbacks' label: "LordOS Android <uid>" is that person's; "LordOS Android" alone is a one-person computer's (the
 * Raspberry Pi's kernel module line; lord-droid refuses to lend it once there are two people). The package's modprobe.d
 * file sets them (tools/iso/mkdeb-studiocamera.sh; studio_package_test.sh keeps them in step). */
#define DROIDCAM_CARD "LordOS Android"
#define DROIDCAM_DRIVER "v4l2 loopback"
#define DROIDCAM_CONF "/etc/modprobe.d/lordos-studio.conf"
/* what the device says for as long as it is lent: Android's camera service reads the format once and then trusts it */
#define DROIDCAM_W 1280
#define DROIDCAM_H 720
#define DROIDCAM_FPS 30

enum { DROIDCAM_NOT = 0, DROIDCAM_OTHER, DROIDCAM_SHARED, DROIDCAM_OWN };
/* whose a V4L2 card is: not Android's, another person's, the shared one, uid's own. Anything that starts with the label
 * and isn't exactly one of the forms is DROIDCAM_OTHER: never written, and never offered as a camera. */
int droidcam_card(const char *card, uid_t uid);
/* a V4L2 card that is one of the Android loopbacks, whoever's: left out of every list of cameras */
int droidcam_card_is_android(const char *card);

/* What the package's modprobe.d file says about uid's device, when the device isn't there: 1 its label is in the file
 * (the module was loaded before that: a restart brings it), 2 the file has Android devices, but not this person's, 0
 * neither (the package is missing or older) */
int droidcam_conf(const char *text, size_t n, uid_t uid);

enum { DROIDCAM_SHOW_IDLE = 0, DROIDCAM_SHOW_CAMERA = 1, DROIDCAM_SHOW_OFF = 2 };
typedef struct {
    int gate;               /* a QA desktop: no camera at all (sec/capgate.h) */
    int allowed;            /* the person's switch: the camera permission of the app "android" */
    int restricted;         /* the firewall's "no camera" for Android */
    int device;             /* the person's loopback is there */
    int running, frozen;    /* Android */
    int lent;               /* lord-droid lent the loopback to the Android that runs now */
    int readers;            /* streaming from it (v4l2loopback's client-usage event) */
    int others;             /* processes of the person's own session that have it open (not Android) */
    int agent;              /* the reader came while an AI agent drove the input */
    int failed;             /* the helper ended too often */
} DroidCamIn;
/* whether the writer runs: it has to be there before the lend and until the return, so Android never sees a device
 * without a picture; nothing runs while the switch is off and nothing is lent */
int droidcam_writer(const DroidCamIn *in);
/* whether the loopback should be lent to Android now */
int droidcam_lend(const DroidCamIn *in);
/* DROIDCAM_SHOW_*: the real camera is open only for DROIDCAM_SHOW_CAMERA */
int droidcam_show(const DroidCamIn *in);
/* The readers as v4l2loopback's client-usage events tell them. Its queue holds one event, so a stream closed and opened
 * again before the helper looks is one event with the same count; the kernel's sequence number still counts both. */
typedef struct { int readers, have; unsigned seq; int arrived; } DroidCamUse;
/* one event: count, its sequence number. 1 when there is something to tell lord-server; arrived is set (until the caller
 * clears it) when somebody may have begun to read since the last time, seen or missed */
int droidcam_use_event(DroidCamUse *u, int count, unsigned seq);
/* Whether the stream is an agent's doing (DroidCamIn.agent), kept from message to message: decided whenever somebody may
 * have begun to read (was: the count before; arrived: the helper's), and once it is the agent's it stays so until nobody
 * reads, whoever the last input was by then. agent_now: droid/droidagent.h */
int droidcam_agent(int agent, int was, int readers, int arrived, int agent_now);
/* one word for Settings (sdk/androidcammodel.js words it): "gate", "off", "restricted", "device", "stopped", "failed",
 * "waiting" (nothing lent yet), "ready" (lent, nobody reads), "paused" (Android is frozen), "shared" (another program
 * reads Android's device), "agent", or "reading" (the camera should be on) */
const char *droidcam_why(const DroidCamIn *in);

/* a camera's name as settings keep it: printable, 1..31 bytes (V4L2's card), no quote or backslash */
int droidcam_name_ok(const char *name);

/* the largest even-sided box of a sw × sh picture inside dw × dh, centred: 0, or -1 for a size that isn't a picture's */
int droidcam_fit(int sw, int sh, int dw, int dh, int *x, int *y, int *w, int *h);
/* a camera's buffer can go to Android as it is: a JPEG (starts and, zero padding apart, ends like one) no longer than max.
 * Returns the length to write (without the padding), 0 when it isn't one. Only the markers: Android decodes it. */
size_t droidcam_jpeg(const unsigned char *p, size_t n, size_t max);

#endif
