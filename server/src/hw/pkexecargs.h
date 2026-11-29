/* pkexecargs.h — what lord-pkexec (hw/lord_pkexec.c) decides from pkexec's own arguments, with no I/O, so
 * tests/pkfield_test.c runs it. Read the way pkexec itself reads them: its options come first, in any order, and
 * the first argument that isn't one is the program; nothing after it is ever looked at. */
#ifndef LORD_HW_PKEXECARGS_H
#define LORD_HW_PKEXECARGS_H

/* 1: --disable-internal-agent is among pkexec's options (pkexec then never starts its own text prompt). */
int pkx_internal_disabled(int argc, char *const argv[]);

/* 1: lord-pkexec asks LordOS's agent to answer for its caller. From a terminal pkexec's own text prompt answers,
 * unless it was turned off; with no terminal nothing else could (issue #293). */
int pkx_use_agent(int has_tty, int internal_disabled);

#endif
