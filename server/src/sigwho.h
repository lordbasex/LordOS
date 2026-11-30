/* sigwho.h — who sent lord-server a signal, for the log (main.c). A session that ends must always say why: a signal
 * line names the signal, the sender's pid and uid, and the sender's /proc/<pid>/comm and cmdline, read as soon as the
 * signal arrives (before the sender can exit). Everything here is async-signal-safe (open, read, close; no stdio, no
 * allocation), so the signal handlers use it too. */
#ifndef LORD_SIGWHO_H
#define LORD_SIGWHO_H

#include <stddef.h>

#define SIGWHO_COMM 32
#define SIGWHO_CMD  200

/* "SIGHUP", "SIGTERM", …; "signal" for one without a name here */
const char *sigwho_name(int sig);

/* The sender's comm and cmdline (NULs between the arguments become spaces, bytes outside printable ASCII and '"' or
 * '\' become '?', cut at the buffer's size). "" when /proc has nothing (it exited, the kernel sent it: pid 0). */
void sigwho_read(int pid, char comm[SIGWHO_COMM], char cmd[SIGWHO_CMD]);

/* Only the cleaning part of sigwho_read, for a raw /proc buffer of len bytes (tests). */
void sigwho_clean(const char *in, size_t len, char *out, size_t n);

/* "lord-server[self]: SIGHUP from pid 123 (uid 1000, \"pkill\", \"pkill -HUP lord\"): <what>\n" into out, never more
 * than n bytes (n > 0); its length. */
size_t sigwho_format(char *out, size_t n, int self, int sig, int pid, unsigned uid, const char *comm, const char *cmd,
                     const char *what);

/* How a process ended, from waitpid's status: "exit status 0", "killed by SIGKILL (signal 9)", "killed by SIGSEGV
 * (signal 11, core dumped)" (lord-sessiond's line for a session, remote/sess.c). Its length. */
size_t sigwho_status(int wstatus, char *out, size_t n);

#endif
