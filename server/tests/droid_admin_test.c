/* droid_admin_test.c — Android's closed admin actions (src/droid/droid_admin.c; LordOS-bridge docs/ANDROID.md §6, hooks
 * X1, X2, X3, X5 and the lifecycle's freeze) with every program faked and every folder under build/droida: the
 * argument words, who may ask, the binder nodes, the signed image list (a test key stands in for the release key), the
 * staging folder's links and FIFOs, the copy's hash and size, start/stop/freeze against a fake cgroup and the removal
 * that never follows a link. Every refusal is checked to run no program and write nothing. Run from server/. */
#include "../src/droid/droid_admin.h"
#include "../src/pkg/crypto.h"
#include "../src/pkg/http.h"

#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static int bad;
#define CHECK(c, ...) do { if (!(c)) { bad++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define D "build/droida"
uint8_t droida_test_key[32];                /* filled from the seed in main (the code under test sees it const) */
static const uint8_t seed[32] = { 7, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31 };

/* ---- the admin helper's side, faked ---- */
static char said[512];                      /* the last OK/ERR line */
static char ran[4096];                      /* every program "run", one argv a line */
static int fail_prog;                       /* 1: the next programs exit 1 */
static int modprobe_makes_nodes = 1;

void admin_say(const char *kind, const char *fmt, ...) {
    if (!strcmp(kind, "PROGRESS") || !strcmp(kind, "LOG")) return;
    char line[400];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    snprintf(said, sizeof said, "%s %s", kind, line);
}

static void put(const char *path, const void *data, size_t n, mode_t mode) {
    unlink(path);
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, mode);
    if (fd < 0 || (n && write(fd, data, n) != (ssize_t)n)) { printf("cannot write %s: %s\n", path, strerror(errno)); exit(1); }
    close(fd);
    chmod(path, mode);
}
static void sh(const char *cmd) { if (system(cmd)) printf("(%s failed)\n", cmd); }

int admin_run(const char *const argv[]) {
    size_t o = strlen(ran);
    for (int i = 0; argv[i]; i++) o += (size_t)snprintf(ran + o, sizeof ran - o, "%s%s", i ? " " : "", argv[i]);
    snprintf(ran + o, sizeof ran - o, "\n");
    if (fail_prog) return 1;
    const char *p = argv[0];
    if (!strcmp(p, DROIDA_MODPROBE) && modprobe_makes_nodes && !strcmp(argv[1], "binder_linux")) {
        put(D "/dev/binder", "", 0, 0600); put(D "/dev/hwbinder", "", 0, 0600); put(D "/dev/vndbinder", "", 0, 0600);
    }
    if (!strcmp(p, DROIDA_PROG) && !strcmp(argv[1], "start")) mkdir(D "/cgroup/lordos-android-1000.service", 0755);
    if (!strcmp(p, DROIDA_PROG) && !strcmp(argv[1], "stop")) sh("rm -rf " D "/cgroup/lordos-android-1000.service");
    if (!strcmp(p, DROIDA_SYSTEMCTL) && (!strcmp(argv[1], "freeze") || !strcmp(argv[1], "thaw")))
        put(D "/cgroup/lordos-android-1000.service/cgroup.freeze", !strcmp(argv[1], "freeze") ? "1\n" : "0\n", 2, 0644);
    return 0;
}

/* fetch_batch faked: the URL's last name from build/droida/fixture (missing: 404), checked against max like the real one */
static int fetches;
uint64_t droida_test_avail = 1ULL << 40;                    /* plenty, unless a case says otherwise */

int fetch_batch(FetchItem *items, int n, FetchProgress cb, void *ud) {
    int okc = 0;
    for (int i = 0; i < n; i++) {
        FetchItem *it = &items[i];
        fetches++;
        CHECK(!strncmp(it->url, DROIDA_IMAGE_BASE, strlen(DROIDA_IMAGE_BASE)), "only the fixed host: %s", it->url);
        const char *name = strrchr(it->url, '/') + 1;
        char src[300], buf[4096];
        snprintf(src, sizeof src, D "/fixture/%s", name);
        int in = open(src, O_RDONLY);
        it->status = 0; it->size = 0; it->err[0] = 0;
        if (in < 0) { it->status = 404; continue; }
        int out = open(it->dest, O_WRONLY | O_CREAT | O_TRUNC, 0600);
        Sha256 h;
        sha256_init(&h);
        ssize_t k;
        while ((k = read(in, buf, sizeof buf)) > 0) { if (out >= 0 && write(out, buf, (size_t)k) != k) break; sha256_update(&h, buf, (size_t)k); it->size += (uint64_t)k; }
        close(in);
        if (out >= 0) close(out);
        sha256_final(&h, it->sha256);
        if (it->size > it->max) { unlink(it->dest); snprintf(it->err, sizeof it->err, "big"); continue; }
        if (cb) cb(it->size, it->size, ud);
        it->status = 200;
        okc++;
    }
    return okc;
}

static void clear(void) { said[0] = 0; ran[0] = 0; fail_prog = 0; }
static int said_is(const char *s) { return !strncmp(said, s, strlen(s)); }

