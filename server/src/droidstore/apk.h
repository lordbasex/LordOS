/* (LordOS copy of LordOS-bridge store/fdroid/apk.h, e6132b9; keep the two in step.) */
/* apk.h — an APK's identity: its package name, versionCode, minSdkVersion and the SHA-256 of its signer's certificate.
 * Untrusted input, read only inside the sandboxed helper (lordos-bridge-fdroid --apk; LordOS lord-fdroid --apk), so
 * the caller can compare the three against the verified index's V line before the APK goes anywhere near Android.
 *
 * What is read, all of it or a refusal:
 *  - the ZIP's end of central directory (no Zip64, no multi-disk, the central directory right before it), the central
 *    directory (at most APK_CD_MAX bytes), and only the entries needed: AndroidManifest.xml and, without a v2/v3
 *    block, the one v1 signature file. Sizes come from the central directory, the local header must agree, CRC-32
 *    checked after inflating. Two central entries named AndroidManifest.xml are refused.
 *  - the APK Signing Block ("APK Sig Block 42") right before the central directory: both size fields equal, every
 *    ID-value pair inside it, no v2 / v3 / v3.1 ID twice unless both values are the same bytes (Android reads the first;
 *    WhatsApp ships its v3.1 entry twice). The signer is the one Android 17 (SDK APK_SDK) verifies: the v3.1 scheme's
 *    (0x1b93ad61, key rotation for SDK 33+) signer whose [minSdk, maxSdk] contains APK_SDK, else the v3 scheme's
 *    (0xf05368c0) one, else v2's (0x7109871a), else v1. v3 / v3.1 lists hold one signer per SDK range (at most
 *    APK_SIGNERS_MAX, every one checked; the signed and unsigned ranges must be equal; two covering APK_SDK refused);
 *    v2 exactly one signer. A signer's certificate list (at most APK_CERTS_MAX scanned): the first certificate's DER
 *    is hashed. If the magic is there but the block is malformed, the APK is refused (never a fall back to v1). A v3.2
 *    entry (0x70e1c89f, the hybrid ML-DSA scheme Android 17 verifies before v3.1) is refused: its signer can't be read.
 *  - the chosen v3 / v3.1 signer's proof-of-rotation attribute (0x3ba06f8c), if any (apk_lineage): the certificates
 *    the app was signed with before, oldest first. Each link (node i signed by node i-1's key) is verified when it uses
 *    RSA PKCS#1 v1.5 with SHA-256 or SHA-512 (Android IDs 0x0103, 0x0104, 0x0421); a link with another algorithm
 *    Android defines (DSA, ECDSA, RSA-PSS) stays unverified, a wrong signature, a mismatched algorithm, an algorithm
 *    ID Android doesn't define or one the parent's key kind can't make is refused, and so are a
 *    certificate twice, over APK_LINEAGE_MAX older certificates, and a last certificate that isn't the signer's.
 *    id->lineage: the older certificates from which every link up to the signer verified (F-Droid's index may name
 *    an app's original certificate, fdroidserver taking the v3 certificate first, then v2, then v1).
 *  - the v1 signature, when there is one (the signer without v2/v3; beside a signing block, one more signer to check):
 *    exactly one META-INF/<name>.RSA|.DSA|.EC, a DER PKCS#7 SignedData with exactly one SignerInfo (issuer and serial
 *    form); the certificate with that issuer and serial (at most APK_CERTS_MAX scanned) is hashed.
 *  - every signer agrees: every v3.1 / v3 / v2 entry present is read, whichever gives the signer, and every signer's
 *    certificate (each v3.1 and v3 signer of any SDK range, the v2 signer, the v1 signer) must be the chosen signer's
 *    or one of the older certificates in its proof-of-rotation (id->chain); else refused. An APK can't name one key
 *    for SDK APK_SDK and an unrelated one for other SDK ranges or schemes. id->chain also holds the certificates
 *    before a link not verified here (WhatsApp's DSA original): Android verifies every link, DSA / ECDSA / PSS
 *    included, when it installs the APK (ApkSigningBlockUtils.verifyProofOfRotationStruct) and refuses the APK if one
 *    fails, and apksig compares the v1 / v2 signer with the lineage's certificates by their bytes
 *    (V3_SIG_PAST_SIGNERS_MISMATCH). So an older signer reached through such a link is one Android itself vouches for
 *    before it installs; it only passes this check and is never a match for the index (that is id->lineage alone).
 *    A link algorithm that Android doesn't define, or one whose key kind isn't the parent certificate's (RSA, EC, DSA),
 *    is refused, as Android refuses it.
 *  - AndroidManifest.xml (binary XML, at most APK_MANIFEST_MAX inflated): the string pool (UTF-8 or UTF-16), the
 *    resource map, the first start element (must be <manifest> without a namespace), its `package` attribute (no
 *    namespace, a string), android:versionCode (0x0101021b) and android:versionCodeMajor (0x01010576) as typed
 *    integers, and the <uses-sdk> child's android:minSdkVersion (0x0101020c). Android attributes are recognised by
 *    their resource id and by their name in the android namespace; if the two disagree, or one appears twice, refused.
 * apk_identity doesn't verify the APK's own signatures (Android does that at install; apk_verify, below, does for the
 * Store's commercial origin); only identities are compared, and the proof-of-rotation links, which say that an older certificate's holder handed the app over to the signer.
 * Self-contained: the C library, crypto.h (SHA-256, SHA-512, RSA), inflate.h (raw DEFLATE) and jar.h (CRC-32). */
