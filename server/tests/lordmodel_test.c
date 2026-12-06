/* lordmodel_test.c — lord-model, the sandboxed reader of a community theme's 3D models (src/cube/lordmodel.c,
 * src/cube/modelhost.c; docs/CUBE.md "Community models"; AGENTS.md "lord-model").
 *   1. The sandbox, probed from inside: after lordmodel_lockdown() (exactly what the helper's main does before it reads
 *      a byte) no file opens or is created, no socket of any family, no socketpair, no fork, no thread, no program,
 *      no memfd; no_new_privs on, not dumpable, no core, CPU and address-space limits set.
 *   2. The real build/lord-model through modelhost.c: the hand-made models come back as gltf.c parses them in-process,
 *      from bytes and from a read-only file; garbage is refused with lord-model's reason; a writable fd and a tiny file
 *      are refused before anything starts.
 *   3. Stand-ins for a helper taken over by a hostile model: one that hangs is killed at the timeout, one that floods
 *      is cut at MODELBLOB_MAX and killed, one that crashes or exits non-zero is an error, one that answers garbage is
 *      refused by the decoder; a helper writable by its group is never started; at most LORDMODEL_JOBS_MAX at once;
 *      every child reaped.
 *   build/lordmodel-test build/lord-model */
#include "cube/gltf.h"
#include "cube/modelblob.h"
#include "cube/modelhost.h"
#include "gltf_build.h"

#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

void lordmodel_lockdown(void);

static int pass, fail;
#define CHECK(cond, name) do { if (cond) pass++; else { fail++; printf("FAILED: %s (line %d)\n", name, __LINE__); } } while (0)

static double mono_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

/* ---- 1. the sandbox from inside ---- */
enum { P_OPEN, P_CREATE, P_OPENDIR, P_UNIX, P_INET, P_INET6, P_NETLINK, P_PAIR, P_FORK, P_THREAD, P_EXEC, P_MEMFD,
       P_NNP, P_DUMP, P_CORE, P_CPU, P_AS, P_N };
static const char *const PNAME[P_N] = {
    "open /etc/hostname refused", "creating a file refused", "opening a folder refused", "AF_UNIX socket refused",
    "AF_INET socket refused", "AF_INET6 socket refused", "netlink socket refused", "socketpair refused", "fork refused",
    "a thread refused", "execve refused", "memfd_create refused", "no_new_privs on", "not dumpable", "no core files",
    "CPU limit at most 6 s", "address space at most 512 MB",
};
static void *thread_fn(void *a) { return a; }

