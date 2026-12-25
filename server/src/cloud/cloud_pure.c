/* cloud_pure.c — see cloud_pure.h. */
#include "cloud_pure.h"
#include "../sec/json.h"
#include "../doc/wire.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <strings.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ---- rc methods ---- */

static const char *const methods[RCM_COUNT] = {
    [RCM_VERSION] = "core/version",
    [RCM_PROVIDERS] = "config/providers",
    [RCM_CREATE] = "config/create",
    [RCM_UPDATE] = "config/update",
    [RCM_DELETE] = "config/delete",
    [RCM_GET] = "config/get",
    [RCM_MOUNT] = "mount/mount",
    [RCM_UNMOUNT] = "mount/unmount",
    [RCM_LISTMOUNTS] = "mount/listmounts",
    [RCM_ABOUT] = "operations/about",
    [RCM_PUBLICLINK] = "operations/publiclink",
    [RCM_FSINFO] = "operations/fsinfo",
    [RCM_STATS] = "core/stats",
    [RCM_TRANSFERRED] = "core/transferred",
    [RCM_BWLIMIT] = "core/bwlimit",
    [RCM_VFS_STATS] = "vfs/stats",
    [RCM_VFS_QUEUE] = "vfs/queue",
    [RCM_VFS_EXPIRY] = "vfs/queue-set-expiry",
    [RCM_VFS_REFRESH] = "vfs/refresh",
    [RCM_VFS_FORGET] = "vfs/forget",
    [RCM_QUIT] = "core/quit",
    [RCM_CLEANUP] = "operations/cleanup",
    [RCM_SIZE] = "operations/size",
    [RCM_JOB_STATUS] = "job/status",
    [RCM_JOB_STOP] = "job/stop",
    [RCM_LIST] = "operations/list",
    [RCM_STAT] = "operations/stat",
    [RCM_COPYFILE] = "operations/copyfile",
    [RCM_FSCACHE_CLEAR] = "fscache/clear",
    [RCM_VFS_POLL] = "vfs/poll-interval",
    [RCM_HASHSUMFILE] = "operations/hashsumfile",
};

const char *rc_method_path(int m) { return m >= 0 && m < RCM_COUNT ? methods[m] : NULL; }

void cloud_b64(const unsigned char *in, size_t n, char *out) {
    static const char t[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t o = 0;
    for (size_t i = 0; i < n; i += 3) {
        unsigned v = (unsigned)in[i] << 16 | (i + 1 < n ? (unsigned)in[i + 1] << 8 : 0) | (i + 2 < n ? in[i + 2] : 0);
        out[o++] = t[v >> 18 & 63];
        out[o++] = t[v >> 12 & 63];
        out[o++] = i + 1 < n ? t[v >> 6 & 63] : '=';
        out[o++] = i + 2 < n ? t[v & 63] : '=';
    }
    out[o] = 0;
}

int rc_build_header(char *out, size_t cap, int m, const char *auth, size_t blen) {
    const char *p = rc_method_path(m);
    if (!p || !auth || !auth[0]) return -1;
    for (const char *s = auth; *s; s++) if (!isalnum((unsigned char)*s) && *s != '+' && *s != '/' && *s != '=') return -1;
    int n = snprintf(out, cap, "POST /%s HTTP/1.0\r\nHost: rc\r\nAuthorization: Basic %s\r\nContent-Type: application/json\r\n"
                     "Content-Length: %zu\r\n\r\n", p, auth, blen);
    return n < 0 || (size_t)n >= cap ? -1 : n;
}

/* chunked body, decoded in place: its length, or -1 */
static long dechunk(char *b, size_t len) {
    size_t r = 0, w = 0;
    for (;;) {
        char *end = NULL;
        if (r >= len) return -1;
        unsigned long n = strtoul(b + r, &end, 16);
        if (end == b + r) return -1;
        char *nl = memchr(end, '\n', len - (size_t)(end - b));
        if (!nl) return -1;
        r = (size_t)(nl - b) + 1;
        if (!n) return (long)w;
        if (n > len - r) return -1;
        memmove(b + w, b + r, n);
        w += n;
        r += n;
        if (r < len && b[r] == '\r') r++;
        if (r < len && b[r] == '\n') r++;
    }
}

int rc_parse_response(char *buf, size_t len, int *status, char **body, size_t *blen) {
    if (len < 12 || strncmp(buf, "HTTP/1.", 7) || buf[8] != ' ') return -1;
    int st = atoi(buf + 9);
    if (st < 100 || st > 599) return -1;
    char *h = NULL;
    for (size_t i = 0; i + 3 < len; i++) if (!memcmp(buf + i, "\r\n\r\n", 4)) { h = buf + i + 4; break; }
    if (!h) return -1;
    size_t hl = (size_t)(h - buf), bl = len - hl;
    long clen = -1;
    int chunked = 0;
    for (char *l = buf; l < h - 2; ) {
        char *e = memchr(l, '\n', (size_t)(h - l));
        if (!e) break;
        if (!strncasecmp(l, "Content-Length:", 15)) clen = strtol(l + 15, NULL, 10);
        if (!strncasecmp(l, "Transfer-Encoding:", 18)) {
            char v[32] = "";
            size_t k = 0;
            for (char *p = l + 18; p < e && k + 1 < sizeof v; p++) if (*p != ' ' && *p != '\r') v[k++] = (char)tolower((unsigned char)*p);
            v[k] = 0;
            chunked = !strcmp(v, "chunked");
        }
        l = e + 1;
    }
    if (chunked) {
        long n = dechunk(h, bl);
        if (n < 0) return -1;
        bl = (size_t)n;
    } else if (clen >= 0) {
        if ((size_t)clen > bl) return -1;          /* cut short */
        bl = (size_t)clen;
    }
    h[bl] = 0;                                      /* the caller's buffer has a byte to spare */
    *status = st;
    *body = h;
    *blen = bl;
    return 0;
}

/* ---- names and paths ---- */

/* valid UTF-8, no control characters (C0, DEL, C1) */
static int text_ok(const char *s, size_t max) {
    size_t n = strlen(s);
    if (n > max) return 0;
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        if (*p < 0x20 || *p == 0x7f) return 0;
        if (*p < 0x80) { p++; continue; }
        int k = (*p & 0xe0) == 0xc0 ? 1 : (*p & 0xf0) == 0xe0 ? 2 : (*p & 0xf8) == 0xf0 ? 3 : -1;
        if (k < 0 || (*p == 0xc0 || *p == 0xc1)) return 0;
        unsigned cp = *p & (0x3f >> k);
        for (int i = 1; i <= k; i++) { if ((p[i] & 0xc0) != 0x80) return 0; cp = cp << 6 | (p[i] & 0x3f); }
        if (cp >= 0x80 && cp < 0xa0) return 0;
        if ((k == 2 && cp < 0x800) || (k == 3 && (cp < 0x10000 || cp > 0x10ffff)) || (cp >= 0xd800 && cp <= 0xdfff)) return 0;
        p += k + 1;
    }
    return 1;
}

int cloud_name_ok(const char *name) {
    if (!name || !name[0] || name[0] == '.' || name[0] == ' ' || strchr(name, '/') || !text_ok(name, CLOUD_NAME_MAX)) return 0;
    size_t n = strlen(name);
    return name[n - 1] != ' ';
}

int cloud_rel_ok(const char *rel) {
    if (!rel) return 0;
    if (!rel[0]) return 1;
    if (rel[0] == '/' || !text_ok(rel, CLOUD_REL_MAX) || strstr(rel, "//")) return 0;
    size_t n = strlen(rel);
    if (rel[n - 1] == '/') return 0;
    for (const char *p = rel; *p; ) {
        const char *e = strchr(p, '/');
        size_t l = e ? (size_t)(e - p) : strlen(p);
        if ((l == 1 && p[0] == '.') || (l == 2 && p[0] == '.' && p[1] == '.')) return 0;
        p += l + (e ? 1 : 0);
    }
    return 1;
}

int cloud_split(const char *root, const char *path, char *name, size_t nn, char *rel, size_t rn) {
    size_t r = strlen(root);
    if (!path || strncmp(path, root, r) || path[r] != '/') return -1;
    const char *a = path + r + 1, *s = strchr(a, '/');
    size_t l = s ? (size_t)(s - a) : strlen(a);
    if (!l || l >= nn) return -1;
    memcpy(name, a, l);
    name[l] = 0;
    const char *rr = s ? s + 1 : "";
    if (s && !*rr) return -1;
    if (strlen(rr) >= rn || !cloud_name_ok(name) || !cloud_rel_ok(rr)) return -1;
    snprintf(rel, rn, "%s", rr);
    return 0;
}

int cloud_key_ok(const char *k) {
    size_t n = k ? strlen(k) : 0;
    if (!n || n > 64) return 0;
    for (; *k; k++) if (!((*k >= 'a' && *k <= 'z') || (*k >= '0' && *k <= '9') || *k == '_')) return 0;
    return 1;
}

int cloud_value_ok(const char *v) { return v && text_ok(v, CLOUD_VALUE_MAX); }

int cloud_kept(const char *const *kept, int n, const char *rel) {
    for (int i = 0; i < n; i++) {
        size_t l = strlen(kept[i]);
        if (!l) return 1;                                       /* the whole account */
        if (!strncmp(rel, kept[i], l) && (rel[l] == 0 || rel[l] == '/')) return 1;
    }
    return 0;
}

int cloud_kept_tally(const char *const *kept, int n, const char *rel, long long b, long long *per) {
    int any = 0;
    for (int i = 0; rel && per && i < n; i++)
        if (cloud_kept(&kept[i], 1, rel)) { per[i] += b; any = 1; }
    return any;
}

