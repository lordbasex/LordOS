/* sttrun.h — lord-server's side of lord-stt (docs/VOICE.md "Dictation"): finds the helper and the model, starts
 * the helper for one job with only descriptors (sttproto.h), waits for it with a deadline and reads its one answer
 * line strictly. Blocking: dictate.c calls it from its own worker thread, never the main loop. */
#ifndef LORD_STT_RUN_H
#define LORD_STT_RUN_H

#include "sttproto.h"

#include <stddef.h>

/* lord-stt next to the running binary (owned by root or the user, not group/other-writable); 0 or -1 */
int stt_helper_path(char *out, size_t cap);
/* the first model of STT_MODELS installed in dir (STT_MODEL_DIR), opened read-only: an fd (a regular file owned by
 * root, not writable by others) and its id in *id, or -1 */
int stt_model_open(const char *dir, const SttModel **id);
/* which models are installed in dir: a bit per STT_MODELS entry */
unsigned stt_models_installed(const char *dir);

/* One job: pcm (n floats at 16 kHz) with the model at model_fd and the language "auto" or Whisper's code. text gets
 * the answer's text (cap ≥ STT_TEXT_MAX + 1, NUL-terminated) and *ans the parsed answer. 0 when the helper answered
 * (ans->ok says how), -1 when it couldn't run or its answer was refused (ans->code says why). deadline_ms bounds the wait;
 * *cancel, when it becomes non-zero, kills the helper. */
int stt_run(const char *helper, int model_fd, const char *lang, int threads, const float *pcm, size_t n,
            char *text, size_t cap, SttAnswer *ans, long deadline_ms, volatile int *cancel);

#endif
