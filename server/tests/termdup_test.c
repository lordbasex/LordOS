/* termdup_test.c — Duplicate Connection's line (term/termdup.c): every word checked, nothing a shell would expand,
 * and termdup_find on processes that are not a real ssh. With arguments it is the e2e's probe (tests/termdup_e2e.sh):
 *   termdup-test find <shell pid> <foreground pid> <masters' folder>
 * prints "mux=<0|1>" and the line, or "none". */
#include "../src/term/termdup.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static void fill(TermDup *d, const char *host, const char *user, const char *port, const char *sock) {
    memset(d, 0, sizeof *d);
    snprintf(d->host, sizeof d->host, "%s", host);
    snprintf(d->user, sizeof d->user, "%s", user);
    snprintf(d->port, sizeof d->port, "%s", port);
    snprintf(d->sock, sizeof d->sock, "%s", sock);
}

static int line_of(const char *host, const char *user, const char *port, const char *sock, char *out, size_t n) {
    TermDup d;
    fill(&d, host, user, port, sock);
    return termdup_line(&d, "/run/user/1000/lordos-term/ssh", out, n);
}

static void words(void) {
    CHECK(termdup_host_ok("54.233.249.31"));
    CHECK(termdup_host_ok("kamailio.example.org"));
    CHECK(termdup_host_ok("fe80::1"));
    CHECK(termdup_host_ok("my_host-2"));
    CHECK(!termdup_host_ok(""));
    CHECK(!termdup_host_ok("-oProxyCommand=x"));
    CHECK(!termdup_host_ok("host;rm"));
    CHECK(!termdup_host_ok("host name"));
    CHECK(!termdup_host_ok("$(id)"));
    CHECK(!termdup_host_ok("`id`"));
    CHECK(!termdup_host_ok("[::1]"));                  /* a glob in bash and zsh */
    CHECK(!termdup_host_ok("fe80::1%eth0"));
    CHECK(!termdup_host_ok("a\nb"));
    char big[200];
    memset(big, 'a', sizeof big - 1);
    big[sizeof big - 1] = 0;
    CHECK(!termdup_host_ok(big));
    CHECK(termdup_user_ok(""));
    CHECK(termdup_user_ok("root"));
    CHECK(termdup_user_ok("fede.p_1"));
    CHECK(!termdup_user_ok("-l"));
    CHECK(!termdup_user_ok("a@b"));
    CHECK(!termdup_user_ok("a'b"));
    CHECK(termdup_port_ok(""));
    CHECK(termdup_port_ok("22"));
    CHECK(termdup_port_ok("65535"));
    CHECK(!termdup_port_ok("0"));
    CHECK(!termdup_port_ok("022"));
    CHECK(!termdup_port_ok("65536"));
    CHECK(!termdup_port_ok("22x"));
    const char *dir = "/run/user/1000/lordos-term/ssh";
    CHECK(termdup_sock_ok("", dir));
    CHECK(termdup_sock_ok("/run/user/1000/lordos-term/ssh/0123456789abcdef0123-4242", dir));
    CHECK(!termdup_sock_ok("/run/user/1000/lordos-term/ssh/../ssh/0123456789abcdef0123-4242", dir));
    CHECK(!termdup_sock_ok("/tmp/0123456789abcdef0123-4242", dir));
    CHECK(!termdup_sock_ok("/run/user/1000/lordos-term/ssh/notours", dir));
    CHECK(!termdup_sock_ok("/run/user/1000/lordos-term/sshx/0123456789abcdef0123-4242", dir));
    CHECK(!termdup_sock_ok("/run/user/1000/lordos-term/ssh/0123456789abcdef0123-4242", NULL));
    CHECK(!termdup_sock_ok("/run/user/1000/lordos-term/ssh/0123456789abcdef0123-4242", "relative"));
}

static void lines(void) {
    char l[TERMDUP_LINE_MAX];
    CHECK(!line_of("54.233.249.31", "root", "2222", "/run/user/1000/lordos-term/ssh/0123456789abcdef0123-4242", l, sizeof l));
    CHECK(!strcmp(l, "ssh -S /run/user/1000/lordos-term/ssh/0123456789abcdef0123-4242 -o ControlMaster=no -p 2222 -l root -- 54.233.249.31"));
    CHECK(!line_of("kamailio", "", "", "", l, sizeof l));
    CHECK(!strcmp(l, "ssh -- kamailio"));
    CHECK(!line_of("10.0.0.5", "fede", "", "", l, sizeof l));
    CHECK(!strcmp(l, "ssh -l fede -- 10.0.0.5"));
    /* a word that fails its check: no line at all */
    CHECK(line_of("host;id", "", "", "", l, sizeof l) && !l[0]);
    CHECK(line_of("host", "x y", "", "", l, sizeof l) && !l[0]);
    CHECK(line_of("host", "", "99999", "", l, sizeof l) && !l[0]);
    CHECK(line_of("host", "", "", "/tmp/0123456789abcdef0123-4242", l, sizeof l) && !l[0]);
    /* too small a buffer: nothing */
    char small[12];
    CHECK(line_of("54.233.249.31", "root", "22", "", small, sizeof small) && !small[0]);
    CHECK(termdup_line(NULL, "/x", l, sizeof l) && !l[0]);
    /* nothing a shell expands or splits: only these characters, words separated by one space */
    CHECK(!line_of("a.b-c:d_e", "u.v_w-x", "1", "/run/user/1000/lordos-term/ssh/0123456789abcdef0123-1", l, sizeof l));
    for (const char *p = l; *p; p++)
        CHECK((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || strchr(" ._:/=-", *p));
}

/* a process that is not ssh (sleep), and the shell's own pid: never a target */
static void not_ssh(void) {
    pid_t p = fork();
    if (p == 0) { execl("/bin/sleep", "ssh", "5", (char *)NULL); _exit(127); }
    usleep(100000);
    TermDup d;
    CHECK(termdup_find(getpid(), p, NULL, 100, &d) == -1);     /* argv[0] says ssh, the executable is sleep */
    CHECK(termdup_find(getpid(), getpid(), NULL, 100, &d) == -1);
    CHECK(termdup_find(0, p, NULL, 100, &d) == -1);
    CHECK(termdup_find(getpid(), -1, NULL, 100, &d) == -1);
    kill(p, SIGKILL);
    waitpid(p, NULL, 0);
}

int main(int argc, char **argv) {
    if (argc == 5 && !strcmp(argv[1], "find")) {
        TermDup d;
        char l[TERMDUP_LINE_MAX];
        if (termdup_find((pid_t)atoi(argv[2]), (pid_t)atoi(argv[3]), argv[4], 1000, &d) || termdup_line(&d, argv[4], l, sizeof l)) {
            puts("none");
            return 0;
        }
        printf("mux=%d\n%s\n", d.sock[0] ? 1 : 0, l);
        return 0;
    }
    words();
    lines();
    not_ssh();
    if (fails) { fprintf(stderr, "termdup-test: %d failed\n", fails); return 1; }
    puts("termdup-test: ok");
    return 0;
}