int cloud_kept_busy(const char *const *kept, const unsigned char *busy, int n, const char *rel) {
    size_t rl = rel ? strlen(rel) : 0;
    for (int i = 0; rel && busy && i < n; i++) {
        if (!busy[i]) continue;
        if (cloud_kept(&kept[i], 1, rel)) return 1;                       /* inside it */
        if (!rl || (!strncmp(kept[i], rel, rl) && kept[i][rl] == '/')) return 1;   /* it is inside rel */
    }
    return 0;
}

int cloud_fails_add(CloudFails *f, const char *rel, long long now) {
    if (!f || !rel) return -1;
    for (int i = 0; i < f->n; i++) if (!strcmp(f->rel[i], rel)) return 0;
    if (f->n >= CLOUD_FAILS_MAX) return -1;
    char *d = strdup(rel);
    if (!d) return -1;
    f->rel[f->n] = d;
    f->at[f->n++] = now;
    return 1;
}

int cloud_fails_has(const CloudFails *f, const char *rel, long long now) {
    for (int i = 0; f && rel && i < f->n; i++) {
        if (now - f->at[i] >= CLOUD_FAILS_RETRY_S) continue;
        const char *r = f->rel[i];
        if (cloud_kept(&r, 1, rel)) return 1;
    }
    return 0;
}

void cloud_fails_expire(CloudFails *f, long long now) {
    int k = 0;
    for (int i = 0; f && i < f->n; i++) {
        if (now - f->at[i] >= CLOUD_FAILS_RETRY_S) { free(f->rel[i]); continue; }
        f->rel[k] = f->rel[i];
        f->at[k++] = f->at[i];
    }
    if (f) { for (int i = k; i < f->n; i++) f->rel[i] = NULL; f->n = k; }
}

void cloud_fails_clear(CloudFails *f) {
    for (int i = 0; f && i < f->n; i++) { free(f->rel[i]); f->rel[i] = NULL; }
    if (f) f->n = 0;
}

int cloud_body_account(const char *body, char *id, size_t n) {
    static const char pre[] = "{\"fs\":\"";
    if (!body || n < 10 || strncmp(body, pre, sizeof pre - 1)) return 0;
    const char *p = body + sizeof pre - 1;
    if (p[0] != 'c') return 0;
    for (int i = 1; i <= 8; i++) if (!((p[i] >= '0' && p[i] <= '9') || (p[i] >= 'a' && p[i] <= 'f'))) return 0;
    if (p[9] != ':') return 0;
    memcpy(id, p, 9);
    id[9] = 0;
    return 1;
}

/* ---- providers ---- */

/* The overlay on rclone's own list (docs/CLOUD.md 17.2): what rclone can't say. Labels are rclone's names (its
 * providers' Description) and are used only until rclone has listed them, except for the variants (a preset on a
 * backend: Nextcloud and ownCloud on WebDAV), which are ours. group: only where rclone's options mislead the rule in
 * cloud_derive_group. */
static const CloudKind kinds[] = {
    { "drive", "drive", "Google Drive", "oauth", NULL, NULL, NULL, "https://drive.google.com/", NULL, 0 },
    { "onedrive", "onedrive", "Microsoft OneDrive", "oauth", NULL, NULL, NULL, "https://onedrive.live.com/", NULL, 0 },
    { "dropbox", "dropbox", "Dropbox", "oauth", NULL, NULL, NULL, "https://www.dropbox.com/home", NULL, 0 },
    { "box", "box", "Box", "oauth", NULL, NULL, NULL, "https://app.box.com/", NULL, 0 },
    { "pcloud", "pcloud", "Pcloud", "oauth", NULL, NULL, NULL, "https://my.pcloud.com/", NULL, 0 },
    { "yandex", "yandex", "Yandex Disk", "oauth", NULL, NULL, NULL, "https://disk.yandex.com/", NULL, 0 },
    { "zoho", "zoho", "Zoho", "oauth", NULL, NULL, NULL, "https://workdrive.zoho.com/", NULL, 0 },
    { "hidrive", "hidrive", "HiDrive", "oauth", NULL, NULL, NULL, "https://hidrive.ionos.com/", NULL, 0 },
    { "putio", "putio", "Put.io", "oauth", NULL, NULL, NULL, "https://app.put.io/", NULL, 0 },
    { "gcs", "google cloud storage", "Google Cloud Storage (this is not Google Drive)", "oauth", NULL, NULL, NULL, "https://console.cloud.google.com/storage/browser", NULL, 0 },
    { "jottacloud", "jottacloud", "Jottacloud", "server", NULL, NULL, NULL, "https://www.jottacloud.com/web", NULL, 0 },
    { "mailru", "mailru", "Mail.ru Cloud", "server", NULL, NULL, NULL, "https://cloud.mail.ru/", NULL, 0 },
    { "webdav", "webdav", "WebDAV", "server", NULL, NULL, NULL, NULL, "url", 0 },
    { "nextcloud", "webdav", "Nextcloud", "server", "Your Nextcloud's address, ending in /remote.php/dav/files/<user>", "\"vendor\":\"nextcloud\"", "vendor", NULL, "url", 1 },
    { "owncloud", "webdav", "ownCloud", "server", "Your ownCloud's address, ending in /remote.php/webdav", "\"vendor\":\"owncloud\"", "vendor", NULL, "url", 1 },
    { "sftp", "sftp", "SSH/SFTP", "server", NULL, "\"shell_type\":\"none\"", "shell_type", NULL, NULL, 0 },
    { "mega", "mega", "Mega", "server", NULL, NULL, NULL, "https://mega.nz/fm", NULL, 0 },
    { "protondrive", "protondrive", "Proton Drive", "server", NULL, NULL, NULL, "https://drive.proton.me/", NULL, 0 },
    { "koofr", "koofr", "Koofr, Digi Storage and other Koofr-compatible storage providers", "server", NULL, NULL, NULL, NULL, NULL, 0 },
    { "seafile", "seafile", "seafile", "server", NULL, NULL, NULL, NULL, "url", 0 },
    { "s3", "s3", "Amazon S3 Compliant Storage Providers", "object", NULL, NULL, NULL, NULL, "endpoint", 0 },
    { "b2", "b2", "Backblaze B2", "object", NULL, NULL, NULL, "https://secure.backblaze.com/b2_buckets.htm", NULL, 0 },
    { "azureblob", "azureblob", "Microsoft Azure Blob Storage", "object", NULL, NULL, NULL, "https://portal.azure.com/", NULL, 0 },
    { "azurefiles", "azurefiles", "Microsoft Azure Files", "object", NULL, NULL, NULL, "https://portal.azure.com/", NULL, 0 },
    { "swift", "swift", "OpenStack Swift", "object", NULL, NULL, NULL, NULL, NULL, 0 },
    { "oos", "oracleobjectstorage", "Oracle Cloud Infrastructure Object Storage", "object", NULL, NULL, NULL, NULL, NULL, 0 },
    { "crypt", "crypt", "Encrypt/Decrypt a remote", "crypt", "Names and contents encrypted before they leave this computer", NULL, NULL, NULL, NULL, 0 },
};

int cloud_kind_count(void) { return (int)(sizeof kinds / sizeof kinds[0]); }
const CloudKind *cloud_kind_at(int i) { return i >= 0 && i < cloud_kind_count() ? &kinds[i] : NULL; }
const CloudKind *cloud_kind(const char *kind) {
    for (int i = 0; kind && i < cloud_kind_count(); i++) if (!strcmp(kinds[i].kind, kind)) return &kinds[i];
    return NULL;
}

/* not a storage of its own (docs/CLOUD.md 17.2): wrappers, the local disk, memory, plain HTTP */
int cloud_excluded(const char *name) {
    static const char *const no[] = { "alias", "archive", "cache", "chunker", "combine", "compress", "hasher", "http", "local",
                                      "memory", "union", "tardigrade", NULL };
    for (int i = 0; name && no[i]; i++) if (!strcmp(no[i], name)) return 1;
    return !name || !name[0];
}

const char *cloud_derive_group(const char *name, const char *const *opts, int n) {
    int tok = 0, cid = 0, csec = 0, obj = 0;
    if (name && !strcmp(name, "crypt")) return "crypt";
    for (int i = 0; i < n; i++) {
        const char *o = opts[i];
        tok |= !strcmp(o, "token");
        cid |= !strcmp(o, "client_id");
        csec |= !strcmp(o, "client_secret");
        obj |= !strcmp(o, "access_key_id") || !strcmp(o, "secret_access_key") || !strcmp(o, "endpoint") || !strcmp(o, "sas_url") ||
               !strcmp(o, "storage_url") || !strcmp(o, "bucket") || !strcmp(o, "bucket_name") || !strcmp(o, "application_key");
    }
    if (tok && cid && csec) return "oauth";         /* a browser sign-in: rclone's OAuth options */
    return obj ? "object" : "server";
}

int cloud_internal_question(const char *opt) {
    return opt && (!strcmp(opt, "config_refresh_token") || !strcmp(opt, "config_is_local"));
}

static int ends(const char *s, const char *suf) { size_t a = strlen(s), b = strlen(suf); return a >= b && !strcmp(s + a - b, suf); }

