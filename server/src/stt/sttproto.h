/* sttproto.h — what lord-server and lord-stt share (docs/VOICE.md "Dictation"): the request and answer lines, the
 * resampling of the microphone's 48 kHz to Whisper's 16 kHz, the cleaning of the text that comes back and the models
 * LordOS knows. Plain C, no whisper.cpp: tests/stt_proto_test.c runs it under ASan and UBSan.
 *
 * lord-stt's descriptors (src/stt/sttrun.c starts it, src/stt/lordstt.c is it):
 *   fd 0  the request line  "stt <lang|auto> <threads> <samples>\n"
 *   fd 1  one answer line   "ok <bytes> <lang>\n" | "error <code>\n"
 *   fd 2  /dev/null
 *   fd 3  the model (a ggml Whisper file, read-only, opened by lord-server from STT_MODEL_DIR)
 *   fd 4  the audio: a sealed memfd of exactly <samples> 32-bit floats, mono, 16 kHz
 *   fd 5  an empty memfd for the text (UTF-8, at most STT_TEXT_MAX bytes) */
#ifndef LORD_STT_PROTO_H
#define LORD_STT_PROTO_H

#include <stddef.h>
#include <stdint.h>

#define STT_RATE        16000
#define STT_MIC_RATE    48000            /* media/aring.h AR_RATE: the microphone's ring, s16 mono */
#define STT_MAX_SECONDS 120              /* one dictation; the button stops it there */
#define STT_MAX_SAMPLES ((size_t)STT_RATE * STT_MAX_SECONDS)
#define STT_MIN_SAMPLES (STT_RATE / 4)   /* under a quarter of a second: nothing was said */
#define STT_TEXT_MAX    65536
#define STT_LINE_MAX    96
#define STT_THREADS_MAX 16
#define STT_LANG_MAX    8                /* "auto", or Whisper's code: "es", "haw" */
#define STT_CODE_MAX    32

#define STT_MODEL_DIR "/usr/share/lordos/ai/whisper"

/* the models LordOS offers (sdk/aistore.js EAR_MODELS; tools/stt/build-model-debs.sh), in the order lord-server picks
 * the one installed: id, the file in STT_MODEL_DIR, the Debian package */
typedef struct { const char *id, *file, *package; } SttModel;
extern const SttModel STT_MODELS[];
extern const int STT_NMODELS;
const SttModel *stt_model(const char *id);

/* "auto" or 2–3 lowercase ASCII letters (lord-stt then asks whisper.cpp whether it knows it) */
int stt_lang_ok(const char *s);
/* a LordOS interface locale ("es", "pt-BR", "zh-Hant", "fil") → Whisper's language ("es", "pt", "zh", "tl"), or "auto" */
const char *stt_locale_lang(const char *locale);

/* the request line; 0, or -1 when it doesn't fit or a field is out of range */
int stt_request_line(const char *lang, int threads, size_t samples, char *out, size_t cap);
/* parses it strictly: exactly the line, one '\n' at the end, nothing after; 0 or -1 */
int stt_request_parse(const char *line, size_t n, char lang[STT_LANG_MAX], int *threads, size_t *samples);

typedef struct {
    int ok;                         /* 1: "ok", 0: "error" */
    size_t bytes;                   /* ok: the text's length in fd 5 */
    char lang[STT_LANG_MAX];        /* ok: the language Whisper heard */
    char code[STT_CODE_MAX];        /* error: [a-z-] */
} SttAnswer;
int stt_answer_line(const SttAnswer *a, char *out, size_t cap);
/* parses the helper's answer strictly (lord-server's side): 0 or -1 */
int stt_answer_parse(const char *line, size_t n, SttAnswer *a);

/* 48 kHz s16 mono → 16 kHz float, a box filter of three samples. State kept between calls (the ring is read in pieces). */
typedef struct { int32_t acc; int k; } SttResampler;
/* converts n input samples, appending to out (room for cap floats); returns how many it wrote */
size_t stt_resample(SttResampler *r, const int16_t *in, size_t n, float *out, size_t cap);
/* the loudness of the last samples, 0–100, for the button's level */
int stt_level(const float *pcm, size_t n);

/* Whisper's text made fit for a draft, in place: control bytes dropped, runs of blanks made one space, the
 * placeholders Whisper writes for silence or noise ("[BLANK_AUDIO]", "(music)", "[Música]") removed, trimmed. Returns
 * the new length. Invalid UTF-8 is replaced with '?'. */
size_t stt_text_clean(char *s, size_t n);

#endif