#ifndef LB_APK_H
#define LB_APK_H

#include <stddef.h>
#include <stdint.h>

#define APK_MAX           2147483648ull    /* 2 GiB, the Store's cap */
#define APK_CD_MAX        (16u << 20)      /* the central directory */
#define APK_MANIFEST_MAX  (4u << 20)       /* AndroidManifest.xml, inflated */
#define APK_SIGVAL_MAX    (2u << 20)       /* one v2/v3 value of the signing block */
#define APK_SIGPAIRS_MAX  64               /* ID-value pairs in the signing block */
#define APK_V1SIG_MAX     (1u << 20)       /* the v1 PKCS#7, inflated */
#define APK_CERTS_MAX     64
#define APK_PKG_MAX       255
#define APK_SIGNERS_MAX   8                /* signers in one v3 / v3.1 list */
#define APK_LINEAGE_MAX   8                /* certificates older than the signer in a proof-of-rotation */
#define APK_SDK           37               /* Android 17 (LineageOS 24.0, the only image LordOS ships): the SDK
                                              * whose signer is read; 36 (Android 16) until 2026-12-14 */
#define APK_ATTR_LINEAGE  0x3ba06f8cu      /* the proof-of-rotation attribute of a v3 / v3.1 signer */

/* where the bytes come from: read_at fills buf with exactly n bytes at off → 0, or -1 */
typedef struct {
    int (*read_at)(void *ud, uint64_t off, void *buf, size_t n);
    void *ud;
    uint64_t size;
} ApkSrc;

typedef struct {
    char package[APK_PKG_MAX + 1];
    long long version_code;              /* versionCodeMajor << 32 | versionCode */
    int min_sdk;                         /* -1 when <uses-sdk> or its minSdkVersion is missing */
    char signer[65];                     /* the certificate's SHA-256, lowercase hex */
    int scheme;                          /* 31 (v3.1), 3, 2 or 1: where the signer came from */
    int nlineage;                        /* verified older certificates in lineage (the P line's field 6) */
    char lineage[APK_LINEAGE_MAX][65];   /* their SHA-256s, oldest first */
    int nchain;                          /* every older certificate of the proof-of-rotation, verified link or not */
    char chain[APK_LINEAGE_MAX][65];     /* their SHA-256s, oldest first: only for the every-signer check, never printed
                                          * nor matched against the index (lineage is a tail of chain) */
} ApkId;

/* → 0 with *id filled, or -1 with why */
int apk_identity(const ApkSrc *src, ApkId *id, char *why, size_t why_n);
int apk_identity_mem(const uint8_t *buf, size_t len, ApkId *id, char *why, size_t why_n);
/* fd: a regular file (or memfd) of at most APK_MAX bytes, read with lseek + read only */
int apk_identity_fd(int fd, ApkId *id, char *why, size_t why_n);

/* the binary AndroidManifest.xml alone (tests and fuzz): package, version_code and min_sdk of *id */
int apk_manifest(const uint8_t *x, size_t n, ApkId *id, char *why, size_t why_n);

/* a proof-of-rotation attribute's value (after its 4-byte ID) for the signer certificate (DER) → 0 with
 * id->lineage / id->nlineage and id->chain / id->nchain, or -1 with why (exposed for tests and fuzz) */
int apk_lineage(const uint8_t *val, size_t n, const uint8_t *signer_cert, size_t cert_n, ApkId *id, char *why, size_t why_n);

/* "P\t<package>\t<versionCode>\t<signer>\t<minSdk or -1>\t<lineage: older verified sha256s, comma-separated, oldest
 * first; empty when none>\n" → its length, or -1 if it doesn't fit */
