/* acomm.h — the Store's "Comerciales" origin, lord-server's trusted side: official vendor APKs named by a list LordOS signs
 * (approved by the maintainer on 2026-12-08: exceptions C1–C8, on by default, decisions a–f; LordOS-bridge
 * docs/proto/store-commercial-design.md; AGENTS.md "Comerciales"). Pure: no I/O, no JavaScript (tests/acomm_test.c).
 *
 * The list: https://lordos.org/android/commercial-<arch>.json and .json.sig (base64 of the Ed25519 signature over the
 * exact bytes, LordOS release key, as the desktop styles catalog), one per architecture (amd64, arm64). Checked here, in
 * this order, before anything reads it: the signature (ac_sig_verify), the format (ac_parse: "format" 1, "kind"
 * "lordos-android-commercial", "arch" this machine's, "sdk" AC_SDK, every field's grammar and every rule's dialect), the
 * rollback guard (ac_accept: the sequence higher than the highest accepted, or equal with the same bytes). "expires"
 * passed: still used, marked out of date (ac_expired). A field this LordOS doesn't know is ignored (the draft's
 * observed/proof/notes, a citation), never handed on; an unknown value of a field it knows is refused.
 *
 * Top level: format, kind, arch, sdk, sequence (≥ 1), updated, expires (> updated), entries (1..AC_ENTRIES_MAX),
 * revoked (optional, [{package, sha256}] ≤ AC_REVOKED_MAX). Per entry:
 *   id               [a-z][a-z0-9]{0,23}, unique
 *   name, vendor     one line ≤ 80 code points, no control, bidi or invisible character (text_ok)
 *   trademark_owner  the same, or null (no trademark line)
 *   summary          {lang: text ≤ 160} with at least en, es and pt (a language LordOS doesn't know is ignored)
 *   package          Android's package grammar (≤ 200 bytes), unique; never microG's two packages (M2)
 *   signer           {current: [1..4 sha256], original: sha256, lineage: null or [original, …, current[k]] (≤ 9)}
 *   download         {host: one exact DNS name (https, port 443), path: one exact path with {{1}}/{{2}} at most (the
 *                    rule's captures), redirect: null or "github"}. "github": host github.com and a path
 *                    /<org>/<repo>/releases/download/… with the repository literal (no placeholder before
 *                    "releases/download/"); github.com is refused for any other entry
 *   latest           {kind: "fixed"} or {kind: "rule", steps: [1..2 {host, path, source: "body"|"location", regex,
 *                    max ≤ 1 MiB}]}: step 1 has no placeholder; step 2's path and regex may use {{1}}; the download
 *                    path uses at most as many placeholders as there are steps. A github.com step only for a
 *                    "github" entry and only /<org>/<repo>/releases/latest, …/releases/expanded_assets/{{1}} or
 *                    …/releases.atom of the download's repository
 *   version_code_floor  1..2^53, max_size 1..2 GiB, gms "none"|"push"|"required", gms_reason one line ≤ 300
 *   icon             null, or base64 of a PNG of at most AC_ICON_MAX bytes (taken from the APK at list-build time)
 *
 * The install decision (ac_decide, decision (a)): the APK verified by lord-fdroid --apk-verify (its P, L, A and E lines,
 * ac_parse_verify) is accepted only when its package is the entry's; its SDK-37 signer is one of signer.current, or else
 * (a rotation newer than the list) its proof-of-rotation starts with the list's whole lineage and every link from that
 * lineage's last certificate (a current one) up to the signer verified, or, with lineage null, every link from a current
 * certificate (the original is one then) up to the signer verified: a new rotation extends from a current certificate,
 * never from a retired original or an unrelated certificate; versionCode ≥ version_code_floor and ≥ the installed one;
 * minSdk ≤ AC_SDK; no native code, or this machine's ABI among its ABIs (x86_64 on amd64, arm64-v8a on arm64: abis_ok);
 * its size ≤ max_size; its SHA-256 not revoked for that package. */
#ifndef LORD_DROIDSTORE_ACOMM_H
#define LORD_DROIDSTORE_ACOMM_H

#include "acrule.h"
#include "../sec/json.h"

#include <stddef.h>
#include <stdint.h>

#define AC_LIST_HOST "lordos.org"
#define AC_LIST_MAX (4u << 20)              /* the list (35 languages' summaries and 28+ small icons) */
#define AC_SIG_MAX 128
#define AC_ENTRIES_MAX 128
#define AC_REVOKED_MAX 256
#define AC_CURRENT_MAX 4
#define AC_LINEAGE_MAX 9
#define AC_ICON_MAX (16u << 10)
#define AC_PAGE_MAX (1u << 20)
#define AC_APK_MAX (2LL << 30)
/* the SDK of the only Android image LordOS ships: LineageOS 24.0, Android 17 (ro.build.version.sdk=37). A list must say
 * exactly this: Android 16 (SDK 36, LineageOS 23.2) is frozen and its lists were never published, so a list built for
 * another SDK, whose signer.current names the certificates that SDK binds (v3.1 can bind a different signer per SDK
 * range), is refused rather than matched against the signer apk.h reads for APK_SDK (equal by a static assert in acomm.c) */
#define AC_SDK 37
#define AC_VERIFY_LINEAGE_MAX 8
#define AC_VERIFY_OUT_MAX 4096
/* the absolute rollback floor, compiled in: no list below it is ever accepted, even with nothing accepted before (a
 * lost state file). Raise it at a release to the sequence published then. */
#define AC_SEQUENCE_MIN 1u

