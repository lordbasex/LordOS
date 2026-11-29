/* tcsvc.h — lord-server's side of the desktop styles catalog (0.8.9.6.3, approved by the maintainer on 2026-11-28;
 * AGENTS.md "The desktop styles catalog"; docs/design/THEMES-CATALOG.md §3, §9, §10).
 *
 * Settings → Appearance asks for the catalog when its catalog part opens, and again when the person presses Refresh
 * or Try Again (lord.themes.catalogRefresh); never in the background, never at login. A worker thread connects to
 * lordos.org:443 through the Store's connector (sec/netconn.h NC_STORE: lordos-net-store.scope, the firewall app
 * "lordos:store") and has lord-fetch get catalog.json and catalog.json.sig from the fixed address (FQ_THEMES, no URL
 * from anyone), then checks here, in this order: the signature with the release key (themecat.h tc_sig_verify), the
 * format (tc_parse), the rollback guard against the highest catalog accepted (tc_accept). Only then is the pair kept,
 * per user, in ~/.local/share/lordos/themes-catalog/ (0700, on lord.fs's deny list): catalog.json, catalog.json.sig and
 * state.json (the sequence and SHA-256 accepted, and when it was last checked). The cached pair is checked again in
 * full every time it is read from disk. Without a pass nothing changes: the last good copy stays.
 *
 * A style's screenshots and a community style's source zip come only from that verified catalog (by id: the URL, the
 * size and the SHA-256 are the catalog's), through the same connector and lord-fetch; a file is kept or handed on only
 * when its size and SHA-256 match. Screenshots are kept in the same folder (shots/<sha256>.png|jpg, at most 64 MB,
 * oldest first). A zip goes back as the sealed memfd lord-fetch filled, for the install-from-file path (js_theme.c).
 * At most one catalog check every TCS_MIN_INTERVAL seconds unless forced (the person's Refresh / Try Again).
 * Thread-safe; nothing blocks the caller. */
#ifndef LORD_FETCH_TCSVC_H
#define LORD_FETCH_TCSVC_H

#include "../ui/themecat.h"

#include <stddef.h>
#include <stdint.h>

#define TCS_DIR ".local/share/lordos/themes-catalog"
#define TCS_MIN_INTERVAL (6 * 3600)
#define TCS_SHOTS_MAX (64u << 20)
#define TCS_ZIPS 4

/* lord-fetch's folder, the home folder, the key the catalog must be signed with (lord-server: codesig_release_key)
 * and this LordOS's version (for minLordOS). Loads and checks the cached copy. 0 ok. */
int tcs_init(const char *bindir, const char *home, const uint8_t key[32], const char *lordos);

/* Starts a check of the catalog: when force, or when the last one is older than TCS_MIN_INTERVAL. 1 when one started or
 * is running, 0 when not due, -1 when not initialized. */
int tcs_refresh(int force);

typedef struct {
    int inited, busy;
    int have;                   /* a verified catalog is in use (fetched now or the cached one) */
    uint32_t sequence;
    long long checked;          /* the last successful check (unix time), 0 never */
    char error[24];             /* the last check's failure: "network", "signature", "format", "older", "replay", "" */
} TcsStatus;
void tcs_status(TcsStatus *s);

/* The cleaned copy for JavaScript (themecat.h tc_clean_json) of the verified catalog in use, malloc'd, or NULL. */
char *tcs_clean(void);
/* A copy of the style's entry from the verified catalog; 0 found. */
int tcs_lookup(const char *id, TcTheme *out);
/* 1 if the verified catalog in use lists this archive (or, sha empty, any archive of this id) as revoked */
int tcs_revoked(const char *id, const char *sha);

/* A screenshot (which: 0 dark, 1 light) of a style in the verified catalog: 1 with its path (checked: our file, the
 * catalog's size and SHA-256), 0 while it is being fetched (asked now), -1 when there is none. */
int tcs_shot(const char *id, int which, char *path, size_t n);

/* A community style's source zip, from the catalog: a job number (1..TCS_ZIPS) or 0 with err ("unknown", "official",
 * "revoked", "newer", "busy"). */
int tcs_zip_start(const char *id, char *err, size_t errlen);
/* 0 while it runs; 1 done with *fd (a sealed memfd, the caller closes it), sha (hex) and *seq (the catalog's sequence);
 * -1 failed with err ("network", "size", "hash"). The job is freed when it answers 1 or -1. */
int tcs_zip_poll(int job, int *fd, char sha[65], uint32_t *seq, char *err, size_t errlen);

/* ---- tests (tests/tcsvc_test.c): no network ---- */
/* Instead of lord-fetch: answers one request (what, host, path, max) with a memfd (1), a redirect location (2) or -1
 * with step set (lord-fetch's error code, e.g. "status 400"; the log then says "<step> (<host>)"). */
typedef int (*TcsFetchFn)(int what, const char *host, const char *path, size_t max, int *fd, char *location, size_t ln, char *step, size_t sn);
void tcs_set_fetch(TcsFetchFn fn);
void tcs_set_clock(long long (*now)(void));
/* waits (at most ms) for the worker to finish; 0 when it did */
int tcs_wait(int ms);
/* forgets everything in memory (the next tcs_init starts again) */
void tcs_reset(void);

#endif
