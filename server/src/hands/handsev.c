/* handsev.c — Hands' events bus: the ring (handsev.h). */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "handsev.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* n: how many times in a row it happened (1, or more when the same event came again within HANDSEV_SAME_MS) */
typedef struct { unsigned long long seq; double t; unsigned n; char src[HANDSEV_SRC], kind[HANDSEV_KIND], detail[HANDSEV_DETAIL], app[HANDSEV_ID], win[HANDSEV_ID]; } Ev;
static Ev ring[HANDSEV_RING];            /* oldest first: ring[0 .. ring_n) in the order of their numbers */
static int ring_n;
static unsigned long long seq_last;
static int enabled;
static unsigned long refused;
static double (*clock_fn)(void);
/* the numbers of the events that left the ring (pushed out, or emptied when Hands went off), as runs of numbers in a
 * row, the last HANDSEV_RING runs in a circle: what tells a reader how many it really missed. An event said again
 * takes a new number and leaves its old one (handsev_emit_win): that old number is not a loss and is not here. */
static struct { unsigned long long lo, hi; } lost[HANDSEV_RING];
static int lost_n, lost_at;              /* lost_at: where the next run goes */
static unsigned long long old_count, old_hi;     /* the runs that left the circle: how many numbers, and the highest */

static void lose(unsigned long long seq) {
  if (lost_n) {
    int last = (lost_at - 1 + HANDSEV_RING) % HANDSEV_RING;
    if (lost[last].hi + 1 == seq) { lost[last].hi = seq; return; }
  }
  if (lost_n == HANDSEV_RING) {
    old_count += lost[lost_at].hi - lost[lost_at].lo + 1;
    if (lost[lost_at].hi > old_hi) old_hi = lost[lost_at].hi;
  } else lost_n++;
  lost[lost_at].lo = lost[lost_at].hi = seq;
  lost_at = (lost_at + 1) % HANDSEV_RING;
}

/* how many events numbered after `after` left the ring: exact over the runs kept; for a reader further behind than
 * those, the earlier ones are counted by their numbers (never more than were lost) */
static unsigned long long lost_after(unsigned long long after) {
  unsigned long long n = 0;
  for (int i = 0; i < lost_n; i++) {
    unsigned long long lo = lost[i].lo, hi = lost[i].hi;
    if (hi <= after) continue;
    n += hi - (lo > after ? lo - 1 : after);
  }
  if (old_count && old_hi > after) n += old_count < old_hi - after ? old_count : old_hi - after;
  return n;
}

static double now_ms(void) {
  if (clock_fn) return clock_fn();
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1e6;
}

void handsev_clock(double (*fn)(void)) { clock_fn = fn; }
int  handsev_enabled(void) { return enabled; }
unsigned long long handsev_last(void) { return seq_last; }

void handsev_enable(int on) {
  enabled = on ? 1 : 0;
  if (!enabled) {
    for (int i = 0; i < ring_n; i++) lose(ring[i].seq);
    ring_n = 0;
    memset(ring, 0, sizeof ring);
  }
}

static void take_out(int i) {
  memmove(&ring[i], &ring[i + 1], (size_t)(ring_n - 1 - i) * sizeof ring[0]);
  ring_n--;
}

/* a word of the closed alphabet: lowercase letters, digits and . _ : - (plus = , and a space in a detail) */
static int word_ok(const char *s, size_t max, int detail) {
  if (!s) return 0;
  size_t n = strnlen(s, max);
  if (n >= max || (!detail && n == 0)) return 0;
  for (size_t i = 0; i < n; i++) {
    char c = s[i];
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == ':' || c == '-') continue;
    if (detail && (c == '=' || c == ',' || c == ' ')) continue;
    return 0;
  }
  return 1;
}

/* an id as Hands gives it for a window or an app (hands_id_ok's alphabet); "" is none */
static int id_ok(const char *s) {
  if (!s || !s[0]) return 1;
  size_t n = strnlen(s, HANDSEV_ID);
  if (n >= HANDSEV_ID) return 0;
  for (size_t i = 0; i < n; i++) {
    char c = s[i];
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) continue;
    if (c == '.' || c == '_' || c == ':' || c == '#' || c == '@' || c == '+' || c == '-') continue;
    return 0;
  }
  return 1;
}

unsigned long handsev_refused(void) { return refused; }

