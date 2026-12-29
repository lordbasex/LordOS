/* twofish.h — Twofish with a 256-bit key, in CBC, for the .kdbx files other programs made with it. LordOS doesn't make new ones.
 * Written from the published specification (Schneier, Kelsey, Whiting, Wagner, Hall and Ferguson, "Twofish: A 128-Bit Block
 * Cipher", 1998; the algorithm is free for any use). */
#pragma once
#include <stddef.h>
#include <stdint.h>

extern int twofish_plain;      /* for the test: don't use the processor's vectors */
int twofish_vectors(void);     /* the vectors are in use here */

/* in and out may be the same. No padding here. -1: len isn't of whole blocks */
int twofish256_cbc(int enc, const uint8_t key[32], const uint8_t iv[16], const uint8_t *in, uint8_t *out, size_t len);
