/* (LordOS copy of LordOS-bridge store/fdroid/inflate.h, d37c4d9; keep the two in step.) */
/* inflate.h — raw DEFLATE (RFC 1951) decoder for the entries of a signed F-Droid entry.jar. Untrusted input: every read
 * is bounds-checked, the output never passes outcap, and a stream that ends early, uses a reserved block type, an
 * incomplete or over-subscribed Huffman code or a distance before the start of the output is refused. */
#ifndef LB_INFLATE_H
#define LB_INFLATE_H

#include <stddef.h>
#include <stdint.h>

/* Decodes in[0..inlen) into out[0..outcap). → the number of bytes written, or -1 on any error (including output that
 * would pass outcap). Bytes after the final block are ignored. */
long lb_inflate(const uint8_t *in, size_t inlen, uint8_t *out, size_t outcap);

#endif
