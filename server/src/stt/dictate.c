/* dictate.c — dictation in lord-server (dictate.h). */
#include "dictate.h"
#include "sttproto.h"
#include "sttrun.h"
#include "../media/media_int.h"
#include "../media/aring.h"
#include "../sec/restrict.h"
#include "../fw/rules.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

enum { D_IDLE, D_LISTENING, D_TRANSCRIBING, D_DONE, D_ERROR };
static const char *const STATE_NAME[] = { "idle", "listening", "transcribing", "done", "error" };

#define DEADLINE_MS (5L * 60 * 1000)
#define BUILTIN_FWID "lordos"

static struct {
    int state, owner, pkg;
    char app[64], lang[STT_LANG_MAX];
    MediaSrc *src;                      /* the microphone (SK_DICTATE): serviced by media.c's loop */
    ARingHdr *ring;                     /* our own mapping of its ring; we are its only reader */
    size_t ring_len;
    SttResampler rs;
    float *pcm;                         /* STT_MAX_SAMPLES at 16 kHz */
    size_t n;
    double started, last_restrict;
    volatile double finished;           /* when the last one became done or error: an untaken result expires */
    void (*on_mic)(const char *app, int on);
    /* the worker's */
    pthread_t th;
    int th_live;
    volatile int cancel;
    char *text;                         /* STT_TEXT_MAX + 1 */
    char heard[STT_LANG_MAX], error[STT_CODE_MAX];
} D = { .state = D_IDLE, .owner = -1 };

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;

static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }

static void wipe_pcm(void) {
    if (D.pcm) { explicit_bzero(D.pcm, STT_MAX_SAMPLES * sizeof(float)); free(D.pcm); }
    D.pcm = NULL;
    D.n = 0;
}
static void wipe_text(void) {
    if (D.text) { explicit_bzero(D.text, STT_TEXT_MAX + 1); free(D.text); }
    D.text = NULL;
}

static void mic_close(void) {
    if (D.ring) munmap(D.ring, D.ring_len);
    D.ring = NULL;
    if (D.src) media_src_close(D.src);
    D.src = NULL;
    if (D.on_mic) D.on_mic(D.app, 0);
}

int dictate_available(void) {
    char h[4096];
    return !stt_helper_path(h, sizeof h) && stt_models_installed(STT_MODEL_DIR) != 0;
}

char *dictate_models_json(void) {
    unsigned m = stt_models_installed(STT_MODEL_DIR);
    char *o = malloc(256);
    if (!o) return NULL;
    size_t k = 0;
    o[k++] = '[';
    for (int i = 0; i < STT_NMODELS; i++) if (m & (1u << i)) k += (size_t)snprintf(o + k, 256 - k, "%s\"%s\"", k > 1 ? "," : "", STT_MODELS[i].id);
    snprintf(o + k, 256 - k, "]");
    return o;
}

/* the worker: lord-stt on what was heard; then the audio is wiped */
static void *work(void *arg) {
    (void)arg;
    char helper[4096];
    char *text = malloc(STT_TEXT_MAX + 1);
    SttAnswer a;
    memset(&a, 0, sizeof a);
    int ok = 0;
    if (!text) snprintf(a.code, sizeof a.code, "memory");
    else if (stt_helper_path(helper, sizeof helper)) snprintf(a.code, sizeof a.code, "no-helper");
    else {
        int fd = stt_model_open(STT_MODEL_DIR, NULL);
        if (fd < 0) snprintf(a.code, sizeof a.code, "no-model");
        else {
            long cpus = sysconf(_SC_NPROCESSORS_ONLN);
            int threads = cpus > 8 ? 8 : cpus < 1 ? 1 : (int)cpus;
            ok = !stt_run(helper, fd, D.lang, threads, D.pcm, D.n, text, STT_TEXT_MAX + 1, &a, DEADLINE_MS, &D.cancel) && a.ok;
            close(fd);
        }
    }
    pthread_mutex_lock(&mu);
    wipe_pcm();
    D.finished = now_ms();
    if (D.cancel) { if (text) { explicit_bzero(text, STT_TEXT_MAX + 1); free(text); } }
    else if (ok) { D.text = text; snprintf(D.heard, sizeof D.heard, "%s", a.lang); D.state = D_DONE; }
    else {
        if (text) { explicit_bzero(text, STT_TEXT_MAX + 1); free(text); }
        snprintf(D.error, sizeof D.error, "%s", a.code[0] ? a.code : "failed");
        D.state = D_ERROR;
    }
    pthread_mutex_unlock(&mu);
    return NULL;
}

