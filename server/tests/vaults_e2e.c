/* vaults_e2e.c — several vaults at once, with the real lord-vault and lord-server's own client (docs/PASSWORDS-VAULTS.md 3, 5, 7, 10):
 * files of KeePassXC and KeePass added, opened, looked at, locked and taken out of the list without a byte of theirs changed; one
 * killed, locked, or with its clock run out, and the others as they were; what another vault's process is refused; at most eight
 * at once and sixteen in the list. Made-up vaults in a temporary home; no session bus.
 *   With PROBE (build/probe/, whose lord-vault has one request more, "probe"): what that process can reach under its real sandbox. */
#include "test_home.h"
#include "vault/vclient.h"
#include "vault/vplace.h"
#include "vault/vlist.h"
#include "vault/vwire.h"
#include "vault/vjson.h"
#include "pkg/crypto.h"
#include "fsops.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <string.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int fails, total;
static void check_(int ok, const char *w, const char *more, int line) { total++; if (!ok) { fails++; printf("FAIL line %d: %s (%.300s)\n", line, w, more ? more : ""); fflush(stdout); } }
#define check(c, w) check_(!!(c), w, last, __LINE__)
static char last[1 << 20], home[PATH_MAX];
static const char *P(const char *rel) { static char b[8][PATH_MAX + 200]; static int i; i = (i + 1) % 8; snprintf(b[i], sizeof b[i], "%s/%s", home, rel); return b[i]; }
static int ok(const char *r) { return !strncmp(r, "{\"ok\":true", 10); }
static int err(const char *r, const char *c) { char b[80]; snprintf(b, sizeof b, "\"error\":\"%s\"", c); return strstr(r, b) != NULL; }

/* Passwords' channel to one vault */
typedef struct { unsigned no, tag; int fd; uint32_t id; int locked; } Ch;
static const char *ask(Ch *c, const char *json, int kf) {
    static const VwAlloc al = { malloc, realloc, free };
    VMsg m;
    snprintf(last, sizeof last, "{\"error\":\"send\"}");
    int r = c->fd < 0 || vw_send(c->fd, VW_REQ, ++c->id, json, strlen(json), &kf, kf >= 0 ? 1 : 0);
    if (kf >= 0) close(kf);
    while (!r) {
        if ((r = vw_recv(c->fd, &m, &al))) { snprintf(last, sizeof last, "{\"error\":\"gone\"}"); break; }
        int mine = m.kind == VW_REP && m.id == c->id;
        if (m.kind == VW_EVT && m.json && strstr(m.json, "\"locked\"")) c->locked++;
        if (mine) snprintf(last, sizeof last, "%.*s", (int)m.len, m.json ? m.json : "");
        vw_msg_free(&m, &al);
        if (mine) break;
    }
    return last;
}
static int unlocked(Ch *c) { return strstr(ask(c, "{\"op\":\"status\"}", -1), "\"unlocked\":true") != NULL; }
static void leave(Ch *c) { if (c->fd >= 0) { close(c->fd); c->fd = -1; if (c->no) vc_app_left(c->no, c->tag); } }
static int join_(Ch *c, unsigned no) { memset(c, 0, sizeof *c); c->no = no; c->fd = vc_attach_app_of(no, &c->tag); return c->fd < 0 ? c->fd : 0; }

