/* capgate_test.c — sec/capgate.h: a QA desktop (lord-server --hands-qa) has no camera and no microphone.
 *
 * The gate itself (open until closed, then closed for good: a video node does not open, with ENODEV), and that it is
 * the only way lord-server opens a video4linux node: no file under src/ but capgate.c may call open() on a
 * "/dev/video" path, and every place that scans or opens one calls capgate_video_open. The capture streams
 * (media/maudio.c, sound/snd.c) and a machine's USB camera and microphone (ui/js_vm.c) must ask capgate_closed.
 * Run from server/ (the Makefile does). tests/hands_e2e.py checks a real QA desktop's processes. */
#include "sec/capgate.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL: "); fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); } } while (0)

/* open() is wrapped (-Wl,--wrap=open): "/dev/video7" is a camera that is always there (/dev/null), and every open of a
 * video node is counted, so the test needs no camera and touches none */
int __real_open(const char *path, int flags, ...);
static int video_opens;
int __wrap_open(const char *path, int flags, ...) {
    if (path && !strncmp(path, "/dev/video", 10)) { video_opens++; return __real_open("/dev/null", O_RDWR | O_CLOEXEC); }
    return __real_open(path, flags, 0600);
}

static char *slurp(const char *path) {
    FILE *f = fopen(path, "re");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    rewind(f);
    char *b = malloc((size_t)n + 1);
    if (b && fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); b = NULL; }
    if (b) b[n] = 0;
    fclose(f);
    return b;
}

/* every .c under dir: a file that names a video node ("/dev/video", STUDIO_LOOPBACK_DEV, STUDIO_OBS_DEV) must not call
 * open( itself unless it also goes through the gate; the helpers (lord-media, lord-studio: other programs, which get
 * the descriptor lord-server opened) and the machines' own code (a guest's devices) are not lord-server's opens */
static int scanned, gated;
static void scan(const char *dir) {
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char p[1024];
        snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
        struct stat st;
        if (stat(p, &st)) continue;
        if (S_ISDIR(st.st_mode)) {
            if (!strcmp(p, "src/media/helper") || !strcmp(p, "src/media/studio") || !strcmp(p, "src/vm")) continue;
            scan(p);
            continue;
        }
        size_t l = strlen(p);
        if (l < 3 || strcmp(p + l - 2, ".c") || !strcmp(p, "src/sec/capgate.c")) continue;
        char *s = slurp(p);
        if (!s) continue;
        scanned++;
        int names = strstr(s, "\"/dev/video") || strstr(s, "STUDIO_LOOPBACK_DEV") || strstr(s, "STUDIO_OBS_DEV");
        int opens = 0;
        for (const char *q = s; (q = strstr(q, "open(")); q += 5) {
            /* open( itself, not fopen(, capgate_video_open(, loopback_open(, mstudio_open(… */
            if (q > s && (q[-1] == '_' || (q[-1] >= 'a' && q[-1] <= 'z') || (q[-1] >= 'A' && q[-1] <= 'Z') || (q[-1] >= '0' && q[-1] <= '9'))) continue;
            const char *end = strchr(q, '\n');
            char line[400];
            snprintf(line, sizeof line, "%.*s", (int)((end ? end : q + strlen(q)) - q), q);
            /* an open of something that is plainly not a device: a file made here, /proc, a path variable of another kind */
            if (strstr(line, "dev") || strstr(line, "STUDIO_")) opens++;
        }
        if (names) {
            int through = strstr(s, "capgate_video_open(") != NULL;
            if (through) gated++;
            CHECK(!opens, "%s names a video node and calls open() on a device itself (%d): use capgate_video_open", p, opens);
            /* a file may name a node only to check an argument's shape or to print it; the ones that open must be gated */
            if (strstr(s, "VIDIOC_QUERYCAP") || strstr(s, "MK_CAMERA")) CHECK(through, "%s reaches a video node without capgate_video_open", p);
        }
        free(s);
    }
    closedir(d);
}

static int has(const char *path, const char *needle) {
    char *s = slurp(path);
    int r = s && strstr(s, needle);
    free(s);
    return r;
}

