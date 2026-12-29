/* vlist_test.c — the list of vaults (src/vault/vlist.c): its text both ways, what isn't a list, any bytes at all, and what the
 * start does when the list and "place" don't agree (docs/PASSWORDS-VAULTS.md, 9). */
#include "../src/vault/vlist.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int good, bad;
#define OK(c) do { if (c) good++; else { bad++; printf("FAIL %d: %s\n", __LINE__, #c); } } while (0)
#define ID_A "0123456789abcdef0123456789abcdef"
#define ID_B "fedcba9876543210fedcba9876543210"
#define ID_C "00000000000000000000000000000c0c"
#define DEF "/home/p/.local/share/lordos/vault/contrasenas.lvault"

static char text[VLIST_TEXT];

static VItem item(unsigned no, const char *name, const char *path, const char *id) {
    VItem v;
    memset(&v, 0, sizeof v);
    v.no = no;
    snprintf(v.name, sizeof v.name, "%s", name);
    snprintf(v.color, sizeof v.color, "%s", vlist_color_for((int)no));
    snprintf(v.icon, sizeof v.icon, "%s", no ? "briefcase" : "person");
    snprintf(v.kind, sizeof v.kind, "%s", path[0] ? "kdbx" : "lvault");
    snprintf(v.path, sizeof v.path, "%s", path);
    snprintf(v.vault, sizeof v.vault, "%s", id);
    return v;
}
static VList *two(const char *path, const char *id) {
    static VList l;
    memset(&l, 0, sizeof l);
    l.n = 2;
    l.next = 2;
    l.v[0] = item(0, "Personal", path, id);
    l.v[1] = item(1, "Trabajo", "/home/p/Passwords/Trabajo.kdbx", ID_B);
    return &l;
}
static int parse(const char *t) { static VList l; return vlist_parse(&l, t, strlen(t)); }

static void round_trip(void) {
    VList *l = two("/home/p/Passwords/P.kdbx", ID_A);
    static VList b;
    l->v[1].typed = 1;
    l->v[1].used = 1766900000;
    snprintf(l->v[1].disk, PATH_MAX, "/media/p/USB");
    l->save = 1;
    int n = vlist_text(l, text, sizeof text);
    OK(n > 0 && !vlist_parse(&b, text, (size_t)n));
    OK(b.n == 2 && b.next == 2 && b.save == 1 && b.v[1].typed && b.v[1].used == 1766900000 && !strcmp(b.v[1].disk, "/media/p/USB"));
    OK(!strcmp(b.v[0].name, "Personal") && !strcmp(b.v[1].vault, ID_B) && !strcmp(b.v[0].path, "/home/p/Passwords/P.kdbx"));
    for (int i = 0; i < n; i++) OK(vlist_parse(&b, text, (size_t)i) == -1 && b.n == 0);      /* cut anywhere: no list */
    /* sixteen, with the longest paths there may be, and one more */
    static VList f;
    memset(&f, 0, sizeof f);
    for (int i = 0; i < VLIST_MAX; i++) {
        char p[PATH_MAX], id[33];
        int o = snprintf(p, sizeof p, "/home/p/%02d", i);
        memset(p + o, 'x', (size_t)(PATH_MAX - 70 - o));
        p[PATH_MAX - 70] = 0;
        snprintf(id, sizeof id, "%032x", i + 1);
        f.v[f.n++] = item((unsigned)i, "Name", p, id);
        snprintf(f.v[i].disk, PATH_MAX, "%s", p);
    }
    f.next = VLIST_MAX;
    n = vlist_text(&f, text, sizeof text);
    OK(n > 0 && !vlist_parse(&b, text, (size_t)n) && b.n == VLIST_MAX);
    OK(vlist_text(&f, text, 1000) == -1);
    vlist_drop(&b, 3);
    OK(b.n == VLIST_MAX - 1 && !vlist_find(&b, 3) && vlist_find(&b, 4));
}

