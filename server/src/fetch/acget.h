/* acget.h — lord-fetch's FQ_ACOMM job: the Store's "Comerciales" origin (official vendor APKs; approved by the maintainer on
 * 2026-12-08, exceptions C1–C6; LordOS-bridge docs/proto/store-commercial-design.md §3; AGENTS.md "Comerciales"). Pure
 * checks shared by lord-fetch and lord-server (both check every request; lord-server also checks it against the verified
 * list: the host and path of the entry, its rule's steps in order), and the exchange on a connection that is already up
 * (acxchg.c, lord-fetch only; tests/acomm_fetch_test.c runs it over a plain socket).
 *
 *   FQ_ACOMM {"what":"list","arch":A}               GET https://lordos.org/android/commercial-<A>.json       ≤ 4 MiB
 *            {"what":"sig","arch":A}                GET …/commercial-<A>.json.sig                           ≤ 128 B
 *            {"what":"page","host":H,"path":P,"source":"body"|"location","regex":R,"cap1":C,"max":N}
 *                                                   one rule step: R (acrule.h, the closed dialect) applied inside
 *                                                   lord-fetch to the body (status 200, ≤ N ≤ 1 MiB) or to the
 *                                                   Location header (status 301/302/303/307/308, no body read);
 *                                                   C ("" for a first step) is what R's {{1}} matches literally
 *            {"what":"head","host":H,"path":P}      a fixed entry's headers: a GET that is closed once the headers came
 *            {"what":"apk","host":H,"path":P,"max":N}   the APK (status 200, ≤ N ≤ 2 GiB) streamed into the file
 *          + fds: a TCP socket lord-server connected through the Android store's connector (sec/netconn.h
 *            NC_ANDROID_STORE, lordos-net-android-store.scope, the firewall app "lordos:android-store") to H:443 (to
 *            lordos.org for list and sig); for list, sig and apk also the regular, empty file the body goes into
 *            (O_EXCL, 0600, in the store's folder)
 *   FR_ACOMM   list, sig, apk: {"bytes":N,"length":L,"modified":"…","etag":"…"}; page: {"capture":"…"};
 *              head: {"length":L,"modified":"…","etag":"…"} (L -1 when there was no Content-Length)
 *   FR_REDIRECT {"location":"https://…"}: only for "apk" asked of github.com and answered 302; lord-server checks it
 *              (acg_redirect_ok: the entry's redirect is "github", to release-assets.githubusercontent.com or
 *              objects.githubusercontent.com) and asks again, once, of that host. Any other 3xx is an error
 *              ("redirect"); a 3xx from the asset hosts too.
 *   FR_ERR     as the other jobs, plus "nomatch" (the rule found nothing: "no update information")
 * Hosts come from the release-signed list (C1), never from JavaScript or a page; the regex never leaves the dialect; only
 * the capture comes back, never the page. No cookie, no query string of ours (only a pinned one from the list), a fixed
 * generic browser-like User-Agent (acxchg.c ACG_USER_AGENT: some vendors refuse a bare one), no identifier; TLS against the system's CA bundle, as FQ_FDROID. */
#ifndef LORD_FETCH_ACGET_H
#define LORD_FETCH_ACGET_H

#include "../droidstore/acrule.h"

#include <stddef.h>
#include <stdint.h>

#define ACG_REDIRECT_PATH_MAX 3500         /* a GitHub release asset's signed address */
#define ACG_LIST_MAX (4ULL << 20)
#define ACG_SIG_MAX 128ULL
#define ACG_PAGE_MAX (1ULL << 20)
#define ACG_APK_MAX (2ULL << 30)
#define ACG_TIMEOUT_MS 30000

enum { ACG_LIST = 0, ACG_SIG = 1, ACG_PAGE = 2, ACG_HEAD = 3, ACG_APK = 4 };

typedef struct {
    int what, source;                  /* source: 0 body, 1 location (page only) */
    char arch[8];                      /* list, sig */
    char host[256];
    char path[ACG_REDIRECT_PATH_MAX + 1];
    char regex[AC_RE_MAX + 1];
    char cap1[AC_CAPTURE_MAX + 1];
    uint64_t max;
} AcgReq;

int acg_what(const char *s);
const char *acg_what_name(int what);
/* 1 if host is where github.com sends a release asset (release-assets.githubusercontent.com, objects.githubusercontent.com) */
int acg_asset_host(const char *host);
/* 1 if r is a request FQ_ACOMM may make (its shape: host grammar, path, caps, the dialect, cap1); list and sig get their
 * host and path filled in here */
int acg_request_ok(AcgReq *r);
/* the request's JSON (lord-server) → its length, or -1; and back (lord-fetch: exactly the keys of its kind) */
int acg_request_json(const AcgReq *r, char *out, size_t n);
int acg_request_parse(const char *json, size_t len, AcgReq *r);
/* A 302 from a github.com release download: 1 when the entry's redirect is "github", the request went to github.com and
 * location is "https://<asset host>/<printable path ≤ ACG_REDIRECT_PATH_MAX>" (host and path split out) */
int acg_redirect_ok(int entry_github, const char *req_host, const char *location, char *host, size_t hn, char *path, size_t pn);
/* a header value lord-server keeps (Last-Modified, ETag): printable ASCII, ≤ max bytes; else "" */
void acg_clean_header(const char *in, char *out, size_t max);

typedef struct {
    int status;
    uint64_t bytes;
    long long length;                  /* Content-Length, -1 none */
    char modified[64], etag[200];
    char location[4096];
    char capture[AC_CAPTURE_MAX + 1];
} AcgResult;

#ifndef ACG_NO_EXCHANGE
#include "../mail/net.h"
/* (acxchg.c, lord-fetch only) One GET on c (TLS already up), r checked again here; for list, sig and apk the body into out
 * (a regular, empty file). 0 done, 1 a redirect to pass on (apk from github.com, res->location), -1 with err one of
 * "bad-request", "big", "http", "status" (res->status set), "redirect", "write", "nomatch". */
int acg_exchange(Conn *c, const AcgReq *r, int out, AcgResult *res, char *err, size_t errlen);
#endif

#endif
