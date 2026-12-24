/* fstool.h — running a file-system tool on one partition without root's powers (Disks: resize and rename).
 *
 * The closed list of programs that parse the volume they change: ntfsresize, resize2fs, e2fsck, e2label (tune2fs),
 * ntfslabel, fatlabel, exfatlabel; and mkfs.ext4, only on the mapping of a safe that safe-open just made (safe_admin.c), where
 * e2fsck may run too, and resize2fs to cut the free end of one that is closing (safe_grow.c): no other program takes a "dm-N". Each runs in a child the root helper forks, through sandbox_exec_fs_tool()
 * (sec/sandbox.h): uid 65534, group disk, no capabilities, Landlock writes only that partition, seccomp allowlist.
 * The partition comes as fd 3 and the program is given "/proc/self/fd/3", never a path from the caller. */
#ifndef LORD_DISK_FSTOOL_H
#define LORD_DISK_FSTOOL_H

#include <stddef.h>

#define FSTOOL_SANDBOX_FAILED (-2)      /* the contained run could not be set up: nothing ran */
#define FSTOOL_FD_PATH "/proc/self/fd/3"

/* 1 if prog is one of the closed list (exact path). */
int fstool_allowed(const char *prog);
/* Runs prog with args (argv[1..], NULL-terminated; FSTOOL_FD_PATH stands for the partition) on /dev/<part>.
 * input: written to its standard input, then closed (NULL: nothing). Its output (stdout and stderr) goes to cap
 * (0-terminated, cut at capn - 1) and, unless quiet, line by line as LOG "out <line>"; LOG "cmd ..." before and
 * "exit <n>" after. Returns the exit code (128 + signal), FSTOOL_SANDBOX_FAILED, or -1 (bad program, device or fork). */
int fstool_run(const char *prog, const char *const args[], const char *part, const char *input, char *cap, size_t capn, int quiet);

/* LOG "cmd <argv>" for a root-run program, the way fstool_run shows its own. */
void fstool_log_cmd(const char *const argv[]);
/* LOG "out <line>" for each line of text. */
void fstool_log_out(const char *text);

#ifdef RZ_TEST
/* tests only (build/disk-cli -DRZ_TEST): 1 = run the program without the sandbox, to compare */
extern int fstool_test_plain;
/* 1 = any root-owned program, not only the closed list (disk-cli fstool-probe: the sandbox's own test) */
extern int fstool_test_any;
/* > 0: that many ms after the program starts, the helper and then the program are killed (SIGKILL): a power cut in
 * the middle of the tool (RZ_TEST_DIE=2) */
extern int fstool_test_kill_ms;
#endif

#endif
