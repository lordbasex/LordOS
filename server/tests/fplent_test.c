/* fplent_test.c — "Open with" for a Flatpak app through a lent copy (src/fplent.c; docs/FLATPAK.md, "The lent folder
 * for Open with"). The copy-back state machine, with a temporary home, a fake app scope (a cgroup.events file this test
 * writes) and a fake Flatpak-like app (a child process that saves the way LibreOffice does: a lock file next to the
 * document, a temporary file renamed over it):
 *   1. what is never lent as a copy (a key, a hidden file, a link, a second name, a folder, a non-canonical path);
 *   2. the copy: alone in a folder of its own under ~/.var/app/<id>/lordos-lent/, the same text, a record;
 *   3. saved: put back atomically (a new inode at the original's name, its mode kept, the siblings untouched, no
 *      temporary file left);
 *   4. the original changed meanwhile: both kept, "<name> (from <App>)<.ext>", the person told; later saves go there;
 *   5. a put-back that fails (the folder not writable): told, the copy kept, retried at the next save;
 *   6. the app exits (the scope empties): the lent folder (lock files too) and the record go; what else the app saved
 *      there (a Save As with another name, a folder) goes to the Trash, never deleted, and the person is told;
 *   7. it exits and the put-back fails: kept and offered (pending), recovered;
 *   8. lord-server stopped before the app (crash): at the next start a copy with changes is offered and recovered, one
 *      already put back is removed silently, a discarded one goes to the Trash; an invalid record is removed;
 *   9. a second "Open with" of the same file reuses the copy; the kept version's name template; a launch that never
 *      starts; the app swapping its copy for a link or a second name of another file;
 *  10. nothing blocks the main loop: with a slow disk (the worker sleeps per MB), the lend and the put-back of an 8 MB
 *      file return at once and the loop keeps turning while the worker copies; the original's user.* attributes are
 *      kept on the put-back. */
#include "../src/fplent.h"
#include "../src/fsops.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/xattr.h>
#include <time.h>
#include <unistd.h>

static int fails, checks;
#define CHECK(c, what) do { checks++; if (!(c)) { printf("FAIL: %s\n", what); fails++; } } while (0)

static char home[1024], cg[1200], rec[1200];
static const char *ID = "org.example.App";

/* the launcher's grant rule, as apps.c's (string compares): never the home, keys or LordOS's folders */
int apps_grant_ok(const char *path) {
    static const char *const deny[] = { "/.ssh", "/.config/autostart", "/.local/share/lordos", NULL };
    char full[1200];
    if (!strcmp(path, home)) return 0;
    for (int i = 0; deny[i]; i++) {
        snprintf(full, sizeof full, "%s%s", home, deny[i]);
        size_t n = strlen(full);
        if (!strncmp(path, full, n) && (path[n] == '/' || !path[n])) return 0;
    }
    return 1;
}

static char last_state[32], last_saved[512], last_token[40];
static int events;
static void on_event(const char *kind, const char *json) {
    if (strcmp(kind, "flatpak-lent")) return;
    events++;
    const char *s = strstr(json, "\"state\":\"");
    snprintf(last_state, sizeof last_state, "%.*s", s ? (int)strcspn(s + 9, "\"") : 0, s ? s + 9 : "");
    s = strstr(json, "\"saved\":\"");
    snprintf(last_saved, sizeof last_saved, "%.*s", s ? (int)strcspn(s + 9, "\"") : 0, s ? s + 9 : "");
    s = strstr(json, "\"token\":\"");
    snprintf(last_token, sizeof last_token, "%.*s", s ? (int)strcspn(s + 9, "\"") : 0, s ? s + 9 : "");
}

static double now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

static void put(const char *path, const char *text) {
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) { perror(path); exit(1); }
    if (write(fd, text, strlen(text)) < 0) {}
    close(fd);
}

