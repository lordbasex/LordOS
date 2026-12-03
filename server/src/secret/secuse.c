/* secuse.c — see secuse.h. */
#include "secuse.h"

#include <stdio.h>
#include <string.h>

typedef struct { char *out; size_t cap, n; int bad; } Out;

static void put(Out *o, const char *s, size_t n) {
    if (o->bad || n > o->cap - o->n) { o->bad = 1; return; }
    memcpy(o->out + o->n, s, n);
    o->n += n;
}
static void puts_(Out *o, const char *s) { put(o, s, strlen(s)); }
/* one line of a request: nothing in it may end the line or the argument */
static void line(Out *o, const char *s, size_t n) {
    if (memchr(s, '\n', n) || memchr(s, '\r', n) || memchr(s, 0, n)) { o->bad = 1; return; }
    put(o, s, n);
}
static int done(const Out *o) { return o->bad ? -1 : (int)o->n; }
/* the inside of a JSON string: ", \ and control characters escaped; the bytes above 0x7f as they are (UTF-8) */
static void jtext(Out *o, const char *s, size_t n) {
    for (size_t i = 0; i < n; i++) {
        unsigned char ch = (unsigned char)s[i];
        if (ch == '"' || ch == '\\') { char e[2] = { '\\', (char)ch }; put(o, e, 2); }
        else if (ch < 0x20 || ch == 0x7f) { char e[8]; snprintf(e, sizeof e, "\\u%04x", ch); put(o, e, 6); }
        else put(o, (const char *)&ch, 1);
    }
}

int secuse_user_passwd(char *out, size_t cap, const char *name, const char *pass, size_t pass_n, const char *cur, size_t cur_n) {
    Out o = { out, cap, 0, 0 };
    if (!out || !name || !name[0] || !pass || !pass_n || (!cur && cur_n)) return -1;
    line(&o, name, strlen(name));
    put(&o, "\n", 1);
    line(&o, pass, pass_n);
    put(&o, "\n", 1);
    if (cur_n) line(&o, cur, cur_n);
    return done(&o);
}

int secuse_user_add(char *out, size_t cap, const char *name, const char *full, const char *pass, size_t pass_n, int admin) {
    Out o = { out, cap, 0, 0 };
    if (!out || !name || !name[0] || !full || !pass || !pass_n) return -1;
    line(&o, name, strlen(name));
    put(&o, "\n", 1);
    line(&o, full, strlen(full));
    put(&o, "\n", 1);
    line(&o, pass, pass_n);
    put(&o, admin ? "\n1" : "\n0", 2);
    return done(&o);
}

int secuse_keyring_unlock(char *out, size_t cap, const char *pass, size_t pass_n) {
    Out o = { out, cap, 0, 0 };
    if (!out || !pass || !pass_n) return -1;
    puts_(&o, "{\"op\":\"unlock\",\"v\":\"login\",\"method\":\"session\",\"password\":\"");
    jtext(&o, pass, pass_n);
    puts_(&o, "\"}");
    return done(&o);
}

int secuse_lines(char *out, size_t cap, const char *const *part, const size_t *bytes, int n) {
    Out o = { out, cap, 0, 0 };
    if (!out || !part || !bytes || n < 1 || n > SECUSE_PARTS) return -1;
    for (int i = 0; i < n; i++) {
        if (!part[i] && bytes[i]) return -1;
        if (i) put(&o, "\n", 1);
        if (bytes[i]) line(&o, part[i], bytes[i]);
    }
    return done(&o);
}

int secuse_ice(char *out, size_t cap, const char *lines, const char *pass, size_t pass_n) {
    Out o = { out, cap, 0, 0 };
    if (!out || !lines || !lines[0] || !pass || !pass_n || strchr(lines, '\r')) return -1;
    for (const char *p = lines; p; p = strchr(p, '\n'), p = p ? p + 1 : NULL)
        if (!strncmp(p, "turn_pass=", 10)) return -1;
    size_t n = strlen(lines);
    while (n && lines[n - 1] == '\n') n--;      /* the password's line follows the last one */
    if (!n) return -1;
    put(&o, lines, n);
    puts_(&o, "\nturn_pass=");
    line(&o, pass, pass_n);
    return done(&o);
}

/* " and \ escaped, a control character refused: all lord-sessiond's reader of the login request understands */
static void plain_text(Out *o, const char *s, size_t n) {
    for (size_t i = 0; i < n; i++) {
        unsigned char ch = (unsigned char)s[i];
        if (ch < 0x20 || ch == 0x7f) { o->bad = 1; return; }
        if (ch == '"' || ch == '\\') put(o, "\\", 1);
        put(o, (const char *)&ch, 1);
    }
}

