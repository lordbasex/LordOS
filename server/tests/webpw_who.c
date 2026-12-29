/* webpw_who.c — programs of the same account that aren't a browser at the connector's socket, and a program that made a socket of
 * its own there. The real check of who is calling (src/webpw/wppeer.c, built to take files that aren't root's, as a build folder's are)
 * and the real lord-pwproxy. What passes needs a browser of the system: that is the VM's run (tools/vm/e2e/passwords-browser). */
#include "../src/webpw/wppeer.h"
#include "../src/webpw/wpwire.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <sched.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ptrace.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

static int n, bad;
#define OK(what, c) do { n++; if (!(c)) { bad++; printf("✗ %s (line %d)\n", what, __LINE__); } } while (0)

static char dir[80], proxy[PATH_MAX], real[PATH_MAX], copy[PATH_MAX];     /* proxy: the build that asks nobody who it talks to; real: the one that ships */
static int lfd, in[2], out[2];

static void plain_client(void) {
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    snprintf(a.sun_path, sizeof a.sun_path, "%s/" WP_SOCK, dir);
    int s = socket(AF_UNIX, SOCK_SEQPACKET, 0);
    char b[64];
    if (!connect(s, (struct sockaddr *)&a, sizeof a) && recv(s, b, sizeof b, 0) < 0) _exit(1);
    _exit(0);
}

enum { PLAIN, PROXY, REAL, COPY, TRACED, INSIDE, CHAIN };
static pid_t start(int how) {
    if (pipe2(in, O_CLOEXEC) || pipe2(out, O_CLOEXEC)) exit(2);
    fflush(stdout);
    pid_t p = fork();
    if (p) { close(in[0]); close(out[1]); return p; }
    dup2(in[0], 0);
    dup2(out[1], 1);
    if (how == PLAIN) plain_client();
    if (how == TRACED) ptrace(PTRACE_TRACEME, 0, NULL, NULL);
    if (how == INSIDE && unshare(CLONE_NEWUSER | CLONE_NEWNS)) _exit(9);
    if (how == CHAIN) {                     /* a browser's own way of calling it, from a shell */
        execl("/bin/sh", "sh", "-c", "\"$0\" /x/org.lordos.passwords.json passwords@lordos.org; true", proxy, NULL);
        _exit(9);
    }
    execl(how == COPY ? copy : how == REAL ? real : proxy, "lord-pwproxy", "/x/org.lordos.passwords.json", "passwords@lordos.org", NULL);
    _exit(9);
}

/* one client: what the check says, and what the client got to say afterwards (must be nothing) */
static const char *look(int how, const char **why) {
    pid_t p = start(how);
    int st;
    if (how == TRACED) { waitpid(p, &st, 0); ptrace(PTRACE_CONT, p, NULL, NULL); }
    struct pollfd f = { lfd, POLLIN, 0 };
    *why = "nobody came";
    const char *r = NULL;
    if (poll(&f, 1, 5000) > 0) {
        int c = accept4(lfd, NULL, NULL, SOCK_CLOEXEC);
        r = wppeer_browser(c, why);
        close(c);
    }
    kill(p, SIGKILL);
    while (waitpid(p, &st, 0) < 0 && errno == EINTR) { }
    close(in[1]);
    close(out[0]);
    if (getenv("WEBPW_WHO_SAY")) printf("  %d: %s\n", how, r ? r : *why);
    return r;
}