static int is(const char *path, const char *text) {
    char buf[256];
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    ssize_t n = read(fd, buf, sizeof buf - 1);
    close(fd);
    if (n < 0) return 0;
    buf[n] = 0;
    return !strcmp(buf, text);
}

static int entries(const char *dir) {
    DIR *d = opendir(dir);
    if (!d) return -1;
    int n = 0;
    struct dirent *e;
    while ((e = readdir(d))) if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) n++;
    closedir(d);
    return n;
}

static int exists(const char *p) { struct stat st; return !lstat(p, &st); }
static ino_t inode(const char *p) { struct stat st; return lstat(p, &st) ? 0 : st.st_ino; }

static void scope(const char *id, int populated) {
    char p[1400];
    snprintf(p, sizeof p, "%s/app-lordos-fp-%s.scope", cg, id);
    mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/app-lordos-fp-%s.scope/cgroup.events", cg, id);
    put(p, populated ? "populated 1\nfrozen 0\n" : "populated 0\nfrozen 0\n");
}

/* the fake app: LibreOffice's save in the lent folder (a lock file, a temporary file renamed over the document) */
static void app_save(const char *copy, const char *text, int keep_lock) {
    pid_t pid = fork();
    if (pid == 0) {
        char dir[1400], lock[1600], tmp[1600];
        snprintf(dir, sizeof dir, "%s", copy);
        char *s = strrchr(dir, '/');
        *s = 0;
        snprintf(lock, sizeof lock, "%s/.~lock.%s#", dir, s + 1);
        snprintf(tmp, sizeof tmp, "%s/lu12345.tmp", dir);
        int fd = open(lock, O_WRONLY | O_CREAT | O_TRUNC, 0600);
        if (fd < 0) _exit(2);
        close(fd);
        fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0600);
        if (fd < 0 || write(fd, text, strlen(text)) < 0) _exit(3);
        close(fd);
        if (rename(tmp, copy)) _exit(4);
        if (!keep_lock) unlink(lock);
        _exit(0);
    }
    int st = 0;
    waitpid(pid, &st, 0);
    if (!WIFEXITED(st) || WEXITSTATUS(st)) { printf("FAIL: the fake app could not save (%d)\n", WEXITSTATUS(st)); fails++; }
}

/* the main loop's part: the events, then the work once the quiet time is over */
static void settle(void) {
    fplent_dispatch();
    fplent_tick(now_ms() + FPLENT_SETTLE_MS + 500);
    fplent_idle(30000);                         /* the worker's jobs, and what their results start */
    fplent_tick(now_ms() + FPLENT_SETTLE_MS + 500);
    fplent_idle(30000);
}

/* fplent_prepare's callback: the launcher's part (apps.c lent_ready) */
static char ready_copy[2048];
static int ready_h = -9, ready_calls;
static void ready(int h, const char *copy, void *ud) {
    (void)ud;
    ready_h = h;
    ready_calls++;
    snprintf(ready_copy, sizeof ready_copy, "%s", copy ? copy : "");
}

/* a lend as the launcher asks for it, waiting for the worker's copy */
static int lend_as(const char *id, const char *app, const char *path, char *copy, size_t n) {
    ready_h = -9;
    ready_copy[0] = 0;
    int h = fplent_prepare(id, app, path, ready, NULL);
    if (h < 0) return h;
    fplent_idle(30000);
    snprintf(copy, n, "%s", ready_copy);
    return ready_h == h ? h : -1;
}

static int lend(const char *rel, char *copy, size_t n) {
    char p[1400];
    snprintf(p, sizeof p, "%s%s", home, rel);
    return lend_as(ID, "Example App", p, copy, n);
}