int apk_line(const ApkId *id, char *out, size_t cap);

/* ---- --apk-verify (LordOS-bridge docs/proto/store-commercial-design.md 4.2: the Store's "Comerciales" origin, where no
 * index hash pins the bytes, so the APK's own signature is what is trusted) ----
 * Everything apk_identity reads and refuses, and on top of it, for the signer Android APK_SDK verifies (v3.1, else v3,
 * else v2; a v1-only APK or a block without a signer for APK_SDK is refused):
 *  - its signature algorithm: the best-ranked one Android supports (ApkSigningBlockUtils.compareSignatureAlgorithm:
 *    chunked SHA-512 > verity SHA-256 > chunked SHA-256, the first of a rank) must be RSA PKCS#1 v1.5 with SHA-256
 *    (0x0103) or SHA-512 (0x0104); anything else (RSA-PSS, ECDSA, DSA, a verity algorithm) is refused, never a
 *    weaker record verified in its place. An algorithm twice, or digest records that don't name the same algorithms in
 *    the same order as the signature records, are refused (Android refuses them too);
 *  - its public key field is its first certificate's subjectPublicKeyInfo byte for byte, an RSA key of 1024 to 8192
 *    bits, and the signature verifies over the signed data;
 *  - the content digest it signed: SHA-256 or SHA-512 (the algorithm's) over 1 MiB chunks of the three sections (the
 *    bytes before the signing block, the central directory, the end record with its central directory offset replaced
 *    by the signing block's offset): each chunk hashed as 0xa5 || le32 length || bytes, then 0x5a || le32 count ||
 *    the chunk digests;
 *  - a v3 signer carrying the rotation-min-SDK attribute (0x559f8b02) without a v3.1 block: refused (stripped);
 *  - the proof-of-rotation as apk_identity reads it (links RSA PKCS#1 v1.5 verified, others unverified);
 *  - the native ABIs: central directory names lib/<abi>/<name>.so with abi one of APK_ABIS (others ignored, as
 *    Android ignores them). */
#define APK_ABIS_N 8                     /* arm64-v8a armeabi-v7a armeabi x86_64 x86 riscv64 mips mips64 */
typedef struct {
    ApkId id;
    uint32_t alg;                        /* 0x0103 or 0x0104: what the signer's signature and content digest used */
    unsigned abis;                       /* bit i: APK_ABIS[i] (apk.c) has native code */
} ApkVerified;

int apk_verify(const ApkSrc *src, ApkVerified *v, char *why, size_t why_n);
int apk_verify_mem(const uint8_t *buf, size_t len, ApkVerified *v, char *why, size_t why_n);
int apk_verify_fd(int fd, ApkVerified *v, char *why, size_t why_n);

/* the content digest alone (tests): sections [0, sb_start), [cdoff, eocd), [eocd, size) with the end record's offset
 * field replaced by sb_start; sha512: 0 chunked SHA-256 (32 bytes out), 1 chunked SHA-512 (64) → 0, or -1 */
int apk_content_digest(const ApkSrc *src, uint64_t sb_start, uint64_t cdoff, uint64_t eocd, int sha512, uint8_t out[64]);

/* The helper's output for --apk-verify, written by apk_vlines and read back on the trusted side by apk_vparse (which
 * takes nothing else: every line '\n'-ended, fields tab-separated, in this order, nothing after E):
 *   P <package> <versionCode> <signer sha256> <minSdk or -1> <lineage,>     exactly apk_line's P line
 *   L <i> <sha256> <0|1>       one per certificate older than the signer in its proof-of-rotation (id.chain), oldest
 *                              first, i = 0, 1, …; 1 when every link from it up to the signer verified (it is then in
 *                              P's lineage field, which is the tail of the L lines whose flag is 1), 0 when a link on
 *                              the way isn't verified here (DSA, ECDSA, RSA-PSS: Android verifies those at install)
 *   A <abi,…>                  the native ABIs in APK_ABIS order, comma-separated; empty when there is no native code
 *   E verified <scheme> <alg>  scheme 31, 3 or 2 (where the signer came from), alg 0103 or 0104 (hex) */
int apk_vlines(const ApkVerified *v, char *out, size_t cap);
/* the whole output (n bytes, at most APK_VOUT_MAX) → 0 with *v filled (id.package, version_code, signer, min_sdk,
 * scheme, lineage, chain, alg, abis), or -1 */
#define APK_VOUT_MAX 4096
int apk_vparse(const char *out, size_t n, ApkVerified *v);
/* the ABI's name for bit i (0 <= i < APK_ABIS_N) */
const char *apk_abi_name(int i);

#endif