int main(void) {
    const char *why;
    signal(SIGPIPE, SIG_IGN);
    ssize_t l = readlink("/proc/self/exe", proxy, sizeof proxy - 32);
    if (l <= 0) return 2;
    proxy[l] = 0;
    strcpy(strrchr(proxy, '/') + 1, "lord-pwproxy");
    snprintf(real, sizeof real, "%.*s/../lord-pwproxy", (int)(strrchr(proxy, '/') - proxy), proxy);
    const char *tmp = getenv("LORD_TEST_TMP");
    snprintf(dir, sizeof dir, "%s/webpw-who-XXXXXX", tmp ? tmp : "/tmp");
    if (!mkdtemp(dir)) return 2;
    setenv("XDG_RUNTIME_DIR", dir, 1);
    snprintf(copy, sizeof copy, "%s/lord-pwproxy", dir);
    char c[2 * PATH_MAX + 32];
    snprintf(c, sizeof c, "cp '%s' '%s'", proxy, copy);
    if (system(c)) { printf("webpw-who: skipped: needs build/lord-pwproxy\n"); return 77; }
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    snprintf(a.sun_path, sizeof a.sun_path, "%s/" WP_SOCK, dir);
    lfd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    if (bind(lfd, (struct sockaddr *)&a, sizeof a) || listen(lfd, 8)) return 2;

    OK("any program", !look(PLAIN, &why) && !strcmp(why, "not the connector's program, or already gone"));
    OK("a copy of the connector", !look(COPY, &why) && !strcmp(why, "not the connector's program, or already gone"));
    OK("the connector, started by a program that isn't a browser", !look(PROXY, &why) && !strcmp(why, "started by no browser of the system"));
    OK("the same through a shell, with the arguments a browser gives", !look(CHAIN, &why) && !strcmp(why, "started by no browser of the system"));
    OK("the connector, traced", !look(TRACED, &why) && !strcmp(why, "a program that is being traced"));
    int st;
    pid_t t = fork();
    if (!t) _exit(unshare(CLONE_NEWUSER | CLONE_NEWNS) != 0);
    waitpid(t, &st, 0);
    if (!WEXITSTATUS(st)) OK("the connector, in a sandbox", !look(INSIDE, &why) && strstr(why, "in a sandbox"));
    else printf("  (no user namespaces here: that one isn't tried)\n");
    int sp[2];
    if (!socketpair(AF_UNIX, SOCK_SEQPACKET, 0, sp)) { OK("this program itself", !wppeer_browser(sp[0], &why)); close(sp[0]); close(sp[1]); }

    /* what it passes on: one message, whole or not at all */
    for (int k = 0; k < 3; k++) {
        static char big[WP_ANSWER + 9], back[WP_ANSWER + 200];
        static const size_t len[] = { 9, WP_ANSWER, WP_ANSWER + 1 };
        pid_t p = start(PROXY);
        uint32_t l = 2, got = 0;
        if (write(in[1], &l, 4) != 4 || write(in[1], "{}", 2) != 2) OK("written", 0);
        int s = accept4(lfd, NULL, NULL, SOCK_CLOEXEC);
        send(s, WP_GO, sizeof WP_GO - 1, MSG_NOSIGNAL);
        OK("the question", recv(s, back, sizeof back, 0) == 2);
        memset(big, 'a' + k, sizeof big);
        OK("sent", send(s, big, len[k], MSG_NOSIGNAL) == (ssize_t)len[k] && (k || send(s, "segunda", 7, MSG_NOSIGNAL) == 7));
        for (ssize_t r; (r = read(out[0], back + got, sizeof back - got)) > 0;) got += (uint32_t)r;
        memcpy(&l, back, 4);
        if (k < 2) OK("one answer, whole", got == 4 + len[k] && l == len[k] && !memcmp(back + 4, big, len[k]));
        else OK("one that is too long, not in part", got == 4 + 21 && !memcmp(back + 4, "{\"error\":\"no-lordos\"}", 21));
        waitpid(p, &st, 0);
        close(in[1]); close(out[0]); close(s);
    }

    /* and the other way round: this program is of the account and stands where lord-server should be, but not in the session's own
     * control group. It even says "go". The connector must not hand it the question, which has a password in it */
    pid_t p = start(REAL);
    static const char q[] = "{\"v\":2,\"op\":\"save\",\"password\":\"canario\"}";
    uint32_t len = sizeof q - 1;
    if (write(in[1], &len, 4) != 4 || write(in[1], q, len) != (ssize_t)len) OK("written", 0);
    int s = accept4(lfd, NULL, NULL, SOCK_CLOEXEC);
    send(s, WP_GO, sizeof WP_GO - 1, MSG_NOSIGNAL);
    char b[256] = "";
    ssize_t r = recv(s, b, sizeof b, 0);
    OK("a socket that isn't the session's gets nothing", r <= 0);
    close(s);
    r = read(out[0], b, sizeof b - 1);
    b[r > 0 ? r : 0] = 0;
    OK("and the browser is told LordOS isn't there", r > 4 && !memcmp(b + 4, "{\"error\":\"no-lordos\"}", 21));
    waitpid(p, &st, 0);
    close(in[1]); close(out[0]);
    close(lfd);
    unlink(a.sun_path);
    p = start(REAL);
    r = read(out[0], b, sizeof b - 1);
    OK("no socket at all", r > 4 && !memcmp(b + 4, "{\"error\":\"no-lordos\"}", 21));
    waitpid(p, &st, 0);
    unlink(copy);
    rmdir(dir);
    printf("webpw-who: %d checks, %d failed\n", n, bad);
    return bad != 0;
}
