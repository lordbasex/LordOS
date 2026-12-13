/* lord-fdroid — the sandboxed reader of an F-Droid-format repository and of an APK's identity (LordOS-bridge
 * docs/ANDROID.md hook X10, approved 2026-12-07; the Store's Android section, decided 2026-12-08; the lord-appstream
 * precedent, AGENTS.md E7). Started only by lord-server (ui/js_androidstore.c) and, for --apk, by the admin helper's
 * android-app-install re-check (droid/droid_admin.c), always with the files already open:
 *
 *   lord-fdroid <pinned certificate sha256> <lang>
 *       stdin: entry.jar   fd 3: index-v2.json   stdout: the line index (fdindex.h: R/C/A/D/S/V lines, E last)
 *   lord-fdroid --entry <pinned certificate sha256>
 *       stdin: entry.jar   stdout: one N line (which index-v2.json the signed entry names: SHA-256 and size)
 *   lord-fdroid --apk
 *       stdin: the APK (a regular file, at most 2 GiB)   stdout: one line
 *       P <package> <versionCode> <signer certificate sha256> <minSdk or -1> <lineage>
 *       (the signer Android 16 verifies: v3.1, else v3, else v2, else v1; the lineage: empty, or the older
 *       certificates' sha256s, comma-separated, oldest first, whose proof-of-rotation links up to it all verified)
 *   lord-fdroid --apk-verify
 *       stdin: the APK   stdout: the P line, L lines (the signer's older certificates), an A line (native ABIs) and
 *       "E verified <scheme> <alg>": --apk plus the full v2/v3/v3.1 signature and content-digest verification
 *       (the Store's "Comerciales" origin, C7, where no index hash pins the bytes)
 *
 * It reads its input (or, for an APK, only checks what it got), then sandbox_apply_helper (scope lordos-fdroid: no
 * network, no file opened by path, no exec, a memory cap) before one byte of it is parsed. Then: the jar's signature
 * against the pinned key (jar.c, the RSA check is LordOS's own pkg/crypto.c), entry.json (fdentry_parse), index-v2's
 * size and SHA-256 against the entry, the index to lines (fdindex_lines) and an E line last. Exit 0 only when all of it
 * passed; any error: nothing more on stdout, a reason on stderr, exit ≠ 0. lord-server checks every line again
 * (fdline_parse). It links only the C library. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "fdindex.h"
#include "jar.h"
#include "../pkg/crypto.h"
#include "../sec/sandbox.h"
#include "apk.h"

#include <errno.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>


static uint8_t *slurp(int fd, size_t max, size_t *len) {
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0 || (size_t)st.st_size > max) return NULL;
    uint8_t *b = malloc((size_t)st.st_size + 1);
    size_t have = 0;
    while (b && have < (size_t)st.st_size) {
        ssize_t r = read(fd, b + have, (size_t)st.st_size - have);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) break;
        have += (size_t)r;
    }
    if (!b || have != (size_t)st.st_size) { free(b); return NULL; }
    b[have] = 0;
    *len = have;
    return b;
}

static char obuf[1 << 16];
static size_t on;
static int flush_out(void) {
    size_t o = 0;
    while (o < on) {
        ssize_t w = write(1, obuf + o, on - o);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) return -1;
        o += (size_t)w;
    }
    on = 0;
    return 0;
}
static int out(void *ud, const char *line, size_t n) {
    (void)ud;
    if (n > sizeof obuf) return -1;
    if (on + n > sizeof obuf && flush_out()) return -1;
    memcpy(obuf + on, line, n);
    on += n;
    return 0;
}

static int lang_ok(const char *s) {
    size_t n = strlen(s);
    if (!n || n > 15) return 0;
    for (; *s; s++) if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || *s == '-' || *s == '_')) return 0;
    return 1;
}

static void fail(const char *what, const char *why) {
    char b[400];
    int n = snprintf(b, sizeof b, "lord-fdroid: %s: %s\n", what, why);
    if (n > 0) { ssize_t w = write(2, b, (size_t)n < sizeof b ? (size_t)n : sizeof b - 1); (void)w; }
}

/* the sandbox: before any byte of the input is parsed; fails closed (sandbox_apply_helper exits without seccomp) */
static void lock_in(long mem_mb) {
    SandboxHelperCfg cfg = {
        .name = "lordos-fdroid",
        .ro_paths = NULL,
        .extra_syscalls = (int[]){ -1 },
        .allow_ioctl_classes = 0,
        .mem_max_mb = mem_mb,
        .ro_dir_fds = NULL,
        .rw_dir_fds = NULL,
    };
    sandbox_apply_helper(&cfg);
}

static int key_arg(const char *s, uint8_t fp[32]) {
    return strlen(s) == 64 && fd_hex64_ok(s) && !hex_decode(s, fp, 32) ? 0 : -1;
}

static int mode_entry(const char *key) {
    uint8_t fp[32];
    if (key_arg(key, fp)) { fail("usage", "--entry <sha256>"); return 2; }
    size_t jl = 0;
    uint8_t *jar = slurp(0, JAR_MAX, &jl);
    if (!jar) { fail("input", "entry.jar on stdin, a regular file within the size cap"); return 3; }
    close(0);
    lock_in(64);
    char why[256], certfp[65];
    uint8_t *ej;
    size_t ejl;
    FdEntry e;
    if (jar_verify_entry(jar, jl, fp, &ej, &ejl, certfp, why, sizeof why)) { fail("entry.jar", why); return 5; }
    if (fdentry_parse((const char *)ej, ejl, &e, why, sizeof why)) { fail("entry.json", why); return 6; }
    char l[256];
    int n = snprintf(l, sizeof l, "N\t%s\t%lld\t%lld\t%s\t%lld\n", certfp, e.timestamp, e.version, e.sha256, e.size);
    if (n <= 0 || (size_t)n >= sizeof l || out(NULL, l, (size_t)n) || flush_out()) { fail("output", "write failed"); return 9; }
    return 0;
}