static void test_sandbox(void) {
    int p[2];
    if (pipe(p)) { CHECK(0, "pipe"); return; }
    pid_t pid = fork();
    if (pid == 0) {
        close(p[0]);
        /* stderr a regular file, as when lord-server logs to /var/log/lordos: the helper must survive writing to it */
        char logf[] = "/tmp/lordmodel-probe-log.XXXXXX";
        int lf = mkstemp(logf);
        if (lf >= 0) { dup2(lf, 2); close(lf); unlink(logf); }
        lordmodel_lockdown();
        if (write(2, "probe\n", 6) < 0) { /* EFBIG: the file can't grow, and that is all */ }
        unsigned char r[P_N];
        memset(r, 0, sizeof r);
        r[P_OPEN] = open("/etc/hostname", O_RDONLY | O_CLOEXEC) < 0;
        r[P_CREATE] = open("/tmp/lordmodel-probe", O_WRONLY | O_CREAT | O_CLOEXEC, 0600) < 0;
        r[P_OPENDIR] = open("/", O_RDONLY | O_DIRECTORY | O_CLOEXEC) < 0;
        r[P_UNIX] = socket(AF_UNIX, SOCK_STREAM, 0) < 0;
        r[P_INET] = socket(AF_INET, SOCK_STREAM, 0) < 0;
        r[P_INET6] = socket(AF_INET6, SOCK_DGRAM, 0) < 0;
        r[P_NETLINK] = socket(AF_NETLINK, SOCK_RAW, 0) < 0;
        int sv[2];
        r[P_PAIR] = socketpair(AF_UNIX, SOCK_STREAM, 0, sv) < 0;
        pid_t f = fork();
        if (f == 0) _exit(0);
        r[P_FORK] = f < 0;
        pthread_t th;
        r[P_THREAD] = pthread_create(&th, NULL, thread_fn, NULL) != 0;
        char *const av[] = { "true", NULL }, *const ev[] = { NULL };
        execve("/bin/true", av, ev);
        r[P_EXEC] = 1;                  /* still here */
        r[P_MEMFD] = memfd_create("probe", 0) < 0;
        r[P_NNP] = prctl(PR_GET_NO_NEW_PRIVS, 0, 0, 0, 0) == 1;
        r[P_DUMP] = prctl(PR_GET_DUMPABLE, 0, 0, 0, 0) == 0;
        struct rlimit rl;
        r[P_CORE] = !getrlimit(RLIMIT_CORE, &rl) && rl.rlim_cur == 0;
        r[P_CPU] = !getrlimit(RLIMIT_CPU, &rl) && rl.rlim_cur <= 6;
#if defined(__SANITIZE_ADDRESS__)
        r[P_AS] = 1;
#else
        r[P_AS] = !getrlimit(RLIMIT_AS, &rl) && rl.rlim_cur <= (512ul << 20);
#endif
        if (write(p[1], r, sizeof r) != (ssize_t)sizeof r) _exit(3);
        _exit(0);
    }
    close(p[1]);
    unsigned char r[P_N];
    ssize_t n = read(p[0], r, sizeof r);
    close(p[0]);
    int st = 0;
    waitpid(pid, &st, 0);
    CHECK(n == (ssize_t)sizeof r && WIFEXITED(st) && WEXITSTATUS(st) == 0, "the probe ran to the end");
    if (n != (ssize_t)sizeof r || !WIFEXITED(st) || WEXITSTATUS(st)) printf("  probe: read %zd, status 0x%x\n", n, st);
    if (n != (ssize_t)sizeof r) return;
    for (int i = 0; i < P_N; i++) CHECK(r[i] == 1, PNAME[i]);
    CHECK(access("/tmp/lordmodel-probe", F_OK) != 0, "no file was created");
}

/* ---- 2. the real helper ---- */
static uint8_t glb[1 << 20];

static int close_enough(const GltfModel *a, const GltfModel *b) {
    if (a->nnodes != b->nnodes || a->nprims != b->nprims || a->nmats != b->nmats || a->nimages != b->nimages || a->has_skin != b->has_skin ||
        a->nanims != b->nanims || a->nverts_total != b->nverts_total || a->ntris_total != b->ntris_total) return 0;
    for (int k = 0; k < 3; k++) if (fabsf(a->bmin[k] - b->bmin[k]) > 1e-5f || fabsf(a->bmax[k] - b->bmax[k]) > 1e-5f) return 0;
    for (int i = 0; i < a->nprims; i++) {
        const GltfPrim *x = &a->prims[i], *y = &b->prims[i];
        if (x->nverts != y->nverts || x->nidx != y->nidx || memcmp(x->idx, y->idx, (size_t)x->nidx * 2) ||
            memcmp(x->pos, y->pos, (size_t)x->nverts * 3 * sizeof(float))) return 0;
    }
    for (int i = 0; i < a->nanims; i++) if (strcmp(a->anims[i].name, b->anims[i].name) || a->anims[i].nch != b->anims[i].nch) return 0;
    return 1;
}

