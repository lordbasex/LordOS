/* acget.c — FQ_ACOMM's checks (see acget.h). Pure: used by lord-fetch and lord-server alike. */
#define ACG_NO_EXCHANGE
#include "acget.h"
#include "../sec/json.h"

#include <stdio.h>
#include <string.h>

static const char *const WHAT[] = { "list", "sig", "page", "head", "apk" };

int acg_what(const char *s) {
    for (int i = 0; s && i < 5; i++) if (!strcmp(s, WHAT[i])) return i;
    return -1;
}
const char *acg_what_name(int w) { return w >= 0 && w < 5 ? WHAT[w] : NULL; }

int acg_asset_host(const char *h) {
    return h && (!strcmp(h, "release-assets.githubusercontent.com") || !strcmp(h, "objects.githubusercontent.com"));
}

/* "/" then printable ASCII without space, at most max bytes (a GitHub asset's signed address, query included) */
static int printable_path(const char *p, size_t max) {
    size_t n = p ? strlen(p) : 0;
    if (!n || n > max || p[0] != '/') return 0;
    for (size_t i = 0; i < n; i++) if ((unsigned char)p[i] <= 0x20 || (unsigned char)p[i] >= 0x7f || p[i] == '#' || p[i] == '\\') return 0;
    return 1;
}

int acg_request_ok(AcgReq *r) {
    if (!r) return 0;
    switch (r->what) {
    case ACG_LIST:
    case ACG_SIG: {
        if (strcmp(r->arch, "amd64") && strcmp(r->arch, "arm64")) return 0;
        snprintf(r->host, sizeof r->host, "lordos.org");
        snprintf(r->path, sizeof r->path, "/android/commercial-%s.json%s", r->arch, r->what == ACG_SIG ? ".sig" : "");
        r->max = r->what == ACG_SIG ? ACG_SIG_MAX : ACG_LIST_MAX;
        return 1;
    }
    case ACG_PAGE: {
        if (!ac_host_ok(r->host) || !ac_path_ok(r->path) || acg_asset_host(r->host) || r->max < 1 || r->max > ACG_PAGE_MAX) return 0;
        if (r->source != 0 && r->source != 1) return 0;
        AcRe re;
        int step2 = strstr(r->regex, "{{1}}") != NULL;
        if (ac_re_compile(r->regex, step2, &re, NULL, 0)) return 0;
        return step2 ? ac_capture_ok(r->cap1, strlen(r->cap1)) : r->cap1[0] == 0;
    }
    case ACG_HEAD:
        return ac_host_ok(r->host) && ac_path_ok(r->path) && !acg_asset_host(r->host);
    case ACG_APK:
        if (r->max < 1 || r->max > ACG_APK_MAX || !ac_host_ok(r->host)) return 0;
        return acg_asset_host(r->host) ? printable_path(r->path, ACG_REDIRECT_PATH_MAX) : ac_path_ok(r->path);
    }
    return 0;
}

int acg_request_json(const AcgReq *r, char *out, size_t n) {
    char h[600], p[2 * ACG_REDIRECT_PATH_MAX + 8], x[2 * AC_RE_MAX * 6 + 8], c[2 * AC_CAPTURE_MAX + 8];
    int k;
    if (!r || !acg_what_name(r->what)) return -1;
    if (r->what == ACG_LIST || r->what == ACG_SIG) {
        k = snprintf(out, n, "{\"what\":\"%s\",\"arch\":\"%s\"}", acg_what_name(r->what), r->arch);
    } else {
        json_quote(h, sizeof h, r->host);
        json_quote(p, sizeof p, r->path);
        if (r->what == ACG_PAGE) {
            json_quote(x, sizeof x, r->regex);
            json_quote(c, sizeof c, r->cap1);
            k = snprintf(out, n, "{\"what\":\"page\",\"host\":%s,\"path\":%s,\"source\":\"%s\",\"regex\":%s,\"cap1\":%s,\"max\":%llu}", h, p,
                         r->source ? "location" : "body", x, c, (unsigned long long)r->max);
        } else if (r->what == ACG_HEAD) {
            k = snprintf(out, n, "{\"what\":\"head\",\"host\":%s,\"path\":%s}", h, p);
        } else {
            k = snprintf(out, n, "{\"what\":\"apk\",\"host\":%s,\"path\":%s,\"max\":%llu}", h, p, (unsigned long long)r->max);
        }
    }
    return k > 0 && (size_t)k < n ? k : -1;
}

