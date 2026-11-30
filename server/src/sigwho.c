/* sigwho.c — who sent lord-server a signal (see sigwho.h). Async-signal-safe throughout. */
#include "sigwho.h"

#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

const char *sigwho_name(int sig) {
    switch (sig) {
    case SIGHUP: return "SIGHUP";
    case SIGINT: return "SIGINT";
    case SIGQUIT: return "SIGQUIT";
    case SIGTRAP: return "SIGTRAP";
    case SIGUSR1: return "SIGUSR1";
    case SIGUSR2: return "SIGUSR2";
    case SIGALRM: return "SIGALRM";
    case SIGTERM: return "SIGTERM";
    case SIGSTKFLT: return "SIGSTKFLT";
    case SIGXFSZ: return "SIGXFSZ";
    case SIGVTALRM: return "SIGVTALRM";
    case SIGPROF: return "SIGPROF";
    case SIGIO: return "SIGIO";
    case SIGPWR: return "SIGPWR";
    case SIGSYS: return "SIGSYS";
    case SIGKILL: return "SIGKILL";
    case SIGSEGV: return "SIGSEGV";
    case SIGBUS: return "SIGBUS";
    case SIGABRT: return "SIGABRT";
    default: return "signal";
    }
}

void sigwho_clean(const char *in, size_t len, char *out, size_t n) {
    if (!n) return;
    while (len && (in[len - 1] == 0 || in[len - 1] == '\n')) len--;     /* cmdline's last NUL, comm's newline */
    size_t o = 0;
    for (size_t i = 0; i < len && o + 1 < n; i++) {
        unsigned char c = (unsigned char)in[i];
        out[o++] = c == 0 ? ' ' : (c < 0x20 || c > 0x7e || c == '"' || c == '\\') ? '?' : (char)c;
    }
    out[o] = 0;
}

static void read_small(int pid, const char *leaf, char *out, size_t n) {
    char p[48] = "/proc/";
    size_t o = 6;
    char d[12];
    int k = 0;
    unsigned v = (unsigned)pid;
    do { d[k++] = (char)('0' + v % 10); v /= 10; } while (v && k < (int)sizeof d);
    while (k) p[o++] = d[--k];
    p[o++] = '/';
    for (const char *s = leaf; *s && o + 1 < sizeof p; s++) p[o++] = *s;
    p[o] = 0;
    out[0] = 0;
    if (pid <= 0) return;
    int fd = open(p, O_RDONLY | O_CLOEXEC | O_NOCTTY);
    if (fd < 0) return;
    char buf[SIGWHO_CMD + SIGWHO_COMM];
    ssize_t r = read(fd, buf, sizeof buf);
    close(fd);
    if (r > 0) sigwho_clean(buf, (size_t)r, out, n);
}

void sigwho_read(int pid, char comm[SIGWHO_COMM], char cmd[SIGWHO_CMD]) {
    read_small(pid, "comm", comm, SIGWHO_COMM);
    read_small(pid, "cmdline", cmd, SIGWHO_CMD);
}

static size_t put(char *b, size_t n, size_t o, const char *s) {
    while (s && *s && o + 1 < n) b[o++] = *s++;
    return o;
}
static size_t put_u(char *b, size_t n, size_t o, unsigned long v) {
    char t[24];
    int k = 0;
    do { t[k++] = (char)('0' + v % 10); v /= 10; } while (v && k < (int)sizeof t);
    while (k && o + 1 < n) b[o++] = t[--k];
    return o;
}

size_t sigwho_format(char *out, size_t n, int self, int sig, int pid, unsigned uid, const char *comm, const char *cmd,
                     const char *what) {
    if (n < 2) { if (n) out[0] = 0; return 0; }
    size_t m = n - 1;                               /* room for the newline: the line is cut before it */
    size_t o = put(out, m, 0, "lord-server[");
    o = put_u(out, m, o, (unsigned long)(self > 0 ? self : 0));
    o = put(out, m, o, "]: ");
    o = put(out, m, o, sigwho_name(sig));
    if (pid > 0) {
        o = put(out, m, o, " from pid ");
        o = put_u(out, m, o, (unsigned long)pid);
        o = put(out, m, o, " (uid ");
        o = put_u(out, m, o, (unsigned long)uid);
        o = put(out, m, o, ", \"");
        o = put(out, m, o, comm && *comm ? comm : "?");
        o = put(out, m, o, "\", \"");
        o = put(out, m, o, cmd && *cmd ? cmd : "?");
        o = put(out, m, o, "\")");
    } else o = put(out, m, o, " from the kernel");
    o = put(out, m, o, ": ");
    o = put(out, m, o, what);
    out[o++] = '\n';
    out[o] = 0;
    return o;
}

size_t sigwho_status(int st, char *out, size_t n) {
    if (!n) return 0;
    size_t m = n, o = 0;
    if (WIFEXITED(st)) {
        o = put(out, m, 0, "exit status ");
        o = put_u(out, m, o, (unsigned long)WEXITSTATUS(st));
    } else if (WIFSIGNALED(st)) {
        o = put(out, m, 0, "killed by ");
        o = put(out, m, o, sigwho_name(WTERMSIG(st)));
        o = put(out, m, o, " (signal ");
        o = put_u(out, m, o, (unsigned long)WTERMSIG(st));
        if (WCOREDUMP(st)) o = put(out, m, o, ", core dumped");
        o = put(out, m, o, ")");
    } else o = put(out, m, 0, "an unknown status");
    out[o] = 0;
    return o;
}
