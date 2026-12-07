/* dictate_test.c — src/stt/dictate.c with a made-up microphone and a made-up lord-stt: a dictation written piece by
 * piece while listening goes on. The microphone is a real ring (media/aring.h) this test writes 48 kHz audio into;
 * stt_run is a stub that takes a moment and answers "p<n>". Checks the order of the pieces, what dictate_take gives and
 * when, Stop, Cancel, the limits (two minutes, a long silence), a failing helper, a restriction, and that only the
 * owner is served. Built with ASan and UBSan (server/mk/stt.mk). */
#include "../src/stt/dictate.h"
#include "../src/stt/sttrun.h"
#include "../src/stt/sttseg.h"
#include "../src/media/media_int.h"
#include "../src/media/aring.h"
#include "../src/sec/restrict.h"
#include "../src/fw/rules.h"

#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL "); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ---- the made-up world ---- */
static ARingHdr *ring;
static int blocked, stt_fail_at, stt_calls, stt_ms = 30, mic_on, srcs;
static float stt_secs[64];

MediaSrc *media_src_new(int kind, const char *app) { (void)kind; (void)app; srcs++; return calloc(1, sizeof(MediaSrc)); }
void media_src_close(MediaSrc *s) { srcs--; free(s); }
MAudio *maudio_open(int rec, const char *app, const char *title, const char *role, int *ring_fd) {
    (void)rec; (void)app; (void)title; (void)role;
    size_t len = ar_bytes(1u << 18);
    int fd = memfd_create("ring", MFD_CLOEXEC);
    if (fd < 0 || ftruncate(fd, (off_t)len)) return NULL;
    ring = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    memset(ring, 0, AR_HDR);
    ring->magic = AR_MAGIC; ring->rate = AR_RATE; ring->channels = 1; ring->size = 1u << 18;
    *ring_fd = fd;
    return (MAudio *)(intptr_t)1;
}
void maudio_mic_drain(MAudio *a) { (void)a; }
int maudio_failed(const MAudio *a) { (void)a; return 0; }
int restrict_blocks(const char *fwid, uint32_t flag) { (void)fwid; return flag == FW_R_NO_MIC && blocked; }
int restrict_blocks_pkg(const char *id, uint32_t flag) { (void)id; return flag == FW_R_NO_MIC && blocked; }
int stt_helper_path(char *out, size_t cap) { snprintf(out, cap, "/nonexistent/lord-stt"); return 0; }
unsigned stt_models_installed(const char *dir) { (void)dir; return 1; }
int stt_model_open(const char *dir, const SttModel **id) { (void)dir; (void)id; return open("/dev/null", O_RDONLY | O_CLOEXEC); }
int stt_run(const char *helper, int model_fd, const char *lang, int threads, const float *pcm, size_t n, char *text, size_t cap,
            SttAnswer *ans, long deadline_ms, volatile int *cancel) {
    (void)helper; (void)model_fd; (void)threads; (void)deadline_ms;
    volatile float touch = 0;
    for (size_t i = 0; i < n; i += 997) touch += pcm[i];        /* the audio is all there (ASan) */
    for (int i = 0; i < stt_ms / 5; i++) { if (cancel && *cancel) { snprintf(ans->code, sizeof ans->code, "cancelled"); return -1; } usleep(5000); }
    int k = __atomic_add_fetch(&stt_calls, 1, __ATOMIC_SEQ_CST);
    if (k < 64) stt_secs[k] = (float)n / STT_RATE;
    if (stt_fail_at && k == stt_fail_at) { snprintf(ans->code, sizeof ans->code, "timeout"); return -1; }
    snprintf(text, cap, "p%d", k);
    ans->ok = 1;
    snprintf(ans->lang, sizeof ans->lang, "%s", strcmp(lang, "auto") ? lang : "en");
    return 0;
}
static void on_mic(const char *app, int on) { (void)app; mic_on += on ? 1 : -1; }

/* ---- the person ---- */
static uint32_t rnd = 3;
static double phase;
/* secs of the room, or of speech (a tone in syllables) over it, into the ring at 48 kHz; the main loop ticks as it goes */
static void say(double secs, int speech) {
    size_t total = (size_t)(secs * AR_RATE);
    int16_t buf[4800];
    while (total) {
        size_t k = total < 4800 ? total : 4800;
        for (size_t i = 0; i < k; i++) {
            rnd = rnd * 1664525u + 1013904223u;
            double v = ((double)(rnd >> 8) / 8388608.0 - 1.0) * 0.001;
            phase += 1.0 / AR_RATE;
            if (speech && fmod(phase, 0.22) < 0.16) v += 0.1 * sin(2 * M_PI * 220 * phase);
            buf[i] = (int16_t)(v * 32767);
        }
        if (ring) ar_write(ring, buf, k * sizeof(int16_t));
        dictate_tick();
        total -= k;
    }
}
static int has(const char *json, const char *what) { return json && strstr(json, what) != NULL; }
/* waits (at most 3 s) until the state says what */
static int until(int owner, const char *what) {
    for (int i = 0; i < 600; i++) {
        char *s = dictate_state_json(owner);
        int ok = has(s, what);
        free(s);
        if (ok) return 1;
        usleep(5000);
        dictate_tick();
    }
    return 0;
}
static char last[512];
static const char *take(int owner) { char *t = dictate_take(owner); snprintf(last, sizeof last, "%s", t ? t : "(null)"); free(t); return last; }
static void reset(void) { stt_calls = 0; stt_fail_at = 0; stt_ms = 30; blocked = 0; phase = 0; ring = NULL; }

