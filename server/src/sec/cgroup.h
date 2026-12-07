/* cgroup.h — each app goes into its own cgroup v2 (a "scope"), so the monitoring agent
 * attributes traffic and hardware by that name and so memory and CPU limits can be set on it.
 *
 *   app-lordos-lpk-<id>.scope   isolated native .lpk apps (sandbox.c)
 *   app-lordos-<id>.scope       Linux apps (.desktop) launched by apps.c
 *
 * Reusable: called in the freshly forked child, right before execve. lord-server runs
 * without root; it needs its cgroup subtree to be delegated (lord-sessiond prepares it, see
 * docs/SESSIONS.md and docs/PRIVACY.md). If that's not possible (no delegation, missing controller,
 * old kernel), it warns in the log and goes on without a cgroup: the app runs anyway, without limits. */
#ifndef LORD_SEC_CGROUP_H
#define LORD_SEC_CGROUP_H

#include <stddef.h>
#include <sys/types.h>
#include <string.h>

typedef struct {
    long mem_high_mb;       /* memory.high in MB (0 = no limit) */
    long mem_max_mb;        /* memory.max in MB (0 = no limit) */
    int  cpu_percent;       /* cpu.max as % of one core (0 = no limit; 100 = one core) */
} CgroupLimits;

/* Moves the current process into scope `name` inside the session's delegated subtree and
 * applies the limits. 0 if it ended up in the scope; -1 if it couldn't (already warned, the caller goes on). */
int cgroup_enter(const char *name, const CgroupLimits *lim);

/* Shortcut for the child before execve: enters app-lordos-<id>.scope with loose limits. The
 * launcher refuses to exec when it fails inside a LordOS session. */
int app_scope_enter(const char *id);   /* 0 placed; -1 not (invalid scope name, refused or no answer) */

/* Scopes of LordOS's own helpers (desktop:<id> in the firewall): a .desktop with that id must not inherit their rules.
 * "lpk-<x>": its scope would read as the package <x>, lpk:<x>, with that package's rules and grants. "lordos-web-<app>":
 * a web app's lord-web (docs/WEBAPPS.md); lordos-webprobe, its probe. */
static inline int app_scope_reserved(const char *id) { return !strcmp(id, "lordos-rclone") || !strcmp(id, "lordos-cloud") || !strcmp(id, "lordos-rdesk") || !strncmp(id, "lpk-", 4) || !strncmp(id, "fp-", 3) || !strncmp(id, "lordos-vm", 9) || !strncmp(id, "lordos-web", 10); }

/* The cgroup v2 path of the current process, relative to /sys/fs/cgroup (e.g. ".../app.slice/..."),
 * so the monitor knows which scope it's in. "" if it couldn't be read. */
const char *cgroup_self(void);

/* Called by lord-sessiond (root) in a session's child, before lord-server's execve: creates the
 * session's cgroup subtree with memory/CPU/pids enabled and moves the process into its «server»
 * leaf. The subtree stays root-owned (cgroup_harden_session); app scopes are created later by
 * lord-sessiond on request (cgroup_place_serve). Best effort: without delegation (Delegate=yes in
 * lordos.service) it warns and goes on. Returns 0 on success. See docs/SESSIONS.md. */
int cgroup_delegate_session(unsigned uid, unsigned gid);
/* cpu.weight of the session's «server» leaf (the compositor), against 100 for each app scope and helper */
#define CG_SERVER_CPU_WEIGHT "1000"

/* ---- Memory protection of the desktop (docs/SESSIONS.md, "Memory") ----
 * A Linux app that grew without bound (GNOME Web on a 20000x20000 PNG: 4.3 GB on a 5.7 GB machine without swap) put
 * the whole system into reclaim, and lord-server's main loop waited 17 s in page faults until the kernel's global OOM
 * killer ended the app. Three fixed rules, no input from anyone:
 *   - lord-sessiond gives the session's «server» leaf and the session folder memory.low (cgroup_server_low_mb), and
 *     its own «supervisor» leaf, where the login and lock screen runs, a smaller one (cgroup_supervisor_low_mb). The
 *     kernel then reclaims everyone else's pages first. It only works up the whole chain: lordos.service and
 *     system.slice carry MemoryLow= in their units (tools/iso/rootfs/etc/systemd/system/).
 *   - lord-sessiond starts each lord-server (session and login screen) with oom_score_adj CG_SERVER_OOM_ADJ, so the
 *     global OOM killer takes an app first. A write by root also sets the process's floor (oom_score_adj_min), and
 *     both are inherited by every process lord-server starts, by any path (fork, posix_spawn, vfork, clone). So root
 *     puts every other process back to 0, which also puts the floor back to 0 (no unprivileged process can go under
 *     it again): lord-sessiond for each process it places in a scope, before it answers (cgroup_place_serve, checked
 *     by reading the value back), and, for whatever is never placed, a sweep of the whole lordos.service tree every
 *     second (cgroup_oom_sweep, cgsup.c) that keeps only the lord-server pids it started itself. Nothing relies on
 *     the child resetting itself.
 *   - every Linux app's scope and the Terminal's get memory.max (and with swap memory.high) from the machine's RAM
 *     (cgroup_app_mem_limits): at memory.max the kernel's OOM killer ends a process of that app only, before the rest
 *     of the desktop runs out. */