int cloud_option_refused(const char *n, const char *type) {
    static const char *const no[] = {
        "ssh", "server_command", "key_use_agent", "ssh_agent", "unix_socket", "known_hosts_file", "socks_proxy", "http_proxy",
        "env_auth", "use_msi", "use_emulator", "use_az", "use_cli", "msi_object_id", "msi_client_id", "msi_mi_res_id",
        "client_credentials", "auth_url", "token_url", "service_account_credentials",
        /* crypt's (docs/design/CLOUD-ENCRYPTION.md 3.2), refused for every kind: show_mapping logs each plain name next to
         * its encrypted one (cloud.log), no_data_encryption leaves contents plain in a folder that looks encrypted,
         * pass_bad_blocks hides corrupted data, strict_names turns a name that doesn't decrypt into a failed listing */
        "show_mapping", "no_data_encryption", "pass_bad_blocks", "strict_names", NULL };
    static const char *const suffix[] = { "_command", "_file", "_path", "_socket", "_dir", "_cmd", "_exec", "_agent", NULL };
    static const char *const types[] = { "string", "int", "bool", "SizeSuffix", "Duration", "Tristate", "float64", "CommaSepList",
                                         "Encoding", "Bits", "Time", NULL };
    if (!n || !cloud_key_ok(n) || !strncmp(n, "config_", 7)) return 1;
    for (int i = 0; no[i]; i++) if (!strcmp(n, no[i])) return 1;
    for (int i = 0; suffix[i]; i++) if (ends(n, suffix[i])) return 1;
    if (!type) return 1;
    for (int i = 0; types[i]; i++) if (!strcmp(type, types[i])) return 0;
    return 1;                                       /* SpaceSepList (sftp's ssh), stringArray, anything new */
}

const char *cloud_failure_code(const char *m) {
    static const char *const auth[] = { "unable to authenticate", "decryption password incorrect", "incorrect password",
        "passphrase", "bad decrypt", "401 Unauthorized", "403 Forbidden", "StatusCode: 401", "StatusCode: 403", "status code: 401",
        "status code: 403", "status code 401", "status code 403", ": 401", ": 403", "Unauthorized", "Forbidden", "authentication failed",
        "permission denied", "invalid credentials", "InvalidAccessKeyId", "SignatureDoesNotMatch", "AccessDenied", "login failed",
        "Login incorrect", "530 ", "wrong password", "no supported methods remain", "couldn't decrypt", "failed to parse private key",
        "cannot decode encrypted private keys", "invalid_grant", "STATUS_LOGON_FAILURE", "NT_STATUS_LOGON_FAILURE",
        "attempted logon is invalid", "bad username or authentication", "invalid_token", "Invalid 'access_token'",
        "incorrect username or password", NULL };
    static const char *const net[] = { "connection refused", "no route to host", "no such host", "network is unreachable",
        "i/o timeout", "host is down", NULL };
    static const char *const weak[] = { "connection reset", "broken pipe", "deadline exceeded", "timeout", "EOF", NULL };
    static const char *const addr[] = { "unsupported protocol scheme", "invalid URL", "missing port", "too many colons", "invalid port",
        "first path segment in URL", "missing protocol scheme", "invalid character", "parse \"", NULL };
    if (!m || !m[0]) return NULL;
    /* a provider that keeps a session refused it: only a new sign-in (with a code from a device) brings it back, and
     * mounting again every 30 s only asks it again and again */
    if (strstr(m, "X-APPLE-WEBAUTH-TOKEN") || strstr(m, "Missing X-APPLE") || (strstr(m, "requestPCS") && strstr(m, "HTTP error 4")))
        return "cloud.signInAgain";
    if (strstr(m, "knownhosts: key mismatch") || strstr(m, "host key mismatch") || strstr(m, "REMOTE HOST IDENTIFICATION HAS CHANGED")) return "cloud.hostKeyChanged";
    if (strstr(m, "decryption password incorrect") || strstr(m, "passphrase")) return "cloud.authFailed";   /* a key's, not TLS */
    if (strstr(m, "x509:") || strstr(m, "failed to verify certificate") || strstr(m, "certificate signed by unknown authority")) return "cloud.certUntrusted";
    for (int i = 0; addr[i]; i++) if (strstr(m, addr[i])) return "cloud.badAddress";
    for (int i = 0; net[i]; i++) if (strstr(m, net[i])) return "cloud.unreachable";   /* before auth: a port can read "401" */
    for (int i = 0; auth[i]; i++) if (strstr(m, auth[i])) return "cloud.authFailed";
    for (int i = 0; weak[i]; i++) if (strstr(m, weak[i])) return "cloud.unreachable";
    return NULL;
}

int cloud_err_offline(const char *err) { return err && (!strcmp(err, "cloud.offline") || !strcmp(err, "cloud.unreachable")); }

int cloud_mount_gave_up(int err) {
    return err == EIO || err == ETIMEDOUT || err == ENOTCONN || err == ECONNABORTED || err == EHOSTUNREACH || err == ENETUNREACH;
}

void cloud_clean_text(const char *in, char *out, size_t n) {
    size_t o = 0;
    int tag = 0, sp = 0;
    if (!n) return;
    for (const unsigned char *p = (const unsigned char *)(in ? in : ""); *p && o + 1 < n; p++) {
        if (*p == '<') { tag = 1; sp = 1; continue; }
        if (tag) { if (*p == '>') tag = 0; continue; }
        if (*p < 0x20 || *p == ' ' || *p == 0x7f) { sp = 1; continue; }
        if (sp && o) { if (o + 2 >= n) break; out[o++] = ' '; }
        sp = 0;
        /* a whole UTF-8 sequence or nothing */
        int k = *p < 0x80 ? 1 : (*p & 0xe0) == 0xc0 ? 2 : (*p & 0xf0) == 0xe0 ? 3 : (*p & 0xf8) == 0xf0 ? 4 : 0;
        if (!k) continue;
        if (o + (size_t)k >= n) break;
        int ok = 1;
        for (int i = 1; i < k; i++) if ((p[i] & 0xc0) != 0x80) ok = 0;
        if (!ok) continue;
        memcpy(out + o, p, (size_t)k);
        o += (size_t)k;
        p += k - 1;
    }
    out[o] = 0;
}

void cloud_moving_name(const char *rel, char *out, size_t n) {
    if (!n) return;
    out[0] = 0;
    if (!rel) return;
    const char *b = strrchr(rel, '/');
    b = b ? b + 1 : rel;
    size_t o = 0;
    for (const unsigned char *p = (const unsigned char *)b; *p; ) {
        int k = *p < 0x80 ? 1 : (*p & 0xe0) == 0xc0 ? 2 : (*p & 0xf0) == 0xe0 ? 3 : (*p & 0xf8) == 0xf0 ? 4 : 0;
        if (!k) { p++; continue; }
        int ok = 1;
        for (int i = 1; i < k; i++) if ((p[i] & 0xc0) != 0x80) { ok = 0; break; }
        if (!ok) { p++; continue; }
        unsigned cp = k == 1 ? p[0] : k == 2 ? ((p[0] & 0x1fu) << 6) | (p[1] & 0x3fu)
                    : k == 3 ? ((p[0] & 0x0fu) << 12) | ((p[1] & 0x3fu) << 6) | (p[2] & 0x3fu)
                    : ((p[0] & 0x07u) << 18) | ((p[1] & 0x3fu) << 12) | ((p[2] & 0x3fu) << 6) | (p[3] & 0x3fu);
        /* overlong forms, surrogates, past U+10FFFF */
        int bad = (k == 2 && cp < 0x80) || (k == 3 && cp < 0x800) || (k == 4 && (cp < 0x10000 || cp > 0x10ffff)) || (cp >= 0xd800 && cp <= 0xdfff);
        /* C0, DEL, C1, and the marks that reorder or hide text (a name that reads backwards, #244) */
        int drop = cp < 0x20 || (cp >= 0x7f && cp <= 0x9f) || cp == 0x061c || cp == 0x200e || cp == 0x200f ||
                   (cp >= 0x202a && cp <= 0x202e) || (cp >= 0x2066 && cp <= 0x2069) || cp == 0xfeff;
        if (!bad && !drop) {
            if (o + (size_t)k >= n) break;
            memcpy(out + o, p, (size_t)k);
            o += (size_t)k;
        }
        p += k;
    }
    out[o] = 0;
}

int cloud_moving_pct(double pct, int light) {
    if (!(pct > 0)) return 0;                  /* NaN too */
    int v = pct >= 100 ? 100 : (int)pct;
    return light ? v - v % 5 : v;
}

/* Go's time.Time printed with %v in UTC: "2026-11-06 22:20:08.123456789 +0000 UTC" → seconds, -1 */
static double go_time(const char *s) {
    int Y, M, D, h, m, sec, n = 0;
    if (sscanf(s, "%4d-%2d-%2d %2d:%2d:%2d%n", &Y, &M, &D, &h, &m, &sec, &n) != 6) return -1;
    char iso[40];
    snprintf(iso, sizeof iso, "%04d-%02d-%02dT%02d:%02d:%02dZ", Y, M, D, h, m, sec);
    double t = (double)cloud_rfc3339(iso), frac = 0, f = 0.1;
    if (t < 0) return -1;
    if (s[n] == '.') for (const char *p = s + n + 1; *p >= '0' && *p <= '9'; p++, f /= 10) frac += (*p - '0') * f;
    return t + frac;
}

int cloud_remote_changed(const char *fp, long long size, double mtime, const char *const *hashes, int nh, int precision_s) {
    if (!fp || !fp[0]) return -1;
    char *end;
    long long s = strtoll(fp, &end, 10);
    if (end == fp) return -1;
    if (s != size) return 1;
    /* N5: a hash says it all when both sides have one; a modtime counts only beyond the backend's precision */
    int hash_seen = 0, hash_same = 0, time_changed = 0;
    double slack = precision_s > 1 ? precision_s : 1;
    for (const char *p = *end == ',' ? end + 1 : NULL; p && *p; ) {
        const char *e = strchr(p, ',');
        size_t l = e ? (size_t)(e - p) : strlen(p);
        char part[128];
        if (l >= sizeof part) return -1;
        memcpy(part, p, l);
        part[l] = 0;
        double t = go_time(part);
        if (t >= 0) { if (mtime >= 0 && (t - mtime > slack || mtime - t > slack)) time_changed = 1; }
        else if (nh > 0) {
            hash_seen = 1;
            for (int i = 0; i < nh; i++) if (hashes[i] && !strcasecmp(hashes[i], part)) hash_same = 1;
        }
        p = e ? e + 1 : NULL;
    }
    if (hash_seen) return hash_same ? 0 : 1;
    return time_changed;
}

