/* handslog.h — the person's record of what AI agents did through Hands (docs/HANDS.md "The action log"; step 2 of the
 * Hands plan, approved by the maintainer on 2026-12-01).
 *
 * One line per agent call that reached Hands' policy: "<UTC time> <hands_act_line>" (hands.h says what a line may hold:
 * closed words, the target's app id, a control's role and name; never typed text, a value, a path or anything of a place
 * no level opens). Written by lord-server only, as the session user, to
 *
 *     ~/.local/state/lordos/hands/actions.log        (0600, its folder 0700)
 *
 * which outlives Hands being off and the session. A look that was let through (a read, a screenshot) leaves no line: only
 * inputs, refusals, a connection's name and its level do, so an agent can't push them out by reading. Bounded: at HANDSLOG_MAX bytes the file becomes actions.log.1 (the one
 * before it is dropped), so at most twice that is kept. The folder is in fsops_protected and out of fsops_readable: no
 * lord.fs call (Files, the editor, an agent through either) reads, changes or deletes it; the person reads it in Settings
 * → Artificial intelligence → Hands (lord.hands.log, refused to an agent's input), a page no level opens.
 *
 * A small module on purpose: step 4 (the events bus) feeds on the same lines. No allocation on the write path beyond
 * the stack; a failed write is dropped (Hands never blocks on its log) and counted. */
#pragma once
#include <stddef.h>

#define HANDSLOG_MAX   (256 * 1024)
#define HANDSLOG_LINE  600
#define HANDSLOG_DIR   "/.local/state/lordos/hands"

/* the log under `home` (the session user's home); NULL or too long: no log. max 0: HANDSLOG_MAX (tests pass a small one) */
void handslog_open(const char *home, size_t max);
/* the log's folder with every link on its way followed ("" before it is open or when it can't be made): what lord.fs
 * must keep closed when ~/.local or ~/.local/state is a link out of the home (fsops_protect_hands) */
const char *handslog_dir_real(void);
/* the same, once: the first call with a home opens it (lord-server knows its home only after its JS starts) */
void handslog_ensure(const char *home);
/* one line (no newline in it; control bytes are replaced); the time is put before it. 0, or -1 not written */
int  handslog_write(const char *line);
/* the last lines, oldest first, at most `max` of them and `bytes` bytes, from both files: a malloc'd text of lines each
 * ended by '\n' (the caller frees), or NULL when there is none */
char *handslog_tail(int max, size_t bytes);
/* writes that failed since the start */
unsigned long handslog_dropped(void);
/* tests: the time put before each line (NULL: the clock) */
void handslog_clock(long long (*now)(void));
