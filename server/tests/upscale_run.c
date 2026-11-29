/* upscale_run.c — lord-upscale without lord-server (tests/upscale_test.sh, tools/upscale/upscale-wallpapers.sh).
 *
 *   upscale-run <lord-upscale> <models> run <in.ppm|in.pam> <out.pam> [model] [cpu|gpu] [tile]
 *       a P6 (RGB) or P7 RGB_ALPHA picture through the helper exactly as lord-server sends it (premultiplied ARGB32 in a
 *       sealed memfd, the models folder as a read-only fd); the result as P7 RGB_ALPHA. Prints the progress, the backend
 *       and the time. Exit 0 only when the answer passed ups_check_reply.
 *   upscale-run <lord-upscale> <models> raw '<json>' <w> <h> [fd bytes] [unsealed] [cpu|gpu]
 *       sends any request (the refusals' tests): prints the reply's type and JSON
 *   upscale-run <lord-upscale> <models> selftest [cpu|gpu] [after]
 *       what the confinement blocks; with "after", once a small job ran (ncnn and the driver loaded) */
#include "doc/proto.h"
#include "doc/wire.h"
#include "upscale/upsproto.h"

#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int sock;
static pid_t child;

static double now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static void start(const char *helper, const char *models, int gpu) {
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv)) { perror("socketpair"); exit(2); }
    child = fork();
    if (!child) {
        dup2(sv[1], 3);
        char *argv[] = { "lord-upscale", NULL };
        char *envp[] = { "LANG=C.UTF-8", "MESA_SHADER_CACHE_DISABLE=true", NULL };
        execve(helper, argv, envp);
        _exit(127);
    }
    close(sv[1]);
    sock = sv[0];
    int fd = open(models, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) { perror(models); exit(2); }
    doc_send(sock, DQ_INIT_FD, 0, "{\"role\":\"ro\"}", 13, &fd, 1);
    close(fd);
    const char *go = gpu ? "{\"mode\":\"upscale\",\"gpu\":true}" : "{\"mode\":\"upscale\"}";
    doc_send(sock, DQ_INIT_GO, 0, go, strlen(go), NULL, 0);
    DocMsg m;
    if (doc_recv(sock, &m) || m.h.op != DR_DONE) { fprintf(stderr, "the helper did not start\n"); exit(2); }
    doc_msg_free(&m);
}

/* P6 or P7 (RGB / RGB_ALPHA, maxval 255) → premultiplied ARGB32 */
static uint32_t *read_picture(const char *path, int *w, int *h) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    char magic[3] = "";
    int maxv = 0, depth = 3;
    if (fscanf(f, "%2s", magic) != 1) { fclose(f); return NULL; }
    if (!strcmp(magic, "P6")) {
        if (fscanf(f, "%d %d %d", w, h, &maxv) != 3) { fclose(f); return NULL; }
        fgetc(f);
    } else if (!strcmp(magic, "P7")) {
        char key[32], val[32];
        while (fscanf(f, "%31s", key) == 1 && strcmp(key, "ENDHDR")) {
            if (fscanf(f, "%31s", val) != 1) break;
            if (!strcmp(key, "WIDTH")) *w = atoi(val);
            else if (!strcmp(key, "HEIGHT")) *h = atoi(val);
            else if (!strcmp(key, "DEPTH")) depth = atoi(val);
            else if (!strcmp(key, "MAXVAL")) maxv = atoi(val);
        }
        fgetc(f);
    } else { fclose(f); return NULL; }
    if (*w < 1 || *h < 1 || *w > 16384 || *h > 16384 || maxv != 255 || (depth != 3 && depth != 4)) { fclose(f); return NULL; }
    size_t n = (size_t)*w * *h;
    unsigned char *raw = malloc(n * depth);
    uint32_t *px = malloc(n * 4);
    if (!raw || !px || fread(raw, depth, n, f) != n) { fclose(f); free(raw); free(px); return NULL; }
    fclose(f);
    for (size_t i = 0; i < n; i++) {
        uint32_t a = depth == 4 ? raw[i * 4 + 3] : 255, r = raw[i * depth], g = raw[i * depth + 1], b = raw[i * depth + 2];
        if (a < 255) { r = (r * a + 127) / 255; g = (g * a + 127) / 255; b = (b * a + 127) / 255; }
        px[i] = a << 24 | r << 16 | g << 8 | b;
    }
    free(raw);
    return px;
}

static int write_pam(const char *path, const uint32_t *px, int w, int h) {
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    fprintf(f, "P7\nWIDTH %d\nHEIGHT %d\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n", w, h);
    for (size_t i = 0; i < (size_t)w * h; i++) {
        uint32_t p = px[i], a = p >> 24, c[3] = { p >> 16 & 255, p >> 8 & 255, p & 255 };
        unsigned char o[4];
        for (int k = 0; k < 3; k++) o[k] = (unsigned char)(a == 255 || !a ? c[k] : (c[k] * 255 + a / 2) / a > 255 ? 255 : (c[k] * 255 + a / 2) / a);
        o[3] = (unsigned char)a;
        fwrite(o, 1, 4, f);
    }
    return fclose(f);
}

/* the pixels in a memfd: sealed (as lord-server's media_memfd_from_pixels) unless told otherwise */
static int pixels_fd(const uint32_t *px, size_t bytes, size_t fill, int seal) {
    int fd = memfd_create("upscale-run", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (fd < 0 || ftruncate(fd, (off_t)bytes)) return -1;
    if (px && fill && pwrite(fd, px, fill, 0) != (ssize_t)fill) return -1;
    if (seal && fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE | F_SEAL_SEAL)) return -1;
    return fd;
}