static void test_helper(const char *tmp) {
    static Seed s;
    for (int w = 0; w < NSEEDS; w++) {
        seed_make(&s, w);
        size_t n = seed_glb(&s, glb, sizeof glb);
        GltfModel a, b;
        char err[200];
        CHECK(gltf_parse_glb(glb, n, &a, err, sizeof err) == 0 && modelblob_fit_images(&a) == 0, "in-process parse");
        int rc = lordmodel_parse(glb, n, &b, err, sizeof err);
        if (rc) printf("  seed %d through lord-model: %s\n", w, err);
        CHECK(rc == 0 && close_enough(&a, &b), "lord-model's model is the in-process one");
        gltf_free(&a); gltf_free(&b);
    }
    /* from a read-only file */
    char path[512];
    snprintf(path, sizeof path, "%s/fish.glb", tmp);
    seed_make(&s, 2);
    size_t n = seed_glb(&s, glb, sizeof glb);
    FILE *f = fopen(path, "wb");
    fwrite(glb, 1, n, f);
    fclose(f);
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    GltfModel m;
    char err[200];
    CHECK(lordmodel_parse_fd(fd, &m, err, sizeof err) == 0 && m.has_skin && m.nanims == 2, "a model from a read-only file");
    gltf_free(&m);
    close(fd);
    fd = open(path, O_RDWR | O_CLOEXEC);
    CHECK(lordmodel_parse_fd(fd, &m, err, sizeof err) == -1 && strstr(err, "read-only"), "a writable fd is refused");
    gltf_free(&m);
    close(fd);
    CHECK(lordmodel_parse((const uint8_t *)"glTF", 4, &m, err, sizeof err) == -1, "four bytes are refused before starting");
    gltf_free(&m);
    /* garbage */
    uint8_t junk[4096];
    for (size_t i = 0; i < sizeof junk; i++) junk[i] = (uint8_t)(i * 131 + 7);
    CHECK(lordmodel_parse(junk, sizeof junk, &m, err, sizeof err) == -1 && !strncmp(err, "lord-model: glb", 15), "garbage: lord-model says why");
    gltf_free(&m);
    /* a GLB whose JSON lies about a buffer: the reader's refusal travels back */
    seed_make(&s, 1);
    char *p = strstr(s.json, "\"byteLength\":");
    if (p) memcpy(p, "\"byteLengtx\":", 13);
    n = seed_glb(&s, glb, sizeof glb);
    CHECK(lordmodel_parse(glb, n, &m, err, sizeof err) == -1 && !strncmp(err, "lord-model: ", 12), "a broken model: refused with a reason");
    gltf_free(&m);
}

/* ---- 3. stand-ins for a helper gone bad ---- */
static void standin(const char *tmp, const char *name, const char *body, char *out, size_t n) {
    snprintf(out, n, "%s/%s", tmp, name);
    FILE *f = fopen(out, "w");
    fprintf(f, "#!/bin/sh\n%s\n", body);
    fclose(f);
    chmod(out, 0755);
}

