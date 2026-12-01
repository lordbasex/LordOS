/* sttseg.c — a dictation cut into pieces at the pauses (sttseg.h). */
#include "sttseg.h"

#include <ctype.h>
#include <math.h>
#include <string.h>

#define PAD_FRAMES   ((size_t)(STT_SEG_PAD_MS / 20))
#define PAUSE_FRAMES ((size_t)(STT_SEG_PAUSE_MS / 20))
#define MIN_SPEECH   ((size_t)(STT_SEG_MIN_SPEECH_MS / 20))
#define LOOKBACK     ((size_t)(STT_SEG_LOOKBACK_MS / 20))

void stt_seg_init(SttSeg *s) {
    memset(s, 0, sizeof *s);
    s->floor = 0.002;
}

unsigned long stt_seg_idle_ms(const SttSeg *s) { return s->idle_frames * 20; }

/* the first k frames leave the piece; what follows moves to its start */
static void drop_frames(SttSeg *s, size_t k) {
    if (!k) return;
    if (k > s->nf) k = s->nf;
    size_t ks = k * STT_SEG_FRAME;
    memmove(s->pcm, s->pcm + ks, (s->n - ks) * sizeof(float));
    s->n -= ks;
    memmove(s->rms, s->rms + k, (s->nf - k) * sizeof(float));
    memmove(s->sp, s->sp + k, s->nf - k);
    s->nf -= k;
    /* what stays, counted again */
    s->speech = s->quiet = 0;
    s->run = 0;
    int started = 0, run = 0;
    for (size_t i = 0; i < s->nf; i++) {
        if (s->sp[i]) { s->speech++; s->quiet = 0; if (++run >= STT_SEG_ONSET_FRAMES) started = 1; }
        else { s->quiet++; run = 0; }
    }
    s->run = run;
    s->started = started;
}

static void emit_head(SttSeg *s, size_t frames, size_t samples, SttSegEmit emit, void *u) {
    size_t sp = 0;
    for (size_t i = 0; i < frames && i < s->nf; i++) sp += s->sp[i];
    if (sp >= MIN_SPEECH && samples && emit) emit(u, s->pcm, samples);
}

/* the frame nf (already in pcm) is looked at */
static void frame(SttSeg *s, SttSegEmit emit, void *u) {
    const float *p = s->pcm + s->nf * STT_SEG_FRAME;
    double sum = 0;
    for (size_t i = 0; i < STT_SEG_FRAME; i++) sum += (double)p[i] * p[i];
    double e = sqrt(sum / STT_SEG_FRAME);
    if (!(e >= 0) || e > 4) e = 0;                      /* not a number: quiet */
    double thr = s->floor * STT_SEG_RATIO;
    if (thr < STT_SEG_ABS_MIN) thr = STT_SEG_ABS_MIN;
    int loud = e > thr;
    if (s->seen < STT_SEG_CAL_FRAMES) {
        /* the room, measured as dictation starts (nobody speaks in the first 300 ms after pressing the button; if
         * somebody does, the floor falls back at the first gap between words) */
        s->cal += e;
        loud = 0;
        if (++s->seen == STT_SEG_CAL_FRAMES) s->floor = 1.2 * s->cal / STT_SEG_CAL_FRAMES;
    } else
    /* the floor falls fast to a quieter room (the gaps between words keep it down), rises slowly with the noise, and
     * creeps up under a loud sound; one with no gap at all for STT_SEG_STEADY_FRAMES (speech has them, a fan or an engine
     * that just started doesn't) pulls it up fast, until its quietest frames are the room again */
    if (e < s->floor) s->floor = 0.9 * s->floor + 0.1 * e;
    else if (!loud) s->floor = 0.995 * s->floor + 0.005 * e;
    else s->floor *= s->run >= STT_SEG_STEADY_FRAMES ? 1.02 : 1.002;
    if (s->floor < STT_SEG_FLOOR_MIN) s->floor = STT_SEG_FLOOR_MIN;
    if (s->floor > STT_SEG_FLOOR_MAX) s->floor = STT_SEG_FLOOR_MAX;
    s->level = stt_level(p, STT_SEG_FRAME);
    s->rms[s->nf] = (float)e;
    s->sp[s->nf] = (unsigned char)loud;
    s->nf++;
    if (loud) {
        s->speech++;
        s->quiet = 0;
        if (++s->run >= STT_SEG_ONSET_FRAMES) { s->started = 1; s->idle_frames = 0; }
        else s->idle_frames++;
    } else {
        s->run = 0;
        s->quiet++;
        s->idle_frames++;
    }
    if (!s->started) {
        /* nothing said yet: only the last moment is kept, so a piece starts just before its first word */
        size_t keep = PAD_FRAMES + (size_t)s->run;
        if (s->nf > keep) drop_frames(s, s->nf - keep);
        return;
    }
    if (s->quiet >= PAUSE_FRAMES) {
        /* a pause: the piece ends a moment after its last word */
        size_t frames = s->nf - s->quiet + PAD_FRAMES;
        if (frames > s->nf) frames = s->nf;
        emit_head(s, frames, frames * STT_SEG_FRAME, emit, u);
        drop_frames(s, s->nf);
        s->started = 0;
        return;
    }
    if (s->nf >= STT_SEG_MAX_FRAMES) {
        /* no pause for too long: cut where its last seconds were quietest (not in the final half second) */
        size_t lo = s->nf > LOOKBACK ? s->nf - LOOKBACK : 2, hi = s->nf - 25, cut = hi;
        double best = 1e9;
        for (size_t c = lo; c < hi; c++) {
            double m = 0;
            for (size_t j = c - 2; j <= c + 2; j++) m += s->rms[j];
            if (m < best) { best = m; cut = c; }
        }
        emit_head(s, cut, cut * STT_SEG_FRAME, emit, u);
        drop_frames(s, cut);
        if (!s->started && s->nf > PAD_FRAMES) drop_frames(s, s->nf - PAD_FRAMES);
    }
}

