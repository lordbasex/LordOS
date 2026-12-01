/* sttproto.c — the request and answer lines of lord-stt, the resampling and the text's cleaning (sttproto.h). */
#include "sttproto.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

const SttModel STT_MODELS[] = {
    { "whisper-small", "ggml-small.bin", "lordos-ai-whisper-small" },
    { "whisper-turbo", "ggml-large-v3-turbo-q5_0.bin", "lordos-ai-whisper-turbo" },
    { "whisper-base", "ggml-base.bin", "lordos-ai-whisper-base" },
};
const int STT_NMODELS = (int)(sizeof STT_MODELS / sizeof STT_MODELS[0]);

const SttModel *stt_model(const char *id) {
    for (int i = 0; id && i < STT_NMODELS; i++) if (!strcmp(STT_MODELS[i].id, id)) return &STT_MODELS[i];
    return NULL;
}

int stt_lang_ok(const char *s) {
    if (!s) return 0;
    if (!strcmp(s, "auto")) return 1;
    size_t n = strlen(s);
    if (n < 2 || n > 3) return 0;
    for (size_t i = 0; i < n; i++) if (s[i] < 'a' || s[i] > 'z') return 0;
    return 1;
}

const char *stt_locale_lang(const char *locale) {
    static char out[4];
    if (!locale) return "auto";
    if (!strcmp(locale, "fil")) return "tl";            /* Whisper calls Filipino Tagalog */
    size_t n = 0;
    while (n < 3 && locale[n] >= 'a' && locale[n] <= 'z') n++;
    if (n < 2 || (locale[n] && locale[n] != '-' && locale[n] != '_')) return "auto";
    memcpy(out, locale, n);
    out[n] = 0;
    return stt_lang_ok(out) ? out : "auto";
}

int stt_request_line(const char *lang, int threads, size_t samples, char *out, size_t cap) {
    if (!stt_lang_ok(lang) || threads < 1 || threads > STT_THREADS_MAX || samples < 1 || samples > STT_MAX_SAMPLES) return -1;
    int k = snprintf(out, cap, "stt %s %d %zu\n", lang, threads, samples);
    return k > 0 && (size_t)k < cap ? 0 : -1;
}

/* a decimal number with no sign, no leading zero (but "0" itself is refused here: every number is ≥ 1), at most 9 digits */
static int num(const char **p, const char *end, size_t *v) {
    const char *s = *p;
    size_t n = 0, d = 0;
    if (s >= end || *s < '1' || *s > '9') return -1;
    while (s < end && *s >= '0' && *s <= '9') { if (++d > 9) return -1; n = n * 10 + (size_t)(*s - '0'); s++; }
    *v = n;
    *p = s;
    return 0;
}

static int word(const char **p, const char *end, char *out, size_t cap, int (*ok)(int)) {
    const char *s = *p;
    size_t n = 0;
    while (s < end && ok((unsigned char)*s)) { if (n + 1 >= cap) return -1; out[n++] = *s++; }
    if (!n) return -1;
    out[n] = 0;
    *p = s;
    return 0;
}
static int lower(int c) { return c >= 'a' && c <= 'z'; }
static int codec(int c) { return (c >= 'a' && c <= 'z') || c == '-'; }

int stt_request_parse(const char *line, size_t n, char lang[STT_LANG_MAX], int *threads, size_t *samples) {
    if (!line || n < 2 || n > STT_LINE_MAX || line[n - 1] != '\n' || memchr(line, '\n', n - 1) || memchr(line, 0, n)) return -1;
    const char *p = line, *end = line + n - 1;
    size_t t, s;
    if (end - p < 4 || memcmp(p, "stt ", 4)) return -1;
    p += 4;
    if (word(&p, end, lang, STT_LANG_MAX, lower) || !stt_lang_ok(lang)) return -1;
    if (p >= end || *p++ != ' ' || num(&p, end, &t) || t > STT_THREADS_MAX) return -1;
    if (p >= end || *p++ != ' ' || num(&p, end, &s) || s > STT_MAX_SAMPLES) return -1;
    if (p != end) return -1;
    *threads = (int)t;
    *samples = s;
    return 0;
}

int stt_answer_line(const SttAnswer *a, char *out, size_t cap) {
    int k = a->ok ? snprintf(out, cap, "ok %zu %s\n", a->bytes, a->lang) : snprintf(out, cap, "error %s\n", a->code);
    return k > 0 && (size_t)k < cap ? 0 : -1;
}

