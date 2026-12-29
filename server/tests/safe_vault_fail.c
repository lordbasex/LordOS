/* safe_vault_fail.c — the ways to open a safe change while its disk fails, against lord-vault itself in its sandbox (its test build, whose
 * writes and syncs fail where they are told: vault_fail_io.c). Each write and each sync of each change fails, alone, two in a row and all
 * from there on. Then the computer "starts again": a file with only what the disk has. There, the ways the person was told that work open
 * the safe, and those told to be gone don't. */
#define main vault_e2e_main                    /* its requests, its security keys and its checks */
#include "safe_vault_e2e.c"
#undef main
#include "vault_fail_io.h"

#define NEXT "another one 2"
#define OLD "AAAAA-AAAAA-AAAAA-AAAAA-AAAAA-AAAAA-AAAAA-AAAAA"
enum { ADD_KEY, ADD_PASSWORD, REMOVE, RECOVERY, CHANGES };
static const char *const names[] = { "add a security key", "add a password", "remove", "new recovery key" };

static char safe[600], after[600];
static uint8_t start[FAIL_START];              /* the safe as it is before each change: two passwords and a recovery key */

static void make(void) {
    L2Io io;
    L2 *l = NULL;
    uint8_t k[64];
    L2Kdf kdf = { L2_NEW_KIB_MIN, L2_NEW_PASSES_MIN, 1 };
    L2Key a = { .kind = L2K_PASSWORD, .data = PW, .len = strlen(PW) }, b = { .kind = L2K_PASSWORD, .data = NEXT, .len = strlen(NEXT) },
          r = { .kind = L2K_RECOVERY, .data = OLD, .len = strlen(OLD) };
    snprintf(file, sizeof file, "%s", safe);
    new_file(FAIL_SIZE);
    int fd = open(file, O_RDWR | O_CLOEXEC);
    check(!luks2_io_fd(&io, fd) && !luks2_create(&io, 4096, &a, &kdf, k, &l) && !luks2_add(l, k, &b, &kdf, NULL) && !luks2_add(l, k, &r, NULL, NULL), "made");
    luks2_free(l);
    check(pread(fd, start, sizeof start, 0) == (ssize_t)sizeof start, "read");
    close(fd);
}
/* the safe as at the start, with the plan of what fails */
static void plan(unsigned from, unsigned to, unsigned kind) {
    static unsigned turn;
    FailPlan p = { FAIL_MAGIC, ++turn, from, to, kind, 0 };
    snprintf(file, sizeof file, "%s", safe);
    new_file(FAIL_SIZE);
    int fd = open(file, O_RDWR | O_CLOEXEC);
    if (pwrite(fd, start, sizeof start, 0) != (ssize_t)sizeof start || pwrite(fd, start, sizeof start, FAIL_DISK) != (ssize_t)sizeof start || pwrite(fd, &p, sizeof p, FAIL_PLAN) != (ssize_t)sizeof p) abort();
    close(fd);
}
static unsigned steps_taken(void) { FailPlan p; int fd = open(safe, O_RDONLY | O_CLOEXEC); if (pread(fd, &p, sizeof p, FAIL_PLAN) != (ssize_t)sizeof p) abort(); close(fd); return p.n; }
/* what the disk has, as another file: the requests are about that one from here on */
static void restart(void) {
    static uint8_t b[FAIL_START];
    int fd = open(safe, O_RDONLY | O_CLOEXEC);
    if (pread(fd, b, sizeof b, FAIL_DISK) != (ssize_t)sizeof b) abort();
    close(fd);
    snprintf(file, sizeof file, "%s", after);
    new_file(FAIL_SIZE);
    fd = open(file, O_RDWR | O_CLOEXEC);
    if (pwrite(fd, b, sizeof b, 0) != (ssize_t)sizeof b) abort();
    close(fd);
}
static int opens(const char *way, const char *field, const char *with) {
    char f[160] = "";
    if (field) snprintf(f, sizeof f, ",\"%s\":\"%s\"", field, with);
    return !strcmp(req(1, "\"op\":\"safe-open\",\"way\":\"%s\"%s", way, f), "ok") && fits();
}