static int copy_str(const JVal *root, const char *key, char *out, size_t cap) {
    const char *s = json_str(root, key);
    if (!s || strlen(s) >= cap) return 0;
    memcpy(out, s, strlen(s) + 1);
    return 1;
}

static int num_key(const JVal *root, const char *key, uint64_t *out) {
    const JVal *v = json_get(root, key);
    if (!v || v->type != J_NUM || v->num < 1 || v->num > (double)ACG_APK_MAX || v->num != (double)(uint64_t)v->num) return 0;
    *out = (uint64_t)v->num;
    return 1;
}

int acg_request_parse(const char *json, size_t len, AcgReq *r) {
    memset(r, 0, sizeof *r);
    JDoc d;
    if (json_parse(json, len, &d, NULL, 0)) return -1;
    const JVal *root = d.root;
    int ok = root && root->type == J_OBJ;
    char w[8] = "";
    ok = ok && copy_str(root, "what", w, sizeof w) && (r->what = acg_what(w)) >= 0;
    if (ok) switch (r->what) {
    case ACG_LIST:
    case ACG_SIG:
        ok = root->len == 2 && copy_str(root, "arch", r->arch, sizeof r->arch);
        break;
    case ACG_PAGE: {
        char src[12] = "";
        ok = root->len == 7 && copy_str(root, "host", r->host, sizeof r->host) && copy_str(root, "path", r->path, sizeof r->path) &&
             copy_str(root, "source", src, sizeof src) && copy_str(root, "regex", r->regex, sizeof r->regex) &&
             copy_str(root, "cap1", r->cap1, sizeof r->cap1) && num_key(root, "max", &r->max);
        if (ok) r->source = !strcmp(src, "body") ? 0 : !strcmp(src, "location") ? 1 : -1;
        break;
    }
    case ACG_HEAD:
        ok = root->len == 3 && copy_str(root, "host", r->host, sizeof r->host) && copy_str(root, "path", r->path, sizeof r->path);
        break;
    case ACG_APK:
        ok = root->len == 4 && copy_str(root, "host", r->host, sizeof r->host) && copy_str(root, "path", r->path, sizeof r->path) &&
             num_key(root, "max", &r->max);
        break;
    }
    json_free(&d);
    return ok && acg_request_ok(r) ? 0 : -1;
}

int acg_redirect_ok(int entry_github, const char *req_host, const char *location, char *host, size_t hn, char *path, size_t pn) {
    if (!entry_github || !req_host || strcmp(req_host, "github.com") || !location || strncmp(location, "https://", 8)) return 0;
    const char *h = location + 8, *slash = strchr(h, '/');
    if (!slash || slash == h || (size_t)(slash - h) >= hn) return 0;
    memcpy(host, h, (size_t)(slash - h));
    host[slash - h] = 0;
    if (!acg_asset_host(host) || !printable_path(slash, ACG_REDIRECT_PATH_MAX) || strlen(slash) >= pn) return 0;
    memcpy(path, slash, strlen(slash) + 1);
    return 1;
}

void acg_clean_header(const char *in, char *out, size_t max) {
    out[0] = 0;
    size_t n = in ? strlen(in) : 0;
    if (!n || n >= max) return;
    for (size_t i = 0; i < n; i++) if ((unsigned char)in[i] < 0x20 || (unsigned char)in[i] >= 0x7f) return;
    memcpy(out, in, n + 1);
}