#define CG_SERVER_OOM_ADJ "-800"
long cgroup_mem_total_mb(void);                         /* MemTotal in MB (sysinfo), 0 if unknown */
long cgroup_swap_total_mb(void);                        /* SwapTotal in MB (sysinfo) */
long cgroup_server_low_mb(long total_mb);               /* RAM/12, 128 MB to 512 MB */
long cgroup_supervisor_low_mb(long total_mb);           /* RAM/24, 64 MB to 256 MB */
/* memory.max: RAM less a reserve of a third (1.5 GB to 4 GB), never under half the RAM. memory.high a tenth under it,
 * only with swap (the app's pages then go to swap first); without swap nothing can be reclaimed from a growing app
 * and memory.high only froze it for minutes before memory.max (measured on VM 146), so there is none. 0 and 0 when
 * total_mb is unknown (0) or too small to leave a reserve (under 1 GB). */
void cgroup_app_mem_limits(long total_mb, long swap_mb, CgroupLimits *lim);
/* memory.low of a session folder and its «server» leaf (sessfd: the open session folder). Root only. */
void cgroup_protect_session(int sessfd, long total_mb);
/* lord-sessiond, in the child that execs lord-server (root): oom_score_adj CG_SERVER_OOM_ADJ for it. 0 if written. */
int cgroup_oom_protect_self(void);
/* Root: oom_score_adj 0 for pid, which as root's write also sets its floor to 0. 0 if /proc/<pid>/oom_score_adj reads
 * back 0 afterwards, -1 otherwise (the process is gone, or the write was refused). */
int cgroup_oom_zero(pid_t pid);
/* Root: every process in the cgroup folder dirfd and every folder under it (their cgroup.procs) whose oom_score_adj is
 * under 0, besides the keep[] pids, gets cgroup_oom_zero. The number put back. cgroup_oom_sweep: the same on the
 * lordos.service tree of the caller (its own cgroup, or the parent of its "supervisor" leaf). */
int cgroup_oom_sweep_at(int dirfd, const pid_t *keep, int nkeep);
int cgroup_oom_sweep(const pid_t *keep, int nkeep);
/* The lordos.service folder of the caller (its own cgroup, or the parent of its "supervisor" leaf). 0 found. */
int cgroup_service_dir(char *out, size_t n);

/* (docs/VIRTUALIZATION.md 3.7) The machines' parent: every machine's scope (app-lordos-lordos-vm-<id>.scope and a
 * Tor gateway's app-lordos-lordos-vm-tor-<id>.scope) goes into lordos-session-<uid>/lordos-machines.slice, made by
 * lord-sessiond (root-owned like the rest of the subtree) with fixed weights: CPU and I/O half of one app scope's, a
 * twentieth of the compositor's. Machines together then yield to the desktop and the apps under contention and still
 * use every idle core and the whole disk otherwise; each machine keeps its own memory.max and cpu.max in its scope.
 * No request names the slice: lord-sessiond puts a machine's scope there by its name alone. */
#define CG_MACHINES_SLICE      "lordos-machines.slice"
#define CG_MACHINES_CPU_WEIGHT "50"
#define CG_MACHINES_IO_WEIGHT  "default 50"
/* Only while the lord-netperm that runs knows the slice: one older than this lord-sessiond (the package updated, the
 * reboot not done yet, lordos.service restarted alone) reads only the session folder, and a machine one level down
 * would have no firewall at all. So: 1 when procs (CG_NETPERM_PROCS, systemd's root-owned file) can't be read or is
 * empty (not running: the installed one starts next), or its first process runs the installed lord-netperm (not
 * "(deleted)"); 0 otherwise, and the machine's scope goes beside the server leaf, where every lord-netperm reads it. */
