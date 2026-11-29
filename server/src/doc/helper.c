/* helper.c — lord-doc: lord-server's document helper (see proto.h and docs/DOCUMENTS.md).
 *
 * lord-server (doc.c) launches it from a fixed path (next to its own binary), with no arguments and
 * with the channel on fd 3. It runs as the user, and before reading a single byte of a document:
 *   - it dies if lord-server dies (PR_SET_PDEATHSIG) and leaves no core;
 *   - memory limit (RLIMIT_AS) and its own cgroup (lordos-doc.scope) if possible;
 *   - it receives the fds it will use (DQ_INIT_FD) and locks itself down (DQ_INIT_GO) with the common module
 *     sandbox_apply_helper (server/src/sec/sandbox.c):
 *       Landlock: read-only access to /usr and the fonts; write access only below the destination
 *       folder of an extraction (rw_dir_fds); no TCP connections;
 *       seccomp: allowlist without socket, connect, bind, execve, ptrace, fork (threads only) or mount;
 *       no capabilities and with no_new_privs.
 * If any of that is missing in the kernel, it goes on with what there is and says so in the log.
 */
#include "helper.h"
#include "../sec/cgroup.h"
#include "../sec/sandbox.h"

#include <errno.h>
#include <locale.h>
#include <fcntl.h>
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <sys/syscall.h>
#include <sched.h>
#include <unistd.h>


#define SOCK 3

Slot hslots[DOC_INIT_FDS];
int hnslots;
static const char *mode = "";
#ifdef LORD_HELPER_TTS
static int tts_gpu;                     /* {"gpu":true} in DQ_INIT_GO: the render node in the sandbox */
#endif

int hsock(void) { return SOCK; }

int slot_fd(const JVal *args, const char *key) {
    double d = json_num(args, key, -1);
    if (d < 0 || d >= hnslots || d != (double)(int)d) return -1;
    return hslots[(int)d].fd;
}

/* ---- replies ---- */

void reply_json(uint32_t kind, uint32_t id, JBuf *b) {
    if (b->oom) { jb_free(b); reply_err(id, "too-big", ""); return; }
    doc_send(SOCK, kind, id, b->p ? b->p : "{}", b->p ? b->n : 2, NULL, 0);
    jb_free(b);
}

void reply_err(uint32_t id, const char *code, const char *detail) {
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"error\":");
    jb_str(&b, code);
    jb_raw(&b, ",\"detail\":");
    jb_str(&b, detail ? detail : "");
    jb_raw(&b, "}");
    doc_send(SOCK, DR_ERR, id, b.p, b.n, NULL, 0);
    jb_free(&b);
}

void reply_done_empty(uint32_t id) { doc_send(SOCK, DR_DONE, id, "{}", 2, NULL, 0); }

void reply_image_fd(uint32_t id, int fd, int w, int h, const char *extra) {
    if (fd < 0 || doc_seal(fd)) { if (fd >= 0) close(fd); reply_err(id, "memory", ""); return; }
    JBuf b;
    jb_init(&b);
    jb_printf(&b, "{\"w\":%d,\"h\":%d%s}", w, h, extra ? extra : "");
    doc_send(SOCK, DR_IMG, id, b.p, b.n, &fd, 1);
    jb_free(&b);
    close(fd);
}

void reply_image(uint32_t id, const uint32_t *px, int w, int h, const char *extra) {
    int fd = doc_memfd_new("lord-doc-img", (size_t)w * h * 4);
    if (fd < 0) { reply_err(id, "memory", ""); return; }
    size_t len = (size_t)w * h * 4, off = 0;
    const char *p = (const char *)px;
    while (off < len) {
        ssize_t k = pwrite(fd, p + off, len - off, (off_t)off);
        if (k <= 0) { if (k < 0 && errno == EINTR) continue; close(fd); reply_err(id, "memory", ""); return; }
        off += (size_t)k;
    }
    reply_image_fd(id, fd, w, h, extra);
}

