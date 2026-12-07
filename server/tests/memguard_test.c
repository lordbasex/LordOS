/* memguard_test.c — the memory pressure guard's rules (sec/memguard.h): which scopes it may touch, when it acts, the
 * victim it picks on a stand-in session folder (children of this test with real resident memory), that the kill
 * compares the whole cgroup path through a pidfd (another session's scope of the same name refused), the session it
 * takes memory from (the largest, each with its own cooldown), the notes lord-server reads back, and the switch file (as root).
 *   make -C server build/memguard-test */
#include "../src/sec/memguard.h"

#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)

static char root[128];

static pid_t hog(long mb, int *ready) {
    int p[2];
    if (pipe(p)) return -1;
    pid_t c = fork();
    if (c == 0) {
        close(p[0]);
        volatile char *m = malloc((size_t)mb << 20);         /* volatile: every page really touched */
        for (size_t i = 0; m && i < ((size_t)mb << 20); i += 4096) m[i] = 1;
        if (write(p[1], "r", 1) != 1) _exit(1);
        pause();
        _exit(0);
    }
    close(p[1]);
    *ready = p[0];
    return c;
}

static void put_procs(const char *scope, const pid_t *pids, int n) {
    char p[256];
    snprintf(p, sizeof p, "%s/%s", root, scope);
    mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/%s/cgroup.procs", root, scope);
    FILE *f = fopen(p, "w");
    for (int i = 0; f && i < n; i++) fprintf(f, "%d\n", (int)pids[i]);
    if (f) fclose(f);
}