#ifndef CG_NETPERM_PROCS     /* tests/vm_slice.sh's build of cgslice-test points it at a stand-in */
#define CG_NETPERM_PROCS "/sys/fs/cgroup/system.slice/lord-netperm.service/cgroup.procs"
#endif
int cgroup_netperm_current(const char *procs);
/* 1 if a scope of this name belongs in CG_MACHINES_SLICE (a machine's, by its reserved prefix) */
int cgroup_scope_in_machines(const char *name);
/* The slice in the session folder sessfd: made if missing, root-owned, its controllers (memory, cpu, pids, and io when
 * the kernel has it) on and the weights written. An open directory fd of it, or -1. Root only. */
int cgroup_machines_slice(int sessfd);
/* The same placement rule for a session child name: "server", an accepted scope, or "lordos-machines.slice/<machine
 * scope>" (the noted limits of #140 below). 1 if accepted. */
int cgroup_session_child_ok(const char *name);


/* Called by lord-sessiond at startup (root, lordos.service with Delegate=yes): moves itself to the
 * "supervisor" leaf so the service root can enable memory/CPU/pids for the
 * sessions' subtrees (cgroup v2's "no internal processes" rule). 0 if it did. */
int cgroup_service_init(void);

/* (GitHub #140) lord-sessiond --release-cgroups, from lordos.service's ExecStartPre: notes the limits of the
 * sessions' leaves and scopes in CG_SAVED_LIMITS and turns the controllers off in the sessions and the service
 * root, so that systemd 258 and later can start the new main process in the unit's root cgroup while sessions
 * live on. cgroup_service_init() turns them on again and puts the limits back. Root only; 0 if the root has no
 * controller left on. */
#define CG_SAVED_LIMITS "/run/lordos/cgroup-limits"
int cgroup_service_release(void);
/* The same on an open service directory (tests): the noted lines ("<session> <leaf> <file> <value>") go to outfd
 * (-1: none). Putting them back: the number of values written; *failed (may be NULL) counts the lines whose leaf
 * exists but refused the value (the notes file is then kept for the next start). Merging, before the file is
 * replaced: the fresh notes plus the older ones for a limit the fresh don't name and whose leaf still exists, into
 * out; -1 if they don't fit (the old file is kept then). */
#define CG_NOTES_MAX 65536
int cgroup_release_at(int svcfd, int outfd);
int cgroup_restore_at(int svcfd, const char *saved, int *failed);
int cgroup_merge_notes(int svcfd, const char *old, const char *fresh, char *out, size_t cap);

/* (0.8.5) Called by lord-sessiond in lord-netd's child, before its execve: moves the process into
 * the root-owned lordos.service/<name> leaf (only "netd"), so lord-netperm can count the network
 * service's own traffic (DHCP, the VPN daemons) apart from lord-sessiond's. Best effort: 0 placed. */
int cgroup_service_leaf(const char *name);

/* (0.8.5) A root process of a session (the admin helper's download child, before it drops to
 * nobody) moves itself into scope `name` of its own session's subtree: lord-sessiond's placement
 * service only places session users, and root may write the root-owned cgroup.procs itself. Only
 * from the session's «server» leaf, only itself. 0 placed. */
int cgroup_enter_root(const char *name);

/* (0.8.5) A quarter of a second for lord-netperm to see a scope that was just created (it watches
 * the session folder with inotify) before the process in it opens a connection: otherwise the first
 * connections would meet no policy. Called after placing a process in a new scope that connects at
 * once (the Store's download child, the components' connectors). */
void cgroup_settle(void);

/* ---- Root-owned app scopes (lord-sessiond) ----
 * With lord-sessiond, a session's subtree stays root-owned: the scopes are created by root, with a
 * root-owned cgroup.procs, so an app cannot move itself to another cgroup (it would escape its
 * per-app firewall rules and accounting). cgroup_enter() asks lord-sessiond over CGROUP_SOCK to
 * place the calling process; without lord-sessiond (development) it self-migrates as before. */
#define CGROUP_SOCK "/run/lordos/cgroup.sock"

/* 1 if lord-sessiond accepts creating this scope name. */
int cgroup_scope_name_ok(const char *name);

/* chown root:root a session subtree (lordos-session-<uid>, its leaves and scopes). Root only. */
void cgroup_harden_session(int sessfd);

/* The largest memory.high or memory.max (MB) lord-sessiond writes for a request: 4 TB. It was 64 GB, and a Linux app's
 * limits come from the RAM now (cgroup_app_mem_limits): on a machine with more, a larger value was dropped (no limit). */
#define CG_LIMIT_MAX_MB 4194304L

/* lord-sessiond: serve one connection on CGROUP_SOCK: "enter <scope> <memhigh> <memmax> <cpu%>", or
 * "reclaim <scope>" (below). Only a peer that is in its session's «server» leaf and runs a binary from bindir is
 * answered; enter places only the peer itself (SO_PEERCRED pid). Answers "ok", "ok <bytes>" (reclaim) or
 * "err <reason>". 0 if done. */