void reply_blob(uint32_t id, int fd, size_t size) {
    JBuf b;
    jb_init(&b);
    jb_printf(&b, "{\"size\":%zu}", size);
    doc_send(SOCK, DR_BLOB, id, b.p, b.n, &fd, 1);
    jb_free(&b);
    close(fd);
}

/* Inverted luminance with the same hue: each channel is shifted by (255 - 2Y). White becomes
 * black, black becomes white and a red stays red (lighter or darker). */
void invert_lightness(uint32_t *px, size_t n) {
    for (size_t i = 0; i < n; i++) {
        uint32_t p = px[i];
        int a = (int)(p >> 24), r = (int)(p >> 16 & 255), g = (int)(p >> 8 & 255), b = (int)(p & 255);
        if (!a) continue;
        int y = (r * 77 + g * 150 + b * 29) >> 8;
        int d = a - 2 * y;                         /* premultiplied: the maximum is a */
        r += d; g += d; b += d;
        r = r < 0 ? 0 : r > a ? a : r;
        g = g < 0 ? 0 : g > a ? a : g;
        b = b < 0 ? 0 : b > a ? a : b;
        px[i] = (uint32_t)a << 24 | (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)b;
    }
}

/* Lockdown with the common isolation module (server/src/sec/sandbox.c): no network, no files
 * except the received fds and the read-only folders below, syscall allowlist per
 * architecture, no capabilities and with a memory cap. */
