/* termdup.h — Duplicate Connection in the Terminal (0.8.9.6.4, docs/TERMINAL.md "Duplicate Connection"): a new tab on
 * the server a tab's ssh is connected to. What it opens comes only from what lord-server knows about that tab:
 *   - the ssh it runs in its foreground (the pane's foreground process group, its /proc exe must be an ssh and its
 *     /proc cmdline gives user, host and port, as Passwords in the Terminal reads them: tcap_target), never from JS
 *     or from the terminal's output;
 *   - that ssh's own control socket (the shell integration's ControlPath in $XDG_RUNTIME_DIR/lordos-term/ssh, named
 *     <%C>-<pid of a shell of that tab>, whose master's pid is the foreground ssh), or the socket a duplicated tab's
 *     ssh was given with -S.
 * The line is typed into the new tab's login shell by lord-server (term_set_app_line, as a terminal app's line): with
 * a live master `ssh -S <socket> -o ControlMaster=no [-p port] [-l user] -- host` rides the connection already made
 * (no password, code or host key asked again); without one `ssh [-p port] [-l user] -- host` signs in again (the shell
 * integration then makes it a master of its own). Every word is checked against a closed set of characters, so the
 * line needs no quoting in bash, zsh or fish. Nothing here runs a program or opens a channel. */
#ifndef LORD_TERMDUP_H
#define LORD_TERMDUP_H

#include <stddef.h>
#include <sys/types.h>

#define TERMDUP_LINE_MAX 512

typedef struct TermDup {
    char host[128], user[64], port[8];
    char sock[108];                 /* the live master's control socket, "" when there is none */
    pid_t master;                   /* its pid (MUX_S_ALIVE), 0 when there is none */
} TermDup;

/* The words that may be typed (pure; tests/termdup_test.c). */
int termdup_host_ok(const char *h);          /* [A-Za-z0-9._:-], 1..127 bytes, not starting with '-' */
int termdup_user_ok(const char *u);          /* "" or [A-Za-z0-9._-], at most 63 bytes, not starting with '-' */
int termdup_port_ok(const char *p);          /* "" or 1..65535 in digits */
/* "" or an absolute path in dir (the masters' folder) whose name is the shell integration's (sshmux_name_ok), made of
 * [A-Za-z0-9._/-] only, shorter than a socket address */
int termdup_sock_ok(const char *sock, const char *dir);

/* The line for d (pure): -1 with nothing in line when a word fails its check or the line doesn't fit. */
int termdup_line(const TermDup *d, const char *dir, char *line, size_t n);

/* The ssh run by process group fg in a tab whose login shell is shell, and its live master in dir (each socket asked
 * with a timeout of timeout_ms; at most 4 are asked). 0 when fg is an ssh with a host that may be typed (d->sock is
 * "" when no master answered); -1 otherwise. Blocks for the masters' answers. */
int termdup_find(pid_t shell, pid_t fg, const char *dir, int timeout_ms, TermDup *d);

#endif
