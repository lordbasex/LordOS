/* vmgate.h — the pure decisions behind sharing LordOS's clipboard with a VMware host (vmuser.c, xwm.c; GitHub #76).
 *
 * Nothing here reads a file or makes a system call: vmuser.c gathers the facts (DMI, /proc, stat) and these
 * functions decide, so every rule is tested in tests/vmgate_test.c. See docs/WAYLAND.md, "VMware Tools". */
#ifndef LORD_VMGATE_H
#define LORD_VMGATE_H

#include <stddef.h>
#include <sys/types.h>

#define VMG_WRAPPER  "/usr/bin/vmware-user-suid-wrapper"
#define VMG_VMTOOLSD "/usr/bin/vmtoolsd"
#define VMG_SCOPE    "lordos-vmware-user.scope"

/* /sys/class/dmi/id/sys_vendor's bytes (n of them): 1 only for exactly "VMware, Inc." with at most one final newline. */
int vmg_dmi_vmware(const char *buf, size_t n);

/* A program LordOS may run or trust: a regular file owned by root, not writable by its group or others, executable.
 * mode and uid are its stat's st_mode and st_uid. */
int vmg_root_binary(mode_t mode, uid_t uid);

/* /proc/<pid>/cmdline (n bytes, every argument ends with NUL) of the agent the wrapper starts. 1 only for
 *   <vmtoolsd> -n vmusr [--blockFd <fd>] [--uinputFd <fd>]
 * where <vmtoolsd> is "/usr/bin/vmtoolsd" or "vmtoolsd" and <fd> is 1 to 7 decimal digits: what
 * vmware-user-suid-wrapper (open-vm-tools 12.5) passes, and nothing else, in that order. */
int vmg_cmdline_ok(const char *buf, size_t n);

/* /proc/<pid>/status (n bytes): its parent's pid and the four uids (real, effective, saved, filesystem).
 * 0 if both lines were found and well formed, -1 otherwise. */
typedef struct { long ppid; long uid[4]; } VmgStatus;
int vmg_parse_status(const char *buf, size_t n, VmgStatus *out);

/* What /proc/<pid>/exe says. The agent the setuid wrapper starts is not dumpable, so its exe (and its root, for
 * dndg_pid_sandboxed) can't be read by lord-server: that is VMG_UNREADABLE, never a pass on its own. */
enum { VMG_MATCH, VMG_UNREADABLE, VMG_OTHER };
/* Whether the process is sandboxed (dndg_pid_sandboxed) or that could not be looked at. */
enum { VMG_SB_NO, VMG_SB_UNREADABLE, VMG_SB_YES };

typedef struct {
    int enabled;            /* settings.json "vmwareClipboard" is true (read in C) */
    int guest;              /* DMI says VMware */
    long agent_pid;         /* the process lord-server started (vmuser.c's keeper), 0 if none is alive */
    int status_ok;          /* /proc/<pid>/status was read and parsed into st */
    VmgStatus st;
    long my_uid;            /* lord-server's uid */
    int cmdline_ok;         /* vmg_cmdline_ok on /proc/<pid>/cmdline */
    int vmtoolsd_ok;        /* /usr/bin/vmtoolsd passes vmg_root_binary now */
    int exe;                /* VMG_MATCH, VMG_UNREADABLE or VMG_OTHER */
    int sandbox;            /* VMG_SB_NO, VMG_SB_UNREADABLE or VMG_SB_YES */
} VmgFacts;

/* Whether a paste request from the X client of this process may get LordOS's CLIPBOARD (never PRIMARY: xwm.c
 * asks only for CLIPBOARD). All of: the setting on, a VMware guest, the process is a child of the keeper
 * lord-server started (its parent is that process, alive: only the wrapper's descendants are reparented to it),
 * all four uids are lord-server's, its command line is the agent's, /usr/bin/vmtoolsd is root's and not writable
 * by others, its exe is /usr/bin/vmtoolsd or can't be read (non-dumpable), and it is not known to be sandboxed. */
int vmg_requestor_ok(const VmgFacts *f);

/* Whether lord-server may start the wrapper now: the setting on, a VMware guest, the wrapper is root's and not
 * writable by others, the session has an X display, and no keeper of ours is alive. */
int vmg_may_start(int enabled, int guest, int wrapper_ok, int has_display, int running);

#endif
