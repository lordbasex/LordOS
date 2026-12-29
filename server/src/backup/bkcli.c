/* bkcli.c — the lordos-backup command's session channel: requests and answers (see bkcli.h). */
#include "bkcli.h"

#include <stdio.h>
#include <string.h>

static const char *const verbs[] = {
    [BKCLI_STATUS] = "status", [BKCLI_CONFIG] = "config", [BKCLI_LIST] = "list", [BKCLI_NOW] = "now",
    [BKCLI_STOP] = "stop", [BKCLI_PAUSE] = "pause", [BKCLI_RESUME] = "resume", [BKCLI_LOCK] = "lock",
    [BKCLI_LS] = "ls", [BKCLI_DELETE] = "delete", [BKCLI_RESTORE] = "restore", [BKCLI_DEST] = "dest",
    [BKCLI_INTERVAL] = "interval", [BKCLI_EXCL_ADD] = "exclude-add", [BKCLI_EXCL_REMOVE] = "exclude-remove",
    [BKCLI_BATTERY] = "battery", [BKCLI_UNLOCK] = "unlock",
    [BKCLI_JOBS] = "jobs", [BKCLI_NOW_ALL] = "now-all", [BKCLI_OPEN] = "open", [BKCLI_OPEN_STATE] = "open-state",
    [BKCLI_OPEN_CANCEL] = "open-cancel",
};
#define NVERBS ((int)(sizeof verbs / sizeof verbs[0]))

const char *bkcli_verb_name(int verb) { return verb > 0 && verb < NVERBS ? verbs[verb] : NULL; }

int bkcli_same_session(const char *mine, const char *its) {
    size_t k = strlen(mine), l = sizeof "/server" - 1;
    if (k >= l && !strcmp(mine + k - l, "/server")) k -= l;
    return k > 1 && !strncmp(its, mine, k) && (!its[k] || its[k] == '/');
}

int bkcli_verb_at(int v) {
    return v == BKCLI_LIST || v == BKCLI_LS || v == BKCLI_NOW || v == BKCLI_STOP || v == BKCLI_PAUSE || v == BKCLI_RESUME || v == BKCLI_LOCK ||
           v == BKCLI_DELETE || v == BKCLI_RESTORE || v == BKCLI_UNLOCK || v == BKCLI_OPEN;
}

int bkcli_at_valid(const char *id) { return id && strlen(id) == BKCLI_AT_ID - 1 && strspn(id, "0123456789abcdef") == BKCLI_AT_ID - 1; }

static int ctl(unsigned char c) { return c < 0x20 || c == 0x7f; }

