/* (LordOS copy of LordOS-bridge store/fdroid/jar.h, d37c4d9; keep the two in step.) */
/* jar.h — the signed entry.jar of an F-Droid-format repository (index-v2), verified against a pinned signing
 * certificate. Untrusted input, parsed only inside the sandboxed helper lordos-bridge-fdroid (fdhelper.c).
 *
 * What is accepted, all of it or nothing:
 *  - a ZIP without Zip64, encryption or multiple disks, at most JAR_ENTRIES_MAX entries, stored or deflated, local and
 *    central headers agreeing, CRC-32 and sizes checked after inflating, no duplicate or unsafe names;
 *  - exactly the entries META-INF/MANIFEST.MF, one META-INF/<X>.SF, its META-INF/<X>.RSA and entry.json;
 *  - <X>.RSA a PKCS#7 SignedData with one certificate and one signer whose issuer and serial are that certificate's,
 *    SHA-256 or SHA-512 digests, an RSA PKCS#1 v1.5 signature over the .SF (or over its authenticated attributes,
 *    whose messageDigest must then be the .SF's digest);
 *  - the certificate's SHA-256 (over its DER) equal to the pinned fingerprint, which is how F-Droid clients name a
 *    repository's key ("fingerprint" in F-Droid's repo links);
 *  - the .SF's "SHA-256-Digest-Manifest" (or SHA-512) equal to the manifest's digest, and the manifest's section for
 *    entry.json carrying entry.json's digest.
 * Every refusal names why. */
#ifndef LB_JAR_H
#define LB_JAR_H

#include <stddef.h>
#include <stdint.h>

#define JAR_MAX (1u << 20)              /* the whole entry.jar */
#define JAR_ENTRIES_MAX 8
#define JAR_ENTRY_MAX (256u << 10)      /* one entry, inflated */

/* buf: the jar; fp: the pinned SHA-256 of the signing certificate. On success → 0 and *json (malloc'd, the caller
 * frees it) / *jsonlen: entry.json's bytes; certfp (65 bytes) receives the certificate's fingerprint in hex. On
 * failure → -1 with why. */
int jar_verify_entry(const uint8_t *buf, size_t len, const uint8_t fp[32], uint8_t **json, size_t *jsonlen,
                     char certfp[65], char *why, size_t why_n);

uint32_t jar_crc32(const uint8_t *p, size_t n);
/* standard base64 with padding; → decoded length or -1 */
long jar_b64(const char *in, size_t n, uint8_t *out, size_t cap);

#endif
