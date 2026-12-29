/* svgicon.c — SVG icons drawn by lord-media for lord-server's images (see svgicon.h). */
#include "svgicon.h"
#include "media_int.h"
#include "helper/lm_svg.h"
#include "../iconfind.h"
#include "../fsops.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static int enabled;

/* An icon with no answer: how long until each new try, and no more after the last. A file made to hang lord-media costs
 * 1 + 4 times SVG_JOB_MS of a worker at the most, over six minutes, and never delays an icon asked for the first time by
 * more than one of those: a retry waits for an idle worker, only one runs, and after one that got no answer either none
 * starts for SVG_REST_MS. */
static const int waits[] = { 5000, 15000, 60000, 300000 };
#define SVG_REST_MS 5000
static double rest_until;

static double mono_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

/* Sends the job of the image waiting under key; real, side and color are the ones in it. The file is checked again once
 * open: it may have changed since the stat. */
static void ask(const char *key, const char *real, int side, long color) {
    struct stat st;
    int fd = fsfar_open(real, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK, 0);
    if (fd < 0 && (errno == EMFILE || errno == ENFILE || errno == ENOMEM || errno == EINTR)) { svgicon_late(key, mono_ms()); return; }
    if (fd >= 0 && (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size > LM_SVG_MAX_BYTES)) { close(fd); fd = -1; }
    if (fd < 0) { image_ext_done(key, 0, 0, NULL); return; }
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) & ~O_NONBLOCK);
    /* the key goes in params for lord-server's side only (media.c doesn't send it to the helper) */
    if (media_job(0, MW_SVG, JP_SVG, &fd, 1, side, color >= 0 ? color : -1, key, NULL, NULL, 0) < 0) svgicon_late(key, mono_ms());
}

void svgicon_enable(void) { enabled = 1; }

Image *svgicon_get(const char *path, int side, long color) {
    char real[PATH_MAX];
    struct stat st;
    if (!enabled || !path || path[0] != '/' || !fsfar_realpath(path, real) || !iconfind_svg_allowed(real, getenv("HOME"))) return NULL;
    if (fsfar_stat(real, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0 || st.st_size > LM_SVG_MAX_BYTES) return NULL;
    if (side < LM_SVG_MIN_SIDE) side = LM_SVG_MIN_SIDE;
    if (side > LM_SVG_MAX_SIDE) side = LM_SVG_MAX_SIDE;
    if (color > 0xffffff) color = -1;
    char key[PATH_MAX + 96], hex[8] = "-";
    if (color >= 0) snprintf(hex, sizeof hex, "%06lx", color);
    snprintf(key, sizeof key, "svg:%d:%s:%lld.%09ld:%lld:%s", side, hex, (long long)st.st_mtim.tv_sec, st.st_mtim.tv_nsec,
             (long long)st.st_size, real);
    int created = 0;
    Image *img = image_get_ext(key, &created);
    if (!img || !created) return img;
    ask(key, real, side, color);
    return img;
}

Image *svgicon_get_spec(const char *spec) {
    if (strncmp(spec, "svg:", 4)) return NULL;
    const char *p = spec + 4;
    char *end;
    long side = strtol(p, &end, 10);
    if (end == p || end - p > 3 || *end != ':') return NULL;
    p = end + 1;
    long color = -1;
    if (*p == '-') p++;
    else {
        if (strspn(p, "0123456789abcdefABCDEF") != 6) return NULL;
        color = strtol(p, NULL, 16);
        p += 6;
    }
    if (*p != ':' || p[1] != '/') return NULL;
    return svgicon_get(p + 1, (int)side, color);
}

void svgicon_done(const char *key, int w, int h, const uint32_t *argb) {
    if (!key) return;
    if (argb && (w < 1 || h < 1 || w > LM_SVG_MAX_SIDE || h > LM_SVG_MAX_SIDE)) argb = NULL;
    image_ext_done(key, w, h, argb);
}

void svgicon_late(const char *key, double now) {
    if (key) image_ext_late(key, now, waits, (int)(sizeof waits / sizeof *waits));
    rest_until = now + SVG_REST_MS;
}

/* "svg:<side>:<rrggbb|->:<mtime>:<size>:<path>", the key made in svgicon_get; the path is the last, whatever is in it */
void svgicon_tick(double now, int busy) {
    if (busy || !enabled || now < rest_until) return;
    const char *again = image_ext_again(now);
    char key[PATH_MAX + 96], real[PATH_MAX], hex[8];
    int side = 0, at = 0;
    if (!again) return;
    snprintf(key, sizeof key, "%s", again);
    if (sscanf(key, "svg:%d:%7[^:]:%*[^:]:%*[^:]:%n", &side, hex, &at) != 2 || !at
        || !fsfar_realpath(key + at, real) || strcmp(real, key + at) || !iconfind_svg_allowed(real, getenv("HOME"))) { image_ext_done(key, 0, 0, NULL); return; }
    ask(key, real, side, hex[0] == '-' ? -1 : strtol(hex, NULL, 16));
}

double svgicon_timeout(double now, int busy) {
    double d = busy || !enabled ? -1 : image_ext_wait(now);     /* busy: the job's end wakes the loop */
    return d >= 0 && now + d < rest_until ? rest_until - now : d;
}