int cgroup_place_serve(int cfd, const char *bindir, int insecure);

/* ---- Reclaim of a long-hidden app's scope (approved by the maintainer on 2026-12-06; docs/WEBAPPS.md "Out of sight:
 * memory", docs/PRIVACY.md) ----
 * "reclaim <scope>": lord-sessiond writes a bounded amount to that scope's memory.reclaim (the kernel's proactive
 * reclaim: the scope's coldest pages go to swap, its clean page cache is dropped; nothing is killed, frozen or
 * limited, and a page touched again comes back from swap). lord-server asks for a web app's or a Linux app's scope
 * whose windows have all been out of sight for CG_RECLAIM_HIDDEN_S (wl/wlreclaim.c); everything else is checked on
 * the root side:
 *   - the name: cgroup_reclaim_scope_ok (a web app's app-lordos-lordos-web-<app>.scope, or a Linux app's or Flatpak's
 *     app-lordos-<id>.scope; never a .lpk's, a helper's lordos-*.scope or app-lordos-lordos-*.scope, a machine's, the
 *     server leaf, the supervisor, the machines' slice), an existing folder directly in the peer's own session
 *     (openat, O_NOFOLLOW, never made);
 *   - only when swap is fast (cgroup_fast_swap: an active zram swap device ahead of every other swap and with room,
 *     or zswap enabled), so the pages come back in microseconds, not from a disk; never more than that zram has room
 *     for (cgroup_reclaim_fit);
 *   - the amount: cgroup_reclaim_amount (half of the scope's memory.current, at most CG_RECLAIM_MAX, nothing under
 *     CG_RECLAIM_MIN);
 *   - how often: cgroup_reclaim_allow (each scope of a session at most once per CG_RECLAIM_SCOPE_GAP_S, and one
 *     reclaim of any scope per CG_RECLAIM_GAP_S), and one at a time: the write runs in a child of lord-sessiond's
 *     placement process, so an app's launch ("enter") never waits for it. */
#define CG_RECLAIM_HIDDEN_S     (15 * 60)
#define CG_RECLAIM_SCOPE_GAP_S  (10 * 60)
#define CG_RECLAIM_GAP_S        20
#define CG_RECLAIM_MAX          (2LL << 30)
#define CG_RECLAIM_MIN          (16LL << 20)
#ifndef CG_PROC_SWAPS               /* tests point these at stand-ins */
#define CG_PROC_SWAPS   "/proc/swaps"
#endif
#ifndef CG_ZSWAP_ENABLED
#define CG_ZSWAP_ENABLED "/sys/module/zswap/parameters/enabled"
#endif
int cgroup_reclaim_scope_ok(const char *name);
/* proc_swaps: /proc/swaps's text; zswap: zswap's "enabled" parameter ("Y"/"N"), either may be NULL.
 * cgroup_zram_room: the bytes still free on the active zram swaps whose priority is above every other swap's (LordOS
 * makes one by default since 0.8.10.1, priority 100, ahead of the installer's swap file; docs/SESSIONS.md "Memory").
 * cgroup_fast_swap: 1 when zswap is on, or that room is at least CG_RECLAIM_MIN + CG_ZRAM_KEEP.
 * cgroup_reclaim_fit: amount bounded by that room less CG_ZRAM_KEEP (nothing spills to the disk swap behind the
 * zram), or as it is with zswap on; 0 when under CG_RECLAIM_MIN. */
#define CG_ZRAM_KEEP    (64LL << 20)
long long cgroup_zram_room(const char *proc_swaps);
int cgroup_fast_swap(const char *proc_swaps, const char *zswap);
long long cgroup_reclaim_fit(long long amount, const char *proc_swaps, const char *zswap);
long long cgroup_reclaim_amount(long long current);
#define CG_RECLAIM_SLOTS 64
typedef struct {
    struct { unsigned uid; char name[96]; double at; } e[CG_RECLAIM_SLOTS];
    double last;                    /* the last reclaim of any scope */
} CgReclaimLimit;
/* 1 (and noted) when uid's scope name may be reclaimed at now (seconds); 0 when too soon */
int cgroup_reclaim_allow(CgReclaimLimit *l, unsigned uid, const char *name, double now);
/* lord-server: ask lord-sessiond to reclaim scope (a name, not a path). 0 asked (bytes: what it will reclaim), -1
 * refused (why: lord-sessiond's reason) or no lord-sessiond. Waits at most a second for the answer. */
int cgroup_reclaim_request(const char *scope, long long *bytes, char *why, size_t wn);

#endif
