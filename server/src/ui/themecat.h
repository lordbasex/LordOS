/* themecat.h — the desktop styles catalog (lordos.org/themes/catalog.json, docs/design/THEMES-CATALOG.md), checked in
 * C before Settings → Appearance sees any of it (approved by the maintainer on 2026-11-28; AGENTS.md "The desktop
 * styles catalog"). Pure: no I/O, no JavaScript, testable alone (build/themecat-test, which also fuzzes the parser).
 *
 *   - the signature: catalog.json.sig is base64 of the Ed25519 signature over the catalog's exact bytes, made with the
 *     LordOS release key (the same key and form as SHA256SUMS.sig; the catalog's "kind" keeps one from passing as the
 *     other);
 *   - the format: every limit of docs/design/themes-catalog.schema.json for the fields it knows (the id, URL, hash and
 *     text patterns, sizes, counts; a field or a language it doesn't know is ignored, never handed on, so a newer
 *     additive field doesn't make an older LordOS refuse the catalog; "format" other than 1 is the hard break, refused)
 *     and the checks a schema can't say (tools/themes-catalog.mjs
 *     checkCatalog: unique ids, known categories, a zip only for a community style and exactly at its release URL, repo
 *     and screenshots in the repository that matches "official", the same number of points in every language, the
 *     order, a revoked archive not listed, expires after updated), at most TC_CATALOG_MAX bytes;
 *   - the rollback guard: a catalog is accepted only when its sequence is higher than the highest accepted, or equal
 *     with the same bytes (tc_accept);
 *   - the copy JavaScript gets (tc_clean_json): plain values only; the screenshots are reduced to "there is one" and
 *     the zip to its size and SHA-256, so no URL ever reaches JavaScript that could make LordOS fetch anything. */
#ifndef LORD_THEMECAT_H
#define LORD_THEMECAT_H

#include <stddef.h>
#include <stdint.h>

#define TC_CATALOG_MAX (256u * 1024u)       /* the whole catalog */
#define TC_SIG_MAX 128                      /* its signature: 88 bytes of base64 and a newline */
#define TC_THEMES_MAX 256
#define TC_CATS_MAX 32
#define TC_REVOKED_MAX 256
#define TC_URL_MAX 300
#define TC_SHOT_MAX (4u << 20)              /* one screenshot */
#define TC_GALLERY_MAX 8                    /* a style's gallery pictures per mode (lordos.org/themes/) */
#define TC_ZIP_MAX (32u << 20)              /* a community style's source zip (lord-themec's limit) */
#define TC_ZIP_MIN 22
#define TC_ID_MAX 26

typedef struct { int have; char url[TC_URL_MAX + 1]; uint32_t size; char sha256[65]; } TcFile;

typedef struct {
    char id[TC_ID_MAX + 1];
    char version[41];
    char min_lordos[48];
    int official;
    TcFile zip;                             /* community only */
    TcFile shot[2];                         /* 0 dark, 1 light */
} TcTheme;

typedef struct { char id[TC_ID_MAX + 1]; char sha256[65]; char reason[16]; } TcRevoked;

typedef struct {
    uint32_t sequence;
    long long updated, expires;             /* unix time */
    int nthemes, ncats, nrevoked;
    TcTheme themes[TC_THEMES_MAX];
    TcRevoked revoked[TC_REVOKED_MAX];
} TcCatalog;

/* the highest catalog accepted, kept beside the cache (state.json): {"sequence":N,"sha256":"<64 hex>","checked":T}
 * (checked: when it was last fetched and verified, unix time; optional) */
typedef struct { uint32_t sequence; char sha256[65]; long long checked; } TcState;

/* 0 if sig (base64 of 64 bytes, an optional trailing newline) is a valid Ed25519 signature of the n bytes by pub. */
int tc_sig_verify(const uint8_t *cat, size_t n, const char *sig, size_t sn, const uint8_t pub[32]);

/* The whole format check. 0 with *out filled, or -1 with why ("field: reason"). */
int tc_parse(const char *text, size_t n, TcCatalog *out, char *why, size_t why_n);

/* The rollback guard: 0 accept; -1 an older catalog (lower sequence); -2 the same sequence with other bytes.
 * prev NULL or prev->sequence 0: nothing accepted yet. sha: the catalog's SHA-256 in hex. */
int tc_accept(const TcCatalog *c, const char *sha, const TcState *prev);

/* The cleaned copy for JavaScript (see above) into a malloc'd NUL-terminated string, or NULL. now: for "expired";
 * lordos: this LordOS's version, for each style's "compatible" (minLordOS not newer). The text must be the one
 * tc_parse accepted. */
char *tc_clean_json(const char *text, size_t n, const TcCatalog *c, long long now, const char *lordos);

/* a style by id, or NULL */
const TcTheme *tc_find(const TcCatalog *c, const char *id);
/* 1 if the archive (id, sha256 of the zip) is on the revoked list; sha NULL or "": any archive of that id */
int tc_revoked(const TcCatalog *c, const char *id, const char *sha);

/* state.json */
int tc_state_parse(const char *text, size_t n, TcState *s);
size_t tc_state_format(const TcState *s, char *out, size_t n);

/* LordOS versions, dotted numbers ("0.8.9.6.3", "0.8.9.6.3+ws170": anything after a '+' or '-' is ignored):
 * <0, 0, >0 like strcmp */
int tc_version_cmp(const char *a, const char *b);
/* "YYYY-MM-DDThh:mm:ssZ" → unix time, or -1 */
long long tc_time(const char *s);

/* A catalog id: [a-z][a-z0-9_-]{0,25} */
int tc_id_ok(const char *id);

#endif
