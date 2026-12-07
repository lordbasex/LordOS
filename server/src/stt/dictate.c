/* dictate.c — dictation in lord-server (dictate.h). */
#include "dictate.h"
#include "sttproto.h"
#include "sttrun.h"
#include "sttseg.h"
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
#define QUEUE_MAX 8                     /* pieces waiting for lord-stt (a slow processor): listening stops there */

/* a piece of the dictation (sttseg.c cut it at a pause), waiting for lord-stt */
typedef struct Piece { struct Piece *next; size_t n; float pcm[]; } Piece;

static struct {
    int state, owner, pkg;
    char app[64], lang[STT_LANG_MAX];
    MediaSrc *src;                      /* the microphone (SK_DICTATE): serviced by media.c's loop */
    ARingHdr *ring;                     /* our own mapping of its ring; we are its only reader */
    size_t ring_len;
    SttResampler rs;
    SttSeg *seg;                        /* what is being heard, cut into pieces at the pauses (the main loop's) */
    size_t heard_samples;               /* everything heard, for the timer and the limit */
    double started, last_restrict;
    volatile double finished;           /* when the last one became done or error: an untaken result expires */
    void (*on_mic)(const char *app, int on);
    /* shared with the worker (mu) */
    pthread_t th;
    int th_live;
    volatile int cancel;
    Piece *q_head, *q_tail;             /* the pieces in the order they were said */
    int queued, working;                /* how many wait; one is with lord-stt */
    int closing;                        /* the microphone is closed: the worker ends when the queue is empty */
    int failed;                         /* the worker met an error while listening: the main loop closes the microphone */
    char *text;                         /* STT_TEXT_MAX + 1: the pieces written down and not taken yet */
    char heard[STT_LANG_MAX], error[STT_CODE_MAX];
} D = { .state = D_IDLE, .owner = -1 };

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;

static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }

/* the state: the main loop changes it, and the worker when it finishes (transcribing → done or error) */
static int state_now(void) { pthread_mutex_lock(&mu); int s = D.state; pthread_mutex_unlock(&mu); return s; }
static void state_set(int s) { pthread_mutex_lock(&mu); D.state = s; pthread_mutex_unlock(&mu); }

static void piece_free(Piece *p) { if (p) { explicit_bzero(p->pcm, p->n * sizeof(float)); free(p); } }

/* everything heard and not written down yet is wiped (mu held, or no worker) */
static void wipe_pcm(void) {
    if (D.seg) { explicit_bzero(D.seg, sizeof *D.seg); free(D.seg); }
    D.seg = NULL;
    while (D.q_head) { Piece *p = D.q_head; D.q_head = p->next; piece_free(p); }
    D.q_tail = NULL;
    D.queued = 0;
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

/* the worker: lord-stt on each piece in the order it was said; a piece's audio is wiped as soon as lord-stt answered,
 * its text is added to what the app takes (dictate_take). It ends when the microphone is closed and nothing waits. */
static void *work(void *arg) {
    (void)arg;
    char helper[4096];
    char *text = malloc(STT_TEXT_MAX + 1);
    for (;;) {
        pthread_mutex_lock(&mu);
        while (!D.q_head && !D.closing && !D.cancel) pthread_cond_wait(&cv, &mu);
        if (D.cancel || !D.q_head) { pthread_mutex_unlock(&mu); break; }
        Piece *p = D.q_head;
        D.q_head = p->next;
        if (!D.q_head) D.q_tail = NULL;
        D.queued--;
        D.working = 1;
        pthread_mutex_unlock(&mu);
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
                ok = !stt_run(helper, fd, D.lang, threads, p->pcm, p->n, text, STT_TEXT_MAX + 1, &a, DEADLINE_MS, &D.cancel) && a.ok;
                close(fd);
            }
        }
        piece_free(p);
        pthread_mutex_lock(&mu);
        D.working = 0;
        if (D.cancel) { pthread_mutex_unlock(&mu); break; }
        if (ok) {
            if (text[0] && !stt_text_is_filler(text) && D.text) {
                size_t have = strlen(D.text), add = strlen(text);
                if (have + add + 2 <= STT_TEXT_MAX) {
                    if (have) D.text[have++] = ' ';
                    memcpy(D.text + have, text, add + 1);
                }
            }
            snprintf(D.heard, sizeof D.heard, "%s", a.lang);
        } else {
            /* what was written down so far can still be taken; nothing more is heard */
            snprintf(D.error, sizeof D.error, "%s", a.code[0] ? a.code : "failed");
            D.failed = 1;
            while (D.q_head) { Piece *x = D.q_head; D.q_head = x->next; piece_free(x); }
            D.q_tail = NULL;
            D.queued = 0;
            if (D.state == D_TRANSCRIBING) { D.state = D_ERROR; D.finished = now_ms(); }
            pthread_mutex_unlock(&mu);
            break;
        }
        pthread_mutex_unlock(&mu);
        if (text) explicit_bzero(text, STT_TEXT_MAX + 1);
    }
    pthread_mutex_lock(&mu);
    if (!D.cancel && !D.failed && D.state == D_TRANSCRIBING) { D.state = D_DONE; D.finished = now_ms(); }
    pthread_mutex_unlock(&mu);
    if (text) { explicit_bzero(text, STT_TEXT_MAX + 1); free(text); }
    return NULL;
}

