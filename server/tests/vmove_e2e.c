/* vmove_e2e.c — an item moved or copied between two vaults (docs/PASSWORDS-VAULTS.md 6; src/vault/vmove.c), with the real lord-vault
 * in its sandbox and lord-server's own client: with attachments, its past, a 2FA code, tags, a category of the person's; between
 * .kdbx, and with a first vault that is still an .lvault. And cut: either process killed at each step, and at any moment. After
 * each one the item is in one vault or in both, never in none, and whole; and asking again leaves it in one, once.
 *   vmove-e2e [cuts]   (120 by default) */
#include <poll.h>
#include "vaults_e2e.c"
#include <sys/mman.h>

#define PWA "clave de trabajo"
#define PWM "una clave larga"
static pid_t pid_of_new(const pid_t *was, int nw) {          /* the lord-vault that wasn't there before */
    pid_t v[32];
    int n = helpers(v, 32);
    for (int i = 0; i < n; i++) { int old = 0; for (int k = 0; k < nw; k++) old |= was[k] == v[i]; if (!old) return v[i]; }
    return 0;
}
typedef struct { Ch c; unsigned no; const char *pw; pid_t pid; char dir[80]; } Va;
static int open_(Va *v) {
    char j[200];
    pid_t w[32];
    int n = helpers(w, 32), r = join_(&v->c, v->no);
    if (r) { snprintf(last, sizeof last, "attach %d", r); return 0; }
    pid_t p = pid_of_new(w, n);
    if (p) v->pid = p;
    if (unlocked(&v->c)) return 1;
    snprintf(j, sizeof j, "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"%s\"}", v->pw);
    return ok(ask(&v->c, j, -1));
}
static int send_(Ch *c, const char *j) { return vw_send(c->fd, VW_REQ, ++c->id, j, strlen(j), NULL, 0); }
static double now_(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
static double at_most = 60;                                  /* seconds for an answer: a process that waits for another one for ever is a failure, not a test that hangs */
static const char *wait_(Ch *c) {
    static const VwAlloc al = { malloc, realloc, free };
    VMsg m;
    double end = now_() + at_most;
    for (;;) {
        struct pollfd p = { c->fd, POLLIN, 0 };
        if (end < now_() || poll(&p, 1, (int)((end - now_()) * 1000) + 1) < 1) return snprintf(last, sizeof last, "{\"error\":\"no-answer\"}"), last;
        if (vw_recv(c->fd, &m, &al)) return snprintf(last, sizeof last, "{\"error\":\"gone\"}"), last;
        int mine = m.kind == VW_REP && m.id == c->id;
        if (mine) snprintf(last, sizeof last, "%.*s", (int)m.len, m.json ? m.json : "");
        vw_msg_free(&m, &al);
        if (mine) return last;
    }
}

/* just opened: lord-server hears it a moment later */
static int pipe_(Va *a, Va *b) { int n = -1; for (int i = 0; i < 100 && (n = vc_move_pipe(a->no, b->no)) < 0; i++) usleep(20000); return n; }
/* what Passwords does. 0 done; 1: it arrived and wasn't taken away; -1 it didn't */
static char why[200];
static int move(Va *a, Va *b, const char *ids, int copy) {
    char j[1 << 15];
    int n = pipe_(a, b);
    snprintf(why, sizeof why, "pipe");
    if (n < 0) return -1;
    snprintf(j, sizeof j, "{\"op\":\"move-give\",\"n\":%d,\"copy\":%s,\"ids\":[%s]}", n, copy ? "true" : "false", ids);
    int s = send_(&a->c, j);
    snprintf(j, sizeof j, "{\"op\":\"move-take\",\"n\":%d,\"copy\":%s}", n, copy ? "true" : "false");
    s |= send_(&b->c, j);
    int g = ok(wait_(&a->c));
    if (!g) snprintf(why, sizeof why, "give: %.150s", last);
    if (!ok(wait_(&b->c))) { if (g) snprintf(why, sizeof why, "take: %.150s", last); return -1; }
    if (s || !g) return -1;
    if (!strstr(last, "\"saved\":true")) { snprintf(why, sizeof why, "not saved"); return 1; }
    if (copy) return 0;
    char items[1 << 14] = "";                                /* [{"from","id","sum"}] → [{"id","sum"}] */
    size_t k = 0;
    for (const char *q = last; (q = strstr(q, "\"from\":\"")) != NULL; q++) {
        const char *z = strstr(q, "\"sum\":\"");
        if (z) k += (size_t)snprintf(items + k, sizeof items - k, "%s{\"id\":\"%.32s\",\"sum\":\"%.32s\"}", k ? "," : "", q + 8, z + 7);
    }
    snprintf(j, sizeof j, "{\"op\":\"move-drop\",\"n\":%d,\"items\":[%s]}", n, items);
    ask(&a->c, j, -1);
    snprintf(why, sizeof why, "drop: %.150s", last);
    return ok(last) ? 0 : 1;
}

/* the items of a vault with that title: how many, and the id of the last one */
static int with_title(Va *v, const char *title, char id[40]) {
    char k[120];
    int n = 0;
    ask(&v->c, "{\"op\":\"list\"}", -1);
    if (!ok(last)) return -1;
    snprintf(k, sizeof k, "\"title\":\"%s\"", title);
    for (char *q = last; (q = strstr(q, k)) != NULL; q++) {
        char *b = q;
        while (b > last && strncmp(b, "{\"id\":\"", 7)) b--;
        if (id) snprintf(id, 40, "\"%.32s\"", b + 7);
        n++;
    }
    return n;
}
/* all of an item, but for its id, its category and its attachments' ids; with what the attachments hold */
static char *whole(Va *v, const char *id) {
    char j[300], *o = calloc(1, 1 << 20);
    snprintf(j, sizeof j, "{\"op\":\"get\",\"id\":%s,\"reveal\":true,\"hist\":true}", id);
    ask(&v->c, j, -1);
    if (!ok(last)) { free(o); return NULL; }
    size_t n = 0;
    char atts[16][40];
    int na = 0;
    for (const char *s = last; *s;) {
        if (!strncmp(s, "\"id\":\"", 6)) { if (na < 16) snprintf(atts[na++], 40, "%.32s", s + 6); s += 6; while (*s && *s != '"') s++; if (*s) s++; continue; }
        if (!strncmp(s, "\"cat\":\"", 7)) { s += 7; while (*s && *s != '"') s++; if (*s) s++; continue; }
        if (!strncmp(s, ",\"notes\":\"\"", 11)) { s += 11; continue; }        /* a version without notes: an .lvault doesn't say so */
        o[n++] = *s++;
    }
    for (int i = 1; i < na; i++) {                           /* the first id is the item's */
        int fd = memfd_create("att", MFD_CLOEXEC);
        snprintf(j, sizeof j, "{\"op\":\"att-get\",\"id\":%s,\"att\":\"%s\"}", id, atts[i]);
        if (!ok(ask(&v->c, j, dup(fd)))) { close(fd); n += (size_t)sprintf(o + n, "|unreadable"); continue; }
        uint8_t b[4096], h[32];
        Sha256 c;
        ssize_t r;
        sha256_init(&c);
        lseek(fd, 0, SEEK_SET);
        while ((r = read(fd, b, sizeof b)) > 0) sha256_update(&c, b, (size_t)r);
        sha256_final(&c, h);
        close(fd);
        o[n++] = '|';
        hex_encode(h, 32, o + n);
        n += 64;
    }
    return o;
}
static int same_item(char *a, char *b) {
    int r = a && b && !strcmp(a, b);
    size_t i = 0;
    while (!r && a && b && a[i] && a[i] == b[i]) i++;
    if (!r) printf("    was: …%.160s\n    is:  …%.160s\n", a ? a + (i > 40 ? i - 40 : 0) : "(none)", b ? b + (i > 40 ? i - 40 : 0) : "(none)");
    free(a);
    free(b);
    return r;
}

static int blob(size_t n, unsigned seed) {
    int fd = memfd_create("blob", MFD_CLOEXEC);
    uint8_t b[4096];
    for (size_t i = 0; i < n; i += sizeof b) { for (size_t k = 0; k < sizeof b; k++) b[k] = (uint8_t)(seed = seed * 1103515245u + 12345u, seed >> 16); if (write(fd, b, n - i < sizeof b ? n - i : sizeof b) < 0) break; }
    lseek(fd, 0, SEEK_SET);
    return fd;
}
/* an item with everything: saved three times, so it has a past */
static int rich(Va *v, const char *title, const char *cat, size_t big, char id[40]) {
    char j[1500], e[60] = "";
    int r = 1;
    for (int i = 0; i < 3 && r; i++) {
        snprintf(j, sizeof j, "{\"op\":\"save\",\"entry\":{%s\"cat\":\"%s\",\"title\":\"%s\",\"notes\":\"línea\\ndos ñ\",\"tags\":[\"casa\",\"tv\"],\"rotate\":90,\"f\":["
            "{\"k\":\"username\",\"t\":\"text\",\"v\":\"ana\"},{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"clave-%d\"},{\"k\":\"url\",\"t\":\"url\",\"v\":\"https://tv.example\"},"
            "{\"k\":\"otp\",\"t\":\"totp\",\"v\":\"otpauth://totp/x?secret=JBSWY3DPEHPK3PXP&issuer=x\"},{\"k\":\"c1\",\"t\":\"pin\",\"l\":\"PIN\",\"v\":\"12%d\"}]}}", e, cat, title, i, i);
        r = ok(ask(&v->c, j, -1));
        char *q = strstr(last, "\"id\":\"");
        if (r && q) { snprintf(id, 40, "\"%.32s\"", q + 6); snprintf(e, sizeof e, "\"id\":%s,", id); }
    }
    snprintf(j, sizeof j, "{\"op\":\"att-add\",\"id\":%s,\"name\":\"foto ñ.jpg\",\"mime\":\"image/jpeg\"}", id);
    r = r && ok(ask(&v->c, j, blob(big, 7)));
    snprintf(j, sizeof j, "{\"op\":\"att-add\",\"id\":%s,\"name\":\"empty.txt\",\"mime\":\"text/plain\"}", id);
    return r && ok(ask(&v->c, j, blob(0, 1)));
}

/* moved and copied, and what can't be */
static void plain(Va *a, Va *b, const char *what) {
    char id[40], i2[40], j[600];
    char *was;
    static int turn;                                         /* names of its own each time: the vaults keep what the one before left */
    char tn[32], ts[32], t1[32], t2[32], t3[32];
    turn++;
    snprintf(tn, 32, "Netflix 4K %d", turn); snprintf(ts, 32, "De una caja %d", turn); snprintf(t1, 32, "Uno %d", turn); snprintf(t2, 32, "Dos %d", turn); snprintf(t3, 32, "Tres %d", turn);
    printf("  %s\n", what);
    check(ok(ask(&a->c, "{\"op\":\"set-cats\",\"cats\":[{\"id\":\"mia1\",\"name\":\"Streaming\",\"icon\":\"folder\",\"color\":\"#ff0000\",\"template\":\"internet\"}]}", -1)), "a category of theirs, there");
    check(ok(ask(&b->c, "{\"op\":\"set-cats\",\"cats\":[{\"id\":\"otra9\",\"name\":\"Streaming\",\"icon\":\"folder\",\"color\":\"#00ff00\",\"template\":\"internet\"}]}", -1)), "one with that name, here");
    check(rich(a, tn, "mia1", 300000, id), "an item with everything");
    was = whole(a, id);
    check(!move(a, b, id, 0), why);
    check(with_title(a, tn, NULL) == 0 && with_title(b, tn, i2) == 1, "moved: in the other, and only there");
    check(same_item(was, whole(b, i2)), "whole: its fields, dates, past and attachments");
    snprintf(j, sizeof j, "{\"op\":\"get\",\"id\":%s}", i2);
    ask(&b->c, j, -1);
    check(strstr(last, "\"cat\":\"otra9\"") || (turn > 1 && strstr(last, "\"cat\":\"mia1\"")), "in the category with that name");   /* a vault of the round before has two with it */
    check(strcmp(id, i2), "with an id of its own");
    /* and back, and there again: the records of what was deleted don't take it away */
    int m1 = move(b, a, i2, 0), n1 = with_title(a, tn, id), m2 = move(a, b, id, 0);
    check(!m1 && n1 == 1 && !m2 && with_title(b, tn, i2) == 1 && with_title(a, tn, NULL) == 0, "back and forth");
    ask(&b->c, "{\"op\":\"lock\"}", -1);
    leave(&b->c);
    usleep(100000);
    check(open_(b) && with_title(b, tn, i2) == 1, "there after locking and opening");
    was = whole(b, i2);
    check(!move(b, a, i2, 1) && with_title(b, tn, NULL) == 1 && with_title(a, tn, id) == 1 && same_item(was, whole(a, id)), "a copy: in both");
    snprintf(j, sizeof j, "{\"op\":\"get\",\"id\":%s}", id);
    ask(&a->c, j, -1);
    check(strstr(last, "\"cat\":\"mia1\"") || (turn > 1 && strstr(last, "\"cat\":\"otra9\"")), "and here in theirs");
    check(!move(b, a, i2, 1) && with_title(a, tn, NULL) == 2, "copied again: another");
    /* a category the other doesn't have; several at once */
    check(ok(ask(&a->c, "{\"op\":\"set-cats\",\"cats\":[{\"id\":\"solo\",\"name\":\"Rara\",\"icon\":\"folder\",\"color\":\"#ff0000\",\"template\":\"internet\"}]}", -1)), "another category");
    char x[40], y[40], z[40], all[140];
    check(rich(a, t1, "solo", 10, x) && rich(a, t2, "wifi", 10, y) && rich(a, t3, "email", 10, z), "three");
    snprintf(all, sizeof all, "%s,%s,%s", x, y, z);
    check(!move(a, b, all, 0) && with_title(b, t1, x) == 1 && with_title(b, t2, y) == 1 && with_title(b, t3, NULL) == 1 && with_title(a, t2, NULL) == 0, "three at once");
    snprintf(j, sizeof j, "{\"op\":\"get\",\"id\":%s}", x);
    check(strstr(ask(&b->c, j, -1), "\"cat\":\"general\""), "without that category: General");
    snprintf(j, sizeof j, "{\"op\":\"get\",\"id\":%s}", y);
    check(strstr(ask(&b->c, j, -1), "\"cat\":\"wifi\""), "one everybody has stays");
    /* what isn't moved */
    snprintf(j, sizeof j, "{\"op\":\"save\",\"entry\":{\"cat\":\"safe\",\"title\":\"%s\",\"f\":[{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"q\"}]}}", ts);
    check(ok(ask(&a->c, j, -1)), "one of a safe");
    with_title(a, ts, x);
    check(move(a, b, x, 0) < 0 && strstr(why, "stays") && with_title(a, ts, NULL) == 1 && with_title(b, ts, NULL) == 0, "doesn't go");
    check(move(a, b, x, 1) < 0 && with_title(b, ts, NULL) == 0, "nor a copy of it");
    check(move(a, b, "\"00112233445566778899aabbccddeeff\"", 0) < 0 && strstr(why, "not-found"), "one that isn't there");
    check(vc_move_pipe(a->no, a->no) < 0 && vc_move_pipe(a->no, 9999) < 0, "from a vault to itself, or to none: no pipe");
    /* nothing without lord-server's pipe, nor what wasn't given, nor with another sum */
    check(err(ask(&a->c, "{\"op\":\"move-give\",\"n\":7777,\"ids\":[\"00112233445566778899aabbccddeeff\"]}", -1), "bad-request") && err(ask(&b->c, "{\"op\":\"move-take\",\"n\":7777}", -1), "bad-request"), "no pipe");
    with_title(b, t3, z);
    snprintf(j, sizeof j, "{\"op\":\"move-drop\",\"n\":7777,\"items\":[{\"id\":%s,\"sum\":\"00112233445566778899aabbccddeeff\"}]}", z);
    check(err(ask(&b->c, j, -1), "bad-request") && with_title(b, t3, NULL) == 1, "nothing that wasn't given is taken away");
    int n = pipe_(b, a);
    snprintf(j, sizeof j, "{\"op\":\"move-give\",\"n\":%d,\"ids\":[%s]}", n, z);
    check(ok(ask(&b->c, j, -1)), "given, small enough to wait in the pipe");
    snprintf(j, sizeof j, "{\"op\":\"move-drop\",\"n\":%d,\"items\":[{\"id\":%s,\"sum\":\"00112233445566778899aabbccddeeff\"}]}", n, z);
    check(strstr(ask(&b->c, j, -1), "\"gone\":0") && with_title(b, t3, NULL) == 1, "and with another sum it stays");
    /* locked in between */
    ask(&b->c, "{\"op\":\"lock\"}", -1);
    usleep(100000);
    check(vc_move_pipe(a->no, b->no) < 0, "with one locked, no pipe");
    leave(&b->c);
    usleep(100000);
    check(open_(b), "opened");
    /* changed here while it was on its way: the one of now stays */
    n = pipe_(b, a);
    with_title(b, t3, z);
    snprintf(j, sizeof j, "{\"op\":\"move-give\",\"n\":%d,\"ids\":[%s]}", n, z);
    ask(&b->c, j, -1);
    snprintf(j, sizeof j, "{\"op\":\"move-take\",\"n\":%d}", n);
    char s[40] = "", *q = strstr(ask(&a->c, j, -1), "\"sum\":\"");
    if (q) snprintf(s, sizeof s, "\"%.32s\"", q + 7);
    snprintf(j, sizeof j, "{\"op\":\"save\",\"entry\":{\"id\":%s,\"cat\":\"email\",\"title\":\"%s\",\"notes\":\"cambiada\",\"f\":[]}}", z, t3);
    check(q && ok(ask(&b->c, j, -1)), "arrived, and changed before it was taken away");
    snprintf(j, sizeof j, "{\"op\":\"move-drop\",\"n\":%d,\"items\":[{\"id\":%s,\"sum\":%s}]}", n, z, s[0] ? s : "\"\"");
    check(strstr(ask(&b->c, j, -1), "\"gone\":0") && with_title(b, t3, NULL) == 1 && with_title(a, t3, NULL) == 1, "it stays, with its change");
}

/* the file of the one that receives can't be written: it is in both, and asking again when it can finishes it */
static void waits(Va *a, Va *b, const char *dir) {
    char id[40], away[PATH_MAX + 200];
    check(rich(a, "Espera", "internet", 5000, id), "one more");
    snprintf(away, sizeof away, "%s", P("away"));
    check(!rename(P(dir), away), "its folder isn't there");
    int r = move(a, b, id, 0);
    check(r == 1 && with_title(a, "Espera", NULL) == 1 && with_title(b, "Espera", NULL) == 1, "it waits in the other, and isn't taken away from here");
    check(!rename(away, P(dir)), "it is back");
    check(!move(a, b, id, 0) && with_title(a, "Espera", NULL) == 0 && with_title(b, "Espera", NULL) == 1, "asked again: moved, once");
}

static int nboth, nleft, narrived, nkilled;
static void die(Va *v, const char *step) {
    char p[160];
    snprintf(p, sizeof p, "%s/die", v->dir);
    int fd = open(P(p), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd >= 0) { if (write(fd, step, strlen(step)) < 0) { /* */ } close(fd); }
}
static void undie(Va *v) { char p[160]; snprintf(p, sizeof p, "%s/die", v->dir); unlink(P(p)); }
static int back(Va *v) {                                     /* its process may be gone */
    undie(v);
    if (unlocked(&v->c)) return 1;
    leave(&v->c);
    for (int i = 0; i < 50; i++) { usleep(20000); if (open_(v)) return 1; leave(&v->c); }
    return 0;
}
/* ---- one of the two as nobody would want it: a byte now and then, or half of it and no more. The other one doesn't wait for it, and
 * a lock doesn't wait for either ---- */
static void slow(Va *v, const char *how) {
    char p[160];
    snprintf(p, sizeof p, "%s/slow", v->dir);
    if (!how) { unlink(P(p)); return; }
    int fd = open(P(p), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd >= 0) { if (write(fd, how, strlen(how)) < 0) { /* */ } close(fd); }
}
static void both_asked(Va *a, Va *b, const char *id) {
    char j[300];
    int n = pipe_(a, b);
    snprintf(j, sizeof j, "{\"op\":\"move-give\",\"n\":%d,\"ids\":[%s]}", n, id);
    send_(&a->c, j);
    snprintf(j, sizeof j, "{\"op\":\"move-take\",\"n\":%d}", n);
    send_(&b->c, j);
}
static void hostile(Va *a, Va *b) {
    static const struct { int who; const char *how, *what; } T[] = {
        { 0, "1", "a side that gives a byte at a time" }, { 0, "half", "one that gives half" },
        { 1, "1", "a side that takes a byte at a time" }, { 1, "half", "one that takes half" } };
    static int turn;
    char id[40], t[40], lbl[160];
    double worst = 0;
    at_most = 12;
    snprintf(t, sizeof t, "Lenta %d", ++turn);
    if (!rich(a, t, "internet", 300000, id)) { check(0, "an item"); return; }
    for (int i = 0; i < 4; i++) {
        Va *bad = T[i].who ? b : a, *good = T[i].who ? a : b;
        slow(bad, T[i].how);
        double t0 = now_();
        both_asked(a, b, id);
        const char *w = wait_(&good->c);
        double took = now_() - t0;
        snprintf(lbl, sizeof lbl, "%s: the other gives up, all of it counted (%.1f s)", T[i].what, took);
        check(err(w, "pipe") && took > 3 && took < 6, lbl);
        slow(bad, NULL);
        check(!ok(wait_(&bad->c)), "and that one, when it ends");
        check(with_title(a, t, NULL) == 1 && with_title(b, t, NULL) == 0, "it is where it was");
        /* all locked with it in the middle, and only one of them, from its window */
        for (int one = 0; one < 3; one++) {
            slow(bad, T[i].how);
            both_asked(a, b, id);
            usleep(400000);
            Va *o = one == 1 ? a : one == 2 ? b : NULL;
            t0 = now_();
            if (!o) vc_lock_vaults("screen");
            else vw_send(o->c.fd, VW_REQ, 1u << 30, "{\"op\":\"lock\"}", 13, NULL, 0);
            const char *x1 = wait_(o == b ? &b->c : &a->c);
            int k1 = err(x1, "locked") || (!o && err(x1, "pipe"));     /* all of them: it may hear first that the other one is gone */
            took = now_() - t0;
            const char *x2 = wait_(o == b ? &a->c : &b->c);
            int k2 = err(x2, "pipe") || (!o && err(x2, "locked"));
            double both = now_() - t0;
            if (took > worst) worst = took;
            if (!o && both > worst) worst = both;
            snprintf(lbl, sizeof lbl, "%s, %s: locked at once (%.3f s, both %.3f s)", T[i].what, !o ? "lock all" : o == a ? "the one that gives locked" : "the one that takes locked", took, both);
            check(k1 && k2 && took < 1 && (o == good || both < 1.5), lbl);      /* the bad one, when the other is locked, ends in its own time */
            check((o == b || !unlocked(&a->c)) && (o == a || !unlocked(&b->c)), "and closed");
            slow(bad, NULL);
            leave(&a->c); leave(&b->c);
            usleep(100000);
            check(open_(a) && open_(b), "both open again");
            check(with_title(a, t, id) == 1 && with_title(b, t, NULL) == 0, "it is where it was, once");
        }
    }
    check(!move(a, b, id, 0) && with_title(a, t, NULL) == 0 && with_title(b, t, NULL) == 1, "asked again: moved, once");
    printf("  a side that drags or stops: the slowest lock %.3f s\n", worst);
    at_most = 60;
    /* a copy tried again from the same press is the same one; from another press, another */
    char j[300];
    with_title(b, t, id);
    for (int i = 0; i < 3; i++) {
        int n = pipe_(b, a);
        snprintf(j, sizeof j, "{\"op\":\"move-give\",\"n\":%d,\"copy\":true,\"ids\":[%s]}", n, id);
        send_(&b->c, j);
        snprintf(j, sizeof j, "{\"op\":\"move-take\",\"n\":%d,\"copy\":true,\"again\":\"%s\"}", n, i < 2 ? "press1" : "press2");
        send_(&a->c, j);
        int k = ok(wait_(&b->c));
        check(ok(wait_(&a->c)) && k && with_title(a, t, NULL) == (i < 2 ? 1 : 2) && with_title(b, t, NULL) == 1, i ? i < 2 ? "copied again from the same press: one" : "from another press: another" : "copied");
    }
}

static void cut(Va *a, Va *b, int i) {
    static const struct { int who; const char *step; } at[] = { { 0, "giving" }, { 1, "taking" }, { 1, "taken" }, { 1, "before-save" }, { 1, "saved" }, { 1, "read-back" }, { 0, "dropped" }, { 0, "drop-saved" } };
    char title[40], id[40], x[40] = "", y[40] = "";
    const int S = sizeof at / sizeof *at;
    snprintf(title, sizeof title, "Item %d", i);
    if (!rich(a, title, "internet", i % 3 ? 2000 : 200000, id)) { check(0, "an item"); return; }
    char *was = whole(a, id);
    pid_t shot = 0;
    int random = i % 2;
    if (!random) die(at[i / 2 % S].who ? b : a, at[i / 2 % S].step);
    else {
        pid_t p = i / 2 % 2 ? a->pid : b->pid;               /* either one, at any moment of it */
        useconds_t t = (useconds_t)(rand() % 300000);
        if (!(shot = fork())) { usleep(t); kill(p, SIGKILL); _exit(0); }
    }
    int r = move(a, b, id, 0);
    char how[200];
    snprintf(how, sizeof how, "%s", why);
    if (shot > 0) waitpid(shot, NULL, 0);
    pid_t v[32];
    int died = 0;
    for (int k = 0; k < (random ? 3 : 200) && !died; k++) { usleep(3000); died = helpers(v, 32) < 3; }
    nkilled += died;
    if (!random) check(died, at[i / 2 % S].step);
    check(back(a) && back(b), "both open again");
    int na = with_title(a, title, x), nb = with_title(b, title, y);
    if (na < 0 || nb < 0 || na + nb < 1) printf("  cut %d (%s), said %d: %s\n", i, random ? "random" : at[i / 2 % S].step, r, how);
    check(na >= 0 && nb >= 0 && na + nb >= 1 && na <= 1 && nb <= 1, "in one or in both, never in none");
    if (na == 1) check(same_item(strdup(was ? was : ""), whole(a, x)), "whole, here");
    if (nb == 1) check(same_item(strdup(was ? was : ""), whole(b, y)), "whole, there");
    check(r || (!na && nb == 1), "said to be done: it is");
    nboth += na == 1 && nb == 1; nleft += na == 1 && !nb; narrived += !na && nb == 1;
    if (na == 1) { r = move(a, b, x, 0); check(!r, why); check(with_title(a, title, NULL) == 0 && with_title(b, title, y) == 1, "asked again: in the other, once"); }
    if (y[0]) check(same_item(was, whole(b, y)), "and whole"); else free(was);
    char j[100];
    snprintf(j, sizeof j, "{\"op\":\"purge\",\"id\":%s}", y[0] ? y : "\"\"");
    ask(&b->c, j, -1);
}

int main(int argc, char **argv) {
    int cuts = argc > 1 ? atoi(argv[1]) : 120;
    setvbuf(stdout, NULL, _IOLBF, 0);
    signal(SIGPIPE, SIG_IGN);
    const char *t = test_home("vmove-e2e");
    if (!t || !realpath(t, home)) return 1;
    setenv("HOME", home, 1);
    setenv("XDG_RUNTIME_DIR", "/nonexistent", 1);
    unsetenv("DBUS_SESSION_BUS_ADDRESS");
    if (!vc_available()) { printf("skipped: needs lord-vault beside this program\n"); return 77; }
    fsops_init(home, "tester");
    /* the first vault: a .kdbx, and an .lvault as before 0.8.10.5. Each in a process of its own: lord-server keeps what it knows */
    for (int kind = 0; kind < 2; kind++) {
        char h2[PATH_MAX];
        int st = 0;
        snprintf(h2, sizeof h2, "%s", P(kind ? "two" : "one"));
        fflush(stdout);
        pid_t p = fork();
        if (p) { waitpid(p, &st, 0); total++; fails += !WIFEXITED(st) || WEXITSTATUS(st); continue; }
        snprintf(home, sizeof home, "%s", h2);
        mkdir(home, 0700);
        setenv("HOME", home, 1);
        fsops_init(home, "tester");
        int err2 = dup(2), log = open(P("log"), O_RDWR | O_CREAT | O_TRUNC, 0600);
        dup2(log, 2);
        srand(20261228u + (unsigned)kind);
        mkdir(P("Work"), 0700); mkdir(P("Home"), 0700);
        Va m = { .no = 0, .pw = PWM, .dir = ".local/share/lordos/vault" }, a = { .pw = PWA }, b = { .pw = PWA };
        pid_t w[32] = { 0 };
        if (!kind) { principal(); m.c = main_; }
        else {
            check(!join_(&m.c, 0), "the first vault");
            check(ok(ask(&m.c, "{\"op\":\"create\",\"method\":\"password\",\"password\":\"" PWM "\"}", -1)) && !access(P(".local/share/lordos/vault/contrasenas.lvault"), F_OK), "an .lvault");
        }
        m.pid = pid_of_new(w, 0);
        int n = helpers(w, 32), no = make(&a.c, "Trabajo", "Work/A.kdbx", PWA);
        check(no > 0, "another"); a.no = (unsigned)no; a.pid = pid_of_new(w, n); snprintf(a.dir, sizeof a.dir, ".local/share/lordos/vault/others/%d", no);
        n = helpers(w, 32);
        no = make(&b.c, "Casa", "Home/B.kdbx", PWA);
        check(no > 0, "and another"); b.no = (unsigned)no; b.pid = pid_of_new(w, n); snprintf(b.dir, sizeof b.dir, ".local/share/lordos/vault/others/%d", no);
        check(m.pid && a.pid && b.pid, "three processes");
        if (!kind) plain(&a, &b, ".kdbx to .kdbx");
        plain(&m, &a, kind ? ".lvault to .kdbx" : "the first one's .kdbx to another");
        plain(&b, &m, kind ? ".kdbx to .lvault" : "a .kdbx to the first one's");
        if (!kind) waits(&a, &b, "Home");
        hostile(&m, &b);                                     /* the first one's process is another one's code too: the keyring, Mail's keys */
        check(back(&a), "the third one, locked with them, is open");
        for (int i = 0; i < cuts / 2 && fails < 20; i++) {
            Va *v[3] = { &m, &a, &b };
            int f = i % 3, q = (f + 1 + i / 3 % 2) % 3;
            cut(v[f], v[q], i);
            if (i % 100 == 99) { printf("  %d cuts\n", i + 1); fflush(stdout); }
        }
        printf("  %d cuts: %d in both, %d still where they were, %d arrived; a process killed in %d\n", nboth + nleft + narrived, nboth, nleft, narrived, nkilled);
        leave(&a.c); leave(&b.c); leave(&m.c);
        vc_lock_all("logout");
        dup2(err2, 2);
        off_t ln = lseek(log, 0, SEEK_END);
        char *lt = calloc(1, (size_t)ln + 1);
        if (lt && pread(log, lt, (size_t)ln, 0) == ln) { if (fails) fputs(lt + (ln > 4000 ? ln - 4000 : 0), stderr); check(!strstr(lt, "Trabajo") && !strstr(lt, ".kdbx") && !strstr(lt, "Netflix") && !strstr(lt, "clave-"), "no name nor secret in the log"); }
        free(lt);
        printf("vmove-e2e %s: %d/%d\n", kind ? "with an .lvault" : ".kdbx", total - fails, total);
        fflush(stdout);
        _exit(fails ? 1 : 0);
    }
    char c[PATH_MAX + 40];
    snprintf(c, sizeof c, "find '%s' -delete", home);
    if (system(c)) { /* */ }
    printf("vmove-e2e: %s\n", fails ? "FAILED" : "ok");
    return fails ? 1 : 0;
}