int bkcli_id_valid(const char *id) {
    static const char pat[] = "dddd-dd-dd-dddddd";
    if (!id || strlen(id) != sizeof pat - 1) return 0;
    for (size_t i = 0; pat[i]; i++)
        if (pat[i] == 'd' ? (id[i] < '0' || id[i] > '9') : id[i] != pat[i]) return 0;
    /* a day and a time that there are, as the engine asks for */
    static const char days[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
#define N2(i) ((id[i] - '0') * 10 + id[(i) + 1] - '0')
    int y = N2(0) * 100 + N2(2), m = N2(5), d = N2(8), leap = (y % 4 == 0 && y % 100) || y % 400 == 0;
    return y >= 1970 && y <= 3000 && m >= 1 && m <= 12 && d >= 1 && d <= days[m - 1] + (m == 2 && leap) && N2(11) < 24 && N2(13) < 60 && N2(15) < 60;
#undef N2
}

int bkcli_rel_valid(const char *rel) {
    if (!rel) return 0;
    size_t n = strlen(rel);
    if (n >= BKCLI_REL_MAX || rel[0] == '/') return 0;
    if (!n) return 1;
    if (rel[n - 1] == '/') return 0;
    for (const char *s = rel; *s;) {
        const char *e = strchr(s, '/');
        size_t k = e ? (size_t)(e - s) : strlen(s);
        if (!k || (k == 1 && s[0] == '.') || (k == 2 && s[0] == '.' && s[1] == '.')) return 0;
        for (size_t i = 0; i < k; i++) if (ctl((unsigned char)s[i])) return 0;
        s += k;
        if (*s == '/') s++;
    }
    return 1;
}

int bkcli_abs_valid(const char *p) {
    if (!p || p[0] != '/') return 0;
    size_t n = strlen(p);
    if (n >= BKCLI_PATH_MAX) return 0;
    for (size_t i = 0; i < n; i++) if (ctl((unsigned char)p[i])) return 0;
    return 1;
}

int bkcli_suffix_valid(const char *s) {
    if (!s) return 0;
    size_t n = strlen(s);
    if (!n || n > BKCLI_SUFFIX_MAX) return 0;
    for (size_t i = 0; i < n; i++) if (s[i] == '/' || ctl((unsigned char)s[i])) return 0;
    return 1;
}

static int verb_of(const char *w) {
    for (int v = 1; v < NVERBS; v++) if (verbs[v] && !strcmp(w, verbs[v])) return v;
    return 0;
}

static int copy(char *out, size_t n, const char *s) {
    size_t k = strlen(s);
    if (k >= n) return -1;
    memcpy(out, s, k + 1);
    return 0;
}

/* what is typed: nothing but its bytes, and a TAB only where it is the rest of the line */
static int typed(const char *s, size_t max, int tabs) {
    size_t n = strlen(s);
    if (n > max) return 0;
    for (size_t i = 0; i < n; i++) if (ctl((unsigned char)s[i]) && !(tabs && s[i] == '\t')) return 0;
    return 1;
}

/* open PROOF SECRET, from after its first TAB. Never with a security key: its touch would be asked for by whoever is on the channel, without a word on the screen */
static int parse_open(char *c, BkCliReq *r) {
    char *sec = strchr(c, '\t');
    if (!sec) return -1;
    *sec++ = 0;
    if ((strcmp(c, "password") && strcmp(c, "recovery")) || !sec[0] || !typed(sec, BKCLI_SECRET_MAX, 1)) return -1;
    memcpy(r->path, c, strlen(c) + 1);
    r->pass = sec;
    r->verb = BKCLI_OPEN;
    return 0;
}

static int parse_one(char *buf, size_t n, BkCliReq *r) {
    if (!buf || !r || n < 2 || n > BKCLI_LINE_MAX || buf[n - 1] != '\n') return -1;
    memset(r, 0, sizeof *r);
    /* one line: no NUL and no other newline inside; '\r' and other controls only where a field allows them (none
     * does: they are refused by each field's rule, and the passphrase refuses them below) */
    if (memchr(buf, 0, n) || memchr(buf, '\n', n - 1)) return -1;
    buf[n - 1] = 0;
    char *f[BKCLI_RELS + 8];
    int nf = 0;
    char *s = buf;
    f[nf++] = s;
    int verb = 0;
    for (char *p = s; *p; p++) {
        if (*p != '\t') continue;
        if (nf == 1) {
            *p = 0;
            verb = verb_of(f[0]);
            if (!verb) return -1;
            if (verb == BKCLI_OPEN) return parse_open(p + 1, r);
            if (verb == BKCLI_UNLOCK) {
                /* CREATE, then the passphrase: everything after the second TAB, TABs included */
                char *c = p + 1, *t = strchr(c, '\t');
                if (!t) return -1;
                *t = 0;
                if (strcmp(c, "0") && strcmp(c, "1")) return -1;
                r->flag = c[0] == '1';
                r->pass = t + 1;
                size_t pl = strlen(r->pass);
                if (!pl || pl > BKCLI_PASS_MAX) return -1;
                for (size_t i = 0; i < pl; i++) if (r->pass[i] != '\t' && ctl((unsigned char)r->pass[i])) return -1;
                r->verb = verb;
                return 0;
            }
        } else *p = 0;
        if (nf == (int)(sizeof f / sizeof f[0])) return -1;
        f[nf++] = p + 1;
    }
    if (nf == 1) { verb = verb_of(f[0]); if (!verb) return -1; }
    int args = nf - 1;
    char **a = f + 1;
    switch (verb) {
    case BKCLI_STATUS: case BKCLI_CONFIG: case BKCLI_LIST: case BKCLI_NOW: case BKCLI_STOP: case BKCLI_PAUSE:
    case BKCLI_RESUME: case BKCLI_LOCK: case BKCLI_JOBS: case BKCLI_NOW_ALL:
        if (args) return -1;
        break;
    case BKCLI_LS:
        if (args != 2 || !bkcli_id_valid(a[0]) || !bkcli_rel_valid(a[1])) return -1;
        memcpy(r->id, a[0], BKCLI_ID_LEN);
        r->rels[0] = a[1];
        r->nrels = 1;
        break;
    case BKCLI_DELETE:
        if (args != 1 || !bkcli_id_valid(a[0])) return -1;
        memcpy(r->id, a[0], BKCLI_ID_LEN);
        break;
    case BKCLI_RESTORE: {
        int nr = args - 4;
        if (nr < 1 || nr > BKCLI_RELS || !bkcli_id_valid(a[0]) || a[1][0] < '0' || a[1][0] > '2' || a[1][1] || (a[1][0] == '2' && a[3][0]) ||
            !bkcli_suffix_valid(a[2]) || (a[3][0] && !bkcli_abs_valid(a[3]))) return -1;
        memcpy(r->id, a[0], BKCLI_ID_LEN);
        r->flag = a[1][0] - '0';
        if (copy(r->suffix, sizeof r->suffix, a[2]) || copy(r->path, sizeof r->path, a[3])) return -1;
        for (int i = 0; i < nr; i++) {
            if (!bkcli_rel_valid(a[4 + i]) || (!a[4 + i][0] && nr > 1)) return -1;
            r->rels[i] = a[4 + i];
        }
        r->nrels = nr;
        break;
    }
    case BKCLI_DEST:
        if (args != 1 || (a[0][0] && !bkcli_abs_valid(a[0])) || copy(r->path, sizeof r->path, a[0])) return -1;
        break;
    case BKCLI_INTERVAL:
        if (args != 1 || (strcmp(a[0], "hourly") && strcmp(a[0], "daily") && strcmp(a[0], "weekly") && strcmp(a[0], "manual"))) return -1;
        copy(r->path, sizeof r->path, a[0]);
        break;
    case BKCLI_EXCL_ADD: case BKCLI_EXCL_REMOVE:
        if (args != 1 || !a[0][0] || strlen(a[0]) > BKCLI_EXCL_MAX || !bkcli_rel_valid(a[0])) return -1;
        r->rels[0] = a[0];
        r->nrels = 1;
        break;
    case BKCLI_BATTERY:
        if (args != 1 || (strcmp(a[0], "on") && strcmp(a[0], "off"))) return -1;
        r->flag = !strcmp(a[0], "on");
        break;
    case BKCLI_OPEN_STATE: case BKCLI_OPEN_CANCEL: {
        size_t k = args == 1 ? strlen(a[0]) : 0;
        if (!k || k > 9 || strspn(a[0], "0123456789") != k || a[0][0] == '0') return -1;
        for (size_t i = 0; i < k; i++) r->op = r->op * 10 + (a[0][i] - '0');
        break;
    }
    default:
        return -1;                      /* unlock or open without their fields */
    }
    r->verb = verb;
    return 0;
}

int bkcli_req_parse(char *buf, size_t n, BkCliReq *r) {
    enum { AT = 3 + BKCLI_AT_ID };      /* "in\tJOB\t" */
    if (!buf || !r || n < AT + 2 || n > BKCLI_LINE_MAX || memcmp(buf, "in\t", 3)) return parse_one(buf, n, r) || r->verb == BKCLI_OPEN ? -1 : 0;     /* open says whose */
    char job[BKCLI_AT_ID] = "", dest[BKCLI_AT_ID] = "";
    char *t = memchr(buf + AT, '\t', n - AT);
    if (buf[AT - 1] != '\t' || !t || (t != buf + AT && t != buf + AT + BKCLI_AT_ID - 1)) return -1;
    memcpy(job, buf + 3, BKCLI_AT_ID - 1);
    memcpy(dest, buf + AT, (size_t)(t - (buf + AT)));
    if (!bkcli_at_valid(job) || (t != buf + AT && !bkcli_at_valid(dest))) return -1;
    if (parse_one(t + 1, n - (size_t)(t + 1 - buf), r) || !bkcli_verb_at(r->verb) || (r->verb == BKCLI_UNLOCK && r->flag)) return -1;
    memcpy(r->job, job, sizeof job);
    memcpy(r->dest, dest, sizeof dest);
    return 0;
}

/* appends "\t" s; -1 when it doesn't fit */
static int put(char *out, size_t n, size_t *o, const char *s, int tab) {
    size_t k = strlen(s);
    if (*o + k + (size_t)tab + 2 > n) return -1;
    if (tab) out[(*o)++] = '\t';
    memcpy(out + *o, s, k);
    *o += k;
    out[*o] = 0;
    return 0;
}

size_t bkcli_req_format(const BkCliReq *r, char *out, size_t n) {
    const char *v = r ? bkcli_verb_name(r->verb) : NULL;
    if (!v || !out || n < 2) return 0;
    size_t o = 0;
    if (r->job[0] && (put(out, n, &o, "in", 0) || put(out, n, &o, r->job, 1) || put(out, n, &o, r->dest, 1))) return 0;
    if (put(out, n, &o, v, r->job[0] != 0)) return 0;
    int bad = 0;
    switch (r->verb) {
    case BKCLI_LS:
        bad = r->nrels != 1 || put(out, n, &o, r->id, 1) || put(out, n, &o, r->rels[0] ? r->rels[0] : "", 1);
        break;
    case BKCLI_DELETE:
        bad = put(out, n, &o, r->id, 1);
        break;
    case BKCLI_RESTORE:
        bad = r->nrels < 1 || r->nrels > BKCLI_RELS || put(out, n, &o, r->id, 1) || put(out, n, &o, r->flag == 2 ? "2" : r->flag ? "1" : "0", 1) ||
              put(out, n, &o, r->suffix, 1) || put(out, n, &o, r->path, 1);
        for (int i = 0; !bad && i < r->nrels; i++) bad = !r->rels[i] || put(out, n, &o, r->rels[i], 1);
        break;
    case BKCLI_DEST: case BKCLI_INTERVAL:
        bad = put(out, n, &o, r->path, 1);
        break;
    case BKCLI_EXCL_ADD: case BKCLI_EXCL_REMOVE:
        bad = r->nrels != 1 || !r->rels[0] || put(out, n, &o, r->rels[0], 1);
        break;
    case BKCLI_BATTERY:
        bad = put(out, n, &o, r->flag ? "on" : "off", 1);
        break;
    case BKCLI_UNLOCK:
        bad = !r->pass || put(out, n, &o, r->flag ? "1" : "0", 1) || put(out, n, &o, r->pass, 1);
        break;
    case BKCLI_OPEN:
        bad = !r->pass || put(out, n, &o, r->path, 1) || put(out, n, &o, r->pass, 1);
        break;
    case BKCLI_OPEN_STATE: case BKCLI_OPEN_CANCEL: {
        char num[16];
        snprintf(num, sizeof num, "%d", r->op);
        bad = put(out, n, &o, num, 1);
        break;
    }
    default:
        break;
    }
    if (bad || o + 2 > n) { explicit_bzero(out, o); return 0; }
    out[o++] = '\n';
    out[o] = 0;
    /* only what the other side would take: check it with the parser, on a copy */
    char tmp[BKCLI_LINE_MAX];
    if (o > sizeof tmp) return 0;
    memcpy(tmp, out, o);
    BkCliReq chk;
    int ok = !bkcli_req_parse(tmp, o, &chk) && chk.verb == r->verb;
    explicit_bzero(tmp, o);             /* it may hold a passphrase */
    if (!ok) { explicit_bzero(out, o); return 0; }
    return o;
}

size_t bkcli_answer_format(int code, const char *payload, char *out, size_t n) {
    if (!out || code < 0 || code > 9) return 0;
    size_t k = payload ? strlen(payload) : 0;
    if (k + 4 > n || k + 3 > BKCLI_ANSWER_MAX) return 0;
    out[0] = (char)('0' + code);
    out[1] = ' ';
    for (size_t i = 0; i < k; i++) out[2 + i] = ctl((unsigned char)payload[i]) ? ' ' : payload[i];
    out[2 + k] = '\n';
    out[3 + k] = 0;
    return k + 3;
}

int bkcli_answer_parse(char *buf, size_t n, int *code, const char **payload) {
    if (!buf || n < 3 || n > BKCLI_ANSWER_MAX || buf[n - 1] != '\n' || buf[0] < '0' || buf[0] > '9' || buf[1] != ' ') return -1;
    if (memchr(buf, 0, n) || memchr(buf, '\n', n - 1)) return -1;
    buf[n - 1] = 0;
    if (code) *code = buf[0] - '0';
    if (payload) *payload = buf + 2;
    return 0;
}

void bkcli_host_part(const char *host, char *out, size_t n) {
    size_t k = 0;
    if (!n) return;
    for (const char *p = host ? host : ""; *p && k < n - 1; p++)
        out[k++] = ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == '-') ? *p : '_';
    out[k] = 0;
}