/* the final reply after the progress; prints each */
static int answer(DocMsg *out, int quiet) {
    for (;;) {
        DocMsg m;
        if (doc_recv(sock, &m)) { printf("crash\n"); return -1; }
        if (m.h.op == DR_PROG) { if (!quiet) printf("prog %s\n", m.json ? m.json : ""); doc_msg_free(&m); continue; }
        *out = m;
        return (int)m.h.op;
    }
}

int main(int argc, char **argv) {
    if (argc < 4) { fprintf(stderr, "usage: upscale-run <lord-upscale> <models> run|raw|selftest …\n"); return 2; }
    const char *helper = argv[1], *models = argv[2], *cmd = argv[3];
    if (!strcmp(cmd, "run") && argc > 5) {
        int w = 0, h = 0;
        uint32_t *px = read_picture(argv[4], &w, &h);
        if (!px) { fprintf(stderr, "%s: not a P6/P7 picture\n", argv[4]); return 2; }
        UpsReq q = { .w = w, .h = h, .model = ups_model_id(argc > 6 ? argv[6] : "x4plus"), .tile = argc > 8 ? atoi(argv[8]) : 0 };
        if (!q.model) { fprintf(stderr, "unknown model\n"); return 2; }
        int e = ups_out_size(w, h, &q.out_w, &q.out_h);
        if (e) { printf("refused %s\n", ups_err_name(e)); return 3; }
        char json[256];
        size_t jl = ups_format_request(&q, json, sizeof json);
        int fd = pixels_fd(px, (size_t)w * h * 4, (size_t)w * h * 4, 1);
        free(px);
        if (fd < 0 || !jl) { perror("memfd"); return 2; }
        double t0 = now_ms();
        start(helper, models, argc > 7 && !strcmp(argv[7], "gpu"));
        double t1 = now_ms();
        doc_send(sock, DQ_UPSCALE, 1, json, jl, &fd, 1);
        close(fd);
        DocMsg m;
        int kind = answer(&m, getenv("QUIET") != NULL);
        double t2 = now_ms();
        int st = 1;
        char backend[16] = "";
        if (kind == DR_IMG && m.nfds == 1 && !ups_check_reply(m.json, m.len, &q, backend, sizeof backend)) {
            size_t n = (size_t)q.out_w * q.out_h * 4;
            if (doc_check_sealed(m.fds[0], n) >= 0) {
                uint32_t *res = mmap(NULL, n, PROT_READ, MAP_SHARED, m.fds[0], 0);
                if (res != MAP_FAILED && !write_pam(argv[5], res, q.out_w, q.out_h)) st = 0;
                if (res != MAP_FAILED) munmap(res, n);
            }
            printf("img %s\n", m.json);
            printf("%dx%d -> %dx%d on %s: start %.0f ms, job %.0f ms\n", w, h, q.out_w, q.out_h, backend, t1 - t0, t2 - t1);
        } else printf("%s %s\n", kind == DR_ERR ? "err" : "bad", m.json ? m.json : "");
        if (kind > 0) doc_msg_free(&m);
        close(sock);
        waitpid(child, NULL, 0);
        return st;
    }
    if (!strcmp(cmd, "raw") && argc > 6) {
        int w = atoi(argv[5]), h = atoi(argv[6]);
        size_t bytes = argc > 7 ? strtoull(argv[7], NULL, 10) : (size_t)(w > 0 ? w : 1) * (h > 0 ? h : 1) * 4;
        int fd = pixels_fd(NULL, bytes ? bytes : 4, 0, !(argc > 8 && !strcmp(argv[8], "unsealed")));
        if (fd < 0) { perror("memfd"); return 2; }
        start(helper, models, argc > 9 && !strcmp(argv[9], "gpu"));
        doc_send(sock, DQ_UPSCALE, 1, argv[4], strlen(argv[4]), &fd, 1);
        close(fd);
        DocMsg m;
        int kind = answer(&m, 1);
        printf("%s %s\n", kind == DR_ERR ? "err" : kind == DR_IMG ? "img" : kind < 0 ? "crash" : "other", kind > 0 && m.json ? m.json : "");
        if (kind > 0) doc_msg_free(&m);
        close(sock);
        waitpid(child, NULL, 0);
        return 0;
    }
    if (!strcmp(cmd, "selftest")) {
        int gpu = argc > 4 && !strcmp(argv[4], "gpu");
        start(helper, models, gpu);
        if (argc > 5 && !strcmp(argv[5], "after")) {
            uint32_t px[16 * 16];
            for (int i = 0; i < 256; i++) px[i] = 0xff000000u | ((uint32_t)(i * 997) & 0xffffff);
            int fd = pixels_fd(px, sizeof px, sizeof px, 1);
            const char *j = "{\"w\":16,\"h\":16,\"model\":\"x4plus-anime\",\"tile\":0,\"threads\":2}";
            doc_send(sock, DQ_UPSCALE, 1, j, strlen(j), &fd, 1);
            close(fd);
            DocMsg m;
            int kind = answer(&m, 1);
            printf("job %s %s\n", kind == DR_IMG ? "img" : "failed", kind > 0 && m.json ? m.json : "");
            if (kind > 0) doc_msg_free(&m);
        }
        doc_send(sock, DQ_SELFTEST, 2, NULL, 0, NULL, 0);
        DocMsg m;
        int kind = answer(&m, 1);
        printf("%s\n", kind == DR_DONE && m.json ? m.json : "{\"crash\":true}");
        if (kind > 0) doc_msg_free(&m);
        close(sock);
        waitpid(child, NULL, 0);
        return kind == DR_DONE ? 0 : 1;
    }
    fprintf(stderr, "unknown command\n");
    return 2;
}