static void test_standins(const char *tmp) {
    char bin[600], err[200];
    GltfModel m;
    static Seed s;
    seed_make(&s, 0);
    size_t n = seed_glb(&s, glb, sizeof glb);

    standin(tmp, "hang", "exec /bin/sleep 30", bin, sizeof bin);
    lordmodel_set_bin(bin);
    lordmodel_set_timeout(400);
    double t0 = mono_ms();
    int rc = lordmodel_parse(glb, n, &m, err, sizeof err);
    double el = mono_ms() - t0;
    CHECK(rc == -1 && strstr(err, "killed after") && el < 2500, "a hanging helper is killed at the timeout");
    if (!(rc == -1 && el < 2500)) printf("  hang: rc %d '%s' %.0f ms\n", rc, err, el);
    gltf_free(&m);

    standin(tmp, "flood", "exec /usr/bin/head -c 40000000 /dev/zero", bin, sizeof bin);
    lordmodel_set_bin(bin);
    lordmodel_set_timeout(8000);
    rc = lordmodel_parse(glb, n, &m, err, sizeof err);
    CHECK(rc == -1 && strstr(err, "larger than"), "a flooding helper is cut and killed");
    if (rc != -1 || !strstr(err, "larger than")) printf("  flood: '%s'\n", err);
    gltf_free(&m);

    standin(tmp, "crash", "printf LMB1; kill -SEGV $$", bin, sizeof bin);
    lordmodel_set_bin(bin);
    rc = lordmodel_parse(glb, n, &m, err, sizeof err);
    CHECK(rc == -1 && strstr(err, "signal"), "a crashing helper is an error");
    gltf_free(&m);

    standin(tmp, "exit3", "exit 3", bin, sizeof bin);
    lordmodel_set_bin(bin);
    rc = lordmodel_parse(glb, n, &m, err, sizeof err);
    CHECK(rc == -1 && strstr(err, "exited 3"), "a helper exiting 3 is an error");
    gltf_free(&m);

    standin(tmp, "liar", "printf 'LMB1\\001\\000\\000\\000\\377\\377\\377\\177'", bin, sizeof bin);
    lordmodel_set_bin(bin);
    rc = lordmodel_parse(glb, n, &m, err, sizeof err);
    CHECK(rc == -1 && strstr(err, "blob"), "a lying answer is refused by the decoder");
    if (rc != -1) printf("  liar: accepted\n");
    gltf_free(&m);

    standin(tmp, "gw", "exit 0", bin, sizeof bin);
    chmod(bin, 0775);
    lordmodel_set_bin(bin);
    rc = lordmodel_parse(glb, n, &m, err, sizeof err);
    CHECK(rc == -1 && strstr(err, "no helper"), "a helper writable by its group is never started");
    gltf_free(&m);

    /* at most LORDMODEL_JOBS_MAX at once */
    standin(tmp, "hang2", "exec /bin/sleep 30", bin, sizeof bin);
    lordmodel_set_bin(bin);
    LordModelJob jobs[LORDMODEL_JOBS_MAX + 1];
    int started = 0;
    for (int i = 0; i <= LORDMODEL_JOBS_MAX; i++) if (!lordmodel_start_mem(&jobs[i], glb, n, err, sizeof err)) started++;
    CHECK(started == LORDMODEL_JOBS_MAX && strstr(err, "already running"), "the jobs cap");
    for (int i = 0; i < LORDMODEL_JOBS_MAX; i++) lordmodel_cancel(&jobs[i]);
    CHECK(lordmodel_start_mem(&jobs[0], glb, n, err, sizeof err) == 0, "cancelled jobs free their places");
    lordmodel_cancel(&jobs[0]);
    lordmodel_cancel(&jobs[0]);
    LordModelJob z;
    memset(&z, 0, sizeof z);
    lordmodel_cancel(&z);
    CHECK(fcntl(0, F_GETFD) >= 0 || errno != EBADF, "cancelling a zeroed job leaves fd 0 alone");

    lordmodel_set_bin(NULL);
    lordmodel_set_timeout(0);
    CHECK(waitpid(-1, NULL, WNOHANG) == -1 && errno == ECHILD, "every helper was reaped");
}

int main(int argc, char **argv) {
    signal(SIGPIPE, SIG_IGN);
    test_sandbox();
    char tmp[] = "/tmp/lordmodel-test.XXXXXX";
    if (!mkdtemp(tmp)) { printf("mkdtemp\n"); return 2; }
    if (argc > 1) {
        char real[4096];
        if (!realpath(argv[1], real)) { printf("no %s\n", argv[1]); return 2; }
        lordmodel_set_bin(real);
        test_helper(tmp);
        test_standins(tmp);
    } else printf("helper: skipped: needs build/lord-model as the argument\n");
    char cmd[600];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", tmp);
    if (system(cmd)) {}
    printf("lordmodel-test: %d passed, %d failed\n", pass, fail);
    return fail ? 1 : 0;
}