int main(void) {
    const char *code = NULL;
    const int A = 3, B = 4;

    /* 1: two sentences with a pause: the first is written and taken while listening goes on, the second at Stop */
    reset();
    CHECK(!dictate_start(A, "mail", 1, "es", on_mic, &code) && mic_on == 1, "it starts: %s", code ? code : "");
    CHECK(dictate_start(B, "notes", 1, "es", on_mic, &code) && !strcmp(code, "voice.dictateBusy"), "one dictation at a time");
    say(1.0, 0); say(3.0, 1);
    CHECK(dictate_take(A) == NULL, "still speaking: nothing to take");
    say(1.0, 0);
    char *s = dictate_state_json(A);
    CHECK(has(s, "\"state\":\"listening\"") && has(s, "\"ready\":false") && has(s, "\"working\":false"), "a pause of 1 s isn't the end of a piece: %s", s);
    free(s);
    say(0.5, 0);
    CHECK(until(A, "\"ready\":true"), "after 1.2 s of quiet the piece is written");
    s = dictate_state_json(A);
    CHECK(has(s, "\"state\":\"listening\"") && mic_on == 1, "and the microphone is still listening: %s", s);
    free(s);
    s = dictate_state_json(B);
    CHECK(has(s, "\"state\":\"busy\"") && dictate_take(B) == NULL, "another owner sees only busy and takes nothing");
    free(s);
    CHECK(!strcmp(take(A), "{\"text\":\"p1\",\"lang\":\"es\",\"final\":false}"), "the first piece: %s", last);
    CHECK(dictate_take(A) == NULL, "taken once");
    CHECK(stt_secs[1] > 3.0f && stt_secs[1] < 3.8f, "it was the sentence and its padding: %.2f s", (double)stt_secs[1]);
    say(2.0, 1);
    CHECK(dictate_stop(B) == -1 && !dictate_stop(A) && mic_on == 0, "Stop: the owner's only, and the microphone closes");
    CHECK(until(A, "\"state\":\"done\""), "what was said since the pause is written");
    CHECK(!strcmp(take(A), "{\"text\":\"p2\",\"lang\":\"es\",\"final\":true}"), "the last piece is final: %s", last);
    s = dictate_state_json(A);
    CHECK(has(s, "\"state\":\"idle\"") && has(s, "\"seconds\":0.0") && srcs == 0, "then idle: %s", s);
    free(s);

    /* 2: a slow helper: three pieces wait and come out in the order they were said; nothing is lost meanwhile */
    reset();
    stt_ms = 400;
    CHECK(!dictate_start(A, "mail", 1, "auto", on_mic, &code), "again");
    for (int i = 0; i < 3; i++) { say(0.6, 0); say(1.0 + i, 1); say(1.4, 0); }
    s = dictate_state_json(A);
    CHECK(has(s, "\"working\":true"), "pieces wait while it listens: %s", s);
    free(s);
    dictate_stop(A);
    CHECK(until(A, "\"state\":\"done\""), "all written");
    CHECK(!strcmp(take(A), "{\"text\":\"p1 p2 p3\",\"lang\":\"en\",\"final\":true}"), "in order, joined: %s", last);
    CHECK(stt_secs[1] < stt_secs[2] && stt_secs[2] < stt_secs[3] && stt_secs[3] > 3.0f, "each piece its own sentence: %.1f %.1f %.1f",
          (double)stt_secs[1], (double)stt_secs[2], (double)stt_secs[3]);

    /* 3: nothing said: Stop gives an empty final text, and lord-stt was never run */
    reset();
    dictate_start(A, "mail", 1, "pt", on_mic, &code);
    say(3.0, 0);
    dictate_stop(A);
    CHECK(until(A, "\"state\":\"done\"") && !strcmp(take(A), "{\"text\":\"\",\"lang\":\"pt\",\"final\":true}") && stt_calls == 0, "silence: %s (%d runs)", last, stt_calls);

    /* 4: Cancel while a piece is being written: nothing comes out, the worker is gone, a new one may start */
    reset();
    stt_ms = 1000;
    dictate_start(A, "mail", 1, "es", on_mic, &code);
    say(0.5, 0); say(2.0, 1); say(1.5, 0);
    dictate_cancel(B);
    s = dictate_state_json(A);
    CHECK(has(s, "\"state\":\"listening\""), "another owner's Cancel does nothing");
    free(s);
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    dictate_cancel(A);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    double ms = (double)(t1.tv_sec - t0.tv_sec) * 1e3 + (double)(t1.tv_nsec - t0.tv_nsec) / 1e6;
    s = dictate_state_json(A);
    CHECK(has(s, "\"state\":\"idle\"") && dictate_take(A) == NULL && mic_on == 0 && ms < 500, "Cancel: idle, nothing to take, at once (%.0f ms)", ms);
    free(s);

    /* 5: the helper fails on the second piece: listening stops with its error, the first piece can still be taken */
    reset();
    stt_fail_at = 2;
    dictate_start(A, "mail", 1, "es", on_mic, &code);
    say(0.5, 0); say(2.0, 1); say(1.5, 0);
    CHECK(until(A, "\"ready\":true"), "the first piece");
    say(2.0, 1); say(1.5, 0);
    CHECK(until(A, "\"state\":\"error\""), "the second fails");
    s = dictate_state_json(A);
    CHECK(has(s, "\"error\":\"timeout\"") && mic_on == 0, "with its code, the microphone closed: %s", s);
    free(s);
    CHECK(!strcmp(take(A), "{\"text\":\"p1\",\"lang\":\"es\",\"final\":false}"), "what was written before: %s", last);
    CHECK(!dictate_start(A, "mail", 1, "es", on_mic, &code), "and a new dictation starts after the error");
    dictate_cancel(A);

    /* 6: a restriction on the microphone stops it within half a second, and nothing more is written */
    reset();
    stt_ms = 300;
    dictate_start(A, "mail", 1, "es", on_mic, &code);
    say(0.5, 0); say(2.0, 1); say(1.3, 0);
    blocked = 1;
    usleep(600000);
    dictate_tick();
    s = dictate_state_json(A);
    CHECK(has(s, "\"state\":\"error\"") && has(s, "\"error\":\"restricted\"") && mic_on == 0, "restricted: %s", s);
    free(s);
    CHECK(dictate_start(A, "mail", 1, "es", on_mic, &code) && !strcmp(code, "voice.dictateRestricted"), "and it doesn't start under it");
    blocked = 0;
    dictate_cancel(A);

    /* 7: the limits: two minutes of speech with pauses stops by itself, everything said until then written in order */
    reset();
    stt_ms = 5;
    dictate_start(A, "mail", 1, "es", on_mic, &code);
    for (int i = 0; i < 30 && mic_on; i++) { say(3.0, 1); say(1.5, 0); until(A, "\"working\":false"); }   /* this test's audio isn't in real time: let lord-stt keep up */
    s = dictate_state_json(A);
    CHECK(mic_on == 0 && !has(s, "\"state\":\"listening\""), "DICTATE_MAX_SECONDS: it stopped by itself: %s", s);
    free(s);
    CHECK(until(A, "\"state\":\"done\""), "and wrote what was said");
    take(A);
    CHECK(has(last, "\"final\":true") && has(last, "p1 p2 p3") && stt_calls >= 26 && stt_calls <= 27, "%d pieces in two minutes: %.60s", stt_calls, last);

    /* 7b: a processor that can't keep up: with QUEUE_MAX pieces waiting, listening stops and all of them are written */
    reset();
    stt_ms = 60;
    dictate_start(A, "mail", 1, "es", on_mic, &code);
    for (int i = 0; i < 12 && mic_on; i++) { say(2.0, 1); say(1.5, 0); }
    CHECK(mic_on == 0, "8 pieces waiting: it stops listening");
    CHECK(until(A, "\"state\":\"done\""), "and writes them");
    take(A);
    CHECK(has(last, "\"final\":true") && has(last, "p1 p2 p3 p4 p5 p6 p7 p8") && stt_calls >= 8 && stt_calls <= 12, "none lost (%d): %.70s", stt_calls, last);

    /* 8: a long silence closes the microphone (never left open) */
    reset();
    dictate_start(A, "mail", 1, "es", on_mic, &code);
    say(0.5, 0); say(2.0, 1);
    say(DICTATE_SILENCE_STOP_MS / 1000.0 - 1.0, 0);
    CHECK(mic_on == 1, "not yet");
    say(2.0, 0);
    CHECK(mic_on == 0 && until(A, "\"state\":\"done\""), "after %d s without a word it stops", DICTATE_SILENCE_STOP_MS / 1000);
    CHECK(!strcmp(take(A), "{\"text\":\"p1\",\"lang\":\"es\",\"final\":true}"), "with what was said before: %s", last);

    /* 9: the owner goes away (its window or app closed): cancelled */
    reset();
    dictate_start(A, "mail", 1, "es", on_mic, &code);
    say(0.5, 0); say(2.0, 1);
    dictate_owner_gone(B);
    CHECK(mic_on == 1, "another owner going changes nothing");
    dictate_owner_gone(A);
    s = dictate_state_json(A);
    CHECK(mic_on == 0 && has(s, "\"state\":\"idle\"") && srcs == 0, "gone: %s", s);
    free(s);

    printf("dictate-test: %d/%d checks passed\n", checks - fails, checks);
    return fails ? 1 : 0;
}
