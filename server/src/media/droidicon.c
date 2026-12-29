/* droidicon.c — Android app icons re-encoded by lord-media for lord-server's images (see droidicon.h). */
#include "droidicon.h"
#include "media_int.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static int enabled;
static DroidBudget budget;

/* the jobs in flight, one slot each (as many as a sync may start): the image cache key and the package. The slot is
 * taken before media_job and given to it as its src, so a job that fails inside media_job finds it too. */
typedef struct { int used; char key[DROIDICON_PKG_MAX + 64]; char pkg[DROIDICON_PKG_MAX + 1]; } Pending;
static Pending pending[DROIDICON_COUNT_CAP];

void droidicon_enable(void) { enabled = 1; }

static double mono_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

/* queued: the shell reads it after this turn (media_events), never inside the React commit that set the src */
static void tell(const char *pkg, int ok) {
    char esc[DROIDICON_PKG_MAX * 2 + 8];
    media_json_str(esc, sizeof esc, pkg);
    media_event(0, "androidIcon", "{\"pkg\":%s,\"ok\":%s}", esc, ok ? "true" : "false");
}

static void fail(const char *key, const char *pkg, const char *why) {
    if (why) fprintf(stderr, "droidicon: %s: %s (the generic icon is shown)\n", pkg, why);
    image_ext_done(key, 0, 0, NULL);
    tell(pkg, 0);
}

/* lord-droid-wm's icon folder: $XDG_DATA_HOME/lordos/android/icons, else ~/.local/share/lordos/android/icons */
static int icon_dir(char *out, size_t n) {
    const char *x = getenv("XDG_DATA_HOME"), *home = getenv("HOME");
    int l = x && x[0] == '/' ? snprintf(out, n, "%s/lordos/android/icons", x)
          : home && home[0] == '/' ? snprintf(out, n, "%s/.local/share/lordos/android/icons", home) : -1;
    return l > 0 && (size_t)l < n ? 0 : -1;
}

int droidicon_path_refused(const char *path) {
    char dir[PATH_MAX], rdir[PATH_MAX], rp[PATH_MAX], parent[PATH_MAX];
    if (!path || icon_dir(dir, sizeof dir)) return 0;
    const char *d = realpath(dir, rdir) ? rdir : dir;
    size_t dl = strlen(d);
    /* the file itself, or (a name that doesn't exist yet) its folder */
    const char *r = realpath(path, rp);
    if (!r) {
        snprintf(parent, sizeof parent, "%s", path);
        char *sl = strrchr(parent, '/');
        if (sl && sl != parent) *sl = 0;
        r = realpath(parent, rp) ? rp : path;
        if (r == rp && !strcmp(rp, d)) return 1;
    }
    return !strncmp(r, d, dl) && (r[dl] == '/' || !r[dl]);
}

int droidicon_fd_refused(int fd) {
    char dir[PATH_MAX], rdir[PATH_MAX], link[64], at[PATH_MAX];
    if (icon_dir(dir, sizeof dir)) return 0;
    const char *d = realpath(dir, rdir) ? rdir : dir;
    snprintf(link, sizeof link, "/proc/self/fd/%d", fd);
    ssize_t n = readlink(link, at, sizeof at - 1);
    if (n <= 0) return 1;
    at[n] = 0;
    size_t dl = strlen(d);
    return !strncmp(at, d, dl) && (at[dl] == '/' || !at[dl]);
}