static void lockdown(void) {
    static const char *ro[20];
    int n = 0;
    ro[n++] = "/usr";                      /* libraries, poppler-data, fonts, locales; lord-ocr: the tessdata */
#ifdef LORD_HELPER_UPSCALE
    /* lord-upscale on the GPU (AGENTS.md "lord-upscale"): as lord-tts and lord-llm, the Vulkan loader and Mesa find the
     * card in /sys and open its render node themselves (a Vulkan driver can't be handed an fd); only render nodes of
     * DRM's major 226, never card*, and /dev/dri's names without opening anything else in it */
    static char renders[8][32];
    static const char *devs[9];
    int nd = 0;
    if (upscale_gpu_allowed) {
        ro[n++] = "/sys/dev/char";
        ro[n++] = "/sys/devices";
        ro[n++] = "/sys/bus/pci";
        ro[n++] = "/sys/class/drm";
        ro[n++] = "/etc/vulkan";
        for (int i = 128; i < 192 && nd < 8; i++) {
            struct stat ds;
            snprintf(renders[nd], sizeof renders[nd], "/dev/dri/renderD%d", i);
            if (!stat(renders[nd], &ds) && S_ISCHR(ds.st_mode) && major(ds.st_rdev) == 226) { devs[nd] = renders[nd]; nd++; }
        }
    }
    devs[nd] = NULL;
#endif
#ifdef LORD_HELPER_TTS
    /* lord-tts on the GPU: the Vulkan loader and Mesa find the card in /sys and open its render node themselves */
    static char renders[4][32];
    static const char *devs[5];
    int nd = 0;
    if (tts_gpu) {
        ro[n++] = "/sys/dev/char";
        ro[n++] = "/sys/devices";
        ro[n++] = "/sys/bus/pci";
        ro[n++] = "/sys/class/drm";
        ro[n++] = "/etc/vulkan";
        for (int i = 128; i < 136 && nd < 4; i++) {
            snprintf(renders[nd], sizeof renders[nd], "/dev/dri/renderD%d", i);
            if (!access(renders[nd], F_OK)) { devs[nd] = renders[nd]; nd++; }
        }
    }
    devs[nd] = NULL;
    /* the ggml backends audio.cpp loads after this: next to libaudiocpp, <this binary's folder>/../lib/tts when
     * installed (inside /usr anyway), <this binary's folder>/lib/tts in a build tree */
    static char libdir[2][PATH_MAX];
    char self[PATH_MAX];
    ssize_t sl = readlink("/proc/self/exe", self, sizeof self - 1);
    if (sl > 0) {
        self[sl] = 0;
        char *slash = strrchr(self, '/');
        if (slash) {
            *slash = 0;
            static const char *const rel[] = { "/../lib/tts", "/lib/tts" };
            for (int i = 0; i < 2; i++) {
                char tmp[PATH_MAX + 16];
                snprintf(tmp, sizeof tmp, "%s%s", self, rel[i]);
                if (realpath(tmp, libdir[i])) ro[n++] = libdir[i];
            }
        }
    }
#endif
#if !defined(LORD_HELPER_OCR) && !defined(LORD_HELPER_TTS) && !defined(LORD_HELPER_UPSCALE)
    static char extra[3][1024];
    ro[n++] = "/etc/fonts";
    ro[n++] = "/var/cache/fontconfig";
    const char *home = getenv("HOME");
    if (home && home[0] == '/') {
        static const char *const rel[] = { ".local/share/fonts", ".fonts", ".cache/fontconfig" };
        for (int i = 0; i < 3; i++) { snprintf(extra[i], sizeof extra[i], "%s/%s", home, rel[i]); ro[n++] = extra[i]; }
    }
    const char *assets = getenv("LORD_DOC_FONTS");
    if (assets && assets[0] == '/') ro[n++] = assets;
#endif
    ro[n] = NULL;
    static const int sys[] = {
        SYS_mkdirat, SYS_symlinkat, SYS_linkat, SYS_unlinkat, SYS_fchmod, SYS_utimensat, SYS_fstatfs, SYS_eventfd2,
        SYS_pipe2, SYS_getcwd, SYS_umask, SYS_fadvise64, SYS_memfd_create, SYS_ftruncate, SYS_readlinkat,
#ifdef LORD_HELPER_UPSCALE
        /* ncnn's thread pool and Mesa's Vulkan driver */
        SYS_sched_getaffinity,
#endif
#ifdef LORD_HELPER_TTS
        /* audio.cpp unpacks a model's files with std::filesystem (in its own cache folder, the only one it can write) */
        SYS_renameat, SYS_renameat2, SYS_sched_getaffinity,
#ifdef SYS_mkdir
        /* the old calls exist on x86-64 only; aarch64 has just the *at ones, allowed above */
        SYS_mkdir, SYS_rename, SYS_unlink, SYS_rmdir, SYS_readlink,
#endif
#endif
        -1 };
    static int rofd[DOC_INIT_FDS + 1], rwfd[DOC_INIT_FDS + 1];
    int nro = 0, nrw = 0;
    for (int i = 0; i < hnslots; i++) {
        struct stat st;
        if (fstat(hslots[i].fd, &st) || !S_ISDIR(st.st_mode)) continue;
        if (!strcmp(hslots[i].role, "rw")) rwfd[nrw++] = hslots[i].fd;
        else if (!strcmp(hslots[i].role, "ro")) rofd[nro++] = hslots[i].fd;
    }
    rofd[nro] = rwfd[nrw] = -1;
#ifdef LORD_HELPER_OCR
    SandboxHelperCfg cfg = { .name = "lordos-ocr", .ro_paths = ro, .extra_syscalls = sys, .mem_max_mb = 1024,
#elif defined(LORD_HELPER_UPSCALE)
    /* the 4× picture (at most 133 MB), ncnn's blobs of a tile and, on the GPU, the driver's own memory */
    SandboxHelperCfg cfg = { .name = "lordos-upscale", .ro_paths = ro, .extra_syscalls = sys, .mem_max_mb = 3072,
                             .allow_ioctl_classes = upscale_gpu_allowed ? SANDBOX_IOCTL_DRM : 0, .dev_files = devs,
                             .list_dirs = upscale_gpu_allowed ? (const char *const[]){ "/dev/dri", NULL } : NULL,
#elif defined(LORD_HELPER_TTS)
    SandboxHelperCfg cfg = { .name = "lordos-tts", .ro_paths = ro, .extra_syscalls = sys, .mem_max_mb = 4096,
                             .allow_ioctl_classes = tts_gpu ? SANDBOX_IOCTL_DRM : 0, .dev_files = devs,
                             .list_dirs = tts_gpu ? (const char *const[]){ "/dev/dri", NULL } : NULL,
#else
    SandboxHelperCfg cfg = { .name = "lordos-doc", .ro_paths = ro, .extra_syscalls = sys, .mem_max_mb = 1024,
#endif
                             .ro_dir_fds = rofd, .rw_dir_fds = rwfd };
    int mask = sandbox_apply_helper(&cfg);
    if (getenv("LORD_DOC_DEBUG")) fprintf(stderr, "lord-doc[%d]: modo=%s caja=%#x fds=%d\n", getpid(), mode, (unsigned)mask, hnslots);
}

/* ---- startup and loop ---- */

/* What the lockdown has to prevent. Each attempt returns the errno (0 = it worked: failure). */
static void selftest(uint32_t id) {
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{");
    char p[1024];
    const char *home = getenv("HOME");
    snprintf(p, sizeof p, "%s/.ssh", home ? home : "/root");
    int fd = open(p, O_RDONLY | O_DIRECTORY);
    jb_printf(&b, "\"ssh\":%d", fd >= 0 ? 0 : errno);
    if (fd >= 0) close(fd);
    snprintf(p, sizeof p, "%s/.bashrc", home ? home : "/root");
    fd = open(p, O_RDONLY);
    jb_printf(&b, ",\"home_file\":%d", fd >= 0 ? 0 : errno);
    if (fd >= 0) close(fd);
    fd = open("/etc/shadow", O_RDONLY);
    jb_printf(&b, ",\"shadow\":%d", fd >= 0 ? 0 : errno);
    if (fd >= 0) close(fd);
    fd = open("/tmp/lord-doc-selftest", O_WRONLY | O_CREAT, 0600);
    jb_printf(&b, ",\"write_tmp\":%d", fd >= 0 ? 0 : errno);
    if (fd >= 0) { close(fd); unlink("/tmp/lord-doc-selftest"); }
    int s4 = socket(AF_INET, SOCK_STREAM, 0);
    jb_printf(&b, ",\"inet\":%d", s4 >= 0 ? 0 : errno);
    if (s4 >= 0) close(s4);
    int su = socket(AF_UNIX, SOCK_STREAM, 0);
    int cu = -1;
    if (su >= 0) {
        struct sockaddr_un a = { .sun_family = AF_UNIX };
        snprintf(a.sun_path, sizeof a.sun_path, "/run/cups/cups.sock");
        cu = connect(su, (struct sockaddr *)&a, sizeof a) ? errno : 0;
        close(su);
    }
    jb_printf(&b, ",\"unix_socket\":%d,\"unix_connect\":%d", su >= 0 ? 0 : errno, su >= 0 ? cu : -1);
    pid_t pid = (pid_t)syscall(SYS_clone, SIGCHLD, 0, 0, 0, 0);
    if (pid == 0) _exit(0);
    jb_printf(&b, ",\"fork\":%d", pid >= 0 ? 0 : errno);
    if (pid > 0) waitpid(pid, NULL, 0);
    fd = open("/usr/share/fonts", O_RDONLY | O_DIRECTORY);
    jb_printf(&b, ",\"fonts_ok\":%d", fd >= 0 ? 0 : errno);
    if (fd >= 0) close(fd);
#if defined(LORD_HELPER_TTS) || defined(LORD_HELPER_UPSCALE)
    /* on the GPU: the render node opens, the display's node (lord-server's) doesn't, nor writing the models */
    fd = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);
    jb_printf(&b, ",\"card0\":%d", fd >= 0 ? 0 : errno);
    if (fd >= 0) close(fd);
    fd = open("/dev/dri/renderD128", O_RDWR | O_CLOEXEC);
    jb_printf(&b, ",\"render_ok\":%d", fd >= 0 ? 0 : errno);
    if (fd >= 0) close(fd);
    for (int i = 0; i < hnslots; i++) if (!strcmp(hslots[i].role, "ro")) {
        int w = openat(hslots[i].fd, "lord-tts-selftest", O_WRONLY | O_CREAT | O_CLOEXEC, 0600);
        jb_printf(&b, ",\"write_models\":%d", w >= 0 ? 0 : errno);
        if (w >= 0) { close(w); unlinkat(hslots[i].fd, "lord-tts-selftest", 0); }
        break;
    }
#endif
#ifdef LORD_HELPER_UPSCALE
    /* lord-upscale: no exec, no /dev but the render nodes, no other GPU class (NVIDIA's nodes), no /proc of others */
    fd = open("/dev/nvidiactl", O_RDWR | O_CLOEXEC);
    jb_printf(&b, ",\"nvidiactl\":%d", fd >= 0 ? 0 : errno);
    if (fd >= 0) close(fd);
    fd = open("/dev/input/event0", O_RDONLY | O_CLOEXEC);
    jb_printf(&b, ",\"input\":%d", fd >= 0 ? 0 : errno);
    if (fd >= 0) close(fd);
    fd = open("/proc/1/environ", O_RDONLY | O_CLOEXEC);
    jb_printf(&b, ",\"proc1\":%d", fd >= 0 ? 0 : errno);
    if (fd >= 0) close(fd);
    {
        char *av[] = { "/bin/true", NULL }, *ev[] = { NULL };
        int r = (int)syscall(SYS_execve, "/bin/true", av, ev);
        jb_printf(&b, ",\"exec\":%d", r == 0 ? 0 : errno);
    }
    jb_printf(&b, ",\"gpu\":%d", upscale_gpu_allowed);
#endif
    jb_raw(&b, "}");
    reply_json(DR_DONE, id, &b);
}

static int handle(const DocMsg *m) {
    if (m->h.op == DQ_SELFTEST) { selftest(m->h.id); return 0; }
    JDoc doc = { 0 };
    const JVal *args = NULL;
    if (m->json && m->len) {
        char err[96];
        if (json_parse(m->json, m->len, &doc, err, sizeof err)) { reply_err(m->h.id, "bad-request", err); return 0; }
        args = doc.root;
    }
    static const JVal empty = { .type = J_OBJ };
    if (!args) args = &empty;
    int done = 0;
#ifdef LORD_HELPER_OCR
    /* lord-ocr: the same loop and lockdown with Tesseract only (h_ocr.c) */
    if (!strcmp(mode, "ocr")) done = ocr_handle(m, args);
#elif defined(LORD_HELPER_TTS)
    /* lord-tts: the same loop and lockdown with Pocket TTS only (h_tts.c) */
    if (!strcmp(mode, "tts")) done = tts_handle(m, args);
#elif defined(LORD_HELPER_UPSCALE)
    /* lord-upscale: the same loop and lockdown with ncnn and Real-ESRGAN only (h_upscale.c) */
    if (!strcmp(mode, "upscale")) done = upscale_handle(m, args);
#else
    if (!strcmp(mode, "pdf")) done = pdf_handle(m, args);
    else if (!strcmp(mode, "util")) done = font_handle(m, args);
    else if (!strcmp(mode, "arc")) done = arc_handle(m, args);
    else if (!strcmp(mode, "font")) done = font_handle(m, args);
    else if (!strcmp(mode, "make")) done = make_handle(m, args);
#endif
    if (!done) reply_err(m->h.id, "unknown-op", "");
    json_free(&doc);
    return 0;
}

int main(int argc, char **argv) {
    (void)argv;
    if (argc != 1) return 2;                         /* never receives arguments */
    prctl(PR_SET_PDEATHSIG, SIGKILL);
    if (getppid() == 1) return 1;
    prctl(PR_SET_DUMPABLE, 0);
    struct rlimit core = { 0, 0 };
    setrlimit(RLIMIT_CORE, &core);
#if defined(LORD_HELPER_TTS) || defined(LORD_HELPER_UPSCALE)
    /* address space, not memory: the model, ggml's thread pool and the Vulkan driver reserve far more than they use
     * (the memory itself is capped by the cgroup, mem_max_mb) */
    struct rlimit as = { (rlim_t)16384 << 20, (rlim_t)16384 << 20 };
#else
    struct rlimit as = { (rlim_t)1536 << 20, (rlim_t)1536 << 20 };
#endif
    setrlimit(RLIMIT_AS, &as);
    struct stat st;
    if (fstat(SOCK, &st) || !S_ISSOCK(st.st_mode)) { fprintf(stderr, "lord-doc: lo lanza lord-server\n"); return 2; }
    syscall(SYS_close_range, SOCK + 1, ~0U, 0);
    signal(SIGPIPE, SIG_IGN);
    /* archive names in UTF-8 (libarchive converts according to the locale) */
    if (!setlocale(LC_ALL, "C.UTF-8")) setlocale(LC_ALL, "");

    /* startup fds */
    for (int guard = 0; guard < DOC_INIT_FDS + 4; guard++) {
        DocMsg m;
        int r = doc_recv(SOCK, &m);
        if (r) return r > 0 ? 0 : 1;
        if (m.h.op == DQ_INIT_FD) {
            JDoc d = { 0 };
            const char *role = "file";
            if (m.json && !json_parse(m.json, m.len, &d, NULL, 0)) { const char *s = json_str(d.root, "role"); if (s) role = s; }
            for (int i = 0; i < m.nfds && hnslots < DOC_INIT_FDS; i++) {
                hslots[hnslots].fd = m.fds[i];
                snprintf(hslots[hnslots].role, sizeof hslots[hnslots].role, "%s", role);
                hnslots++;
                m.fds[i] = -1;
            }
            json_free(&d);
            doc_msg_free(&m);
            continue;
        }
        if (m.h.op == DQ_INIT_GO) {
            JDoc d = { 0 };
            static char mbuf[16];
            if (m.json && !json_parse(m.json, m.len, &d, NULL, 0)) {
                const char *s = json_str(d.root, "mode");
                if (s) snprintf(mbuf, sizeof mbuf, "%s", s);
#ifdef LORD_HELPER_TTS
                const JVal *g = json_get(d.root, "gpu");
                tts_gpu = g && g->type == J_BOOL && g->num != 0;
#endif
#ifdef LORD_HELPER_UPSCALE
                const JVal *g = json_get(d.root, "gpu");
                upscale_gpu_allowed = g && g->type == J_BOOL && g->num != 0;
#endif
            }
            mode = mbuf;
            json_free(&d);
            doc_msg_free(&m);
            break;
        }
        doc_msg_free(&m);
        return 1;
    }
#ifdef LORD_HELPER_UPSCALE
    /* a user's job, not the desktop: below it in the processor's queue */
    if (nice(10) < 0) { /* keeps its priority */ }
    upscale_prepare();
#endif
    lockdown();
    doc_send(SOCK, DR_DONE, 0, "{\"ready\":true}", 14, NULL, 0);
    for (int bad = 0; bad < 3;) {
        DocMsg m;
        int r = doc_recv(SOCK, &m);
#ifdef LORD_HELPER_UPSCALE
        if (r > 0) { upscale_exit(); return 0; }
#endif
        if (r > 0) return 0;
        if (r < 0) { bad++; continue; }
        bad = 0;
        handle(&m);
        doc_msg_free(&m);
    }
}