/* is only one of the two copies of its header good */
static int single(void) {
    L2Io io;
    L2 *l = NULL;
    L2Info i = { .one_copy = -1 };
    int fd = open(file, O_RDONLY | O_CLOEXEC);
    if (!luks2_io_fd(&io, fd) && !luks2_load(&io, 0, &l, NULL)) luks2_info(l, &i);
    luks2_free(l);
    close(fd);
    return i.one_copy;
}
static int said_one(void) { return json_bool(doc.root, "one", 0); }
/* Opening. A safe with both copies isn't written: a disk that only reads opens it. One with a copy that a cut left behind gets it back; when the
 * disk doesn't take it the safe opens all the same, and it is said */
static void opening(void) {
    int kept = 0, told = 0;
    plan(~0u, ~0u, 0);
    check(opens("password", "password", NEXT) && !said_one() && !steps_taken(), "an ordinary open writes nothing: %u", steps_taken());
    plan(1, ~0u, 0);
    check(opens("password", "password", NEXT) && !said_one() && !steps_taken(), "nor does it when nothing could be written: %u", steps_taken());
    file_how = O_RDONLY;
    check(opens("password", "password", NEXT) && !said_one(), "a file that can only be read");
    file_how = O_RDWR;
    for (int copy = 0; copy < 2; copy++) {
        start[copy * 16384 + 4100] ^= 1;
        for (unsigned at = 0; at <= 6; at++) for (unsigned kind = 0; kind < 3; kind++) for (int all = 0; all < 2; all++) {
            plan(at ? at : ~0u, at ? all ? ~0u : at : ~0u, kind);
            check(single() == 1, "one copy to begin with");
            const int in = opens("password", "password", NEXT), one = said_one();
            const unsigned n = steps_taken();
            check(in && n, "copy %d is broken, from %u on, %u, kind %u: it opens: %s", copy + 1, at, all, kind, ans);
            restart();
            check(at || (!one && !single()), "copy %d is broken and nothing fails: both again", copy + 1);
            check(one || !single(), "copy %d is broken, from %u on, %u, kind %u: one copy and it wasn't said", copy + 1, at, all, kind);
            check(!all || at != 1 || one, "nothing could be written and it wasn't said");
            kept += !one; told += one;
            check(opens("password", "password", NEXT), "copy %d is broken, from %u on, %u, kind %u: after a restart", copy + 1, at, all, kind);
        }
        start[copy * 16384 + 4100] ^= 1;
    }
    plan(~0u, ~0u, 0);
    start[4100] ^= 1;
    plan(~0u, ~0u, 0);
    file_how = O_RDONLY;
    check(opens("password", "password", NEXT) && said_one(), "one copy, and it can only be read: %s", ans);
    file_how = O_RDWR;
    start[4100] ^= 1;
    printf("  opening one with a broken copy: both again %d, still one and said %d\n", kept, told);
    check(kept && told, "both were seen");
}