int cloud_conflict_name(const char *rel, int n, char *out, size_t cap) {
    const char *base = strrchr(rel, '/');
    base = base ? base + 1 : rel;
    const char *dot = strrchr(base, '.');
    if (!dot || dot == base) dot = base + strlen(base);
    char num[16] = "";
    if (n > 1) snprintf(num, sizeof num, " %d", n);
    int r = snprintf(out, cap, "%.*s (cloud copy%s)%s", (int)(dot - rel), rel, num, dot);   /* i18n-ok: a file name */
    return r < 0 || (size_t)r >= cap || r > CLOUD_REL_MAX ? -1 : 0;
}

int cloud_answer_state(const char *s, char *id, size_t n, const char **state) {
    const char *c = s ? strchr(s, ':') : NULL;
    if (!c || c == s || (size_t)(c - s) >= n || !c[1] || strlen(c + 1) > 512) return -1;
    memcpy(id, s, (size_t)(c - s));
    id[c - s] = 0;
    if (!cloud_key_ok(id) || id[0] != 'c') return -1;
    for (const char *p = c + 1; *p; p++) if ((unsigned char)*p < 0x20 || *p == 0x7f) return -1;
    *state = c + 1;
    return 0;
}

int cloud_field_hidden(const CloudKind *k, const char *f) {
    if (!k->hidden) return 0;
    size_t l = strlen(f);
    for (const char *p = k->hidden; *p; ) {
        const char *e = strchr(p, ',');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        if (n == l && !strncmp(p, f, n)) return 1;
        p += n + (e ? 1 : 0);
    }
    return 0;
}

int cloud_url_ok(const char *u) {
    size_t n = u ? strlen(u) : 0;
    if (n < 9 || n > 4096 || strncmp(u, "https://", 8) || u[8] == '/' || u[8] == '-') return 0;
    for (; *u; u++) if (*u <= ' ' || *u >= 0x7f || *u == '"' || *u == '\'' || *u == '\\' || *u == '<' || *u == '>' || *u == '`') return 0;
    return 1;
}

int cloud_site_url(const CloudKind *k, const char *field, char *out, size_t n) {
    if (!k) return 0;
    const char *u = k->webfield ? field : k->website;
    if (!u || !cloud_url_ok(u) || strlen(u) >= n) return 0;
    snprintf(out, n, "%s", u);
    return 1;
}

/* ---- signing in ---- */

int cloud_auth_url(const char *line, char *url, size_t n) {
    static const char pre[] = "http://127.0.0.1:53682/auth?state=";
    const char *p = line ? strstr(line, "Please go to the following link: ") : NULL;
    if (!p) return 0;
    p += strlen("Please go to the following link: ");
    if (strncmp(p, pre, sizeof pre - 1)) return 0;
    const char *s = p + sizeof pre - 1, *e = s;
    while (isalnum((unsigned char)*e) || *e == '-' || *e == '_') e++;
    if (e - s < 8 || e - s > 128 || (*e && *e != '\n' && *e != '\r' && *e != ' ')) return 0;
    size_t l = (size_t)(e - p);
    if (l >= n) return 0;
    memcpy(url, p, l);
    url[l] = 0;
    return 1;
}

/* a token as rclone keeps it: one JSON object with an access or refresh token, on one line of rclone.conf */
static int token_ok(const char *t, size_t l) {
    JDoc d;
    int ok = !json_parse(t, l, &d, NULL, 0);
    if (ok) {
        ok = d.root->type == J_OBJ && (json_str(d.root, "access_token") || json_str(d.root, "refresh_token"));
        json_free(&d);
    }
    for (size_t i = 0; ok && i < l; i++) if ((unsigned char)t[i] < 0x20) ok = 0;
    return ok;
}

/* base64 (standard or URL alphabet, padding and spaces allowed): the bytes, or -1 */
static long b64_dec(const char *s, const char *e, unsigned char *out, size_t cap) {
    unsigned v = 0;
    int bits = 0;
    size_t o = 0;
    for (; s < e; s++) {
        int c = (unsigned char)*s, x;
        if (isspace(c)) continue;
        if (c == '=') break;
        x = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52
          : c == '+' || c == '-' ? 62 : c == '/' || c == '_' ? 63 : -1;
        if (x < 0) return -1;
        v = (v << 6 | (unsigned)x) & 0xffffff;
        if ((bits += 6) >= 8) { bits -= 8; if (o >= cap) return -1; out[o++] = (unsigned char)(v >> bits); }
    }
    return (long)o;
}

/* an option rclone set while signing in, as a JSON member after the token: its name and value already checked */
static int opt_member(char *o, size_t on, size_t *ol, const char *k, const char *v) {
    size_t l = *ol;
    if (l + strlen(k) + 6 >= on) return 0;
    l += (size_t)snprintf(o + l, on - l, ",\"%s\":\"", k);
    for (; *v; v++) {
        if (l + 4 >= on) return 0;
        if (*v == '"' || *v == '\\') o[l++] = '\\';
        o[l++] = *v;
    }
    o[l++] = '"';
    o[l] = 0;
    *ol = l;
    return 1;
}

int cloud_auth_token(const char *out, char *tok, size_t n, char *opts, size_t on) {
    if (!opts || !on) return 0;
    opts[0] = 0;
    const char *a = out ? strstr(out, "--->") : NULL, *b;
    a = a ? a + 4 : out;
    if (!a) return 0;
    b = strstr(a, "<---End paste");
    const char *s = a;
    while (*s && isspace((unsigned char)*s)) s++;
    if (*s && *s != '{' && (!b || s < b)) {
        /* the config blob (configmap.Simple.Encode): base64 of a JSON object of strings, the token one of them */
        const char *e = b ? b : s + strlen(s);
        size_t cap = (size_t)(e - s) * 3 / 4 + 3;
        if (cap > 32768) return 0;
        unsigned char *j = malloc(cap + 1);
        if (!j) return 0;
        long jl = b64_dec(s, e, j, cap);
        int ok = jl > 0;
        JDoc d;
        if (ok) { j[jl] = 0; ok = !json_parse((char *)j, (size_t)jl, &d, NULL, 0); }
        if (ok) {
            const char *t = d.root->type == J_OBJ ? json_str(d.root, "token") : NULL;
            size_t tl = t ? strlen(t) : 0;
            ok = t && tl < n && tl <= 16384 && token_ok(t, tl);
            if (ok) memcpy(tok, t, tl + 1);
            size_t ol = 0;
            for (const JVal *x = d.root->kid; ok && x; x = x->next) {
                /* the token apart, never a client's id or secret (those are LordOS's own), nothing refused by name */
                if (x->type != J_STR || !strcmp(x->key, "token") || !strcmp(x->key, "client_id") || !strcmp(x->key, "client_secret")) continue;
                if (cloud_option_refused(x->key, "string") || !cloud_value_ok(x->str)) continue;
                if (!opt_member(opts, on, &ol, x->key, x->str)) ok = 0;
            }
            if (!ok) { explicit_bzero(tok, n); opts[0] = 0; }
            json_free(&d);
        }
        explicit_bzero(j, cap + 1);
        free(j);
        return ok;
    }
    s = strchr(a, '{');
    if (!s || (b && s > b)) return 0;
    const char *e = b ? b : s + strlen(s);
    while (e > s && e[-1] != '}') e--;
    if (e <= s) return 0;
    size_t l = (size_t)(e - s);
    if (l >= n || l > 16384) return 0;
    char *t = malloc(l + 1);
    if (!t) return 0;
    memcpy(t, s, l);
    t[l] = 0;
    int ok = token_ok(t, l);
    if (ok) memcpy(tok, t, l + 1);
    explicit_bzero(t, l);
    free(t);
    return ok;
}

const char *cloud_default_answer(const char *opt, const char *def) {
    if (!opt) return def ? def : "";
    if (!strcmp(opt, "config_refresh_token")) return "false";          /* the token we just gave it */
    if (!strcmp(opt, "config_shared_client_id")) return "true";        /* 6.2: rclone's own IDs in 0.8.8.5 */
    if (!strcmp(opt, "config_change_team_drive")) return "false";
    if (!strcmp(opt, "config_is_local")) return "false";
    return def ? def : "";
}

/* the questions whose choice is tried again after a failure (#87): only a drive, never a yes/no or a type */
static int retry_question(const char *name) { return name && !strcmp(name, "config_driveid"); }

static int was_tried(const CloudChoices *c, const char *v) {
    for (int i = 0; i < c->ntried; i++) if (!strcmp(c->tried[i], v)) return 1;
    return 0;
}

const char *cloud_choose(CloudChoices *c, const char *name, const char *ans, const char *const *ex, int nex) {
    c->last = 0;
    if (!ans) ans = "";
    if (!retry_question(name) || nex < 2 || strlen(name) >= sizeof c->name) return ans;
    if (strcmp(c->name, name)) {                    /* a new question: nothing of it tried yet */
        snprintf(c->name, sizeof c->name, "%s", name);
        c->ntried = 0;
    }
    c->n = nex < CLOUD_CHOICES_MAX ? nex : CLOUD_CHOICES_MAX;
    const char *pick = ans;
    if (!pick[0] || was_tried(c, pick)) {
        pick = NULL;
        for (int i = 0; i < c->n && !pick; i++) if (ex[i] && ex[i][0] && strlen(ex[i]) < sizeof c->tried[0] && !was_tried(c, ex[i])) pick = ex[i];
        if (!pick) return ans;                      /* every one tried: rclone's default, and the error after it stands */
    }
    if (strlen(pick) >= sizeof c->tried[0] || c->ntried >= CLOUD_CHOICES_MAX) return pick;
    snprintf(c->tried[c->ntried], sizeof c->tried[0], "%s", pick);
    c->last = 1;
    return c->tried[c->ntried++];
}