/* the last worker has ended (its thread joined): a new dictation may start */
static int worker_idle(void) {
    if (!D.th_live) return 1;
    pthread_mutex_lock(&mu);
    int running = D.state == D_TRANSCRIBING || D.state == D_LISTENING;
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
    if (!worker_idle() || state_now() == D_LISTENING) { *code = "voice.dictateBusy"; return -1; }
    /* a result another owner never took is dropped after a minute (its window closed while it was being written) */
    if (state_now() != D_IDLE && D.owner != owner && now_ms() - D.finished < 60000) { *code = "voice.dictateBusy"; return -1; }
    if (!dictate_available()) { *code = "voice.dictateNoModel"; return -1; }
    if (pkg ? restrict_blocks_pkg(app, FW_R_NO_MIC) : restrict_blocks(BUILTIN_FWID, FW_R_NO_MIC)) { *code = "voice.dictateRestricted"; return -1; }
    pthread_mutex_lock(&mu);
    wipe_text();
    wipe_pcm();
    D.error[0] = D.heard[0] = 0;
    D.closing = D.failed = D.working = 0;
    pthread_mutex_unlock(&mu);
    D.seg = malloc(sizeof *D.seg);
    D.text = calloc(1, STT_TEXT_MAX + 1);
    if (!D.seg || !D.text) { wipe_pcm(); wipe_text(); *code = "sys.outOfMemory"; return -1; }
    stt_seg_init(D.seg);
    D.src = media_src_new(SK_DICTATE, app);
    if (!D.src) { wipe_pcm(); wipe_text(); *code = "media.tooMany"; return -1; }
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
        wipe_text();
        *code = "rec.noMicrophone";
        return -1;
    }
    D.ring = m;
    D.ring_len = len;
    maudio_mic_drain(D.src->mic);       /* nothing from before the button */
    memset(&D.rs, 0, sizeof D.rs);
    D.heard_samples = 0;
    D.owner = owner;
    D.pkg = pkg;
    snprintf(D.app, sizeof D.app, "%s", app);
    snprintf(D.lang, sizeof D.lang, "%s", lang);
    D.on_mic = on_mic;
    D.cancel = 0;
    D.started = D.last_restrict = now_ms();
    state_set(D_LISTENING);
    if (pthread_create(&D.th, NULL, work, NULL)) {
        mic_close();
        state_set(D_IDLE);
        D.owner = -1;
        wipe_pcm();
        wipe_text();
        *code = "sys.outOfMemory";
        return -1;
    }
    D.th_live = 1;
    if (on_mic) on_mic(app, 1);
    fprintf(stderr, "dictate: %s listening (%s)\n", app, lang);
    *code = NULL;
    return 0;
}

