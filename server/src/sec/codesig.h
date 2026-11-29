/* codesig.h — verified system code (0.8.2, "System apps immutable", phase 1; see docs/SIGNING.md,
 * "Verified system code").
 *
 * The JavaScript that LordOS runs as its own code — the theme bundles (the shell, the SDK, the
 * runtime and every native app), the login screen, the app host of isolated apps and the system
 * apps in assets/sysapps — is listed with its size and SHA-256 in <root>/code-manifest.json, and
 * that file is signed with the LordOS release key (Ed25519) in <root>/code-manifest.sig (base64 of
 * the 64-byte signature over the exact bytes of the manifest). <root> is the folder that holds
 * assets/ and themes/ (/usr/lib/lordos when installed).
 *
 * lord-server checks the signature at the start of each process, with the public key compiled in, and the hash
 * of every file before it runs it: codesig_load() reads the file from one descriptor (opened under
 * <root>, never following a link out of it), hashes exactly the bytes it read and returns those same
 * bytes, so what is checked is what runs (no TOCTOU).
 *
 * A package update under a running session replaces the manifest pair: codesig_load sees it (the files'
 * dev/inode/size/times changed, or a bundle no longer matches) and codesig_reload reads it again from
 * the same root folder, with the same reader and the same signature check as at the start, and uses it
 * only if it verifies, is owned by root and writable by nobody else, and is not an older version; else
 * the manifest read before stays. Only in the VERIFIED state (never for an unsigned manifest).
 *
 * States:
 *   VERIFIED     signed manifest, signature good: only listed files with the right hash load.
 *   DEVELOPMENT  unsigned manifest (or none) in a development build: hashes are still checked when
 *                there is a manifest; About shows "Development build". A release build
 *                (make RELEASE=1, LORD_CODE_RELEASE) never accepts this state.
 *   INVALID      bad signature, broken manifest, or an unsigned/missing one in a release build:
 *                nothing loads and the session shows the recovery screen.
 *
 * Package manifests (0.8.9.6.3, approved by the maintainer on 2026-11-28; docs/SIGNING.md "Package manifests"):
 * a package that LordOS ships apart from lordos (only lordos-themes: Classic, Workspaces and Luna) lists its own
 * code in <root>/code-manifest.d/<package>.json, signed with the same release key in <package>.sig. Which paths a
 * package may list is a table compiled in here (codesig_pkg_owner): lordos-themes → themes/<id>/ for those three
 * ids only. A path in a package's territory is checked against that package's manifest only, every other path
 * against code-manifest.json only, so one path is never decided by two manifests. A package manifest is refused
 * whole (logged, recorded as a refusal, the core state unchanged) when it lists a path outside its territory
 * ("claims a core path"), names another package or none, has no "lordos" version, has a bad signature, or is
 * unsigned in a release build or next to a signed code-manifest.json. Its files are checked only while its
 * "lordos" equals the version of the code-manifest.json in use (a theme bundle embeds that release's SDK). The
 * same reader, owner rules, "not older" rule and rate limit as the core pair apply to a reload of each package
 * pair. The core manifest itself may never carry a "package" field. */
#ifndef LORD_SEC_CODESIG_H
#define LORD_SEC_CODESIG_H

#include <stddef.h>
#include <stdint.h>

#define CODE_MANIFEST     "code-manifest.json"
#define CODE_SIGNATURE    "code-manifest.sig"
#define CODE_KIND         "lordos-system-code"
#define CODE_MANIFEST_MAX (1u << 20)        /* bytes */
#define CODE_FILES_MAX    4096
#define CODE_FILE_MAX     (64u << 20)       /* one bundle */
#define CODE_PATH_MAX     200
#define CODE_PKG_DIR      "code-manifest.d"   /* <root>/code-manifest.d/<package>.json + .sig */
#define CODE_PKGS_MAX     4                   /* size of the compiled-in package table, at most */

typedef enum { CODE_UNCHECKED, CODE_VERIFIED, CODE_DEVELOPMENT, CODE_INVALID } CodeState;

typedef struct {
    char path[CODE_PATH_MAX + 1];
    uint64_t size;
    uint8_t sha256[32];
} CodeFile;

typedef struct {
    CodeFile *files;            /* sorted by path (the manifest must already be sorted) */
    int nfiles;
    char version[32];
    int signed_ok;              /* 1 if the signature was checked and is good */
    char package[32];           /* a package manifest: its package ("" for code-manifest.json) */
    char lordos[32];            /* a package manifest: the lordos version it was built with */
} CodeManifest;

/* ---- pure functions (server/tests/codesig_test.c) ---- */

