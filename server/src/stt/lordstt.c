/* lordstt.c — lord-stt: one dictation turned into text with a Whisper model (whisper.cpp, MIT; docs/VOICE.md
 * "Dictation"; approved by the maintainer on 2026-11-30).
 *
 * The only binary that links whisper.cpp and its ggml (server/mk/stt.mk). lord-server starts it for one job
 * (src/stt/sttrun.c) from the fixed path next to it, no arguments, an empty environment, and gives it only
 * descriptors (sttproto.h): the request line on fd 0, the model on fd 3, the audio on fd 4 (a sealed memfd of floats),
 * an empty memfd for the text on fd 5, one answer line on fd 1, /dev/null on fd 2.
 *
 * Before reading any of them it loads ggml's CPU backend modules from ../lib/stt next to its own binary (the best one
 * for this processor: GGML_CPU_ALL_VARIANTS), then applies the helpers' sandbox (sandbox_apply_helper: no network, no
 * files, no exec, no fork, threads only, a syscall allowlist, a memory cap) and alarm(STT_DEADLINE_S). The model is read
 * through whisper.cpp's loader from fd 3, never by path; the audio is mapped read-only from fd 4. It prints exactly one
 * answer line (stt_answer_line), and lord-server reads it strictly. */
#include "sttproto.h"
#include "../sec/sandbox.h"

#include <whisper.h>
#include <ggml-backend.h>

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

#define STT_DEADLINE_S 300               /* a 2-minute dictation with the largest model on a slow processor */
#define MODEL_MAX ((off_t)2 << 30)       /* the turbo model is 574 MB; anything over 2 GB isn't one of ours */

static int answer_error(const char *code) {
    SttAnswer a = { .ok = 0 };
    snprintf(a.code, sizeof a.code, "%s", code);
    char line[STT_LINE_MAX];
    if (!stt_answer_line(&a, line, sizeof line)) { ssize_t w = write(1, line, strlen(line)); (void)w; }
    return 1;
}

static void quiet(enum ggml_log_level level, const char *text, void *ud) { (void)level; (void)text; (void)ud; }

/* whisper.cpp's model loader over fd 3: plain read(), never a path */
typedef struct { int fd; int eof; } FdReader;
static size_t fd_read(void *ctx, void *out, size_t n) {
    FdReader *r = ctx;
    size_t got = 0;
    while (got < n) {
        ssize_t k = read(r->fd, (char *)out + got, n - got);
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) { r->eof = 1; break; }
        got += (size_t)k;
    }
    return got;
}
static bool fd_eof(void *ctx) { return ((FdReader *)ctx)->eof; }
static void fd_close(void *ctx) { (void)ctx; }

