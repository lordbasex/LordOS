/* xferwrite.c — whether a machine may write into its own transfer folder (xferwrite.h). */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "xferwrite.h"
#include "../sec/json.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static char cfg[PATH_MAX];

int xw_init(const char *cfgdir) {
    if (!cfgdir || cfgdir[0] != '/' || snprintf(cfg, sizeof cfg, "%s", cfgdir) >= (int)sizeof cfg) { cfg[0] = 0; return -1; }
    return 0;
}

/* ~/.config/lordos of this account: $HOME as lord-server and lord-vm have it (the person's own environment), else the
 * password database's home */
static int cfg_default(void) {
    const char *h = getenv("HOME");
    if (!h || h[0] != '/') { struct passwd *pw = getpwuid(geteuid()); h = pw ? pw->pw_dir : NULL; }
    char p[PATH_MAX];
    if (!h || h[0] != '/' || snprintf(p, sizeof p, "%s/.config/lordos", h) >= (int)sizeof p) return -1;
    return xw_init(p);
}

const char *xw_name(int s) { return s == XW_WRITE ? "write" : s == XW_READ ? "read" : "ask"; }
int xw_parse(const char *s) {
    if (!s) return -1;
    if (!strcmp(s, "write")) return XW_WRITE;
    if (!strcmp(s, "read")) return XW_READ;
    if (!strcmp(s, "ask")) return XW_ASK;
    return -1;
}

/* a machine's id as machine.json has it (vm_uuid_valid's rules: lower-case hex, dashes at 8, 13, 18, 23) */
static int id_ok(const char *s) {
    if (!s || strlen(s) != 36) return 0;
    for (int i = 0; i < 36; i++) {
        char c = s[i];
        if (i == 8 || i == 13 || i == 18 || i == 23) { if (c != '-') return 0; }
        else if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return 0;
    }
    return 1;
}

typedef struct { char id[37]; int state; } XwEntry;
typedef struct { int n; XwEntry e[XW_MAX]; } XwList;

/* the folder of the list, opened with no link: a real folder of this user's, nobody else may write it */
static int cfg_fd(void) {
    if (!cfg[0] && cfg_default()) { errno = ENOENT; return -1; }
    int fd = open(cfg, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    struct stat st;
    if (fd >= 0 && (fstat(fd, &st) || st.st_uid != geteuid() || (st.st_mode & 022))) { close(fd); errno = EPERM; fd = -1; }
    return fd;
}

/* 0 read, or missing (an empty list); -1 can't be read (a link, not this user's, writable by others, too large, not
 * JSON): nothing is written over it then. A wrong entry is left out (fewer machines may write, never more) */
static int load(XwList *L) {
    memset(L, 0, sizeof *L);
    int dfd = cfg_fd();
    if (dfd < 0) return errno == ENOENT ? 0 : -1;
    int fd = openat(dfd, XW_FILE, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    close(dfd);
    if (fd < 0) return errno == ENOENT ? 0 : -1;
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_uid != geteuid() || (st.st_mode & 022) || st.st_size > (off_t)XW_TEXT_MAX) {
        close(fd);
        return -1;
    }
    char *text = malloc((size_t)st.st_size + 1);
    size_t got = 0;
    while (text && got < (size_t)st.st_size) {
        ssize_t r = read(fd, text + got, (size_t)st.st_size - got);
        if (r <= 0) break;
        got += (size_t)r;
    }
    close(fd);
    if (!text) return -1;
    JDoc d;
    int bad = json_parse(text, got, &d, NULL, 0);
    free(text);
    if (bad) return -1;
    const JVal *v = json_get(d.root, "version"), *ms = json_get(d.root, "machines");
    if (!v || v->type != J_NUM || v->num != 1 || !ms || ms->type != J_OBJ) { json_free(&d); return -1; }
    for (const JVal *m = ms->kid; m && L->n < XW_MAX; m = m->next) {
        if (!m->key || !id_ok(m->key) || m->type != J_STR || strlen(m->str) != m->len) continue;
        int s = xw_parse(m->str);
        if (s != XW_READ && s != XW_WRITE) continue;
        int dup = 0;
        for (int i = 0; i < L->n; i++) if (!strcmp(L->e[i].id, m->key)) { L->e[i].state = XW_READ; dup = 1; }   /* twice: the safer */
        if (dup) continue;
        memcpy(L->e[L->n].id, m->key, 37);
        L->e[L->n++].state = s;
    }
    json_free(&d);
    return 0;
}

/* the whole file again: a new file next to it (O_EXCL: a leftover or a link in its place is removed first, as a name),
 * written, fsync'd, renamed over the old one, the folder fsync'd */
static int save(const XwList *L) {
    size_t cap = 64 + (size_t)L->n * 56;
    char *b = malloc(cap);
    if (!b) return -1;
    size_t n = (size_t)snprintf(b, cap, "{\"version\":1,\"machines\":{");
    for (int i = 0; i < L->n; i++)
        n += (size_t)snprintf(b + n, cap - n, "%s\"%s\":\"%s\"", i ? "," : "", L->e[i].id, xw_name(L->e[i].state));
    n += (size_t)snprintf(b + n, cap - n, "}}\n");
    if (n >= cap) { free(b); return -1; }
    if (!cfg[0]) cfg_default();
    if (cfg[0]) mkdir(cfg, 0700);
    int dfd = cfg_fd();
    if (dfd < 0) { free(b); return -1; }
    static const char tmp[] = XW_FILE ".tmp";
    unlinkat(dfd, tmp, 0);
    int fd = openat(dfd, tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    int bad = fd < 0;
    size_t off = 0;
    while (!bad && off < n) {
        ssize_t w = write(fd, b + off, n - off);
        if (w <= 0) bad = 1; else off += (size_t)w;
    }
    if (fd >= 0) { bad |= fsync(fd) != 0; bad |= close(fd) != 0; }
    if (!bad) bad = renameat(dfd, tmp, dfd, XW_FILE) != 0;
    if (bad) unlinkat(dfd, tmp, 0); else fsync(dfd);
    close(dfd);
    free(b);
    return bad ? -1 : 0;
}

int xw_state(const char *id) {
    if (!id_ok(id)) return XW_ASK;
    XwList *L = malloc(sizeof *L);
    if (!L || load(L)) { free(L); return XW_ASK; }
    int s = XW_ASK;
    for (int i = 0; i < L->n; i++) if (!strcmp(L->e[i].id, id)) s = L->e[i].state;
    free(L);
    return s;
}

int xw_set(const char *id, int state) {
    if (!id_ok(id) || (state != XW_ASK && state != XW_READ && state != XW_WRITE)) return -1;
    XwList *L = malloc(sizeof *L);
    if (!L || load(L)) { free(L); return -1; }
    int at = -1;
    for (int i = 0; i < L->n; i++) if (!strcmp(L->e[i].id, id)) at = i;
    int was = at >= 0 ? L->e[at].state : XW_ASK;
    if (was == state) { free(L); return 0; }
    if (state == XW_ASK) {
        memmove(&L->e[at], &L->e[at + 1], (size_t)(L->n - at - 1) * sizeof L->e[0]);
        L->n--;
    } else if (at >= 0) L->e[at].state = state;
    else {
        if (L->n >= XW_MAX) { free(L); return -1; }
        memcpy(L->e[L->n].id, id, 37);
        L->e[L->n++].state = state;
    }
    int r = save(L);
    free(L);
    if (!r) fprintf(stderr, "vm: transfer folder of machine %s: %s (was %s; the person's answer)\n", id, xw_name(state), xw_name(was));
    return r;
}
