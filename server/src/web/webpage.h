/* webpage.h — what lord-web decides about the page without WebKit (tests/webapp_test.c): the unread count in its
 * title, the user agent, whether LordOS plays its own sound for the page's notification, and lord-web's own state file
 * of the profile. docs/WEBAPPS.md, "The page". */
#ifndef LORD_WEB_WEBPAGE_H
#define LORD_WEB_WEBPAGE_H

#include <stddef.h>

#include "webua.h"

#define WEBPAGE_BADGE_MAX 9999
/* The unread count a title announces: "(3) Chat" → 3, "(99+) Chat" → 99. N is 1..9999 without a leading zero, the
 * ")" is followed by a space or ends the title; anything else (no count, "(0)", "(12345)", "(3)Chat") is 0. */
int  webpage_title_badge(const char *title);

/* lord-web's user agent for a profile's "Browser identity" (the registry's userAgent, webreg.h WEBREG_UA_*). The page
 * never names it: lord-web maps the registry's word to one of these, here. <version> is always the caller's (lord-web
 * passes LORD_VERSION); a version that isn't [A-Za-z0-9.+~-] drops the LordOS token.
 *   chrome        "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/<M>.0.0.0
 *                 Safari/537.36": exactly what desktop Chrome on Linux sends, nothing added (a messaging site
 *                 refused it with LordOS's token after "Safari/537.36"). Chrome's reduced user agent says "Linux
 *                 x86_64" on every Linux, an ARM one too, so machine and version are not used.
 *   edge          "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/<E>.0.0.0
 *                 Safari/537.36 Edg/<E>.0.0.0": what desktop Edge on Linux sends (its Chromium major is its own);
 *                 machine is not used, as for Chrome.
 *   firefox       "Mozilla/5.0 (X11; Linux <machine>; rv:<M>.0) Gecko/20100101 Firefox/<M>.0": Firefox names its
 *                 processor (x86_64 when machine isn't [A-Za-z0-9_]).
 *   lordos        "Mozilla/5.0 (X11; Linux <machine>) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/18.0
 *                 Safari/605.1.15 LordOS/<version>": WebKit's own (frozen) tokens and LordOS's; a machine that isn't
 *                 [A-Za-z0-9_] is left out ("(X11; Linux)").
 * The majors are the current stable releases; RELEASING.md bumps them each release. 0, or -1 for an unknown kind or
 * when out is too short.
 * Chrome's full version is the one place for its version: the string's major, the Client Hints and
 * navigator.userAgentData (webua.h) all come from it, so they never disagree. It must be the current stable Chrome's
 * (an old version is a fingerprint of its own): RELEASING.md takes it from Chrome's stable channel each release. */
#define WEBPAGE_CHROME_FULL   "158.0.8127.107"
#define WEBPAGE_CHROME_MAJOR  158
#define WEBPAGE_EDGE_MAJOR    158
#define WEBPAGE_FIREFOX_MAJOR 161
int  webpage_user_agent(int kind, const char *machine, const char *version, char *out, size_t n);

/* LordOS's sound for a page's notification ("notifySound" in the registry, webreg.h WEBREG_SOUND_*):
 *   auto    LordOS plays its sound unless the page plays its own: it started audio less than WEBPAGE_SOUND_WINDOW_MS
 *           before or after a notification. Once seen, lord-web remembers it for the profile (its state file,
 *           "ownSound") and later notifications go without LordOS's sound at once.
 *   app     never LordOS's sound (the page has its own);
 *   system  always LordOS's sound;
 *   none    never LordOS's sound; lord-web doesn't touch the page's audio either.
 * A notification the page marks silent never has LordOS's sound (WebKit 2.48 doesn't say, so lord-web passes 0). */
#define WEBPAGE_SOUND_WINDOW_MS 1500.0
/* 1 when the notification posted at now_ms goes with "suppress-sound"; last_audio_ms is when the page last started
 * audio (< 0: never) */
int  webpage_sound_suppress(int mode, int learned, int silent, double last_audio_ms, double now_ms);
/* 1 when audio started at audio_ms, next to a notification at note_ms, teaches "the page plays its own sound" */
int  webpage_sound_learns(int mode, double note_ms, double audio_ms);

/* The log line (without "notify: " and the newline) for one notification the page posted, into out: its length, 0 when
 * it doesn't fit. "page tag <N|other|none> silent <yes|no|unknown> renotify <yes|no|unknown> shown|replaced". Never the
 * title, body, icon or an address, nor anything computed from the tag (a messaging app's chat id, often a phone
 * number): only id, its place in this run's order of first appearance (webpage_tag_id: 1 for the first tag seen, 2 for
 * the next…; 0 "other" once WEBPAGE_TAG_IDS were seen, -1 "none" without a tag), so lines of one run can be matched and
 * nothing of the tag can be recovered from a log (security scan 0.8.9.6.2, F6: an invertible keyed hash was).
 * silent and renotify: 1, 0, or -1 when WebKit doesn't say (WPE 2.54's WebKitNotification tells neither). replaced:
 * the notification took the place of one with the same tag. */
size_t webpage_notify_line(int id, int silent, int renotify, int replaced, char *out, size_t n);
/* A tag's 64-bit FNV-1a, to tell two tags apart in memory only (never logged or written). */
unsigned long long webpage_tag_key(const char *tag);
/* This run's tags in the order they appeared: tag's place (1…WEBPAGE_TAG_IDS), 0 when the table is full, -1 for no tag. */
#define WEBPAGE_TAG_IDS 1024
typedef struct { unsigned long long key[WEBPAGE_TAG_IDS]; int n; } WebTagIds;
int    webpage_tag_id(WebTagIds *t, const char *tag);

/* The profile's state file (<profile>/state.json, lord-web's own: { "ownSound": true|false, "clientHints":
 * { "<origin>": ["sec-ch-ua-arch", ...] } }). clientHints: the high-entropy Client Hints each site asked for with
 * Accept-CH (webua.h), kept as Chrome keeps them; an origin that isn't https (or http on localhost), a name that isn't
 * one of webua's or more than WEBUA_SITES origins are left out. Unknown keys are ignored, anything unreadable is the
 * defaults. At most WEBPAGE_STATE_MAX bytes. */
#define WEBPAGE_STATE_MAX 16384
typedef struct { int own_sound; WebUaSites hints; } WebPageState;
void   webpage_state_parse(const char *json, size_t len, WebPageState *s);
size_t webpage_state_write(const WebPageState *s, char *out, size_t n);

/* The window as WebKit should see it: visible (painting, requestAnimationFrame, CSS animations, timers at full rate)
 * only while it is mapped, configured and not suspended. */
int  webpage_view_visible(int shown, int configured, int suspended);
/* 1 when xdg_toplevel's configure states hold "suspended" (9, xdg-shell 6: lord-server sends it for a minimized
 * window and one on a hidden desktop) */
int  webpage_toplevel_suspended(const unsigned *states, size_t n);

/* The limits of an app's scope (app-lordos-lordos-web-<app>.scope), which all its profiles' lord-web and WebKit
 * processes share. memory.high is where the kernel starts reclaiming and throttling the whole scope, and the page cache
 * of its files counts: 0.8.8.7's 2 GB held two profiles of a messaging app (~800 MB each, plus their network
 * processes and caches) at it all the time, and both froze in turns. Now three quarters of the memory (1 to 16 GB) as
 * the most, high an eighth below it, and half the cores (at least two). */
typedef struct { long mem_high_mb, mem_max_mb; int cpu_percent; } WebScopeLimits;
WebScopeLimits webpage_scope_limits(long ram_mb, int ncpu);

#endif
