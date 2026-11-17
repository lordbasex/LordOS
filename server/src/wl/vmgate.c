/* vmgate.c — the pure decisions behind sharing LordOS's clipboard with a VMware host (see vmgate.h).
 * Tests: tests/vmgate_test.c. */
#include "vmgate.h"

#include <string.h>
#include <sys/stat.h>

int vmg_dmi_vmware(const char *buf, size_t n) {
    static const char want[] = "VMware, Inc.";
    const size_t w = sizeof want - 1;
    if (!buf) return 0;
    if (n == w + 1 && buf[w] == '\n') n = w;
    return n == w && !memcmp(buf, want, w);
}

int vmg_root_binary(mode_t mode, uid_t uid) {
    return S_ISREG(mode) && uid == 0 && !(mode & 022) && (mode & 0111);
}

/* the next NUL-terminated argument at *p (inside buf[0..n)), or NULL if there is none or it doesn't end */
static const char *next_arg(const char *buf, size_t n, size_t *p) {
    if (*p >= n) return NULL;
    const char *a = buf + *p;
    const char *z = memchr(a, 0, n - *p);
    if (!z) return NULL;
    *p += (size_t)(z - a) + 1;
    return a;
}

static int fd_arg(const char *s) {
    size_t k = strlen(s);
    if (k < 1 || k > 7) return 0;
    for (size_t i = 0; i < k; i++) if (s[i] < '0' || s[i] > '9') return 0;
    return 1;
}

int vmg_cmdline_ok(const char *buf, size_t n) {
    size_t p = 0;
    const char *a;
    if (!buf || !n || buf[n - 1] != 0) return 0;
    if (!(a = next_arg(buf, n, &p)) || (strcmp(a, VMG_VMTOOLSD) && strcmp(a, "vmtoolsd"))) return 0;
    if (!(a = next_arg(buf, n, &p)) || strcmp(a, "-n")) return 0;
    if (!(a = next_arg(buf, n, &p)) || strcmp(a, "vmusr")) return 0;
    int block = 0, uinput = 0;
    while ((a = next_arg(buf, n, &p))) {
        int is_block = !strcmp(a, "--blockFd"), is_uinput = !strcmp(a, "--uinputFd");
        if ((!is_block && !is_uinput) || (is_block && (block || uinput)) || (is_uinput && uinput)) return 0;
        const char *v = next_arg(buf, n, &p);
        if (!v || !fd_arg(v)) return 0;
        if (is_block) block = 1; else uinput = 1;
    }
    return p == n;
}

/* a decimal number of at most 10 digits at s (spaces and tabs before it skipped); -1 if there is none */
static long num_at(const char **s, const char *end) {
    while (*s < end && (**s == ' ' || **s == '\t')) (*s)++;
    long v = 0;
    int digits = 0;
    while (*s < end && **s >= '0' && **s <= '9' && digits < 10) { v = v * 10 + (**s - '0'); (*s)++; digits++; }
    if (!digits || (*s < end && **s >= '0' && **s <= '9')) return -1;
    return v;
}

int vmg_parse_status(const char *buf, size_t n, VmgStatus *out) {
    int have_ppid = 0, have_uid = 0;
    if (!buf || !out) return -1;
    const char *end = buf + n;
    for (const char *line = buf; line < end;) {
        const char *nl = memchr(line, '\n', (size_t)(end - line));
        const char *le = nl ? nl : end;
        if ((size_t)(le - line) > 5 && !memcmp(line, "PPid:", 5)) {
            const char *s = line + 5;
            long v = num_at(&s, le);
            if (v < 0 || s != le || have_ppid) return -1;
            out->ppid = v;
            have_ppid = 1;
        } else if ((size_t)(le - line) > 4 && !memcmp(line, "Uid:", 4)) {
            const char *s = line + 4;
            for (int i = 0; i < 4; i++) {
                long v = num_at(&s, le);
                if (v < 0) return -1;
                out->uid[i] = v;
            }
            while (s < le && (*s == ' ' || *s == '\t')) s++;
            if (s != le || have_uid) return -1;
            have_uid = 1;
        }
        line = nl ? nl + 1 : end;
    }
    return have_ppid && have_uid ? 0 : -1;
}

int vmg_requestor_ok(const VmgFacts *f) {
    if (!f || !f->enabled || !f->guest || f->agent_pid <= 0 || !f->status_ok) return 0;
    if (f->st.ppid != f->agent_pid) return 0;
    for (int i = 0; i < 4; i++) if (f->st.uid[i] != f->my_uid) return 0;
    if (!f->cmdline_ok || !f->vmtoolsd_ok) return 0;
    if (f->exe != VMG_MATCH && f->exe != VMG_UNREADABLE) return 0;
    if (f->sandbox == VMG_SB_YES || (f->sandbox != VMG_SB_NO && f->sandbox != VMG_SB_UNREADABLE)) return 0;
    return 1;
}

int vmg_may_start(int enabled, int guest, int wrapper_ok, int has_display, int running) {
    return enabled && guest && wrapper_ok && has_display && !running;
}
