/* vstb.h — stb_image (vendored) inside lord-vault, with memory in the secrets arena
 * (smem.h): a decompressed KDBX or the photo of a QR code never goes through the libc heap.
 * The stb symbols stay static (they do not clash with those of ui/stb.c). */
#ifndef LORD_VAULT_VSTB_H
#define LORD_VAULT_VSTB_H

#include <stddef.h>
#include <stdint.h>

/* gzip (RFC 1952, like KDBX's) → bytes in smem (free with sm_free); NULL if invalid or larger than max bytes: it never
 * allocates more than that, nor more than the file says it holds. */
uint8_t *vstb_gunzip(const uint8_t *in, size_t len, size_t max, size_t *outlen);
/* The size a gzip says it has once inflated (its trailer; vstb_gunzip checks it). 0 if it isn't one. */
size_t vstb_gunzip_size(const uint8_t *in, size_t len);
/* PNG or JPEG → 0xAARRGGBB pixels in smem (w*h); NULL on failure (max side 8192). */
uint32_t *vstb_decode_argb(const uint8_t *in, size_t len, int *w, int *h);

#endif
