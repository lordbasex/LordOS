/* handsev.h — Hands' events bus (docs/HANDS.md "Events"; steps 4 and 5 of the Hands plan, approved by the maintainer
 * on 2026-12-01).
 *
 * A bounded ring of things that happened on the desktop, which an agent reads instead of taking a screenshot to find
 * out. It complements the tree and never replaces it. Rules that hold for every producer:
 *
 *   - it records only while Hands is on (handsev_enable); turning Hands off empties it;
 *   - an event carries no content: a source (an app id or "compositor"), a kind from that source's closed vocabulary
 *     and a detail made only of closed words and numbers. handsev_emit refuses any byte outside [a-z0-9._:=,-] and a
 *     space, so a sender, a subject, a title or typed text cannot travel in one whatever a producer does;
 *   - nothing is emitted for a person-only surface.
 *
 * The compositor's producers and the agent's reading side are step 4; isolated system apps' events (Mail first) arrive
 * through the broker in step 5 and end in the same handsev_emit. */
#pragma once
#include <stddef.h>

#define HANDSEV_RING    256
#define HANDSEV_SRC     48
#define HANDSEV_KIND    32
#define HANDSEV_DETAIL  96
#define HANDSEV_ID      129     /* an app's or a window's id (hands.h HANDS_ID_MAX + 1) */
/* the same event (source, kind, detail and ids) coming again within this many ms of the last time is that event once
 * more: it keeps one place in the ring, with a count ("n") and its newest number */
#define HANDSEV_SAME_MS 10000
/* the places one source may hold of a full ring: past them its own oldest event goes, never another source's */
#define HANDSEV_SHARE   192

/* on: start recording; off: stop and empty the ring (sequence numbers keep growing, never reused) */
void handsev_enable(int on);
int  handsev_enabled(void);
/* one event. src and kind: 1..max-1 bytes of [a-z0-9._:-]; detail: NULL or "key=value,key=value" of [a-z0-9._:=,-] and
 * spaces. 0 recorded, 1 not recording, -1 refused (a byte outside the alphabet, empty or too long) */
int  handsev_emit(const char *src, const char *kind, const char *detail);
/* the same about a window: app its app's id and win its window's id, each "" / NULL or an id as windows_context gives it
 * ([A-Za-z0-9._:#@+-], 1..HANDSEV_ID-1 bytes: an id has no space, so it carries no sentence). -1 on any other byte */
int  handsev_emit_win(const char *src, const char *kind, const char *detail, const char *app, const char *win);
/* the events after sequence number `after`, oldest first, at most `max`: a malloc'd JSON text
 * {"events":[{"seq":N,"t":ms,"src":"…","kind":"…","detail":"…","n":N}],"last":N,"missed":N,"more":bool} (the caller
 * frees). "n" (only when above 1): how many times in a row it happened; "t" and "seq" are of the last time.
 * A reader whose place left the ring, or that never read (after 0), gets the NEWEST `max` events instead of the
 * oldest that survived: missed counts every event after `after` it is not given (pushed out, emptied when Hands went
 * off, or older than the ones answered), more is false and last is the present. NULL on no memory */
char *handsev_since(unsigned long long after, int max);
/* the same for one reader: keep (may be NULL: all) says 1 for an event that reader may be told (an allowlist of apps);
 * an event it may not is skipped and not counted as missed. Events about a window also carry "app" and "win". */
typedef int (*HandsEvKeep)(const char *src, const char *app, void *arg);
char *handsev_since_for(unsigned long long after, int max, HandsEvKeep keep, void *arg);
/* how many events were recorded and how many refused since the start (tests, the QA desktop's check) */
unsigned long handsev_refused(void);
/* the last sequence number given (0 before the first event) */
unsigned long long handsev_last(void);
/* tests: the clock, in ms (NULL: CLOCK_MONOTONIC) */
void handsev_clock(double (*now_ms)(void));