enum { AC_GMS_NONE = 0, AC_GMS_PUSH = 1, AC_GMS_REQUIRED = 2 };
enum { AC_SRC_BODY = 0, AC_SRC_LOCATION = 1 };

typedef struct {
    const char *host, *path, *regex;
    int source;
    uint32_t max;
} AcStep;

typedef struct {
    const char *id, *name, *vendor, *tm_owner, *pkg, *host, *path, *gms_reason, *icon_b64;
    const JVal *summary;                    /* {lang: text}, checked */
    int github;                             /* download.redirect "github" */
    int ncur;
    char cur[AC_CURRENT_MAX][65];
    char orig[65];
    int nlin;                               /* 0: lineage null */
    char lin[AC_LINEAGE_MAX][65];
    int fixed, nsteps;
    AcStep steps[2];
    long long floor, max_size;
    int gms;
} AcEntry;

typedef struct { char pkg[201]; char sha[65]; } AcRevoked;

typedef struct {
    char *text;                             /* the verified bytes (owned; the entries' strings point into doc) */
    size_t n;
    JDoc doc;
    int have_doc;
    char sha256[65];                        /* of text */
    uint32_t sequence;
    long long updated, expires;             /* unix time */
    int nentries, nrevoked;
    AcEntry e[AC_ENTRIES_MAX];
    AcRevoked revoked[AC_REVOKED_MAX];
} AcList;

/* this machine's list architecture: "amd64" (x86-64), "arm64" (aarch64), NULL otherwise */
const char *ac_arch(void);
/* the list's and its signature's path on AC_LIST_HOST for an architecture ("/android/commercial-amd64.json"); 0 ok */
int ac_list_path(const char *arch, int sig, char *out, size_t n);

/* 0 if sig (base64 of 64 bytes, an optional trailing newline) is a valid Ed25519 signature of the n bytes by pub */
int ac_sig_verify(const uint8_t *text, size_t n, const char *sig, size_t sn, const uint8_t pub[32]);

/* The whole format check of text (n bytes; copied) for arch. 0 with *out filled (ac_free it), -1 with why. */
int ac_parse(const char *text, size_t n, const char *arch, AcList *out, char *why, size_t why_n);
void ac_free(AcList *l);

/* the rollback guard: 0 accept; -1 an older list (lower sequence, or below AC_SEQUENCE_MIN); -2 the same sequence with
 * other bytes. prev_seq 0: nothing accepted yet (the caller's floor is then the cached list's sequence, if one verifies). */
int ac_accept(uint32_t seq, const char *sha, uint32_t prev_seq, const char *prev_sha);
/* "<sequence> <sha256> <checked unix time>" → 0 */
int ac_state_parse(const char *s, size_t n, uint32_t *seq, char sha[65], long long *checked);
int ac_expired(const AcList *l, long long now);

const AcEntry *ac_find(const AcList *l, const char *pkg);
int ac_revoked(const AcList *l, const char *pkg, const char *sha);
/* the entry's summary in lang (its base language, then en), only ever from a key the format check read (a language
 * LordOS knows: "zh-Hans" never falls back to an unchecked "zh", "xx" never reads "xx") */
const char *ac_summary(const AcEntry *e, const char *lang);
/* the icon decoded into out (≤ cap) → its length, or -1 (none, not base64, not a PNG) */
long ac_icon(const AcEntry *e, uint8_t *out, size_t cap);

/* a rule step's path with {{1}} replaced by cap1 (step 2), or the download path with {{1}}/{{2}} replaced by caps
 * (each capture checked with ac_capture_ok and percent-encoded outside RFC 3986 pchar); the result checked again
 * (ac_path_ok). 0 ok. */
int ac_build_path(const char *tmpl, const char *const *caps, int ncaps, char *out, size_t n);

/* lord-fdroid --apk-verify's answer (LordOS-bridge store/fdroid/apk.h apk_vlines; store-commercial-design.md §4.2), every
 * line '\n'-ended, fields tab-separated, in this order, nothing after E:
 *   P\t<package>\t<versionCode>\t<SDK-37 signer sha256>\t<minSdk or -1>\t<lineage,…>   exactly --apk's P line
 *   L\t<i>\t<sha256>\t<0|1>   one per certificate older than the signer in its proof-of-rotation, oldest first, i = 0..;
 *                             1 when every link from it up to the signer verified (those are P's lineage field, in
 *                             order: the L lines' flag-1 tail), 0 when a link on the way isn't verified (DSA, ECDSA, PSS)
 *   A\t<abi,…>               the native ABIs (empty: no native code)
 *   E\tverified\t<31|3|2>\t<0103|0104>   where the signer came from, and its algorithm (RSA PKCS#1 v1.5 SHA-256/512)
 * ac_parse_verify takes nothing else (the same rules as the bridge's apk_vparse). */
typedef struct {
    char pkg[201];
    long long code;
    char signer[65];
    int minsdk;
    int nlin;                               /* the L lines */
    char lin[AC_VERIFY_LINEAGE_MAX][65];
    int linked[AC_VERIFY_LINEAGE_MAX];      /* 1: verified up to the signer */
    char abis[256];
    int scheme;                             /* 31, 3 or 2 */
    int alg;                                /* 0x0103 or 0x0104 */
} AcVerify;
int ac_parse_verify(const char *s, size_t n, AcVerify *v);

/* The decision: NULL accepted, else the error code (android.apkMismatch, android.tooOld, android.incompatible,
 * android.tooBig, android.revoked). installed: the versionCode installed now (0 none). */
const char *ac_decide(const AcList *l, const AcEntry *e, const AcVerify *v, long long size, const char *sha, long long installed);

#endif