/* the last worker has ended (its thread joined): a new dictation may start */
static int worker_idle(void) {
    if (!D.th_live) return 1;
    pthread_mutex_lock(&mu);
    int running = D.state == D_TRANSCRIBING;
    pthread_mutex_unlock(&mu);
    if (running) return 0;
    pthread_join(D.th, NULL);
    D.th_live = 0;
    return 1;
}

int dictate_start(int owner, const char *app, int pkg, const char *lang, void (*on_mic)(const char *app, int on), const char **code) {
    static const char *dummy;
    if (!code) code = &dummy;
    *code = "sys.badArgument";
    if (!app || !*app || strlen(app) >= sizeof D.app || !stt_lang_ok(lang)) return -1;
    if (!worker_idle() || D.state == D_LISTENING) { *code = "voice.dictateBusy"; return -1; }
    /* a result another owner never took is dropped after a minute (its window closed while it was being written) */
    if (D.state != D_IDLE && D.owner != owner && now_ms() - D.finished < 60000) { *code = "voice.dictateBusy"; return -1; }
    if (!dictate_available()) { *code = "voice.dictateNoModel"; return -1; }
    if (pkg ? restrict_blocks_pkg(app, FW_R_NO_MIC) : restrict_blocks(BUILTIN_FWID, FW_R_NO_MIC)) { *code = "voice.dictateRestricted"; return -1; }
    pthread_mutex_lock(&mu);
    wipe_text();
    wipe_pcm();
    D.error[0] = D.heard[0] = 0;
    pthread_mutex_unlock(&mu);
    D.pcm = calloc(STT_MAX_SAMPLES, sizeof(float));
    if (!D.pcm) { *code = "sys.outOfMemory"; return -1; }
    D.src = media_src_new(SK_DICTATE, app);
    if (!D.src) { wipe_pcm(); *code = "media.tooMany"; return -1; }
    int ring = -1;
    D.src->mic = maudio_open(1, app, "Dictation", "", &ring);
    void *m = MAP_FAILED;
    size_t len = ar_bytes(1u << 18);
    if (D.src->mic && ring >= 0) m = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED, ring, 0);
    if (!D.src->mic || m == MAP_FAILED || ((ARingHdr *)m)->magic != AR_MAGIC || ((ARingHdr *)m)->channels != 1 ||
        ar_bytes(((ARingHdr *)m)->size) != len) {
        if (m != MAP_FAILED) munmap(m, len);
        media_src_close(D.src);
        D.src = NULL;
        wipe_pcm();
        *code = "rec.noMicrophone";
        return -1;
    }
    D.ring = m;
    D.ring_len = len;
    maudio_mic_drain(D.src->mic);       /* nothing from before the button */
    memset(&D.rs, 0, sizeof D.rs);
    D.owner = owner;
    D.pkg = pkg;
    snprintf(D.app, sizeof D.app, "%s", app);
    snprintf(D.lang, sizeof D.lang, "%s", lang);
    D.on_mic = on_mic;
    D.cancel = 0;
    D.started = D.last_restrict = now_ms();
    D.state = D_LISTENING;
    if (on_mic) on_mic(app, 1);
    fprintf(stderr, "dictate: %s listening (%s)\n", app, lang);
    *code = NULL;
    return 0;
}

/* what the microphone wrote since the last look, into the buffer */
static void drain(void) {
    if (!D.ring) return;
    int16_t buf[4096];
    for (;;) {
        size_t got = ar_read(D.ring, buf, sizeof buf) / sizeof(int16_t);
        if (!got) break;
        D.n += stt_resample(&D.rs, buf, got, D.pcm + D.n, STT_MAX_SAMPLES - D.n);
    }
}

static void begin_transcribe(void) {
    drain();
    mic_close();
    if (D.n < STT_MIN_SAMPLES) {
        wipe_pcm();
        D.text = calloc(1, STT_TEXT_MAX + 1);
        snprintf(D.heard, sizeof D.heard, "%s", strcmp(D.lang, "auto") ? D.lang : "en");
        D.state = D.text ? D_DONE : D_ERROR;
        D.finished = now_ms();
        if (!D.text) snprintf(D.error, sizeof D.error, "memory");
        return;
    }
    D.state = D_TRANSCRIBING;
    D.cancel = 0;
    if (pthread_create(&D.th, NULL, work, NULL)) {
        wipe_pcm();
        D.state = D_ERROR;
        D.finished = now_ms();
        snprintf(D.error, sizeof D.error, "thread");
        return;
    }
    D.th_live = 1;
    fprintf(stderr, "dictate: %s transcribing %.1f s\n", D.app, (double)D.n / STT_RATE);
}