int main(void) {
    /* open: a video node opens, anything else is refused as an argument */
    CHECK(!capgate_closed(), "the gate starts open (the person's own desktop)");
    int fd = capgate_video_open("/dev/video7", O_RDWR | O_NONBLOCK);
    CHECK(fd >= 0 && video_opens == 1, "open: a video node opens (%d, %d)", fd, video_opens);
    if (fd >= 0) { CHECK(fcntl(fd, F_GETFD) & FD_CLOEXEC, "open: close-on-exec, always"); close(fd); }
    const char *bad[] = { "/dev/null", "/dev/video", "/dev/video123", "/dev/video1x", "/dev/video-1", "/dev/video7/../null", "/dev/videox", "dev/video7", "", "/tmp/dev/video7" };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        errno = 0;
        int b = capgate_video_open(bad[i], O_RDONLY);
        CHECK(b < 0 && errno == EINVAL, "open: \"%s\" is no video node (%d, errno %d)", bad[i], b, errno);
        if (b >= 0) close(b);
    }
    errno = 0;
    CHECK(capgate_video_open(NULL, O_RDONLY) < 0 && errno == EINVAL, "open: no path");
    CHECK(video_opens == 1, "open: nothing but the one node was opened (%d)", video_opens);

    /* closed (--hands-qa): no node opens, the kernel is never asked, and it stays closed */
    capgate_close();
    CHECK(capgate_closed(), "closed: the gate says so");
    for (int i = 0; i < 100; i++) {
        char dev[32];
        snprintf(dev, sizeof dev, "/dev/video%d", i);
        errno = 0;
        int c = capgate_video_open(dev, i & 1 ? O_RDWR : O_RDONLY);
        CHECK(c < 0 && errno == ENODEV, "closed: %s does not open (%d, errno %d)", dev, c, errno);
        if (c >= 0) close(c);
    }
    CHECK(video_opens == 1, "closed: open() was never called for a video node (%d)", video_opens);
    capgate_close();
    CHECK(capgate_closed() && capgate_video_open("/dev/video0", O_RDONLY) < 0, "closed: for good");
    errno = 0;
    CHECK(capgate_video_open("/dev/null", O_RDONLY) < 0 && errno == EINVAL, "closed: a bad path is still a bad path");

    /* the gate is the only way in (the sources) */
    scan("src");
    CHECK(scanned > 300, "the sources were read (%d files; run from server/)", scanned);
    CHECK(gated >= 5, "the camera list, the Camera, LordOS Studio, an isolated app's camera and the decoder probe go through the gate (%d files)", gated);
    const char *video[] = { "src/media/media.c", "src/media/mstudio.c", "src/media/hwdec.c", "src/ui/js_media.c", "src/sec/brokercam.c", "src/media/mdroidcam.c" };
    for (size_t i = 0; i < sizeof video / sizeof video[0]; i++) CHECK(has(video[i], "capgate_video_open("), "%s opens video nodes through the gate", video[i]);
    CHECK(has("src/media/maudio.c", "if (rec && capgate_closed()) return NULL;"), "maudio_open: no capture stream while the gate is closed");
    CHECK(has("src/sound/snd.c", "if (capgate_closed()) { S.meter_source = PA_INVALID_INDEX; return -1; }") && has("src/sound/snd.c", "spec_want(&src, &direct) && !capgate_closed()"),
          "snd: no level meter and no spectrum stream while the gate is closed");
    CHECK(has("src/ui/js_vm.c", "static int mic_permitted(void) {\n    if (capgate_closed()) return 0;") && has("src/ui/js_vm.c", "static int usb_perm_ok(int perm) {\n    if (capgate_closed()) return 0;"),
          "machines: no microphone and no USB camera or sound device while the gate is closed");
    CHECK(has("src/main.c", "if (hands_qa_flag) {\n        capgate_close();\n        mstudio_hub_off();"), "main: --hands-qa closes the gate and LordOS Studio's loopback before anything starts");
    /* the only capture streams lord-server makes are the three gated ones */
    CHECK(!has("src/media/mpulse.c", "capgate") && has("src/media/maudio.c", "lmp_record("), "lmp_record's one caller is maudio.c");

    printf("capgate: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