int cloud_choice_retry(CloudChoices *c) {
    if (!c->last || c->ntried >= c->n || c->retries >= CLOUD_CHOICE_RETRIES) return 0;
    c->retries++;
    c->last = 0;
    return 1;
}

int cloud_no_drive_msg(const char *msg) {
    return msg && (strstr(msg, "No drives found") || strstr(msg, "Failed to query available drives") || strstr(msg, "Failed to query root for drive"));
}

/* ---- browsing (7.3) ---- */

int cloud_mount_opts(char *out, size_t n) {
    /* LordOS decides what stays (7.2): no age or size limit, uploads 5 s after the last change. Durations in nanoseconds.
     * DirCacheTime: a folder is listed from the provider once an hour at most while it is read (the default, 5 minutes,
     * made Files wait for the provider on every visit after that); PollInterval: rclone's own default, written down
     * because the long cache counts on it where the provider has change notifications. */
    int r = snprintf(out, n, ",\"vfsOpt\":{\"CacheMode\":\"full\",\"CacheMaxAge\":3153600000000000000,\"CacheMaxSize\":-1,"
                     "\"WriteBack\":5000000000,\"DirCacheTime\":%lld,\"PollInterval\":%lld},\"mountOpt\":{\"AllowNonEmpty\":false}",
                     CLOUD_DIR_CACHE_S * 1000000000LL, CLOUD_POLL_S * 1000000000LL);
    return r < 0 || (size_t)r >= n ? -1 : 0;
}

unsigned long long cloud_seen_key(const char *id, unsigned gen, const char *rel) {
    unsigned long long h = 1469598103934665603ull;
    for (const char *s = id ? id : ""; *s; s++) h = (h ^ (unsigned char)*s) * 1099511628211ull;
    h = (h ^ 0xff) * 1099511628211ull;              /* a byte no name or path has: "a"+"b/c" isn't "ab"+"/c" */
    for (int i = 0; i < 4; i++) h = (h ^ ((gen >> (8 * i)) & 0xff)) * 1099511628211ull;
    for (const char *s = rel ? rel : ""; *s; s++) h = (h ^ (unsigned char)*s) * 1099511628211ull;
    return h;
}

long long cloud_seen_at(const CloudSeen *s, unsigned long long key) {
    for (int i = 0; i < s->n; i++) if (s->it[i].key == key) return s->it[i].at;
    return -1;
}

void cloud_seen_put(CloudSeen *s, unsigned long long key, long long now) {
    int old = 0;
    for (int i = 0; i < s->n; i++) {
        if (s->it[i].key == key) { s->it[i].at = now; return; }
        if (s->it[i].at < s->it[old].at) old = i;
    }
    if (s->n < CLOUD_SEEN_MAX) old = s->n++;
    s->it[old].key = key;
    s->it[old].at = now;
}

int cloud_browse_due(long long seen, long long now, int polls, int kept) {
    if (polls || kept || seen < 0) return 0;
    return now - seen >= CLOUD_STALE_S * 1000LL;
}

int cloud_ask_due(long long asked, long long now) { return asked < 0 || now - asked >= CLOUD_ASK_S * 1000LL; }

/* ---- options ---- */

int cloud_bw_rate(long up, long down, char *out, size_t n) {
    if (up < 0 || down < 0 || up > CLOUD_BW_MAX || down > CLOUD_BW_MAX) return -1;
    char a[24] = "off", b[24] = "off";
    if (up) snprintf(a, sizeof a, "%ldKi", up);
    if (down) snprintf(b, sizeof b, "%ldKi", down);
    int r = up || down ? snprintf(out, n, "%s:%s", a, b) : snprintf(out, n, "off");
    return r < 0 || (size_t)r >= n ? -1 : 0;
}

int cloud_expire(const char *e, char *arg, size_t n, long long *secs) {
    static const struct { const char *k, *v; long long s; } t[] = { { "1d", "1d", 86400 }, { "7d", "7d", 7 * 86400 }, { "30d", "30d", 30 * 86400 }, { "never", "", 0 } };
    for (size_t i = 0; e && i < sizeof t / sizeof t[0]; i++)
        if (!strcmp(e, t[i].k)) { snprintf(arg, n, "%s", t[i].v); *secs = t[i].s; return 0; }
    return -1;
}

/* ---- files on demand ---- */

static long long days_from_civil(int y, unsigned m, unsigned d) {
    y -= m <= 2;
    long long era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (long long)doe - 719468;
}

long long cloud_rfc3339(const char *s) {
    int Y, M, D, h, m, sec, n = 0;
    if (!s || sscanf(s, "%4d-%2d-%2dT%2d:%2d:%2d%n", &Y, &M, &D, &h, &m, &sec, &n) != 6 || n != 19) return -1;
    if (M < 1 || M > 12 || D < 1 || D > 31 || h > 23 || m > 59 || sec > 60) return -1;
    const char *p = s + 19;
    if (*p == '.') { p++; while (isdigit((unsigned char)*p)) p++; }
    long long off = 0;
    if (*p == 'Z') p++;
    else if (*p == '+' || *p == '-') {
        int oh, om;
        if (sscanf(p + 1, "%2d:%2d", &oh, &om) != 2) return -1;
        off = (oh * 3600 + om * 60) * (*p == '-' ? -1 : 1);
        p += 6;
    } else return -1;
    if (*p) return -1;
    return days_from_civil(Y, (unsigned)M, (unsigned)D) * 86400 + h * 3600 + m * 60 + sec - off;
}

int cloud_meta_parse(const char *json, size_t len, CloudMeta *m) {
    JDoc d;
    memset(m, 0, sizeof *m);
    if (json_parse(json, len, &d, NULL, 0)) return -1;
    int r = -1;
    const JVal *o = d.root;
    const JVal *sz = json_get(o, "Size");
    if (o->type == J_OBJ && sz && sz->type == J_NUM && sz->num >= 0) {
        m->size = (long long)sz->num;
        m->dirty = json_bool(o, "Dirty", 0);
        const char *at = json_str(o, "ATime");
        m->atime = at ? cloud_rfc3339(at) : -1;
        const char *fp = json_str(o, "Fingerprint");
        if (fp && strlen(fp) < sizeof m->fingerprint) memcpy(m->fingerprint, fp, strlen(fp) + 1);
        const JVal *rs = json_get(o, "Rs");
        r = 0;
        if (rs && rs->type == J_ARR)
            for (const JVal *x = rs->kid; x; x = x->next) {
                double s = json_num(x, "Size", -1);
                if (s < 0) { r = -1; break; }
                m->cached += (long long)s;
            }
        else if (rs && rs->type != J_NULL) r = -1;
        if (m->cached > m->size) m->cached = m->size;
    }
    json_free(&d);
    return r;
}

int cloud_unread(long long mtime, long long now) { return now >= mtime && now - mtime < 10 ? CLOUD_UNREAD_NOW : CLOUD_UNREAD_STUCK; }

const char *cloud_file_status(const CloudMeta *m, const CloudLive *l, double *pct) {
    *pct = -1;
    if (l->error) return "error";
    if (l->uploading) { *pct = l->up_pct; return "up"; }
    if (l->queued || (m && m->dirty) || l->unread == CLOUD_UNREAD_NOW) { *pct = 0; return "up"; }
    if (l->unread) return "error";
    if (l->downloading) { *pct = l->down_pct; return "down"; }
    int whole = m && m->cached >= m->size;
    if (whole) return l->kept ? "kept" : "here";
    /* #240: rclone keeps no copy of an empty file or an empty folder (no vfsMeta), so "none here" can't mean "still
     * coming" by itself: once the keeper's pass read the kept entry whole, it had nothing to bring */
    if (l->kept && !m && !l->busy) return "kept";
    if (l->kept) { *pct = m && m->size ? 100.0 * (double)m->cached / (double)m->size : 0; return "down"; }   /* still coming */
    return "cloud";
}

int cloud_evict_why(const CloudCand *c) {
    if (c->kept) return CE_KEPT;
    if (c->unread == CLOUD_UNREAD_STUCK && !c->queued) return CE_UNREAD;
    if (c->dirty || c->queued || c->unread) return CE_PENDING;
    if (c->open) return CE_OPEN;
    return CE_OK;
}

const char *cloud_skip_name(int why) { return why == CE_OPEN ? "open" : why == CE_PENDING ? "pending" : why == CE_KEPT ? "kept" : why == CE_UNREAD ? "unread" : ""; }

int cloud_evict_lru(const CloudCand *c, int n, long long need, int *pick) {
    int k = 0;
    long long got = 0;
    for (int i = 0; i < n; i++) if (cloud_evict_why(&c[i]) == CE_OK && c[i].bytes > 0) pick[k++] = i;
    /* insertion sort by last use, oldest first (a few thousand at most per pass) */
    for (int i = 1; i < k; i++) {
        int v = pick[i], j = i - 1;
        while (j >= 0 && c[pick[j]].atime > c[v].atime) { pick[j + 1] = pick[j]; j--; }
        pick[j + 1] = v;
    }
    int used = 0;
    while (used < k && got < need) got += c[pick[used++]].bytes;
    return used;
}

int cloud_upfree_step(int have_meta, const CloudCand *c, int sending, long long age_s) {
    if (!c || c->kept) return UF_DROP;                 /* kept here: it stays, as asked */
    if (!have_meta) return UF_DROP;                    /* nothing of it cached (an empty file, or already freed) */
    if (age_s > CLOUD_UPFREE_GIVEUP_S) return UF_DROP;
    if (c->dirty || c->queued || sending || c->open) return UF_WAIT;   /* changed again, waiting, going or in use */
    return UF_CHECK;
}