int dictate_stop(int owner) {
    if (D.owner != owner || D.state != D_LISTENING) return -1;
    begin_transcribe();
    return 0;
}

void dictate_cancel(int owner) {
    if (D.owner != owner) return;
    if (D.state == D_LISTENING) mic_close();
    pthread_mutex_lock(&mu);
    int was = D.state;
    D.cancel = 1;
    if (was != D_TRANSCRIBING) { wipe_pcm(); wipe_text(); }
    D.state = D_IDLE;
    D.error[0] = 0;
    pthread_mutex_unlock(&mu);
    if (was == D_TRANSCRIBING && D.th_live) { pthread_join(D.th, NULL); D.th_live = 0; }   /* stt_run sees cancel within 0.2 s */
    pthread_mutex_lock(&mu);
    wipe_pcm();
    wipe_text();
    pthread_mutex_unlock(&mu);
    D.owner = -1;
}

void dictate_owner_gone(int owner) { if (D.owner == owner && D.state != D_IDLE) dictate_cancel(owner); }

char *dictate_state_json(int owner) {
    char *o = malloc(160);
    if (!o) return NULL;
    pthread_mutex_lock(&mu);
    int st = D.state;
    if (st != D_IDLE && D.owner != owner) { pthread_mutex_unlock(&mu); snprintf(o, 160, "{\"state\":\"busy\"}"); return o; }
    double secs = (double)D.n / STT_RATE;
    size_t tail = STT_RATE / 10;
    int level = st == D_LISTENING && D.n ? stt_level(D.pcm + (D.n > tail ? D.n - tail : 0), D.n > tail ? tail : D.n) : 0;
    snprintf(o, 160, "{\"state\":\"%s\",\"seconds\":%.1f,\"max\":%d,\"level\":%d,\"error\":\"%s\"}", STATE_NAME[st], secs, STT_MAX_SECONDS,
             level, st == D_ERROR ? D.error : "");
    pthread_mutex_unlock(&mu);
    return o;
}

/* the text as a JSON string: quotes, backslashes and control bytes escaped (stt_text_clean left no control byte) */
static size_t json_str(char *o, size_t cap, const char *s) {
    size_t k = 0;
    if (k < cap) o[k++] = '"';
    for (; *s && k + 7 < cap; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') { o[k++] = '\\'; o[k++] = (char)c; }
        else if (c < 0x20) k += (size_t)snprintf(o + k, cap - k, "\\u%04x", c);
        else o[k++] = (char)c;
    }
    if (k < cap) o[k++] = '"';
    return k;
}

char *dictate_take(int owner) {
    pthread_mutex_lock(&mu);
    if (D.owner != owner || D.state != D_DONE || !D.text) { pthread_mutex_unlock(&mu); return NULL; }
    size_t cap = strlen(D.text) * 6 + 64;
    char *o = malloc(cap);
    if (o) {
        size_t k = (size_t)snprintf(o, cap, "{\"text\":");
        k += json_str(o + k, cap - k, D.text);
        snprintf(o + k, cap - k, ",\"lang\":\"%s\"}", D.heard);
    }
    wipe_text();
    D.state = D_IDLE;
    pthread_mutex_unlock(&mu);
    if (D.th_live) { pthread_join(D.th, NULL); D.th_live = 0; }
    D.owner = -1;
    return o;
}

void dictate_tick(void) {
    if (D.state != D_LISTENING) return;
    drain();
    double t = now_ms();
    if (t - D.last_restrict > 500) {
        D.last_restrict = t;
        int blocked = D.pkg ? restrict_blocks_pkg(D.app, FW_R_NO_MIC) : restrict_blocks(BUILTIN_FWID, FW_R_NO_MIC);
        if (blocked || (D.src && maudio_failed(D.src->mic) && t - D.started > 3000)) {
            fprintf(stderr, "dictate: %s stopped (%s)\n", D.app, blocked ? "a restriction" : "the microphone failed");
            mic_close();
            pthread_mutex_lock(&mu);
            wipe_pcm();
            D.state = D_ERROR;
            D.finished = t;
            snprintf(D.error, sizeof D.error, "%s", blocked ? "restricted" : "microphone");
            pthread_mutex_unlock(&mu);
            return;
        }
    }
    if (D.n >= STT_MAX_SAMPLES) begin_transcribe();       /* the limit: what was said so far is written */
}

double dictate_timeout(void) { return D.state == D_LISTENING ? 100 : -1; }
