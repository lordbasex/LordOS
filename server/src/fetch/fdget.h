/* fdget.h — lord-fetch's FQ_FDROID job (the Store's Android section, decided by the maintainer on 2026-12-08; LordOS-bridge
 * docs/proto/store-lordos-needs.md §4, hook X11): files of the two F-Droid-format repositories LordOS ships, from their
 * fixed hosts only. Pure checks shared by lord-fetch and lord-server (both check every request), and the exchange on a
 * connection that is already up (fdxchg.c, lord-fetch only; tests/fdroid_fetch_test.c runs it over a plain socket).
 *
 *   FQ_FDROID {"repo":R,"what":W,"path":P,"max":N}
 *             R 0 F-Droid       https://f-droid.org/repo
 *               1 IzzyOnDroid   https://apt.izzysoft.de/fdroid/repo
 *               2 microG        https://microg.org/fdroid/repo (X10+/X11+, approved 2026-12-08: fetched only when the
 *                               person turns microG on; pinned NOGAPPS certificate, LordOS-bridge docs/proto/microg-eval.md)
 *             W "entry"  P "/entry.jar"                          N ≤ 1 MiB
 *               "index"  P "/index-v2.json" (the only name a signed entry may give, fdentry_parse)   N ≤ 512 MiB
 *               "file"   P a path from lord-server's checked catalog (fd_path_ok): an APK (".apk") N ≤ 2 GiB, any
 *                        other file (an icon, a screenshot) N ≤ 8 MiB
 *           + 2 fds: a TCP socket lord-server connected through the Android store's connector (sec/netconn.h
 *             NC_ANDROID_STORE: lordos-net-android-store.scope, the firewall app "lordos:android-store") to that
 *             repository's host, port 443; and the file the body goes into: a regular, empty file lord-server opened
 *             for writing (O_EXCL, 0600, in its own store folder). The body is streamed into it as it comes, never held
 *             in lord-fetch's memory (an index is 76 MB today, an APK up to 2 GiB; lord-fetch's scope has 256 MB).
 *   FR_FDROID   {"bytes":N}: the whole body is in the file. lord-server checks the size and the SHA-256 the signed
 *               index (or entry) gives, through its own descriptor, after lord-fetch has exited, before anything reads it.
 *   FR_ERR      as the other jobs ("redirect" for any 3xx: no redirect is followed, to another host or the same one)
 * No cookie, no query string, no identifier: a fixed User-Agent. The path is percent-encoded as the bridge does
 * (store/src/store.c url_of). */
#ifndef LORD_FETCH_FDGET_H
#define LORD_FETCH_FDGET_H

#include <stddef.h>
#include <stdint.h>

#define FDG_REPOS 3                     /* 2: microG (X10+/X11+, opt-in only: never listed, fetched only for the microG switch) */
#define FDG_ENTRY_MAX (1ULL << 20)
#define FDG_INDEX_MAX (512ULL << 20)
#define FDG_ASSET_MAX (8ULL << 20)
#define FDG_APK_MAX (2ULL << 30)
#define FDG_PATH_MAX 255
#define FDG_URLPATH_MAX 1024

enum { FDG_ENTRY = 0, FDG_INDEX = 1, FDG_FILE = 2 };

/* the repository's fixed host ("f-droid.org", "apt.izzysoft.de"), its base path ("/repo", "/fdroid/repo"), its id
 * ("fdroid", "izzyondroid"), its name ("F-Droid", "IzzyOnDroid") and its pinned signing certificate's SHA-256 (as
 * LordOS-bridge store/src/store.c pins them); NULL for another number */
const char *fdg_host(int repo);
const char *fdg_base(int repo);
const char *fdg_id(int repo);
const char *fdg_name(int repo);
const char *fdg_fingerprint(int repo);
/* "entry" → FDG_ENTRY, "index" → FDG_INDEX, "file" → FDG_FILE, else -1; and back */
int fdg_what(const char *s);
const char *fdg_what_name(int what);
/* the cap for this request (0: not a request FQ_FDROID makes) */
uint64_t fdg_cap(int what, const char *path);
/* 1 if (repo, what, path, max) is a request FQ_FDROID may make: max 1..fdg_cap */
int fdg_request_ok(int repo, int what, const char *path, uint64_t max);
/* the request line's path: the base and the percent-encoded path. 0 ok, -1 (a bad request or too long) */
int fdg_url_path(int repo, const char *path, char *out, size_t n);

#ifndef FDG_NO_EXCHANGE
#include "../mail/net.h"
/* (fdxchg.c, lord-fetch only) One GET on c (TLS already up), the request checked again here; the body written to out
 * (a regular, empty file), at most max bytes. 0 with *bytes; -1 with err one of "bad-request", "big", "http",
 * "status" (*status set), "redirect", "write". */
int fdg_exchange(Conn *c, int repo, int what, const char *path, uint64_t max, int out, uint64_t *bytes, int *status,
                 char *err, size_t errlen);
#endif

#endif