int cloud_upfree_verified(long long remote_size, long long meta_size, long long data_size, int dirty) {
    if (dirty || remote_size < 0 || meta_size < 0) return 0;
    if (remote_size != meta_size) return 0;            /* the cloud has another version (or a part): never */
    return data_size < 0 || data_size == meta_size;
}

/* "scheme://[user@]host[:port]/..." or "host[:port]" (S3 endpoints may come without a scheme) */
static int url_server(const char *u, char *h, size_t hn) {
    const char *p = strstr(u, "://");
    int https = 1;
    if (p) { https = !strncasecmp(u, "https", 5); p += 3; } else p = u;
    const char *end = p + strcspn(p, "/?#");
    const char *at = memchr(p, '@', (size_t)(end - p));
    if (at) p = at + 1;
    const char *hs = p, *he, *colon;
    if (*p == '[') {
        he = memchr(p, ']', (size_t)(end - p));
        if (!he) return 0;
        hs = p + 1;
        colon = he + 1 < end && he[1] == ':' ? he + 1 : NULL;
    } else { colon = memchr(p, ':', (size_t)(end - p)); he = colon ? colon : end; }
    size_t n = (size_t)(he - hs);
    if (!n || n >= hn) return 0;
    memcpy(h, hs, n);
    h[n] = 0;
    for (size_t i = 0; i < n; i++) h[i] = (char)tolower((unsigned char)h[i]);
    int port = https ? 443 : 80;
    if (colon) {
        char *e;
        long v = strtol(colon + 1, &e, 10);
        if (e == colon + 1 || e != end || v < 1 || v > 65535) { h[0] = 0; return 0; }
        port = (int)v;
    }
    return port;
}

int cloud_server_of(const char *type, const char *host, const char *port, const char *url, const char *endpoint,
                    const char *tls, char *h, size_t hn) {
    if (!h || !hn) return 0;
    h[0] = 0;
    if (!type) return 0;
    if (!strcmp(type, "webdav")) return url && url[0] ? url_server(url, h, hn) : 0;
    if (!strcmp(type, "s3")) return endpoint && endpoint[0] ? url_server(endpoint, h, hn) : 0;
    int def = !strcmp(type, "sftp") ? 22 : !strcmp(type, "smb") ? 445 : !strcmp(type, "ftp") ? (tls && !strcmp(tls, "true") ? 990 : 21) : 0;
    if (!def || !host || !host[0] || strlen(host) >= hn) return 0;
    for (const char *c = host; *c; c++) if ((unsigned char)*c <= ' ' || *c == '/' || *c == '@') return 0;
    const char *hs = host;
    size_t n = strlen(host);
    if (n > 2 && host[0] == '[' && host[n - 1] == ']') { hs++; n -= 2; }
    memcpy(h, hs, n);
    h[n] = 0;
    for (size_t i = 0; i < n; i++) h[i] = (char)tolower((unsigned char)h[i]);
    if (port && port[0]) {
        char *e;
        long v = strtol(port, &e, 10);
        if (*e || v < 1 || v > 65535) { h[0] = 0; return 0; }
        return (int)v;
    }
    return def;
}

/* What an iCloud Drive session holds, for the log: the trust token's length and the cookies' names, never a value
 * (rclone keeps the cookies as "name=value; name=value"). Shown when it changes, to tell a session that wasn't kept from
 * one the provider refuses. */
void cloud_session_summary(const char *trust, const char *cookies, char *out, size_t n) {
    if (!out || !n) return;
    size_t o = (size_t)snprintf(out, n, "trust token %zu chars; cookies:", trust ? strlen(trust) : 0);
    int names = 0;
    for (const char *p = cookies ? cookies : ""; *p && o < n; ) {
        while (*p == ' ' || *p == ';') p++;
        const char *q = p;
        while (*q && *q != '=' && *q != ';') q++;
        size_t l = (size_t)(q - p);
        int ok = l > 0 && l <= 48;
        for (size_t i = 0; ok && i < l; i++) ok = (p[i] >= 'A' && p[i] <= 'Z') || (p[i] >= 'a' && p[i] <= 'z') || (p[i] >= '0' && p[i] <= '9') || p[i] == '-' || p[i] == '_';
        if (ok && names < 16) { o += (size_t)snprintf(out + o, o < n ? n - o : 0, " %.*s", (int)l, p); names++; }
        while (*q && *q != ';') q++;
        p = q;
    }
    if (!names && o < n) snprintf(out + o, n - o, " none");
}

/* ---- on and off ---- */

int cloud_busy(int queued, int open, int moving) { return queued > 0 || open > 0 || moving > 0; }

int cloud_switch(int disabled, int waiting, int on, int how, int busy) {
    if (on) return disabled || waiting ? CS_ON : CS_NOTHING;          /* on also cancels a wait to turn off */
    if (disabled) return CS_NOTHING;
    if (!busy || how == CS_FORCE) return CS_OFF;
    if (how == CS_WAIT_IDLE) return waiting ? CS_NOTHING : CS_WAIT;
    return CS_BUSY;
}

int cloud_off_due(int waiting, int busy) { return waiting && !busy; }

const char *cloud_auto_off(const char *type, const char *err, int starting) {
    if (!starting || !type || !err || strcmp(type, "iclouddrive") || strcmp(err, "cloud.signInAgain")) return NULL;
    return CLOUD_OFF_SIGNIN;
}

const char *cloud_off_reason(const char *saved) {
    return saved && !strcmp(saved, CLOUD_OFF_SIGNIN) ? CLOUD_OFF_SIGNIN : saved && !strcmp(saved, CLOUD_OFF_PARENT) ? CLOUD_OFF_PARENT : "";
}

int cloud_cancel_due(int held, int uploading, long long last_ms, long long now_ms) {
    return held && uploading && (!last_ms || now_ms - last_ms >= CLOUD_CANCEL_AGAIN_MS || now_ms < last_ms);
}

int cloud_bring_up_ok(int own_pause, int any_pause, int failed) { return !own_pause && !(any_pause && failed); }

int cloud_poll_body(const char *id, int off, char *out, size_t n) {
    if (!id || !id[0] || strlen(id) > 15) return -1;
    for (const char *s = id; *s; s++) if (!isalnum((unsigned char)*s)) return -1;
    int r = snprintf(out, n, "{\"fs\":\"%s:\",\"interval\":\"%ds\"}", id, off ? 0 : CLOUD_POLL_S);
    return r < 0 || (size_t)r >= n ? -1 : 0;
}

/* ---- Encrypted folders (docs/design/CLOUD-ENCRYPTION.md) ---- */