/* the folder of ggml's backend modules: ../lib/stt next to this binary, or lib/stt next to it (build/) */
static int backends_dir(char *out, size_t cap) {
    char self[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", self, sizeof self - 1);
    if (n <= 0) return -1;
    self[n] = 0;
    char *slash = strrchr(self, '/');
    if (!slash) return -1;
    *slash = 0;
    struct stat st;
    if ((size_t)snprintf(out, cap, "%s/../lib/stt", self) < cap && !stat(out, &st) && S_ISDIR(st.st_mode)) return 0;
    if ((size_t)snprintf(out, cap, "%s/lib/stt", self) < cap && !stat(out, &st) && S_ISDIR(st.st_mode)) return 0;
    return -1;
}

int main(int argc, char **argv) {
    (void)argv;
    prctl(PR_SET_PDEATHSIG, SIGKILL);
    prctl(PR_SET_DUMPABLE, 0);
    struct rlimit nocore = { 0, 0 };
    setrlimit(RLIMIT_CORE, &nocore);
    signal(SIGPIPE, SIG_IGN);
    if (argc != 1) return 2;
    for (int fd = 0; fd <= 5; fd++) if (fcntl(fd, F_GETFD) < 0) return 2;

    /* the processor's best CPU kernels, while files can still be opened; then nothing else is */
    whisper_log_set(quiet, NULL);
    ggml_log_set(quiet, NULL);
    char dir[PATH_MAX];
    if (backends_dir(dir, sizeof dir)) return answer_error("no-backend");
    ggml_backend_load_all_from_path(dir);
    if (!ggml_backend_dev_count()) return answer_error("no-backend");

    SandboxHelperCfg cfg = {
        .name = "lordos-stt",
        .ro_paths = NULL,
        .extra_syscalls = (int[]){ -1 },
        .allow_ioctl_classes = 0,
        .mem_max_mb = 3072,              /* the turbo model needs about 1.6 GB at work, small about 0.9 GB */
        .ro_dir_fds = NULL,
        .rw_dir_fds = NULL,
    };
    sandbox_apply_helper(&cfg);
    alarm(STT_DEADLINE_S);

    char req[STT_LINE_MAX + 1];
    size_t rn = 0;
    while (rn < sizeof req - 1) {
        ssize_t r = read(0, req + rn, 1);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) break;
        if (req[rn++] == '\n') break;
    }
    req[rn] = 0;
    char lang[STT_LANG_MAX];
    int threads;
    size_t samples;
    if (stt_request_parse(req, rn, lang, &threads, &samples)) return answer_error("request");
    if (strcmp(lang, "auto") && whisper_lang_id(lang) < 0) return answer_error("language");

    /* the audio: a sealed memfd of exactly that many floats */
    struct stat st;
    int seals = fcntl(4, F_GET_SEALS);
    size_t bytes = samples * sizeof(float);
    if (fstat(4, &st) || !S_ISREG(st.st_mode) || seals < 0 || !(seals & F_SEAL_SHRINK) || !(seals & F_SEAL_WRITE) ||
        (size_t)st.st_size != bytes) return answer_error("audio");
    const float *pcm = mmap(NULL, bytes, PROT_READ, MAP_SHARED, 4, 0);
    if (pcm == MAP_FAILED) return answer_error("audio");
    for (size_t i = 0; i < samples; i++)          /* a NaN or a huge value would only make noise: refused */
        if (!(pcm[i] >= -8.0f && pcm[i] <= 8.0f)) return answer_error("audio");

    /* the text's memfd: empty, ours to write */
    if (fstat(5, &st) || !S_ISREG(st.st_mode) || st.st_size != 0) return answer_error("output");
    if (fstat(3, &st) || !S_ISREG(st.st_mode) || st.st_size < 1024 || st.st_size > MODEL_MAX) return answer_error("model");

    FdReader rd = { 3, 0 };
    whisper_model_loader loader = { &rd, fd_read, fd_eof, fd_close };
    struct whisper_context_params cp = whisper_context_default_params();
    cp.use_gpu = false;
    cp.flash_attn = false;
    struct whisper_context *ctx = whisper_init_with_params(&loader, cp);
    if (!ctx) return answer_error("model");

    struct whisper_full_params p = whisper_full_default_params(WHISPER_SAMPLING_GREEDY);
    p.n_threads = threads;
    p.print_progress = false;
    p.print_realtime = false;
    p.print_timestamps = false;
    p.print_special = false;
    p.no_timestamps = true;
    p.translate = false;
    p.suppress_nst = true;               /* "[Music]", "(laughs)" */
    p.language = lang;                   /* "auto": Whisper hears it */
    p.detect_language = false;
    if (!whisper_is_multilingual(ctx) && strcmp(lang, "en") && strcmp(lang, "auto")) { whisper_free(ctx); return answer_error("language"); }
    if (whisper_full(ctx, p, pcm, (int)samples)) { whisper_free(ctx); return answer_error("failed"); }

    static char text[STT_TEXT_MAX + 1];
    size_t tn = 0;
    int nseg = whisper_full_n_segments(ctx);
    for (int i = 0; i < nseg; i++) {
        const char *s = whisper_full_get_segment_text(ctx, i);
        size_t l = s ? strlen(s) : 0;
        if (tn + l + 1 > STT_TEXT_MAX) l = STT_TEXT_MAX - tn - 1;
        if (!l) continue;
        memcpy(text + tn, s, l);
        tn += l;
        text[tn++] = ' ';
    }
    text[tn] = 0;
    tn = stt_text_clean(text, tn);
    const char *heard = whisper_lang_str(whisper_full_lang_id(ctx));
    SttAnswer a = { .ok = 1, .bytes = tn };
    snprintf(a.lang, sizeof a.lang, "%s", heard && stt_lang_ok(heard) && strcmp(heard, "auto") ? heard : (strcmp(lang, "auto") ? lang : "en"));
    whisper_free(ctx);

    size_t w = 0;
    while (w < tn) {
        ssize_t k = write(5, text + w, tn - w);
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) return answer_error("output");
        w += (size_t)k;
    }
    char line[STT_LINE_MAX];
    if (stt_answer_line(&a, line, sizeof line)) return answer_error("output");
    ssize_t k = write(1, line, strlen(line));
    return k == (ssize_t)strlen(line) ? 0 : 1;
}
