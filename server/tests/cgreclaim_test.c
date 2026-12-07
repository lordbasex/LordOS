/* cgreclaim_test.c — "reclaim <scope>" on lord-sessiond's cgroup socket (src/sec/cgroup.h; docs/WEBAPPS.md "Out of
 * sight: memory"; approved by the maintainer on 2026-12-06).
 *
 * Without root: the rules alone — which scope names may be reclaimed (a web app's, a Linux app's, a Flatpak's; never
 * the server leaf, the supervisor, the machines' slice, a machine's, a .lpk's, a helper's, a path, a bad web app id),
 * when swap is fast (an active zram device, or zswap on), how much (half, bounded), and how often (per scope and in
 * all).
 *
 * As root (sudo build/cgreclaim-test [uid]): lord-sessiond's own code (cgroup_place_serve) on a throwaway tree of the
 * real cgroupfs, /sys/fs/cgroup/lordos-reclaimtest-<pid> standing in for lordos.service, as tests/cgslice_test.c does;
 * never lordos.service or a session. A child in the stand-in web app's scope holds anonymous memory and a file's page
 * cache. Clients (children of this test moved into the stand-in session's server leaf and dropped to the user) send
 * requests, honest and hostile: refused without fast swap (CG_PROC_SWAPS and CG_ZSWAP_ENABLED point at stand-ins in
 * /run/lordos-reclaimtest, a folder of root's), then accepted, and the scope's memory.current falls; the same scope
 * again is too soon; every hostile name, a request with more after the name, a scope that doesn't exist (and isn't
 * made), another session's scope, a client outside the server leaf, root as the client, and an untrusted program are
 * refused; "enter" still places. Prints PASS lines; exit 1 on any FAIL. */
#include "../src/sec/cgroup.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)

static const char *WEB = "app-lordos-lordos-web-chat.scope", *APP = "app-lordos-featherpad.scope";