int cloud_crypt_key_text(const unsigned char *bytes, size_t nb, char *out, size_t n) {
    static const char A[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
    if (!bytes || !out || !n) return -1;
    size_t chars = (nb * 8 + 4) / 5, need = chars + (chars ? (chars - 1) / 4 : 0) + 1, o = 0;
    if (need > n) { out[0] = 0; return -1; }
    unsigned acc = 0;
    int bits = 0;
    size_t c = 0, i = 0;
    while (c < chars) {
        if (bits < 5) { acc = (acc << 8) | (i < nb ? bytes[i] : 0); i++; bits += 8; }
        unsigned v = (acc >> (bits - 5)) & 31;
        bits -= 5;
        if (c && c % 4 == 0) out[o++] = '-';
        out[o++] = A[v];
        c++;
    }
    out[o] = 0;
    acc = 0;
    return 0;
}

int cloud_crypt_names_ok(const char *v) { return v && (!strcmp(v, "standard") || !strcmp(v, "obfuscate") || !strcmp(v, "off")); }
int cloud_crypt_encoding_ok(const char *v) { return v && (!strcmp(v, "base32") || !strcmp(v, "base64") || !strcmp(v, "base32768")); }

const char *cloud_crypt_encoding_for(const char *type) {
    static const char *const sensitive[] = { "s3", "b2", "swift", "azureblob", "azurefiles", "google cloud storage", "webdav", "sftp",
                                             "ftp", "storj", "oracleobjectstorage", "qingstor", "sia", "seafile", "koofr", NULL };
    static const char *const utf16[] = { "onedrive", "box", NULL };
    for (int i = 0; type && utf16[i]; i++) if (!strcmp(type, utf16[i])) return "base32768";
    for (int i = 0; type && sensitive[i]; i++) if (!strcmp(type, sensitive[i])) return "base64";
    return "base32";
}

size_t cloud_crypt_name_len(const char *enc, size_t n) {
    size_t padded = (n / 16 + 1) * 16;
    if (enc && !strcmp(enc, "base64")) return (padded * 4 + 2) / 3;
    if (enc && !strcmp(enc, "base32768")) return (padded * 8 + 14) / 15 * 3;
    return (padded * 8 + 4) / 5;
}

size_t cloud_crypt_name_max(const char *enc, size_t limit) {
    size_t best = 0;
    for (size_t n = 1; n <= 4096; n++) {
        if (cloud_crypt_name_len(enc, n) > limit) break;
        best = n;
    }
    return best;
}

int cloud_crypt_pass_ok(const char *p) {
    if (!p || !text_ok(p, CLOUD_CRYPT_PASS_MAX)) return 0;
    size_t chars = 0;
    for (const unsigned char *q = (const unsigned char *)p; *q; q++) if ((*q & 0xc0) != 0x80) chars++;
    return chars >= CLOUD_CRYPT_PASS_MIN;
}

int cloud_crypt_magic_ok(const unsigned char *b, size_t n) { return b && n >= 8 && !memcmp(b, CLOUD_CRYPT_MAGIC, 8); }

int cloud_crypt_classify(int entries, int files, int magic) {
    if (entries <= 0) return CLOUD_CRYPT_NEW;
    if (files > 0 && magic == files) return CLOUD_CRYPT_EXISTING;
    return CLOUD_CRYPT_PLAIN;
}

int cloud_crypt_remote(const char *remote, char *id, size_t idn, char *folder, size_t fn) {
    if (!remote || idn < 10) return -1;
    const char *c = strchr(remote, ':');
    if (!c || c - remote != 9 || remote[0] != 'c') return -1;
    for (int i = 1; i < 9; i++) if (!((remote[i] >= '0' && remote[i] <= '9') || (remote[i] >= 'a' && remote[i] <= 'f'))) return -1;
    if (!c[1] || !cloud_rel_ok(c + 1) || strlen(c + 1) >= fn) return -1;
    memcpy(id, remote, 9);
    id[9] = 0;
    snprintf(folder, fn, "%s", c + 1);
    return 0;
}

/* a label from JS: short, printable, else the English one */
static const char *kit_label(const JVal *o, const char *k, const char *def) {
    const char *v = o ? json_str(o, k) : NULL;
    return v && v[0] && text_ok(v, 600) ? v : def;
}

/* a value lord-server gives: printable text or "" (nothing in the kit may break its lines) */
static const char *kit_val(const char *v) { return v && text_ok(v, 1024) ? v : ""; }

/* one shell word, whatever it holds: in single quotes, a quote as '\'' (the kit's command is pasted into a shell) */
static void kit_shq(JBuf *b, const char *s) {
    jb_raw(b, "'");
    for (const char *q = s; *q; ) {
        const char *e = strchr(q, '\'');
        size_t n = e ? (size_t)(e - q) : strlen(q);
        if (n) jb_rawn(b, q, n);
        if (!e) break;
        jb_raw(b, "'\\''");
        q = e + 1;
    }
    jb_raw(b, "'");
}

/* rclone's obscured form is base64url: anything else isn't one, and is never written */
static int obscured_ok(const char *v) {
    size_t n = v ? strlen(v) : 0;
    if (!n || n > 1024) return 0;
    for (const char *q = v; *q; q++) if (!isalnum((unsigned char)*q) && *q != '-' && *q != '_' && *q != '=') return 0;
    return 1;
}

char *cloud_kit_text(const CloudKit *k, const char *labels_json) {
    if (!k) return NULL;
    JDoc d;
    int have = labels_json && !json_parse(labels_json, strlen(labels_json), &d, NULL, 0) && d.root && d.root->type == J_OBJ;
    const JVal *L = have ? d.root : NULL;
    const char *names = cloud_crypt_names_ok(k->names) ? k->names : "standard";
    const char *enc = cloud_crypt_encoding_ok(k->encoding) ? k->encoding : "base32";
    const char *dirs = strcmp(names, "off") ? "true" : "false";
    const char *pass = k->pass && k->pass[0] && text_ok(k->pass, CLOUD_CRYPT_PASS_MAX) ? k->pass : NULL;
    const char *salt = k->salt && text_ok(k->salt, CLOUD_CRYPT_PASS_MAX) ? k->salt : NULL;
    const char *opass = obscured_ok(k->opass) ? k->opass : NULL;
    const char *osalt = obscured_ok(k->osalt) ? k->osalt : NULL;
    /* the folder goes into a shell command and an rclone.conf line: a folder that isn't one of the account's (a line
     * break, a control character, "..", an absolute path) makes no kit at all */
    if (!k->folder || !k->folder[0] || !cloud_rel_ok(k->folder)) { if (have) json_free(&d); return NULL; }
    /* rclone.conf drops a value's trailing white space, so such a folder's section would name another folder: no kit
     * (cloud_crypt_draft refuses such a folder too) */
    if (isspace((unsigned char)k->folder[strlen(k->folder) - 1])) { if (have) json_free(&d); return NULL; }
    JBuf b;
    jb_init(&b);
    jb_printf(&b, "LordOS Cloud — %s: \"%s\"\n", kit_label(L, "title", "recovery kit for the encrypted folder"), kit_val(k->name));
    jb_printf(&b, "%s %s · %s\n", kit_label(L, "made", "Made on"), kit_val(k->date), kit_val(k->made_on));
    jb_printf(&b, "\n%s\n\n", kit_label(L, "warning", "Whoever has this file can read the folder. Keep it on paper or a USB stick, not in a cloud folder."));
    jb_printf(&b, "%s: %s › %s   (%s)\n", kit_label(L, "stored", "Stored in"), kit_val(k->parent), kit_val(k->folder), kit_val(k->provider));
    jb_printf(&b, "%s: filename_encryption=%s, directory_name_encryption=%s, filename_encoding=%s\n", kit_label(L, "names", "Names"), names, dirs, enc);
    if (pass) {
        jb_printf(&b, "%s: %s\n", kit_label(L, "password", "Password"), pass);
        jb_printf(&b, "%s: %s\n", kit_label(L, "salt", "Salt"), salt && salt[0] ? salt : "-");
        jb_printf(&b, "\n%s\n", kit_label(L, "plain", "With rclone on any computer, add the provider as a remote named \"provider\", then run:"));
        /* every value that isn't one of the closed option words is one single-quoted shell word: the folder (chosen in
         * the sheet, or a name that came from the provider), the passphrase and the salt */
        JBuf w;
        jb_init(&w);
        jb_raw(&w, "remote=provider:");
        jb_raw(&w, k->folder);
        jb_raw(&b, "  rclone config create lordos-crypt crypt ");
        if (!w.oom) kit_shq(&b, w.p); else b.oom = 1;
        jb_free(&w);
        jb_printf(&b, " filename_encryption=%s directory_name_encryption=%s filename_encoding=%s", names, dirs, enc);
        jb_raw(&b, " password=");
        kit_shq(&b, pass);
        if (salt && salt[0]) { jb_raw(&b, " password2="); kit_shq(&b, salt); }
        jb_raw(&b, " --obscure\n");
    }
    if (opass) {
        jb_printf(&b, "\n%s\n", kit_label(L, "conf", "Or paste this section into rclone.conf (the passwords below are rclone's obscured form):"));
        jb_printf(&b, "[lordos-crypt]\ntype = crypt\nremote = provider:%s\nfilename_encryption = %s\ndirectory_name_encryption = %s\nfilename_encoding = %s\npassword = %s\n",
                  k->folder, names, dirs, enc, opass);
        if (osalt) jb_printf(&b, "password2 = %s\n", osalt);
        if (!pass) jb_printf(&b, "\n%s\n", kit_label(L, "reveal", "\"rclone reveal <password>\" shows the password itself."));
    }
    jb_printf(&b, "\n%s\n", kit_label(L, "keep", "If this kit and the key are lost, the files in this folder are gone for good."));
    /* for Import Encrypted Folder… on another computer: which kind of account the folder is in (one of ours, plain) */
    if (k->kind && k->kind[0] && strlen(k->kind) < 24 && text_ok(k->kind, 23)) jb_printf(&b, "\nLordOS-Kit: 1; provider: %s\n", k->kind);
    if (have) json_free(&d);
    if (b.oom || b.n > CLOUD_KIT_MAX) { if (b.p) explicit_bzero(b.p, b.n); jb_free(&b); return NULL; }
    return b.p;
}

const char *cloud_person_gate(int hands_injecting) { return hands_injecting ? "cloud.personOnly" : NULL; }

/* ---- #297: on battery, and why an account is paused ---- */

static int pw_read(const char *dir, const char *dev, const char *attr, char *out, size_t n) {
    char p[512];
    if ((size_t)snprintf(p, sizeof p, "%s/%s/%s", dir, dev, attr) >= sizeof p) return -1;
    FILE *f = fopen(p, "re");
    if (!f) return -1;
    size_t k = fread(out, 1, n - 1, f);
    fclose(f);
    out[k] = 0;
    out[strcspn(out, "\n")] = 0;
    return 0;
}

int cloud_power_on_battery(const char *dir) {
    DIR *d = dir ? opendir(dir) : NULL;
    if (!d) return 0;
    int dis = 0, power = 0;
    for (struct dirent *e; (e = readdir(d)); ) {
        if (e->d_name[0] == '.') continue;
        char type[32], v[32];
        if (pw_read(dir, e->d_name, "type", type, sizeof type)) continue;
        if (!pw_read(dir, e->d_name, "scope", v, sizeof v) && !strcmp(v, "Device")) continue;
        if (!strcmp(type, "Battery")) {
            if (pw_read(dir, e->d_name, "status", v, sizeof v)) continue;
            if (!strcmp(v, "Discharging")) dis = 1;
            else if (!strcmp(v, "Charging") || !strcmp(v, "Full")) power = 1;
        } else if (!strcmp(type, "Mains") || !strcmp(type, "USB") || !strcmp(type, "USB_C")) {
            if (!pw_read(dir, e->d_name, "online", v, sizeof v) && !strcmp(v, "1")) power = 1;
        }
    }
    closedir(d);
    return dis && !power;
}

const char *cloud_pause_reason(int own, int all, int batt_opt, int on_batt) {
    return own ? "self" : all ? "all" : batt_opt && on_batt ? "battery" : "";
}

/* ---- reading a recovery kit back (phase 2) ---- */

void cloud_kit_wipe(CloudKitParsed *o) { if (o) explicit_bzero(o, sizeof *o); }

static int kit_bare(unsigned char c) { return isalnum(c) || c == '_' || c == '=' || c == ':' || c == '.' || c == '/' || c == '-'; }

/* one shell word as cloud_kit_text writes them: bare characters, '…' and \' only. *p advances past it and one space.
 * -1: anything else (a $, `, ;, |, &, (, ), ", a tab, an unclosed quote…): never guessed at */
static int kit_word(const char **p, const char *end, char *out, size_t on) {
    size_t o = 0;
    const char *q = *p;
    if (q >= end || *q == ' ') return -1;
    while (q < end && *q != ' ') {
        if (*q == '\'') {
            q++;
            while (q < end && *q != '\'') { if (o + 1 >= on) return -1; out[o++] = *q++; }
            if (q >= end) return -1;
            q++;
        } else if (*q == '\\' && q + 1 < end && q[1] == '\'') {
            if (o + 1 >= on) return -1;
            out[o++] = '\'';
            q += 2;
        } else if (kit_bare((unsigned char)*q)) {
            if (o + 1 >= on) return -1;
            out[o++] = *q++;
        } else return -1;
    }
    out[o] = 0;
    if (q < end) q++;                         /* the one space between words */
    if (q < end && *q == ' ') return -1;      /* never two */
    *p = q;
    return 0;
}

static int kit_folder_of(const char *remote, char *folder, size_t fn) {
    if (strncmp(remote, "provider:", 9)) return -1;
    const char *f = remote + 9;
    size_t l = strlen(f);
    if (!l || l >= fn || !cloud_rel_ok(f) || isspace((unsigned char)f[l - 1])) return -1;
    memcpy(folder, f, l + 1);
    return 0;
}

typedef struct { char folder[CLOUD_REL_MAX + 1], names[12], enc[12], dirs[8]; int have; } KitOpts;

/* one option of either form; 0 taken, 1 not an option key, -1 bad or twice */
static int kit_opt(KitOpts *k, const char *key, const char *v, unsigned *seen) {
    static const char *const keys[] = { "remote", "filename_encryption", "directory_name_encryption", "filename_encoding" };
    for (unsigned i = 0; i < 4; i++) {
        if (strcmp(key, keys[i])) continue;
        if (*seen & (1u << i)) return -1;
        *seen |= 1u << i;
        if (i == 0) return kit_folder_of(v, k->folder, sizeof k->folder);
        if (i == 1) { if (!cloud_crypt_names_ok(v)) return -1; snprintf(k->names, sizeof k->names, "%s", v); return 0; }
        if (i == 2) { if (strcmp(v, "true") && strcmp(v, "false")) return -1; snprintf(k->dirs, sizeof k->dirs, "%s", v); return 0; }
        if (!cloud_crypt_encoding_ok(v)) return -1;
        snprintf(k->enc, sizeof k->enc, "%s", v);
        return 0;
    }
    return 1;
}

/* the options of one form are complete and agree: remote and filename_encryption given, the rest defaulted as rclone does */
static int kit_opts_done(KitOpts *k, unsigned seen) {
    if (!(seen & 1) || !(seen & 2)) return -1;
    if (!(seen & 8)) snprintf(k->enc, sizeof k->enc, "base32");
    const char *want = strcmp(k->names, "off") ? "true" : "false";
    if (!(seen & 4)) snprintf(k->dirs, sizeof k->dirs, "%s", want);
    if (strcmp(k->dirs, want)) return -1;     /* LordOS writes directory names as the file names: anything else isn't ours */
    k->have = 1;
    return 0;
}

int cloud_kit_parse(const char *text, size_t n, CloudKitParsed *o, const char **err) {
    static const char CMD[] = "  rclone config create lordos-crypt crypt ";
    static const char FIRST[] = "LordOS Cloud \xe2\x80\x94 ";
    const char *e_bad = "cloud.kitBad";
    *err = e_bad;
    memset(o, 0, sizeof *o);
    if (!text) return -1;
    if (n > CLOUD_KIT_MAX) { *err = "cloud.kitTooBig"; return -1; }
    if (memchr(text, 0, n)) return -1;
    KitOpts c = { 0 }, f = { 0 };
    unsigned cseen = 0, fseen = 0;
    int in_sec = 0, cmd_lines = 0, sec_lines = 0, sec_type = 0, sec_pw = 0, sec_pw2 = 0, line_no = 0, have_kind = 0;
    char *line = malloc(n + 1), *word = malloc(CLOUD_REL_MAX + 64);
    if (!line || !word) { free(line); free(word); *err = "cloud.failed"; return -1; }
    int bad = 0;
    for (const char *p = text, *end = text + n; p < end && !bad; ) {
        const char *nl = memchr(p, '\n', (size_t)(end - p));
        const char *le = nl ? nl : end;
        size_t l = (size_t)(le - p);
        if (l && p[l - 1] == '\r') l--;                       /* CRLF */
        memcpy(line, p, l);
        line[l] = 0;
        p = nl ? nl + 1 : end;
        line_no++;
        if (memchr(line, '\r', l) || !text_ok(line, CLOUD_KIT_MAX)) { bad = 1; break; }   /* a lone CR, a control character */
        if (line_no == 1) {
            if (strncmp(line, FIRST, sizeof FIRST - 1)) { bad = 1; break; }
            /* the name in Files: the last "…" of the first line, if it is a name */
            size_t ll = strlen(line);
            if (ll >= 2 && line[ll - 1] == '"') {
                const char *q = line + ll - 2;
                while (q > line && *q != '"') q--;
                if (*q == '"' && (size_t)(line + ll - 1 - (q + 1)) <= CLOUD_NAME_MAX) {
                    char nm[CLOUD_NAME_MAX + 1];
                    size_t nl2 = (size_t)(line + ll - 1 - (q + 1));
                    memcpy(nm, q + 1, nl2);
                    nm[nl2] = 0;
                    if (cloud_name_ok(nm)) snprintf(o->name, sizeof o->name, "%s", nm);
                }
            }
            continue;
        }
        if (in_sec) {
            if (!line[0]) { in_sec = 0; continue; }
            char *eq = strstr(line, " = ");
            if (!eq || eq == line) { bad = 1; break; }
            *eq = 0;
            const char *key = line, *v = eq + 3;
            if (!v[0]) { bad = 1; break; }
            if (!strcmp(key, "type")) { if (sec_type++ || strcmp(v, "crypt")) bad = 1; continue; }
            if (!strcmp(key, "password") || !strcmp(key, "password2")) {
                int two = key[8] == '2';
                if ((two ? sec_pw2++ : sec_pw++) || strlen(v) >= sizeof o->opass) { bad = 1; break; }
                for (const char *q = v; *q; q++) if (!isalnum((unsigned char)*q) && *q != '-' && *q != '_' && *q != '=') bad = 1;
                if (!bad) snprintf(two ? o->osalt : o->opass, sizeof o->opass, "%s", v);
                continue;
            }
            if (kit_opt(&f, key, v, &fseen)) { bad = 1; break; }   /* 1: a key that isn't ours, -1: a bad value */
            continue;
        }
        if (line[0] == '[') {
            if (strcmp(line, "[lordos-crypt]") || sec_lines++) { bad = 1; break; }
            in_sec = 1;
            continue;
        }
        if (!strncmp(line, "LordOS-Kit:", 11)) {
            static const char K[] = "LordOS-Kit: 1; provider: ";
            const char *v = line + sizeof K - 1;
            if (have_kind++ || strncmp(line, K, sizeof K - 1) || !v[0] || strlen(v) >= sizeof o->kind) { bad = 1; break; }
            for (const char *q = v; *q; q++) if (!(islower((unsigned char)*q) || isdigit((unsigned char)*q) || *q == ' ' || *q == '-' || *q == '_')) bad = 1;
            if (!bad) snprintf(o->kind, sizeof o->kind, "%s", v);
            continue;
        }
        if (!strncmp(line, "  rclone", 8) || !strncmp(line, "rclone config", 13)) {
            if (strncmp(line, CMD, sizeof CMD - 1) || cmd_lines++) { bad = 1; break; }
            const char *q = line + sizeof CMD - 1, *qe = line + strlen(line);
            int obscure_seen = 0, pw = 0, pw2 = 0;
            while (q < qe && !bad) {
                if (obscure_seen) { bad = 1; break; }            /* --obscure is the last word */
                if (kit_word(&q, qe, word, CLOUD_REL_MAX + 64)) { bad = 1; break; }
                if (!strcmp(word, "--obscure")) { obscure_seen = 1; continue; }
                char *eq = strchr(word, '=');
                if (!eq) { bad = 1; break; }
                *eq = 0;
                const char *v = eq + 1;
                if (!strcmp(word, "password") || !strcmp(word, "password2")) {
                    int two = word[8] == '2';
                    if ((two ? pw2++ : pw++) || !v[0] || strlen(v) > CLOUD_CRYPT_PASS_MAX || !text_ok(v, CLOUD_CRYPT_PASS_MAX)) { bad = 1; break; }
                    snprintf(two ? o->salt : o->pass, sizeof o->pass, "%s", v);
                    continue;
                }
                if (kit_opt(&c, word, v, &cseen)) bad = 1;
            }
            if (!bad && (!obscure_seen || !pw)) bad = 1;
            explicit_bzero(word, CLOUD_REL_MAX + 64);
            continue;
        }
        /* prose in the person's language: ignored */
    }
    explicit_bzero(line, n + 1);
    free(line);
    free(word);
    if (!bad && cmd_lines && kit_opts_done(&c, cseen)) bad = 1;
    if (!bad && sec_lines && (kit_opts_done(&f, fseen) || !sec_type || !sec_pw)) bad = 1;
    if (!bad && !c.have && !f.have) bad = 1;
    if (!bad && c.have && f.have && (strcmp(c.folder, f.folder) || strcmp(c.names, f.names) || strcmp(c.enc, f.enc))) bad = 1;
    if (bad) { cloud_kit_wipe(o); *err = e_bad; return -1; }
    const KitOpts *k = c.have ? &c : &f;
    snprintf(o->folder, sizeof o->folder, "%s", k->folder);
    snprintf(o->names, sizeof o->names, "%s", k->names);
    snprintf(o->enc, sizeof o->enc, "%s", k->enc);
    if (!c.have) { o->pass[0] = o->salt[0] = 0; }               /* the plain key only from the command */
    *err = NULL;
    return 0;
}
