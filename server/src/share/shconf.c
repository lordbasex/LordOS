/* shconf.c — folder sharing's data, pure (see shconf.h). */
#include "shconf.h"

#include <locale.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <wctype.h>

/* ---- fields ---- */

/* one strict UTF-8 character at s: its bytes and its value, or 0 (overlong, surrogate, out of range, cut) */
static int u8(const char *s, uint32_t *cp) {
    const unsigned char *p = (const unsigned char *)s;
    if (p[0] < 0x80) { *cp = p[0]; return p[0] ? 1 : 0; }
    int n = p[0] >= 0xf0 && p[0] <= 0xf4 ? 4 : p[0] >= 0xe0 && p[0] < 0xf0 ? 3 : p[0] >= 0xc2 && p[0] < 0xe0 ? 2 : 0;
    if (!n) return 0;
    uint32_t c = p[0] & (0x7f >> n);
    for (int i = 1; i < n; i++) {
        if ((p[i] & 0xc0) != 0x80) return 0;
        c = c << 6 | (p[i] & 0x3f);
    }
    if ((n == 3 && c < 0x800) || (n == 4 && c < 0x10000) || c > 0x10ffff || (c >= 0xd800 && c < 0xe000)) return 0;
    *cp = c;
    return n;
}

/* C.UTF-8 (libc-bin's own): what a letter is, and its lower case, don't depend on the system's language */
static locale_t utf8_locale(void) {
    static locale_t l;
    if (!l) l = newlocale(LC_CTYPE_MASK, "C.UTF-8", (locale_t)0);
    return l;
}
static int letter(uint32_t c) {
    if (c < 0x80) return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    if (c < 0xaa || (c >= 0x2000 && c < 0x2070) || (c >= 0xfe00 && c < 0xfe10) || c == 0xfeff || c >= 0xe0000) return 0;
    locale_t l = utf8_locale();
    return l && iswalnum_l((wint_t)c, l) && !iswspace_l((wint_t)c, l) && !iswcntrl_l((wint_t)c, l);
}
/* the marks written on letters: accents apart, Hebrew and Arabic points, the vowel signs of the Indic scripts and Thai.
 * Never first in a name. No invisible or direction character is among them */
static int mark(uint32_t c) {
    static const uint32_t r[][2] = { { 0x300, 0x36f }, { 0x5b0, 0x5bd }, { 0x5bf, 0x5bf }, { 0x5c1, 0x5c2 }, { 0x64b, 0x65f }, { 0x670, 0x670 }, { 0x900, 0x903 }, { 0x93a, 0x94f }, { 0x951, 0x957 },
        { 0x981, 0x983 }, { 0x9bc, 0x9cd }, { 0x9d7, 0x9d7 }, { 0xa01, 0xa03 }, { 0xa3c, 0xa4d }, { 0xa81, 0xa83 }, { 0xabc, 0xacd }, { 0xb01, 0xb03 }, { 0xb3c, 0xb4d }, { 0xb82, 0xb82 }, { 0xbbe, 0xbcd },
        { 0xc00, 0xc04 }, { 0xc3e, 0xc4d }, { 0xc81, 0xc83 }, { 0xcbc, 0xccd }, { 0xd00, 0xd03 }, { 0xd3e, 0xd4d }, { 0xe31, 0xe31 }, { 0xe34, 0xe3a }, { 0xe47, 0xe4e } };
    for (size_t i = 0; i < sizeof r / sizeof r[0]; i++) if (c >= r[i][0] && c <= r[i][1]) return 1;
    return 0;
}
static uint32_t lower(uint32_t c) {
    if (c < 0x80) return c >= 'A' && c <= 'Z' ? c + 32 : c;
    locale_t l = utf8_locale();
    return l ? (uint32_t)towlower_l((wint_t)c, l) : c;
}

int sh_name_ok(const char *s) {
    static const char *const no[] = { "global", "homes", "printers", "print$", "ipc$", "admin$", NULL };
    int n = 0;
    uint32_t c, last = 0;
    if (!s) return 0;
    for (const char *p = s; *p; n++) {
        int k = u8(p, &c);
        if (!k || n >= SH_NAME_CH) return 0;
        if (!letter(c) && !(n && mark(c)) && c != ' ' && c != '-' && c != '_' && c != '.') return 0;
        if (!n && (c == ' ' || c == '.' || c == '-')) return 0;
        last = c;
        p += k;
    }
    if (!n || last == ' ' || last == '.') return 0;
    for (int i = 0; no[i]; i++) if (!strcasecmp(s, no[i])) return 0;
    return 1;
}