static void rules(void) {
    static const char *const yes[] = { "app-lordos-lordos-web-chat.scope", "app-lordos-lordos-web-w2-personal.scope",
        "app-lordos-featherpad.scope", "app-lordos-org.gnome.Epiphany.scope", "app-lordos-chromium.scope", "app-lordos-fp-org.signal.Signal.scope" };
    static const char *const no[] = { "server", "supervisor", "lordos-machines.slice", "lordos-machines.slice/app-lordos-x.scope",
        "app-lordos-lordos-vm-6f1c0d2e-1111-4222-8333-444455556666.scope", "app-lordos-lordos-vm-tor-6f1c0d2e-1111-4222-8333-444455556666.scope",
        "app-lordos-lpk-notes.scope", "app-lordos-lordos-webprobe.scope", "app-lordos-lordos-cloud.scope", "app-lordos-lordos-rclone.scope",
        "app-lordos-lordos-rdesk.scope", "app-lordos-lordos-net-terminal.scope", "lordos-doc.scope", "lordos-net-terminal.scope",
        "lordos-session-1000", "app-lordos-.scope", "app-lordos-lordos-web-.scope", "app-lordos-lordos-web--chat.scope",
        "app-lordos-lordos-web-Chat.scope", "app-lordos-lordos-web-ch_at.scope", "app-lordos-lordos-web-ch.at.scope",
        "app-lordos-lordos-web-aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa.scope", "app-lordos-fp-.scope", "app-lordos-x.slice",
        "../app-lordos-x.scope", "app-lordos-x..scope", "/sys/fs/cgroup/app-lordos-x.scope", "app-lordos-x.scope/..", "app-lordos-x y.scope", "",
        "user.slice", "init.scope", "app-lordos-lordos.scope", "app-lordos-media.scope", "app-lordos-studio.scope" };
    for (size_t i = 0; i < sizeof yes / sizeof *yes; i++) CHECK(cgroup_reclaim_scope_ok(yes[i]), "refused: %s", yes[i]);
    for (size_t i = 0; i < sizeof no / sizeof *no; i++) CHECK(!cgroup_reclaim_scope_ok(no[i]), "accepted: %s", no[i]);
    CHECK(!cgroup_reclaim_scope_ok(NULL), "NULL");

    const char *hdr = "Filename\t\t\t\tType\t\tSize\t\tUsed\t\tPriority\n";
    char b[512];
    CHECK(!cgroup_fast_swap(hdr, "N"), "no swap");
    snprintf(b, sizeof b, "%s/swapfile                               file\t\t4194300\t\t0\t\t-2\n", hdr);
    CHECK(!cgroup_fast_swap(b, "N\n"), "a swap file on disk isn't fast");
    CHECK(cgroup_fast_swap(b, "Y\n"), "zswap in front of it is");
    snprintf(b, sizeof b, "%s/dev/zram0                              partition\t8388604\t\t0\t\t100\n", hdr);
    CHECK(cgroup_fast_swap(b, NULL), "zram");
    snprintf(b, sizeof b, "%s/dev/zram0                              partition\t0\t\t0\t\t100\n", hdr);
    CHECK(!cgroup_fast_swap(b, NULL), "an empty zram");
    snprintf(b, sizeof b, "%s/dev/zramx                              partition\t8388604\t\t0\t\t100\n/dev/sda2 partition 100 0 -2\n", hdr);
    CHECK(!cgroup_fast_swap(b, NULL), "not a zram device");
    CHECK(!cgroup_fast_swap(NULL, NULL) && !cgroup_fast_swap("", ""), "nothing");
    /* LordOS's default since 0.8.10.1: zram (systemd-zram-generator, priority 100) ahead of the installer's swap file */
    const char *deflt = "Filename\t\t\t\tType\t\tSize\t\tUsed\t\tPriority\n"
                        "/swapfile                               file\t\t2097148\t\t1024\t\t-2\n"
                        "/dev/zram0                              partition\t2002940\t\t0\t\t100\n";
    CHECK(cgroup_fast_swap(deflt, "N\n"), "zram ahead of the swap file");
    CHECK(cgroup_zram_room(deflt) == 2002940LL << 10, "its room: %lld", cgroup_zram_room(deflt));
    CHECK(cgroup_reclaim_fit(300LL << 20, deflt, "N\n") == 300LL << 20, "what fits, as it is");
    CHECK(cgroup_reclaim_fit(CG_RECLAIM_MAX, deflt, "N\n") == ((2002940LL << 10) - CG_ZRAM_KEEP), "bounded by the room");
    snprintf(b, sizeof b, "%s/swapfile file 2097148 0 -2\n/dev/zram0 partition 2002940 1980000 100\n", hdr);
    CHECK(!cgroup_fast_swap(b, "N"), "a full zram");
    CHECK(cgroup_reclaim_fit(300LL << 20, b, "N") == 0, "nothing fits a full zram");
    CHECK(cgroup_reclaim_fit(300LL << 20, b, "Y") == 300LL << 20, "zswap: as it is");
    snprintf(b, sizeof b, "%s/swapfile file 2097148 0 -2\n/dev/zram0 partition 2002940 0 -3\n", hdr);
    CHECK(!cgroup_fast_swap(b, "N"), "zram behind the swap file");
    snprintf(b, sizeof b, "%s/dev/zram0 partition 2002940 0 5\n/dev/sda3 partition 8388604 0 5\n", hdr);
    CHECK(!cgroup_fast_swap(b, "N"), "zram at the disk's priority");
    snprintf(b, sizeof b, "%s/dev/zram0 partition 1048576 0 100\n/dev/zram1 partition 1048576 0 100\n/swapfile file 9 0 -2\n", hdr);
    CHECK(cgroup_zram_room(b) == 2048LL << 20, "two zram devices: %lld", cgroup_zram_room(b));
    snprintf(b, sizeof b, "%s/dev/zram0 partition 1048576 2000000 100\n", hdr);
    CHECK(cgroup_zram_room(b) == 0, "used over size: ignored");
    CHECK(cgroup_reclaim_fit(0, deflt, "N") == 0 && cgroup_reclaim_fit(CG_RECLAIM_MIN - 4096, deflt, "N") == 0, "under the minimum");

    CHECK(cgroup_reclaim_amount(0) == 0 && cgroup_reclaim_amount(-5) == 0, "nothing in it");
    CHECK(cgroup_reclaim_amount(CG_RECLAIM_MIN * 2 - 8192) == 0, "under the minimum");
    CHECK(cgroup_reclaim_amount(600LL << 20) == 300LL << 20, "half");
    CHECK(cgroup_reclaim_amount(16LL << 30) == CG_RECLAIM_MAX, "at most the maximum");
    CHECK((cgroup_reclaim_amount((600LL << 20) + 4097) & 4095) == 0, "whole pages");

    static CgReclaimLimit l;
    CHECK(cgroup_reclaim_allow(&l, 1000, WEB, 1000), "the first");
    CHECK(!cgroup_reclaim_allow(&l, 1000, APP, 1000 + CG_RECLAIM_GAP_S - 1), "another scope too soon after any");
    CHECK(cgroup_reclaim_allow(&l, 1000, APP, 1000 + CG_RECLAIM_GAP_S), "another scope after the gap");
    CHECK(!cgroup_reclaim_allow(&l, 1000, WEB, 1000 + CG_RECLAIM_SCOPE_GAP_S - 1), "the same scope too soon");
    CHECK(cgroup_reclaim_allow(&l, 1001, WEB, 1000 + 2 * CG_RECLAIM_GAP_S), "the same name in another session is another scope");
    CHECK(cgroup_reclaim_allow(&l, 1000, WEB, 1000 + CG_RECLAIM_SCOPE_GAP_S + 100), "the same scope after its gap");
    char nm[64];
    for (int i = 0; i < 3 * CG_RECLAIM_SLOTS; i++) {
        snprintf(nm, sizeof nm, "app-lordos-a%d.scope", i);
        CHECK(cgroup_reclaim_allow(&l, 1000, nm, 1e6 + i * CG_RECLAIM_GAP_S), "slot %d", i);
    }
    CHECK(!cgroup_reclaim_allow(NULL, 1000, WEB, 0) && !cgroup_reclaim_allow(&l, 1000, NULL, 1e9), "no limiter, no name");
}

