/* sigwho_test.c — the sender of a signal, for the log (src/sigwho.c): signal names, the cleaning of /proc's bytes,
 * the line (and its cut at the buffer's size), and a real read of this process's own comm and cmdline. */
#include "sigwho.h"

#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    CHECK(!strcmp(sigwho_name(SIGHUP), "SIGHUP") && !strcmp(sigwho_name(SIGTERM), "SIGTERM") &&
          !strcmp(sigwho_name(SIGUSR1), "SIGUSR1") && !strcmp(sigwho_name(SIGALRM), "SIGALRM"), "names");
    CHECK(!strcmp(sigwho_name(SIGRTMIN + 7), "signal"), "a signal without a name");

    char out[64];
    sigwho_clean("pkill\0-HUP\0lord\0", 16, out, sizeof out);
    CHECK(!strcmp(out, "pkill -HUP lord"), "cmdline: NULs become spaces, the last one goes (%s)", out);
    sigwho_clean("bash\n", 5, out, sizeof out);
    CHECK(!strcmp(out, "bash"), "comm: the newline goes (%s)", out);
    sigwho_clean("a\"b\\c\x1b[31m\xc3\xa9", 12, out, sizeof out);
    CHECK(!strcmp(out, "a?b?c?[31m??"), "quotes, backslashes, controls and non-ASCII become '?' (%s)", out);
    sigwho_clean("abcdefgh", 8, out, 4);
    CHECK(!strcmp(out, "abc"), "cut at the buffer (%s)", out);

    char line[256];
    size_t n = sigwho_format(line, sizeof line, 77, SIGHUP, 123, 1000, "pkill", "pkill -HUP lord", "ending the session");
    CHECK(!strcmp(line, "lord-server[77]: SIGHUP from pid 123 (uid 1000, \"pkill\", \"pkill -HUP lord\"): ending the session\n") &&
          n == strlen(line), "the line (%s)", line);
    sigwho_format(line, sizeof line, 77, SIGTERM, 0, 0, "", "", "ending the session");
    CHECK(!strcmp(line, "lord-server[77]: SIGTERM from the kernel: ending the session\n"), "no sender (%s)", line);
    sigwho_format(line, sizeof line, 77, SIGQUIT, 9, 0, "", "", "x");
    CHECK(strstr(line, "(uid 0, \"?\", \"?\")") != NULL, "a sender already gone (%s)", line);
    char small[24];
    n = sigwho_format(small, sizeof small, 77, SIGHUP, 123, 1000, "pkill", "pkill -HUP lord", "ending the session");
    CHECK(n == sizeof small - 1 && small[n - 1] == '\n' && small[n] == 0, "cut, and still one line (%s)", small);
    CHECK(sigwho_format(small, 1, 1, SIGHUP, 1, 1, "", "", "") == 0 && small[0] == 0, "a buffer of 1");

    char ws[64];
    sigwho_status(0, ws, sizeof ws);
    CHECK(!strcmp(ws, "exit status 0"), "status: exit 0 (%s)", ws);
    sigwho_status(3 << 8, ws, sizeof ws);
    CHECK(!strcmp(ws, "exit status 3"), "status: exit 3 (%s)", ws);
    sigwho_status(SIGKILL, ws, sizeof ws);
    CHECK(!strcmp(ws, "killed by SIGKILL (signal 9)"), "status: SIGKILL (%s)", ws);
    sigwho_status(SIGSEGV | 0x80, ws, sizeof ws);
    CHECK(!strcmp(ws, "killed by SIGSEGV (signal 11, core dumped)"), "status: a core (%s)", ws);
    CHECK(sigwho_status(SIGKILL, ws, 8) == 7 && !strcmp(ws, "killed "), "status: cut (%s)", ws);
    /* a real child, for the status the kernel gives */
    pid_t c = fork();
    if (c == 0) { raise(SIGTERM); _exit(9); }
    int st = 0;
    while (waitpid(c, &st, 0) < 0) {}
    sigwho_status(st, ws, sizeof ws);
    CHECK(!strcmp(ws, "killed by SIGTERM (signal 15)"), "status: a real child (%s)", ws);

    prctl(PR_SET_NAME, "sigwho-probe");
    char comm[SIGWHO_COMM], cmd[SIGWHO_CMD];
    sigwho_read((int)getpid(), comm, cmd);
    CHECK(!strcmp(comm, "sigwho-probe"), "this process's comm (%s)", comm);
    CHECK(strstr(cmd, "sigwho-test") != NULL, "this process's cmdline (%s)", cmd);
    sigwho_read(0, comm, cmd);
    CHECK(!comm[0] && !cmd[0], "pid 0 (the kernel): nothing");
    sigwho_read(-5, comm, cmd);
    CHECK(!comm[0] && !cmd[0], "a negative pid: nothing");

    printf("sigwho-test: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