void bkcli_user_part(const char *user, char *out, size_t n) {
    size_t k = 0;
    if (!n) return;
    for (const char *p = user ? user : ""; *p && k < n - 1; p++)
        out[k++] = ((*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '_' || *p == '-') ? *p : '_';
    out[k] = 0;
}

int bkcli_user_rel(const char *arg, const char *home, char *out, size_t n) {
    if (!arg || !out || !n) return -1;
    const char *s = arg;
    size_t hl = home ? strlen(home) : 0;
    while (hl > 1 && home[hl - 1] == '/') hl--;
    if (s[0] == '~' && (s[1] == 0 || s[1] == '/')) s++;
    else if (s[0] == '/') {
        if (!hl || home[0] != '/' || strncmp(s, home, hl) || (s[hl] && s[hl] != '/')) return -1;
        s += hl;
    }
    /* components: "" and "." dropped, ".." refused (the engine would refuse it too) */
    size_t o = 0;
    while (*s) {
        while (*s == '/') s++;
        if (!*s) break;
        const char *e = strchr(s, '/');
        size_t k = e ? (size_t)(e - s) : strlen(s);
        if (k == 1 && s[0] == '.') { s += k; continue; }
        if (o + k + 2 > n) return -1;
        if (o) out[o++] = '/';
        memcpy(out + o, s, k);
        o += k;
        s += k;
    }
    out[o] = 0;
    return bkcli_rel_valid(out) ? 0 : -1;
}
