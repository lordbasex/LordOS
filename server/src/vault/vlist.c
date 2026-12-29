/* vlist.c — see vlist.h. */
#include "vlist.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HEAD "lordos-vaults 1\n"

static int digits(const char *s, size_t max) { size_t n = strlen(s); return n && n <= max && strspn(s, "0123456789") == n; }
static int path_ok(const char *p) {
    if (p[0] != '/' || strlen(p) >= PATH_MAX - 64) return 0;
    for (; *p; p++) if ((unsigned char)*p < 0x20 || *p == 0x7f) return 0;
    return 1;
}
static int vault_ok(const char *v) { return strlen(v) == 32 && strspn(v, "0123456789abcdef") == 32; }

/* one whole letter of UTF-8: its bytes and what it is, or 0 */
static int letter(const unsigned char *s, unsigned *cp) {
    int n = s[0] < 0x80 ? 1 : s[0] >= 0xc2 && s[0] < 0xe0 ? 2 : (s[0] & 0xf0) == 0xe0 ? 3 : s[0] >= 0xf0 && s[0] < 0xf5 ? 4 : 0;
    if (!n) return 0;
    *cp = n == 1 ? s[0] : s[0] & (0x7fu >> n);
    for (int i = 1; i < n; i++) { if ((s[i] & 0xc0) != 0x80) return 0; *cp = *cp << 6 | (s[i] & 0x3f); }
    if ((n == 3 && *cp < 0x800) || (n == 4 && (*cp < 0x10000 || *cp > 0x10ffff)) || (*cp >= 0xd800 && *cp < 0xe000)) return 0;
    return n;
}
static int shows(unsigned c) {
    return !(c < 0x20 || (c >= 0x7f && c < 0xa0) || c == 0xad || c == 0x61c || (c >= 0x200b && c <= 0x200f && c != 0x200c && c != 0x200d) || (c >= 0x2028 && c <= 0x202e) ||
             (c >= 0x2060 && c <= 0x206f) || c == 0xfeff || (c >= 0xfff9 && c <= 0xfffb) || (c >= 0xe0000 && c <= 0xe007f));
}
int vlist_name(const char *in, char out[VLIST_NAME]) { return vlist_clean(in, out, VLIST_NAME); }
int vlist_clean(const char *in, char *out, size_t cap) {
    size_t o = 0;
    unsigned c = 0;
    out[0] = 0;
    for (const unsigned char *s = (const unsigned char *)(in ? in : ""); *s;) {
        int n = letter(s, &c);
        if (!n) { s++; continue; }
        if (c == '\t' || c == '\n') { if (o && out[o - 1] != ' ' && o + 1 < cap) out[o++] = ' '; }
        else if (shows(c) && (o || c != ' ')) { if (o + (size_t)n >= cap) break; memcpy(out + o, s, (size_t)n); o += (size_t)n; }
        s += n;
    }
    while (o && out[o - 1] == ' ') o--;
    out[o] = 0;
    return o > 0;
}

int vlist_color_ok(const char *s) { return s && s[0] == '#' && strlen(s) == 7 && strspn(s + 1, "0123456789abcdef") == 6; }
/* the drawings apps/passwords/glyphs.jsx has for a vault */
static const char *const icons[] = { "lock", "person", "briefcase", "home", "terminal", "bank", "folder", "star", "globe", "shield", "archive", NULL };
int vlist_icon_ok(const char *s) { for (int i = 0; s && icons[i]; i++) if (!strcmp(s, icons[i])) return 1; return 0; }
const char *vlist_icon_or(const char *s) { return vlist_icon_ok(s) ? s : icons[0]; }
const char *vlist_color_for(int i) {
    static const char *const c[] = { "#0a84ff", "#ff9f0a", "#30d158", "#bf5af2", "#ff375f", "#64d2ff", "#5e5ce6", "#ff453a", "#ffd60a", "#ac8e68" };
    return c[(unsigned)i % (sizeof c / sizeof *c)];
}
void vlist_name_of_file(const char *path, char out[VLIST_NAME]) {
    const char *s = strrchr(path, '/'), *b = s ? s + 1 : path;
    char t[256];
    size_t n = strlen(b), e = n > 5 && !strcmp(b + n - 5, ".kdbx") ? n - 5 : n > 7 && !strcmp(b + n - 7, ".lvault") ? n - 7 : n;
    snprintf(t, sizeof t, "%.*s", (int)(e < 250 ? e : 250), b);
    if (!vlist_name(t, out)) snprintf(out, VLIST_NAME, "-");
}

VItem *vlist_find(VList *l, unsigned no) { for (int i = 0; i < l->n; i++) if (l->v[i].no == no) return &l->v[i]; return NULL; }
void vlist_drop(VList *l, unsigned no) {
    for (int i = 0; i < l->n; i++) if (l->v[i].no == no) { memmove(&l->v[i], &l->v[i + 1], sizeof(VItem) * (size_t)(l->n - i - 1)); l->n--; return; }
}

