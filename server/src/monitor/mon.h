/* mon.h — system metrics for the Monitor app (see mon.c and docs/MONITOR.md).
 *
 * Its own thread reads /proc and /sys four times per second, only while the app is open
 * and querying it: if nobody asks for a sample for 3 s, the thread goes to sleep (zero cost). The
 * screen thread never reads files: it only copies the latest ready-made JSON. */
#ifndef LORD_MON_H
#define LORD_MON_H

#include <stddef.h>
#include <stdint.h>

/* Assets folder (for assets/monitor/geoip-country.mmdb.xz). */
void mon_init(const char *assets_dir);
/* A new JS context (theme change): the previous one's start() calls are forgotten. */
void mon_reset(void);
void mon_start(void);
void mon_stop(void);
/* Which lists the thread builds besides the sample: processes and connections (1 per second each);
 * geo: look up each connection's country in the local database. */
void mon_want(int procs, int conns, int geo);

/* Copies (malloc) of the latest JSON, or NULL if there isn't one newer than *seq (which is updated).
 * Requesting a sample keeps the thread alive. */
char *mon_sample_json(uint64_t *seq);
/* The process list, built by the thread once per second while wanted, as rows: handed over (not copied) when newer
 * than *seq, freed by the caller with free() (one block). Its strings are offsets into pool (0 is ""). sk, sid: the
 * app scope (mon_scope_of below); prot: why it may not be stopped (procctl.c, 0: it may); st: the start time in
 * ticks (proc_signal's check); start: the same in seconds since boot. */
typedef struct {
    int pid, ppid;
    unsigned uid;
    int self;                           /* lord-server itself */
    char state, sk;
    long long threads;
    double cpu, start;
    unsigned long long rss, st, pss;    /* pss: 0 when not read */
    unsigned user, name, cmd, exe, prot, sid;
} MonProc;
typedef struct { double t; long hz; int n; size_t bytes; MonProc *rows; char *pool; } MonProcs;   /* bytes: the whole block */
MonProcs *mon_procs_take(uint64_t *seq);
char *mon_conns_json(uint64_t *seq);
/* Sentinela (docs/SENTINELA.md): with on, the thread builds the process list every 10 s whether the Monitor is open or
 * not (with it open, a copy of the Monitor's own list); mon_procs_watched hands the latest over like mon_procs_take,
 * without keeping the 4 Hz sampling awake. Off frees it. */
void mon_watch_procs(int on);
MonProcs *mon_procs_watched(uint64_t *seq);
/* Sentinela's machine rules: with on (and the process list watched), each watched list also brings the running
 * machines' network counts, {"t","ok","machines":{"<id>":{"socks","listen","peers","bytes"}}} (conn.c conn_machines);
 * mon_machines_watched: the latest if newer than *seq (a copy), or NULL */
void mon_watch_machines(int on);
char *mon_machines_watched(uint64_t *seq);
/* Get Info (procctl.c): the process whose details the thread builds once per second (pid 0: none)
 * and the latest JSON. start: its start time in ticks, so a reused PID shows as gone. */
void mon_detail(int pid, unsigned long long start);
char *mon_detail_json(uint64_t *seq);
/* Disk temperatures for the session's notifications (sdk/diskwatch.js): with on, the thread also
 * wakes every 30 s while the Monitor is closed and reads only the disk sensors (spinning disks only
 * when awake). mon_disk_temps_json: {"t", "disks": [{name, model, rota, sensor, temp, tempT, tempMax,
 * tempCrit, tempIdle}]} if newer than *seq; reading it does not keep the 4 Hz sampling alive. */
void mon_watch_disks(int on);
char *mon_disk_temps_json(uint64_t *seq);
/* Monitor → Voltage (voltage.h): with on, the thread reads the voltages about every 2 s; JS asks for it only while
 * the view is on screen. mon_voltage_json: the latest if newer than *seq. Every sample also says "volt": whether this
 * machine has anything to show. */
void mon_want_voltage(int on);
char *mon_voltage_json(uint64_t *seq);
/* Monitor → GPU and the Overview's GPU card (gpustat.h): with on, the thread reads the cards and the user's processes'
 * DRM usage once per second; JS asks for it only while one of those views is on screen. mon_gpu_json: the latest. */
void mon_want_gpu(int on);
char *mon_gpu_json(uint64_t *seq);
/* The app scope a process runs in (app-lordos-<id>.scope and its lpk- and fp- kinds, docs/FIREWALL.md): 'd' (a .desktop
 * app), 'l' (an isolated app), 'f' (a Flatpak app), 'n' (one of LordOS's components, lordos-net-<name>.scope: the
 * Terminal's programs, Mail's connector) or 0 (none), and its id in id. mon_scope_parse reads it from the text
 * of /proc/<pid>/cgroup; mon_scope_of reads that file. The process list (mon_procs_take) carries each one, read by the
 * thread. */
#define MON_SCOPE_MAX 160
char mon_scope_parse(const char *cgroup, char *id, size_t n);
char mon_scope_of(int pid, char *id, size_t n);

/* A process's proportional memory between two reads of it (mon.c, PSS_COST): what was read (pss, and the resident memory
 * then), when (mon_now_ms, 0: never) and how long it took. mon_pss_due: whether it is to be read again; mon_pss_now:
 * what to show meanwhile, with rss bytes resident now. */
typedef struct { unsigned long long pss, rss; double at, ms; } PssKept;
int mon_pss_due(const PssKept *k, double now);
unsigned long long mon_pss_now(const PssKept *k, unsigned long long rss);
/* Fixed data: CPU model, cores, location from the time zone, country database. */
char *mon_info_json(void);

#endif