#define V0 "vault 0\nname A\ncolor #0a84ff\nicon lock\nkind lvault\n"
#define V1 "vault 1\nname B\ncolor #0a84ff\nicon lock\nkind kdbx\npath /home/p/b.kdbx\n"
#define H "lordos-vaults 1\nnext 5\nsave 0\n"
static void strict(void) {
    OK(!parse(H V0 V1 "end\n"));
    OK(!parse(H V0 V1 "later something\nend\n"));                    /* a word of a later version */
    static const char *const no[] = {
        "", "lordos-vaults 2\n" V0 "end\n", H "end\n", H V1 "end\n", H V0 V1, H V0 "end\nmore 1\n", H V0 V0 "end\n",
        H V0 V1 V1 "end\n", H V0 "vault 1\nname B\n" "end\n",
        H V0 "vault 1\nname B\ncolor red\nicon lock\nkind kdbx\npath /b\nend\n",
        H V0 "vault 1\nname B\ncolor #0a84ff\nicon lock\nkind kdbx\nend\n",                 /* no path */
        H V0 "vault 1\nname B\ncolor #0a84ff\nicon lock\nkind lvault\npath /b\nend\n",      /* a .lvault that isn't the principal */
        H V0 "vault 1\nname B\ncolor #0a84ff\nicon lock\nkind kdbx\npath b.kdbx\nend\n",
        H V0 "vault 1\nname B\ncolor #0a84ff\nicon lock\nkind kdbx\npath /b\x01\nend\n",
        H V0 "vault 1\nname B\ncolor #0a84ff\nicon lock\nkind kdbx\npath /b\nid ../../x\nend\n",
        H V0 "vault -1\nname B\nend\n", H V0 "vault 1\nname  B\nend\n", H V0 "vault 1\nname\nend\n", H "\n" V0 "end\n",
        H V0 "vault 1\nname B\ncolor #0a84ff\nicon lock\nkind kdbx\npath /b\nused 99999999999999999999\nend\n",
    };
    for (size_t i = 0; i < sizeof no / sizeof *no; i++) { if (!parse(no[i])) printf("case %zu\n", i); OK(parse(no[i]) == -1); }
    static VList l;
    OK(!vlist_parse(&l, H V0 V1 "end\n", strlen(H V0 V1 "end\n")) && l.next == 5);
    const char *lo = "lordos-vaults 1\nnext 1\nsave 9\n" V0 V1 "end\n";
    OK(!vlist_parse(&l, lo, strlen(lo)) && l.next == 2 && l.save == 0);      /* a number that would be given twice; one that isn't there */
    const char *ic = "lordos-vaults 1\nnext 1\nsave 0\nvault 0\nname A\ncolor #0a84ff\nicon rocket\nkind lvault\nend\n";
    OK(!vlist_parse(&l, ic, strlen(ic)) && !strcmp(l.v[0].icon, "lock"));
}

static void names(void) {
    char o[VLIST_NAME];
    OK(vlist_name("  Trabajo  ", o) && !strcmp(o, "Trabajo"));
    OK(vlist_name("a\nb\tc", o) && !strcmp(o, "a b c"));
    OK(vlist_name("ni\xc3\xb1o \xe4\xb8\xad \xf0\x9f\x98\x80", o) && !strcmp(o, "ni\xc3\xb1o \xe4\xb8\xad \xf0\x9f\x98\x80"));
    OK(vlist_name("a\xe2\x80\xae" "b\xe2\x81\xa6" "c", o) && !strcmp(o, "abc"));       /* what turns the text round */
    OK(vlist_name("a\xff\xc3", o) && !strcmp(o, "a"));
    OK(!vlist_name("", o) && !vlist_name("   ", o) && !vlist_name("\x01\x02", o) && !vlist_name(NULL, o));
    char big[400];
    memset(big, 0, sizeof big);
    for (int i = 0; i < 100; i++) strcat(big, "\xc3\xb1");
    OK(vlist_name(big, o) && strlen(o) <= VLIST_NAME - 1 && strlen(o) % 2 == 0);
    vlist_name_of_file("/x/y/Trabajo de Ana.kdbx", o);
    OK(!strcmp(o, "Trabajo de Ana"));
    vlist_name_of_file("/x/y/.kdbx", o);
    OK(o[0]);
    OK(vlist_color_ok("#0a84ff") && !vlist_color_ok("#0A84FF") && !vlist_color_ok("red") && !vlist_color_ok(NULL));
}