/* one line of a vault. 0 taken, or passed over; -1 not as it is written here */
static int field(VItem *v, unsigned *seen, const char *k, const char *s) {
    static const char *const ks[] = { "name", "color", "icon", "typed", "used", "kind", "path", "disk", "id", "in-file", NULL };
    char nm[VLIST_NAME];
    for (int i = 0; ks[i]; i++) if (!strcmp(k, ks[i])) { if (*seen & 1u << i) return -1; *seen |= 1u << i; }      /* twice: not this one's writing */
    if (!strcmp(k, "name")) { if (!vlist_name(s, nm) || strcmp(nm, s)) return -1; memcpy(v->name, nm, sizeof nm); }
    else if (!strcmp(k, "color")) { if (!vlist_color_ok(s)) return -1; memcpy(v->color, s, 8); }
    else if (!strcmp(k, "icon")) snprintf(v->icon, sizeof v->icon, "%s", vlist_icon_or(s));      /* one a later version has: the default */
    else if (!strcmp(k, "typed")) { if (strcmp(s, "1")) return -1; v->typed = 1; }
    else if (!strcmp(k, "used")) { if (!digits(s, 12)) return -1; v->used = atoll(s); }
    else if (!strcmp(k, "kind")) { if (strcmp(s, "kdbx") && strcmp(s, "lvault")) return -1; snprintf(v->kind, sizeof v->kind, "%s", s); }
    else if (!strcmp(k, "path")) { if (!path_ok(s)) return -1; snprintf(v->path, sizeof v->path, "%s", s); }
    else if (!strcmp(k, "disk")) { if (!path_ok(s)) return -1; snprintf(v->disk, sizeof v->disk, "%s", s); }
    else if (!strcmp(k, "in-file")) { if (strcmp(s, "1")) return -1; v->in = 1; }
    else if (!strcmp(k, "id")) { if (!vault_ok(s)) return -1; memcpy(v->vault, s, 33); }
    return 0;
}
/* a vault, once all its lines are read: the others are .kdbx files somewhere; the principal may be the .lvault of always */
static int whole(const VList *l, const VItem *v) {
    if (!v->name[0] || !v->color[0] || !v->icon[0] || !v->kind[0]) return 0;
    if (v->no ? !v->path[0] || strcmp(v->kind, "kdbx") : !v->path[0] && strcmp(v->kind, "lvault")) return 0;
    for (const VItem *o = l->v; o < v; o++) if (o->no == v->no || (v->path[0] && !strcmp(o->path, v->path)) || (v->vault[0] && !strcmp(o->vault, v->vault))) return 0;
    return 1;
}

int vlist_parse(VList *l, const char *text, size_t n) {
    memset(l, 0, sizeof *l);
    if (n < sizeof HEAD - 1 || n > VLIST_TEXT || memcmp(text, HEAD, sizeof HEAD - 1) || memchr(text, 0, n)) return -1;
    char line[PATH_MAX + 32];
    VItem *v = NULL;
    int ended = 0;
    unsigned seen = 0;
    for (const char *s = text + sizeof HEAD - 1, *end = text + n, *e; s < end; s = e + 1) {
        e = memchr(s, '\n', (size_t)(end - s));
        if (!e || ended || (size_t)(e - s) >= sizeof line) goto bad;
        memcpy(line, s, (size_t)(e - s));
        line[e - s] = 0;
        if (!strcmp(line, "end")) { ended = 1; continue; }
        char *a = strchr(line, ' ');
        if (!a || a == line || !a[1]) goto bad;
        *a++ = 0;
        if (!strcmp(line, "vault")) {
            if (!digits(a, 9) || (v && !whole(l, v)) || l->n == VLIST_MAX || (l->n == 0) != !strcmp(a, "0")) goto bad;
            v = &l->v[l->n++];
            v->no = (unsigned)strtoul(a, NULL, 10);
            seen = 0;
        } else if (!v) {
            if (!strcmp(line, "gone")) { char nm[VLIST_NAME]; if (!vlist_name(a, nm) || strcmp(nm, a)) goto bad; memcpy(l->gone, nm, sizeof nm); }
            else if (!strcmp(line, "next") || !strcmp(line, "save")) { if (!digits(a, 9)) goto bad; *(line[0] == 'n' ? &l->next : &l->save) = (unsigned)strtoul(a, NULL, 10); }
        } else if (field(v, &seen, line, a)) goto bad;
    }
    if (!ended || !v || !whole(l, v)) goto bad;
    for (int i = 0; i < l->n; i++) if (l->v[i].no >= l->next) l->next = l->v[i].no + 1;
    if (!vlist_find(l, l->save)) l->save = 0;
    return 0;
bad:
    memset(l, 0, sizeof *l);
    return -1;
}