int handsev_emit_win(const char *src, const char *kind, const char *detail, const char *app, const char *win) {
  if (!word_ok(src, HANDSEV_SRC, 0) || !word_ok(kind, HANDSEV_KIND, 0) || (detail && !word_ok(detail, HANDSEV_DETAIL, 1)) ||
      !id_ok(app) || !id_ok(win)) { refused++; return -1; }
  if (!enabled) return 1;
  double now = now_ms();
  const char *d = detail ? detail : "", *ap = app ? app : "", *wn = win ? win : "";
  /* The same thing said again: when the last event of this source and kind is this very one (the same detail and ids)
   * and no older than HANDSEV_SAME_MS, it is that event happening again. It moves to the front under a new number with
   * its count one higher, so a reader hears of it again and a hundred of them hold one place, not a hundred (QA ws219,
   * EV-1: one app's repeated event pushed everything else out of the ring). */
  for (int i = ring_n - 1; i >= 0; i--) {
    Ev *e = &ring[i];
    if (now - e->t > HANDSEV_SAME_MS) break;
    if (strcmp(e->src, src) || strcmp(e->kind, kind)) continue;
    if (strcmp(e->detail, d) || strcmp(e->app, ap) || strcmp(e->win, wn)) break;
    Ev again = *e;
    take_out(i);
    again.seq = ++seq_last;
    again.t = now;
    if (again.n < 999999) again.n++;
    ring[ring_n++] = again;
    return 0;
  }
  if (ring_n == HANDSEV_RING) {
    /* full: the oldest event goes, unless this source already holds its share of the ring; then its own oldest goes,
     * so one source never pushes the others' last events out (they keep HANDSEV_RING - HANDSEV_SHARE places) */
    int mine = 0, first = -1;
    for (int i = 0; i < ring_n; i++) if (!strcmp(ring[i].src, src)) { if (first < 0) first = i; mine++; }
    int out = mine >= HANDSEV_SHARE ? first : 0;
    lose(ring[out].seq);
    take_out(out);
  }
  Ev *e = &ring[ring_n++];
  e->seq = ++seq_last;
  e->t = now;
  e->n = 1;
  snprintf(e->src, sizeof e->src, "%s", src);
  snprintf(e->kind, sizeof e->kind, "%s", kind);
  snprintf(e->detail, sizeof e->detail, "%s", d);
  snprintf(e->app, sizeof e->app, "%s", ap);
  snprintf(e->win, sizeof e->win, "%s", wn);
  return 0;
}

int handsev_emit(const char *src, const char *kind, const char *detail) { return handsev_emit_win(src, kind, detail, NULL, NULL); }

char *handsev_since(unsigned long long after, int max) { return handsev_since_for(after, max, NULL, NULL); }

char *handsev_since_for(unsigned long long after, int max, HandsEvKeep keep, void *arg) {
  if (max <= 0 || max > HANDSEV_RING) max = HANDSEV_RING;
  size_t cap = 768 + (size_t)max * (HANDSEV_SRC + HANDSEV_KIND + HANDSEV_DETAIL + 2 * HANDSEV_ID + 128);
  char *out = malloc(cap);
  if (!out) return NULL;
  size_t o = (size_t)snprintf(out, cap, "{\"events\":[");
  if (after > seq_last) after = seq_last;        /* a number from another session: nothing is "after" it but what comes */
  /* left the ring (pushed out, or emptied when Hands went off) before this reader got to them */
  unsigned long long missed = lost_after(after), last = after;
  /* A reader that lost its place, or never had one (after 0), is given the present: the newest `max` it may be told,
   * and what it was not given is counted as missed. Reading on from the oldest that survived left it minutes behind
   * for good while events kept coming (QA ws219, EV-1). A reader that is up to date reads on in order, with `more`. */
  int tail = missed > 0 || after == 0, skip = 0;
  if (tail) {
    int mine = 0;
    for (int i = 0; i < ring_n; i++) if (ring[i].seq > after && (!keep || keep(ring[i].src, ring[i].app, arg))) mine++;
    if (mine > max) skip = mine - max;
    missed += (unsigned long long)skip;
  }
  int more = 0, sent = 0;
  for (int i = 0; i < ring_n; i++) {
    const Ev *e = &ring[i];
    if (e->seq <= after) continue;
    /* max reached, or no room left for one more whole event (cap holds max of the largest: never past the buffer) */
    if (sent >= max || o + 656 >= cap) { more = 1; break; }
    last = e->seq;
    if (keep && !keep(e->src, e->app, arg)) continue;
    if (skip > 0) { skip--; continue; }
    /* every field is of a closed alphabet with no quote, backslash or control byte: nothing to escape */
    o += (size_t)snprintf(out + o, cap - o, "%s{\"seq\":%llu,\"t\":%.0f,\"src\":\"%s\",\"kind\":\"%s\"", sent ? "," : "", e->seq, e->t, e->src, e->kind);
    if (e->app[0]) o += (size_t)snprintf(out + o, cap - o, ",\"app\":\"%s\"", e->app);
    if (e->win[0]) o += (size_t)snprintf(out + o, cap - o, ",\"win\":\"%s\"", e->win);
    if (e->detail[0]) o += (size_t)snprintf(out + o, cap - o, ",\"detail\":\"%s\"", e->detail);
    if (e->n > 1) o += (size_t)snprintf(out + o, cap - o, ",\"n\":%u", e->n);
    o += (size_t)snprintf(out + o, cap - o, "}");
    sent++;
  }
  if (!more && seq_last > last) last = seq_last;
  snprintf(out + o, cap - o, "],\"last\":%llu,\"missed\":%llu,\"more\":%s}", last, missed, more ? "true" : "false");
  return out;
}