static VPlaceIs at(const char *kind, const char *path, const char *id) { VPlaceIs p = { kind, path, "", id, 0 }; return p; }
static VPlaceIs from_old(VPlaceIs p) { p.made = 1; return p; }
static int again_(const VList *l) { static VList b; int n = vlist_text(l, text, sizeof text); return n > 0 && !vlist_parse(&b, text, (size_t)n) && b.n == l->n; }
static void settle(void) {
    VPlaceIs none = at("", "", ""), p;
    int o;
    VList *l = two("/home/p/Passwords/P.kdbx", ID_A);
    p = at("kdbx", "/home/p/Passwords/P.kdbx", ID_A);
    OK(vlist_settle(l, &p, &none, DEF, 0, &o) == VLS_RIGHT && o == -1 && l->n == 2);
    /* moved by the version of before: the same vault, somewhere else */
    p = at("kdbx", "/home/p/Other/P.kdbx", ID_A);
    OK(vlist_settle(l, &p, &none, DEF, 0, &o) == VLS_RIGHT && !strcmp(l->v[0].path, "/home/p/Other/P.kdbx"));
    /* "Open Another…" of the version of before, on one of the list */
    p = at("kdbx", "/home/p/Passwords/Trabajo.kdbx", ID_B);
    OK(vlist_settle(l, &p, &none, DEF, 0, &o) == VLS_BACK && o == 1 && l->n == 2 && !strcmp(l->v[0].path, "/home/p/Other/P.kdbx"));
    /* on one the list doesn't know */
    p = at("kdbx", "/home/p/New One.kdbx", ID_C);
    OK(vlist_settle(l, &p, &none, DEF, 0, &o) == VLS_BACK && o == 2 && l->n == 3 && l->v[2].no == 2 && l->next == 3 && !strcmp(l->v[2].name, "New One"));
    OK(!strcmp(l->v[0].vault, ID_A));
    /* converted, and "place" says so: the principal is the new file */
    VPlaceIs old = at("lvault", DEF, "");
    l = two("", "");
    p = from_old(at("kdbx", "/home/p/Passwords/N.kdbx", ID_C));
    OK(vlist_settle(l, &p, &old, DEF, 1, &o) == VLS_RIGHT && !strcmp(l->v[0].path, "/home/p/Passwords/N.kdbx") && !strcmp(l->v[0].kind, "kdbx") && l->n == 2 && !l->gone[0]);
    /* the same, and the new file has the name of one of the list, whose file was moved or deleted: that one leaves the list, and it is told */
    for (int in = 0; in < 2; in++) {
        l = two("", "");
        l->save = 1;
        l->v[1].in = in;
        p = from_old(at("kdbx", "/home/p/Passwords/Trabajo.kdbx", ID_C));
        OK(vlist_settle(l, &p, &old, DEF, 1, &o) == VLS_RIGHT && o == -1 && l->n == 1 && !l->save && !strcmp(l->v[0].path, "/home/p/Passwords/Trabajo.kdbx") && !strcmp(l->v[0].vault, ID_C) && !strcmp(l->gone, "Trabajo") && again_(l));
    }
    /* without the mark of a conversion the two are in the list */
    l = two("", "");
    p = at("kdbx", "/home/p/Passwords/N.kdbx", ID_C);
    OK(vlist_settle(l, &p, &old, DEF, 1, &o) == VLS_BACK && l->n == 3 && o == 2 && !l->v[0].path[0] && !strcmp(l->v[0].kind, "lvault") && !strcmp(l->v[2].path, "/home/p/Passwords/N.kdbx") && !l->gone[0] && again_(l));
    /* on one of the list that never said who it is: that version gives it another identity each time. It is that one */
    l = two("", "");
    p = at("kdbx", "/home/p/Passwords/Trabajo.kdbx", ID_C);
    OK(vlist_settle(l, &p, &old, DEF, 1, &o) == VLS_BACK && l->n == 2 && o == 1 && !l->v[0].path[0] && !strcmp(l->v[1].vault, ID_B) && !strcmp(l->v[1].name, "Trabajo") && !l->gone[0] && again_(l));
    /* on one whose identity is in its file: the file there is another vault's now. The .lvault and that one are in the list, and the one that isn't there any more is told */
    l = two("", "");
    l->v[1].in = 1;
    l->save = 1;
    OK(vlist_settle(l, &p, &old, DEF, 1, &o) == VLS_BACK && l->n == 2 && o == 1 && !l->save && !l->v[0].path[0] && !strcmp(l->v[1].vault, ID_C) && l->v[1].no == 2 && !strcmp(l->v[1].path, "/home/p/Passwords/Trabajo.kdbx") && !strcmp(l->gone, "Trabajo") && again_(l));
    /* a name to tell stays until it is seen, and one that isn't as it is written here is no list */
    static VList g;
    int gn = vlist_text(l, text, sizeof text);
    OK(gn > 0 && !vlist_parse(&g, text, (size_t)gn) && !strcmp(g.gone, "Trabajo"));
    char *gl = strstr(text, "gone Trabajo");
    if (gl) { gl[5] = ' '; OK(vlist_parse(&g, text, (size_t)gn) == -1); } else OK(0);
    /* that one itself, with the .lvault kept as the old one and without the mark: it isn't a conversion */
    l = two("", "");
    p = at("kdbx", "/home/p/Passwords/Trabajo.kdbx", ID_B);
    OK(vlist_settle(l, &p, &old, DEF, 1, &o) == VLS_BACK && l->n == 2 && !l->v[0].path[0] && !strcmp(l->v[1].vault, ID_B) && again_(l));
    p = at("kdbx", "/home/p/Moved.kdbx", ID_B);
    OK(vlist_settle(l, &p, &old, DEF, 1, &o) == VLS_BACK && l->n == 2 && !l->v[0].path[0] && again_(l));
    /* no identity yet: by its file */
    l = two("/home/p/P.kdbx", "");
    p = at("kdbx", "/home/p/P.kdbx", ID_A);
    OK(vlist_settle(l, &p, &none, DEF, 0, &o) == VLS_RIGHT && !strcmp(l->v[0].vault, ID_A));
    /* the principal is the .lvault of always, and nothing changed */
    l = two("", "");
    OK(vlist_settle(l, &none, &none, DEF, 1, &o) == VLS_RIGHT && !l->v[0].path[0] && o == -1);
    /* the record is lost: the list knows where the principal is */
    l = two("/home/p/P.kdbx", ID_A);
    OK(vlist_settle(l, &none, &none, DEF, 0, &o) == VLS_BACK && o == -1 && !strcmp(l->v[0].path, "/home/p/P.kdbx"));
    /* gone back to the .lvault of before its conversion: it is the principal, and the .kdbx goes on in the list */
    l = two("/home/p/P.kdbx", ID_A);
    OK(vlist_settle(l, &none, &none, DEF, 1, &o) == VLS_SWAP && o == 2 && !l->v[0].path[0] && !strcmp(l->v[0].kind, "lvault") && !strcmp(l->v[2].path, "/home/p/P.kdbx") && l->v[2].no == 2);
    /* no room: the vault in "place" can't be added, and the principal is put back all the same */
    l = two("/home/p/P.kdbx", ID_A);
    while (l->n < VLIST_MAX) { char q[40], id[33]; snprintf(q, sizeof q, "/home/p/%d.kdbx", l->n); snprintf(id, sizeof id, "%032x", l->n); l->v[l->n] = item((unsigned)l->n, "x", q, id); l->n++; }
    p = at("kdbx", "/home/p/z.kdbx", ID_C);
    OK(vlist_settle(l, &p, &none, DEF, 0, &o) == VLS_BACK && o == -1 && l->n == VLIST_MAX);
    /* the principal's file, with another identity (another computer wrote it, or the list wasn't written that time): it is the principal */
    l = two("/home/p/P.kdbx", ID_A);
    p = at("kdbx", "/home/p/P.kdbx", ID_C);
    OK(vlist_settle(l, &p, &none, DEF, 0, &o) == VLS_RIGHT && o == -1 && l->n == 2 && !strcmp(l->v[0].vault, ID_C) && !strcmp(l->v[0].path, "/home/p/P.kdbx") && again_(l));
    /* but not with the identity of another of the list: a copy of that one was put in its place. Nobody's file changes */
    l = two("/home/p/P.kdbx", ID_A);
    p = at("kdbx", "/home/p/P.kdbx", ID_B);
    OK(vlist_settle(l, &p, &none, DEF, 0, &o) == VLS_BACK && l->n == 2 && !strcmp(l->v[0].vault, ID_A) && !strcmp(l->v[1].path, "/home/p/Passwords/Trabajo.kdbx") && again_(l));
    /* another's file with an identity nobody knows: never two with one file, which wouldn't be a list at the next start */
    l = two("/home/p/P.kdbx", ID_A);
    p = at("kdbx", "/home/p/Passwords/Trabajo.kdbx", ID_C);
    OK(vlist_settle(l, &p, &none, DEF, 0, &o) == VLS_BACK && l->n == 2 && !strcmp(l->v[0].path, "/home/p/P.kdbx") && !strcmp(l->v[1].vault, ID_B) && again_(l));
    /* and what comes out can be written, and read */
    static VList b;
    int n = vlist_text(l, text, sizeof text);
    OK(n > 0 && !vlist_parse(&b, text, (size_t)n));
}