/* a piece ended (sttseg.c): it waits for lord-stt, in order */
static void on_piece(void *u, const float *pcm, size_t n) {
    (void)u;
    if (n < STT_MIN_SAMPLES) return;
    Piece *p = malloc(sizeof *p + n * sizeof(float));
    if (!p) return;
    p->next = NULL;
    p->n = n;
    memcpy(p->pcm, pcm, n * sizeof(float));
    pthread_mutex_lock(&mu);
    if (D.failed || D.cancel) { pthread_mutex_unlock(&mu); piece_free(p); return; }
    if (D.q_tail) D.q_tail->next = p; else D.q_head = p;
    D.q_tail = p;
    D.queued++;
    pthread_cond_signal(&cv);
    pthread_mutex_unlock(&mu);
    fprintf(stderr, "dictate: %s a piece of %.1f s\n", D.app, (double)n / STT_RATE);
}

/* what the microphone wrote since the last look, through the segmenter */
static void drain(void) {
    if (!D.ring || !D.seg) return;
    int16_t buf[4096];
    float f[4096 / 3 + 2];
    for (;;) {
        size_t got = ar_read(D.ring, buf, sizeof buf) / sizeof(int16_t);
        if (!got) break;
        size_t k = stt_resample(&D.rs, buf, got, f, sizeof f / sizeof f[0]);
        D.heard_samples += k;
        stt_seg_feed(D.seg, f, k, on_piece, NULL);
    }
    explicit_bzero(buf, sizeof buf);
    explicit_bzero(f, sizeof f);
}

/* the microphone closes; what was said since the last pause is the last piece, and the worker finishes the queue */
static void begin_transcribe(void) {
    drain();
    mic_close();
    if (D.seg) stt_seg_flush(D.seg, on_piece, NULL);
    pthread_mutex_lock(&mu);
    if (D.seg) { explicit_bzero(D.seg, sizeof *D.seg); free(D.seg); D.seg = NULL; }
    if (D.failed) { D.state = D_ERROR; D.finished = now_ms(); }
    else { D.state = D_TRANSCRIBING; D.closing = 1; pthread_cond_signal(&cv); }
    pthread_mutex_unlock(&mu);
    fprintf(stderr, "dictate: %s stopped after %.1f s\n", D.app, (double)D.heard_samples / STT_RATE);
}

int dictate_stop(int owner) {
    if (D.owner != owner || state_now() != D_LISTENING) return -1;
    begin_transcribe();
    return 0;
}

void dictate_cancel(int owner) {
    if (D.owner != owner) return;
    if (state_now() == D_LISTENING) mic_close();
    pthread_mutex_lock(&mu);
    D.cancel = 1;
    D.state = D_IDLE;
    D.error[0] = 0;
    pthread_cond_signal(&cv);
    pthread_mutex_unlock(&mu);
    if (D.th_live) { pthread_join(D.th, NULL); D.th_live = 0; }       /* stt_run sees cancel within 0.2 s */
    pthread_mutex_lock(&mu);
    wipe_pcm();
    wipe_text();
    pthread_mutex_unlock(&mu);
    D.owner = -1;
}

void dictate_owner_gone(int owner) { if (D.owner == owner && state_now() != D_IDLE) dictate_cancel(owner); }

