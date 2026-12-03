/* handsaudit.h — the audit trail of what AI agents did through Hands (docs/HANDS.md "The audit trail"; asked for by the
 * maintainer on 2026-12-03: one record per agent call, with the detail a person or a self-audit tool needs).
 *
 * An append-only store of JSON Lines in the action log's folder (handslog.h; 0700, in fsops_protected and out of
 * fsops_readable by its real path too), written by lord-server only, every file 0600:
 *
 *     audit.jsonl          audit.1.jsonl … audit.N.jsonl            HANDSAUDIT_ACTS: every input, every refusal, the
 *                                                                  connections, the person's own doing, catalog actions
 *     audit-reads.jsonl    audit-reads.1.jsonl … .N.jsonl          HANDSAUDIT_READS: the looks that were let through
 *     audit-control.jsonl  audit-control.1.jsonl                   HANDSAUDIT_CONTROL: what the person did to the trail
 *                                                                  itself (recording typed text, retention, clearing)
 *     audit.conf                                                   the person's settings for it (below)
 *
 * Three streams so that one can't push another out: an agent reads many times a second, and its reads rotate only
 * among themselves; clearing the trail never touches the control stream, which is why a clearing stays on record.
 *
 * A line is `{"v":1,"seq":N,"t":<ms since the epoch>,"ts":"<UTC, ISO 8601 with ms>","session":"<id>",<body>}`: this
 * module writes the head, the caller gives the body (hands.c hands_rec_json: closed keys). seq grows by one per record
 * over all three streams and goes on across sessions and across a clearing, so a gap is a record that is missing.
 *
 * Limits (the person's, audit.conf; HANDSAUDIT_*_DEF until set):
 *   - size: `mb` MiB for the trail. ACTS gets three quarters in 8 segments, READS a quarter in 4. A segment that is
 *     full becomes .1 (each older one a number more). READS drops what is over its share. ACTS drops its oldest segment
 *     over its share only once that segment is older than HANDSAUDIT_FLOOR_S (a day), or when ACTS is over
 *     HANDSAUDIT_HARD times its share: a burst of inputs can't scroll the last day away short of that hard cap.
 *     CONTROL: two segments of HANDSAUDIT_CONTROL_SEG, outside `mb`.
 *   - age: segments whose last record is older than `days` days are deleted (at the start, at each rotation and every
 *     hour). Never CONTROL, never the old actions.log.
 *   So the folder never holds more than mb × (3/4 × HANDSAUDIT_HARD + 1/4) MiB + 2 × HANDSAUDIT_CONTROL_SEG + one
 *   record of slack per stream (plus the old actions.log files, 512 KiB at most).
 *
 * Cost and loss: nothing here calls fsync, so a frame never waits for a disk. ACTS and CONTROL records are written
 * (write(2)) as they come and their writeback is started at once (sync_file_range): lord-server crashing loses none of
 * them; the machine losing power may lose what the file system had not committed yet (its commit interval, 5 s with
 * ext4's defaults). READS records wait in memory until HANDSAUDIT_BUF_RECS of them, HANDSAUDIT_BUF_BYTES or
 * HANDSAUDIT_BUF_MS have gathered (handsaudit_tick), an ACTS record is written, or someone reads the trail: a crash
 * of lord-server loses at most that many let-through looks, never a refusal or an input.
 *
 * No allocation on the write path beyond the buffers made at open. A write that fails is dropped and counted. */
#pragma once
#include <stddef.h>

#define HANDSAUDIT_SCHEMA       1
#define HANDSAUDIT_LINE         8192            /* bytes of one record at most (head, body, line break) */
#define HANDSAUDIT_MB_DEF       64
#define HANDSAUDIT_MB_MIN       16
#define HANDSAUDIT_MB_MAX       1024
#define HANDSAUDIT_DAYS_DEF     30
#define HANDSAUDIT_DAYS_MIN     1
#define HANDSAUDIT_DAYS_MAX     3650
#define HANDSAUDIT_ACTS_SEGS    8
#define HANDSAUDIT_READS_SEGS   4
#define HANDSAUDIT_HARD         4               /* ACTS may grow to this many times its share before the last day goes */
#define HANDSAUDIT_FLOOR_S      86400
#define HANDSAUDIT_CONTROL_SEG  (256 * 1024)
#define HANDSAUDIT_BUF_RECS     64
#define HANDSAUDIT_BUF_BYTES    (32 * 1024)
#define HANDSAUDIT_BUF_MS       1000
#define HANDSAUDIT_PAGE         (512 * 1024)    /* bytes one handsaudit_read returns at most */

enum { HANDSAUDIT_ACTS = 0, HANDSAUDIT_READS, HANDSAUDIT_CONTROL, HANDSAUDIT_STREAMS };

typedef struct {
    int inputs;                 /* "Record what agents type": 0 (the default) only an input's kind and length are kept */
    int days, mb;
} HandsAuditConf;

/* tests: smaller segments and floors, a clock (seconds and ms since the epoch); zeros keep the real ones */
typedef struct {
    size_t acts_seg, reads_seg, control_seg;
    long floor_s;
    long long (*now_ms)(void);
} HandsAuditTest;

/* the store in dir (the action log's folder as handslog_dir_real gives it, already made 0700): loads audit.conf, finds
 * the last seq, deletes what is past its age. "" or NULL: no store (every call is then a no-op). */
void handsaudit_open(const char *dir, const HandsAuditTest *test);
int  handsaudit_ready(void);
/* one record: body is the inside of a JSON object after the head, with no line break (hands_rec_json wrote it; control
 * bytes are replaced here whatever came). Returns its seq, or 0 not written */
unsigned long long handsaudit_append(int stream, const char *body);
/* READS' buffer: written when it is HANDSAUDIT_BUF_MS old (the main loop calls tick and wakes for timeout: ms, -1 none) */
void   handsaudit_tick(void);
double handsaudit_timeout(void);
void   handsaudit_flush(void);                  /* now (before a read, at the end of the session) */
/* tests: lord-server died here (what waits in memory is lost, the files stay as they are) */
void   handsaudit_test_crash(void);

/* the person's settings (audit.conf); set keeps a value in its range, writes the file and returns 0, -1 bad or failed.
 * The caller writes the CONTROL record (hands.c knows the words) */
const HandsAuditConf *handsaudit_conf(void);
int  handsaudit_set(const HandsAuditConf *c);
/* the person's Clear: every ACTS and READS segment deleted (and the old actions.log files, through unlink in the same
 * folder); CONTROL stays. Returns how many files went, -1 failed */
int  handsaudit_clear(void);

typedef struct {
    unsigned long long last_seq;
    unsigned long long bytes[HANDSAUDIT_STREAMS];
    unsigned long long seg0[HANDSAUDIT_STREAMS];       /* the current segment's bytes (what waited in memory is written first) */
    unsigned long dropped;                      /* writes that failed since the start */
    char session[20];
} HandsAuditInfo;
void handsaudit_info(HandsAuditInfo *i);

/* One page of a stream for the person's viewer: whole lines of segment seg (0 the current one) from byte off on, only
 * those whose "t" is within [from_ms, to_ms] (0: open) and whose seq is above after_seq, at most HANDSAUDIT_PAGE bytes.
 * Malloc'd text ("" none; the caller frees), NULL on failure. next_seg and next_off: where the next page starts;
 * *done 1 when the stream has no more. A rotation between two pages only repeats lines (the reader keys by seq). */
char *handsaudit_read(int stream, int seg, long long off, long long from_ms, long long to_ms, unsigned long long after_seq,
                      int *next_seg, long long *next_off, int *done);