int stt_answer_parse(const char *line, size_t n, SttAnswer *a) {
    memset(a, 0, sizeof *a);
    if (!line || n < 2 || n > STT_LINE_MAX || line[n - 1] != '\n' || memchr(line, '\n', n - 1) || memchr(line, 0, n)) return -1;
    const char *p = line, *end = line + n - 1;
    if (end - p >= 3 && !memcmp(p, "ok ", 3)) {
        p += 3;
        size_t b;
        if (p < end && *p == '0' && p + 1 < end && p[1] == ' ') { b = 0; p++; }   /* nothing was said: "ok 0 es" */
        else if (num(&p, end, &b) || b > STT_TEXT_MAX) return -1;
        if (p >= end || *p++ != ' ' || word(&p, end, a->lang, sizeof a->lang, lower) || p != end || !stt_lang_ok(a->lang) || !strcmp(a->lang, "auto")) {
            memset(a, 0, sizeof *a);
            return -1;
        }
        a->ok = 1;
        a->bytes = b;
        return 0;
    }
    if (end - p >= 6 && !memcmp(p, "error ", 6)) {
        p += 6;
        if (word(&p, end, a->code, sizeof a->code, codec) || p != end) { memset(a, 0, sizeof *a); return -1; }
        return 0;
    }
    return -1;
}

size_t stt_resample(SttResampler *r, const int16_t *in, size_t n, float *out, size_t cap) {
    size_t w = 0;
    for (size_t i = 0; i < n; i++) {
        r->acc += in[i];
        if (++r->k == 3) {
            if (w < cap) out[w++] = (float)r->acc / (3.0f * 32768.0f);
            r->acc = 0;
            r->k = 0;
        }
    }
    return w;
}

int stt_level(const float *pcm, size_t n) {
    if (!pcm || !n) return 0;
    double sum = 0;
    for (size_t i = 0; i < n; i++) sum += (double)pcm[i] * pcm[i];
    double rms = sqrt(sum / (double)n);
    if (rms <= 1e-5) return 0;
    double db = 20.0 * log10(rms);                 /* about -60 dB (quiet room) to 0 */
    int v = (int)((db + 60.0) * 100.0 / 60.0);
    return v < 0 ? 0 : v > 100 ? 100 : v;
}

/* the length of a valid UTF-8 sequence at s (≤ n bytes), 0 if it isn't one */
static size_t utf8_len(const unsigned char *s, size_t n) {
    unsigned c = s[0];
    size_t k = c < 0x80 ? 1 : (c & 0xe0) == 0xc0 ? 2 : (c & 0xf0) == 0xe0 ? 3 : (c & 0xf8) == 0xf0 ? 4 : 0;
    if (!k || k > n || (k == 2 && c < 0xc2) || (k == 4 && c > 0xf4)) return 0;
    for (size_t i = 1; i < k; i++) if ((s[i] & 0xc0) != 0x80) return 0;
    if (k == 3 && ((c == 0xe0 && s[1] < 0xa0) || (c == 0xed && s[1] >= 0xa0))) return 0;   /* overlong, surrogates */
    if (k == 4 && ((c == 0xf0 && s[1] < 0x90) || (c == 0xf4 && s[1] >= 0x90))) return 0;
    return k;
}

size_t stt_text_clean(char *s, size_t n) {
    if (!s) return 0;
    /* 1: invalid UTF-8 → '?', control bytes → space */
    for (size_t i = 0; i < n;) {
        unsigned char *u = (unsigned char *)s + i;
        size_t k = utf8_len(u, n - i);
        if (!k) { s[i++] = '?'; continue; }
        if (k == 1 && (u[0] < 0x20 || u[0] == 0x7f)) s[i] = ' ';
        i += k;
    }
    /* 2: a bracketed placeholder ([…] or (…)) with no other text inside a sentence is Whisper's mark for silence,
     * music or noise: dropped. Only whole brackets of at most 40 bytes, so a real parenthesis in speech is rare. */
    size_t o = 0;
    for (size_t i = 0; i < n;) {
        char open = s[i], close = open == '[' ? ']' : open == '(' ? ')' : 0;
        if (close) {
            size_t j = i + 1;
            while (j < n && j - i <= 40 && s[j] != close && s[j] != open) j++;
            if (j < n && s[j] == close && j - i <= 40) { i = j + 1; s[o++] = ' '; continue; }
        }
        s[o++] = s[i++];
    }
    n = o;
    /* 3: runs of blanks → one space, trimmed */
    o = 0;
    int blank = 1;
    for (size_t i = 0; i < n; i++) {
        if (s[i] == ' ' || s[i] == '\t') { if (!blank) s[o++] = ' '; blank = 1; continue; }
        s[o++] = s[i];
        blank = 0;
    }
    while (o && s[o - 1] == ' ') o--;
    s[o] = 0;
    return o;
}