char *dictate_state_json(int owner) {
    char *o = malloc(240);
    if (!o) return NULL;
    pthread_mutex_lock(&mu);
    int st = D.state;
    if (st != D_IDLE && D.owner != owner) { pthread_mutex_unlock(&mu); snprintf(o, 240, "{\"state\":\"busy\"}"); return o; }
    double secs = (double)D.heard_samples / STT_RATE;
    int level = st == D_LISTENING && D.seg ? D.seg->level : 0;
    /* ready: a piece is written down and waits for dictate_take; working: a piece is with lord-stt or waits for it */
    snprintf(o, 240, "{\"state\":\"%s\",\"seconds\":%.1f,\"max\":%d,\"level\":%d,\"ready\":%s,\"working\":%s,\"error\":\"%s\"}", STATE_NAME[st],
             st == D_IDLE ? 0.0 : secs, DICTATE_MAX_SECONDS, level, D.text && D.text[0] ? "true" : "false",
             st != D_IDLE && (D.working || D.queued) ? "true" : "false", st == D_ERROR ? D.error : "");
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
    int final = D.state == D_DONE;
    if (D.owner != owner || D.state == D_IDLE || !D.text || (!D.text[0] && !final)) { pthread_mutex_unlock(&mu); return NULL; }
    size_t cap = strlen(D.text) * 6 + 96;
    char *o = malloc(cap);
    if (o) {
        size_t k = (size_t)snprintf(o, cap, "{\"text\":");
        k += json_str(o + k, cap - k, D.text);
        snprintf(o + k, cap - k, ",\"lang\":\"%s\",\"final\":%s}", D.heard[0] ? D.heard : strcmp(D.lang, "auto") ? D.lang : "en", final ? "true" : "false");
    }
    explicit_bzero(D.text, STT_TEXT_MAX + 1);          /* taken: not kept here */
    if (!final) { pthread_mutex_unlock(&mu); return o; }
    wipe_text();
    D.state = D_IDLE;
    pthread_mutex_unlock(&mu);
    if (D.th_live) { pthread_join(D.th, NULL); D.th_live = 0; }
    D.owner = -1;
    return o;
}

void dictate_tick(void) {
    if (state_now() != D_LISTENING) return;
    drain();
    double t = now_ms();
    pthread_mutex_lock(&mu);
    int failed = D.failed, backlog = D.queued;
    pthread_mutex_unlock(&mu);
    if (failed) {
        /* lord-stt failed on a piece: nothing more is heard (what was written down before can still be taken) */
        mic_close();
        pthread_mutex_lock(&mu);
        wipe_pcm();
        D.state = D_ERROR;
        D.finished = t;
        pthread_mutex_unlock(&mu);
        return;
    }
    if (t - D.last_restrict > 500) {
        D.last_restrict = t;
        int blocked = D.pkg ? restrict_blocks_pkg(D.app, FW_R_NO_MIC) : restrict_blocks(BUILTIN_FWID, FW_R_NO_MIC);
        if (blocked || (D.src && maudio_failed(D.src->mic) && t - D.started > 3000)) {
            fprintf(stderr, "dictate: %s stopped (%s)\n", D.app, blocked ? "a restriction" : "the microphone failed");
            mic_close();
            pthread_mutex_lock(&mu);
            D.cancel = 1;                               /* the worker drops what it has */
            pthread_cond_signal(&cv);
            pthread_mutex_unlock(&mu);
            if (D.th_live) { pthread_join(D.th, NULL); D.th_live = 0; }
            pthread_mutex_lock(&mu);
            wipe_pcm();
            D.cancel = 0;
            D.state = D_ERROR;
            D.finished = t;
            snprintf(D.error, sizeof D.error, "%s", blocked ? "restricted" : "microphone");
            pthread_mutex_unlock(&mu);
            return;
        }
    }
    /* the limits: a whole dictation's length, a long silence (the microphone isn't left open), a processor that can't
     * keep up. What was said so far is written. */
    if (D.heard_samples >= (size_t)STT_RATE * DICTATE_MAX_SECONDS || backlog >= QUEUE_MAX ||
        (D.seg && stt_seg_idle_ms(D.seg) >= DICTATE_SILENCE_STOP_MS)) begin_transcribe();
}

double dictate_timeout(void) { return state_now() == D_LISTENING ? 100 : -1; }
