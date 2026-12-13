/* fetch.c — lord-fetch: downloads the subscribed blocklists over HTTPS for lord-server, sandboxed
 * (see fetchproto.h), since 0.8.8.10 the weather widget's forecast from one fixed host
 * (weather.h), and (E10, approved 2026-11-22) the Store's rankings from flathub.org (flathub.h, E10), and (0.8.9.6.3,
 * approved 2026-11-28) the desktop styles catalog and a community style's files (themesget.h), and (2026-12-08) the
 * files of the two F-Droid-format repositories the Store's Android section reads (fdget.h), and the official vendor
 * APKs of its "Comerciales" origin, from the hosts of a release-signed list (acget.h). With lord-sessiond and lord-maild, the only binaries that link OpenSSL. */
#include "fetchproto.h"
#include "weather.h"
#include "fhget.h"
#include "themesget.h"
#include "fdget.h"
#include "acget.h"
#include "../doc/wire.h"
#include "../fw/fwlists.h"
#include "../mail/http.h"
#include "../mail/net.h"
#include "../sec/json.h"
#include "../sec/sandbox.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define SOCK 3

static void reply(uint32_t op, uint32_t id, JBuf *b, int fd) {
    doc_send(SOCK, op, id, b->p ? b->p : "{}", b->p ? b->n : 2, fd >= 0 ? &fd : NULL, fd >= 0 ? 1 : 0);
}

static void fail(uint32_t id, const char *code, const char *detail) {
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"error\":");
    jb_str(&b, code);
    jb_raw(&b, ",\"detail\":");
    jb_str(&b, detail ? detail : "");
    jb_raw(&b, "}");
    reply(FR_ERR, id, &b, -1);
    jb_free(&b);
}

