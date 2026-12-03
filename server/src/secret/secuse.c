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

/* Is `job` one JSON object with no "password" member of its own? Only its shape is looked at (strings, nesting): what
 * it means is the root side's to check, as ever. 1 yes; *body is what follows its '{', *body_n up to and with its '}' */
static int job_takes_password(const char *job, size_t n, const char **body, size_t *body_n) {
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
                if (esc || (i - s == 8 && !memcmp(job + s, "password", 8))) return 0;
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
    if (!out || !job || !pass || !pass_n || !job_takes_password(job, job_n, &body, &body_n)) return -1;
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
