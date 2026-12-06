/* lordmodel.c — lord-model: parses a community theme's 3D model in the helpers' sandbox (docs/CUBE.md "Community
 * models"; approved by the maintainer on 2026-12-06, AGENTS.md "lord-model").
 *
 * Since 2026-12-06 community themes may support the desktop cube and ship their own models (fish, decor) as .glb.
 * lord-server never parses those: it starts this helper (cube/modelhost.c) from the fixed path next to it, with no
 * arguments and an empty environment, and gives it:
 *   fd 3  the .glb, read-only (an fd of the theme's file or a sealed memfd), at most GLTF_FILE_MAX bytes read
 *   fd 1  a pipe where the one answer goes: a model blob (modelblob.h) or an "LMBX" error answer; fd 2 is /dev/null
 * Before it reads a byte it applies the helpers' sandbox (sandbox_apply_helper: no network, no files, no exec, no new
 * processes, a syscall allowlist, 192 MB in its own cgroup), then its own second filter that refuses with EPERM every
 * call that opens a file or a socket or starts a process or a program (in case Landlock is missing on the kernel),
 * plus rlimits (no core, 6 s of CPU, 512 MB of address space) and a 6 s alarm. lord-server kills it at
 * LORDMODEL_TIMEOUT_MS anyway. The parsing is LordOS's own glTF reader (cube/gltf.c, strict and fuzz-tested); images
 * larger than 512 px a side are scaled down here. lord-server re-validates every byte of the answer
 * (modelblob_decode) and trusts nothing in it.
 *
 * mk/lordmodel.mk builds this file with -DLORD_MODEL_HELPER; without it (the cube wildcard of mk/cube.mk) it is
 * empty, so lord-server never links a second main(). tests/lordmodel_test.c builds it with -DLORD_MODEL_NO_MAIN too
 * and probes lordmodel_lockdown() itself. */
#ifdef LORD_MODEL_HELPER
#include "gltf.h"
#include "modelblob.h"
#include "../sec/sandbox.h"

#include <errno.h>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>

#if defined(__x86_64__)
#define LM_ARCH AUDIT_ARCH_X86_64
#elif defined(__aarch64__)
#define LM_ARCH AUDIT_ARCH_AARCH64
#else
#error "lord-model: unknown architecture for its seccomp filter"
#endif

/* The second filter: EPERM for everything that would reach a file, a socket, another process or a program. Stacked on
 * sandbox_apply_helper's allowlist (the kernel applies the stricter answer of the two). */
static int deny_filter(void) {
    static const int deny[] = {
#ifdef SYS_open
        SYS_open, SYS_creat, SYS_fork, SYS_vfork,
#endif
        SYS_openat, SYS_openat2, SYS_open_by_handle_at, SYS_name_to_handle_at, SYS_socket, SYS_socketpair, SYS_connect,
        SYS_bind, SYS_listen, SYS_accept, SYS_accept4, SYS_clone, SYS_clone3, SYS_execve, SYS_execveat, SYS_ptrace,
        SYS_process_vm_readv, SYS_process_vm_writev, SYS_pidfd_open, SYS_pidfd_getfd, SYS_memfd_create, SYS_io_uring_setup,
        SYS_mount, SYS_unshare, SYS_setns,
    };
    enum { N = sizeof deny / sizeof deny[0] };
    struct sock_filter f[4 + 2 * N + 1];
    int k = 0;
    f[k++] = (struct sock_filter)BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, arch));
    f[k++] = (struct sock_filter)BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, LM_ARCH, 1, 0);
    f[k++] = (struct sock_filter)BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS);
    f[k++] = (struct sock_filter)BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr));
    for (int i = 0; i < N; i++) {
        f[k++] = (struct sock_filter)BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (unsigned)deny[i], 0, 1);
        f[k++] = (struct sock_filter)BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | (EPERM & SECCOMP_RET_DATA));
    }
    f[k++] = (struct sock_filter)BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW);
    struct sock_fprog prog = { .len = (unsigned short)k, .filter = f };
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0)) return -1;
    return (int)syscall(SYS_seccomp, SECCOMP_SET_MODE_FILTER, SECCOMP_FILTER_FLAG_TSYNC, &prog);
}