int main(void) {
    /* the scopes it may touch: Linux and Flatpak apps and the Terminal, nothing of LordOS's own */
    CHECK(mg_scope_candidate("app-lordos-org.gnome.Epiphany.scope"), "a Linux app");
    CHECK(mg_scope_candidate("app-lordos-fp-org.mozilla.firefox.scope"), "a Flatpak app");
    CHECK(mg_scope_candidate("lordos-net-terminal.scope"), "the Terminal");
    const char *never[] = { "server", "app-lordos-lpk-notes.scope", "app-lordos-lordos-vm-1234.scope", "app-lordos-lordos-web-mail.scope",
        "app-lordos-media.scope", "lordos-vault.scope", "lordos-machines.slice", "app-lordos-.scope", "app-lordos-a/b.scope",
        "app-lordos-x.scop", "lordos-sentinela.scope", "lordos-xwayland.scope", "app-lordos-lordos-cloud.scope", NULL };
    for (int i = 0; never[i]; i++) CHECK(!mg_scope_candidate(never[i]), "never: %s", never[i]);
    char app[96];
    mg_scope_app("app-lordos-org.gnome.Epiphany.scope", app, sizeof app);
    CHECK(!strcmp(app, "org.gnome.Epiphany"), "app: %s", app);
    mg_scope_app("lordos-net-terminal.scope", app, sizeof app);
    CHECK(!strcmp(app, "terminal"), "terminal: %s", app);
    mg_scope_app("server", app, sizeof app);
    CHECK(!app[0], "server is no app: %s", app);

    /* when: little memory left and no kill in the last MG_COOLDOWN_S */
    long total = 6 * 1024 * 1024;
    CHECK(!mg_should_act(100, 0, 2 * 1024 * 1024, total), "2 GB available: no");
    CHECK(mg_should_act(100, 0, 300 * 1024, total), "300 MB available: yes");
    CHECK(!mg_should_act(100, 95, 300 * 1024, total), "5 s after a kill: no");
    CHECK(mg_should_act(100, 89, 300 * 1024, total), "11 s after: yes");
    CHECK(!mg_should_act(100, 0, 600 * 1024, 64L * 1024 * 1024), "64 GB, 600 MB available: over 512 MB, no");
    CHECK(mg_should_act(100, 0, 100 * 1024, 1024 * 1024), "1 GB, 100 MB available: yes");
    CHECK(!mg_should_act(100, 0, -1, total) && !mg_should_act(100, 0, 0, 0), "unknown: no");
    long a = -1, t = -1;
    CHECK(!mg_meminfo(&a, &t) && a > 0 && t >= a, "meminfo %ld %ld", a, t);

    /* the victim: the largest resident process of the candidate scopes, never of the others */
    snprintf(root, sizeof root, "/tmp/memguard-test-%d", (int)getpid());
    mkdir(root, 0755);
    int r1, r2, r3, r4;
    pid_t small = hog(40, &r1), big = hog(320, &r2), bigger_lpk = hog(400, &r3), mid = hog(280, &r4);
    char b;
    CHECK(read(r1, &b, 1) == 1 && read(r2, &b, 1) == 1 && read(r3, &b, 1) == 1 && read(r4, &b, 1) == 1, "children ready");
    pid_t a1[] = { small, big }, a2[] = { bigger_lpk }, a3[] = { mid };
    put_procs("app-lordos-org.example.Big.scope", a1, 2);
    put_procs("app-lordos-lpk-notes.scope", a2, 1);
    put_procs("lordos-net-terminal.scope", a3, 1);
    put_procs("server", a2, 1);
    int sfd = open(root, O_RDONLY | O_DIRECTORY);
    MgVictim v;
    const char *rel = "/system.slice/lordos.service/lordos-session-1000";
    CHECK(!mg_pick(sfd, rel, &v), "a victim");
    CHECK(!strcmp(v.cgpath, "0::/system.slice/lordos.service/lordos-session-1000/app-lordos-org.example.Big.scope"), "cgpath: %s", v.cgpath);
    CHECK(v.pid == big && !strcmp(v.scope, "app-lordos-org.example.Big.scope") && !strcmp(v.app, "org.example.Big") && v.rss_mb >= 300,
          "victim pid %d (want %d) scope %s app %s %ld MB", (int)v.pid, (int)big, v.scope, v.app, v.rss_mb);
    /* the test's children are not in that cgroup: the kill is refused (a pid that no longer is the one picked) */
    CHECK(mg_kill(&v) == -1 && kill(big, 0) == 0, "a process outside its scope must not be killed");
    /* only small ones: nothing */
    put_procs("app-lordos-org.example.Big.scope", &small, 1);
    put_procs("lordos-net-terminal.scope", &small, 1);
    CHECK(mg_pick(sfd, rel, &v) == -1, "under MG_MIN_RSS_MB: no victim (got %d, %ld MB)", (int)v.pid, v.rss_mb);
    close(sfd);
    pid_t all[] = { small, big, bigger_lpk, mid };
    for (int i = 0; i < 4; i++) { kill(all[i], SIGKILL); waitpid(all[i], NULL, 0); }

    /* the kill checks the whole cgroup path through a pidfd: a stand-in /proc gives the child's cgroup */
    {
        int rr;
        pid_t victim = hog(1, &rr);
        CHECK(read(rr, &b, 1) == 1, "victim ready");
        char fake[200], cgf[260];
        snprintf(fake, sizeof fake, "%s/proc", root);
        mkdir(fake, 0755);
        snprintf(cgf, sizeof cgf, "%s/%d", fake, (int)victim);
        mkdir(cgf, 0755);
        snprintf(cgf, sizeof cgf, "%s/%d/cgroup", fake, (int)victim);
        MgVictim k = { .pid = victim, .rss_mb = 300 };
        snprintf(k.scope, sizeof k.scope, "app-lordos-org.example.Big.scope");
        snprintf(k.cgpath, sizeof k.cgpath, "0::/system.slice/lordos.service/lordos-session-1000/app-lordos-org.example.Big.scope");
        /* the same scope name in another user's session: refused */
        FILE *cf = fopen(cgf, "w");
        if (cf) { fputs("0::/system.slice/lordos.service/lordos-session-1001/app-lordos-org.example.Big.scope\n", cf); fclose(cf); }
        CHECK(mg_kill_at(fake, &k) == -1 && kill(victim, 0) == 0, "another session's scope of the same name must not be killed");
        /* a path that only ends the same way: refused */
        cf = fopen(cgf, "w");
        if (cf) { fputs("0::/user.slice/x/lordos-session-1000/app-lordos-org.example.Big.scope\n", cf); fclose(cf); }
        CHECK(mg_kill_at(fake, &k) == -1 && kill(victim, 0) == 0, "a path that only ends the same must not be killed");
        /* a victim whose own record does not end in its scope: refused before anything */
        MgVictim bad = k;
        snprintf(bad.cgpath, sizeof bad.cgpath, "0::/system.slice/lordos.service/lordos-session-1000/server");
        CHECK(mg_kill_at(fake, &bad) == -1, "a cgpath outside the scope");
        /* exactly the picked path: killed */
        cf = fopen(cgf, "w");
        if (cf) { fprintf(cf, "%s\n", k.cgpath); fclose(cf); }
        CHECK(mg_kill_at(fake, &k) == 0, "the picked process in its own scope is killed");
        int st = 0;
        waitpid(victim, &st, 0);
        CHECK(WIFSIGNALED(st) && WTERMSIG(st) == SIGKILL, "it died of SIGKILL (%d)", st);
        /* gone now: the pidfd can't be opened, nothing is signalled */
        CHECK(mg_kill_at(fake, &k) == -1, "a pid that is gone");
    }

    /* which session gives the memory back: the one using the most, never a smaller one instead */
    {
        long long cur[3] = { 1500LL << 20, 3800LL << 20, 200LL << 20 };
        double last[3] = { 0, 0, 0 };
        CHECK(mg_pick_session(cur, last, 3, 100) == 1, "the largest session, whoever stalled");
        last[1] = 95;
        CHECK(mg_pick_session(cur, last, 3, 100) == -1, "the largest is cooling down: nothing, not the next one");
        last[1] = 80;
        CHECK(mg_pick_session(cur, last, 3, 100) == 1, "after its cooldown: it again");
        last[0] = 99;
        CHECK(mg_pick_session(cur, last, 3, 100) == 1, "another session's cooldown is its own");
        long long none[2] = { -1, 0 };
        double z[2] = { 0, 0 };
        CHECK(mg_pick_session(none, z, 2, 100) == -1 && mg_pick_session(cur, last, 0, 100) == -1, "nothing readable: none");
    }

    /* the notes, as lord-server reads them */
    MgVictim w = { .pid = 4242, .rss_mb = 3100 };
    snprintf(w.app, sizeof w.app, "org.gnome.Epiphany");
    snprintf(w.comm, sizeof w.comm, "WebKitWebProces");
    char dir[160];
    snprintf(dir, sizeof dir, "%s/notes", root);
    CHECK(!mg_record(dir, 1000, &w, 1800000000L), "record");
    char p[256], line[256] = "";
    snprintf(p, sizeof p, "%s/1000", dir);
    FILE *f = fopen(p, "r");
    if (f) { if (!fgets(line, sizeof line, f)) line[0] = 0; fclose(f); }
    long ep, mb;
    char comm[20];
    CHECK(!mg_parse_record(line, &ep, app, sizeof app, comm, sizeof comm, &mb) && ep == 1800000000L && !strcmp(app, "org.gnome.Epiphany") &&
          !strcmp(comm, "WebKitWebProces") && mb == 3100, "round trip: %s", line);
    CHECK(mg_parse_record("1 2 a\"b c 3", &ep, app, sizeof app, comm, sizeof comm, &mb) == -1, "a quote in the app id is refused");
    CHECK(mg_parse_record("garbage", &ep, app, sizeof app, comm, sizeof comm, &mb) == -1, "garbage refused");
    CHECK(!mg_parse_record("1 2 x c\"d 3", &ep, app, sizeof app, comm, sizeof comm, &mb) && !strchr(comm, '"'), "a quote in comm is replaced: %s", comm);

    /* the switch: only a root-owned "on" file, never writable by others, never a link */
    snprintf(p, sizeof p, "%s/conf", root);
    f = fopen(p, "w");
    if (f) { fputs("on\n", f); fclose(f); }
    chmod(p, 0644);
    CHECK(mg_conf_on(p) == (geteuid() == 0), "a file of %s", geteuid() == 0 ? "root" : "a user");
    chmod(p, 0666);
    CHECK(!mg_conf_on(p), "writable by others: off");
    char ln[256];
    snprintf(ln, sizeof ln, "%s/link", root);
    if (symlink(p, ln)) {}
    CHECK(!mg_conf_on(ln), "a link: off");
    CHECK(!mg_conf_on("/nonexistent/memory-guard"), "missing: off");

    snprintf(p, sizeof p, "rm -rf %s", root);
    if (system(p)) {}
    if (fails) { fprintf(stderr, "memguard-test: %d failure(s)\n", fails); return 1; }
    printf("memguard-test: ok\n");
    return 0;
}
