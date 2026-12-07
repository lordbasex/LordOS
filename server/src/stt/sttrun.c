/* sttrun.c — starts lord-stt for one job and reads its answer strictly (sttrun.h). */
#include "sttrun.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static long now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000L + t.tv_nsec / 1000000L; }

int stt_helper_path(char *out, size_t cap) {
    char self[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", self, sizeof self - 1);
    if (n <= 0) return -1;
    self[n] = 0;
    char *slash = strrchr(self, '/');
    if (!slash) return -1;
    *slash = 0;
    if ((size_t)snprintf(out, cap, "%s/lord-stt", self) >= cap) return -1;
    struct stat st;
    if (stat(out, &st) || !S_ISREG(st.st_mode) || !(st.st_mode & S_IXUSR)) return -1;
    if ((st.st_uid != 0 && st.st_uid != getuid()) || (st.st_mode & 022)) return -1;
    return 0;
}

/* a model file: regular, root's (a package installed it) or, for tests, the user's own, not writable by others */
static int model_fd_ok(int fd) {
    struct stat st;
    return !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size >= 1024 && (st.st_uid == 0 || st.st_uid == getuid()) && !(st.st_mode & 022);
}

int stt_model_open(const char *dir, const SttModel **id) {
    char p[PATH_MAX];
    for (int i = 0; i < STT_NMODELS; i++) {
        if ((size_t)snprintf(p, sizeof p, "%s/%s", dir, STT_MODELS[i].file) >= sizeof p) continue;
        int fd = open(p, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
        if (fd < 0) continue;
        if (!model_fd_ok(fd)) { close(fd); continue; }
        if (id) *id = &STT_MODELS[i];
        return fd;
    }
    return -1;
}

unsigned stt_models_installed(const char *dir) {
    char p[PATH_MAX];
    unsigned m = 0;
    for (int i = 0; i < STT_NMODELS; i++) {
        if ((size_t)snprintf(p, sizeof p, "%s/%s", dir, STT_MODELS[i].file) >= sizeof p) continue;
        int fd = open(p, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
        if (fd < 0) continue;
        if (model_fd_ok(fd)) m |= 1u << i;
        close(fd);
    }
    return m;
}

static void set_code(SttAnswer *a, const char *code) {
    memset(a, 0, sizeof *a);
    snprintf(a->code, sizeof a->code, "%s", code);
}

int stt_run(const char *helper, int model_fd, const char *lang, int threads, const float *pcm, size_t n,
            char *text, size_t cap, SttAnswer *ans, long deadline_ms, volatile int *cancel) {
    set_code(ans, "helper");
    if (text && cap) text[0] = 0;
    char req[STT_LINE_MAX];
    if (!helper || model_fd < 0 || !pcm || !text || cap < STT_TEXT_MAX + 1 || stt_request_line(lang, threads, n, req, sizeof req)) {
        set_code(ans, "request");
        return -1;
    }
    if (!model_fd_ok(model_fd)) { set_code(ans, "model"); return -1; }
    int audio = memfd_create("lord-stt-audio", MFD_CLOEXEC | MFD_ALLOW_SEALING), out = memfd_create("lord-stt-text", MFD_CLOEXEC);
    int model = -1, inp[2] = { -1, -1 }, outp[2] = { -1, -1 }, rc = -1;
    pid_t pid = 0;
    size_t bytes = n * sizeof(float);
    if (audio < 0 || out < 0) goto done;
    {
        size_t w = 0;
        while (w < bytes) {
            ssize_t k = write(audio, (const char *)pcm + w, bytes - w);
            if (k < 0 && errno == EINTR) continue;
            if (k <= 0) goto done;
            w += (size_t)k;
        }
        if (fcntl(audio, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE | F_SEAL_SEAL) || lseek(audio, 0, SEEK_SET)) goto done;
    }
    /* the model: a descriptor lord-server opened itself for this job (stt_model_open), read from its start */
    if (lseek(model_fd, 0, SEEK_SET) || (model = fcntl(model_fd, F_DUPFD_CLOEXEC, 3)) < 0) goto done;
    if (pipe2(inp, O_CLOEXEC) || pipe2(outp, O_CLOEXEC)) goto done;
    {
        /* every source above the targets first: a dup2 onto 3..5 must never overwrite a source still to be moved */
        int src[5] = { inp[0], outp[1], model, audio, out }, hi[5];
        int bad = 0;
        for (int i = 0; i < 5; i++) { hi[i] = fcntl(src[i], F_DUPFD_CLOEXEC, 16); if (hi[i] < 0) bad = 1; }
        if (bad) { for (int i = 0; i < 5; i++) if (hi[i] >= 0) close(hi[i]); goto done; }
        posix_spawn_file_actions_t fa;
        posix_spawn_file_actions_init(&fa);
        posix_spawn_file_actions_adddup2(&fa, hi[0], 0);
        posix_spawn_file_actions_adddup2(&fa, hi[1], 1);
        posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
        posix_spawn_file_actions_adddup2(&fa, hi[2], 3);
        posix_spawn_file_actions_adddup2(&fa, hi[3], 4);
        posix_spawn_file_actions_adddup2(&fa, hi[4], 5);
        posix_spawnattr_t at;
        posix_spawnattr_init(&at);
        sigset_t none, all;
        sigemptyset(&none);
        sigfillset(&all);
        posix_spawnattr_setsigmask(&at, &none);
        posix_spawnattr_setsigdefault(&at, &all);
        posix_spawnattr_setflags(&at, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF);
        char *argv[] = { "lord-stt", NULL }, *envp[] = { NULL };
        int e = posix_spawn(&pid, helper, &fa, &at, argv, envp);
        posix_spawn_file_actions_destroy(&fa);
        posix_spawnattr_destroy(&at);
        for (int i = 0; i < 5; i++) close(hi[i]);
        close(inp[0]); inp[0] = -1;
        close(outp[1]); outp[1] = -1;
        if (e) { pid = 0; goto done; }
    }
    if (write(inp[1], req, strlen(req)) != (ssize_t)strlen(req)) goto done;
    close(inp[1]); inp[1] = -1;
    {
        char line[STT_LINE_MAX + 2];
        size_t ln = 0;
        long until = now_ms() + deadline_ms;
        for (;;) {
            if (cancel && *cancel) { set_code(ans, "cancelled"); goto done; }
            long left = until - now_ms();
            if (left <= 0) { set_code(ans, "timeout"); goto done; }
            struct pollfd p = { outp[0], POLLIN, 0 };
            int pr = poll(&p, 1, left > 200 ? 200 : (int)left);     /* a cancel is seen within 0.2 s */
            if (pr < 0 && errno == EINTR) continue;
            if (pr < 0) goto done;
            if (!pr) continue;
            ssize_t r = read(outp[0], line + ln, sizeof line - 1 - ln);
            if (r < 0 && errno == EINTR) continue;
            if (r <= 0) break;
            ln += (size_t)r;
            if (ln >= sizeof line - 1 || memchr(line, '\n', ln)) break;
        }
        line[ln] = 0;
        SttAnswer a;
        if (stt_answer_parse(line, ln, &a)) { set_code(ans, "answer"); goto done; }
        if (a.ok) {
            struct stat st;
            if (fstat(out, &st) || (size_t)st.st_size != a.bytes || a.bytes > cap - 1 || lseek(out, 0, SEEK_SET)) { set_code(ans, "answer"); goto done; }
            size_t got = 0;
            while (got < a.bytes) {
                ssize_t k = read(out, text + got, a.bytes - got);
                if (k < 0 && errno == EINTR) continue;
                if (k <= 0) { set_code(ans, "answer"); goto done; }
                got += (size_t)k;
            }
            text[got] = 0;
            /* the helper cleaned it; cleaned again here, so nothing of its bytes reaches JS unchecked */
            stt_text_clean(text, got);
        }
        *ans = a;
        rc = 0;
    }
done:
    if (pid > 0) {
        kill(pid, SIGKILL);              /* one job: it has said all it may say */
        while (waitpid(pid, NULL, 0) < 0 && errno == EINTR) { }
    }
    if (inp[0] >= 0) close(inp[0]);
    if (inp[1] >= 0) close(inp[1]);
    if (outp[0] >= 0) close(outp[0]);
    if (outp[1] >= 0) close(outp[1]);
    if (model >= 0) close(model);
    if (audio >= 0) close(audio);
    if (out >= 0) close(out);
    if (rc && !ans->code[0]) set_code(ans, "helper");
    if (rc && text && cap) text[0] = 0;
    return rc;
}
