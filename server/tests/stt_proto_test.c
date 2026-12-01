/* stt_proto_test.c — lord-stt's request and answer lines (fuzzed), the resampling, the level, the text's cleaning and
 * the models' table (src/stt/sttproto.c). Built with ASan and UBSan. */
#include "../src/stt/sttproto.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static int req_ok(const char *s) {
    char lang[STT_LANG_MAX];
    int t;
    size_t n;
    return !stt_request_parse(s, strlen(s), lang, &t, &n);
}
static int ans_ok(const char *s) { SttAnswer a; return !stt_answer_parse(s, strlen(s), &a); }

static const char *clean(const char *in) {
    static char b[512];
    snprintf(b, sizeof b, "%s", in);
    stt_text_clean(b, strlen(b));
    return b;
}

static unsigned seed = 12345;
static unsigned rnd(void) { seed = seed * 1103515245u + 12345u; return seed >> 8; }

int main(void) {
    /* languages */
    CHECK(stt_lang_ok("auto") && stt_lang_ok("es") && stt_lang_ok("haw"), "good languages");
    CHECK(!stt_lang_ok("") && !stt_lang_ok("e") && !stt_lang_ok("ES") && !stt_lang_ok("espa") && !stt_lang_ok("e1") && !stt_lang_ok(NULL), "bad languages");
    CHECK(!strcmp(stt_locale_lang("es"), "es") && !strcmp(stt_locale_lang("pt-BR"), "pt") && !strcmp(stt_locale_lang("zh-Hant"), "zh"), "locales");
    CHECK(!strcmp(stt_locale_lang("fil"), "tl") && !strcmp(stt_locale_lang("x"), "auto") && !strcmp(stt_locale_lang(NULL), "auto"), "fil and junk");
    CHECK(!strcmp(stt_locale_lang("es_AR.UTF-8"), "es") && !strcmp(stt_locale_lang("EN"), "auto"), "posix locales");

    /* the request line */
    char line[STT_LINE_MAX];
    CHECK(!stt_request_line("es", 4, 16000, line, sizeof line) && !strcmp(line, "stt es 4 16000\n"), "request: %s", line);
    CHECK(stt_request_line("ES", 4, 16000, line, sizeof line), "a bad language isn't written");
    CHECK(stt_request_line("es", 0, 16000, line, sizeof line) && stt_request_line("es", STT_THREADS_MAX + 1, 16000, line, sizeof line), "threads range");
    CHECK(stt_request_line("es", 4, 0, line, sizeof line) && stt_request_line("es", 4, STT_MAX_SAMPLES + 1, line, sizeof line), "samples range");
    CHECK(stt_request_line("es", 4, 16000, line, 8), "a short buffer");
    CHECK(req_ok("stt es 4 16000\n") && req_ok("stt auto 1 1\n") && req_ok("stt haw 16 1920000\n"), "good requests");
    const char *bad_req[] = { "stt es 4 16000", "stt es 4 16000\n\n", "stt es 4 16000 \n", "stt  es 4 16000\n", "stt es 04 16000\n",
        "stt es 4 016000\n", "stt es 0 16000\n", "stt es 17 16000\n", "stt es 4 0\n", "stt es 4 1920001\n", "STT es 4 16000\n",
        "stt ES 4 16000\n", "stt es -4 16000\n", "stt es 4 +16000\n", "stt es 4 1e5\n", "stt es 4\n", "stt\n", "\n", "",
        "stt es 4 9999999999\n", "stt espa 4 16000\n", "stt e 4 16000\n", "xstt es 4 16000\n", "stt es\t4 16000\n" };
    for (size_t i = 0; i < sizeof bad_req / sizeof *bad_req; i++) CHECK(!req_ok(bad_req[i]), "bad request %zu refused", i);
    {
        char b[32] = "stt es 4 160\0" "00\n";
        char lang[STT_LANG_MAX]; int t; size_t n;
        CHECK(stt_request_parse(b, 17, lang, &t, &n), "a NUL inside is refused");
    }

    /* the answer line */
    SttAnswer a = { .ok = 1, .bytes = 42 };
    snprintf(a.lang, sizeof a.lang, "es");
    CHECK(!stt_answer_line(&a, line, sizeof line) && !strcmp(line, "ok 42 es\n"), "answer: %s", line);
    SttAnswer e = { .ok = 0 };
    snprintf(e.code, sizeof e.code, "model");
    CHECK(!stt_answer_line(&e, line, sizeof line) && !strcmp(line, "error model\n"), "error: %s", line);
    SttAnswer p;
    CHECK(!stt_answer_parse("ok 42 es\n", 9, &p) && p.ok && p.bytes == 42 && !strcmp(p.lang, "es"), "parsed ok");
    CHECK(!stt_answer_parse("ok 0 en\n", 8, &p) && p.ok && p.bytes == 0, "nothing said");
    CHECK(!stt_answer_parse("error no-model\n", 15, &p) && !p.ok && !strcmp(p.code, "no-model"), "parsed error");
    const char *bad_ans[] = { "ok 42 es", "ok 42 ES\n", "ok 42 auto\n", "ok 042 es\n", "ok -1 es\n", "ok 65537 es\n", "ok 42\n",
        "ok  42 es\n", "ok 42 es \n", "error\n", "error \n", "error Model\n", "error mo del\n", "error a/b\n", "OK 1 es\n",
        "ok 00 es\n", "ok 1 e\n", "ok 1 espa\n", "error aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\n", "\n", "" };
    for (size_t i = 0; i < sizeof bad_ans / sizeof *bad_ans; i++) CHECK(!ans_ok(bad_ans[i]), "bad answer %zu refused", i);
    CHECK(!ans_ok("ok 4 auto\n"), "auto is not a heard language");

    /* fuzz both parsers: random bytes, random mutations of good lines; never a crash, every accepted line well-formed */
    {
        char buf[STT_LINE_MAX + 8];
        int accepted = 0;
        for (int i = 0; i < 200000; i++) {
            size_t n;
            if (i & 1) {
                snprintf(buf, sizeof buf, i & 2 ? "stt es 4 16000\n" : "ok 42 es\n");
                n = strlen(buf);
                for (int k = 0, m = (int)(rnd() % 3) + 1; k < m; k++) buf[rnd() % n] = (char)(rnd() & 0xff);
                if (rnd() % 5 == 0) n = rnd() % (n + 1);
            } else {
                n = rnd() % (sizeof buf);
                for (size_t k = 0; k < n; k++) buf[k] = rnd() % 4 ? "stok error 0123456789\n abcz-"[rnd() % 29] : (char)(rnd() & 0xff);
            }
            char lang[STT_LANG_MAX]; int t; size_t s;
            if (!stt_request_parse(buf, n, lang, &t, &s)) {
                accepted++;
                CHECK(stt_lang_ok(lang) && t >= 1 && t <= STT_THREADS_MAX && s >= 1 && s <= STT_MAX_SAMPLES, "accepted request in range");
            }
            if (!stt_answer_parse(buf, n, &p)) {
                accepted++;
                if (p.ok) CHECK(p.bytes <= STT_TEXT_MAX && stt_lang_ok(p.lang) && strcmp(p.lang, "auto"), "accepted answer in range");
                else CHECK(p.code[0] && strspn(p.code, "abcdefghijklmnopqrstuvwxyz-") == strlen(p.code), "accepted code clean");
            }
        }
        printf("fuzz: 200000 lines, %d accepted\n", accepted);
    }

    /* resampling: 48 kHz → 16 kHz, a box of three, kept across calls */
    {
        int16_t in[9] = { 3000, 3000, 3000, -3000, -3000, -3000, 0, 300, 600 };
        float out[8];
        SttResampler r = { 0 };
        size_t w = stt_resample(&r, in, 4, out, 8);
        w += stt_resample(&r, in + 4, 5, out + w, 8 - w);
        CHECK(w == 3, "three outputs: %zu", w);
        CHECK(fabsf(out[0] - 3000.0f / 32768.0f) < 1e-6f && fabsf(out[1] + 3000.0f / 32768.0f) < 1e-6f && fabsf(out[2] - 300.0f / 32768.0f) < 1e-6f, "values");
        int16_t loud[6] = { 32767, 32767, 32767, -32768, -32768, -32768 };
        SttResampler r2 = { 0 };
        w = stt_resample(&r2, loud, 6, out, 8);
        CHECK(w == 2 && out[0] <= 1.0f && out[1] >= -1.0f, "full scale stays in [-1, 1]");
        SttResampler r3 = { 0 };
        CHECK(stt_resample(&r3, loud, 6, out, 1) == 1, "never past cap");
    }
    /* level */
    {
        float q[1600] = { 0 }, l[1600];
        for (int i = 0; i < 1600; i++) l[i] = 0.5f * sinf((float)i * 0.3f);
        CHECK(stt_level(q, 1600) == 0 && stt_level(NULL, 0) == 0, "silence is 0");
        int lv = stt_level(l, 1600);
        CHECK(lv > 70 && lv <= 100, "speech-like level: %d", lv);
    }

    /* the text's cleaning */
    CHECK(!strcmp(clean("  Hola,   mundo.  "), "Hola, mundo."), "blanks: %s", clean("  Hola,   mundo.  "));
    CHECK(!strcmp(clean("[BLANK_AUDIO]"), ""), "silence mark: '%s'", clean("[BLANK_AUDIO]"));
    CHECK(!strcmp(clean(" Hola [Música] qué tal (risas) bien"), "Hola qué tal bien"), "noise marks: %s", clean(" Hola [Música] qué tal (risas) bien"));
    CHECK(!strcmp(clean("a\x01" "b\nc\td"), "a b c d"), "control bytes: %s", clean("a\x01" "b\nc\td"));
    CHECK(!strcmp(clean("caf\xc3\xa9 \xff\xfe ok"), "caf\xc3\xa9 ?? ok"), "invalid UTF-8: %s", clean("caf\xc3\xa9 \xff\xfe ok"));
    CHECK(!strcmp(clean("\xed\xa0\x80"), "???"), "a surrogate is invalid: %s", clean("\xed\xa0\x80"));
    CHECK(!strcmp(clean("\xc0\xaf"), "??"), "an overlong is invalid");
    CHECK(!strcmp(clean("(un paréntesis con mucho texto dentro que habla de cosas reales)"), "(un paréntesis con mucho texto dentro que habla de cosas reales)"), "a long parenthesis stays");
    CHECK(!strcmp(clean("unclosed [bracket"), "unclosed [bracket"), "an unclosed bracket stays");
    CHECK(!strcmp(clean(""), ""), "empty");
    {
        char b[2048];
        for (int i = 0; i < 50000; i++) {
            size_t n = rnd() % (sizeof b - 1);
            for (size_t k = 0; k < n; k++) b[k] = (char)(rnd() & 0xff);
            b[n] = 0;
            size_t m = stt_text_clean(b, n);
            int ok = m <= n && b[m] == 0;
            for (size_t k = 0; k < m && ok; k++) if ((unsigned char)b[k] < 0x20 || b[k] == 0x7f) ok = 0;
            if (m && (b[0] == ' ' || b[m - 1] == ' ')) ok = 0;
            if (!ok) { CHECK(0, "cleaned text well-formed (round %d)", i); break; }
        }
    }

    /* the models */
    CHECK(STT_NMODELS == 3 && stt_model("whisper-small") && !strcmp(stt_model("whisper-small")->package, "lordos-ai-whisper-small"), "models");
    CHECK(!stt_model("whisper-tiny") && !stt_model(NULL) && !stt_model("../etc"), "unknown models");
    for (int i = 0; i < STT_NMODELS; i++) CHECK(!strchr(STT_MODELS[i].file, '/') && !strncmp(STT_MODELS[i].package, "lordos-ai-whisper-", 18), "model %d names", i);

    printf("stt-proto-test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
