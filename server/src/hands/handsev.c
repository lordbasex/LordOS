/* handsev.c — Hands' events bus: the ring (handsev.h). */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "handsev.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct { unsigned long long seq; double t; char src[HANDSEV_SRC], kind[HANDSEV_KIND], detail[HANDSEV_DETAIL], app[HANDSEV_ID], win[HANDSEV_ID]; } Ev;
static Ev ring[HANDSEV_RING];
static int ring_n, ring_head;            /* ring_head: where the next event goes */
static unsigned long long seq_last;
static int enabled;
static unsigned long refused;
static double (*clock_fn)(void);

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
  if (!enabled) { ring_n = 0; ring_head = 0; memset(ring, 0, sizeof ring); }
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
  Ev *e = &ring[ring_head];
  e->seq = ++seq_last;
  e->t = now_ms();
  snprintf(e->src, sizeof e->src, "%s", src);
  snprintf(e->kind, sizeof e->kind, "%s", kind);
  snprintf(e->detail, sizeof e->detail, "%s", detail ? detail : "");
  snprintf(e->app, sizeof e->app, "%s", app ? app : "");
  snprintf(e->win, sizeof e->win, "%s", win ? win : "");
  ring_head = (ring_head + 1) % HANDSEV_RING;
  if (ring_n < HANDSEV_RING) ring_n++;
  return 0;
}

int handsev_emit(const char *src, const char *kind, const char *detail) { return handsev_emit_win(src, kind, detail, NULL, NULL); }

char *handsev_since(unsigned long long after, int max) { return handsev_since_for(after, max, NULL, NULL); }

char *handsev_since_for(unsigned long long after, int max, HandsEvKeep keep, void *arg) {
  if (max <= 0 || max > HANDSEV_RING) max = HANDSEV_RING;
  size_t cap = 768 + (size_t)max * (HANDSEV_SRC + HANDSEV_KIND + HANDSEV_DETAIL + 2 * HANDSEV_ID + 112);
  char *out = malloc(cap);
  if (!out) return NULL;
  size_t o = (size_t)snprintf(out, cap, "{\"events\":[");
  int first = (ring_head - ring_n + HANDSEV_RING) % HANDSEV_RING, sent = 0;
  if (after > seq_last) after = seq_last;        /* a number from another session: nothing is "after" it but what comes */
  unsigned long long oldest = ring_n ? ring[first].seq : seq_last + 1, last = after;
  /* dropped by the ring (or emptied when Hands went off) before this reader got to them */
  unsigned long long missed = oldest > after + 1 ? oldest - after - 1 : 0;
  int more = 0;
  for (int i = 0; i < ring_n; i++) {
    const Ev *e = &ring[(first + i) % HANDSEV_RING];
    if (e->seq <= after) continue;
    /* max reached, or no room left for one more whole event (cap holds max of the largest: never past the buffer) */
    if (sent >= max || o + 640 >= cap) { more = 1; break; }
    last = e->seq;
    if (keep && !keep(e->src, e->app, arg)) continue;
    /* every field is of a closed alphabet with no quote, backslash or control byte: nothing to escape */
    o += (size_t)snprintf(out + o, cap - o, "%s{\"seq\":%llu,\"t\":%.0f,\"src\":\"%s\",\"kind\":\"%s\"", sent ? "," : "", e->seq, e->t, e->src, e->kind);
    if (e->app[0]) o += (size_t)snprintf(out + o, cap - o, ",\"app\":\"%s\"", e->app);
    if (e->win[0]) o += (size_t)snprintf(out + o, cap - o, ",\"win\":\"%s\"", e->win);
    if (e->detail[0]) o += (size_t)snprintf(out + o, cap - o, ",\"detail\":\"%s\"", e->detail);
    o += (size_t)snprintf(out + o, cap - o, "}");
    sent++;
  }
  if (!more && seq_last > last) last = seq_last;
  snprintf(out + o, cap - o, "],\"last\":%llu,\"missed\":%llu,\"more\":%s}", last, missed, more ? "true" : "false");
  return out;
}
