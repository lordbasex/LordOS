/* mailimport.c — lord-mailimport (docs/MAIL.md "Import and export"; approved by the maintainer on 2026-11-30, Mail
 * roadmap stage 7): reads one mailbox file the person chose to import (mbox, .eml, Outlook .pst) and writes its messages
 * as frames (mailimpp.h) for lord-maild to append to an account. One run per chunk, started by lord-server
 * (mailimpc.c) from the fixed path next to it, no arguments, an empty environment, and only descriptors:
 *   fd 0  the request line "<mbox|eml|pst> <cursor> <max bytes>\n"
 *   fd 1  one answer line (mi_answer_line)
 *   fd 2  /dev/null
 *   fd 3  the file, read-only (mapped)
 *   fd 4  an empty memfd for the frames
 * It applies sandbox_apply_helper (no network, no files, no exec, no clone, no sockets) before reading anything. */
#include "mailimpp.h"
#include "../sec/sandbox.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct { uint64_t written, max; } Sink;

static int write_all(int fd, const void *p, size_t n) {
    const char *s = p;
    while (n) {
        ssize_t w = write(fd, s, n);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) return -1;
        s += w;
        n -= (size_t)w;
    }
    return 0;
}

static int emit(void *ctx, const char *folder, const uint8_t *msg, size_t len) {
    Sink *k = ctx;
    char head[64 + 2 * MI_FOLDER_MAX];
    int hl = mi_frame_head(len, folder, head, sizeof head);
    if (hl < 0) return 0;
    uint64_t need = (uint64_t)hl + len + 1;
    if (k->written && k->written + need > k->max) return 1;
    if (write_all(4, head, (size_t)hl) || write_all(4, msg, len) || write_all(4, "\n", 1)) return -1;
    k->written += need;
    return 0;
}

int main(int argc, char **argv) {
    (void)argv;
    prctl(PR_SET_PDEATHSIG, SIGKILL);
    prctl(PR_SET_DUMPABLE, 0);
    struct rlimit nocore = { 0, 0 };
    setrlimit(RLIMIT_CORE, &nocore);
    signal(SIGPIPE, SIG_IGN);
    alarm(120);
    if (argc != 1) return 2;
    SandboxHelperCfg cfg = {
        .name = "lordos-mailimport",
        .ro_paths = NULL,
        .extra_syscalls = (int[]){ -1 },
        .allow_ioctl_classes = 0,
        .mem_max_mb = 512,
        .ro_dir_fds = NULL,
        .rw_dir_fds = NULL,
    };
    sandbox_apply_helper(&cfg);

    char req[MI_LINE_MAX + 2];
    size_t rn = 0;
    while (rn < sizeof req - 1) {
        ssize_t r = read(0, req + rn, 1);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) break;
        rn += (size_t)r;
        if (req[rn - 1] == '\n') break;
    }
    MiResult res;
    memset(&res, 0, sizeof res);
    int fmt;
    uint64_t cursor, max;
    char ans[MI_LINE_MAX + 2];
    if (mi_request_parse(req, rn, &fmt, &cursor, &max)) {
        snprintf(res.error, sizeof res.error, "request");
        mi_answer_line(&res, ans, sizeof ans);
        return write_all(1, ans, strlen(ans)) ? 1 : 0;
    }
    struct stat st;
    const uint8_t *f = NULL;
    size_t n = 0;
    if (fstat(3, &st) || !S_ISREG(st.st_mode) || st.st_size < 0) snprintf(res.error, sizeof res.error, "file");
    else if (st.st_size > 0) {
        n = (size_t)st.st_size;
        void *m = mmap(NULL, n, PROT_READ, MAP_PRIVATE, 3, 0);
        if (m == MAP_FAILED) snprintf(res.error, sizeof res.error, "file");
        else f = m;
    }
    if (!res.error[0]) {
        static const uint8_t empty[1];
        Sink k = { 0, max };
        const uint8_t *buf = f ? f : empty;
        if (fmt == MI_MBOX) mi_mbox(buf, n, cursor, emit, &k, &res);
        else if (fmt == MI_EML) mi_eml(buf, n, cursor, emit, &k, &res);
        else mi_pst(buf, n, cursor, emit, &k, &res);
    }
    mi_answer_line(&res, ans, sizeof ans);
    return write_all(1, ans, strlen(ans)) ? 1 : 0;
}