static char *sha(const char *rel) {
    static char h[4][65];
    static int i;
    i = (i + 1) % 4;
    uint8_t b[4096], o[32];
    Sha256 s;
    int fd = open(P(rel), O_RDONLY | O_CLOEXEC);
    ssize_t n;
    sha256_init(&s);
    while (fd >= 0 && (n = read(fd, b, sizeof b)) > 0) sha256_update(&s, b, (size_t)n);
    if (fd >= 0) close(fd);
    sha256_final(&s, o);
    hex_encode(o, 32, h[i]);
    return fd < 0 ? strcpy(h[i], "-") : h[i];
}
static void copy(const char *from, const char *rel) {
    char b[1 << 16];
    int f = open(from, O_RDONLY | O_CLOEXEC), t = open(P(rel), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    for (ssize_t n; f >= 0 && t >= 0 && (n = read(f, b, sizeof b)) > 0;) if (write(t, b, (size_t)n) != n) break;
    if (f >= 0) close(f);
    if (t >= 0) close(t);
}
static unsigned cand(const char *rel, int existing) { const char *why = NULL; char j[9000]; unsigned t = vplace_candidate(P(rel), existing, &why, j, sizeof j); if (!t) printf("  %s: %s\n", rel, why); return t; }

/* a file of theirs, added: its number, or -1 and what lord-vault said is in last */
static int add(Ch *c, const char *name, const char *rel, const char *method, const char *pw, const char *kf) {
    char j[400];
    int no = vplace_new(name, vlist_color_for(1), "briefcase");
    snprintf(last, sizeof last, "vplace_new: %d", no);
    if (no < 0) return no;
    int r = join_(c, (unsigned)no);
    if (r) { snprintf(last, sizeof last, "attach: %d", r); vplace_remove((unsigned)no, 1); return r; }
    snprintf(j, sizeof j, "{\"op\":\"prepare\",\"what\":\"open\",\"to\":%u,\"leave\":true}", cand(rel, 1));
    if (!ok(ask(c, j, -1))) return -1;
    snprintf(j, sizeof j, "{\"op\":\"unlock\",\"method\":\"%s\",\"password\":\"%s\"}", method, pw);
    return ok(ask(c, j, kf ? open(kf, O_RDONLY | O_CLOEXEC) : -1)) ? no : -1;
}
static int make(Ch *c, const char *name, const char *rel, const char *pw) {
    char j[400];
    int no = vplace_new(name, vlist_color_for(2), "home"), r;
    if (no < 0) { snprintf(last, sizeof last, "vplace_new: %d", no); return no; }
    if ((r = join_(c, (unsigned)no))) { snprintf(last, sizeof last, "attach: %d", r); vplace_remove((unsigned)no, 1); return r; }
    snprintf(j, sizeof j, "{\"op\":\"prepare\",\"what\":\"create\",\"to\":%u,\"title\":\"%s\"}", cand(rel, 0), name);
    if (!ok(ask(c, j, -1))) return -1;
    snprintf(j, sizeof j, "{\"op\":\"create\",\"method\":\"password\",\"password\":\"%s\"}", pw);
    return ok(ask(c, j, -1)) ? no : -1;
}
static int count(void) { int n = 0; char *j = vc_vaults_json(); for (char *s = j; s && (s = strstr(s, "\"no\":")); s++) n++; free(j); return n; }
static int listed_open(unsigned no) { char k[24], *j = vc_vaults_json(), *s; snprintf(k, sizeof k, "\"no\":%u,", no); s = j ? strstr(j, k) : NULL; char *e = s ? strchr(s, '}') : NULL, *o = s ? strstr(s, "\"open\":true") : NULL; int r = o && o < e; free(j); return r; }
/* the same, waited for: the answer to them and the notice to lord-server go by two sockets, and the notice can be read after it */
static int said(unsigned no, int open) { for (int i = 0; i < 300 && listed_open(no) != open; i++) usleep(20000); return listed_open(no) == open; }
/* lord-vaults that this process has started */
static int helpers(pid_t *v, int max) {
    int n = 0;
    DIR *d = opendir("/proc");
    for (struct dirent *e; d && (e = readdir(d));) {
        char p[300], b[300] = "";
        int pp = 0;
        if (e->d_name[0] < '1' || e->d_name[0] > '9') continue;
        snprintf(p, sizeof p, "/proc/%.20s/stat", e->d_name);
        FILE *f = fopen(p, "r");
        if (f) { if (!fgets(b, sizeof b, f)) b[0] = 0; fclose(f); }
        char *q = strrchr(b, ')');
        if (q && strstr(b, "(lord-vault)") && sscanf(q + 1, " %*c %d", &pp) == 1 && pp == getpid() && q[2] != 'Z' && n < max) v[n++] = atoi(e->d_name);
    }
    if (d) closedir(d);
    return n;
}
static int wait_helpers(int want) { pid_t v[32]; for (int i = 0; i < 300; i++) { if (helpers(v, 32) == want) return 1; usleep(20000); } return 0; }

static Ch main_;
#define PW "lordos-prueba"
static void principal(void) {
    const char *why;
    char j[9200], t[9000];
    check(!join_(&main_, 0), "the principal's channel");
    unsigned to = vplace_suggested("Passwords", "Personal.kdbx", &why, t, sizeof t);
    snprintf(j, sizeof j, "{\"op\":\"prepare\",\"what\":\"create\",\"to\":%u,\"title\":\"Personal\"}", to);
    check(ok(ask(&main_, j, -1)) && ok(ask(&main_, "{\"op\":\"create\",\"method\":\"password\",\"password\":\"una clave larga\"}", -1)), "the principal, made");
    check(ok(ask(&main_, "{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"Netflix\",\"f\":[{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"x\"}]}}", -1)), "with an item");
}

#ifndef VMOVE                                                /* tests/vmove_e2e.c has a main of its own */
#ifndef PROBE
static void theirs(void) {
    static const struct { const char *file, *method, *pw, *kf; } f[] = {
        { "tests/import/kx3-aeskdf.kdbx", "password", PW, NULL }, { "tests/import/kx4-aes-argon2d.kdbx", "password", PW, NULL }, { "tests/import/kx4-chacha-aeskdf.kdbx", "password", PW, NULL },
        { "tests/import/kx4-chacha-argon2id-key.kdbx", "passkey", PW, "tests/import/kx-keyfile.key" }, { "tests/import/kx4-aes-argon2id-keyx.kdbx", "passkey", PW, "tests/import/kx-keyfile2.keyx" } };
    char place[70], mine[70], first[70];
    snprintf(place, sizeof place, "%s", sha(".local/share/lordos/vault/place"));
    snprintf(mine, sizeof mine, "%s", sha("Passwords/Personal.kdbx"));
    for (size_t i = 0; i < sizeof f / sizeof *f; i++) {
        Ch c;
        copy(f[i].file, "Work/T.kdbx");
        snprintf(first, sizeof first, "%s", sha("Work/T.kdbx"));
        int no = add(&c, "Trabajo", "Work/T.kdbx", f[i].method, f[i].pw, f[i].kf);
        check(no > 0, f[i].file);
        if (no <= 0) { leave(&c); continue; }
        check(ok(ask(&c, "{\"op\":\"list\"}", -1)) && strstr(last, "Banco"), "looked at");
        check(ok(ask(&main_, "{\"op\":\"list\"}", -1)) && strstr(last, "Netflix") && !strstr(last, "Banco"), "each has its own");
        check(said((unsigned)no, 1) && count() == 2, "in the list, and open");
        check(!strcmp(first, sha("Work/T.kdbx")), "opened: not a byte changed");
        check(ok(ask(&c, "{\"op\":\"lock\"}", -1)) && !unlocked(&c) && unlocked(&main_), "locked; the other isn't");
        leave(&c);
        check(wait_helpers(1), "locked and nobody looking: its process ends");
        check(!join_(&c, (unsigned)no) && strstr(ask(&c, "{\"op\":\"status\"}", -1), "\"exists\":true") && !unlocked(&c), "asked for again: there, and locked");
        char j[300];
        snprintf(j, sizeof j, "{\"op\":\"unlock\",\"method\":\"%s\",\"password\":\"not this\"}", f[i].method);
        check(err(ask(&c, j, f[i].kf ? open(f[i].kf, O_RDONLY) : -1), "bad-key") || err(last, "bad-password"), "another password");
        snprintf(j, sizeof j, "{\"op\":\"unlock\",\"method\":\"%s\",\"password\":\"%s\"}", f[i].method, f[i].pw);
        check(ok(ask(&c, j, f[i].kf ? open(f[i].kf, O_RDONLY) : -1)) && ok(ask(&c, "{\"op\":\"list\"}", -1)), "opened again");
        leave(&c);
        check(!vc_vault_remove((unsigned)no, 1) && count() == 1, "out of the list");
        check(!strcmp(first, sha("Work/T.kdbx")), "and still not a byte changed");
        check(wait_helpers(1), "nor is its process there");
    }
    check(!strcmp(place, sha(".local/share/lordos/vault/place")) && !strcmp(mine, sha("Passwords/Personal.kdbx")), "nor of the principal, nor of its record");
}

static void together(void) {
    Ch a, b, c;
    char j[500];
    int na = make(&a, "Trabajo", "Work/A.kdbx", "clave de trabajo"), nb = make(&b, "Casa", "Work/B.kdbx", "clave de casa");
    check(na > 0 && nb > 0 && count() == 3, "two more, made");
    check(ok(ask(&a, "{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"Correo\",\"f\":[{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"y\"}]}}", -1)), "an item in one");
    check(ok(ask(&b, "{\"op\":\"list\"}", -1)) && !strstr(last, "Correo") && ok(ask(&main_, "{\"op\":\"list\"}", -1)) && !strstr(last, "Correo"), "isn't in the others");
    /* what another vault's process is refused */
    static const char *const no[] = { "{\"op\":\"kr-list\"}", "{\"op\":\"kr-get\",\"owner\":\"mail\",\"service\":\"s\",\"account\":\"a\"}", "{\"op\":\"mailkey-list\"}", "{\"op\":\"safe-list\"}", "{\"op\":\"safe-new\"}",
        "{\"op\":\"unlock\",\"v\":\"login\",\"method\":\"password\",\"password\":\"x\"}", "{\"op\":\"list\",\"v\":\"login\"}", "{\"op\":\"create\",\"v\":\"login\",\"method\":\"password\",\"password\":\"x\"}" };
    for (size_t i = 0; i < sizeof no / sizeof *no; i++) check(err(ask(&a, no[i], -1), "denied"), no[i]);
    /* the principal isn't changed for another, nor is a vault added twice */
    snprintf(j, sizeof j, "{\"op\":\"prepare\",\"what\":\"open\",\"to\":%u,\"leave\":true}", cand("Work/A.kdbx", 1));
    check(ok(ask(&main_, j, -1)) && !ok(ask(&main_, "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"clave de trabajo\"}", -1)) && err(last, "copy"), "no Open Another with several");
    check(ok(ask(&main_, "{\"op\":\"prepare\",\"what\":\"\"}", -1)) && ok(ask(&main_, "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"una clave larga\"}", -1)), "the principal opens as always");
    copy(P("Work/A.kdbx"), "Work/A (copy).kdbx");
    int nc = add(&c, "Otra", "Work/A (copy).kdbx", "password", "clave de trabajo", NULL);
    check(nc == -1 && err(last, "copy") && vplace_copy_of(c.no) == na, "a copy is known as one, and of which");
    leave(&c);
    check(count() == 3, "and isn't added");
    check(add(&c, "Mal", "Work/B.kdbx", "password", "no es", NULL) == -1 && (err(last, "bad-password") || err(last, "bad-key")), "a wrong password");
    leave(&c);
    check(count() == 3, "nor that one");
    /* one is killed */
    pid_t v[32];
    int many_ = helpers(v, 32), n = wait_helpers(3) ? helpers(v, 32) : -1;      /* the ones that weren't added are still ending, a busy moment later */
    if (many_ != 3) printf("  %d at first\n", many_);
    pid_t last_one = 0;
    for (int i = 0; i < n; i++) if (v[i] > last_one) last_one = v[i];
    check(n == 3, "three processes");
    kill(last_one, SIGKILL);                                 /* the newest: b's */
    check(wait_helpers(2) && err(ask(&b, "{\"op\":\"status\"}", -1), "gone") + err(last, "send") && unlocked(&a) && unlocked(&main_), "one killed: the others don't notice");
    check(said((unsigned)nb, 0) && said((unsigned)na, 1), "and it is said to be locked");
    leave(&b);
    check(!join_(&b, (unsigned)nb) && ok(ask(&b, "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"clave de casa\"}", -1)), "opened again");
    /* its clock */
    check(ok(ask(&b, "{\"op\":\"set-meta\",\"meta\":{\"autolock\":2,\"clip\":30}}", -1)), "a clock of 2 s for one");
    for (int i = 0; i < 40; i++) { usleep(100000); if (i % 5 == 0) { ask(&main_, "{\"op\":\"list\"}", -1); ask(&a, "{\"op\":\"list\"}", -1); } }
    check(!unlocked(&b) && unlocked(&a) && unlocked(&main_), "it locks by itself, alone, while the others are used");
    check(ok(ask(&b, "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"clave de casa\"}", -1)), "again");
    /* closed Passwords: open vaults stay so; and the screen's lock locks them all */
    leave(&a);
    usleep(200000);
    check(vc_vault_open((unsigned)na) && !join_(&a, (unsigned)na) && unlocked(&a), "Passwords closed: it stays open");
    leave(&a);
    vc_lock_all("screen");
    check(!unlocked(&b) && !unlocked(&main_), "the screen's lock: all of them");
    for (int i = 0; i < 100 && vc_vault_open((unsigned)na); i++) usleep(20000);
    check(!vc_vault_open((unsigned)na) && wait_helpers(2), "the one nobody was looking at ends");
    /* removing one that is open */
    check(!join_(&a, (unsigned)na) && ok(ask(&a, "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"clave de trabajo\"}", -1)), "opened");
    snprintf(j, sizeof j, "%s", sha("Work/A.kdbx"));
    leave(&a);
    check(!vc_vault_remove((unsigned)na, 0) && count() == 2 && !strcmp(j, sha("Work/A.kdbx")), "removed while open: its file as it was");
    check(!strcmp(vc_vault_remove(0, 0), "main") && count() == 2, "not the principal");
    leave(&b);
    check(!vc_vault_remove((unsigned)nb, 1) && count() == 1, "one again");
    check(ok(ask(&main_, "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"una clave larga\"}", -1)), "and it opens");
}

/* the turn to derive a key (vclient.c turn_open), kept by somebody else: a lock doesn't wait for it, though what is made ahead for the next save does */
static void turn_kept(void) {
    Ch a;
    struct timespec t0, t1;
    int hold = -1, no = make(&a, "V", "Work/t.kdbx", "clave del turno");
    DIR *d = opendir("/proc/self/fd");
    for (struct dirent *e; d && hold < 0 && (e = readdir(d));) {
        char f[300], l[300] = "";
        snprintf(f, sizeof f, "/proc/self/fd/%.20s", e->d_name);
        if (readlink(f, l, sizeof l - 1) > 0 && strstr(l, "lordos-vault-turn")) hold = open(f, O_RDONLY | O_CLOEXEC);
    }
    if (d) closedir(d);
    check(no > 0 && said((unsigned)no, 1) && hold >= 0 && !flock(hold, LOCK_EX), "the turn is somebody else's");
    check(ok(ask(&a, "{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"Radio\",\"f\":[{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"x\"}]}}", -1)), "saved, with or without it");
    usleep(300000);
    clock_gettime(CLOCK_MONOTONIC, &t0);
    vc_lock_all("screen");
    int locked = said((unsigned)no, 0);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    check(locked, "locked");
    printf("  locked with the turn kept: %.1f s\n", (double)(t1.tv_sec - t0.tv_sec) + (double)(t1.tv_nsec - t0.tv_nsec) / 1e9);
    leave(&a);
    close(hold);
    check(wait_helpers(1) && !vc_vault_remove((unsigned)no, 1), "and out");
}

/* eight at once; sixteen in the list; the ones that are locked make room */
static void many(void) {
    static Ch c[VLIST_MAX];
    int no[VLIST_MAX], n = 0;
    char f[40], j[200];
    for (int i = 0; i < 9; i++) c[i].fd = -1;
    for (int i = 0; i < 7; i++) { snprintf(f, sizeof f, "Work/m%d.kdbx", i); no[i] = make(&c[i], "V", f, "clave de muchas"); n += no[i] > 0; }
    check(n == 7 && wait_helpers(8), "eight open");
    int full = make(&c[7], "V", "Work/m7.kdbx", "clave de muchas");
    check(full == VC_MANY && count() == 8, "not a ninth");
    int kept = 0;                                            /* nor when one of them has just been opened, and lord-server hasn't heard it yet */
    for (int i = 0; i < 12; i++) {
        kept += ok(ask(&c[6], "{\"op\":\"lock\"}", -1)) && said((unsigned)no[6], 0) && ok(ask(&c[6], "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"clave de muchas\"}", -1)) &&
                make(&c[7], "V", "Work/m7.kdbx", "clave de muchas") == VC_MANY && ok(ask(&c[6], "{\"op\":\"list\"}", -1));
        if (kept <= i) break;
    }
    check(kept == 12 && count() == 8, "and none that has just been opened is closed for it");
    check(ok(ask(&c[0], "{\"op\":\"lock\"}", -1)), "one is locked, with Passwords looking at it");
    said((unsigned)no[0], 0);
    no[7] = make(&c[7], "V", "Work/m7.kdbx", "clave de muchas");
    check(no[7] > 0 && wait_helpers(8) && count() == 9, "and makes room");
    for (int i = 0; i < 8; i++) leave(&c[i]);
    vc_lock_all("screen");
    check(wait_helpers(1), "all locked");
    for (int i = 8; i < 15; i++) {
        snprintf(f, sizeof f, "Work/m%d.kdbx", i);
        no[i] = make(&c[i], "V", f, "clave de muchas");
        n += no[i] > 0;
        ask(&c[i], "{\"op\":\"lock\"}", -1);
        leave(&c[i]);
    }
    check(count() == VLIST_MAX && n == 14, "sixteen in the list");
    check(vplace_new("V", "#0a84ff", "lock") == VPLACE_FULL, "and not one more");
    /* two at once: both open, each when its turn comes */
    check(!join_(&c[0], (unsigned)no[0]) && !join_(&c[1], (unsigned)no[1]), "two");
    snprintf(j, sizeof j, "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"clave de muchas\"}");
    for (int i = 0; i < 2; i++) vw_send(c[i].fd, VW_REQ, 99, j, strlen(j), NULL, 0);
    check(unlocked(&c[1]) && unlocked(&c[0]), "opened at the same time");
    for (int i = 0; i < 2; i++) leave(&c[i]);
    for (int i = 0; i < 15; i++) {
        const char *w = vc_vault_remove((unsigned)no[i], 1);
        if (w) printf("  %d: %s\n", i, w);
        check(!w, "all out");
    }
    check(count() == 1 && access(P(".local/share/lordos/vault/vaults"), F_OK), "and there is no list");
}

/* its disk or its file isn't there: that one, alone */
static void gone(void) {
    Ch a;
    int na = make(&a, "Trabajo", "Work/G.kdbx", "clave de trabajo");
    check(na > 0 && ok(ask(&a, "{\"op\":\"lock\"}", -1)), "one more");
    check(!rename(P("Work/G.kdbx"), P("Work/away")) && strstr(ask(&a, "{\"op\":\"status\"}", -1), "\"state\":\"missing\""), "its file isn't there");
    check(!ok(ask(&a, "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"clave de trabajo\"}", -1)) && err(last, "missing"), "and it doesn't open");
    for (int i = 0; i < 200; i++) { char *l = vc_vaults_json(); int m = l && strstr(l, "\"state\":\"missing\""); free(l); if (m) break; usleep(20000); if (i == 199) check(0, "said in the list"); }
    check(unlocked(&main_), "the principal is as it was");
    check(!rename(P("Work/away"), P("Work/G.kdbx")) && ok(ask(&a, "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"clave de trabajo\"}", -1)), "back");
    /* a change with its folder taken away: it waits here, and it isn't taken out of the list meanwhile */
    check(!rename(P("Work"), P("Work2")) && ok(ask(&a, "{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"Espera\",\"f\":[]}}", -1)) && strstr(ask(&a, "{\"op\":\"status\"}", -1), "\"waiting\""), "a change that waits");
    leave(&a);
    const char *w = vc_vault_remove((unsigned)na, 1);
    check(w && !strcmp(w, "waiting") && count() == 2, "it isn't removed with it");
    check(!rename(P("Work2"), P("Work")) && wait_helpers(1) && !join_(&a, (unsigned)na) && ok(ask(&a, "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"clave de trabajo\"}", -1)) && ok(ask(&a, "{\"op\":\"list\"}", -1)) && strstr(last, "Espera"), "the next time it is in");
    /* its name, in the file: what other programs show too */
    check(ok(ask(&a, "{\"op\":\"vault-look\",\"title\":\"Obra ñ\",\"color\":\"#ff9f0a\",\"icon\":\"home\"}", -1)) && strstr(ask(&a, "{\"op\":\"status\"}", -1), "\"title\":\"Obra ñ\",\"color\":\"#ff9f0a\",\"icon\":\"home\""), "named in its file");
    if (!access("/usr/bin/keepassxc-cli", X_OK)) {
        char q[PATH_MAX + 260];
        snprintf(q, sizeof q, "echo 'clave de trabajo' | HOME='%s' keepassxc-cli db-info -q '%s' 2>/dev/null | grep -qx 'Name: Obra ñ'", home, P("Work/G.kdbx"));
        check(!system(q), "keepassxc-cli shows that name");
    } else printf("skipped: needs keepassxc-cli\n");
    leave(&a);
    check(!vc_vault_remove((unsigned)na, 1), "and then it can be");
}
#else
/* what it can reach */
static int reach(Ch *c, const char *how, const char *path) {
    char j[PATH_MAX + 100];
    snprintf(j, sizeof j, "{\"op\":\"probe\",\"how\":\"%s\",\"path\":\"%s\"}", how, path);
    ask(c, j, -1);
    return strstr(last, "\"reached\":true") != NULL;
}
static void probes(void) {
    Ch a, b;
    int na = make(&a, "Trabajo", "Work/A.kdbx", "clave de trabajo"), nb = make(&b, "Casa", "Work/B.kdbx", "clave de casa");
    check(na > 0 && nb > 0, "two more");
    char o[200], s[200];
    snprintf(o, sizeof o, ".local/share/lordos/vault/others/%d", nb);
    snprintf(s, sizeof s, ".local/share/lordos/vault/others/%d/mine", na);
    if (reach(&a, "read", "/etc/passwd")) { printf("skipped: needs Landlock (this kernel doesn't confine files)\n"); exit(77); }
    /* a bus of the session, as the desktop's is */
    struct sockaddr_un sa = { .sun_family = AF_UNIX };
    snprintf(sa.sun_path, sizeof sa.sun_path, "%s", "/tmp/vaults-probe-bus");
    unlink(sa.sun_path);
    int bus = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    check(!bind(bus, (struct sockaddr *)&sa, sizeof sa) && !listen(bus, 4), "a pretend bus");
    check(reach(&a, "write", P(s)) && reach(&a, "read", P(s)), "its own folder: yes");
    char kept[300];
    snprintf(kept, sizeof kept, "%s/x", o);
    copy("tests/import/kx-keyfile.key", kept);
    static const char *const no[] = { ".local/share/lordos/vault/place", ".local/share/lordos/vault/vaults", ".local/share/lordos/vault/login.lvault", "Passwords/Personal.kdbx", "Work/A.kdbx", "Work/B.kdbx", NULL };
    copy("tests/import/kx-keyfile.key", ".local/share/lordos/vault/login.lvault");
    for (int i = 0; no[i]; i++) { check(!reach(&a, "read", P(no[i])), no[i]); check(!reach(&a, "write", P(no[i])), no[i]); }
    check(!reach(&a, "read", P(kept)) && !reach(&a, "write", P(kept)) && !reach(&b, "read", P(s)), "another vault's folder: no");
    snprintf(kept, sizeof kept, "../%d/x", nb);
    check(!reach(&a, "beside", kept) && !reach(&a, "beside", "../../login.lvault") && !reach(&a, "beside", "../../place"), "nor through its own");
    check(!reach(&a, "connect", sa.sun_path) && !reach(&main_, "connect", sa.sun_path), "nor the session's bus");
    check(!reach(&a, "run", "/bin/true"), "nor run a program");
    check(reach(&main_, "read", P(".local/share/lordos/vault/login.lvault")), "the principal's reaches the keyring, as today");
    close(bus);
    unlink(sa.sun_path);
    leave(&a);
    leave(&b);
}
#endif

int main(void) {
    signal(SIGPIPE, SIG_IGN);
    const char *t = test_home("vaults-e2e");
    if (!t || !realpath(t, home)) return 1;
    setenv("HOME", home, 1);
    setenv("XDG_RUNTIME_DIR", "/nonexistent", 1);
    unsetenv("DBUS_SESSION_BUS_ADDRESS");
    if (!vc_available()) { printf("skipped: needs lord-vault beside this program\n"); return 77; }
    mkdir(P("Work"), 0700);
    fsops_init(home, "tester");
    int err2 = dup(2), log = open(P("log"), O_RDWR | O_CREAT | O_TRUNC, 0600);     /* what goes to the log, looked at at the end */
    dup2(log, 2);
    principal();
#ifdef PROBE
    probes();
#else
    check(count() == 1, "one in the list, and none on the disk");
    check(access(P(".local/share/lordos/vault/vaults"), F_OK) && access(P(".local/share/lordos/vault/others"), F_OK), "with one vault nothing is written");
    theirs();
    together();
    gone();
    turn_kept();
    many();
#endif
    leave(&main_);
    dup2(err2, 2);
    close(err2);
    off_t ln = lseek(log, 0, SEEK_END);
    char *lt = calloc(1, (size_t)ln + 1);
    if (lt && pread(log, lt, (size_t)ln, 0) == ln) {
        fputs(lt, stderr);
        check(ln > 0 && !strstr(lt, "Trabajo") && !strstr(lt, "Personal") && !strstr(lt, ".kdbx") && !strstr(lt, "Banco"), "no name of a vault, a file or an item in the log");
    }
    free(lt);
    close(log);
    char c[PATH_MAX + 40];
    snprintf(c, sizeof c, "find '%s' -delete", home);
    if (system(c)) { /* */ }
    printf("vaults-e2e: %d/%d\n", total - fails, total);
    return fails ? 1 : 0;
}
#endif