/* Everything before the first byte of the model is read. Exits (fails closed) when the filters can't be applied. */
void lordmodel_lockdown(void);
void lordmodel_lockdown(void) {
    prctl(PR_SET_PDEATHSIG, SIGKILL);
    prctl(PR_SET_DUMPABLE, 0);
    struct rlimit nocore = { 0, 0 }, cpu = { 6, 6 }, as = { 512ul << 20, 512ul << 20 }, fsz = { 0, 0 };
    setrlimit(RLIMIT_CORE, &nocore);
    setrlimit(RLIMIT_CPU, &cpu);
    /* fd 1 is a pipe: no file grows. fd 2 is whatever lord-server's stderr is, a regular file when the session logs to
     * one (/var/log/lordos): with a 0 limit the first log line there raised SIGXFSZ and killed the helper (seen in
     * lordmodel-test whenever its output went to a file). Ignored, such a write fails with EFBIG instead. */
    signal(SIGXFSZ, SIG_IGN);
    setrlimit(RLIMIT_FSIZE, &fsz);
#if !defined(__SANITIZE_ADDRESS__)
    setrlimit(RLIMIT_AS, &as);          /* (ASan's shadow memory needs far more address space: tests only) */
#else
    (void)as;
#endif
    alarm(6);
    SandboxHelperCfg cfg = {
        .name = "lordos-model",
        .ro_paths = NULL,
        /* seccomp(2) itself, only so deny_filter can stack its own stricter filter right after (a filter can only take
         * calls away, never give one back) */
        .extra_syscalls = (int[]){ SYS_seccomp, -1 },
        .allow_ioctl_classes = 0,
        .mem_max_mb = 192,
        .ro_dir_fds = NULL,
        .rw_dir_fds = NULL,
    };
    sandbox_apply_helper(&cfg);         /* _exit(70) when seccomp can't be applied */
    if (deny_filter()) _exit(71);
}

static uint8_t *slurp(int fd, size_t max, size_t *len) {
    uint8_t *b = malloc(max + 1);
    size_t n = 0;
    if (!b) return NULL;
    for (;;) {
        if (n > max) { free(b); return NULL; }
        ssize_t r = read(fd, b + n, max + 1 - n);
        if (r < 0 && errno == EINTR) continue;
        if (r < 0) { free(b); return NULL; }
        if (r == 0) break;
        n += (size_t)r;
    }
    *len = n;
    return b;
}

static int put(const uint8_t *b, size_t n) {
    for (size_t o = 0; o < n;) {
        ssize_t w = write(1, b + o, n - o);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) return 4;
        o += (size_t)w;
    }
    return 0;
}

static int refuse(const char *why) {
    uint8_t b[8 + MODELBLOB_WHY_MAX + 4];
    size_t n = modelblob_error(why, b, sizeof b);
    return n ? put(b, n) : 4;
}

/* the whole job after lockdown: fd 3 → fd 1 */
int lordmodel_run(void);
int lordmodel_run(void) {
    size_t len = 0;
    uint8_t *glb = slurp(3, GLTF_FILE_MAX, &len);
    if (!glb) return refuse("glb: unreadable or larger than 8 MB");
    GltfModel m;
    char err[160];
    int rc = gltf_parse_glb(glb, len, &m, err, sizeof err);
    free(glb);
    if (rc) { gltf_free(&m); return refuse(err); }
    if (modelblob_fit_images(&m)) { gltf_free(&m); return refuse("out of memory"); }
    uint8_t *blob = NULL;
    size_t bl = 0;
    rc = modelblob_encode(&m, &blob, &bl, err, sizeof err);
    gltf_free(&m);
    if (rc) return refuse(err);
    rc = put(blob, bl);
    free(blob);
    return rc;
}

#ifndef LORD_MODEL_NO_MAIN
int main(int argc, char **argv) {
    (void)argv;
    if (argc != 1) return 2;
    lordmodel_lockdown();
    return lordmodel_run();
}
#endif

#else
/* lord-server build of the cube folder: nothing here (the helper is mk/lordmodel.mk's build/lord-model) */
typedef int lordmodel_helper_only;
#endif
