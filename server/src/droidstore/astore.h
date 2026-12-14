/* astore.h — the Store's Android section, lord-server's trusted side (decided by the maintainer on 2026-12-08; LordOS-bridge
 * docs/proto/store-lordos-needs.md §4, docs/proto/store-install-design.md option A with hardenings (i) and (ii); hooks X7,
 * X10, X11, X12). The pure parts: the store folder and its files, the anti-rollback floors, the catalog read back from the
 * checked line index (every line through fdline_parse again), compatibility, the Store's record of what it installed.
 * ui/js_androidstore.c runs the jobs (refresh, assets, install, remove) on top of these.
 *
 * Everything lives in ~/.local/share/lordos/android/store/ (0700, each level the person's own and never a link; the whole
 * of ~/.local/share/lordos/android is on lord.fs's deny list, fsops_protected):
 *   repos              "<id> 0|1" per repository: the person's switch (both on until they turn one off)
 *   <id>/entry.jar     the last accepted signed entry; <id>/index-v2.json the index it names (size and SHA-256 checked)
 *   <id>/state         "<entry timestamp ms> <index sha256>" of the accepted entry
 *   <id>/lines-<lang>  lord-fdroid's line index of that pair in that language (checked again whenever it is read)
 *   floors/<id>.<fp>   the anti-rollback floor: the newest entry timestamp accepted for that repository under that key;
 *                      an older signed entry is a replay and is refused (LordOS-bridge's floors/, F-Droid's own rule)
 *   assets/<sha256>.<png|jpg|webp>   icons and screenshots, kept only when size and SHA-256 match the catalog
 *   apk/               the APK of an install between its check and the admin helper's copy; always removed after
 *   tmp/               downloads in progress (removed at start)
 *   installed.tsv      "<package>\t<versionCode>\t<repo id>\t<unix ms>" per app the Store installed and Android confirmed */
#ifndef LORD_DROIDSTORE_ASTORE_H
#define LORD_DROIDSTORE_ASTORE_H

#include "fdindex.h"

#include <stddef.h>
#include <stdint.h>

#define AS_DIR ".local/share/lordos/android/store"
#define AS_REPOS 3
#define AS_REPOS_PUBLIC 2                         /* F-Droid and IzzyOnDroid: listed, switched, browsed */
#define AS_REPO_MICROG 2                          /* microG's repository: only gms and vending, only for the microG switch */
/* the "Comerciales" origin (official vendor APKs from a release-signed list, approved 2026-12-08; acomm.h): an origin of
 * its own, never an FQ_FDROID repository; its switch is in "repos" ("commercial 0|1", on until the person turns it off) */
#define AS_REPO_COMM 3
#define AS_ORIGINS 4
#define AS_MICROG_CERT "9bd06727e62796c0130eb6dab39b73157451582cbd138e86c468acc395d14165"
#define AS_SDK 37                                /* the image is Android 17 (LineageOS 24.0); 36 until 2026-12-14 */
#define AS_APK_MAX (2LL << 30)
#define AS_PKG_MAX 200                           /* the admin helper's and droidicon_pkg_ok's limit */
#define AS_ASSETS_MAX (256LL << 20)              /* the icon and screenshot cache, oldest out first */
#define AS_INSTALLED_MAX 4096

/* ---- the folder ---- */
/* home/AS_DIR and below made 0700 if missing (each level the caller's own, never a link); the store folder's fd, or -1 */
int as_open_dir(const char *home);
/* sub (one name: "floors", "assets", "apk", "tmp", a repository id) under the store folder, made if missing; fd or -1 */
int as_subdir(int store, const char *sub);
/* a small regular file of ours under dir (≤ max bytes) → malloc'd, NUL-terminated; NULL when absent or not ours */
char *as_read_small(int dir, const char *name, size_t max, size_t *len);
/* written aside (".<name>.new", O_EXCL), fsync'd, renamed into place; 0 ok */
int as_write_file(int dir, const char *name, const void *data, size_t n);

/* ---- repositories ---- */
/* the person's switch from "repos": 1 on (the default), 0 off */
int as_repo_on(int store, int repo);
int as_repo_set(int store, int repo, int on);
/* "fdroid" → 0, "izzyondroid" → 1, "microg" → 2, "commercial" → AS_REPO_COMM, else -1 */
int as_repo_index(const char *id);
/* and back; NULL for another number */
const char *as_origin_id(int repo);
/* M2 (LordOS-bridge docs/proto/microg-eval.md): com.google.android.gms and com.android.vending come only from microG's
 * repository, and microG's repository gives nothing else → 1 when repo may offer pkg */
int as_pkg_allowed(int repo, const char *pkg);
/* the one signer an APK of (repo, pkg) must have when it isn't the index's: microG's own certificate for its two packages
 * (index-v2's signer lists the Google certificate microG presents, never a trust anchor); NULL otherwise */
const char *as_signer_pin(int repo, const char *pkg);
int as_microg_pkg(const char *pkg);

/* "<ts> <sha>" → 0 with ts and sha (64 lowercase hex), else -1 */
int as_state_parse(const char *s, size_t n, long long *ts, char sha[65]);
int as_state_load(int repodir, long long *ts, char sha[65]);
int as_state_save(int repodir, long long ts, const char *sha);

/* the floor of (repo id, key): 0 when none */
long long as_floor_load(int store, const char *id, const char *fp);
/* raises it to ts (never lowers); 0 ok */
int as_floor_raise(int store, const char *id, const char *fp, long long ts);
/* the replay rule: 0 when an entry of timestamp ts may be accepted over the floor and the state's timestamp */
int as_replay_check(long long ts, long long floor, long long state_ts);

