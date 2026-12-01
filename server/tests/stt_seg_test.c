/* stt_seg_test.c — src/stt/sttseg.c: a dictation cut into pieces at the pauses. Made-up audio: "speech" is a 220 Hz tone
 * with a syllable rhythm, the room is white noise. Built with ASan and UBSan (server/mk/stt.mk). */
#include "../src/stt/sttseg.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint32_t rnd = 7;
static float noise(float amp) { rnd = rnd * 1664525u + 1013904223u; return ((float)(rnd >> 8) / 8388608.0f - 1.0f) * amp; }

typedef struct { float *p; size_t n, cap; } Buf;
static void room(Buf *b, double secs, float amp) {
    size_t k = (size_t)(secs * STT_RATE);
    b->p = realloc(b->p, (b->n + k) * sizeof(float));
    for (size_t i = 0; i < k; i++) b->p[b->n++] = noise(amp);
}
/* speech: a tone in syllables (0.16 s on, 0.06 s off) over the room */
static void speech(Buf *b, double secs, float amp, float room_amp) {
    size_t k = (size_t)(secs * STT_RATE);
    b->p = realloc(b->p, (b->n + k) * sizeof(float));
    for (size_t i = 0; i < k; i++) {
        double t = (double)i / STT_RATE;
        int on = fmod(t, 0.22) < 0.16;
        b->p[b->n++] = (on ? amp * (float)sin(2 * M_PI * 220 * t) : 0) + noise(room_amp);
    }
}

#define MAXP 64
static struct { size_t n[MAXP], at[MAXP]; double rms[MAXP]; int count; size_t fed; } G;
static void got(void *u, const float *pcm, size_t n) {
    (void)u;
    if (G.count >= MAXP) return;
    double s = 0;
    for (size_t i = 0; i < n; i++) s += (double)pcm[i] * pcm[i];
    G.n[G.count] = n;
    G.at[G.count] = G.fed;
    G.rms[G.count] = sqrt(s / (double)n);
    G.count++;
}

/* fed as the microphone is: step samples at a time */
static SttSeg *S;
static void run(const Buf *b, size_t step, int flush) {
    memset(&G, 0, sizeof G);
    stt_seg_init(S);
    for (size_t off = 0; off < b->n; off += step) {
        size_t k = b->n - off < step ? b->n - off : step;
        G.fed = off + k;
        stt_seg_feed(S, b->p + off, k, got, NULL);
    }
    if (flush) stt_seg_flush(S, got, NULL);
}
static double secs(size_t n) { return (double)n / STT_RATE; }

