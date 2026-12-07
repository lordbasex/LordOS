/* aquacomm.c — a community theme's own aquarium models, parsed only by lord-model (aquacomm.h). */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "aquacomm.h"
#include "modelhost.h"
#include "../ui/themestore.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define LOG(...) fprintf(stderr, "aquarium: " __VA_ARGS__)

enum { E_NONE, E_ABSENT, E_OK, E_REFUSED, E_SKIPPED, E_TAKEN };

typedef struct {
    char name[65];
    int state;
    GltfModel m;            /* E_OK */
} Entry;

static struct {
    char root[PATH_MAX];
    char id[TS_ID_MAX + 1];
    int active;             /* a community theme that supports the cube */
    unsigned gen;
    int prefetched, ready;
    Entry e[AQUACOMM_NAMES_MAX];
    int n;
    AquaCommStats st;
} C;

static double mono_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

static void clear(void) {
    for (int i = 0; i < C.n; i++) if (C.e[i].state == E_OK) gltf_free(&C.e[i].m);
    memset(C.e, 0, sizeof C.e);
    C.n = 0;
    C.prefetched = C.ready = 0;
    memset(&C.st, 0, sizeof C.st);
}

/* the theme's folder: root (ours, not writable by group or others) then <id>, both without following a link */
static int theme_dir(void) {
    int r = open(C.root, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (r < 0) return -1;
    struct stat st;
    if (fstat(r, &st) || st.st_uid != geteuid() || (st.st_mode & 022)) { close(r); return -1; }
    int d = openat(r, C.id, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    close(r);
    return d;
}

/* a regular file under dir, read-only, no link followed at any level; -1 with errno ENOENT when it isn't there */
static int open_rel(int dir, const char *const *segs, int nsegs) {
    int d = dup(dir);
    if (d < 0) return -1;
    fcntl(d, F_SETFD, FD_CLOEXEC);
    for (int i = 0; i < nsegs - 1; i++) {
        int nd = openat(d, segs[i], O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        int e = errno;
        close(d);
        if (nd < 0) { errno = e; return -1; }
        d = nd;
    }
    int fd = openat(d, segs[nsegs - 1], O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    int e = errno;
    close(d);
    errno = e;
    return fd;
}

static int theme_supports_cube(int dir) {
    const char *const segs[] = { "theme.json" };
    int fd = open_rel(dir, segs, 1);
    if (fd < 0) return 0;
    struct stat st;
    uint8_t buf[8192];
    size_t n = 0;
    if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size > 0 && (size_t)st.st_size <= sizeof buf) {
        while (n < (size_t)st.st_size) {
            ssize_t r = read(fd, buf + n, (size_t)st.st_size - n);
            if (r < 0 && errno == EINTR) continue;
            if (r <= 0) break;
            n += (size_t)r;
        }
        if (n != (size_t)st.st_size) n = 0;
    }
    close(fd);
    return n && ts_supports_cube(buf, n);
}

void aquacomm_set_theme(const char *themes_root, const char *id) {
    int community = id && id[0];
    if (!community && !C.id[0] && !C.active) return;        /* official to official: nothing changes */
    clear();
    C.gen++;
    C.active = 0;
    C.id[0] = C.root[0] = 0;
    if (!community) return;
    if (!themes_root || themes_root[0] != '/' || strlen(themes_root) >= sizeof C.root || !ts_valid_id(id)) return;
    snprintf(C.root, sizeof C.root, "%s", themes_root);
    snprintf(C.id, sizeof C.id, "%s", id);
    int d = theme_dir();
    C.active = d >= 0 && theme_supports_cube(d);
    if (d >= 0) close(d);
}

int aquacomm_active(void) { return C.active; }
int aquacomm_pending(void) { return C.active && !C.prefetched; }
unsigned aquacomm_generation(void) { return C.gen; }
void aquacomm_stats(AquaCommStats *s) { *s = C.st; }

/* the model of name in the theme's assets/aquarium/ (aq), read-only: fd, or -1 (errno ENOENT: the theme doesn't ship it) */
static int open_model(int aq, const char *name) {
    char file[80];
    snprintf(file, sizeof file, "%s.glb", name);
    char rel[TS_PATH_MAX + 1];
    snprintf(rel, sizeof rel, "assets/aquarium/%s", file);
    if (strlen(name) > 64 || !ts_model_name(rel)) { errno = EINVAL; return -1; }
    int fd = openat(aq, file, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return -1;
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size < 20 || (unsigned long long)st.st_size > TS_FILE_MAX) {
        close(fd);
        errno = EINVAL;
        return -1;
    }
    int fl = fcntl(fd, F_GETFL);
    if (fl >= 0) fcntl(fd, F_SETFL, fl & ~O_NONBLOCK);
    return fd;
}

int aquacomm_prefetch(const char *const *names, int n, int budget_ms) {
    if (!C.active) return 0;
    if (C.prefetched) return C.ready;
    C.prefetched = 1;
    if (n > AQUACOMM_NAMES_MAX) n = AQUACOMM_NAMES_MAX;
    for (int i = 0; i < n; i++) {
        snprintf(C.e[i].name, sizeof C.e[i].name, "%s", names[i] ? names[i] : "");
        C.e[i].state = E_NONE;
    }
    C.n = n;
    int td = theme_dir();
    if (td < 0) { LOG("community theme %s: its folder is not readable: its models are not used\n", C.id); return 0; }
    /* assets/aquarium/, neither of them a link */
    const char *const segs[] = { "assets", "aquarium", "." };
    int dir = open_rel(td, segs, 3);
    int e = errno;
    close(td);
    if (dir < 0) {
        if (e != ENOENT) LOG("community theme %s: assets/aquarium/ is not a folder of its own: its models are not used\n", C.id);
        return 0;
    }
    double t0 = mono_ms(), deadline = t0 + (budget_ms > 0 ? budget_ms : AQUACOMM_BUDGET_MS);
    LordModelJob jobs[LORDMODEL_JOBS_MAX];
    int slot_of[LORDMODEL_JOBS_MAX];
    for (int k = 0; k < LORDMODEL_JOBS_MAX; k++) slot_of[k] = -1;
    int next = 0;
    char err[200];
    for (;;) {
        /* start what fits */
        for (int k = 0; k < LORDMODEL_JOBS_MAX && next < n && mono_ms() < deadline; k++) {
            if (slot_of[k] >= 0) continue;
            for (; next < n; next++) {
                Entry *e = &C.e[next];
                int fd = open_model(dir, e->name);
                if (fd < 0) {
                    if (errno == ENOENT) { e->state = E_ABSENT; continue; }
                    C.st.shipped++; C.st.refused++;
                    e->state = E_REFUSED;
                    LOG("community theme %s: %s.glb skipped (not a regular file of at most %u bytes)\n", C.id, e->name, TS_FILE_MAX);
                    continue;
                }
                C.st.shipped++;
                int rc = lordmodel_start(&jobs[k], fd, err, sizeof err);
                close(fd);              /* the helper has its own descriptor */
                if (rc) {
                    e->state = E_REFUSED; C.st.refused++;
                    LOG("community theme %s: %s.glb skipped (%s)\n", C.id, e->name, err);
                    continue;
                }
                slot_of[k] = next++;
                break;
            }
        }
        int running = 0;
        struct pollfd pf[LORDMODEL_JOBS_MAX];
        for (int k = 0; k < LORDMODEL_JOBS_MAX; k++) {
            pf[k].fd = slot_of[k] >= 0 ? jobs[k].fd : -1;
            pf[k].events = POLLIN;
            pf[k].revents = 0;
            running += slot_of[k] >= 0;
        }
        double now = mono_ms();
        if (!running && (next >= n || now >= deadline)) break;
        if (now >= deadline) {
            for (int k = 0; k < LORDMODEL_JOBS_MAX; k++) {
                if (slot_of[k] < 0) continue;
                lordmodel_cancel(&jobs[k]);
                Entry *e = &C.e[slot_of[k]];
                e->state = E_SKIPPED; C.st.skipped++;
                LOG("community theme %s: %s.glb skipped (past the %d ms budget of its models)\n", C.id, e->name, (int)(deadline - t0));
                slot_of[k] = -1;
            }
            continue;
        }
        if (running) {
            int wait = (int)(deadline - now) + 1;
            poll(pf, LORDMODEL_JOBS_MAX, wait < 50 ? wait : 50);
        }
        for (int k = 0; k < LORDMODEL_JOBS_MAX; k++) {
            if (slot_of[k] < 0) continue;
            Entry *e = &C.e[slot_of[k]];
            int r = lordmodel_poll(&jobs[k], &e->m, err, sizeof err);
            if (r == 1) continue;
            slot_of[k] = -1;
            if (!r) { e->state = E_OK; C.st.ok++; C.ready++; continue; }
            gltf_free(&e->m);
            memset(&e->m, 0, sizeof e->m);
            e->state = E_REFUSED; C.st.refused++;
            LOG("community theme %s: %s.glb skipped (%s)\n", C.id, e->name, err);
        }
    }
    /* what the budget left unstarted */
    for (int i = next; i < n; i++) {
        Entry *e = &C.e[i];
        int fd = open_model(dir, e->name);
        if (fd < 0) { e->state = E_ABSENT; continue; }
        close(fd);
        e->state = E_SKIPPED; C.st.shipped++; C.st.skipped++;
        LOG("community theme %s: %s.glb skipped (past the %d ms budget of its models)\n", C.id, e->name, (int)(deadline - t0));
    }
    close(dir);
    if (C.st.shipped)
        LOG("community theme %s: %d model(s) read through lord-model in %.0f ms (%d refused, %d skipped)\n", C.id, C.st.ok,
            mono_ms() - t0, C.st.refused, C.st.skipped);
    return C.ready;
}

int aquacomm_take(const char *name, GltfModel *out) {
    memset(out, 0, sizeof *out);
    if (!C.active || !name) return -1;
    for (int i = 0; i < C.n; i++) {
        Entry *e = &C.e[i];
        if (e->state != E_OK || strcmp(e->name, name)) continue;
        *out = e->m;
        memset(&e->m, 0, sizeof e->m);
        e->state = E_TAKEN;
        C.ready--;
        return 0;
    }
    return -1;
}
