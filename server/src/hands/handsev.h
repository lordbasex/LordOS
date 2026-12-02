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

/* on: start recording; off: stop and empty the ring (sequence numbers keep growing, never reused) */
void handsev_enable(int on);
int  handsev_enabled(void);
/* one event. src and kind: 1..max-1 bytes of [a-z0-9._:-]; detail: NULL or "key=value,key=value" of [a-z0-9._:=,-] and
 * spaces. 0 recorded, 1 not recording, -1 refused (a byte outside the alphabet, empty or too long) */
int  handsev_emit(const char *src, const char *kind, const char *detail);
/* the events after sequence number `after`, oldest first, at most `max`: a malloc'd JSON text
 * {"events":[{"seq":N,"t":ms,"src":"…","kind":"…","detail":"…"}],"last":N,"missed":N} (the caller frees); missed counts
 * events the ring dropped before the reader got to them. NULL on no memory */
char *handsev_since(unsigned long long after, int max);
/* the last sequence number given (0 before the first event) */
unsigned long long handsev_last(void);
/* tests: the clock, in ms (NULL: CLOCK_MONOTONIC) */
void handsev_clock(double (*now_ms)(void));
