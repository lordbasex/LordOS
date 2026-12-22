/* share_opts_test.c — share-mount's SMB options without a kernel: share_admin.c built with its fsopen/fsconfig/fsmount
 * calls answered here, so every option it sets is seen. Never noperm (the client keeps enforcing the session user's
 * 0600/0700, so no other local user can use the session's credentials); the guest is the anonymous session first and
 * the server's fixed Guest account second, only after a refusal (GitHub #390); a password is never retried as a guest. */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>

static long fake_syscall(long nr, ...);
#define syscall fake_syscall
#include "../src/lan/share_admin.c"
#undef syscall

void admin_say(const char *kind, const char *fmt, ...) { (void)kind; (void)fmt; }

static int pass, failc;
#define CHECK(c) do { if (c) pass++; else { failc++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

/* every fsconfig key (and value) of every try, tries separated by '|'; the create's answer per try */
static char seen[4096];
static int creates, refuse_first, refuse_all;

static long fake_syscall(long nr, ...) {
    va_list ap;
    va_start(ap, nr);
    long r = 0;
    if (nr == SYS_fsopen) { strcat(seen, "|"); r = 7; }
    else if (nr == SYS_fsconfig) {
        int fd = va_arg(ap, int), cmd = va_arg(ap, int);
        const char *k = va_arg(ap, const char *), *v = va_arg(ap, const char *);
        (void)fd;
        if (cmd == FSCONFIG_CMD_CREATE) {
            creates++;
            if (refuse_all || (refuse_first && creates == 1)) { errno = EACCES; r = -1; }
        } else {
            char one[300];
            snprintf(one, sizeof one, "%s%s%s;", k, cmd == FSCONFIG_SET_STRING ? "=" : "", cmd == FSCONFIG_SET_STRING ? v : "");
            strcat(seen, one);
        }
    } else if (nr == SYS_fsmount) r = 8;
    else if (nr == SYS_move_mount) r = 0;
    va_end(ap);
    return r;
}

static int run(const char *user, const char *password, int first, int all) {
    seen[0] = 0; creates = 0; refuse_first = first; refuse_all = all;
    AdminReq r = { 0 };
    r.uid = 1000; r.gid = 1000;
    ShareReq q = { 0 };
    snprintf(q.addr, sizeof q.addr, "192.168.1.25");
    snprintf(q.share, sizeof q.share, "docs");
    snprintf(q.user, sizeof q.user, "%s", user);
    q.password = password;
    return mount_smb(&r, &q, "/nonexistent");
}

int main(void) {
    /* a password: one try, with the fixed options and never noperm */
    CHECK(run("alex", "pw", 0, 0) == 0 && creates == 1);
    CHECK(strstr(seen, "username=alex;") && strstr(seen, "password=pw;") && strstr(seen, "sec=ntlmssp;"));
    CHECK(strstr(seen, "file_mode=0600;") && strstr(seen, "dir_mode=0700;") && strstr(seen, "uid=1000;") && strstr(seen, "forceuid;"));
    CHECK(!strstr(seen, "noperm"));
    /* a refused password is not tried again as a guest */
    CHECK(run("alex", "bad", 0, 1) == -1 && creates == 1 && !strstr(seen, "Guest"));
    /* a guest the server takes anonymously: one try, no name */
    CHECK(run("", "", 0, 0) == 0 && creates == 1 && !strstr(seen, "username") && !strstr(seen, "password"));
    /* refused anonymously: the Guest account, no password */
    CHECK(run("", "", 1, 0) == 0 && creates == 2);
    const char *second = strchr(seen + 1, '|');
    CHECK(second && !strstr(second, "noperm") && strstr(second, "username=Guest;") && !strstr(second, "password") && strstr(second, "dir_mode=0700;"));
    CHECK(!strstr(seen, "noperm"));
    /* refused both ways: the second refusal is the answer */
    CHECK(run("", "", 0, 1) == -1 && creates == 2 && errno == EACCES);
    printf("share-opts-test: %d passed, %d failed\n", pass, failc);
    return failc ? 1 : 0;
}