void stt_seg_feed(SttSeg *s, const float *in, size_t n, SttSegEmit emit, void *u) {
    while (n) {
        size_t next = (s->nf + 1) * STT_SEG_FRAME;      /* where the frame being filled ends */
        size_t take = next - s->n;
        if (take > n) take = n;
        for (size_t i = 0; i < take; i++) {
            float v = in[i];
            s->pcm[s->n + i] = v >= -1.0f && v <= 1.0f ? v : 0.0f;      /* out of range or not a number: quiet */
        }
        s->n += take;
        in += take;
        n -= take;
        if (s->n == next) frame(s, emit, u);
    }
}

void stt_seg_flush(SttSeg *s, SttSegEmit emit, void *u) {
    if (s->started) {
        size_t frames = s->nf - s->quiet + PAD_FRAMES, samples;
        if (frames >= s->nf) { frames = s->nf; samples = s->n; }       /* still speaking: the unfinished frame too */
        else samples = frames * STT_SEG_FRAME;
        emit_head(s, frames, samples, emit, u);
    }
    double floor = s->floor, cal = s->cal;
    unsigned long idle = s->idle_frames;
    int seen = s->seen;
    memset(s, 0, sizeof *s);
    s->floor = floor;
    s->cal = cal;
    s->seen = seen;
    s->idle_frames = idle;
}

/* lower-case ASCII letters and digits of text, at most cap-1 */
static void squash(const char *t, char *o, size_t cap) {
    size_t k = 0;
    for (; *t && k + 1 < cap; t++) {
        const unsigned char *b = (const unsigned char *)t;
        unsigned char c = b[0];
        /* punctuation beyond ASCII: ¡ ¿ « » (U+00A1–00BF), general (U+2000–206F), CJK (U+3000–303F), fullwidth ！，．？ */
        if (c == 0xc2 && b[1] >= 0xa1 && b[1] <= 0xbf) { t++; continue; }
        if (c == 0xe2 && (b[1] == 0x80 || b[1] == 0x81) && b[2]) { t += 2; continue; }
        if (c == 0xe3 && b[1] == 0x80 && b[2]) { t += 2; continue; }
        if (c == 0xef && b[1] == 0xbc && (b[2] == 0x81 || b[2] == 0x8c || b[2] == 0x8e || b[2] == 0x9f)) { t += 2; continue; }
        if (c >= 0x80) o[k++] = (char)c;
        else if (isalnum(c)) o[k++] = (char)tolower(c);
    }
    o[k] = 0;
}

int stt_text_is_filler(const char *text) {
    if (!text) return 0;
    size_t n = strlen(text);
    if (!n || n > 120) return 0;
    char q[128];
    squash(text, q, sizeof q);
    if (!q[0]) return 1;                               /* only punctuation: "...", "." */
    /* the subtitle credits Whisper learned: never dictated as a whole piece (accented letters as UTF-8 bytes) */
    static const char *const part[] = { "amaraorg", "subtitlesby", "subtitledby", "subt\xc3\xadtulospor", "subt\xc3\xadtulosrealizadospor",
        "legendaspor", "legendaspela", "soustitresr\xc3\xa9" "alis\xc3\xa9spar", "soustitrespar", "untertitelvon", "untertitelder", "sottotitolia", "sottotitolicreati",
        "napisystworzone", "ondertitelingdoor", "ondertiteldoor", "transcribedby", "captionsby", "字幕by", "字幕由", NULL };
    for (int i = 0; part[i]; i++) if (strstr(q, part[i])) return 1;
    static const char *const whole[] = { "thankyouforwatching", "thanksforwatching", "graciasporverelvideo", "graciasporverelv\xc3\xad" "deo",
        "obrigadoporassistir", "mercidavoirregard\xc3\xa9" "cettevid\xc3\xa9o", "ご視聴ありがとうございました", "谢谢观看", "謝謝觀看", "시청해주셔서감사합니다", NULL };
    for (int i = 0; whole[i]; i++) if (!strcmp(q, whole[i])) return 1;
    return 0;
}