int secuse_greeter_login(char *out, size_t cap, const char *user, const char *pass, size_t pass_n) {
    Out o = { out, cap, 0, 0 };
    if (!out || !user || !user[0] || (!pass && pass_n)) return -1;
    puts_(&o, "{\"t\":\"login\",\"user\":\"");
    plain_text(&o, user, strlen(user));
    puts_(&o, "\",\"pass\":\"");
    if (pass_n) plain_text(&o, pass, pass_n);
    puts_(&o, "\"}");
    return done(&o);
}

/* Is `job` one JSON object with no member `name` of its own (name_n 0: any object)? Only its shape is looked at (strings, nesting): what
 * it means is the root side's to check, as ever. 1 yes; *body is what follows its '{', *body_n up to and with its '}' */
static int job_takes(const char *job, size_t n, const char *name, size_t name_n, const char **body, size_t *body_n) {
    size_t i = 0;
    while (n && (job[n - 1] == ' ' || job[n - 1] == '\n' || job[n - 1] == '\t' || job[n - 1] == '\r')) n--;
    while (i < n && (job[i] == ' ' || job[i] == '\n' || job[i] == '\t' || job[i] == '\r')) i++;
    if (n - i < 2 || job[i] != '{' || job[n - 1] != '}' || memchr(job, 0, n)) return 0;
    *body = job + i + 1;
    *body_n = n - i - 1;
    int depth = 0, key = 0;                 /* key: the next string at depth 1 is a member's name */
    for (; i < n; i++) {
        char ch = job[i];
        if (ch == '"') {
            size_t s = ++i;
            int esc = 0;
            for (; i < n && job[i] != '"'; i++) if (job[i] == '\\') { esc = 1; if (++i >= n) return 0; }
            if (i >= n) return 0;
            if (depth == 1 && key) {
                if (esc || (name_n && i - s == name_n && !memcmp(job + s, name, name_n))) return 0;
                key = 0;
            }
        } else if (ch == '{' || ch == '[') { if (++depth == 1) key = 1; if (depth > 16) return 0; }
        else if (ch == '}' || ch == ']') { if (--depth < 0 || (depth == 0 && i != n - 1)) return 0; }
        else if (ch == ',' && depth == 1) key = 1;
    }
    return depth == 0;
}

int secuse_install_job(char *out, size_t cap, const char *job, size_t job_n, const char *pass, size_t pass_n) {
    Out o = { out, cap, 0, 0 };
    const char *body = NULL;
    size_t body_n = 0;
    if (!out || !job || !pass || !pass_n || !job_takes(job, job_n, "password", 8, &body, &body_n)) return -1;
    size_t k = 0;                           /* an object with no member of its own: no comma after ours */
    while (k < body_n && (body[k] == ' ' || body[k] == '\n' || body[k] == '\t' || body[k] == '\r')) k++;
    puts_(&o, "{\"password\":\"");
    jtext(&o, pass, pass_n);
    puts_(&o, body[k] == '}' ? "\"" : "\",");
    put(&o, body, body_n);
    return done(&o);
}

int secuse_strength(char *out, size_t cap, const char *pass, size_t pass_n) {
    Out o = { out, cap, 0, 0 };
    if (!out || !pass || !pass_n) return -1;
    puts_(&o, "{\"op\":\"strength\",\"password\":\"");
    jtext(&o, pass, pass_n);
    puts_(&o, "\"}");
    return done(&o);
}

int secuse_sftp_root(char *out, size_t cap, int sid, const char *pass, size_t pass_n) {
    Out o = { out, cap, 0, 0 };
    char head[64];
    if (!out || !pass || !pass_n || sid < 0) return -1;
    snprintf(head, sizeof head, "{\"op\":\"open\",\"sid\":%d,\"root\":true,\"password\":\"", sid);
    puts_(&o, head);
    jtext(&o, pass, pass_n);
    puts_(&o, "\"}");
    return done(&o);
}

/* ---- stage 3 ---- */