int main(void) {
    S = malloc(sizeof *S);
    Buf b = { 0 };

    /* 1: two sentences with a pause between: two pieces, in order, each about its sentence plus the padding */
    room(&b, 1.0, 0.001f); speech(&b, 3.0, 0.1f, 0.001f); room(&b, 2.0, 0.001f); speech(&b, 2.0, 0.1f, 0.001f); room(&b, 2.0, 0.001f);
    run(&b, 1600, 0);
    CHECK(G.count == 2, "two sentences: %d pieces", G.count);
    CHECK(G.count == 2 && secs(G.n[0]) > 3.0 && secs(G.n[0]) < 3.8, "the first is its sentence and the padding: %.2f s", secs(G.n[0]));
    CHECK(G.count == 2 && secs(G.n[1]) > 2.0 && secs(G.n[1]) < 2.8, "the second: %.2f s", secs(G.n[1]));
    /* the first came out a pause after its last word (at 4.0 s + 1.2 s), while the second sentence wasn't said yet */
    CHECK(G.count == 2 && secs(G.at[0]) > 5.1 && secs(G.at[0]) < 5.5, "the first piece ended at %.2f s", secs(G.at[0]));
    CHECK(G.count == 2 && G.at[0] < G.at[1], "in order");
    size_t n0 = G.n[0], n1 = G.n[1];
    /* the same whatever the size of what the microphone hands over */
    run(&b, 37, 0);
    CHECK(G.count == 2 && G.n[0] == n0 && G.n[1] == n1, "37 samples at a time: the same pieces");
    run(&b, b.n, 0);
    CHECK(G.count == 2 && G.n[0] == n0 && G.n[1] == n1, "all at once: the same pieces");

    /* 2: a short pause (0.6 s) inside a sentence doesn't cut it */
    b.n = 0;
    room(&b, 0.5, 0.001f); speech(&b, 2.0, 0.1f, 0.001f); room(&b, 0.6, 0.001f); speech(&b, 2.0, 0.1f, 0.001f); room(&b, 1.5, 0.001f);
    run(&b, 1600, 0);
    CHECK(G.count == 1 && secs(G.n[0]) > 4.6 && secs(G.n[0]) < 5.4, "a short pause: one piece of %.2f s (%d)", G.count ? secs(G.n[0]) : 0, G.count);

    /* 3: only the room, quiet or noisy: nothing */
    b.n = 0; room(&b, 20, 0.001f);
    run(&b, 1600, 1);
    CHECK(G.count == 0, "a quiet room: %d pieces", G.count);
    CHECK(stt_seg_idle_ms(S) >= 19000, "and the quiet is counted: %lu ms", stt_seg_idle_ms(S));
    b.n = 0; room(&b, 20, 0.03f);
    run(&b, 1600, 1);
    CHECK(G.count == 0, "a noisy room (a fan): %d pieces", G.count);
    b.n = 0; room(&b, 3, 0.001f); room(&b, 30, 0.03f);         /* the noise starts later (a fan turned on) */
    run(&b, 1600, 1);
    CHECK(G.count <= 1 && (!G.count || secs(G.n[0]) < 8), "noise that starts later is the room within seconds: %d pieces, %.1f s", G.count, G.count ? secs(G.n[0]) : 0);

    /* 4: speech over a noisy room is still cut at its pauses */
    b.n = 0;
    room(&b, 1.0, 0.01f); speech(&b, 3.0, 0.15f, 0.01f); room(&b, 2.0, 0.01f); speech(&b, 3.0, 0.15f, 0.01f); room(&b, 2.0, 0.01f);
    run(&b, 1600, 0);
    CHECK(G.count == 2, "a noisy room: %d pieces", G.count);

    /* 5: a click or a cough (under 200 ms) is not a piece */
    b.n = 0; room(&b, 1.0, 0.001f); speech(&b, 0.08, 0.3f, 0.001f); room(&b, 3.0, 0.001f);
    run(&b, 1600, 1);
    CHECK(G.count == 0, "a click: %d pieces", G.count);

    /* 6: Stop while speaking: what was said is the last piece, whole */
    b.n = 0; room(&b, 0.5, 0.001f); speech(&b, 2.5, 0.1f, 0.001f);
    run(&b, 1600, 0);
    CHECK(G.count == 0, "still speaking: nothing yet");
    stt_seg_flush(S, got, NULL);
    CHECK(G.count == 1 && secs(G.n[0]) > 2.5 && secs(G.n[0]) < 3.0, "Stop: the rest, %.2f s", G.count ? secs(G.n[0]) : 0);
    stt_seg_flush(S, got, NULL);
    CHECK(G.count == 1, "nothing twice");

    /* 7: speaking without a pause: cut at the longest piece, at the quietest point of the last seconds, nothing lost */
    b.n = 0; room(&b, 0.5, 0.001f); speech(&b, 24.0, 0.1f, 0.001f);
    size_t dip = b.n;
    room(&b, 0.5, 0.001f);                                      /* a breath at 24.5 s: shorter than a pause */
    speech(&b, 40.0, 0.1f, 0.001f); room(&b, 2.0, 0.001f);
    run(&b, 1600, 1);
    CHECK(G.count >= 3, "65 s without a pause: %d pieces", G.count);
    size_t total = 0;
    int longest_ok = 1;
    for (int i = 0; i < G.count; i++) { total += G.n[i]; if (G.n[i] > STT_SEG_MAX_SAMPLES) longest_ok = 0; }
    CHECK(longest_ok, "no piece longer than %d s", STT_SEG_MAX_SECONDS);
    CHECK(G.count && llabs((long long)G.n[0] - (long long)(dip + STT_RATE / 4)) < STT_RATE / 2, "the first cut is in the breath: %.2f s (the breath at %.2f)", G.count ? secs(G.n[0]) : 0, secs(dip));
    CHECK(secs(total) > 64.0 && secs(total) < 66.0, "everything said is in a piece: %.1f s of 65", secs(total));

    /* 8: quiet speech in a quiet room, loud speech: both heard */
    b.n = 0; room(&b, 1.0, 0.0005f); speech(&b, 2.0, 0.012f, 0.0005f); room(&b, 2.0, 0.0005f);
    run(&b, 1600, 0);
    CHECK(G.count == 1, "quiet speech: %d pieces", G.count);
    b.n = 0; room(&b, 1.0, 0.002f); speech(&b, 2.0, 0.9f, 0.002f); room(&b, 2.0, 0.002f);
    run(&b, 1600, 0);
    CHECK(G.count == 1, "loud speech: %d pieces", G.count);

    /* 9: speaking from the first instant (the room couldn't be measured): still heard, still cut */
    b.n = 0; speech(&b, 3.0, 0.1f, 0.001f); room(&b, 2.0, 0.001f); speech(&b, 2.0, 0.1f, 0.001f); room(&b, 2.0, 0.001f);
    run(&b, 1600, 0);
    CHECK(G.count == 2 && secs(G.n[0]) > 2.0, "speech at once: %d pieces, %.2f s", G.count, G.count ? secs(G.n[0]) : 0);

    /* 10: samples that aren't numbers or are out of range are quiet, never a crash; a long random feed stays in bounds */
    b.n = 0; room(&b, 2.0, 0.001f);
    for (size_t i = 0; i < b.n; i += 3) b.p[i] = i % 2 ? NAN : (i % 5 ? INFINITY : 7.0f);
    run(&b, 1600, 1);
    CHECK(G.count == 0, "not numbers: %d pieces", G.count);
    stt_seg_init(S);
    memset(&G, 0, sizeof G);
    for (int round = 0; round < 4000; round++) {
        float chunk[997];
        rnd = rnd * 1664525u + 1013904223u;
        float amp = (rnd >> 28) < 6 ? 0.2f : 0.001f;
        size_t k = 1 + (rnd >> 12) % 997;
        for (size_t i = 0; i < k; i++) chunk[i] = noise(amp);
        G.count = 0;
        stt_seg_feed(S, chunk, k, got, NULL);
        for (int i = 0; i < G.count; i++) if (G.n[i] > STT_SEG_MAX_SAMPLES || !G.n[i]) { fails++; printf("FAIL fuzz: a piece of %zu samples\n", G.n[i]); }
        if (S->n > STT_SEG_MAX_SAMPLES || S->nf > STT_SEG_MAX_FRAMES) { fails++; printf("FAIL fuzz: out of bounds\n"); break; }
    }
    checks++;

    /* the lines Whisper writes for no words */
    CHECK(stt_text_is_filler("Subtítulos realizados por la comunidad de Amara.org"), "Amara's credit (es)");
    CHECK(stt_text_is_filler("Subtitles by the Amara.org community"), "Amara's credit (en)");
    CHECK(stt_text_is_filler("Thank you for watching!") && stt_text_is_filler("¡Gracias por ver el vídeo!"), "thanks for watching");
    CHECK(stt_text_is_filler("...") && stt_text_is_filler("."), "only punctuation");
    CHECK(!stt_text_is_filler("Gracias por la información.") && !stt_text_is_filler("Thank you.") && !stt_text_is_filler("Hola, ¿qué tal?"), "what a person says stays");
    CHECK(!stt_text_is_filler("") && !stt_text_is_filler(NULL), "nothing is not filler");
    char longtext[400];
    memset(longtext, 'a', sizeof longtext - 1);
    longtext[sizeof longtext - 1] = 0;
    memcpy(longtext + 100, " amara.org ", 11);
    CHECK(!stt_text_is_filler(longtext), "a long text that names it stays");

    free(b.p); free(S);
    printf("stt-seg-test: %d/%d checks passed\n", checks - fails, checks);
    return fails ? 1 : 0;
}