int main(void) {
    char home[] = "/var/tmp/lordos-safe-fail-XXXXXX";
    if (!mkdtemp(home)) return 1;
    setenv("HOME", home, 1);
    unsetenv("DBUS_SESSION_BUS_ADDRESS");
    unsetenv("XDG_RUNTIME_DIR");
    snprintf(safe, sizeof safe, "%s/Papers.safe", home);
    snprintf(after, sizeof after, "%s/After.safe", home);
    signal(SIGPIPE, SIG_IGN);
    signal(SIGCHLD, SIG_IGN);
    if (!vc_available()) { printf("safe-vault-fail: skipped: needs build/failing/lord-vault\n"); return 77; }
    vc_set_safe_hook(on_safe);
    keys[0] = (Key){ NULL, K1, 0, NULL };
    nkeys = 1;
    make();
    opening();
    int ones[CHANGES] = { 0 };
    int runs = 0, told[CHANGES][5] = { { 0 } };    /* done; done and something left; the new recovery key not known; not known; nothing changed */
    for (int c = 0; c < CHANGES; c++) {
        unsigned last = 0;
        for (unsigned at = 0; at <= last; at++) for (unsigned len = 1; len <= (at ? 3u : 1u); len++) for (unsigned kind = 0; kind < (at ? 3u : 1u); kind++) {
            if (at > 10 && at + 2 < last && (len == 2 || kind)) continue;      /* the old area being cleared: many writes that are all the same */
            if (c == ADD_PASSWORD && at && (len == 2 || kind)) continue;       /* the same writes as a key's, and each one costs a second */
            plan(at ? at : ~0u, at ? len == 3 ? ~0u : at + len - 1 : ~0u, kind);
            const char *e = c == ADD_KEY ? req(0, "\"op\":\"safe-add\",\"kind\":\"key\",\"key\":true,\"proof\":\"recovery\",\"proofRecovery\":\"" OLD "\"")
                          : c == ADD_PASSWORD ? req(0, "\"op\":\"safe-add\",\"kind\":\"password\",\"password\":\"the third one\",\"proof\":\"recovery\",\"proofRecovery\":\"" OLD "\"")
                          : c == REMOVE ? req(0, "\"op\":\"safe-remove\",\"slot\":0,\"proof\":\"recovery\",\"proofRecovery\":\"" OLD "\"")
                          : req(0, "\"op\":\"safe-recovery\",\"proof\":\"recovery\",\"proofRecovery\":\"" OLD "\"");
            char said[32], left[16], code[64], what[200];
            const char *l = json_str(doc.root, "left"), *r = json_str(doc.root, "recovery");
            snprintf(said, sizeof said, "%s", e); snprintf(left, sizeof left, "%s", l ? l : ""); snprintf(code, sizeof code, "%s", r ? r : "");
            const int one = said_one(), ok = !strcmp(said, "ok"), unsure = !strcmp(said, "unsure"), ways = ok ? count() : -1;
            if (!at) { last = steps_taken(); check(ok && !left[0], "%s, nothing fails: %s", names[c], ans); }
            snprintf(what, sizeof what, "%s, %u of %u fails, %u, kind %u: %s, left %s", names[c], at, last, len, kind, said, left[0] ? left : "-");
            check(ok || unsure || !strcmp(said, "failed"), "%s", what);
            runs++;
            told[c][ok ? !left[0] ? 0 : strcmp(left, "unsure") ? 1 : 2 : unsure ? 3 : 4]++;
            restart();
            const int alone = single();
            check(alone >= 0 && (ok || !one), "%s: one %d, on the disk %d", what, one, alone);
            check(!ok || one || left[0] || !alone, "%s: the disk has one copy of the header, and it wasn't said", what);
            ones[c] += one;
            /* the ways that are no part of the change */
            check(opens("password", "password", NEXT), "%s: the other password", what);
            if (c != RECOVERY) check(opens("recovery", "recovery", OLD), "%s: the recovery key", what);
            if (c != REMOVE) check(opens("password", "password", PW), "%s: the first password", what);
            /* what was added opens it, or doesn't, as was said */
            if (c == ADD_KEY && !unsure) check(opens("key", NULL, NULL) == ok, "%s: the security key", what);
            if (c == ADD_PASSWORD && !unsure) check(opens("password", "password", "the third one") == ok, "%s: the third password", what);
            if (c == REMOVE && !unsure) check(opens("password", "password", PW) == !ok, "%s: the one that was removed", what);
            if (c == RECOVERY) {
                const int fresh = code[0] && opens("recovery", "recovery", code), old = opens("recovery", "recovery", OLD);
                check(!unsure, "%s: a key that may be there was not shown", what);
                check(fresh || old, "%s: no recovery key", what);
                check(ok ? code[0] && (!strcmp(left, "unsure") ? old : fresh && (!strcmp(left, "old") || !old)) : old && !code[0], "%s: new %d, old %d", what, fresh, old);
            }
            /* no way is there that nobody was told of */
            check(!strcmp(req(0, "\"op\":\"safe-info\""), "ok") && (unsure || !strcmp(left, "unsure") || !strcmp(left, "old") || count() == (ok ? ways : 3)), "%s: %s", what, ans);
        }
        check(ones[c] > 0, "%s: one copy was seen", names[c]);
        printf("  %s: %u writes and syncs. done %d, done with something left %d, new key not known %d, not known %d, nothing changed %d\n", names[c], last, told[c][0], told[c][1],
               told[c][2], told[c][3], told[c][4]);
        check(told[c][0] && told[c][4] && told[c][c == RECOVERY ? 2 : 3] && (c < REMOVE || told[c][1]), "%s: every answer was seen", names[c]);
    }
    printf("safe-vault-fail: %d changes on a disk that fails, %d checks, %d failed\n", runs, total, fails);
    vc_lock_all("logout");
    char cmd[80];
    snprintf(cmd, sizeof cmd, "find '%s' -depth -delete", home);
    if (system(cmd)) { /* a leftover in /var/tmp */ }
    return fails != 0;
}
