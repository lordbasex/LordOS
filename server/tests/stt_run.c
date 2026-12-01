/* stt_run.c — lord-stt without lord-server, for tests/stt_test.sh: the same sttrun.c lord-server uses.
 *
 *   stt-run <helper> <model> <wav 16 kHz mono s16> [lang] [threads]   → prints "ok <lang>\n<text>" or "error <code>"
 *   stt-run --pieces <times> <helper> <model> <wav> [lang] [threads]
 *       the wav <times> times with two seconds of room noise between, fed 100 ms at a time through sttseg.c as a
 *       dictation is, each piece written down as it ends → "piece <n> <from s> <seconds> <text>" lines, then "pieces <n>" */
#include "../src/stt/sttrun.h"
#include "../src/stt/sttseg.h"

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

static struct { const char *helper; int model, threads, count, fail; const char *lang; size_t fed; } P;

static void piece(void *u, const float *pcm, size_t n) {
    (void)u;
    static char text[STT_TEXT_MAX + 1];
    SttAnswer a;
    lseek(P.model, 0, SEEK_SET);
    int rc = stt_run(P.helper, P.model, P.lang, P.threads, pcm, n, text, sizeof text, &a, 120000, NULL);
    if (rc || !a.ok) { printf("error %s\n", a.code[0] ? a.code : "helper"); P.fail = 1; return; }
    if (stt_text_is_filler(text)) { printf("dropped %s\n", text); return; }
    printf("piece %d %.1f %.1f %s\n", ++P.count, (double)(P.fed > n ? P.fed - n : 0) / STT_RATE, (double)n / STT_RATE, text);
}

static int pieces(int argc, char **argv) {
    if (argc < 6) return 2;
    int times = atoi(argv[2]);
    size_t n = 0;
    float *one = read_wav(argv[5], &n);
    if (!one || times < 1 || times > 8) { fprintf(stderr, "stt-run: can't read %s\n", argv[5]); return 2; }
    P.helper = argv[3];
    P.model = open(argv[4], O_RDONLY | O_CLOEXEC);
    if (P.model < 0) { perror(argv[4]); return 2; }
    P.lang = argc > 6 ? argv[6] : "auto";
    P.threads = argc > 7 ? atoi(argv[7]) : 4;
    size_t gap = 2 * STT_RATE, total = times * (n + gap) + gap;
    float *all = malloc(total * sizeof(float));
    uint32_t r = 12345;
    for (size_t i = 0; i < total; i++) { r = r * 1664525u + 1013904223u; all[i] = ((float)(r >> 8) / 8388608.0f - 1.0f) * 0.0015f; }   /* a quiet room */
    for (int t = 0; t < times; t++) for (size_t i = 0; i < n; i++) all[gap + (size_t)t * (n + gap) + i] += one[i];
    SttSeg *s = malloc(sizeof *s);
    stt_seg_init(s);
    for (size_t off = 0; off < total; off += STT_RATE / 10) {
        size_t k = total - off < STT_RATE / 10 ? total - off : STT_RATE / 10;
        P.fed = off + k;
        stt_seg_feed(s, all + off, k, piece, NULL);
    }
    stt_seg_flush(s, piece, NULL);
    printf("pieces %d\n", P.count);
    free(s); free(all); free(one);
    return P.fail;
}

int main(int argc, char **argv) {
    if (argc > 1 && !strcmp(argv[1], "--pieces")) return pieces(argc, argv);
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