/* ---- the catalog ---- */
typedef struct {
    const char *code, *name, *minsdk, *target, *abis, *path, *sha, *size, *added, *anti, *beta, *signer, *perms;
} AsVer;
typedef struct { const char *path, *sha, *size; } AsFile;
typedef struct {
    int repo;
    const char *pkg, *name, *summary, *cats, *license, *author, *added, *updated, *source, *web;
    AsFile icon;                                  /* path "" when none */
    const char *desc;                             /* NULL when none */
    int nshots, nv;
    AsFile shot[FD_SHOTS_MAX];
    AsVer v[FD_VERSIONS_MAX];                     /* newest first, as the index lines */
} AsApp;
typedef struct { int repo; const char *id, *name; } AsCat;

typedef struct AsArena AsArena;
typedef struct {
    AsApp *apps;
    int napps, capapps;
    AsCat *cats;
    int ncats, capcats;
    int apps_of[AS_REPOS];                        /* how many apps each repository gave */
    long long ts[AS_REPOS];                       /* each one's entry timestamp (its E line) */
    AsArena *arena;                               /* the fields' bytes */
} AsCatalog;

/* Reads one repository's line index (lines; the last must be an E line naming fp, then nothing) into c: every line
 * checked again with fdline_parse, a D, S or V line only after its own package's A line. A refusal adds nothing.
 * 0 ok (*ts its E line's timestamp, *sha its index sha256), -1 with why. */
int as_catalog_add(AsCatalog *c, int repo, const char *lines, size_t n, const char *fp, long long *ts, char sha[65], char *why, size_t why_n);
void as_catalog_free(AsCatalog *c);
const AsApp *as_find(const AsCatalog *c, int repo, const char *pkg);
/* the version with that code (decimal, compared as numbers), or NULL */
const AsVer *as_find_version(const AsApp *a, long long code);

/* ---- compatibility: what this computer runs (x86-64 only: an APK with no native code, or with x86_64) ---- */
enum { AS_OK = 0, AS_INCOMPATIBLE = 1, AS_TOO_BIG = 2 };
int as_compat(const AsVer *v, int sdk);
int as_abis_ok(const char *abis);
/* a package name LordOS takes (Android's grammar, at most AS_PKG_MAX bytes) */
int as_pkg_ok(const char *s);
/* a decimal versionCode 1..2^63-1 → its value, or -1 */
long long as_code(const char *s);

/* ---- installed.tsv: the Store's own record ---- */
typedef struct { char pkg[AS_PKG_MAX + 1], repo[16]; long long code, at; } AsInst;
/* every good line (grammar-checked; others skipped); the count */
int as_installed_load(int store, AsInst *out, int max);
/* set (code > 0) or delete (code 0) one package's line; 0 ok */
int as_installed_set(int store, const char *pkg, long long code, const char *repo, long long at);
int as_installed_parse(const char *txt, size_t n, AsInst *out, int max);
/* microG's update (QA M-2): 1 when the Store installed pkg from microG's repository at code or newer (nothing to do) */
int as_microg_current(const AsInst *all, int n, const char *pkg, long long code);

/* the asset's cached name: "<sha256>" + ".png" / ".jpg" / ".webp" from the catalog path's extension ("" otherwise) */
int as_asset_name(const char *sha, const char *path, char *out, size_t n);
/* the APK's name in apk/: "<package>_<versionCode>.apk" */
int as_apk_name(const char *pkg, long long code, char *out, size_t n);

/* lord-fdroid --apk's answer "P\t<package>\t<versionCode>\t<signer sha256>\t<minSdk or -1>\t<lineage>\n" → 0 with its
 * parts. The signer is the certificate Android 16 verifies; the lineage (fdindex.h), empty or up to FD_LINEAGE_MAX
 * sha256s oldest first, the older certificates whose proof-of-rotation links up to it all verified. */
int as_parse_p(const char *s, size_t n, char pkg[AS_PKG_MAX + 1], long long *code, char signer[65], int *minsdk,
               char lineage[FD_LINEAGE_MAX][65], int *nlineage);
/* the index's V-line signer want matches the APK when it is the P line's signer or one of its lineage's → 1, else 0 */
int as_p_signer_ok(const char *want, const char *signer, const char lineage[][65], int nlineage);

/* ---- the "Comerciales" origin's records (in commercial/, acomm.h) ----
 * meta.tsv    per app the Store installed from the list, written when Android confirmed it:
 *             "<package>\t<captures>\t<Content-Length or -1>\t<Last-Modified>\t<ETag>\t<sha256>\t<host>"
 *             (captures: the rule's, '|'-joined; empty for a fixed entry; empty Last-Modified/ETag when none came)
 * latest.tsv  the same fields from the last update check (sha256 and host empty) */
typedef struct {
    char pkg[AS_PKG_MAX + 1], caps[2 * 80 + 2], modified[64], etag[200], sha[65], host[254];
    long long length;
} AsMeta;
#define AS_META_MAX 256
int as_meta_parse(const char *txt, size_t n, AsMeta *out, int max);
int as_meta_load(int dir, const char *file, AsMeta *out, int max);
/* sets m (replacing its package's line), or deletes pkg's line when m is NULL; 0 ok */
int as_meta_set(int dir, const char *file, const AsMeta *m, const char *pkg);
const AsMeta *as_meta_find(const AsMeta *all, int n, const char *pkg);
/* whether an update is there for an installed app: fixed (by headers: Content-Length, Last-Modified, ETag where both
 * sides have one) or by the rule's captures; 0 when the last check said nothing */
int as_meta_update(int fixed, const AsMeta *installed, const AsMeta *latest);

#endif
