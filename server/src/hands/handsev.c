/* handsev.c — Hands' events bus: the ring (handsev.h). */
#define _GNU_SOURCE
#include "handsev.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct { unsigned long long seq; double t; char src[HANDSEV_SRC], kind[HANDSEV_KIND], detail[HANDSEV_DETAIL]; } Ev;
static Ev ring[HANDSEV_RING];
static int ring_n, ring_head;            /* ring_head: where the next event goes */
static unsigned long long seq_last;
static int enabled;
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

int handsev_emit(const char *src, const char *kind, const char *detail) {
  if (!word_ok(src, HANDSEV_SRC, 0) || !word_ok(kind, HANDSEV_KIND, 0)) return -1;
  if (detail && !word_ok(detail, HANDSEV_DETAIL, 1)) return -1;
  if (!enabled) return 1;
  Ev *e = &ring[ring_head];
  e->seq = ++seq_last;
  e->t = now_ms();
  snprintf(e->src, sizeof e->src, "%s", src);
  snprintf(e->kind, sizeof e->kind, "%s", kind);
  snprintf(e->detail, sizeof e->detail, "%s", detail ? detail : "");
  ring_head = (ring_head + 1) % HANDSEV_RING;
  if (ring_n < HANDSEV_RING) ring_n++;
  return 0;
}

char *handsev_since(unsigned long long after, int max) {
  if (max <= 0 || max > HANDSEV_RING) max = HANDSEV_RING;
  size_t cap = 96 + (size_t)max * (HANDSEV_SRC + HANDSEV_KIND + HANDSEV_DETAIL + 96);
  char *out = malloc(cap);
  if (!out) return NULL;
  size_t o = (size_t)snprintf(out, cap, "{\"events\":[");
  int first = (ring_head - ring_n + HANDSEV_RING) % HANDSEV_RING, sent = 0;
  unsigned long long oldest = ring_n ? ring[first].seq : seq_last + 1, last = after;
  unsigned long long missed = (ring_n && oldest > after + 1) ? oldest - after - 1 : 0;
  if (!ring_n && seq_last > after) missed = seq_last - after;
  for (int i = 0; i < ring_n && sent < max; i++) {
    const Ev *e = &ring[(first + i) % HANDSEV_RING];
    if (e->seq <= after) continue;
    /* every field is of the closed alphabet (handsev_emit): nothing to escape */
    o += (size_t)snprintf(out + o, cap - o, "%s{\"seq\":%llu,\"t\":%.0f,\"src\":\"%s\",\"kind\":\"%s\",\"detail\":\"%s\"}",
                          sent ? "," : "", e->seq, e->t, e->src, e->kind, e->detail);
    last = e->seq;
    sent++;
  }
  if (!ring_n && seq_last > last) last = seq_last;
  snprintf(out + o, cap - o, "],\"last\":%llu,\"missed\":%llu}", last, missed);
  return out;
}
