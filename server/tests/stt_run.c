/* stt_run.c — lord-stt without lord-server, for tests/stt_test.sh: the same sttrun.c lord-server uses.
 *
 *   stt-run <helper> <model> <wav 16 kHz mono s16> [lang] [threads]   → prints "ok <lang>\n<text>" or "error <code>" */
#include "../src/stt/sttrun.h"

#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static float *read_wav(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *b = malloc((size_t)len);
    if (!b || fread(b, 1, (size_t)len, f) != (size_t)len) { fclose(f); free(b); return NULL; }
    fclose(f);
    /* find "data" */
    long off = 12;
    while (off + 8 <= len) {
        uint32_t sz = (uint32_t)b[off + 4] | (uint32_t)b[off + 5] << 8 | (uint32_t)b[off + 6] << 16 | (uint32_t)b[off + 7] << 24;
        if (!memcmp(b + off, "data", 4)) {
            size_t ns = sz / 2;
            if ((long)(off + 8 + sz) > len) ns = (size_t)(len - off - 8) / 2;
            float *pcm = malloc(ns * sizeof(float));
            for (size_t i = 0; i < ns; i++) pcm[i] = (float)(int16_t)(b[off + 8 + 2 * i] | b[off + 9 + 2 * i] << 8) / 32768.0f;
            free(b);
            *n = ns;
            return pcm;
        }
        off += 8 + sz + (sz & 1);
    }
    free(b);
    return NULL;
}

int main(int argc, char **argv) {
    if (argc < 4) { fprintf(stderr, "usage: stt-run <helper> <model> <wav> [lang] [threads]\n"); return 2; }
    size_t n = 0;
    float *pcm = read_wav(argv[3], &n);
    if (!pcm) { fprintf(stderr, "stt-run: can't read %s\n", argv[3]); return 2; }
    int fd = open(argv[2], O_RDONLY | O_CLOEXEC);
    if (fd < 0) { perror(argv[2]); return 2; }
    static char text[STT_TEXT_MAX + 1];
    SttAnswer a;
    int rc = stt_run(argv[1], fd, argc > 4 ? argv[4] : "auto", argc > 5 ? atoi(argv[5]) : 4, pcm, n, text, sizeof text, &a, 120000, NULL);
    if (rc || !a.ok) { printf("error %s\n", a.code[0] ? a.code : "helper"); return 1; }
    printf("ok %s\n%s\n", a.lang, text);
    return 0;
}
