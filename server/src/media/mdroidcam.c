/* mdroidcam.c — the computer's camera for Android apps, lord-server's side (see mdroidcam.h). */
#include "mdroidcam.h"
#include "droidcamhub.h"
#include "media_int.h"
#include "mstudio.h"
#include "mstudiohub.h"
#include "../droid/droid_admin.h"
#include "../droid/droidagent.h"
#include "../fw/rules.h"
#include "../sec/capgate.h"
#include "../sec/perms.h"
#include "../sec/restrict.h"
#include "../sound/snd.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/videodev2.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <time.h>
#include <unistd.h>

#define V4L_SYS "/sys/class/video4linux"

static struct {
    int id;                          /* the writer's MediaSrc, 0 none */
    int ready;                       /* it set the format and wrote the first picture */
    int readers, cam_open, trouble;  /* what it says (DCW_*) */
    int sent_show, sent_quiet;       /* the last MM_STUDIO_CAM (-1: none yet) */
    double sent_at;
    int no_camera;                   /* no real camera could be opened by lord-server */
    int agent;                       /* the readers came while an AI agent drove the input: until they are gone */
    int others;
    dev_t rdev;
    int device, missing;
    ino_t run;                       /* the Android that runs now (its unit's cgroup), 0 none */
    ino_t lent;                      /* the one the device was lent to */
    int running, frozen;
    double tick_at, device_at;
    double spawns[3];
    int spawn_i, failed;
    char choice[32];                 /* the camera's name, "" the first */
    char camera[64];                 /* the open one */
    char last[640];
} dc = { .sent_show = -1 };
static void (*emit)(const char *kind, const char *json);

static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }

/* a video4linux device's name from sysfs, without opening it (opening a USB camera wakes it) */
static int sys_name(int i, char *out, size_t n) {
    char p[64];
    snprintf(p, sizeof p, V4L_SYS "/video%d/name", i);
    int fd = open(p, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    ssize_t r = read(fd, out, n - 1);
    close(fd);
    if (r <= 0) return -1;
    out[r] = 0;
    out[strcspn(out, "\n")] = 0;
    return 0;
}

/* The person's loopback, opened read-write for its writer: a V4L2 character device whose driver is v4l2loopback and
 * whose card is theirs (their own before the shared one); -1 when there is none */
static int loopback_open(void) {
    int best = -1, kind = 0;
    char name[64];
    for (int i = 0; i < 64; i++) {
        if (sys_name(i, name, sizeof name)) continue;
        int k = droidcam_card(name, getuid());
        if (k >= DROIDCAM_SHARED && k > kind) { kind = k; best = i; }
    }
    if (best < 0) return -1;
    char dev[32];
    snprintf(dev, sizeof dev, "/dev/video%d", best);
    int fd = capgate_video_open(dev, O_RDWR | O_NONBLOCK | O_NOFOLLOW);
    if (fd < 0) return -1;
    struct stat st;
    struct v4l2_capability cap;
    memset(&cap, 0, sizeof cap);
    if (fstat(fd, &st) || !S_ISCHR(st.st_mode) || major(st.st_rdev) != STUDIO_V4L2_MAJOR || ioctl(fd, VIDIOC_QUERYCAP, &cap) ||
        strcmp((const char *)cap.driver, DROIDCAM_DRIVER) || droidcam_card((const char *)cap.card, getuid()) != kind) {
        close(fd);
        return -1;
    }
    dc.rdev = st.st_rdev;
    return fd;
}

/* why there is no device: what the package's modprobe.d file says */
static int missing_why(void) {
    char b[4096];
    int fd = open(DROIDCAM_CONF, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return 0;
    ssize_t n = read(fd, b, sizeof b);
    close(fd);
    return n > 0 ? droidcam_conf(b, (size_t)n, getuid()) : 0;
}

/* /dev/video<i> opened for the writer when it is a camera; a loopback (OBS's, someone's own) only when chosen by name */
static int camera_at(int i, int chosen, char *name, size_t n) {
    char dev[32];
    snprintf(dev, sizeof dev, "/dev/video%d", i);
    int fd = capgate_video_open(dev, O_RDWR | O_NONBLOCK);
    if (fd < 0) return -1;
    struct v4l2_capability cap;
    memset(&cap, 0, sizeof cap);
    if (ioctl(fd, VIDIOC_QUERYCAP, &cap)) { close(fd); return -1; }
    uint32_t caps = (cap.capabilities & V4L2_CAP_DEVICE_CAPS) ? cap.device_caps : cap.capabilities;
    const char *card = (const char *)cap.card;
    if (!(caps & V4L2_CAP_VIDEO_CAPTURE) || !(caps & V4L2_CAP_STREAMING) || droidcam_card_is_android(card) || mstudio_is_loopback_card(card) ||
        (!chosen && !strcmp((const char *)cap.driver, DROIDCAM_DRIVER))) { close(fd); return -1; }
    snprintf(name, n, "%s", card);
    return fd;
}

/* the chosen camera, or the first one when it isn't there */
static int open_real_camera(char *name, size_t n) {
    char sys[64];
    for (int pass = dc.choice[0] ? 0 : 1; pass < 2; pass++)
        for (int i = 0; i < 64; i++) {
            if (sys_name(i, sys, sizeof sys) || droidcam_card_is_android(sys) || mstudio_is_loopback_card(sys)) continue;
            /* V4L2's card is 31 bytes, sysfs's name may be longer */
            if (!pass && strncmp(sys, dc.choice, strlen(dc.choice))) continue;
            int fd = camera_at(i, !pass, name, n);
            if (fd >= 0) return fd;
        }
    return -1;
}

static MediaSrc *writer(void) {
    MediaSrc *s = dc.id ? media_src_get(dc.id) : NULL;
    if (s && s->studio != DROIDCAM_SRC) s = NULL;
    if (!s) dc.id = 0;
    return s;
}

static void reset(void) {
    dc.id = dc.ready = dc.readers = dc.cam_open = dc.trouble = dc.no_camera = dc.others = 0;        /* not dc.agent: Android may still read when the next writer starts */
    dc.sent_show = -1;
    dc.sent_quiet = 0;
    dc.camera[0] = 0;
}

static void stop(MediaSrc *s) {
    media_src_close(s);              /* its socket closes: it closes the camera and ends, or is killed */
    reset();
}

static MediaSrc *spawn(double t) {
    double oldest = dc.spawns[dc.spawn_i];
    if (oldest > 0 && t - oldest < 60) {                  /* the fourth in a minute: until the switch is turned on again */
        dc.failed = 1;
        fprintf(stderr, "android camera: lord-media ended 3 times in a minute; Android's camera is off\n");
        return NULL;
    }
    int fd = loopback_open();
    if (fd < 0) { dc.device = 0; return NULL; }
    MediaSrc *s = media_src_new(SK_CAMERA, DROIDCAM_APP);
    if (!s) { close(fd); return NULL; }
    char params[32];
    snprintf(params, sizeof params, "uid=%u\n", (unsigned)getuid());
    s->sock = media_spawn(MK_DROIDCAM, params, &fd, 1, &s->pid);
    close(fd);
    if (s->sock < 0) { media_src_close(s); dc.failed = 1; return NULL; }
    s->studio = DROIDCAM_SRC;
    dc.spawns[dc.spawn_i] = t;
    dc.spawn_i = (dc.spawn_i + 1) % 3;
    reset();
    dc.id = s->id;
    return s;
}

static void facts(DroidCamIn *in) {
    memset(in, 0, sizeof *in);
    in->gate = capgate_closed() || mstudio_hub_is_off();
    in->allowed = perm_get(DROIDCAM_APP, PERM_CAMERA) == PERM_ALLOW;
    /* "no camera" for LordOS's own apps covers it too: lord-media opens the camera for Android as it does for them */
    in->restricted = restrict_blocks("lordos:android", FW_R_NO_CAMERA) || restrict_blocks("lordos", FW_R_NO_CAMERA);
    in->device = dc.device;
    in->running = dc.running;
    in->frozen = dc.frozen;
    in->lent = dc.run && dc.lent == dc.run;
    in->readers = dc.readers;
    in->others = dc.others;
    in->agent = dc.agent;
    in->failed = dc.failed;
}

/* the person's Android: the unit's cgroup is a new directory at every start */
static void look_android(void) {
    int frozen = 0;
    char unit[64], p[256];
    struct stat st;
    dc.running = droida_running(getuid(), &frozen);
    dc.frozen = dc.running && frozen;
    dc.run = 0;
    if (dc.running && !droida_unit(getuid(), unit, sizeof unit)) {
        snprintf(p, sizeof p, "%s/%s", DROIDA_CGROUP, unit);
        if (!stat(p, &st)) dc.run = st.st_ino;
    }
    if (dc.lent && dc.lent != dc.run) dc.lent = 0;
}

static void changed(void) {
    char j[sizeof dc.last];
    if (mdroidcam_status(j, sizeof j) || !strcmp(j, dc.last)) return;
    snprintf(dc.last, sizeof dc.last, "%s", j);
    if (emit) emit("android-camera", j);
}

/* the camera, or a card, for what holds now */
static void drive(MediaSrc *s, const DroidCamIn *in, double t) {
    int show = droidcam_show(in), quiet = in->frozen;
    /* asked for but not open (busy, unplugged, none): again every 3 s while somebody reads */
    int retry = show == DROIDCAM_SHOW_CAMERA && dc.sent_show == show && !dc.cam_open && t - dc.sent_at > 3;
    if (show == dc.sent_show && quiet == dc.sent_quiet && !retry) return;
    int fd = -1;
    if (show == DROIDCAM_SHOW_CAMERA) {
        fd = open_real_camera(dc.camera, sizeof dc.camera);
        dc.no_camera = fd < 0;
    } else dc.no_camera = 0;
    if (fd < 0) dc.camera[0] = 0;
    int64_t v[6] = { fd < 0 && show == DROIDCAM_SHOW_CAMERA ? DROIDCAM_SHOW_IDLE : show, 0, quiet, 0, 0, 0 };
    /* the camera may be open from here until the writer says it isn't: the indicator is never late. Not on a retry of
     * one that just refused (busy): the writer answers in milliseconds, and the indicator would blink every 3 s */
    if (!mp_send(s->sock, MM_STUDIO_CAM, 0, v, NULL, 0, fd >= 0 ? &fd : NULL, fd >= 0 ? 1 : 0)) {
        dc.sent_show = show;
        dc.sent_quiet = quiet;
        if (fd >= 0 && !(retry && dc.trouble)) dc.cam_open = 1;
    }
    if (fd >= 0) close(fd);
    dc.sent_at = t;
}

void mdroidcam_tick(void) {
    double t = now_s();
    if (t < dc.tick_at) return;
    MediaSrc *s = writer();
    dc.tick_at = t + 5.0;                                    /* the switch is on, but Android isn't running */
    int wanted = perm_get(DROIDCAM_APP, PERM_CAMERA) == PERM_ALLOW;
    if (!s && !wanted && !dc.lent) { dc.device_at = 0; changed(); return; }     /* off: nothing to look at */
    if (s && s->sock < 0) { media_src_close(s); reset(); s = NULL; }                 /* it ended: started again below */
    look_android();
    if (s || dc.running) dc.tick_at = t + 1.0;
    if (!s && t >= dc.device_at) {
        int fd = capgate_closed() || mstudio_hub_is_off() ? -1 : loopback_open();
        dc.device = fd >= 0;
        if (fd >= 0) close(fd);
        dc.missing = dc.device ? 0 : missing_why();
        dc.device_at = t + 5;
    }
    DroidCamIn in;
    facts(&in);
    int want = droidcam_writer(&in);
    if (!s && want) { s = spawn(t); facts(&in); }
    else if (s && !want) { stop(s); s = NULL; }
    if (s && dc.ready && s->sock >= 0) {
        /* who else reads it: a program of the session that opened Android's device would get the camera in Android's name */
        pid_t pids[4];
        dc.others = dc.readers > 0 ? studio_scan_readers("/proc", dc.rdev, getpid(), getuid(), pids, 4) : 0;
        in.others = dc.others;
        drive(s, &in, t);
    }
    changed();
}

double mdroidcam_timeout(void) {
    if (!writer() && !dc.lent && perm_get(DROIDCAM_APP, PERM_CAMERA) != PERM_ALLOW) return -1;
    double left = (dc.tick_at - now_s()) * 1000;
    return left < 0 ? 0 : left;
}

void mdroidcam_changed(void) {
    dc.tick_at = 0;
    dc.device_at = 0;
    dc.failed = 0;
    memset(dc.spawns, 0, sizeof dc.spawns);
}

void mdroidcam_readers(int src_id, const int64_t v[6]) {
    int64_t readers = v[0], cam_open = v[1], what = v[2], why = v[3];
    MediaSrc *s = writer();
    if (!s || s->id != src_id) return;
    if (readers < 0 || readers > 1024 || (cam_open != 0 && cam_open != 1) || what < 0 || what > DROIDCAM_SHOW_OFF || why < 0 || why >= DCW_COUNT) return;
    /* an agent's tap that opens a camera app doesn't open the camera, not even once the agent has let go of the input */
    dc.agent = droidcam_agent(dc.agent, dc.readers, (int)readers, v[4] != 0, droidagent_now());
    dc.ready = 1;
    dc.readers = (int)readers;
    dc.cam_open = (int)cam_open;
    dc.trouble = (int)why;
    if (!cam_open) dc.camera[0] = 0;
    dc.tick_at = 0;
}

int mdroidcam_is_writer(int src_id) { return src_id > 0 && dc.id == src_id && writer() != NULL; }

void mdroidcam_lent(int on) {
    if (on) look_android();
    dc.lent = on ? dc.run : 0;
    dc.tick_at = 0;
}

int mdroidcam_choose(const char *name) {
    if (name && *name && !droidcam_name_ok(name)) return -1;
    if (!strcmp(name ? name : "", dc.choice)) return 0;
    snprintf(dc.choice, sizeof dc.choice, "%s", name ? name : "");
    if (dc.sent_show == DROIDCAM_SHOW_CAMERA) dc.sent_show = -1;        /* the new one now, for whoever reads */
    dc.tick_at = 0;
    return 0;
}
const char *mdroidcam_chosen(void) { return dc.choice; }

int mdroidcam_status(char *json, size_t n) {
    static const char *const miss[] = { "driver", "restart", "account" };
    static const char *const trouble[DCW_COUNT] = { "", "busy", "gone", "format" };
    char cam[160], choice[160];
    DroidCamIn in;
    facts(&in);
    media_json_str(cam, sizeof cam, dc.cam_open ? dc.camera : "");
    media_json_str(choice, sizeof choice, dc.choice);
    int reading = dc.readers > 0 && droidcam_show(&in) == DROIDCAM_SHOW_CAMERA && !dc.cam_open;
#define B(x) ((x) ? "true" : "false")
    int r = snprintf(json, n, "{\"on\":%s,\"lend\":%s,\"lent\":%s,\"writer\":%s,\"device\":%s,\"missing\":\"%s\",\"why\":\"%s\",\"camera\":%s,"
                     "\"chosen\":%s,\"trouble\":\"%s\"}", B(dc.cam_open), B(droidcam_lend(&in) && dc.ready), B(in.lent), B(writer() && dc.ready), B(dc.device),
                     dc.device || !in.allowed ? "" : miss[dc.missing < 0 || dc.missing > 2 ? 0 : dc.missing], droidcam_why(&in), cam, choice,
                     !reading ? "" : dc.no_camera ? "none" : trouble[dc.trouble]);
#undef B
    return r < 0 || (size_t)r >= n ? -1 : 0;
}

int mdroidcam_open(void) { return dc.id && (dc.cam_open || dc.sent_show == DROIDCAM_SHOW_CAMERA); }

/* Android's microphone, the same rule (sound/snd.h): a recording an agent set off is muted, and the person told */
static int android_records(int known) {
    if (!known && !droidagent_now()) return 0;
    fprintf(stderr, "android: a recording an AI agent set off stays muted\n");
    if (emit) emit("android-mic-agent", "{}");
    return 1;
}
void mdroidcam_on_change(void (*fn)(const char *kind, const char *json)) { emit = fn; snd_on_android_recording(android_records); }