/* ---------------- as root ---------------- */

static char root[96], home_cg[PATH_MAX], sockdir[] = "/run/lordos-reclaimtest", sockpath[100];

static int put(const char *path, const char *v) {
    int fd = open(path, O_WRONLY | O_CLOEXEC | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return -1;
    ssize_t n = write(fd, v, strlen(v));
    close(fd);
    return n == (ssize_t)strlen(v) ? 0 : -1;
}
static long long num(const char *path) {
    char b[64];
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    ssize_t n = fd >= 0 ? read(fd, b, sizeof b - 1) : -1;
    if (fd >= 0) close(fd);
    b[n > 0 ? n : 0] = 0;
    return n > 0 ? atoll(b) : -1;
}
static int move_to(const char *dir, pid_t pid) {
    char p[PATH_MAX + 16], v[32];
    snprintf(p, sizeof p, "%s/cgroup.procs", dir);
    snprintf(v, sizeof v, "%d", (int)pid);
    int fd = open(p, O_WRONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    ssize_t n = write(fd, v, strlen(v));
    close(fd);
    return n == (ssize_t)strlen(v) ? 0 : -1;
}
static void rm_tree(const char *dir) {
    char cmd[PATH_MAX + 64];
    snprintf(cmd, sizeof cmd, "find '%s' -depth -type d -exec rmdir {} + 2>/dev/null", dir);
    if (system(cmd)) { /* checked by the caller */ }
}
static int root_dir(const char *d) {
    if (mkdir(d, 0711) && errno != EEXIST) return -1;
    int fd = open(d, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    struct stat s;
    int ok = fd >= 0 && !fstat(fd, &s) && S_ISDIR(s.st_mode) && s.st_uid == 0 && !(s.st_mode & 022) && !fchmod(fd, 0711);
    if (fd >= 0) close(fd);
    return ok ? 0 : -1;
}

/* a client: into `leaf` (or stays where it is when NULL), drops to uid (unless 0), one request; the reply in out */
static void ask(const char *leaf, unsigned uid, const char *req, char *out, size_t on) {
    int pfd[2];
    out[0] = 0;
    if (pipe(pfd)) return;
    pid_t c = fork();
    if (c == 0) {
        close(pfd[0]);
        if (leaf && move_to(leaf, getpid())) _exit(100);
        if (uid && (setgid(uid) || setuid(uid))) _exit(101);
        int fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
        struct sockaddr_un a = { .sun_family = AF_UNIX };
        snprintf(a.sun_path, sizeof a.sun_path, "%s", sockpath);
        if (fd < 0 || connect(fd, (struct sockaddr *)&a, sizeof a)) _exit(102);
        if (send(fd, req, strlen(req), 0) != (ssize_t)strlen(req)) _exit(103);
        char rep[96];
        struct timeval tv = { 5, 0 };
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
        ssize_t r = recv(fd, rep, sizeof rep - 1, 0);
        rep[r > 0 ? r : 0] = 0;
        if (write(pfd[1], rep, strlen(rep) + 1) < 0) _exit(104);
        _exit(0);
    }
    close(pfd[1]);
    ssize_t n = read(pfd[0], out, on - 1);
    out[n > 0 ? n : 0] = 0;
    close(pfd[0]);
    waitpid(c, NULL, 0);
}

static volatile sig_atomic_t stop;
static void on_term(int s) { (void)s; stop = 1; }

/* lord-sessiond's placement process: serial, like remote/cgsup.c's, until SIGTERM */
static pid_t serve(int lis, const char *bindir) {
    pid_t p = fork();
    if (p) return p;
    signal(SIGTERM, on_term);
    while (!stop) {
        struct pollfd pf = { lis, POLLIN, 0 };
        if (poll(&pf, 1, 200) != 1) continue;
        int cfd = accept(lis, NULL, NULL);
        if (cfd < 0) continue;
        cgroup_place_serve(cfd, bindir, 1);
        close(cfd);
    }
    _exit(0);
}

static int as_root(unsigned uid) {
    {
        char l[PATH_MAX - 32] = "";
        FILE *f = fopen("/proc/self/cgroup", "re");
        if (f && fgets(l, sizeof l, f) && !strncmp(l, "0::", 3)) { l[strcspn(l, "\n")] = 0; snprintf(home_cg, sizeof home_cg, "/sys/fs/cgroup%s", l + 3); }
        if (f) fclose(f);
    }
    snprintf(root, sizeof root, "/sys/fs/cgroup/lordos-reclaimtest-%d", (int)getpid());
    char sup[128], sess[160], sess2[160], server[200], web[300], app[300], lpk[300], other[300], p[700], scratch[64] = "";
    snprintf(sup, sizeof sup, "%s/supervisor", root);
    snprintf(sess, sizeof sess, "%s/lordos-session-%u", root, uid);
    snprintf(sess2, sizeof sess2, "%s/lordos-session-%u", root, uid + 1);
    snprintf(server, sizeof server, "%s/server", sess);
    snprintf(web, sizeof web, "%s/%s", sess, WEB);
    snprintf(app, sizeof app, "%s/%s", sess, APP);
    snprintf(lpk, sizeof lpk, "%s/app-lordos-lpk-notes.scope", sess);
    snprintf(other, sizeof other, "%s/app-lordos-otherone.scope", sess2);
    if (root_dir(sockdir)) { fprintf(stderr, "cgreclaim-test: %s isn't a folder of root's alone\n", sockdir); return 1; }
    snprintf(sockpath, sizeof sockpath, "%s/cg-%d.sock", sockdir, (int)getpid());
    if (mkdir(root, 0755) || mkdir(sup, 0755) || move_to(sup, getpid())) { perror("the stand-in service"); rmdir(sup); rmdir(root); return 1; }
    snprintf(p, sizeof p, "%s/cgroup.subtree_control", root);
    put(p, "+memory +cpu +pids");
    mkdir(sess, 0755);
    mkdir(sess2, 0755);
    snprintf(p, sizeof p, "%s/cgroup.subtree_control", sess);
    put(p, "+memory +cpu +pids");
    snprintf(p, sizeof p, "%s/cgroup.subtree_control", sess2);
    put(p, "+memory");
    mkdir(server, 0755);
    mkdir(web, 0755);
    mkdir(app, 0755);
    mkdir(lpk, 0755);
    mkdir(other, 0755);
    pid_t victim = -1, srv = -1, srv2 = -1;
    int lis = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    snprintf(a.sun_path, sizeof a.sun_path, "%s", sockpath);
    unlink(sockpath);
    if (lis < 0 || bind(lis, (struct sockaddr *)&a, sizeof a) || chmod(sockpath, 0666) || listen(lis, 8)) { perror("socket"); goto out; }
    snprintf(scratch, sizeof scratch, "/var/tmp/lordos-reclaimtest.XXXXXX");
    if (!mkdtemp(scratch)) { perror("scratch"); scratch[0] = 0; goto out; }
    /* the victim: 256 MB of its own memory and a 256 MB file read through the page cache, then it waits */
    {
        int go[2];
        if (pipe(go)) goto out;
        victim = fork();
        if (victim == 0) {
            close(go[0]);
            if (move_to(web, getpid())) _exit(1);
            size_t n = 256u << 20;
            char *m = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
            if (m == MAP_FAILED) _exit(2);
            for (size_t i = 0; i < n; i += 4096) m[i] = (char)(i >> 12);
            char f[160], buf[1 << 16];
            snprintf(f, sizeof f, "%s/cache.bin", scratch);
            int fd = open(f, O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
            memset(buf, 7, sizeof buf);
            for (int i = 0; fd >= 0 && i < 4096; i++) if (write(fd, buf, sizeof buf) < 0) break;
            if (fd >= 0) { fsync(fd); lseek(fd, 0, SEEK_SET); while (read(fd, buf, sizeof buf) > 0) {} close(fd); }
            if (write(go[1], "r", 1) != 1) _exit(3);
            pause();
            _exit(0);
        }
        close(go[1]);
        char r = 0;
        if (read(go[0], &r, 1) != 1) { close(go[0]); fprintf(stderr, "the victim didn't start\n"); goto out; }
        close(go[0]);
    }
    char wcur[400];
    snprintf(wcur, sizeof wcur, "%s/memory.current", web);
    long long before = num(wcur);
    printf("cgreclaim-test: the web app's scope holds %lld MB\n", before >> 20);
    CHECK(before > (400LL << 20), "the victim's memory isn't counted: %lld", before);
    /* the client's executable is this test: its folder stands in for /usr/lib/lordos/bin */
    char bindir[PATH_MAX];
    ssize_t bl = readlink("/proc/self/exe", bindir, sizeof bindir - 1);
    bindir[bl > 0 ? bl : 0] = 0;
    char *slash = strrchr(bindir, '/');
    if (slash) *slash = 0;
    put("/run/lordos-reclaimtest/zswap", "N\n");
    put("/run/lordos-reclaimtest/swaps", "Filename\tType\tSize\tUsed\tPriority\n/swapfile file 4194300 0 -2\n");
    srv = serve(lis, bindir);
    char rep[128], req[512];
    snprintf(req, sizeof req, "reclaim %s", WEB);
    ask(server, uid, req, rep, sizeof rep);
    CHECK(!strcmp(rep, "err no fast swap"), "without fast swap: %s", rep);
    put("/run/lordos-reclaimtest/swaps", "Filename\tType\tSize\tUsed\tPriority\n/swapfile file 4194300 0 -2\n/dev/zram0 partition 2002940 1990000 100\n");
    ask(server, uid, req, rep, sizeof rep);
    CHECK(!strcmp(rep, "err no fast swap"), "a full zram in front of the swap file: %s", rep);
    put("/run/lordos-reclaimtest/swaps", "Filename\tType\tSize\tUsed\tPriority\n/dev/zram0 partition 8388604 0 100\n");

    /* hostile requests, each refused before anything is touched */
    static const char *const bad[] = { "reclaim server", "reclaim supervisor", "reclaim lordos-machines.slice",
        "reclaim app-lordos-lordos-vm-6f1c0d2e-1111-4222-8333-444455556666.scope", "reclaim app-lordos-lpk-notes.scope",
        "reclaim app-lordos-lordos-webprobe.scope", "reclaim app-lordos-lordos-cloud.scope", "reclaim ../lordos-session-0/app-lordos-x.scope",
        "reclaim /sys/fs/cgroup/app-lordos-x.scope", "reclaim app-lordos-lordos-web-chat.scope extra", "reclaim app-lordos-lordos-web-chat.scope 999999",
        "reclaim", "reclaim ", "reclaimapp-lordos-lordos-web-chat.scope", "RECLAIM app-lordos-lordos-web-chat.scope",
        "reclaim app-lordos-lordos-web-Chat.scope", "reclaim app-lordos-lordos-web-chat.scope\n",
        "reclaim aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa.scope" };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        ask(server, uid, bad[i], rep, sizeof rep);
        CHECK(!strncmp(rep, "err request", 11), "%s: %s", bad[i], rep);
    }
    snprintf(p, sizeof p, "%s/app-lordos-nothere.scope", sess);
    ask(server, uid, "reclaim app-lordos-nothere.scope", rep, sizeof rep);
    CHECK(!strcmp(rep, "err no such scope") && access(p, F_OK), "a scope that doesn't exist: %s (and made: %s)", rep, access(p, F_OK) ? "no" : "yes");
    ask(server, uid, "reclaim app-lordos-otherone.scope", rep, sizeof rep);
    CHECK(!strcmp(rep, "err no such scope"), "another session's scope: %s", rep);
    ask(app, uid, req, rep, sizeof rep);
    CHECK(!strcmp(rep, "err not in the session leaf"), "a client in an app scope: %s", rep);
    ask(server, 0, req, rep, sizeof rep);
    CHECK(!strcmp(rep, "err uid"), "root as the client: %s", rep);
    {
        /* an untrusted program: a placement process that trusts another folder */
        kill(srv, SIGTERM);
        waitpid(srv, NULL, 0);
        srv2 = serve(lis, "/nonexistent/bin");
        ask(server, uid, req, rep, sizeof rep);
        CHECK(!strcmp(rep, "err untrusted executable"), "an untrusted program: %s", rep);
        kill(srv2, SIGTERM);
        waitpid(srv2, NULL, 0);
        srv2 = -1;
        srv = serve(lis, bindir);
    }
    CHECK(num(wcur) > before - (64LL << 20), "memory reclaimed by a refused request: %lld → %lld", before, num(wcur));

    /* the honest one */
    ask(server, uid, req, rep, sizeof rep);
    long long asked = !strncmp(rep, "ok ", 3) ? atoll(rep + 3) : -1;
    CHECK(asked > (128LL << 20) && asked <= before / 2, "accepted with half of it: %s", rep);
    long long after = before;
    for (int i = 0; i < 100 && after > before - (128LL << 20); i++) { usleep(100000); after = num(wcur); }
    printf("cgreclaim-test: asked %lld MB back; the scope went from %lld to %lld MB\n", asked >> 20, before >> 20, after >> 20);
    CHECK(after <= before - (128LL << 20), "memory.current didn't fall: %lld → %lld", before, after);
    ask(server, uid, req, rep, sizeof rep);
    CHECK(!strcmp(rep, "err too soon") || !strcmp(rep, "err busy"), "the same scope at once again: %s", rep);
    snprintf(req, sizeof req, "reclaim %s", APP);
    ask(server, uid, req, rep, sizeof rep);
    CHECK(!strcmp(rep, "ok 0"), "an empty scope: %s", rep);
    snprintf(req, sizeof req, "enter %s 0 0 0", APP);
    ask(server, uid, req, rep, sizeof rep);
    CHECK(!strcmp(rep, "ok"), "enter still places: %s", rep);
out:
    if (srv > 0) { kill(srv, SIGTERM); waitpid(srv, NULL, 0); }
    if (srv2 > 0) { kill(srv2, SIGTERM); waitpid(srv2, NULL, 0); }
    if (victim > 0) { kill(victim, SIGKILL); waitpid(victim, NULL, 0); }
    if (lis >= 0) close(lis);
    unlink(sockpath);
    unlink("/run/lordos-reclaimtest/swaps");
    unlink("/run/lordos-reclaimtest/zswap");
    rmdir(sockdir);
    if (scratch[0]) {
        snprintf(p, sizeof p, "%s/cache.bin", scratch);
        unlink(p);
        rmdir(scratch);
    }
    move_to(home_cg, getpid());
    usleep(200000);
    rm_tree(root);
    CHECK(access(root, F_OK) && errno == ENOENT, "the test's tree is left behind");
    return 0;
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    rules();
    printf("cgreclaim-test: the rules: %d/%d passed\n", checks - fails, checks);
    if (geteuid() != 0) { printf("cgreclaim-test: the requests: skipped: needs root (sudo build/cgreclaim-test)\n"); return fails ? 1 : 0; }
    unsigned uid = argc > 1 ? (unsigned)atoi(argv[1]) : getenv("SUDO_UID") ? (unsigned)atoi(getenv("SUDO_UID")) : 1000;
    if (uid < 1000 || uid >= 59999) { fprintf(stderr, "cgreclaim-test: uid %u isn't a person's\n", uid); return 2; }
    if (as_root(uid)) return 1;
    printf("cgreclaim-test: %d/%d passed\n", checks - fails, checks);
    return fails ? 1 : 0;
}
