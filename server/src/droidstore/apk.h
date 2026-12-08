/* (LordOS copy of LordOS-bridge store/fdroid/apk.h, 2073988; keep the two in step.) */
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
 *    ID-value pair inside it, no ID twice. The signer: the v3 scheme's (0xf05368c0) if present, else v2's (0x7109871a):
 *    exactly one signer, its signed data's certificate list (at most APK_CERTS_MAX scanned), the first certificate's
 *    DER hashed. If the magic is there but the block is malformed, the APK is refused (never a fall back to v1).
 *    v3.1 (0x1b93ad61, key rotation for newer SDKs) is not read: F-Droid's index names the v3/v2/v1 signer
 *    (fdroidserver takes the v3 certificate first, then v2, then v1), and that is what is compared.
 *  - without v2/v3: exactly one META-INF/<name>.RSA|.DSA|.EC, a DER PKCS#7 SignedData with exactly one SignerInfo
 *    (issuer and serial form); the certificate with that issuer and serial (at most APK_CERTS_MAX scanned) is hashed.
 *  - AndroidManifest.xml (binary XML, at most APK_MANIFEST_MAX inflated): the string pool (UTF-8 or UTF-16), the
 *    resource map, the first start element (must be <manifest> without a namespace), its `package` attribute (no
 *    namespace, a string), android:versionCode (0x0101021b) and android:versionCodeMajor (0x01010576) as typed
 *    integers, and the <uses-sdk> child's android:minSdkVersion (0x0101020c). Android attributes are recognised by
 *    their resource id and by their name in the android namespace; if the two disagree, or one appears twice, refused.
 * Signatures are not verified cryptographically (Android does that at install); only identities are compared.
 * Self-contained: the C library, crypto.h (SHA-256), inflate.h (raw DEFLATE) and jar.h (CRC-32). */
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
    int scheme;                          /* 3, 2 or 1: where the signer came from */
} ApkId;

/* → 0 with *id filled, or -1 with why */
int apk_identity(const ApkSrc *src, ApkId *id, char *why, size_t why_n);
int apk_identity_mem(const uint8_t *buf, size_t len, ApkId *id, char *why, size_t why_n);
/* fd: a regular file (or memfd) of at most APK_MAX bytes, read with lseek + read only */
int apk_identity_fd(int fd, ApkId *id, char *why, size_t why_n);

/* the binary AndroidManifest.xml alone (tests and fuzz): package, version_code and min_sdk of *id */
int apk_manifest(const uint8_t *x, size_t n, ApkId *id, char *why, size_t why_n);

/* "P\t<package>\t<versionCode>\t<signer>\t<minSdk or -1>\n" → its length, or -1 if it doesn't fit */
int apk_line(const ApkId *id, char *out, size_t cap);

#endif