/* Parses and checks a manifest. sig/siglen: the text of code-manifest.sig, or NULL when there is none
 * (then signed_ok = 0). With a signature, it must verify with pub over json[0..len). 0 on success;
 * err gets the reason. Strict: format 1, kind "lordos-system-code", relative paths of
 * [A-Za-z0-9._+-/] without "." or ".." parts, strictly sorted, sizes ≤ CODE_FILE_MAX, 64 lowercase
 * hex digits, at most CODE_FILES_MAX files. */
int  codesig_parse(const char *json, size_t len, const char *sig, size_t siglen, const uint8_t pub[32],
                   CodeManifest *out, char *err, size_t errlen);
/* The same for package pkg's manifest (an index of the compiled-in table): also "package" must be its name,
 * "lordos" a version, and every path inside its territory. codesig_parse refuses any manifest with "package". */
int  codesig_parse_pkg(const char *json, size_t len, const char *sig, size_t siglen, const uint8_t pub[32], int pkg,
                       CodeManifest *out, char *err, size_t errlen);
/* The compiled-in package table. */
int  codesig_pkg_count(void);
const char *codesig_pkg_name(int pkg);
int  codesig_pkg_find(const char *name);         /* its index, -1 when it isn't in the table */
/* The package whose territory holds rel (a relative path), -1 when it is LordOS's core code. */
int  codesig_pkg_owner(const char *rel);
void codesig_free(CodeManifest *m);
const CodeFile *codesig_find(const CodeManifest *m, const char *rel);
/* 0 if buf is exactly the listed file rel; otherwise why ("not listed", "size", "hash"). */
int  codesig_check_buf(const CodeManifest *m, const char *rel, const void *buf, size_t len, char *why, size_t n);
/* Base64 (standard alphabet, padding, optional trailing newline) of exactly 64 bytes. 0 ok. */
int  codesig_sig_decode(const char *text, size_t len, uint8_t out[64]);

/* ---- the process's state ---- */

/* Loads <assets_dir>/../code-manifest.json once (later calls do nothing). Returns the state. */
CodeState codesig_init(const char *assets_dir);
/* For tests and --check-code: the same with an explicit root, key and policy (release = 1 refuses
 * DEVELOPMENT). Replaces any previous state. */
CodeState codesig_init_root(const char *root, const uint8_t pub[32], int release);
CodeState codesig_state(void);
const char *codesig_state_name(CodeState s);     /* "verified", "development", "invalid", "unchecked" */
const char *codesig_root(void);
const char *codesig_reason(void);                /* why INVALID (or a DEVELOPMENT detail) */
const CodeManifest *codesig_manifest(void);      /* the one in use, NULL without; stays valid until the next codesig_init_root */
/* Package pkg's manifest in use (NULL: not installed or refused; codesig_pkg_reason says which), as above. */
const CodeManifest *codesig_pkg_manifest(int pkg);
const char *codesig_pkg_reason(int pkg);         /* "" when one is in use */
int codesig_pkg_refused(int pkg);                /* 1 if its manifest was there but refused */
int codesig_files_in_use(void);                  /* files listed by the core manifest and the packages' in use */
int codesig_release_build(void);                 /* 1 if built with RELEASE=1 */
/* Reads the manifest pair again if it is no longer the one in use (see above). 1: a newer (or the
 * same version's) signed manifest is now in use; 0: nothing changed, or not now (each pair on disk is
 * read once, reads are at least a second apart); -1: refused, the manifest in use stays. Thread-safe;
 * codesig_load calls it, so callers rarely need to. */
int codesig_reload(void);
/* How many manifests replaced the login one in this process (a refused theme may be tried again
 * after it changes). */
unsigned codesig_generation(void);
/* dpkg's version order (<0, 0, >0): a reload never takes an older manifest. */
int codesig_version_cmp(const char *a, const char *b);
#ifdef LORD_CODESIG_TEST
#include <sys/types.h>
/* codesig-test only: who must own the manifest pair for a reload (root otherwise) and the
 * minimum time between two reads (1000 ms otherwise). */
void codesig_test_policy(uid_t owner, int interval_ms);
#endif
double codesig_ms(void);                         /* time spent verifying in this process */

/* Reads one file of LordOS's code. On success returns a malloc'd, NUL-terminated buffer with exactly
 * the bytes that were hashed (len set). On refusal returns NULL, records the refusal (see below),
 * logs it and fills why. max: largest size accepted. */
char *codesig_load(const char *path, size_t max, size_t *len, char *why, size_t whylen);

/* Refusals of this process, for the "This LordOS component was modified" notification. */
typedef struct { char path[CODE_PATH_MAX + 1]; char reason[96]; int reported; } CodeRefusal;
int codesig_refused_count(void);
CodeRefusal *codesig_refused(int i);

/* The LordOS release key (tools/release/lordos-release.pub.pem), raw 32 bytes. */
extern const uint8_t codesig_release_key[32];
/* The key this build trusts: the release key, or a test build's CODE_PUBKEY. */
const uint8_t *codesig_key(void);

#endif