int main(void) {
    char tmpl[] = "/tmp/fplent-test.XXXXXX";
    if (!mkdtemp(tmpl) || !realpath(tmpl, home)) { perror("mkdtemp"); return 1; }
    fsops_init(home, "tester");
    char p[1600], q[2100], copy[2048], copy2[2048];
    const char *dirs[] = { "/.ssh", "/.var", "/.var/app", "/.var/app/org.example.App", "/.var/app/org.example.Other", "/.local",
                           "/.local/share", "/.local/share/lordos", "/Projects", "/cg", NULL };
    for (int i = 0; dirs[i]; i++) { snprintf(p, sizeof p, "%s%s", home, dirs[i]); mkdir(p, 0700); }
    snprintf(cg, sizeof cg, "%s/cg", home);
    snprintf(rec, sizeof rec, "%s/.local/share/lordos/lent", home);
    snprintf(p, sizeof p, "%s/.ssh/id", home); put(p, "key");
    snprintf(p, sizeof p, "%s/.notes", home); put(p, "hidden");
    snprintf(p, sizeof p, "%s/Projects/report.odt", home); put(p, "v1");
    chmod(p, 0640);
    snprintf(p, sizeof p, "%s/Projects/secret.txt", home); put(p, "sibling");
    snprintf(p, sizeof p, "%s/Projects/link.odt", home); if (symlink("report.odt", p)) {}
    snprintf(p, sizeof p, "%s/Projects/two.txt", home); put(p, "two");
    snprintf(q, sizeof q, "%s/Projects/two-b.txt", home); if (link(p, q)) {}
    fplent_on_event(on_event);
    CHECK(fplent_init(home, rec, cg) == 0, "init");
    scope(ID, 0);

    /* 1 */
    CHECK(lend("/.ssh/id", copy, sizeof copy) < 0, "1: a key isn't lent");
    CHECK(lend("/.notes", copy, sizeof copy) < 0, "1: a hidden file isn't lent");
    CHECK(lend("/Projects/link.odt", copy, sizeof copy) < 0, "1: a link isn't lent");
    CHECK(lend("/Projects/two.txt", copy, sizeof copy) < 0, "1: a file with a second name isn't lent");
    CHECK(lend("/Projects", copy, sizeof copy) < 0, "1: a folder isn't lent as a copy");
    CHECK(lend("/Projects/./report.odt", copy, sizeof copy) < 0 && lend("//Projects/report.odt", copy, sizeof copy) < 0,
          "1: a path not written the plain way isn't lent");
    CHECK(lend_as("bad id", "X", p, copy, sizeof copy) < 0, "1: a bad app id");

    /* 2 */
    int h = lend("/Projects/report.odt", copy, sizeof copy);
    CHECK(h >= 0, "2: an ordinary file is lent");
    snprintf(p, sizeof p, "%s/.var/app/%s/lordos-lent/", home, ID);
    CHECK(!strncmp(copy, p, strlen(p)) && strlen(copy) == strlen(p) + 33 + strlen("report.odt"), "2: in the app's own lent folder");
    CHECK(is(copy, "v1"), "2: the same text");
    snprintf(q, sizeof q, "%s", copy);
    *strrchr(q, '/') = 0;
    CHECK(entries(q) == 1, "2: alone in its folder: no sibling of the original");
    struct stat st;
    CHECK(!stat(copy, &st) && (st.st_mode & 0777) == 0600, "2: the copy is the person's alone");
    CHECK(entries(rec) == 1, "2: one record");
    fplent_started(h);
    CHECK(fplent_state(h) == FPLENT_S_ACTIVE, "2: active");
    scope(ID, 1);
    fplent_dispatch();

    /* 3 */
    snprintf(p, sizeof p, "%s/Projects/report.odt", home);
    ino_t before = inode(p);
    app_save(copy, "v2", 1);
    settle();
    CHECK(is(p, "v2"), "3: saved: the app's version is at the original's name");
    CHECK(inode(p) != before, "3: by a rename (a new file, never written in place)");
    CHECK(!stat(p, &st) && (st.st_mode & 0777) == 0640, "3: the original's mode kept");
    snprintf(q, sizeof q, "%s/Projects/secret.txt", home);
    CHECK(is(q, "sibling"), "3: the sibling untouched");
    snprintf(q, sizeof q, "%s/Projects", home);
    CHECK(entries(q) == 5, "3: no temporary or lock file left next to the original");
    app_save(copy, "v2b", 1);
    settle();
    CHECK(is(p, "v2b"), "3: a second save too");

    /* 4 */
    events = 0;
    put(p, "theirs");
    app_save(copy, "v3", 1);
    settle();
    snprintf(q, sizeof q, "%s/Projects/report (from Example App).odt", home);
    CHECK(is(p, "theirs"), "4: the original changed meanwhile: kept as it is");
    CHECK(is(q, "v3"), "4: the app's version next to it, \"<name> (from <App>)\"");
    CHECK(events == 1 && !strcmp(last_state, "conflict") && !strcmp(last_saved, "report (from Example App).odt"), "4: the person is told");
    app_save(copy, "v4", 1);
    settle();
    CHECK(is(q, "v4") && is(p, "theirs"), "4: later saves go to the kept version");
    snprintf(q, sizeof q, "%s/Projects", home);
    CHECK(entries(q) == 6, "4: one kept version only");

    /* 5 */
    snprintf(q, sizeof q, "%s/Projects/report (from Example App).odt", home);
    if (geteuid() != 0) {
        snprintf(p, sizeof p, "%s/Projects", home);
        chmod(p, 0500);
        events = 0;
        app_save(copy, "v5", 1);
        settle();
        CHECK(is(q, "v4"), "5: the folder not writable: nothing written");
        CHECK(events == 1 && !strcmp(last_state, "failed"), "5: the person is told");
        CHECK(fplent_state(h) == FPLENT_S_ACTIVE && is(copy, "v5"), "5: the copy kept");
        chmod(p, 0700);
        app_save(copy, "v6", 1);
        settle();
        CHECK(is(q, "v6"), "5: put back at the next save");
    } else printf("skipped 5: running as root\n");

    /* 6 */
    snprintf(q, sizeof q, "%s", copy);
    *strrchr(q, '/') = 0;
    CHECK(entries(q) >= 2, "6: the app's lock file is in the lent folder");
    {   /* the app's Save As starts in the copy's folder: another name, a folder made there, an empty file */
        char f[2400];
        snprintf(f, sizeof f, "%s/report v2.docx", q); put(f, "saved as");
        snprintf(f, sizeof f, "%s/Drafts", q); mkdir(f, 0700);
        snprintf(f, sizeof f, "%s/Drafts/d.odt", q); put(f, "draft");
        snprintf(f, sizeof f, "%s/empty.odt", q); put(f, "");
    }
    int ev6 = events;
    scope(ID, 0);
    settle();
    CHECK(fplent_state(h) == FPLENT_S_FREE, "6: the app exited: done");
    CHECK(!exists(q), "6: the lent folder (copy and lock file) is gone");
    CHECK(entries(rec) == 0, "6: the record is gone");
    {
        char f[2400];
        snprintf(f, sizeof f, "%s/.local/share/Trash/files/report v2.docx", home);
        CHECK(is(f, "saved as"), "6: a Save As with another name in the lent folder goes to the Trash, not deleted");
        snprintf(f, sizeof f, "%s/.local/share/Trash/files/Drafts/d.odt", home);
        CHECK(is(f, "draft"), "6: a folder the app made there goes to the Trash with what it holds");
        snprintf(f, sizeof f, "%s/.local/share/Trash/files/empty.odt", home);
        CHECK(!exists(f), "6: an empty file is just removed");
        snprintf(f, sizeof f, "%s/.local/share/Trash/files/report.odt", home);
        CHECK(!exists(f), "6: the copy put back and the lock file aren't sent to the Trash");
        CHECK(events == ev6 + 1 && !strcmp(last_state, "trashed") && last_saved[0],
              "6: the person is told once, with the file's place");
        snprintf(f, sizeof f, "%s/Projects", home);
        CHECK(!exists(strcat(f, "/report v2.docx")), "6: nothing else is written in the original's folder");
    }

    /* 7 */
    if (geteuid() != 0) {
        snprintf(p, sizeof p, "%s/Projects/b.txt", home); put(p, "b1");
        h = lend("/Projects/b.txt", copy, sizeof copy);
        fplent_started(h);
        scope(ID, 1);
        fplent_dispatch();
        app_save(copy, "b2", 0);
        fplent_dispatch();                      /* noted, not yet put back */
        snprintf(q, sizeof q, "%s/Projects", home);
        chmod(q, 0500);
        scope(ID, 0);
        events = 0;
        settle();
        CHECK(fplent_state(h) == FPLENT_S_KEPT && is(p, "b1"), "7: exited, the put-back failed: kept");
        CHECK(events == 1 && !strcmp(last_state, "pending"), "7: one notice, offered for recovery");
        char j[4096];
        CHECK(fplent_pending_json(j, sizeof j) == 1 && strstr(j, "\"name\":\"b.txt\"") && strstr(j, last_token), "7: pending lists it");
        chmod(q, 0700);
        CHECK(fplent_recover(last_token) == 0 && fplent_idle(30000) == 0 && is(p, "b2"), "7: recovered");
        CHECK(fplent_state(h) == FPLENT_S_FREE && entries(rec) == 0, "7: then everything goes");
    } else printf("skipped 7: running as root\n");

    /* 8 */
    snprintf(p, sizeof p, "%s/Projects/c.txt", home); put(p, "c1");
    snprintf(q, sizeof q, "%s/Projects/d.txt", home); put(q, "d1");
    char pe[1600];
    snprintf(pe, sizeof pe, "%s/Projects/e.txt", home); put(pe, "e1");
    int hd = lend("/Projects/d.txt", copy2, sizeof copy2);
    fplent_started(hd);
    app_save(copy2, "d2", 1);
    settle();                                   /* put back, then lord-server stops */
    int hc = lend("/Projects/c.txt", copy, sizeof copy);
    fplent_started(hc);
    app_save(copy, "c2", 1);                    /* saved, lord-server stops before putting it back */
    char copye[2048];
    int he = lend("/Projects/e.txt", copye, sizeof copye);
    fplent_started(he);
    app_save(copye, "e2", 1);
    CHECK(hc >= 0 && hd >= 0 && he >= 0 && is(q, "d2") && is(p, "c1"), "8: before the crash");
    char bad[1600];
    snprintf(bad, sizeof bad, "%s/0123456789abcdef0123456789abcdef", rec);
    put(bad, "lordos-lent 1\nid=org.example.App\napp=X\nsrc=/etc/passwd\norig=/etc/passwd\nname=passwd\n");
    fplent_reset();
    events = 0;
    CHECK(fplent_init(home, rec, cg) == 0 && fplent_idle(30000) == 0, "8: the next start");
    char j[4096];
    int np = fplent_pending_json(j, sizeof j);
    CHECK(np == 2 && strstr(j, "\"name\":\"c.txt\"") && strstr(j, "\"name\":\"e.txt\"") && !strstr(j, "d.txt"),
          "8: the copies with changes are offered, the one put back isn't");
    CHECK(!exists(bad), "8: an invalid record is removed");
    CHECK(!exists(copy2), "8: the copy already put back is removed silently");
    char tok[40];
    const char *t = strstr(j, "\"name\":\"c.txt\"");
    const char *tk = t ? strstr(j, "\"token\":\"") : NULL;
    /* the token of c.txt: the object holding its name */
    while (tk && t) {
        const char *next = strstr(tk + 1, "\"token\":\"");
        if (!next || next > t) break;
        tk = next;
    }
    snprintf(tok, sizeof tok, "%.32s", tk ? tk + 9 : "");
    CHECK(fplent_recover(tok) == 0 && fplent_idle(30000) == 0 && is(p, "c2"), "8: recovered after the crash");
    np = fplent_pending_json(j, sizeof j);
    tk = strstr(j, "\"token\":\"");
    snprintf(tok, sizeof tok, "%.32s", tk ? tk + 9 : "");
    CHECK(np == 1 && fplent_discard(tok) == 0 && fplent_idle(30000) == 0, "8: the other one discarded");
    snprintf(q, sizeof q, "%s/.local/share/Trash/files/e.txt", home);
    CHECK(is(q, "e2") && is(pe, "e1"), "8: a discarded copy goes to the Trash, the original stays");
    CHECK(fplent_pending_json(j, sizeof j) == 0 && entries(rec) == 0, "8: nothing left");

    /* 9 */
    h = lend("/Projects/report.odt", copy, sizeof copy);
    int h2 = lend("/Projects/report.odt", copy2, sizeof copy2);
    CHECK(h >= 0 && h == h2 && !strcmp(copy, copy2), "9: a second Open with of the same file reuses the copy");
    fplent_started(h);
    scope(ID, 1);
    fplent_dispatch();
    CHECK(fplent_set_label("{app}") < 0 && fplent_set_label("{name}/{app}") < 0 && fplent_set_label("{name} {name} {app}") < 0 &&
          fplent_set_label("") < 0 && fplent_set_label("{name}\n{app}") < 0 && fplent_set_label(".{name} {app}") < 0, "9: bad name templates are refused");
    CHECK(fplent_set_label("{name} (de {app})") == 0, "9: a translated template");
    snprintf(p, sizeof p, "%s/Projects/report.odt", home);
    put(p, "changed again");
    app_save(copy, "v7", 1);
    settle();
    snprintf(q, sizeof q, "%s/Projects/report (de Example App).odt", home);
    CHECK(is(q, "v7"), "9: the kept version named with it");
    /* the app swaps its copy for a link to a sibling, or a second name of one: never read */
    snprintf(q, sizeof q, "%s/Projects/secret.txt", home);
    char swap[2100];
    snprintf(swap, sizeof swap, "%s.swap", copy);
    if (symlink(q, swap) || rename(swap, copy)) printf("could not swap the copy\n");
    events = 0;
    fplent_dispatch();
    CHECK(fplent_flush() == 0 && events == 1 && !strcmp(last_state, "failed"), "9: a link in place of the copy is never followed");
    snprintf(q, sizeof q, "%s/Projects/report (de Example App) 2.odt", home);
    CHECK(!exists(q) && is(p, "changed again"), "9: and nothing is written");
    snprintf(q, sizeof q, "%s/.var/app/%s/own.txt", home, ID); put(q, "own");
    if (link(q, swap) || rename(swap, copy)) printf("could not swap the copy\n");
    app_save(copy, "y", 1);                     /* told once per failing streak: a good save first */
    settle();
    if (link(q, swap) || rename(swap, copy)) printf("could not swap the copy\n");
    events = 0;
    fplent_dispatch();
    CHECK(fplent_flush() == 0 && events == 1 && !strcmp(last_state, "failed"), "9: nor a file with a second name");
    unlink(copy);
    scope(ID, 0);
    settle();
    CHECK(fplent_state(h) == FPLENT_S_FREE, "9: done");
    /* a launch whose app never started: its scope stays empty */
    snprintf(p, sizeof p, "%s/Projects/f.txt", home); put(p, "f");
    h = lend_as("org.example.Other", "Other", p, copy, sizeof copy);
    fplent_started(h);
    fplent_tick(now_ms() + 1000);
    CHECK(fplent_state(h) == FPLENT_S_ACTIVE, "9: waiting for the app's scope");
    fplent_tick(now_ms() + FPLENT_WAIT_MS + 2000);
    fplent_idle(30000);
    CHECK(fplent_state(h) == FPLENT_S_FREE && !exists(copy) && is(p, "f"), "9: never started: removed, the original kept");
    /* a launch that failed */
    h = lend_as("org.example.Other", "Other", p, copy, sizeof copy);
    fplent_abort(h);
    fplent_idle(30000);
    CHECK(fplent_state(h) == FPLENT_S_FREE && !exists(copy) && entries(rec) == 0, "9: a launch that failed leaves nothing");

    /* 10 */
    {
        snprintf(p, sizeof p, "%s/Projects/big.bin", home);
        int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        char *mb = malloc(1 << 20);
        for (int i = 0; i < (1 << 20); i++) mb[i] = (char)(i * 7);
        for (int i = 0; fd >= 0 && i < 8; i++) if (write(fd, mb, 1 << 20) < 0) {}
        if (fd >= 0) close(fd);
        int xa = !setxattr(p, "user.lordos.test", "tag", 3, 0);
        fplent_test_delay_ms = 100;             /* 8 MB: at least 0.8 s in the worker */
        ready_h = -9;
        double t0 = now_ms();
        h = fplent_prepare(ID, "Example App", p, ready, NULL);
        double took = now_ms() - t0;
        CHECK(h >= 0 && took < 100 && fplent_state(h) == FPLENT_S_COPYING && ready_h == -9,
              "10: the lend returns at once, the copy is the worker's");
        int turns = 0;
        double worst = 0;
        while (ready_h == -9 && now_ms() - t0 < 30000) {
            struct pollfd pf = { fplent_fd(), POLLIN, 0 };
            poll(&pf, 1, 10);
            double a0 = now_ms();
            fplent_dispatch();
            fplent_tick(now_ms());
            if (now_ms() - a0 > worst) worst = now_ms() - a0;
            turns++;
        }
        double all = now_ms() - t0;
        printf("10: lend of 8 MB: prepare %.1f ms, the copy %.0f ms, %d turns of the loop meanwhile, the longest %.1f ms\n", took, all, turns, worst);
        CHECK(ready_h == h && all >= 700 && turns >= 20 && worst < 50, "10: the loop kept turning while the worker copied");
        snprintf(copy, sizeof copy, "%s", ready_copy);
        fplent_started(h);
        scope(ID, 1);
        fplent_dispatch();
        /* the app's save of 8 MB */
        pid_t pid = fork();
        if (pid == 0) {
            char tmp[2100];
            snprintf(tmp, sizeof tmp, "%s.tmp", copy);
            int f = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0600);
            for (int i = 0; i < (1 << 20); i++) mb[i] = (char)(i * 13);
            for (int i = 0; f >= 0 && i < 8; i++) if (write(f, mb, 1 << 20) < 0) {}
            if (f >= 0) close(f);
            _exit(rename(tmp, copy) ? 1 : 0);
        }
        waitpid(pid, NULL, 0);
        fplent_dispatch();
        ino_t old = inode(p);
        t0 = now_ms();
        fplent_tick(now_ms() + FPLENT_SETTLE_MS + 500);
        took = now_ms() - t0;
        CHECK(took < 50 && inode(p) == old, "10: the put-back is queued, the tick returns at once");
        fplent_idle(30000);
        all = now_ms() - t0;
        printf("10: put-back of 8 MB: tick %.1f ms, done after %.0f ms\n", took, all);
        char got[16] = "";
        fd = open(p, O_RDONLY);
        if (fd >= 0) { if (read(fd, got, 3) < 0) {} close(fd); }
        CHECK(inode(p) != old && got[1] == (char)13 && got[2] == (char)26, "10: then put back");
        char v[16] = "";
        if (xa) CHECK(getxattr(p, "user.lordos.test", v, sizeof v) == 3 && !memcmp(v, "tag", 3), "10: the original's user.* attribute kept");
        else printf("skipped: user.* attributes on this filesystem\n");
        fplent_test_delay_ms = 0;
        scope(ID, 0);
        settle();
        CHECK(fplent_state(h) == FPLENT_S_FREE && !exists(copy), "10: done");
        free(mb);
    }

    fplent_reset();
    char cmd[1200];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", home);
    if (system(cmd)) {}
    printf("fplent-test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
