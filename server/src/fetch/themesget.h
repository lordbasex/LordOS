/* themesget.h — lord-fetch's FQ_THEMES job (0.8.9.6.3, approved by the maintainer on 2026-11-28; AGENTS.md "The desktop
 * styles catalog"; docs/design/THEMES-CATALOG.md): the desktop styles catalog and its signature from one fixed address,
 * and a community style's files (its source zip, its screenshots) from the two theme repositories on GitHub. Pure
 * checks shared by the helper and lord-server (both check every request), and the exchange on a connection that is
 * already up (split from fetch.c so tests/themes_fetch_test.c runs it over a plain socket).
 *
 *   FQ_THEMES {"what":0}                                 GET https://lordos.org/themes/catalog.json      ≤ 256 KB
 *             {"what":1}                                 GET https://lordos.org/themes/catalog.json.sig  ≤ 128 B
 *             {"what":2,"host":H,"path":P,"max":N}       GET https://H/P ≤ N (≤ 32 MB), H and P one of:
 *                 github.com                  /lordbasex/LordOS-themes-community/releases/download/<tag>/<file>.zip
 *                 raw.githubusercontent.com   /lordbasex/LordOS-themes-(official|community)/<40 hex>/<folder>/
 *                                             screenshots/(dark|light).(png|jpg)
 *                 objects.githubusercontent.com, release-assets.githubusercontent.com   any printable path: where
 *                                             github.com redirects a release asset (signed, short-lived address)
 *           + 1 fd: a TCP socket lord-server connected (the Store's connector, lordos-net-store.scope, firewall app
 *             lordos:store) to that host's port 443
 *   FR_THEMES   {"bytes":N} + 1 sealed memfd with the body, exactly as it came (lord-server checks the signature, the
 *               size and the SHA-256 before anything reads it)
 *   FR_REDIRECT {"location":"https://…"}: only for a github.com release asset; lord-server checks it with
 *               tf_redirect_ok and asks again (once)
 *   FR_ERR      as the other jobs
 * No cookie, no query string of ours, no identifier: a fixed User-Agent. */
#ifndef LORD_FETCH_THEMESGET_H
#define LORD_FETCH_THEMESGET_H

#include <stddef.h>

#define TF_HOST "lordos.org"
#define TF_CATALOG_PATH "/themes/catalog.json"
#define TF_SIG_PATH "/themes/catalog.json.sig"
#define TF_CATALOG_MAX (256u * 1024u)
#define TF_SIG_MAX 128u
#define TF_ASSET_MAX (32u << 20)
#define TF_PATH_MAX 3500
#define TF_TIMEOUT_MS 120000

enum { TF_CATALOG = 0, TF_SIG = 1, TF_ASSET = 2 };

/* 1 if host and path name a file FQ_THEMES may fetch with what = TF_ASSET (above) */
int tf_asset_ok(const char *host, const char *path);
/* 1 if host is where github.com sends a release asset (objects.githubusercontent.com, release-assets.githubusercontent.com) */
int tf_redirect_host(const char *host);
/* A redirect from a github.com release asset: "https://<redirect host>/<printable path>". 1 with host and path split out. */
int tf_redirect_ok(const char *location, char *host, size_t hn, char *path, size_t pn);
/* An https URL of the catalog (a screenshot's or a zip's) split into host and path, both passing tf_asset_ok. 1 ok. */
int tf_split(const char *url, char *host, size_t hn, char *path, size_t pn);

#include "../mail/http.h"
/* (themesxchg.c, lord-fetch only) One GET on c (TLS already up): what, host and path checked again here. 0 with *r (status 200, body ≤ max), 1 with
 * location set (a 3xx from github.com: the caller sends FR_REDIRECT), or -1 with err one of "bad-request", "big",
 * "http", "status" (r->status still set), "redirect". */
int tf_exchange(Conn *c, int what, const char *host, const char *path, size_t max, HttpResp *r, char *err, size_t errlen);

#endif