/* host: a DNS name or an address, printable ASCII without spaces; path: starts with /, printable */
static int good_host(const char *h) {
    size_t n = h ? strlen(h) : 0;
    if (!n || n > 253) return 0;
    for (const char *p = h; *p; p++) if (!((*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '.' || *p == '-' || *p == ':')) return 0;
    return 1;
}

static int good_path(const char *p) {
    size_t n = p ? strlen(p) : 0;
    if (!n || n > 1000 || p[0] != '/') return 0;
    for (; *p; p++) if ((unsigned char)*p <= 0x20 || (unsigned char)*p >= 0x7f) return 0;
    return 1;
}

static void get(uint32_t id, const char *json, size_t len, int fd) {
    JDoc d;
    if (json_parse(json, len, &d, NULL, 0)) { fail(id, "bad-request", ""); return; }
    const char *host = json_str(d.root, "host"), *path = json_str(d.root, "path"), *fmt = json_str(d.root, "format");
    int sub = json_num(d.root, "sub", 0) == 1;
    FwlFormat f = fwl_format_from_name(fmt);
    if (!good_host(host) || !good_path(path) || !f) { json_free(&d); fail(id, "bad-request", ""); return; }
    Conn *c = conn_new(fd, host, 30000);
    if (!c) { close(fd); json_free(&d); fail(id, "oom", ""); return; }
    TlsInfo info;
    memset(&info, 0, sizeof info);
    if (conn_tls(c, NULL, &info)) {
        fail(id, info.code ? "cert" : "tls", info.code ? info.reason : conn_error(c));
        conn_close(c);
        json_free(&d);
        return;
    }
    HttpResp r;
    memset(&r, 0, sizeof r);
    int rc = http_request(c, "GET", host, path, "Accept-Encoding: identity\r\nUser-Agent: LordOS-blocklists/1\r\n", NULL, 0,
                          FWL_RAW_MAX, 180000, &r);
    conn_close(c);
    json_free(&d);
    if (rc == -2) { fail(id, "big", ""); return; }
    if (rc) { fail(id, "http", ""); http_resp_free(&r); return; }
    if (r.status == 301 || r.status == 302 || r.status == 303 || r.status == 307 || r.status == 308) {
        JBuf b;
        jb_init(&b);
        jb_raw(&b, "{\"location\":");
        jb_str(&b, r.location);
        jb_raw(&b, "}");
        reply(FR_REDIRECT, id, &b, -1);
        jb_free(&b);
        http_resp_free(&r);
        return;
    }
    if (r.status != 200) {
        char s[16];
        snprintf(s, sizeof s, "%d", r.status);
        fail(id, "status", s);
        http_resp_free(&r);
        return;
    }
    char *out = NULL, err[32] = "";
    size_t olen = 0;
    FwlStats st;
    if (fwl_parse_raw(r.body ? r.body : "", r.blen, f, sub, &out, &olen, &st, err, sizeof err)) {
        fail(id, err, "");
        http_resp_free(&r);
        return;
    }
    size_t bytes = r.blen;
    http_resp_free(&r);
    int mfd = doc_memfd("lord-fetch-list", out, olen);
    free(out);
    if (mfd < 0) { fail(id, "oom", ""); return; }
    JBuf b;
    jb_init(&b);
    jb_printf(&b, "{\"domains\":%zu,\"nets\":%zu,\"skipped\":%zu,\"bad\":%zu,\"dups\":%zu,\"truncated\":%d,\"bytes\":%zu,\"lines\":%zu}",
              st.domains, st.nets, st.skipped, st.bad, st.dups, st.truncated, bytes, st.lines);
    reply(FR_DONE, id, &b, mfd);
    jb_free(&b);
    close(mfd);
}

/* The forecast: one GET to WX_HOST on the socket lord-server connected there, the path built here from
 * two numbers, the answer parsed strictly into numbers (weather.h). No redirect is followed. */
static void weather(uint32_t id, const char *json, size_t len, int fd) {
    JDoc d;
    if (json_parse(json, len, &d, NULL, 0)) { close(fd); fail(id, "bad-request", ""); return; }
    const JVal *la = json_get(d.root, "lat"), *lo = json_get(d.root, "lon");
    char path[256];
    int ok = la && lo && la->type == J_NUM && lo->type == J_NUM && !wx_path(la->num, lo->num, path, sizeof path);
    json_free(&d);
    if (!ok) { close(fd); fail(id, "bad-request", ""); return; }
    Conn *c = conn_new(fd, WX_HOST, 20000);
    if (!c) { close(fd); fail(id, "oom", ""); return; }
    TlsInfo info;
    memset(&info, 0, sizeof info);
    if (conn_tls(c, NULL, &info)) {
        fail(id, info.code ? "cert" : "tls", info.code ? info.reason : conn_error(c));
        conn_close(c);
        return;
    }
    HttpResp r;
    memset(&r, 0, sizeof r);
    int rc = http_request(c, "GET", WX_HOST, path, "Accept-Encoding: identity\r\nAccept: application/json\r\nUser-Agent: LordOS-weather/1\r\n",
                          NULL, 0, WX_ANSWER_MAX, 30000, &r);
    conn_close(c);
    if (rc == -2) { fail(id, "big", ""); return; }
    if (rc) { fail(id, "http", ""); http_resp_free(&r); return; }
    if (r.status != 200) {
        char s[16];
        snprintf(s, sizeof s, "%d", r.status);
        fail(id, "status", s);
        http_resp_free(&r);
        return;
    }
    WxData w;
    int bad = wx_parse(r.body ? r.body : "", r.blen, &w);
    http_resp_free(&r);
    char out[1024];
    size_t n = bad ? 0 : wx_compact(&w, out, sizeof out);
    if (!n) { fail(id, "format", ""); return; }
    JBuf b;
    jb_init(&b);
    jb_rawn(&b, out, n);
    reply(FR_WEATHER, id, &b, -1);
    jb_free(&b);
}

/* The Store's rankings (E10): the request is {"list": N} and nothing else, N one of flathub.h's closed list; the path is
 * built from N and the clock here, one GET to FH_HOST on the socket lord-server connected there (the flathub connector),
 * no redirect followed, and only app ids go back (fh_parse). */
static void flathub(uint32_t id, const char *json, size_t len, int fd) {
    JDoc d;
    if (json_parse(json, len, &d, NULL, 0)) { close(fd); fail(id, "bad-request", ""); return; }
    const JVal *l = json_get(d.root, "list");
    int list = -1;
    if (d.root && d.root->type == J_OBJ && d.root->len == 1 && l && l->type == J_NUM && l->num >= 0 && l->num < FH_LISTS && l->num == (int)l->num)
        list = (int)l->num;
    json_free(&d);
    if (list < 0) { close(fd); fail(id, "bad-request", ""); return; }
    Conn *c = conn_new(fd, FH_HOST, 20000);
    if (!c) { close(fd); fail(id, "oom", ""); return; }
    TlsInfo info;
    memset(&info, 0, sizeof info);
    if (conn_tls(c, NULL, &info)) {
        fail(id, info.code ? "cert" : "tls", "");
        conn_close(c);
        return;
    }
    static FhIds ids;
    char err[24] = "";
    int bad = fh_exchange(c, list, (long long)time(NULL), &ids, err, sizeof err);
    conn_close(c);
    if (bad) { fail(id, err, ""); return; }
    static char out[FH_IDS_MAX * (FPAK_ID_MAX + 3) + 32];
    size_t n = fh_compact(&ids, out, sizeof out);
    if (!n) { fail(id, "format", ""); return; }
    JBuf b;
    jb_init(&b);
    jb_rawn(&b, out, n);
    reply(FR_FLATHUB, id, &b, -1);
    jb_free(&b);
}

/* The desktop styles catalog (0.8.9.6.3, themesget.h): {"what":0|1} for the catalog or its signature from the fixed
 * address, {"what":2,"host":H,"path":P,"max":N} for a style's file in the theme repositories (checked here again with
 * tf_asset_ok); the body goes back untouched in a sealed memfd, a github.com release asset's redirect as FR_REDIRECT. */
static void themes(uint32_t id, const char *json, size_t len, int fd) {
    JDoc d;
    if (json_parse(json, len, &d, NULL, 0)) { close(fd); fail(id, "bad-request", ""); return; }
    const JVal *w = json_get(d.root, "what"), *mx = json_get(d.root, "max");
    const char *host = json_str(d.root, "host"), *path = json_str(d.root, "path");
    int what = w && w->type == J_NUM && w->num == (int)w->num ? (int)w->num : -1;
    size_t max = 0;
    int ok = d.root && d.root->type == J_OBJ;
    if (ok && (what == TF_CATALOG || what == TF_SIG)) ok = d.root->len == 1;
    else if (ok && what == TF_ASSET) {
        ok = d.root->len == 4 && mx && mx->type == J_NUM && mx->num >= 1 && mx->num <= TF_ASSET_MAX && tf_asset_ok(host, path);
        if (ok) max = (size_t)mx->num;
    } else ok = 0;
    char h[256] = "", p[TF_PATH_MAX + 1] = "";
    if (ok && what == TF_ASSET) { snprintf(h, sizeof h, "%s", host); snprintf(p, sizeof p, "%s", path); }
    json_free(&d);
    if (!ok) { close(fd); fail(id, "bad-request", ""); return; }
    const char *sni = what == TF_ASSET ? h : TF_HOST;
    Conn *c = conn_new(fd, sni, 20000);
    if (!c) { close(fd); fail(id, "oom", ""); return; }
    TlsInfo info;
    memset(&info, 0, sizeof info);
    if (conn_tls(c, NULL, &info)) {
        fail(id, info.code ? "cert" : "tls", info.code ? info.reason : conn_error(c));
        conn_close(c);
        return;
    }
    HttpResp r;
    char err[24] = "";
    int rc = tf_exchange(c, what, h, p, max, &r, err, sizeof err);
    conn_close(c);
    if (rc < 0) {
        char s[16] = "";
        if (!strcmp(err, "status")) snprintf(s, sizeof s, "%d", r.status);   /* the code, for lord-server's log */
        fail(id, err, s);
        return;
    }
    if (rc == 1) {
        JBuf b;
        jb_init(&b);
        jb_raw(&b, "{\"location\":");
        jb_str(&b, r.location);
        jb_raw(&b, "}");
        reply(FR_REDIRECT, id, &b, -1);
        jb_free(&b);
        http_resp_free(&r);
        return;
    }
    int mfd = doc_memfd("lord-fetch-themes", r.body ? r.body : "", r.blen);
    size_t bytes = r.blen;
    http_resp_free(&r);
    if (mfd < 0) { fail(id, "oom", ""); return; }
    JBuf b;
    jb_init(&b);
    jb_printf(&b, "{\"bytes\":%zu}", bytes);
    reply(FR_THEMES, id, &b, mfd);
    jb_free(&b);
    close(mfd);
}

/* The Store's Android section (2026-12-08, fdget.h): {"repo":R,"what":W,"path":P,"max":N}, exactly those four keys, checked
 * here again with fdg_request_ok; the body streamed into the file lord-server gave (never held here), no redirect. */
static void fdroid(uint32_t id, const char *json, size_t len, int sock, int file) {
    JDoc d;
    int parsed = !json_parse(json, len, &d, NULL, 0), ok = parsed;
    const JVal *r = ok ? json_get(d.root, "repo") : NULL, *mx = ok ? json_get(d.root, "max") : NULL;
    const char *w = ok ? json_str(d.root, "what") : NULL, *path = ok ? json_str(d.root, "path") : NULL;
    int repo = r && r->type == J_NUM && r->num == (int)r->num ? (int)r->num : -1, what = fdg_what(w);
    uint64_t max = mx && mx->type == J_NUM && mx->num >= 1 && mx->num <= (double)FDG_APK_MAX && mx->num == (double)(uint64_t)mx->num ? (uint64_t)mx->num : 0;
    char p[FDG_PATH_MAX + 1] = "";
    ok = ok && d.root && d.root->type == J_OBJ && d.root->len == 4 && path && strlen(path) <= FDG_PATH_MAX && fdg_request_ok(repo, what, path, max);
    if (ok) snprintf(p, sizeof p, "%s", path);
    if (parsed) json_free(&d);
    if (!ok) { close(sock); close(file); fail(id, "bad-request", ""); return; }
    Conn *c = conn_new(sock, fdg_host(repo), 30000);
    if (!c) { close(sock); close(file); fail(id, "oom", ""); return; }
    TlsInfo info;
    memset(&info, 0, sizeof info);
    if (conn_tls(c, NULL, &info)) {
        fail(id, info.code ? "cert" : "tls", info.code ? info.reason : conn_error(c));
        conn_close(c);
        close(file);
        return;
    }
    uint64_t bytes = 0;
    int status = 0;
    char err[24] = "";
    int rc = fdg_exchange(c, repo, what, p, max, file, &bytes, &status, err, sizeof err);
    conn_close(c);
    close(file);
    if (rc) {
        char s[16] = "";
        if (!strcmp(err, "status")) snprintf(s, sizeof s, "%d", status);
        fail(id, err, s);
        return;
    }
    JBuf b;
    jb_init(&b);
    jb_printf(&b, "{\"bytes\":%llu}", (unsigned long long)bytes);
    reply(FR_FDROID, id, &b, -1);
    jb_free(&b);
}

/* The Store's "Comerciales" origin (approved 2026-12-08, C1–C6; acget.h): the request checked here again (acg_request_parse:
 * exactly the keys of its kind, the host grammar, the path, the caps, the rule's dialect); a rule step answers only its
 * capture, never the page; a github.com release download's 302 goes back as FR_REDIRECT for lord-server to check. */
static void acomm(uint32_t id, const char *json, size_t len, int sock, int file) {
    static AcgReq r;
    if (acg_request_parse(json, len, &r) || ((r.what == ACG_LIST || r.what == ACG_SIG || r.what == ACG_APK) != (file >= 0))) {
        close(sock);
        if (file >= 0) close(file);
        fail(id, "bad-request", "");
        return;
    }
    Conn *c = conn_new(sock, r.host, ACG_TIMEOUT_MS);
    if (!c) { close(sock); if (file >= 0) close(file); fail(id, "oom", ""); return; }
    TlsInfo info;
    memset(&info, 0, sizeof info);
    if (conn_tls(c, NULL, &info)) {
        fail(id, info.code ? "cert" : "tls", info.code ? info.reason : conn_error(c));
        conn_close(c);
        if (file >= 0) close(file);
        return;
    }
    static AcgResult res;
    char err[24] = "";
    int rc = acg_exchange(c, &r, file, &res, err, sizeof err);
    conn_close(c);
    if (file >= 0) close(file);
    JBuf b;
    jb_init(&b);
    if (rc < 0) {
        char s[16] = "";
        if (!strcmp(err, "status")) snprintf(s, sizeof s, "%d", res.status);
        fail(id, err, s);
    } else if (rc == 1) {
        jb_raw(&b, "{\"location\":");
        jb_str(&b, res.location);
        jb_raw(&b, "}");
        reply(FR_REDIRECT, id, &b, -1);
    } else if (r.what == ACG_PAGE) {
        jb_raw(&b, "{\"capture\":");
        jb_str(&b, res.capture);
        jb_raw(&b, "}");
        reply(FR_ACOMM, id, &b, -1);
    } else {
        if (r.what == ACG_HEAD) jb_raw(&b, "{");
        else jb_printf(&b, "{\"bytes\":%llu,", (unsigned long long)res.bytes);
        jb_printf(&b, "\"length\":%lld,\"modified\":", res.length);
        jb_str(&b, res.modified);
        jb_raw(&b, ",\"etag\":");
        jb_str(&b, res.etag);
        jb_raw(&b, "}");
        reply(FR_ACOMM, id, &b, -1);
    }
    jb_free(&b);
}

int main(void) {
    prctl(PR_SET_PDEATHSIG, SIGKILL);
    prctl(PR_SET_DUMPABLE, 0);
    struct rlimit nocore = { 0, 0 };
    setrlimit(RLIMIT_CORE, &nocore);
    signal(SIGPIPE, SIG_IGN);
    struct stat st;
    if (fstat(SOCK, &st) || !S_ISSOCK(st.st_mode)) { fprintf(stderr, "lord-fetch: started by lord-server only\n"); return 2; }
    if (net_init()) { fprintf(stderr, "lord-fetch: TLS init failed\n"); return 3; }
    SandboxHelperCfg cfg = {
        .name = "lordos-fetch",          /* cgroup scope lordos-fetch.scope (lord-sessiond creates it) */
        .ro_paths = NULL,
        .extra_syscalls = (int[]){ -1 },
        .allow_ioctl_classes = 0,
        .mem_max_mb = 256,
        .ro_dir_fds = NULL,
        .rw_dir_fds = NULL,
    };
    setpriority(PRIO_PROCESS, 0, 10);
    sandbox_apply_helper(&cfg);
    for (;;) {
        DocMsg m;
        int rc = doc_recv(SOCK, &m);
        if (rc) return rc == 1 ? 0 : 1;
        if (m.h.op == FQ_END) { doc_msg_free(&m); return 0; }
        if (m.h.op == FQ_GET && m.nfds == 1 && m.json) {
            int fd = m.fds[0];
            m.fds[0] = -1;
            m.nfds = 0;
            get(m.h.id, m.json, m.len, fd);     /* conn_close closes fd */
        } else if (m.h.op == FQ_WEATHER && m.nfds == 1 && m.json) {
            int fd = m.fds[0];
            m.fds[0] = -1;
            m.nfds = 0;
            weather(m.h.id, m.json, m.len, fd);
        } else if (m.h.op == FQ_FLATHUB && m.nfds == 1 && m.json) {
            int fd = m.fds[0];
            m.fds[0] = -1;
            m.nfds = 0;
            flathub(m.h.id, m.json, m.len, fd);
        } else if (m.h.op == FQ_THEMES && m.nfds == 1 && m.json) {
            int fd = m.fds[0];
            m.fds[0] = -1;
            m.nfds = 0;
            themes(m.h.id, m.json, m.len, fd);
        } else if (m.h.op == FQ_FDROID && m.nfds == 2 && m.json) {
            int sock = m.fds[0], file = m.fds[1];
            m.fds[0] = m.fds[1] = -1;
            m.nfds = 0;
            fdroid(m.h.id, m.json, m.len, sock, file);
        } else if (m.h.op == FQ_ACOMM && (m.nfds == 1 || m.nfds == 2) && m.json) {
            int sock = m.fds[0], file = m.nfds == 2 ? m.fds[1] : -1;
            m.fds[0] = -1;
            if (m.nfds == 2) m.fds[1] = -1;
            m.nfds = 0;
            acomm(m.h.id, m.json, m.len, sock, file);
        } else fail(m.h.id, "bad-request", "");
        doc_msg_free(&m);
    }
}