int vlist_text(const VList *l, char *out, size_t cap) {
    size_t o = 0;
#define PUT(...) do { int r_ = snprintf(out + o, cap - o, __VA_ARGS__); if (r_ < 0 || (size_t)r_ >= cap - o) return -1; o += (size_t)r_; } while (0)
    PUT(HEAD "next %u\nsave %u\n", l->next, l->save);
    if (l->gone[0]) PUT("gone %s\n", l->gone);
    for (int i = 0; i < l->n; i++) {
        const VItem *v = &l->v[i];
        PUT("vault %u\nname %s\ncolor %s\nicon %s\n", v->no, v->name, v->color, v->icon);
        if (v->typed) PUT("typed 1\n");
        if (v->used > 0) PUT("used %lld\n", v->used);
        PUT("kind %s\n", v->kind);
        if (v->path[0]) PUT("path %s\n", v->path);
        if (v->path[0] && v->disk[0]) PUT("disk %s\n", v->disk);
        if (v->vault[0]) PUT("id %s\n", v->vault);
        if (v->vault[0] && v->in) PUT("in-file 1\n");
    }
    PUT("end\n");
#undef PUT
    return (int)o;
}

/* the same vault: by its identity when both are known; one that hasn't said who it is yet, by its file */
static int same(const VItem *v, const VPlaceIs *p) {
    if (v->vault[0] && p->vault[0]) return !strcmp(v->vault, p->vault);
    return !strcmp(v->path, p->path);
}
static void take(VItem *v, const VPlaceIs *p) {
    snprintf(v->kind, sizeof v->kind, "%s", p->path[0] ? p->kind : "lvault");
    snprintf(v->path, sizeof v->path, "%s", p->path);
    snprintf(v->disk, sizeof v->disk, "%s", p->path[0] ? p->disk : "");
    snprintf(v->vault, sizeof v->vault, "%s", p->path[0] ? p->vault : "");
}

static void leaves(VList *l, int i) {
    if (l->save == l->v[i].no) l->save = 0;
    memcpy(l->gone, l->v[i].name, sizeof l->gone);
    vlist_drop(l, l->v[i].no);
}

int vlist_settle(VList *l, const VPlaceIs *now, const VPlaceIs *old, const char *def, int def_there, int *other) {
    VItem *p = &l->v[0];
    *other = -1;
    if (!l->n) return VLS_RIGHT;
    int gone = !now->path[0] && p->path[0] && !def_there;    /* no record at all, and no .lvault of always: the record was lost */
    if (!gone && same(p, now)) { take(p, now); return VLS_RIGHT; }
    if (gone) return VLS_BACK;
    int theirs = 0, in = -1;                                 /* the one of the others with that identity, and the one with that file */
    for (int i = 1; now->path[0] && i < l->n; i++) { if (now->vault[0] && !strcmp(l->v[i].vault, now->vault)) theirs = i; if (!strcmp(l->v[i].path, now->path)) in = i; }
    /* its own file, with an identity that nobody has: another computer gave it one, or the list wasn't written when it got it */
    if (now->path[0] && !strcmp(p->path, now->path)) in = 0;
    if (!in && !theirs) { take(p, now); return VLS_RIGHT; }
    /* Converted: what "place" keeps as the old one is the principal that the list knows, and it has the mark of the conversion. A file of one of the
     * list that has another vault in it now isn't that one's any more: its own was moved or deleted. It leaves the list, it is told, and it is added
     * again where its file is. Known only of one whose identity was in its file: the rest may have another each time that they are opened, so there it is that very
     * vault. If it has that one's identity it is that one, opened */
    VPlaceIs o = *old;
    if (!strcmp(o.path, def)) o.path = "";
    int from = old->path[0] && !theirs && same(p, &o);
    if (from && in > 0 && (now->made || (now->vault[0] && l->v[in].vault[0] && l->v[in].in))) { leaves(l, in); in = -1; }
    if (from && in < 0 && now->made) { take(p, now); return VLS_RIGHT; }
    /* the file of one of the list, and the identity of another, or of nobody: never two with one file (that isn't a list, whole()). Who it is, is
     * looked at when it is opened (vplace.c whose_ok) */
    if (in >= 0 && in != theirs) { *other = in ? in : theirs; return VLS_BACK; }
    if (!now->path[0] || strcmp(now->kind, "kdbx")) {        /* a .lvault: it can only be the principal. The one that was goes on in the list */
        VItem was = *p;
        take(p, now);
        if (was.path[0] && !strcmp(was.kind, "kdbx") && l->n < VLIST_MAX) {
            VItem *n = &l->v[*other = l->n++];
            *n = was;
            n->no = l->next++;
            snprintf(p->color, sizeof p->color, "%s", vlist_color_for(*other));
        }
        return VLS_SWAP;
    }
    for (int i = 1; i < l->n; i++) if (same(&l->v[i], now)) { *other = i; take(&l->v[i], now); return VLS_BACK; }
    if (l->n < VLIST_MAX) {
        VItem *n = &l->v[*other = l->n];
        memset(n, 0, sizeof *n);
        take(n, now);
        n->no = l->next++;
        vlist_name_of_file(n->path, n->name);
        snprintf(n->color, sizeof n->color, "%s", vlist_color_for(l->n));
        snprintf(n->icon, sizeof n->icon, "%s", vlist_icon_or(NULL));
        l->n++;
    }
    return VLS_BACK;
}
