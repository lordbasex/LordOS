/* age_tool.c — src/backup/age.c on stdin and stdout, for tests/age_vectors.py: seal PUB, open KEY…, public KEY, text KEY (in hexadecimal).
 * It ends with 0, or 1 AGE_EBAD, 2 AGE_ENOKEY, 3 AGE_EIO; what was given before a failure is in the output, as it would be to a program. */
#include "backup/age.h"
#include "pkg/crypto.h"

#include <stdio.h>
#include <string.h>

static long from(void *ud, uint8_t *p, size_t n) { size_t k = fread(p, 1, n, ud); return k < n && ferror((FILE *)ud) ? -1 : (long)k; }
static int to(void *ud, const uint8_t *p, size_t n) { return fwrite(p, 1, n, ud) != n; }

int main(int argc, char **argv) {
    static uint8_t k[16][32];
    int n = argc - 2 > 16 ? 16 : argc - 2;
    for (int i = 0; i < n; i++) if (strlen(argv[i + 2]) != 64 || hex_decode(argv[i + 2], k[i], 32)) return 9;
    if (n < 1) return 9;
    if (!strcmp(argv[1], "public")) { uint8_t p[32]; char h[65]; age_public(k[0], p); hex_encode(p, 32, h); puts(h); return 0; }
    if (!strcmp(argv[1], "text")) { char t[AGE_KEY_TEXT]; age_key_text(k[0], t); puts(t); return 0; }
    int r = !strcmp(argv[1], "seal") ? age_seal(k[0], from, stdin, to, stdout) : !strcmp(argv[1], "open") ? age_open((const uint8_t (*)[32])k, n, from, stdin, to, stdout) : -9;
    return fflush(stdout) ? 3 : -r;
}