int sh_name_same(const char *a, const char *b) {
    uint32_t x, y;
    while (*a && *b) {
        int i = u8(a, &x), k = u8(b, &y);
        if (!i || !k) return !strcmp(a, b);
        if (lower(x) != lower(y)) return 0;
        a += i;
        b += k;
    }
    return *a == *b;
}

int sh_user_ok(const char *s) {
    size_t n = s ? strlen(s) : 0;
    if (!n || n >= SH_USER_MAX || !((s[0] >= 'a' && s[0] <= 'z') || s[0] == '_')) return 0;
    for (const char *p = s; *p; p++)
        if (!((*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '_' || *p == '-')) return 0;
    return 1;
}

int sh_path_ok(const char *s) {
    if (!s || s[0] != '/' || !s[1] || strlen(s) >= PATH_MAX) return 0;
    for (const char *p = s; *p;) {
        uint32_t c;
        if (*p == '/' && (p[1] == '/' || p[1] == '.' || !p[1])) return 0;       /* "//", a hidden name, ".", "..", a "/" at the end */
        int k = u8(p, &c);
        if (!k || c < 0x20 || (c >= 0x7f && c < 0xa0)) return 0;
        p += k;
    }
    return 1;
}

int sh_path_in_home(const char *path, const char *home) {
    size_t n = home ? strlen(home) : 0;
    return n > 1 && home[0] == '/' && home[n - 1] != '/' && !strncmp(path, home, n) && path[n] == '/' && path[n + 1];
}

int sh_people_parse(const char *s, const char *owner, ShShare *out) {
    out->npeople = 0;
    while (*s) {
        size_t n = strcspn(s, ",");
        char w[SH_USER_MAX + 3];
        if (n < 4 || n >= sizeof w || out->npeople == SH_PEOPLE) return -1;
        memcpy(w, s, n);
        w[n] = 0;
        int rw = !strcmp(w + n - 3, ":rw");
        if (!rw && strcmp(w + n - 3, ":ro")) return -1;
        w[n - 3] = 0;
        if (!sh_user_ok(w) || !strcmp(w, owner)) return -1;
        for (int i = 0; i < out->npeople; i++) if (!strcmp(out->people[i].name, w)) return -1;
        ShPerson *p = &out->people[out->npeople++];
        snprintf(p->name, sizeof p->name, "%.*s", SH_USER_MAX - 1, w);
        p->rw = rw;
        s += n;
        if (*s && !*++s) return -1;             /* a comma with nothing after it */
    }
    return 0;
}

int sh_lines(char *arg, size_t len, char **f, int n) {
    if (len && arg[len - 1] == '\n') len--;
    if (memchr(arg, 0, len) || memchr(arg, '\r', len)) return -1;
    arg[len] = 0;
    char *p = arg;
    for (int i = 0; i < n; i++) {
        f[i] = p;
        char *nl = strchr(p, '\n');
        if (i == n - 1) return nl ? -1 : 0;
        if (!nl) return -1;
        *nl = 0;
        p = nl + 1;
    }
    return -1;
}

int sh_folder_args(char *const f[5], const char *owner, ShShare *out) {
    memset(out, 0, sizeof *out);
    if (!sh_user_ok(owner) || !sh_name_ok(f[0]) || !sh_path_ok(f[1])) return -1;
    if (strcmp(f[2], "ro") && strcmp(f[2], "rw")) return -1;
    if (strcmp(f[4], "0") && strcmp(f[4], "1")) return -1;
    out->rw = f[2][1] == 'w';
    out->guests = f[4][0] == '1';
    if (sh_people_parse(f[3], owner, out)) return -1;
    if (out->guests) {                          /* with guests nobody writes */
        if (out->rw) return -1;
        for (int i = 0; i < out->npeople; i++) if (out->people[i].rw) return -1;
    }
    snprintf(out->user, sizeof out->user, "%s", owner);
    snprintf(out->name, sizeof out->name, "%s", f[0]);
    snprintf(out->path, sizeof out->path, "%s", f[1]);
    return 0;
}

/* ---- the shares file ----
 * "lordos-fileshare 1 recent|older", then one line per share with tabs between the fields, none of which can hold one:
 *   <n> <uid> <user> <inode> ro|rw 0|1 <people or -> <name> <path> */

#define SH_HEAD "lordos-fileshare 1 "

static int number(const char *s, uint64_t max, uint64_t *out) {
    if (!*s || strlen(s) > 20 || (s[0] == '0' && s[1])) return -1;
    uint64_t v = 0;
    for (; *s; s++) {
        if (*s < '0' || *s > '9' || v > (UINT64_MAX - (uint64_t)(*s - '0')) / 10) return -1;
        v = v * 10 + (uint64_t)(*s - '0');
    }
    if (v > max) return -1;
    *out = v;
    return 0;
}

static int parse_line(char *line, ShList *l) {
    char *f[9], *p = line;
    for (int i = 0; i < 9; i++) {
        f[i] = p;
        char *t = p ? strchr(p, '\t') : NULL;
        if (i == 8) { if (t) return -1; break; }
        if (!t) return -1;
        *t = 0;
        p = t + 1;
    }
    if (l->count == SH_MAX) return -1;
    ShShare *s = &l->s[l->count];
    uint64_t n, uid, ino;
    char *const a[5] = { f[7], f[8], f[4], strcmp(f[6], "-") ? f[6] : (char *)"", f[5] };
    if (!*f[6] || sh_folder_args(a, f[2], s)) return -1;
    if (number(f[0], SH_MAX, &n) || !n || number(f[1], 59999, &uid) || uid < 1000 || number(f[3], UINT64_MAX, &ino)) return -1;
    s->n = (int)n;
    s->uid = (uid_t)uid;
    s->ino = ino;
    for (int i = 0; i < l->count; i++) if (l->s[i].n == s->n || sh_name_same(l->s[i].name, s->name)) return -1;
    l->count++;
    return 0;
}

int sh_parse(const char *text, size_t len, ShList *out) {
    memset(out, 0, sizeof *out);
    char *buf = len && len <= SH_FILE_MAX && text[len - 1] == '\n' && !memchr(text, 0, len) ? malloc(len + 1) : NULL;
    if (!buf) return -1;
    memcpy(buf, text, len);
    buf[len] = 0;
    int bad = 0, first = 1;
    for (char *p = buf; *p && !bad;) {
        char *nl = strchr(p, '\n');
        *nl = 0;
        if (first) {
            size_t h = strlen(SH_HEAD);
            if (strncmp(p, SH_HEAD, h)) bad = 1;
            else if (!strcmp(p + h, "older")) out->older = 1;
            else if (strcmp(p + h, "recent")) bad = 1;
            first = 0;
        } else bad = parse_line(p, out);
        p = nl + 1;
    }
    free(buf);
    if (bad) memset(out, 0, sizeof *out);
    return bad ? -1 : 0;
}

typedef struct { char *p; size_t n, cap; } Out;
__attribute__((format(printf, 2, 3)))
static void put(Out *o, const char *fmt, ...) {
    if (o->n >= o->cap) return;
    va_list ap;
    va_start(ap, fmt);
    int w = vsnprintf(o->p + o->n, o->cap - o->n, fmt, ap);
    va_end(ap);
    o->n = w < 0 || (size_t)w >= o->cap - o->n ? o->cap : o->n + (size_t)w;    /* cap: it didn't fit */
}
static size_t done(const Out *o) { return o->n < o->cap ? o->n : 0; }

size_t sh_format(const ShList *l, char *out, size_t cap) {
    Out o = { out, 0, cap };
    put(&o, SH_HEAD "%s\n", l->older ? "older" : "recent");
    for (int i = 0; i < l->count; i++) {
        const ShShare *s = &l->s[i];
        put(&o, "%d\t%u\t%s\t%llu\t%s\t%d\t", s->n, (unsigned)s->uid, s->user, (unsigned long long)s->ino, s->rw ? "rw" : "ro", s->guests);
        for (int k = 0; k < s->npeople; k++) put(&o, "%s%s:%s", k ? "," : "", s->people[k].name, s->people[k].rw ? "rw" : "ro");
        put(&o, "%s\t%s\t%s\n", s->npeople ? "" : "-", s->name, s->path);
    }
    return done(&o);
}

ShShare *sh_find(ShList *l, const char *name) {
    for (int i = 0; i < l->count; i++) if (sh_name_same(l->s[i].name, name)) return &l->s[i];
    return NULL;
}

int sh_free_number(const ShList *l) {
    for (int n = 1; n <= SH_MAX; n++) {
        int used = 0;
        for (int i = 0; i < l->count; i++) if (l->s[i].n == n) used = 1;
        if (!used) return n;
    }
    return 0;
}

int sh_drop_user(ShList *l, uid_t uid, const char *user) {
    int changed = 0, k = 0;
    for (int i = 0; i < l->count; i++) {
        if (l->s[i].uid == uid || (user && !strcmp(l->s[i].user, user))) { changed++; continue; }
        ShShare *s = &l->s[k];
        if (k != i) *s = l->s[i];
        k++;
        int m = 0;
        for (int j = 0; j < s->npeople; j++) {
            if (user && !strcmp(s->people[j].name, user)) { changed++; continue; }
            if (m != j) s->people[m] = s->people[j];
            m++;
        }
        s->npeople = m;
    }
    l->count = k;
    return changed;
}

/* ---- smb.conf ----
 * A fixed text and closed fields: a share's name, account names and numbers. The folder's path is never here (Samba sees
 * only SH_MOUNTS/<n>), nor any other text of the person's. */
size_t sh_smbconf(const ShList *l, char *out, size_t cap) {
    Out o = { out, 0, cap };
    int guests = 0;
    for (int i = 0; i < l->count; i++) if (l->s[i].guests) guests = 1;
    put(&o,
        "# Written by LordOS (Settings > Sharing) and replaced at every change: docs/FOLDER-SHARING.md\n"
        "[global]\n"
        "   server role = standalone server\n"
        "   server string = LordOS\n"
        "   netbios name = LORDOS\n"            /* fixed: the accounts' domain doesn't change with the computer's name */
        "   disable netbios = yes\n"
        "   smb ports = 445\n"
        "   server min protocol = %s\n"
        "   server signing = mandatory\n"
        "   ntlm auth = ntlmv2-only\n"
        "   map to guest = %s\n"
        "   guest account = nobody\n"
        "   passdb backend = tdbsam:" SH_VAR "/passdb.tdb\n"
        "   private dir = " SH_VAR "\n"
        "   state directory = " SH_VAR "\n"
        "   lock directory = " SH_LOCKDIR "\n"
        "   cache directory = " SH_LOCKDIR "\n"
        "   pid directory = " SH_LOCKDIR "\n"
        "   ncalrpc dir = " SH_LOCKDIR "/ncalrpc\n"
        "   log file = " SH_LOCKDIR "/log\n"
        "   max log size = 256\n"
        "   log level = 1\n"
        "   enable core files = no\n"
        "   usershare max shares = 0\n"
        "   load printers = no\n"
        "   printing = bsd\n"
        "   printcap name = /dev/null\n"
        "   disable spoolss = yes\n"
        "   multicast dns register = no\n"
        "   smb3 unix extensions = no\n"
        "   veto files = /*.safe/\n"            /* a safe's file (safe/safe.c place_of: they all end so): written to from outside while it is open, its disk breaks */
        "   wide links = no\n"
        "   follow symlinks = no\n",
        l->older ? "SMB2_10" : "SMB3_00", guests ? "Bad User" : "Never");
    for (int i = 0; i < l->count; i++) {
        const ShShare *s = &l->s[i];
        put(&o, "\n[%s]\n   path = " SH_MOUNTS "/%d\n   read only = yes\n   force user = " SH_USER "\n"
                "   create mask = 0644\n   directory mask = 0755\n   smb encrypt = %s\n",
            s->name, s->n, s->guests || l->older ? "desired" : "required");
        if (s->guests) { put(&o, "   guest ok = yes\n"); continue; }
        put(&o, "   valid users = %s", s->user);
        for (int k = 0; k < s->npeople; k++) put(&o, " %s", s->people[k].name);
        put(&o, "\n");
        int any = s->rw;
        for (int k = 0; k < s->npeople; k++) any |= s->people[k].rw;
        if (!any) continue;
        put(&o, "   write list =%s%s", s->rw ? " " : "", s->rw ? s->user : "");
        for (int k = 0; k < s->npeople; k++) if (s->people[k].rw) put(&o, " %s", s->people[k].name);
        put(&o, "\n");
    }
    return done(&o);
}