/* ---- the signed list ---- */
static void b64(const uint8_t *in, size_t n, char *out) {
    static const char t[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t o = 0;
    for (size_t i = 0; i < n; i += 3) {
        uint32_t v = (uint32_t)in[i] << 16 | (i + 1 < n ? (uint32_t)in[i + 1] << 8 : 0) | (i + 2 < n ? in[i + 2] : 0);
        out[o++] = t[v >> 18 & 63]; out[o++] = t[v >> 12 & 63];
        out[o++] = i + 1 < n ? t[v >> 6 & 63] : '='; out[o++] = i + 2 < n ? t[v & 63] : '=';
    }
    out[o] = 0;
}
static char home[512], stage[600];
static void hexof(const void *data, size_t n, char out[65]) {
    uint8_t h[32];
    sha256(data, n, h);
    for (int i = 0; i < 32; i++) sprintf(out + 2 * i, "%02x", h[i]);
}
/* the staging folder with the two images and a list signed by sk (NULL: the test's release key) */
static const char SYS[] = "system image bytes, a stand-in for ext4", VEN[] = "vendor image bytes";
static void stage_all(const uint8_t *sk_seed, int tamper_after_sign) {
    char p[700], hs[65], hv[65], list[400], sig[100];
    sh("rm -rf " D "/home");
    snprintf(p, sizeof p, "mkdir -p %s", stage);
    sh(p);
    hexof(SYS, sizeof SYS - 1, hs);
    hexof(VEN, sizeof VEN - 1, hv);
    snprintf(list, sizeof list, "%s  lordos-android-system.img\n%s  lordos-android-vendor.img\n", hs, hv);
    uint8_t pub[32], s[64];
    ed25519_public(sk_seed ? sk_seed : seed, pub);
    ed25519_sign(sk_seed ? sk_seed : seed, (const uint8_t *)list, strlen(list), s);
    b64(s, 64, sig);
    strcat(sig, "\n");
    if (tamper_after_sign) list[0] = list[0] == 'a' ? 'b' : 'a';
    snprintf(p, sizeof p, "%s/SHA256SUMS", stage); put(p, list, strlen(list), 0644);
    snprintf(p, sizeof p, "%s/SHA256SUMS.sig", stage); put(p, sig, strlen(sig), 0644);
    snprintf(p, sizeof p, "%s/lordos-android-system.img", stage); put(p, SYS, sizeof SYS - 1, 0644);
    snprintf(p, sizeof p, "%s/lordos-android-vendor.img", stage); put(p, VEN, sizeof VEN - 1, 0644);
}
static int target_is(const char *name, const char *want) {
    char p[300], buf[200] = "";
    snprintf(p, sizeof p, D "/var/android/images/%s", name);
    int fd = open(p, O_RDONLY);
    if (fd < 0) return 0;
    ssize_t n = read(fd, buf, sizeof buf - 1);
    struct stat st;
    fstat(fd, &st);
    close(fd);
    return n == (ssize_t)strlen(want) && !memcmp(buf, want, (size_t)n) && (st.st_mode & 0777) == 0644;
}
static int exists(const char *p) { struct stat st; return lstat(p, &st) == 0; }

static void reset(void) {
    sh("rm -rf " D);
    sh("mkdir -p " D "/bin " D "/var " D "/cgroup " D "/dev " D "/outside");
    put(DROIDA_PROG, "#!/bin/sh\n", 10, 0755);
    clear();
}

int main(void) {
    umask(022);                                 /* the fakes stand for root's folders: never group-writable, whatever the shell's umask */
    ed25519_public(seed, droida_test_key);
    char cwd[400];
    if (!getcwd(cwd, sizeof cwd)) return 1;
    snprintf(home, sizeof home, "%s/" D "/home", cwd);
    snprintf(stage, sizeof stage, "%s/.cache/lordos/android/images", home);
    AdminReq me = { .id = 1, .user = "tester", .home = home, .uid = 1000, .gid = getgid(), .admin = 1 };
    AdminReq plain = me;
    plain.admin = 0;
    AdminReq nobody = me;
    nobody.uid = 999;

    /* ---- the words ---- */
    char r[16];
    CHECK(droida_uid_ok(1000) && droida_uid_ok(2023) && !droida_uid_ok(999) && !droida_uid_ok(2024) && !droida_uid_ok(0), "uid range");
    CHECK(droida_slot("system", 6) == 0 && droida_slot("vendor", 6) == 1, "slots");
    static const char *const no_slot[] = { "", "System", "system ", "system-gapps", "translator-general", "../system", "/var/x", "system\n", NULL };
    for (int i = 0; no_slot[i]; i++) CHECK(droida_slot(no_slot[i], strlen(no_slot[i])) < 0, "slot %s refused", no_slot[i]);
    CHECK(droida_slot("systemX", 6) == 0, "the length given is the argument's");
    int mic = 0;
    CHECK(droida_start_arg("", 0, r, &mic) == 0 && !r[0] && !mic, "no gpu");
    CHECK(droida_start_arg("gpu=renderD128", 14, r, &mic) == 0 && !strcmp(r, "renderD128") && !mic, "gpu 128");
    CHECK(droida_start_arg("gpu=renderD255", 14, r, &mic) == 0 && !strcmp(r, "renderD255"), "gpu 255");
    CHECK(droida_start_arg("mic=on", 6, r, &mic) == 0 && !r[0] && mic, "mic");
    CHECK(droida_start_arg("gpu=renderD129 mic=on", 21, r, &mic) == 0 && !strcmp(r, "renderD129") && mic, "gpu and mic");
    CHECK(droida_start_arg("mic=on gpu=renderD129", 21, r, &mic) == 0 && !strcmp(r, "renderD129") && mic, "either order");
    static const char *const no_start[] = { "gpu=renderD127", "gpu=renderD256", "gpu=renderD0128", "gpu=card0", "gpu=renderD12x",
        "gpu=/dev/dri/renderD128", "gpu=renderD128 ", " gpu=renderD128", "gpu=renderD128 --mic", "1000", "--uid 0", "uid=0",
        "mic=1", "gpu=", "--display /tmp/x", "mic=on mic=on", "gpu=renderD128 gpu=renderD129", "mic=on  gpu=renderD128",
        "mic=on ", " mic=on", "mic=off", "mic=on --display /x", "mic=on 1000", NULL };
    for (int i = 0; no_start[i]; i++) CHECK(droida_start_arg(no_start[i], strlen(no_start[i]), r, &mic) < 0, "start arg '%s' refused", no_start[i]);
    CHECK(droida_start_arg("gpu=renderD128\0x", 16, r, &mic) < 0, "a NUL inside refused");
    CHECK(droida_onoff("on", 2) == 1 && droida_onoff("off", 3) == 0 && droida_onoff("On", 2) < 0 && droida_onoff("", 0) < 0, "on/off");
    CHECK(droida_remove_arg("data", 4) == 0 && droida_remove_arg("all", 3) == 1 && droida_remove_arg("all ", 4) < 0 &&
          droida_remove_arg("/var/lib", 8) < 0, "remove words");
    char unit[64];
    CHECK(droida_unit(1000, unit, sizeof unit) == 0 && !strcmp(unit, "lordos-android-1000.service") && droida_unit(5, unit, sizeof unit) < 0, "unit");

    /* ---- whether ~/Android is shared: the state file's shared= line, exact values only ---- */
    char sh_[16];
    const char *st1 = "pid=5\nlauncher_s=3.10\nshared=on\nrender=renderD128\n";
    CHECK(!strcmp(droida_shared_parse(st1, strlen(st1), sh_, sizeof sh_), "on"), "shared on");
    static const char *const good[] = { "on readonly", "off limit", "off refused", "off mapfail", NULL };
    for (int i = 0; good[i]; i++) {
        char b[64];
        snprintf(b, sizeof b, "pid=1\nshared=%s\n", good[i]);
        CHECK(!strcmp(droida_shared_parse(b, strlen(b), sh_, sizeof sh_), good[i]), "shared %s", good[i]);
    }
    static const char *const bad_[] = { "pid=1\n", "shared=\n", "shared=yes\n", "shared=off\n", "shared=on \n", "shared=off  limit\n",
        "shared=off limit2\n", "shared=on readonly2\n", "shared=on  readonly\n", "xshared=on\n", "shared=off <b>\n", NULL };
    for (int i = 0; bad_[i]; i++) CHECK(!droida_shared_parse(bad_[i], strlen(bad_[i]), sh_, sizeof sh_)[0], "shared not taken: %s", bad_[i]);
    CHECK(!strcmp(droida_shared_parse("shared=on", 9, sh_, sizeof sh_), "on"), "no final newline");
    CHECK(!droida_shared_parse("shared=off mapfail", 18, sh_, 4)[0], "too small a buffer: nothing");
    sh("mkdir -p " D "/run/1000 && printf 'pid=9\\nshared=off limit\\n' > " D "/run/1000/state");
    CHECK(!strcmp(droida_shared(1000, sh_, sizeof sh_), "off limit"), "read from the state file");
    CHECK(!droida_shared(1001, sh_, sizeof sh_)[0] && !droida_shared(5, sh_, sizeof sh_)[0], "no file, or a uid out of range: nothing");
    sh("rm -f " D "/run/1000/state && ln -s /etc/passwd " D "/run/1000/state");
    CHECK(!droida_shared(1000, sh_, sizeof sh_)[0], "a link is never followed");

    /* ---- whether Android's launcher is up (launcher_s >= 0) and what it is busy with (busy=install only) ---- */
    CHECK(droida_ready_parse(st1, strlen(st1)), "launcher up: ready");
    static const char *const notready[] = { "pid=5\nlauncher_s=-1.00\n", "pid=5\n", "launcher_s=\n", "launcher_s=1.\n",
        "launcher_s=.5\n", "launcher_s=1.2.3\n", "launcher_s=3x\n", "xlauncher_s=3\n", "launcher_s=1234567890123\n", NULL };
    for (int i = 0; notready[i]; i++) CHECK(!droida_ready_parse(notready[i], strlen(notready[i])), "not ready: %s", notready[i]);
    CHECK(droida_ready_parse("launcher_s=0", 12), "ready, no final newline");
    char bz[16];
    CHECK(!strcmp(droida_busy_parse("pid=1\nbusy=install\n", 20, bz, sizeof bz), "install"), "busy install");
    static const char *const notbusy[] = { "busy=\n", "busy=installs\n", "busy=install \n", "busy=rm -rf\n", "xbusy=install\n", "pid=1\n", NULL };
    for (int i = 0; notbusy[i]; i++) CHECK(!droida_busy_parse(notbusy[i], strlen(notbusy[i]), bz, sizeof bz)[0], "busy not taken: %s", notbusy[i]);
    int rdy = 1;
    sh("rm -f " D "/run/1000/state && printf 'pid=9\\nlauncher_s=12.50\\nshared=on\\nbusy=install\\n' > " D "/run/1000/state");
    droida_state(1000, sh_, sizeof sh_, &rdy, bz, sizeof bz);
    CHECK(rdy == 1 && !strcmp(sh_, "on") && !strcmp(bz, "install"), "state: ready, shared, busy from one read");
    sh("rm -f " D "/run/1000/state && printf 'pid=9\\nlauncher_s=-1.00\\n' > " D "/run/1000/state");
    droida_state(1000, sh_, sizeof sh_, &rdy, bz, sizeof bz);
    CHECK(rdy == 0 && !sh_[0] && !bz[0], "state: booting");
    sh("rm -f " D "/run/1000/state && ln -s /etc/passwd " D "/run/1000/state");
    droida_state(1000, sh_, sizeof sh_, &rdy, bz, sizeof bz);
    CHECK(rdy == 0 && !sh_[0] && !bz[0], "state: a link is never followed");

    /* ---- x86-64 only, on the root side too (review of PR #384): every one of them refused and runs nothing ---- */
    droida_test_machine = "aarch64";
    CHECK(!droida_arch_ok(), "aarch64 refused");
    reset();
    droid_act_binder(&me, "", 0);
    CHECK(said_is("ERR android.unsupportedArch") && !ran[0], "binder on arm64: %s %s", said, ran);
    clear();
    droid_act_image_get(&me, "system", 6);
    CHECK(said_is("ERR android.unsupportedArch") && !ran[0], "image-get on arm64: %s", said);
    clear();
    droid_act_image_install(&me, "system", 6);
    CHECK(said_is("ERR android.unsupportedArch") && !ran[0], "image-install on arm64: %s", said);
    clear();
    droid_act_start(&me, "", 0);
    CHECK(said_is("ERR android.unsupportedArch") && !ran[0], "start on arm64: %s", said);
    droida_test_machine = "x86_64";
    CHECK(droida_arch_ok(), "x86_64 allowed");

    /* ---- X1: binder ---- */
    reset();
    droid_act_binder(&me, "x", 1);
    CHECK(said_is("ERR admin.invalidArgument") && !ran[0], "binder takes no argument, runs nothing: %s", ran);
    clear();
    droid_act_binder(&me, "", 0);
    CHECK(said_is("OK android.binderReady"), "binder: %s", said);
    CHECK(!strcmp(ran, DROIDA_MODPROBE " binder_linux devices=binder,hwbinder,vndbinder\n"
                       DROIDA_MODPROBE " -a ip6_tables ip6table_filter ip6table_mangle ip6table_raw dummy\n"), "modprobe argv: %s", ran);
    clear();
    droid_act_binder(&me, "", 0);
    CHECK(said_is("OK android.binderReady") && !ran[0], "already loaded: nothing run (%s)", ran);
    chmod(D "/dev/binder", 0666);
    clear();
    droid_act_binder(&me, "", 0);
    struct stat st;
    CHECK(said_is("OK") && !stat(D "/dev/binder", &st) && (st.st_mode & 0777) == 0600, "a 0666 node is put back to 0600");
    reset();
    fail_prog = 1;
    droid_act_binder(&me, "", 0);
    CHECK(said_is("ERR android.binderFailed"), "modprobe failed: %s", said);
    reset();
    modprobe_makes_nodes = 0;
    droid_act_binder(&me, "", 0);
    CHECK(said_is("ERR android.binderMissing"), "no nodes after modprobe: %s", said);
    symlink("/dev/null", D "/dev/binder");
    put(D "/dev/hwbinder", "", 0, 0600); put(D "/dev/vndbinder", "", 0, 0600);
    clear();
    droid_act_binder(&me, "", 0);
    CHECK(said_is("ERR android.binderMissing"), "a link as a node is refused: %s", said);
    modprobe_makes_nodes = 1;

    /* ---- X2: images ---- */
    reset();
    stage_all(NULL, 0);
    droid_act_image_install(&me, "system", 6);
    CHECK(said_is("OK android.imageInstalled slot=system") && target_is("system.img", SYS), "system installed: %s", said);
    CHECK(!exists(D "/var/android/images/.system.img.new"), "no temporary file left");
    clear();
    droid_act_image_install(&me, "vendor", 6);
    CHECK(said_is("OK android.imageInstalled") && target_is("vendor.img", VEN), "vendor installed: %s", said);
    CHECK(!ran[0], "installing runs no program: %s", ran);
    {
        /* another install or download holding the images folder: refused, nothing written */
        int lk = open(D "/var/android/images/.get.lock", O_RDWR | O_CREAT, 0600);
        CHECK(lk >= 0 && !flock(lk, LOCK_EX), "test lock");
        clear();
        droid_act_image_install(&me, "system", 6);
        CHECK(said_is("ERR android.imageBusy") && !exists(D "/var/android/images/.system.img.new"), "install while busy: %s", said);
        if (lk >= 0) close(lk);
    }
    for (int i = 0; no_slot[i]; i++) {
        clear();
        droid_act_image_install(&me, no_slot[i], strlen(no_slot[i]));
        CHECK(said_is("ERR android.badSlot") && !ran[0], "slot '%s' refused", no_slot[i]);
    }
    /* signed by another key, a list changed after signing, no signature: nothing installed */
    static const uint8_t other[32] = { 9 };
    const struct { const uint8_t *k; int tamper; const char *what; } lists[] = { { other, 0, "another key" }, { NULL, 1, "changed list" } };
    for (int i = 0; i < 2; i++) {
        reset();
        stage_all(lists[i].k, lists[i].tamper);
        droid_act_image_install(&me, "system", 6);
        CHECK(said_is("ERR android.badList") && !exists(D "/var/android/images/system.img"), "%s refused: %s", lists[i].what, said);
    }
    reset();
    stage_all(NULL, 0);
    char p[2000];
    snprintf(p, sizeof p, "%s/SHA256SUMS.sig", stage);
    unlink(p);
    droid_act_image_install(&me, "system", 6);
    CHECK(said_is("ERR android.noImageFile"), "no signature: %s", said);
    /* the image changed after the list was signed */
    reset();
    stage_all(NULL, 0);
    snprintf(p, sizeof p, "%s/lordos-android-system.img", stage);
    put(p, "evil system", 11, 0644);
    droid_act_image_install(&me, "system", 6);
    CHECK(said_is("ERR android.imageMismatch") && !exists(D "/var/android/images/system.img") &&
          !exists(D "/var/android/images/.system.img.new"), "a changed image is never kept: %s", said);
    /* the installed one stays when a new copy doesn't match */
    reset();
    stage_all(NULL, 0);
    droid_act_image_install(&me, "system", 6);
    put(p, "evil system", 11, 0644);
    clear();
    droid_act_image_install(&me, "system", 6);
    CHECK(said_is("ERR android.imageMismatch") && target_is("system.img", SYS), "the good image is kept");
    /* links: the image, the list, the folder */
    reset();
    stage_all(NULL, 0);
    put(D "/outside/img", SYS, sizeof SYS - 1, 0644);
    unlink(p);
    char abs[900];
    snprintf(abs, sizeof abs, "%s/" D "/outside/img", cwd);
    if (symlink(abs, p)) printf("symlink failed\n");
    droid_act_image_install(&me, "system", 6);
    CHECK(said_is("ERR android.noImageFile") && !exists(D "/var/android/images/system.img"), "a linked image refused: %s", said);
    reset();
    stage_all(NULL, 0);
    snprintf(p, sizeof p, "mv %s " D "/outside/imgs && ln -s %s/" D "/outside/imgs %s", stage, cwd, stage);
    sh(p);
    droid_act_image_install(&me, "system", 6);
    CHECK(said_is("ERR android.noImageFile"), "a linked folder refused: %s", said);
    /* a FIFO doesn't hang the helper */
    reset();
    stage_all(NULL, 0);
    snprintf(p, sizeof p, "%s/lordos-android-vendor.img", stage);
    unlink(p);
    mkfifo(p, 0644);
    droid_act_image_install(&me, "vendor", 6);
    CHECK(said_is("ERR android.noImageFile"), "a FIFO refused: %s", said);
    /* not in the list */
    reset();
    stage_all(NULL, 0);
    {
        char hs[65], list[200], sig[100];
        hexof(SYS, sizeof SYS - 1, hs);
        snprintf(list, sizeof list, "%s  lordos-android-system.img\n", hs);
        uint8_t s[64];
        ed25519_sign(seed, (const uint8_t *)list, strlen(list), s);
        b64(s, 64, sig);
        snprintf(p, sizeof p, "%s/SHA256SUMS", stage); put(p, list, strlen(list), 0644);
        snprintf(p, sizeof p, "%s/SHA256SUMS.sig", stage); put(p, sig, strlen(sig), 0644);
    }
    droid_act_image_install(&me, "vendor", 6);
    CHECK(said_is("ERR android.notListed"), "not listed: %s", said);
    /* over the slot's cap (a sparse file: nothing is read) */
    reset();
    stage_all(NULL, 0);
    snprintf(p, sizeof p, "%s/lordos-android-vendor.img", stage);
    int fd = open(p, O_WRONLY | O_TRUNC);
    if (fd < 0 || ftruncate(fd, (off_t)DROIDA_VENDOR_MAX + 1)) printf("ftruncate failed\n");
    if (fd >= 0) close(fd);
    droid_act_image_install(&me, "vendor", 6);
    CHECK(said_is("ERR android.imageTooBig"), "over the cap: %s", said);
    unlink(p);

    /* ---- X11: from the fixed host (a local fixture) ---- */
    reset();
    sh("mkdir -p " D "/fixture");
    droid_act_image_get(&me, "system", 6);
    CHECK(said_is("ERR android.imagesUnavailable") && !exists(D "/var/android/images/system.img"), "nothing published yet: %s", said);
    stage_all(NULL, 0);
    snprintf(p, sizeof p, "cd %s && cp SHA256SUMS SHA256SUMS.sig lordos-android-system.img lordos-android-vendor.img %s/" D "/fixture/", stage, cwd);
    sh(p);
    clear();
    droid_act_image_get(&me, "system", 6);
    CHECK(said_is("OK android.imageInstalled slot=system") && target_is("system.img", SYS), "got system: %s", said);
    CHECK(!exists(D "/var/android/images/.system.img.get") && !exists(D "/var/android/images/.sums.get") && !exists(D "/var/android/images/.sig.get"),
          "no download left behind");
    for (int i = 0; no_slot[i]; i++) {
        clear();
        fetches = 0;
        droid_act_image_get(&me, no_slot[i], strlen(no_slot[i]));
        CHECK(said_is("ERR android.badSlot") && !fetches, "get '%s' fetches nothing", no_slot[i]);
    }
    put(D "/fixture/lordos-android-vendor.img", "evil vendor", 11, 0644);
    clear();
    droid_act_image_get(&me, "vendor", 6);
    CHECK(said_is("ERR android.imageMismatch") && !exists(D "/var/android/images/vendor.img") && !exists(D "/var/android/images/.vendor.img.get"),
          "a served image that isn't the listed one: %s", said);
    sh("cp " D "/fixture/SHA256SUMS.sig " D "/sig.keep");
    {
        uint8_t s2[64];
        char sig2[100];
        ed25519_sign(other, (const uint8_t *)"x", 1, s2);
        b64(s2, 64, sig2);
        put(D "/fixture/SHA256SUMS.sig", sig2, strlen(sig2), 0644);
    }
    clear();
    fetches = 0;
    droid_act_image_get(&me, "system", 6);
    CHECK(said_is("ERR android.badList") && fetches == 2, "a bad signature stops before the image: %s (%d fetches)", said, fetches);
    sh("cp " D "/sig.keep " D "/fixture/SHA256SUMS.sig");
    fd = open(D "/fixture/lordos-android-vendor.img", O_WRONLY | O_TRUNC);
    if (fd < 0 || ftruncate(fd, (off_t)DROIDA_VENDOR_MAX + 1)) printf("ftruncate failed\n");
    if (fd >= 0) close(fd);
    clear();
    droid_act_image_get(&me, "vendor", 6);
    CHECK(said_is("ERR android.downloadFailed reason=big"), "over the cap: %s", said);
    unlink(D "/fixture/lordos-android-vendor.img");
    /* leftovers: an unverified image, a list and a stale cut download are removed before a new download; a fresh cut
     * one is kept for the resume. A link among them is only unlinked. */
    put(D "/var/android/images/.vendor.img.get", "half", 4, 0600);
    put(D "/var/android/images/.sums.get", "x", 1, 0600);
    put(D "/var/android/images/.system.img.get.part", "old", 3, 0600);
    {
        struct timespec old[2] = { { .tv_sec = time(NULL) - 2 * 86400 }, { .tv_sec = time(NULL) - 2 * 86400 } };
        utimensat(AT_FDCWD, D "/var/android/images/.system.img.get.part", old, 0);
    }
    put(D "/var/android/images/.vendor.img.get.part", "new", 3, 0600);
    sh("ln -sf /etc/passwd " D "/var/android/images/.sig.get");
    clear();
    droid_act_image_get(&me, "vendor", 6);       /* the fixture has no vendor image now: unavailable, after the tidy */
    CHECK(said_is("ERR android.imagesUnavailable"), "no vendor served: %s", said);
    CHECK(!exists(D "/var/android/images/.vendor.img.get") && !exists(D "/var/android/images/.sums.get") &&
          !exists(D "/var/android/images/.system.img.get.part"), "stale leftovers removed");
    CHECK(exists(D "/var/android/images/.vendor.img.get.part"), "a fresh cut download kept for the resume");
    {
        struct stat ls;
        CHECK(lstat(D "/var/android/images/.sig.get", &ls) && !access("/etc/passwd", R_OK), "a linked leftover unlinked, its target untouched");
    }
    unlink(D "/var/android/images/.vendor.img.get.part");
    /* free space: the slot's cap and 1 GB must fit, less what a kept part holds */
    droida_test_avail = DROIDA_SYSTEM_MAX;
    clear();
    fetches = 0;
    droid_act_image_get(&me, "system", 6);
    CHECK(said_is("ERR android.noSpace need=7") && !fetches, "too little space: nothing fetched (%s)", said);
    droida_test_avail = 1ULL << 40;

    /* ---- X3: start, stop, freeze ---- */
    reset();
    for (int i = 0; no_start[i]; i++) {
        clear();
        droid_act_start(&me, no_start[i], strlen(no_start[i]));
        CHECK(said_is("ERR admin.invalidArgument") && !ran[0], "start '%s' runs nothing", no_start[i]);
    }
    clear();
    droid_act_start(&nobody, "", 0);
    CHECK(said_is("ERR android.badPerson") && !ran[0], "uid outside the people's range: %s", said);
    clear();
    droid_act_start(&me, "", 0);
    CHECK(said_is("ERR android.noImages") && !ran[0], "no images: %s (%s)", said, ran);
    chmod(DROIDA_PROG, 0775);
    clear();
    droid_act_start(&me, "", 0);
    CHECK(said_is("ERR android.notInstalled") && !ran[0], "a launcher others may change is never run: %s", said);
    unlink(DROIDA_PROG);
    symlink("/bin/true", DROIDA_PROG);
    clear();
    droid_act_start(&me, "", 0);
    CHECK(said_is("ERR android.notInstalled") && !ran[0], "a linked launcher is never run: %s", said);
    unlink(DROIDA_PROG);
    put(DROIDA_PROG, "#!/bin/sh\n", 10, 0755);
    stage_all(NULL, 0);
    droid_act_image_install(&me, "system", 6);
    droid_act_image_install(&me, "vendor", 6);
    clear();
    droid_act_start(&me, "", 0);
    CHECK(said_is("OK android.started"), "started: %s", said);
    CHECK(strstr(ran, DROIDA_PROG " start --multiwin 1000\n") != NULL, "start argv: %s", ran);
    clear();
    droid_act_start(&me, "", 0);
    CHECK(said_is("OK android.running") && !ran[0], "already running: nothing run (%s)", ran);
    clear();
    droid_act_freeze(&me, "on", 2);
    CHECK(said_is("OK android.frozen") && !strcmp(ran, DROIDA_SYSTEMCTL " freeze lordos-android-1000.service\n"), "freeze: %s / %s", said, ran);
    clear();
    droid_act_freeze(&me, "on", 2);
    CHECK(said_is("OK android.frozen") && !ran[0], "frozen twice runs nothing");
    clear();
    droid_act_start(&me, "", 0);
    CHECK(said_is("OK android.running") && !strcmp(ran, DROIDA_SYSTEMCTL " thaw lordos-android-1000.service\n"), "a launch thaws: %s", ran);
    droid_act_freeze(&me, "on", 2);
    clear();
    droid_act_stop(&me, "", 0);
    CHECK(said_is("OK android.stopped") && !strcmp(ran, DROIDA_SYSTEMCTL " thaw lordos-android-1000.service\n" DROIDA_PROG " stop 1000\n"),
          "stop thaws first: %s", ran);
    clear();
    droid_act_stop(&me, "", 0);
    CHECK(said_is("OK android.stopped") && !ran[0], "stopped twice runs nothing");
    clear();
    droid_act_stop(&me, "1001", 4);
    CHECK(said_is("ERR admin.invalidArgument") && !ran[0], "stop takes no uid");
    clear();
    droid_act_freeze(&me, "on", 2);
    CHECK(said_is("ERR android.notRunning") && !ran[0], "freeze while stopped: %s", said);
    clear();
    droid_act_freeze(&me, "1000", 4);
    CHECK(said_is("ERR admin.invalidArgument") && !ran[0], "freeze word");
    clear();
    droid_act_start(&me, "gpu=renderD129", 14);
    CHECK(said_is("OK android.started") && strstr(ran, DROIDA_PROG " start --multiwin --gpu renderD129 1000\n"), "gpu argv: %s", ran);
    droid_act_stop(&me, "", 0);
    clear();
    droid_act_start(&me, "mic=on", 6);
    CHECK(said_is("OK android.started") && strstr(ran, DROIDA_PROG " start --multiwin --mic 1000\n"), "mic argv: %s", ran);

    /* ---- X28: the microphone ---- */
    clear();
    droid_act_mic(&me, "off", 3);
    CHECK(said_is("OK android.micOff") && !strcmp(ran, DROIDA_PROG " mic-off 1000\n"), "mic off: %s", ran);
    clear();
    droid_act_mic(&me, "on", 2);
    CHECK(said_is("OK android.micOn") && !strcmp(ran, DROIDA_PROG " mic-on 1000\n"), "mic on: %s", ran);
    static const char *const no_mic[] = { "", "1", "On", "on 1000", "/run/x", NULL };
    for (int i = 0; no_mic[i]; i++) {
        clear();
        droid_act_mic(&me, no_mic[i], strlen(no_mic[i]));
        CHECK(said_is("ERR admin.invalidArgument") && !ran[0], "mic '%s' runs nothing", no_mic[i]);
    }
    clear();
    droid_act_mic(&nobody, "on", 2);
    CHECK(said_is("ERR android.badPerson") && !ran[0], "mic uid range");
    droid_act_stop(&me, "", 0);
    clear();
    droid_act_mic(&me, "on", 2);
    CHECK(said_is("ERR android.notRunning") && !ran[0], "mic while stopped: %s", said);

    /* ---- M7: microG, the choice saved root-side and read by android-start itself ---- */
    char mgn[32];
    CHECK(droida_microg_name(1000, mgn, sizeof mgn) == 0 && !strcmp(mgn, ".1000.microg"), "microg name");
    CHECK(droida_microg_name(0, mgn, sizeof mgn) < 0 && droida_microg_name(999, mgn, sizeof mgn) < 0, "microg name uid range");
    CHECK(droida_microg(1000) == 0, "microG off by default");
    static const char *const no_microg[] = { "", "1", "On", "on 1000", "on ", " on", "off\n", "/var/lib", "uid=0", NULL };
    for (int i = 0; no_microg[i]; i++) {
        clear();
        droid_act_microg(&me, no_microg[i], strlen(no_microg[i]));
        CHECK(said_is("ERR admin.invalidArgument") && !ran[0] && !exists(D "/var/android/.1000.microg"), "microg '%s' refused, nothing written", no_microg[i]);
    }
    clear();
    droid_act_microg(&me, "on\0x", 4);
    CHECK(said_is("ERR admin.invalidArgument") && !exists(D "/var/android/.1000.microg"), "microg: a NUL inside refused");
    clear();
    droid_act_microg(&nobody, "on", 2);
    CHECK(said_is("ERR android.badPerson") && !ran[0] && !exists(D "/var/android/.0.microg"), "microg uid range");
    clear();
    droid_act_microg(&me, "on", 2);
    CHECK(said_is("OK android.microgOn") && !ran[0] && droida_microg(1000) == 1, "microg on: saved, nothing run: %s", said);
    {
        struct stat mst;
        CHECK(!lstat(D "/var/android/.1000.microg", &mst) && S_ISREG(mst.st_mode) && (mst.st_mode & 07777) == 0640 &&
              mst.st_uid == getuid() && mst.st_gid == me.gid, "microg file is root's 0640, the person's group");
    }
    CHECK(droida_microg(1001) == 0, "one person's choice is not another's");
    clear();
    droid_act_start(&me, "", 0);
    CHECK(said_is("OK android.started") && strstr(ran, DROIDA_PROG " start --multiwin --microg 1000\n"), "start reads the choice: %s", ran);
    droid_act_stop(&me, "", 0);
    clear();
    droid_act_start(&me, "microg=on", 9);
    CHECK(said_is("ERR admin.invalidArgument") && !ran[0], "microG is never an argument of android-start");
    /* a choice not written by root's helper, or not exactly "1\n", counts as off */
    put(D "/var/android/.1000.microg", "1\n", 2, 0664);
    CHECK(droida_microg(1000) == -1, "group-writable choice refused");
    put(D "/var/android/.1000.microg", "yes", 3, 0644);
    CHECK(droida_microg(1000) == -1, "content other than 1 refused");
    unlink(D "/var/android/.1000.microg");
    put(D "/outside/mg", "1\n", 2, 0644);
    snprintf(p, sizeof p, "%s/" D "/outside/mg", cwd);
    symlink(p, D "/var/android/.1000.microg");
    CHECK(droida_microg(1000) == -1, "a link is never followed");
    clear();
    droid_act_start(&me, "", 0);
    CHECK(said_is("OK android.started") && strstr(ran, DROIDA_PROG " start --multiwin 1000\n"), "a bad choice starts without microG: %s", ran);
    droid_act_stop(&me, "", 0);
    clear();
    droid_act_microg(&me, "on", 2);
    CHECK(said_is("OK android.microgOn") && droida_microg(1000) == 1 && exists(D "/outside/mg"), "on replaces a link, never writes through it");
    clear();
    droid_act_microg(&me, "off", 3);
    CHECK(said_is("OK android.microgOff") && !exists(D "/var/android/.1000.microg") && droida_microg(1000) == 0, "microg off");
    clear();
    droid_act_microg(&me, "off", 3);
    CHECK(said_is("OK android.microgOff"), "off twice");
    clear();
    droid_act_start(&me, "", 0);
    CHECK(said_is("OK android.started") && strstr(ran, DROIDA_PROG " start --multiwin 1000\n"), "off: no --microg: %s", ran);
    droid_act_stop(&me, "", 0);

    /* ---- X5: remove ---- */
    reset();
    sh("mkdir -p " D "/var/android/1000/data/app " D "/var/android/1001/data " D "/var/android/images");
    put(D "/var/android/1000/data/app/a.apk", "x", 1, 0644);
    put(D "/var/android/images/system.img", "s", 1, 0644);
    put(D "/outside/keep", "k", 1, 0644);
    droid_act_microg(&me, "on", 2);         /* android-remove must clear it */
    CHECK(droida_microg(1000) == 1, "microg on before remove");
    snprintf(p, sizeof p, "%s/" D "/outside", cwd);
    symlink(p, D "/var/android/1000/data/link");
    clear();
    droid_act_remove(&me, "everything", 10);
    CHECK(said_is("ERR admin.invalidArgument") && !ran[0], "remove word");
    clear();
    droid_act_remove(&plain, "all", 3);
    CHECK(said_is("ERR admin.notAdmin") && !ran[0] && exists(D "/var/android/images/system.img"), "all needs an administrator: %s", said);
    mkdir(D "/cgroup/lordos-android-1001.service", 0755);
    clear();
    droid_act_remove(&me, "all", 3);
    CHECK(said_is("ERR android.othersRunning") && exists(D "/var/android/images/system.img"), "all while another person's runs: %s", said);
    clear();
    droid_act_remove(&nobody, "data", 4);
    CHECK(said_is("ERR android.badPerson") && exists(D "/var/android/1000/data/app/a.apk"), "uid range on remove");
    mkdir(D "/cgroup/lordos-android-1000.service", 0755);
    clear();
    droid_act_remove(&plain, "data", 4);
    CHECK(said_is("OK android.removed") && !exists(D "/var/android/1000") && exists(D "/var/android/1001/data") &&
          exists(D "/var/android/images/system.img"), "data: only this person's: %s", said);
    CHECK(strstr(ran, DROIDA_PROG " stop 1000\n") != NULL, "remove stops Android first: %s", ran);
    CHECK(exists(D "/outside/keep"), "a link inside is removed, never followed");
    CHECK(!exists(D "/var/android/.1000.microg") && droida_microg(1000) == 0, "remove data clears the microG choice");
    sh("rm -rf " D "/cgroup/lordos-android-1001.service");
    clear();
    droid_act_remove(&me, "all", 3);
    CHECK(said_is("OK android.removed") && !exists(D "/var/android/images") && exists(D "/var/android/1001/data"), "all: images too, not others' data: %s", said);

    /* M7: the choice is cleared even when the stop fails (it goes first) */
    sh("mkdir -p " D "/var/android/1000/data");
    droid_act_microg(&me, "on", 2);
    mkdir(D "/cgroup/lordos-android-1000.service", 0755);
    clear();
    fail_prog = 1;
    droid_act_remove(&me, "data", 4);
    fail_prog = 0;
    CHECK(said_is("ERR android.stopFailed") && droida_microg(1000) == 0, "a failed stop still clears microG: %s", said);
    sh("rm -rf " D "/cgroup/lordos-android-1000.service");

    /* the logout sweep: nothing to do when it isn't running */
    clear();
    droid_session_sweep(1000);
    CHECK(!ran[0], "sweep with nothing running");

    sh("rm -rf " D);
    if (bad) { printf("droid-admin-test: %d failed\n", bad); return 1; }
    printf("droid-admin-test: ok\n");
    return 0;
}