int secuse_json_member(char *out, size_t cap, const char *obj, size_t obj_n, const char *name, const char *val, size_t val_n) {
    Out o = { out, cap, 0, 0 };
    const char *body = NULL;
    size_t body_n = 0, nl = name ? strlen(name) : 0;
    if (!out || !obj || !nl || !val || !val_n || !job_takes(obj, obj_n, name, nl, &body, &body_n)) return -1;
    for (size_t i = 0; i < nl; i++) if (!((name[i] >= 'a' && name[i] <= 'z') || (name[i] >= 'A' && name[i] <= 'Z'))) return -1;
    size_t k = 0;
    while (k < body_n && (body[k] == ' ' || body[k] == '\n' || body[k] == '\t' || body[k] == '\r')) k++;
    puts_(&o, "{\"");
    puts_(&o, name);
    puts_(&o, "\":\"");
    jtext(&o, val, val_n);
    puts_(&o, body[k] == '}' ? "\"" : "\",");
    put(&o, body, body_n);
    return done(&o);
}

static int vpn_secret(const char *k, size_t n) {
    return (n == 8 && !memcmp(k, "password", 8)) || (n == 3 && !memcmp(k, "psk", 3)) || (n == 12 && !memcmp(k, "key-password", 12));
}
int secuse_vpn_config(char *out, size_t cap, const char *head, const char *lines, const char *const *key, const char *const *val, const size_t *val_n, int n) {
    Out o = { out, cap, 0, 0 };
    int used[4] = { 0 };
    if (!out || !head || !head[0] || !lines || n < 0 || n > 3 || (n && (!key || !val || !val_n)) || strchr(head, '\r') || strchr(lines, '\r')) return -1;
    for (int i = 0; i < n; i++) {
        if (!key[i] || !vpn_secret(key[i], strlen(key[i])) || (!val[i] && val_n[i])) return -1;
        for (int j = 0; j < i; j++) if (!strcmp(key[i], key[j])) return -1;
    }
    puts_(&o, head);
    put(&o, "\n", 1);                       /* head, a line end, then the lines joined by line ends: `${type}\n${name}\n${config}` */
    int first = 1;
    for (const char *p = lines; *p; ) {
        const char *e = strchr(p, '\n');
        size_t ll = e ? (size_t)(e - p) : strlen(p);
        int f = -1, mark = ll > 1 && p[ll - 1] == '=' && vpn_secret(p, ll - 1);        /* "<key>=": a secret's place */
        for (int i = 0; mark && i < n; i++) if (strlen(key[i]) == ll - 1 && !memcmp(key[i], p, ll - 1)) f = i;
        if (mark && (f < 0 || used[f])) return -1;          /* a place with no field for it, or the same place twice */
        if (mark) {
            const char *v = val[f];
            size_t vn = val_n[f];
            used[f] = 1;
            /* trimmed as configLines trims a value: the spaces around it (a field holds no other blank but U+00A0) */
            for (;;) { if (vn && v[0] == ' ') { v++; vn--; } else if (vn > 1 && (unsigned char)v[0] == 0xc2 && (unsigned char)v[1] == 0xa0) { v += 2; vn -= 2; } else break; }
            for (;;) { if (vn && v[vn - 1] == ' ') vn--; else if (vn > 1 && (unsigned char)v[vn - 2] == 0xc2 && (unsigned char)v[vn - 1] == 0xa0) vn -= 2; else break; }
            if (vn) { if (!first) put(&o, "\n", 1); first = 0; put(&o, p, ll); line(&o, v, vn); }
        } else { if (!first) put(&o, "\n", 1); first = 0; put(&o, p, ll); }
        if (!e) break;
        p = e + 1;
    }
    for (int i = 0; i < n; i++) if (!used[i]) return -1;    /* a field with no place: it would be sent nowhere */
    return done(&o);
}

