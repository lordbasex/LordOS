/* pkfield.h — the pure parts of the authentication agent (pkagent.c): the password field, which is
 * never given to JavaScript, the lines polkit's helper writes, and what is shown from a request.
 * No I/O: tests/pkfield_test.c runs all of it. */
#ifndef LORD_HW_PKFIELD_H
#define LORD_HW_PKFIELD_H

#include <stddef.h>

#define PKF_MAX 512

typedef struct {
    char *buf;                  /* PKF_MAX bytes */
    size_t len;
} PkField;

/* Takes a locked page: not swapped, not in a core dump, not inherited by a child. 0 ok. */
int  pkf_open(PkField *f);
void pkf_wipe(PkField *f);      /* wipes what is typed; the page stays */
/* Adds the text of a key (UTF-8). Control characters are refused, and a text that doesn't fit. 1 added. */
int  pkf_add(PkField *f, const char *text);
void pkf_back(PkField *f);      /* removes the last whole character */
size_t pkf_chars(const PkField *f);

typedef enum { PKL_OTHER, PKL_ASK_HIDDEN, PKL_ASK_SHOWN, PKL_ERROR, PKL_INFO, PKL_SUCCESS, PKL_FAILURE } PkLine;
PkLine pk_line_kind(const char *line);

/* Copies text from a request to show it: no control characters and no bidi or invisible format
 * characters that could reorder or hide a command line; invalid UTF-8 is dropped; cut at a whole
 * character. out always ends in NUL. */
void pk_clean(char *out, size_t n, const char *in);

/* Field 22 of a /proc/<pid>/stat text (the comm may contain spaces and parentheses). 0 if malformed. */
unsigned long long pk_stat_start(const char *stat);

/* ---- whom the agent answers for (pkagent.c "registering a process") ---- */

/* What the agent's socket was sent: "<pid>" (lord-pkexec, for its caller: until that request ends) or
 * "keep <pid>" (the launcher's child, for itself just before it becomes the app: for the process's life). Digits only,
 * no sign, no spaces around, pid > 0. 0 ok. */
int pk_parse_ask(const char *msg, unsigned *pid, int *keep);

/* Whether a registration is allowed, from what the kernel says (SO_PEERCRED, /proc): the peer is this user, so is the
 * process; it is the peer itself or (only for lord-pkexec, keep 0) the peer's parent; and the process belongs to this
 * desktop session (in_session: lord-server's cgroup tree, or the user's service manager where some apps move
 * themselves; never a login session such as ssh or a text console). 1 yes. */
int pk_ask_ok(unsigned me, unsigned peer_uid, unsigned proc_uid, unsigned pid, unsigned peer_pid, unsigned peer_ppid,
              int keep, int in_session);

typedef struct {
    unsigned pid;
    unsigned long long start;           /* field 22 of /proc/<pid>/stat: pid and start time are polkit's subject */
    int keep;                           /* 0: lord-pkexec's, ends with its request (or at until_ms) */
    int asks;                           /* lord-pkexec's asks still waiting for their request to end */
    long long until_ms;
} PkReg;

/* The entry for that process (pid and start time), or -1. A request polkitd sends for a subject that is not one of
 * these (or a process that has since been replaced: start 0 or another) is refused. */
int pk_reg_find(const PkReg *r, int n, unsigned pid, unsigned long long start);

#endif