/* anything at all, and lists with some bytes changed: what is taken for a list is one that can be written again the same */
static unsigned x = 12345;
static unsigned rnd(void) { x = x * 1103515245u + 12345u; return (x >> 16) & 0x7fff; }
static void fuzz(void) {
    static VList l, b;
    static char again[VLIST_TEXT], twice[VLIST_TEXT];
    VList *s = two("/home/p/Passwords/P.kdbx", ID_A);
    int n = vlist_text(s, text, sizeof text), taken = 0;
    for (int i = 0; i < 200000; i++) {
        char *t = malloc((size_t)n);
        size_t m = (size_t)n;
        if (i % 4 == 0) { m = rnd() % (unsigned)n; for (size_t k = 0; k < m; k++) t[k] = (char)rnd(); if (m > 16 && i % 8 == 0) memcpy(t, "lordos-vaults 1\n", 16); }
        else { memcpy(t, text, m); for (int k = 0; k <= i % 5; k++) t[rnd() % (unsigned)n] = i % 3 ? "\n 0a/-#"[rnd() % 7] : (char)rnd(); }
        if (!vlist_parse(&l, t, m)) {
            taken++;
            int k = vlist_text(&l, again, sizeof again);
            if (k <= 0 || vlist_parse(&b, again, (size_t)k) || vlist_text(&b, twice, sizeof twice) != k || memcmp(again, twice, (size_t)k)) { OK(!"a list that isn't the same once written"); free(t); return; }
        }
        free(t);
    }
    OK(taken > 100);
}

int main(void) {
    round_trip();
    strict();
    names();
    settle();
    fuzz();
    printf("vlist: %d/%d\n", good, good + bad);
    return bad != 0;
}