static Image *droidicon_get(const char *pkg) {
    if (!enabled || !droidicon_pkg_ok(pkg)) return NULL;
    char dir[PATH_MAX], name[DROIDICON_PKG_MAX + 8], key[DROIDICON_PKG_MAX + 64];
    if (icon_dir(dir, sizeof dir)) return NULL;
    snprintf(name, sizeof name, "%s.png", pkg);
    int dfd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    int fd = dfd >= 0 ? openat(dfd, name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK) : -1;
    if (dfd >= 0) close(dfd);
    struct stat st;
    if (fd < 0 || fstat(fd, &st) || !S_ISREG(st.st_mode)) {
        if (fd >= 0) close(fd);
        snprintf(key, sizeof key, "android:%s:none", pkg);
        int created = 0;
        Image *img = image_get_ext(key, &created);
        if (img) fail(created ? key : "", pkg, NULL);       /* no exported icon: the generic one */
        return img;
    }
    snprintf(key, sizeof key, "android:%s:%lld.%09ld:%lld", pkg, (long long)st.st_mtim.tv_sec, st.st_mtim.tv_nsec, (long long)st.st_size);
    int created = 0;
    Image *img = image_get_ext(key, &created);
    if (!img || !created) {
        close(fd);
        /* one more node showing it (another view, a theme loaded again): it learns the state too */
        if (img) {
            int waiting = 0;
            for (int i = 0; i < DROIDICON_COUNT_CAP; i++) if (pending[i].used && !strcmp(pending[i].key, key)) waiting = 1;
            int w, h;
            if (!waiting) tell(pkg, image_ready_px(img, &w, &h) != NULL);
        }
        return img;
    }
    if (st.st_size <= 0 || st.st_size > DROIDICON_MAX_BYTES) { close(fd); fail(key, pkg, "too large"); return img; }
    unsigned char *buf = malloc((size_t)st.st_size);
    size_t got = 0;
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) & ~O_NONBLOCK);
    while (buf && got < (size_t)st.st_size) {
        ssize_t r = read(fd, buf + got, (size_t)st.st_size - got);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) break;
        got += (size_t)r;
    }
    close(fd);
    const char *why = !buf || got != (size_t)st.st_size ? "unreadable" : droidicon_check(buf, got);
    int slot = -1;
    for (int i = 0; !why && i < DROIDICON_COUNT_CAP; i++) if (!pending[i].used) { slot = i; break; }
    if (!why && slot < 0) why = "too many icons waiting";
    if (!why && droidicon_budget_take(&budget, mono_ms(), got)) why = "over this sync's limits";
    /* the bytes in a sealed memfd, the output an O_EXCL file in the runtime folder: never a path for lord-media */
    int in = -1, out = -1;
    char tmp[PATH_MAX] = "", dst[PATH_MAX] = "";
    const char *rt = getenv("XDG_RUNTIME_DIR");
    if (!why) {
        in = memfd_create("lordos-android-icon", MFD_CLOEXEC | MFD_ALLOW_SEALING);
        if (in < 0 || write(in, buf, got) != (ssize_t)got || fcntl(in, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE | F_SEAL_SEAL)) why = "memfd";
        else lseek(in, 0, SEEK_SET);
    }
    if (!why) {
        static unsigned seq;
        char d[PATH_MAX - 96];
        if (!rt || rt[0] != '/' || snprintf(d, sizeof d, "%s/lordos", rt) >= (int)sizeof d) why = "no runtime folder";
        else {
            mkdir(d, 0700);
            ++seq;
            snprintf(tmp, sizeof tmp, "%s/.droidicon%d-%u.part", d, (int)getpid(), seq);
            snprintf(dst, sizeof dst, "%s/droidicon%d-%u-%016llx.png", d, (int)getpid(), seq, (unsigned long long)droidicon_hash(buf, got));
            out = open(tmp, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
            if (out < 0) why = "output";
        }
    }
    free(buf);
    if (why) {
        if (in >= 0) close(in);
        if (out >= 0) { close(out); unlink(tmp); }
        fail(key, pkg, why);
        return img;
    }
    pending[slot].used = 1;
    snprintf(pending[slot].key, sizeof pending[slot].key, "%s", key);
    snprintf(pending[slot].pkg, sizeof pending[slot].pkg, "%s", pkg);
    int fds[2] = { in, out };
    /* media_job closes the fds when it can't queue; a job that ends inside it already went through droidicon_done */
    if (media_job(0, MW_EDIT, JP_DROIDICON, fds, 2, 0, 0, "format=png\n", tmp, dst, slot + 1) <= 0 && pending[slot].used)
        droidicon_done(slot + 1, 0, tmp, dst);
    return img;
}

Image *droidicon_get_spec(const char *spec) {
    if (!spec || strncmp(spec, "android:", 8)) return NULL;
    return droidicon_get(spec + 8);
}

void droidicon_done(int tag, int ok, const char *tmp, const char *dst) {
    ok = ok && tmp && dst && !media_finish_output(tmp, dst, 1);
    if (!ok && tmp) unlink(tmp);
    if (tag < 1 || tag > DROIDICON_COUNT_CAP || !pending[tag - 1].used) { if (ok) unlink(dst); return; }
    Pending p = pending[tag - 1];
    pending[tag - 1].used = 0;
    if (!ok) { fail(p.key, p.pkg, "lord-media could not re-encode it"); return; }
    /* lord-media's own PNG, read back: only if it is the exporter's size again */
    Image *re = image_get(dst);
    int w = 0, h = 0;
    const uint32_t *px = re ? image_ready_px(re, &w, &h) : NULL;
    if (px && w == DROIDICON_DIM && h == DROIDICON_DIM) { image_ext_done(p.key, w, h, px); tell(p.pkg, 1); }
    else fail(p.key, p.pkg, "re-encoded icon of the wrong size");
    if (re) image_release(re);
    unlink(dst);
}
