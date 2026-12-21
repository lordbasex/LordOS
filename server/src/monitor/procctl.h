/* procctl.h — one process of the Monitor's Processes tab (see docs/MONITOR.md, "Process
 * actions"): the protected list, a signal that cannot reach a reused PID, and the details that
 * Get Info shows. Used by lord-server (the user's own processes) and by the root helper's
 * proc-signal / proc-info actions (proc_admin.c, administrators only). Read-only /proc access and
 * one syscall (pidfd_send_signal); nothing is executed. */
#ifndef LORD_PROCCTL_H
#define LORD_PROCCTL_H

#include "monpriv.h"

#define PROC_PID_MAX 4194304            /* the kernel's PID_MAX_LIMIT */

typedef struct {
    int pid, ppid, pgid, sid;
    char state;
    unsigned flags;
    unsigned long long minflt, majflt, utime, stime, start, vsize, rss;   /* start: ticks since boot; rss: pages */
    long prio, nice, threads;
    char comm[64];
} ProcStat;

/* Parses the text of /proc/<pid>/stat. 0 if it is well formed. */
int proc_stat_parse(const char *txt, ProcStat *s);
int proc_stat_read(int pid, ProcStat *s);

/* Why a process may not be stopped from the Monitor, or NULL if it may:
 *   "init"     PID 1 (and anything below it)
 *   "kernel"   a kernel thread
 *   "session"  the session's own lord-server (session_pid)
 *   "system"   another part of LordOS or the desktop: lord-sessiond, lord-netperm, lord-netd,
 *              lord-fand, the helpers (lord-vault, lord-maild, lord-doc, lord-media), the root
 *              helper, any lord-server that is not an isolated app (`--app`), PipeWire,
 *              WirePlumber and the systemd managers.
 * exe may be "" (unreadable); argv1 is the process's second argument or NULL. */
const char *proc_protect_reason(int pid, unsigned flags, const char *comm, const char *exe, const char *argv1, int session_pid);
/* The name the Monitor shows for a process: its comm, except when that name says nothing the command line does not:
 *   "exe"   a program that ran itself through /proc/self/exe (lord-server's network connectors, isolated apps…):
 *           the kernel names it after the link, so argv[0]'s base name ("lord-net-sql") is shown (RC1-10)
 *   15 characters that begin argv[0]'s base name: the kernel cut the name ("lord-net-androi" → "lord-net-android-store")
 * argv0_base: argv[0] after its last '/', or "" (unreadable); used only when it is a plain name (printable, no spaces,
 * shorter than out). Writes a NUL-terminated name to out (outsz > 0). */
void proc_display_name(const char *comm, const char *argv0_base, char *out, size_t outsz);
/* Same, reading argv[0] from /proc/<pid>/cmdline. */
void proc_name_of(int pid, const char *comm, char *out, size_t outsz);
/* Same, reading comm, flags, exe and the command line from /proc. */
const char *proc_protected(int pid, int session_pid);

/* Sends SIGTERM or SIGKILL to pid only if it is still the process that started at `start`
 * (clock ticks after boot, field 22 of stat): pidfd_open, compare the start time, then
 * pidfd_send_signal on that pidfd, so a PID reused in between is never hit. Returns NULL on
 * success or an error code (errcode.h): proc.gone, proc.protected<Reason>, proc.denied,
 * proc.failed. */
const char *proc_signal(int pid, unsigned long long start, int sig, int session_pid);
/* (Sentinela) Also SIGSTOP and SIGCONT through proc_signal; proc_lower gives every thread of pid nice 19 and idle I/O,
 * with the same checks. NULL on success or an error code as above. */
const char *proc_lower(int pid, unsigned long long start, int session_pid);

/* Get Info as JSON for pid, if it still started at `start` ({"pid":…,"gone":true} otherwise).
 * full: also what only the owner or root can read (smaps_rollup, exe, cwd, open files and
 * sockets); without it those fields are null. */
void proc_detail_json(Buf *b, int pid, unsigned long long start, int full, int session_pid);

#endif