static void jmember(Out *o, const char *name, const char *s, size_t n) {
    puts_(o, ",\"");
    puts_(o, name);
    puts_(o, "\":\"");
    jtext(o, s, n);
    puts_(o, "\"");
}
int secuse_kr_set(char *out, size_t cap, const char *owner, const char *service, const char *account, const char *label, const char *secret, size_t secret_n) {
    Out o = { out, cap, 0, 0 };
    if (!out || !owner || !owner[0] || !service || !service[0] || !account || !label || !secret || !secret_n || memchr(secret, 0, secret_n)) return -1;
    puts_(&o, "{\"op\":\"kr-set\"");
    jmember(&o, "owner", owner, strlen(owner));
    jmember(&o, "service", service, strlen(service));
    jmember(&o, "account", account, strlen(account));
    jmember(&o, "secret", secret, secret_n);
    jmember(&o, "label", label, strlen(label));
    puts_(&o, "}");
    return done(&o);
}
int secuse_kr_get(char *out, size_t cap, const char *owner, const char *service, const char *account) {
    Out o = { out, cap, 0, 0 };
    if (!out || !owner || !owner[0] || !service || !service[0] || !account) return -1;
    puts_(&o, "{\"op\":\"kr-get\"");
    jmember(&o, "owner", owner, strlen(owner));
    jmember(&o, "service", service, strlen(service));
    jmember(&o, "account", account, strlen(account));
    puts_(&o, "}");
    return done(&o);
}
int secuse_entry_reveal(char *out, size_t cap, const char *entry) {
    Out o = { out, cap, 0, 0 };
    size_t n = entry ? strlen(entry) : 0;
    if (!out || !n || n > 39) return -1;
    for (size_t i = 0; i < n; i++) if (!((entry[i] >= '0' && entry[i] <= '9') || (entry[i] >= 'a' && entry[i] <= 'f') || entry[i] == '-')) return -1;
    puts_(&o, "{\"op\":\"reveal\",\"v\":\"main\",\"id\":\"");
    puts_(&o, entry);
    puts_(&o, "\",\"k\":\"password\",\"i\":0}");
    return done(&o);
}
int secuse_entry_save(char *out, size_t cap, const char *entry, size_t entry_n, const char *pass, size_t pass_n) {
    static const char place[] = "{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"\"}";
    Out o = { out, cap, 0, 0 };
    const char *body = NULL, *at = NULL;
    size_t body_n = 0, pl = sizeof place - 1;
    if (!out || !entry || !pass || !pass_n || memchr(pass, 0, pass_n) || !job_takes(entry, entry_n, "", 0, &body, &body_n)) return -1;
    for (size_t i = 0; i + pl <= entry_n; i++) {
        if (memcmp(entry + i, place, pl)) continue;
        if (at) return -1;                                  /* the password's place, once */
        at = entry + i;
    }
    if (!at) return -1;
    puts_(&o, "{\"op\":\"save\",\"v\":\"main\",\"entry\":");
    put(&o, entry, (size_t)(at - entry) + pl - 2);         /* up to the value's opening quote, with it */
    jtext(&o, pass, pass_n);
    put(&o, at + pl - 2, entry_n - (size_t)(at - entry) - (pl - 2));
    puts_(&o, "}");
    return done(&o);
}

/* encodeURIComponent: everything but A-Z a-z 0-9 - _ . ! ~ * ' ( ) as %XX of its UTF-8 bytes */
static void uri_text(Out *o, const char *s, size_t n) {
    static const char hex[] = "0123456789ABCDEF";
    for (size_t i = 0; i < n; i++) {
        unsigned char ch = (unsigned char)s[i];
        if ((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || (ch && strchr("-_.!~*'()", ch))) put(o, (const char *)&ch, 1);
        else { char e[3] = { '%', hex[ch >> 4], hex[ch & 15] }; put(o, e, 3); }
    }
}
int secuse_stream_url(char *out, size_t cap, const char *url, const char *user, const char *pass, size_t pass_n) {
    Out o = { out, cap, 0, 0 };
    if (!out || !url || !user || (!pass && pass_n) || (!user[0] && !pass_n)) return -1;
    const char *sep = strstr(url, "://");
    if (!sep || sep == url) return -1;
    for (const char *p = url; p < sep; p++) if (*p < 'a' || *p > 'z') return -1;
    const char *rest = sep + 3;
    size_t host_n = strcspn(rest, "/?#");
    const char *at = memchr(rest, '@', host_n);
    if (at && at != rest) return -1;                        /* credentials of its own (udp://@group has none) */
    put(&o, url, (size_t)(rest - url));
    uri_text(&o, user, strlen(user));
    if (pass_n) { put(&o, ":", 1); uri_text(&o, pass, pass_n); }
    put(&o, "@", 1);
    puts_(&o, rest);
    return done(&o);
}

int secuse_stream_target(char *out, size_t cap, const char *url) {
    if (!out || !url) return -1;
    const char *sep = strstr(url, "://");
    if (!sep || sep == url) return -1;
    for (const char *p = url; p < sep; p++) if (*p < 'a' || *p > 'z') return -1;
    const char *host = sep + 3;
    if (*host == '@') host++;                               /* udp://@group: the same camera as udp://group */
    size_t hn = strcspn(host, "/?#"), pre = (size_t)(sep + 3 - url);
    if (!hn || memchr(host, '@', hn) || pre + hn + 1 > cap) return -1;
    memcpy(out, url, pre);
    for (size_t i = 0; i < hn; i++) out[pre + i] = host[i] >= 'A' && host[i] <= 'Z' ? (char)(host[i] - 'A' + 'a') : host[i];
    out[pre + hn] = 0;
    return (int)(pre + hn);
}