static int mode_index(const char *key, const char *lang) {
    uint8_t fp[32];
    if (key_arg(key, fp) || !lang_ok(lang)) {
        fail("usage", "lord-fdroid <certificate sha256, 64 lowercase hex> <lang> <entry.jar >lines 3<index-v2.json");
        return 2;
    }
    size_t jl = 0, il = 0;
    uint8_t *jar = slurp(0, JAR_MAX, &jl);
    uint8_t *idx = slurp(3, (size_t)FD_INDEX_MAX, &il);
    if (!jar || !idx) { fail("input", "entry.jar on stdin and index-v2.json on fd 3, regular files within the size caps"); return 3; }
    close(0);
    close(3);
    lock_in((FD_INDEX_MAX >> 20) + 512);
    char why[256], certfp[65];
    uint8_t *ej;
    size_t ejl;
    if (jar_verify_entry(jar, jl, fp, &ej, &ejl, certfp, why, sizeof why)) { fail("entry.jar", why); return 5; }
    FdEntry e;
    if (fdentry_parse((const char *)ej, ejl, &e, why, sizeof why)) { fail("entry.json", why); return 6; }
    if ((long long)il != e.size) { fail("index-v2.json", "its size isn't the one the signed entry names"); return 7; }
    uint8_t d[32];
    char hex[65];
    sha256(idx, il, d);
    hex_encode(d, 32, hex);
    if (strcmp(hex, e.sha256)) { fail("index-v2.json", "its SHA-256 isn't the one the signed entry names"); return 7; }
    long bad = 0;
    long n = fdindex_lines((const char *)idx, il, lang, out, NULL, &bad, why, sizeof why);
    if (n < 0) { fail("index-v2.json", why); return 8; }
    char last[256];
    int ln = snprintf(last, sizeof last, "E\t%s\t%lld\t%s\t%ld\t%ld\n", certfp, e.timestamp, e.sha256, n, bad);
    if (ln <= 0 || (size_t)ln >= sizeof last || out(NULL, last, (size_t)ln) || flush_out()) { fail("output", "write failed"); return 9; }
    return 0;
}

static int mode_apk(void) {
    struct stat st;
    if (fstat(0, &st) || !S_ISREG(st.st_mode) || st.st_size < 22 || (unsigned long long)st.st_size > APK_MAX) {
        fail("input", "the APK on stdin, a regular file of at most 2 GiB");
        return 3;
    }
    { void *volatile warm = malloc(64); free(warm); }   /* glibc's malloc asks getrandom on first use: before the lock-in */
    lock_in(512);
    char why[256], line[FD_LINE_MAX];
    ApkId id;
    if (apk_identity_fd(0, &id, why, sizeof why)) { fail("apk", why); return 5; }
    int n = apk_line(&id, line, sizeof line);
    static FdLine chk;
    if (n < 2 || fdline_parse(line, (size_t)n - 1, &chk)) { fail("apk", "its identity doesn't make a valid line"); return 5; }
    if (out(NULL, line, (size_t)n) || flush_out()) return 9;
    return 0;
}

/* --apk-verify (the Store's "Comerciales" origin, C7 approved 2026-12-08; LordOS-bridge bfcd64c): everything --apk checks,
 * plus the signature and content digest of the signer Android 16 verifies (RSA PKCS#1 v1.5 SHA-256/512 only) and the
 * native ABIs, as P, L, A and E lines (apk.h apk_vlines; lord-server reads them with droidstore/acomm.c ac_parse_verify,
 * the same rules as apk_vparse, never fdline_parse: the A and E letters mean other lines there) */
static int mode_apk_verify(void) {
    struct stat st;
    if (fstat(0, &st) || !S_ISREG(st.st_mode) || st.st_size < 22 || (unsigned long long)st.st_size > APK_MAX) {
        fail("input", "the APK on stdin, a regular file of at most 2 GiB");
        return 3;
    }
    { void *volatile warm = malloc(64); free(warm); }
    lock_in(512);
    static char why[256], lv[APK_VOUT_MAX];
    static ApkVerified v, chk;
    if (apk_verify_fd(0, &v, why, sizeof why)) { fail("apk", why); return 5; }
    int n = apk_vlines(&v, lv, sizeof lv);
    if (n < 2 || apk_vparse(lv, (size_t)n, &chk)) { fail("apk", "its verification doesn't make valid lines"); return 5; }
    if (out(NULL, lv, (size_t)n) || flush_out()) return 9;
    return 0;
}

int main(int argc, char **argv) {
    prctl(PR_SET_PDEATHSIG, SIGKILL);
    prctl(PR_SET_DUMPABLE, 0);
    struct rlimit nocore = { 0, 0 };
    setrlimit(RLIMIT_CORE, &nocore);
    alarm(120);
    if (argc == 2 && !strcmp(argv[1], "--apk")) return mode_apk();
    if (argc == 2 && !strcmp(argv[1], "--apk-verify")) return mode_apk_verify();
    if (argc == 3 && !strcmp(argv[1], "--entry")) return mode_entry(argv[2]);
    if (argc == 3 && argv[1][0] != '-') return mode_index(argv[1], argv[2]);
    fail("usage", "lord-fdroid <sha256> <lang> | --entry <sha256> | --apk | --apk-verify");
    return 2;
}
