/* memguard.h — the memory pressure guard (docs/SESSIONS.md, "Memory pressure guard"; off by default).
 *
 * The memory protection (cgroup.h) ends a single runaway app at its own memory.max. Several large apps together can
 * still fill the RAM, and then the compositor waits in reclaim until the kernel's global OOM killer runs. The guard
 * acts before that, like systemd-oomd but on what the person sees: lord-sessiond's placement child (remote/cgsup.c,
 * root) registers a PSI trigger on each session's «server» leaf (the compositor's own memory.pressure). When the
 * compositor stalled MG_TRIGGER_STALL_US within MG_TRIGGER_WINDOW_US, little memory is available and no kill happened
 * in the last MG_COOLDOWN_S, it sends SIGKILL to the largest process (resident memory, at least MG_MIN_RSS_MB) of
 * that session's Linux apps and Terminal (mg_scope_candidate). Never lord-server, a LordOS helper, an isolated .lpk
 * app or a machine. It notes each kill in MG_DIR/<uid> (root's, 0644), which the session's lord-server reads to tell
 * the person (hw event "memory-guard").
 *
 * On only while MG_CONF says "on": a root-owned file written by the admin action memory-guard (Settings → General),
 * which only an administrator may run. Nothing a user, an app or a request says picks the victim. */
#ifndef LORD_SEC_MEMGUARD_H
#define LORD_SEC_MEMGUARD_H

#include <stddef.h>
#include <sys/types.h>

#define MG_CONF               "/etc/lordos/memory-guard"
#define MG_DIR                "/run/lordos/memguard"
#define MG_TRIGGER_STALL_US   500000         /* the compositor waited half a second ... */
#define MG_TRIGGER_WINDOW_US  2000000        /* ... within two */
#define MG_COOLDOWN_S         10.0
#define MG_MIN_RSS_MB         256
#define MG_RECORD_MAX         65536          /* MG_DIR/<uid> is started again past this size */

/* 1 if path is a root-owned regular file (not a link) whose content starts with "on" */
int mg_conf_on(const char *path);

/* 1 if a session child of this name holds processes the guard may end: a Linux or Flatpak app's scope
 * ("app-lordos-<id>.scope", "app-lordos-fp-<id>.scope") or the Terminal's ("lordos-net-terminal.scope"). Never
 * "server", an .lpk app (app-lordos-lpk-), LordOS's own (app-lordos-lordos-..., app-lordos-media) or any other. */
int mg_scope_candidate(const char *name);
/* The app the scope is: the desktop id ("org.gnome.Epiphany"), "fp-<flatpak id>" or "terminal". "" if none. */
void mg_scope_app(const char *name, char *out, size_t n);

/* 1 if the guard acts now: MemAvailable under an eighth of the RAM (or 512 MB, the smaller), and the last kill in the
 * session it would take from MG_COOLDOWN_S or longer ago (last_kill 0: never) */
int mg_should_act(double now, double last_kill, long avail_kb, long total_kb);

/* cgpath: the victim's whole cgroup as /proc/<pid>/cgroup prints it, "0::<sessrel>/<scope>" */
typedef struct { pid_t pid; long rss_mb; char scope[96], app[96], comm[20], cgpath[512]; } MgVictim;
/* The largest process of the candidate scopes under the session folder sessfd (resident memory), if it has at least
 * MG_MIN_RSS_MB. sessrel: that folder relative to /sys/fs/cgroup ("/system.slice/lordos.service/lordos-session-1000"),
 * for cgpath. 0 found; -1 none. */
int mg_pick(int sessfd, const char *sessrel, MgVictim *v);
/* SIGKILL through a pidfd: the pidfd is opened first, then the process's whole cgroup must still be exactly v->cgpath
 * (the session and the scope it was picked from: a reused pid elsewhere, another user's scope of the same name, is
 * refused), and the signal goes to that pidfd only. 0 sent. */
int mg_kill(const MgVictim *v);
int mg_kill_at(const char *proc, const MgVictim *v);   /* the same with /proc elsewhere (tests) */

/* Which session to take memory from when a compositor stalls: the one using the most (memory.current of its folder),
 * whoever's compositor stalled, so another user's hog never costs this user an app. A session still in its own
 * cooldown (MG_COOLDOWN_S since a kill there) is not passed over for a smaller one: then nothing is done. Index into
 * the arrays, or -1 (none, or the largest is cooling down). */
int mg_pick_session(const long long *current, const double *last_kill, int n, double now);
/* Appends "<epoch> <pid> <app> <comm> <rss MB>\n" to MG_DIR/<uid> (dir: the folder, normally MG_DIR). 0 written. */
int mg_record(const char *dir, unsigned uid, const MgVictim *v, long epoch);
/* One record line back (lord-server); 0 if it is one. */
int mg_parse_record(const char *line, long *epoch, char *app, size_t an, char *comm, size_t cn, long *rss_mb);

/* MemAvailable and MemTotal (kB) from /proc/meminfo; 0 read */
int mg_meminfo(long *avail_kb, long *total_kb);

#endif
