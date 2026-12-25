/* fileshare_cli.c — the fileshare-* actions alone, as root on a test machine: the real code, the real unit and the real
 * Samba, without a session. A tool, not part of make test (tests/fileshare_vm.sh uses it).
 *   fileshare-cli <user> <action> [argument]        \n in the argument is a line break; "-": from standard input
 *   fileshare-cli <user> user-gone <uid> <name>     what user-del and user-add call                                */
#include "../src/share/shserved.h"
#include "../src/share/fileshare_admin.h"

#include <fcntl.h>
#include <pwd.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

void admin_say(const char *kind, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    printf("%s ", kind);
    vprintf(fmt, ap);
    printf("\n");
    va_end(ap);
}

int admin_run(const char *const argv[]) {
    int st = 0;
    fflush(stdout);
    pid_t p = fork();
    if (!p) { execv(argv[0], (char *const *)argv); _exit(127); }
    waitpid(p, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : 128;
}
int admin_run_quiet(const char *const argv[]) {
    int st = 0;
    pid_t p = fork();
    if (!p) { int n = open("/dev/null", O_RDWR); dup2(n, 1); dup2(n, 2); execv(argv[0], (char *const *)argv); _exit(127); }
    waitpid(p, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : 128;
}
/* only what users_admin.c needs to link */
int admin_run_input(const char *const argv[], const char *input) { (void)argv; (void)input; return 127; }
int admin_run_capture(const char *const argv[], char *out, size_t cap) {
    int st = 0, o[2];
    if (pipe2(o, O_CLOEXEC)) return -1;
    pid_t p = fork();
    if (!p) { dup2(o[1], 1); execv(argv[0], (char *const *)argv); _exit(127); }
    close(o[1]);
    size_t n = 0;
    for (ssize_t r; n + 1 < cap && (r = read(o[0], out + n, cap - 1 - n)) > 0;) n += (size_t)r;
    out[n] = 0;
    close(o[0]);
    waitpid(p, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : 128;
}
int net_ssid_text(const unsigned char *raw, size_t len, char *out, size_t n) { snprintf(out, n, "%.*s", (int)len, (const char *)raw); return 1; }
int droid_user_gone(uid_t uid) { (void)uid; return 0; }

int main(int argc, char **argv) {
    static const struct { const char *name; void (*fn)(const AdminReq *, const char *, size_t); int flags; } t[] = {
#define A_FORK 1
        FILESHARE_ADMIN_ACTIONS
    };
    if (argc == 3 && !strcmp(argv[1], "served")) { puts(sh_dir_served(argv[2]) ? "yes" : "no"); return 0; }     /* as anybody */
    if (argc == 3 && !strcmp(argv[1], "holds")) { puts(sh_tree_served(argv[2], 1) ? "yes" : "no"); return 0; }     /* what Backups asks of its folder (bk_dest_shared) */
    if (argc == 5 && !strcmp(argv[2], "user-gone")) return fileshare_user_gone((uid_t)atoi(argv[3]), argv[4]) ? 1 : 0;
    struct passwd *pw = argc >= 3 ? getpwnam(argv[1]) : NULL;
    if (!pw) return 2;
    AdminReq r = { .id = 1, .user = strdup(pw->pw_name), .home = strdup(pw->pw_dir), .uid = pw->pw_uid, .gid = pw->pw_gid, .admin = 1 };
    static char arg[ADMIN_ARG_MAX];
    size_t n = 0;
    if (argc > 3 && !strcmp(argv[3], "-")) n = fread(arg, 1, sizeof arg - 1, stdin);
    else if (argc > 3) for (const char *p = argv[3]; *p && n < sizeof arg - 1; p++) { if (p[0] == '\\' && p[1] == 'n') { arg[n++] = '\n'; p++; } else arg[n++] = *p; }
    for (size_t i = 0; i < sizeof t / sizeof t[0]; i++) if (!strcmp(t[i].name, argv[2])) { t[i].fn(&r, arg, n); return 0; }
    return 2;
}
