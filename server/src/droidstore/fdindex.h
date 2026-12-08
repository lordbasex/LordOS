/* fdindex.h — (LordOS copy of LordOS-bridge store/fdroid/fdindex.h, d37c4d9; the parser is fdindex.c, run only in
 * lord-fdroid, the trusted side fdline.c, linked into lord-server.) an F-Droid-format repository's index-v2 to a compact line index, the way LordOS's lord-appstream turns
 * Flathub's AppStream into lines (LordOS server/src/fpakas.h). The parser (fdentry_parse, fdindex_lines) runs only in
 * the sandboxed helper lordos-bridge-fdroid; the reader (fdline_parse) runs on the trusted side and checks every line
 * again before anything shows it.
 *
 * Lines (one per record, '\n' ended, fields tab-separated, never a tab or line break inside a field except in the
 * escaped description):
 *   R <name> <timestamp ms> <packages> <icon path> <icon sha256> <icon size>
 *   C <category id> <name in the person's language>
 *   A <package> <name> <summary> <icon path> <icon sha256> <icon size> <categories,> <license> <author>
 *     <added ms> <lastUpdated ms> <source code URL> <web site URL>
 *   D <package> <description: plain text, "\n" and "\\" escaped>
 *   S <package> <n> <screenshot path> <sha256> <size>                    (phone screenshots, at most FD_SHOTS_MAX)
 *   V <package> <versionCode> <versionName> <minSdk> <targetSdk> <abis,> <apk path> <sha256> <size> <added ms>
 *     <antiFeatures,> <beta 0|1> <signer sha256> <permissions,>         (newest first, at most FD_VERSIONS_MAX)
 *   E <signing certificate sha256> <entry timestamp ms> <index sha256> <packages written> <packages left out>
 *     (written by the helper, last; a line index without it is incomplete and refused)
 *   N <signing certificate sha256> <entry timestamp ms> <entry version> <index sha256> <index size>
 *     (the only line of "--entry" mode: the signed entry alone, so the caller knows which index to fetch)
 *   P <package> <versionCode> <signer certificate sha256> <minSdk or -1> <lineage: sha256s,>
 *     (the only line of "--apk" mode, apk.h: an APK's identity, for the caller to compare with the index's V line;
 *     versionCode is versionCodeMajor << 32 | versionCode, so up to 2^63-1, wider than a V line's 10 digits. The signer
 *     is the certificate Android 16 verifies (v3.1, else v3, else v2, else v1); the lineage, empty or up to
 *     FD_LINEAGE_MAX certificates oldest first, the older certificates whose proof-of-rotation links up to the signer
 *     all verified. The index's signer matches when it equals the signer or one of the lineage's.)
 * Text is in lang ("es-AR": es-AR, es, es-*, then en-US, en, en-*, then the first one). Empty fields stay empty. */
#ifndef LB_FDINDEX_H
#define LB_FDINDEX_H

#include <stddef.h>

#define FD_INDEX_MAX (512L << 20)
#define FD_ENTRY_MAX (256u << 10)
#define FD_PACKAGES_MAX 200000
#define FD_VERSIONS_MAX 6
#define FD_VERSIONS_SCAN 2000
#define FD_SHOTS_MAX 8
#define FD_NAME_MAX 128
#define FD_SUMMARY_MAX 256
#define FD_DESC_MAX 4096
#define FD_PATH_MAX 255
#define FD_URL_MAX 512
#define FD_TEXT_MAX 128
#define FD_LIST_MAX 1024
#define FD_LINE_MAX 16384
#define FD_LINEAGE_MAX 8                 /* a P line's older certificates (apk.h APK_LINEAGE_MAX) */

typedef struct {
    long long timestamp, version, size, packages;
    char name[64];                       /* "/index-v2.json" */
    char sha256[65];
} FdEntry;

/* entry.json (already verified by its signature) → 0 and *e, or -1 with why */
int fdentry_parse(const char *json, size_t len, FdEntry *e, char *why, size_t why_n);

/* index-v2.json (its size and SHA-256 already checked against the entry) → the number of packages written, or -1
 * with why. Calls out for each line (0 to go on). bad (optional) counts packages left out for a bad field. */
long fdindex_lines(const char *json, size_t len, const char *lang,
                   int (*out)(void *ud, const char *line, size_t n), void *ud, long *bad, char *why, size_t why_n);

/* ---- the trusted side ---- */
#define FD_FIELDS_MAX 16
typedef struct {
    char type;                           /* 'R', 'C', 'A', 'D', 'S', 'V', 'E', 'N', 'P' */
    int n;                               /* fields after the type */
    char *f[FD_FIELDS_MAX];              /* pointing into buf */
    char buf[FD_LINE_MAX + 1];
} FdLine;

/* Splits and checks one line (without its '\n'): the field count of its type and every field's shape (package names
 * by Android's grammar, paths, 64-hex digests, decimal numbers, https URLs, printable UTF-8 text, the closed ABI
 * list). → 0 with *l filled (a D line's text decoded), or -1. */
int fdline_parse(const char *line, size_t n, FdLine *l);

/* helpers shared with the CLI */
int fd_package_ok(const char *s);
int fd_path_ok(const char *s);
int fd_hex64_ok(const char *s);
int fd_utf8_text_ok(const char *s, int allow_newline);
/* (LordOS) exported from fdline.c so fdindex.c (the parser) and fdline_parse share them */
int fd_url_ok(const char *s);                         /* "" or an http(s) URL of printable ASCII */
int fd_dec_ok(const char *s, int maxlen);              /* a decimal without leading zero, at most maxlen digits */
int fd_abi_known(const char *s, size_t n);
int fd_category_ok(const char *s);
int fd_lineage_ok(const char *s, const char *signer);  /* a P line's lineage field: "" or 1..FD_LINEAGE_MAX sha256s, */
                                                       /* comma-separated, none twice, none the signer's */

#endif
