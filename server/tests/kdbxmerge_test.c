/* kdbxmerge_test.c — nothing a person typed disappears (src/vault/kdbxmap.c kmap_merge; docs/PASSWORDS-KDBX.md section 7).
 *
 * First the cases of the review of 2026-12-26, one by one. Then whole stories at random, always the same ones: two computers
 * with LordOS and another program share a file through a service that copies it, and writes over it when it is late. Their
 * clocks may be years apart. At the end every value somebody typed is looked for:
 *   - one nobody replaced is what the item has now; or another one is, that one is in its past, and somebody was asked;
 *   - one that was replaced is in the item's past, unless the file's own limits say otherwise;
 *   - none is in another item;
 *   - an item isn't in the Trash, or gone, if whoever put it there hadn't seen what it had;
 *   - and the two computers have the same.
 * One thing is counted and not a failure: an item somebody took out of the Trash that is in it again, because a file from when it
 * was there came late and no version that is left says which was first. Nothing is lost, and it is a handful in ten thousand.
 *
 *     build/kdbxmerge-test [STORIES] [FIRST]        kdbxmerge-test 1 4711: only that one, told step by step
 *
 * And for tests/kdbxmerge_cli.sh, where other programs change the files (the password goes on the command line):
 *     kdbxmerge-test file make OUT PW [nobin]       three items, one in the Trash (or with no Trash yet), saved by LordOS
 *     kdbxmerge-test file edit IN OUT PW N TEXT     item N's password, as LordOS changes and saves it ("": deleted for good)
 *     kdbxmerge-test file merge LAST OURS THEIRS OUT PW     what LordOS makes of the two, and what it says */
#include "vault/kdbxmap.h"
#include "vault/smem.h"
#include "vault/vcrypto.h"
#include "vault/vjson.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

extern long sm_test_fail;          /* import_smem_shim.c: the allocation that fails */
#define T0 1798000000
static const uint8_t COMP[32] = { 9 };
static int fails, total, loud;
static void check_(int ok, const char *what, int line) { total++; if (!ok && ++fails < 40) printf("FAIL line %d: %s\n", line, what); }
#define ok(c, w) check_(!!(c), w, __LINE__)
/* the same marks and ids every time, so that a story is always the same one */
static unsigned long long rnd = 1;
int __wrap_vc_random(void *p, size_t n) { for (size_t i = 0; i < n; i++) { rnd = rnd * 6364136223846793005ull + 1442695040888963407ull; ((uint8_t *)p)[i] = (uint8_t)(rnd >> 56); } return 0; }
static int eq(const char *a, const char *b) { return a && b && !strcmp(a, b); }

static void copy_doc(KdbxDoc *d, KdbxDoc *to) {              /* through a real file */
    uint8_t *f;
    size_t n;
    char err[64] = "";
    d->kdf = (KdbxKdf){ KDBX_KDF_AES, 1, 0, 1 };
    if (kdbxw_write(d, COMP, &f, &n, err, sizeof err) || kdbxw_open(to, f, n, COMP, err, sizeof err)) { printf("a file that can't be written or read: %s\n", err); exit(1); }
    sm_free(f);
}
static void uuid_n(int n, uint8_t u[16]) { memset(u, 0, 16); u[0] = 0xe0; u[14] = (uint8_t)(n >> 8); u[15] = (uint8_t)n; }
static void hex_of(const uint8_t u[16], char o[33]) { for (int i = 0; i < 16; i++) snprintf(o + 2 * i, 3, "%02x", u[i]); }
static XNode *entry(const KdbxDoc *d, int n) { uint8_t u[16]; uuid_n(n, u); return kdbxw_find(d, "Entry", u); }
static const char *val(const KdbxDoc *d, int n) { XNode *e = entry(d, n); const char *s = e ? kdbxw_str(e, "Password", NULL) : NULL; return s ? s : ""; }
static int past(const KdbxDoc *d, int n) { XNode *h = entry(d, n) ? xml_child(entry(d, n), "History") : NULL; return h ? h->nkids : 0; }
static int text_in(const XNode *n, const char *s) {
    if (n->tlen && !strcmp(n->text, s)) return 1;
    for (int i = 0; i < n->nkids; i++) if (text_in(n->kids[i], s)) return 1;
    return 0;
}
static int holds(const KdbxDoc *d, int n, const char *s) { XNode *e = entry(d, n); return e && text_in(e, s); }

/* what LordOS does: the view, changed and stored */
enum { ED_PASSWORD, ED_NOTES, ED_TAG, ED_ATT, ED_CAT, ED_TRASH, ED_BACK, ED_DELETE };
static void lord(KdbxDoc *d, int n, int what, const char *v, int64_t now) {
    VModel m;
    uint8_t u[16];
    char id[33];
    uuid_n(n, u);
    hex_of(u, id);
    if (kmap_load(&m, d)) exit(1);
    VEntry *e = vm_find(&m, id);
    if (e) {
        if (what == ED_PASSWORD) for (int i = 0; i < e->nf; i++) if (!strcmp(e->f[i].k, "password")) { sm_free(e->f[i].v); e->f[i].v = sm_strdup(v); }
        if (what == ED_NOTES) { sm_free(e->notes); e->notes = sm_strdup(v); }
        if (what == ED_TAG) { e->tags = sm_realloc(e->tags, sizeof *e->tags * (size_t)(e->ntags + 1)); e->tags[e->ntags++] = sm_strdup(v); }
        if (what == ED_ATT) {
            e->att = sm_realloc(e->att, sizeof *e->att * (size_t)(e->natt + 1));
            VAtt *a = &e->att[e->natt++];
            memset(a, 0, sizeof *a);
            a->name = sm_strdup(v);
            a->mime = sm_strdup("text/plain");
            kmap_set_bin(a, e->id, (const uint8_t *)v, strlen(v), kdbxw_bin(d, (const uint8_t *)v, strlen(v), 0));
        }
        if (what == ED_CAT) { sm_free(e->cat); e->cat = sm_strdup(v); }
        if (what == ED_TRASH) e->trash = now;
        if (what == ED_BACK) e->trash = 0;
        if (what == ED_DELETE) vm_remove(&m, id); else e->modified = now;
    }
    if (kmap_store(d, &m, now)) exit(1);
    vm_free(&m);
}
static void lord_new(KdbxDoc *d, int n, const char *cat, const char *v, int64_t now) {
    uint8_t u[16];
    char j[400], id[33], err[32];
    VModel m;
    Vj p;
    uuid_n(n, u);
    hex_of(u, id);
    snprintf(j, sizeof j, "{\"id\":\"%s\",\"cat\":\"%s\",\"title\":\"item %d\",\"created\":%lld,\"modified\":%lld,\"f\":[{\"k\":\"username\",\"t\":\"text\",\"v\":\"u%s\"},{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"%s\"}]}", id, cat, n, (long long)now, (long long)now, v, v);
    if (kmap_load(&m, d) || vj_parse(&p, j, strlen(j)) || vm_upsert(&m, &p, 0, NULL, err, sizeof err) || kmap_store(d, &m, now)) exit(1);
    vj_free(&p);
    vm_free(&m);
}
/* what another program does */
static void other(KdbxDoc *d, int n, const char *key, const char *v, int64_t now) {
    XNode *e = entry(d, n);
    if (!e) return;
    kdbxw_history_push(e, -1);
    if (!strcmp(key, "AutoType")) {
        if (!xml_child(e, "AutoType")) kdbxw_child_set(e, "AutoType", "");
        kdbxw_child_set(xml_child(e, "AutoType"), "DefaultSequence", v);
    } else if (key[0] == '<') kdbxw_child_set(e, key + 1, v);
    else kdbxw_str_set(e, key, v, 1);
    kdbxw_time_set(e, "LastModificationTime", now);
}

/* ---- the cases of the review ---- */

typedef struct { KdbxDoc o, t; KSnap b; KMerge r; } Two;
static void start(Two *w) {                                  /* one file with three items, saved by LordOS, in two places */
    memset(w, 0, sizeof *w);
    if (kdbxw_new(&w->o, "P", T0)) exit(1);
    for (int i = 1; i <= 3; i++) lord_new(&w->o, i, "internet", "first", T0);
    ok(!kmap_rev_new(&w->o), "a mark");
    copy_doc(&w->o, &w->t);
    ok(!ksnap_take(&w->b, &w->o) && w->b.rev[0] && !w->b.ext, "the version both have");
}
static int merge(Two *w, const KSnap *b) { kmerge_free(&w->r); return kmap_merge(&w->t, &w->o, b, NULL, 0, T0 + 9000, &w->r); }
static void end(Two *w) { kmerge_free(&w->r); ksnap_free(&w->b); kdbxw_free(&w->o); kdbxw_free(&w->t); memset(w, 0, sizeof *w); }
static int asked(const KMerge *r, int n) { uint8_t u[16]; uuid_n(n, u); for (int i = 0; i < r->n; i++) if (!memcmp(r->v[i].id, u, 16)) return r->v[i].kind; return 0; }
static int trashed(const KdbxDoc *d, int n) {
    VModel m;
    uint8_t u[16];
    char id[33];
    uuid_n(n, u);
    hex_of(u, id);
    if (kmap_load(&m, d)) exit(1);
    VEntry *e = vm_find(&m, id);
    int r = e && e->trash;
    vm_free(&m);
    return r;
}

static void cases(void) {
    Two w;
    KSnap s;
    /* 1. we saved, and a file made from the version before took its place: with what each side changed, whatever the clocks say */
    for (int skew = -1; skew <= 1; skew += 2) {
        start(&w);
        lord(&w.o, 1, ED_PASSWORD, "ours", T0 + 50);
        lord(&w.o, 2, ED_NOTES, "our notes", T0 + 50);
        lord_new(&w.o, 7, "internet", "new here", T0 + 50);
        ok(!kmap_rev_new(&w.o) && !ksnap_take(&s, &w.o), "saved");
        other(&w.t, 1, "Password", "theirs", T0 + 50 + skew * 40000000);
        other(&w.t, 3, "Password", "only theirs", T0 + 60);
        ok(!kmap_seen(&w.t, s.rev) && kmap_seen(&w.t, w.b.rev), "it hasn't seen our last save, and has the one before");
        for (int known = 0; known < 2; known++) {            /* with the version both come from, and with none */
            KdbxDoc keep;
            copy_doc(&w.t, &keep);
            ok(!merge(&w, known ? &w.b : NULL) && w.r.touched, "merged");
            ok(holds(&w.t, 1, "ours") && holds(&w.t, 1, "theirs") && asked(&w.r, 1) == KC_BOTH, "both changed it: both are there, and it is told");
            ok(eq(val(&w.t, 1), skew < 0 ? "ours" : "theirs"), "the later date is only who stays");
            ok(eq(kdbxw_str(entry(&w.t, 2), "Notes", NULL), "our notes") && !asked(&w.r, 2), "ours, and nobody is asked");
            ok(eq(val(&w.t, 3), "only theirs") && !asked(&w.r, 3) && eq(val(&w.t, 7), "new here"), "theirs, and the new one");
            ok(kmap_seen(&w.t, s.rev) && kmap_seen(&w.t, w.b.rev), "it has seen both");
            kdbxw_free(&w.t);
            w.t = keep;
        }
        ksnap_free(&s);
        end(&w);
    }
    /* 3. a clock that is behind undoes nothing */
    start(&w);
    other(&w.t, 1, "Password", "good", T0 - 90000000);
    ok(!merge(&w, &w.b) && eq(val(&w.t, 1), "good") && !w.r.n && !w.r.touched, "theirs, though its date is before ours");
    ok(!merge(&w, NULL) && eq(val(&w.t, 1), "good") && !w.r.n, "the same with nothing to compare with");
    end(&w);
    /* 4. they put the category in the bin; we were working in it */
    start(&w);
    lord(&w.o, 1, ED_PASSWORD, "ours", T0 + 5);
    lord_new(&w.o, 7, "internet", "new here", T0 + 5);
    ok(!kdbxw_recycle(&w.t, entry(&w.t, 1)->parent, "Bin", T0 + 9) && !merge(&w, &w.b), "merged");
    ok(!trashed(&w.t, 1) && !trashed(&w.t, 7) && trashed(&w.t, 2) && asked(&w.r, 1) == KC_DELETED_THERE && asked(&w.r, 7) == KC_DELETED_THERE && !asked(&w.r, 2), "what was changed isn't in the Trash, and it is told");
    end(&w);
    /* the other way round: we did, and they were */
    start(&w);
    ok(!kdbxw_recycle(&w.o, entry(&w.o, 1)->parent, "Bin", T0 + 9), "in the bin");
    other(&w.t, 1, "Password", "theirs", T0 + 5);
    ok(!merge(&w, &w.b) && !trashed(&w.t, 1) && trashed(&w.t, 2) && asked(&w.r, 1) == KC_DELETED_HERE, "nor theirs");
    end(&w);
    /* 5. each side made its own bin */
    start(&w);
    lord(&w.o, 1, ED_TRASH, NULL, T0 + 5);
    ok(!kdbxw_recycle(&w.t, entry(&w.t, 2), "Their bin", T0 + 6) && !merge(&w, &w.b) && trashed(&w.t, 1) && trashed(&w.t, 2) && !trashed(&w.t, 3), "one bin, with both");
    {
        VModel m;
        ok(!kmap_load(&m, &w.t) && !strstr(m.cats, "Recycle") && !strstr(m.cats, "bin"), "and no category called like it");
        vm_free(&m);
    }
    end(&w);
    start(&w);
    lord(&w.o, 1, ED_TRASH, NULL, T0 + 5);
    other(&w.t, 2, "Password", "x", T0 + 5);
    ok(!merge(&w, &w.b) && trashed(&w.t, 1) && !trashed(&w.t, 2), "only we had one");
    end(&w);
    /* 6. what nobody here knows counts */
    static const char *const odd[] = { "AutoType", "<Another", "<OverrideURL" };
    for (int i = 0; i < 3; i++) {
        start(&w);
        other(&w.t, 1, odd[i], "typed there", T0 + 5);
        lord(&w.o, 1, ED_DELETE, NULL, T0 + 6);
        ok(!merge(&w, &w.b) && holds(&w.t, 1, "typed there") && asked(&w.r, 1) == KC_DELETED_HERE, odd[i]);
        end(&w);
        start(&w);
        other(&w.t, 1, odd[i], "typed there", T0 + 5);
        lord(&w.o, 1, ED_PASSWORD, "ours", T0 + 6);
        ok(!merge(&w, &w.b) && holds(&w.t, 1, "typed there") && holds(&w.t, 1, "ours") && asked(&w.r, 1), odd[i]);
        end(&w);
    }
    /* and what other programs write in every entry when they save doesn't */
    start(&w);
    for (int i = 1; i <= 3; i++) {
        XNode *e = entry(&w.t, i);
        kdbxw_child_set(e, "AutoType", "");
        kdbxw_child_set(xml_child(e, "AutoType"), "Enabled", "True");
        kdbxw_child_set(xml_child(e, "AutoType"), "DataTransferObfuscation", "0");
        kdbxw_child_set(xml_child(e, "AutoType"), "DefaultSequence", "");
        kdbxw_child_set(e, "IconID", "0");
        kdbxw_child_set(e, "OverrideURL", "");
        kdbxw_child_set(e->parent, "IconID", "48");
        kdbxw_child_set(e->parent, "EnableAutoType", "null");
        kdbxw_time_set(e, "LastAccessTime", T0 + 77);
    }
    lord(&w.o, 1, ED_PASSWORD, "ours", T0 + 5);
    ok(!merge(&w, &w.b) && !w.r.n && !w.r.changed && eq(val(&w.t, 1), "ours"), "saving alone isn't a change");
    end(&w);
    /* 7. the other version is the other one, after more changes too */
    start(&w);
    lord(&w.o, 1, ED_PASSWORD, "ours", T0 + 50);
    other(&w.t, 1, "Password", "theirs", T0 + 40);
    ok(!merge(&w, &w.b) && w.r.n == 1 && w.r.v[0].mine && eq(val(&w.t, 1), "ours"), "asked");
    lord(&w.t, 1, ED_PASSWORD, "ours again", T0 + 60);
    {
        KConflict *c;
        uint8_t was[16];
        KdbxDoc again;
        char *p;
        copy_doc(&w.t, &again);                              /* locked and opened: the file remembers what was asked */
        ok(kmap_conflicts(&again, &c) == 1 && c[0].kind == KC_BOTH && c[0].mine == -1, "it is still asked");
        ok((p = kmap_past(&again, c[0].id, c[0].other)) && !strstr(p, "theirs") && strstr(p, "\"has\":true"), "shown without what is hidden");
        sm_free(p);
        ok(!kmap_swap(&again, c[0].id, c[0].other, T0 + 70, was) && eq(val(&again, 1), "theirs") && holds(&again, 1, "ours again") && holds(&again, 1, "ours"), "theirs, and ours in its past");
        ok(!kmap_swap(&again, c[0].id, was, T0 + 71, NULL) && eq(val(&again, 1), "ours again"), "and back");
        ok(!kmap_conflict_done(&again, &c[0]) && !kdbxw_custom(kdbxw_meta(&again), "LordOS_Conflicts"), "decided");
        sm_free(c);
        kdbxw_free(&again);
    }
    end(&w);
    /* 8. the past is as long as the file says; and what is being asked stays whatever it says */
    static const struct { const char *max; int left; } lim[] = { { "-1", 41 }, { "1000", 41 }, { "0", 1 }, { "3", 3 }, { "20", 20 }, { "", 20 } };
    for (int i = 0; i < 6; i++) for (int size = 0; size < 2; size++) {
        start(&w);
        kdbxw_child_set(kdbxw_meta(&w.o), "HistoryMaxItems", lim[i].max); kdbxw_child_set(kdbxw_meta(&w.t), "HistoryMaxItems", lim[i].max);
        if (size) { kdbxw_child_set(kdbxw_meta(&w.o), "HistoryMaxSize", "1"); kdbxw_child_set(kdbxw_meta(&w.t), "HistoryMaxSize", "1"); }
        for (int k = 0; k < 40; k++) { char v[16]; snprintf(v, sizeof v, "p%d", k); lord(&w.o, 1, ED_PASSWORD, v, T0 + 10 + k); }
        ok(past(&w.o, 1) == (size ? 0 : i == 2 ? 0 : lim[i].left > 40 ? 40 : lim[i].left), "as long as it says");
        other(&w.t, 1, "Password", "theirs", T0 + 5);
        ok(!merge(&w, &w.b) && holds(&w.t, 1, "theirs") && eq(val(&w.t, 1), "p39") && asked(&w.r, 1), "the other one stays");
        ok(past(&w.t, 1) == (size ? 1 : lim[i].left), "and no more than it says");
        end(&w);
    }
    /* 9. how the vault looks: its name (DatabaseName), and the colour and icon in the settings */
    {
        KLook l;
        char *s = kmap_look_put("{\"autolock\":60,\"color\":\"#000000\",\"x\\\"y\":[1,{\"color\":2}],\"s\":\"\\u00e1\"}", &(KLook){ "#0a84ff", "home", 3 });
        ok(eq(s, "{\"autolock\":60,\"x\\\"y\":[1,{\"color\":2}],\"s\":\"\\u00e1\",\"color\":\"#0a84ff\",\"icon\":\"home\",\"named\":3}"), "the rest of the settings stays");
        kmap_look(s, &l);
        ok(eq(l.color, "#0a84ff") && eq(l.icon, "home") && l.times == 3, "read back");
        kmap_look("[1", &l);
        ok(!l.color[0] && !l.icon[0] && !l.times, "nothing in what isn't settings");
        sm_free(s);
    }
#define NAMED(d, name, auto_, times) do { kdbxw_child_set(kdbxw_meta(d), "DatabaseName", name); kdbxw_custom_set(kdbxw_meta(d), "LordOS_Settings", "{\"autolock\":" auto_ ",\"color\":\"" name "\",\"named\":" times "}"); } while (0)
#define IS(name, auto_) (eq(xml_text(xml_child(kdbxw_meta(&w.t), "DatabaseName")), name) && strstr(kdbxw_custom(kdbxw_meta(&w.t), "LordOS_Settings"), "\"autolock\":" auto_) && strstr(kdbxw_custom(kdbxw_meta(&w.t), "LordOS_Settings"), "\"color\":\"" name "\""))
    start(&w);                                               /* given a name here; there, an item changed */
    NAMED(&w.o, "ours", "60", "1");
    other(&w.t, 1, "Password", "theirs", T0 + 5);
    ok(!merge(&w, &w.b) && IS("ours", "60") && w.r.touched && eq(val(&w.t, 1), "theirs"), "our name");
    end(&w);
    start(&w);                                               /* named there */
    NAMED(&w.t, "theirs", "300", "1");
    lord(&w.o, 1, ED_PASSWORD, "ours", T0 + 5);
    ok(!merge(&w, &w.b) && IS("theirs", "300") && eq(val(&w.t, 1), "ours"), "their name");
    end(&w);
    start(&w);                                               /* named there; here, another setting: both */
    NAMED(&w.t, "theirs", "300", "1");
    kdbxw_custom_set(kdbxw_meta(&w.o), "LordOS_Settings", "{\"autolock\":60}");
    ok(!merge(&w, &w.b) && IS("theirs", "60"), "their name and our setting");
    end(&w);
    start(&w);                                               /* another program gave it a name; here, another setting */
    kdbxw_child_set(kdbxw_meta(&w.t), "DatabaseName", "elsewhere");
    kdbxw_custom_set(kdbxw_meta(&w.o), "LordOS_Settings", "{\"autolock\":60}");
    ok(!merge(&w, &w.b) && eq(xml_text(xml_child(kdbxw_meta(&w.t), "DatabaseName")), "elsewhere"), "the other program's name");
    end(&w);
#undef NAMED
#undef IS
    /* small ones: settings only they changed, pictures, more attributes than are shown */
    start(&w);
    kdbxw_custom_set(kdbxw_meta(&w.t), "LordOS_Settings", "{\"autolock\":60}");
    lord(&w.o, 1, ED_PASSWORD, "ours", T0 + 5);
    ok(!merge(&w, &w.b) && eq(kdbxw_custom(kdbxw_meta(&w.t), "LordOS_Settings"), "{\"autolock\":60}"), "their settings");
    end(&w);
    start(&w);
    kdbxw_custom_set(kdbxw_meta(&w.o), "LordOS_Tags", "[{\"name\":\"a\",\"color\":\"#1\"}]");
    kdbxw_custom_set(kdbxw_meta(&w.t), "LordOS_Tags", "[{\"name\":\"b\",\"color\":\"#2\"}]");
    ok(!merge(&w, &w.b) && strstr(kdbxw_custom(kdbxw_meta(&w.t), "LordOS_Tags"), "\"a\"") && strstr(kdbxw_custom(kdbxw_meta(&w.t), "LordOS_Tags"), "\"b\""), "the tags of both");
    end(&w);
    start(&w);
    {
        XNode *mm = kdbxw_meta(&w.o), *ic;
        kdbxw_child_set(mm, "CustomIcons", "");
        for (int i = 0; i < 2; i++) { ic = kdbxw_copy_into(&w.o, xml_child(mm, "CustomIcons"), &w.o, xml_child(mm, "Generator")); sm_free(ic->name); ic->name = sm_strdup("Icon"); xml_set_text(ic, NULL, 0); kdbxw_child_set(ic, "UUID", i ? "AQEBAQEBAQEBAQEBAQEBAQ==" : "AgICAgICAgICAgICAgICAg=="); kdbxw_child_set(ic, "Data", "iVBORw=="); }
        kdbxw_history_push(entry(&w.o, 1), -1);
        kdbxw_child_set(entry(&w.o, 1), "CustomIconUUID", "AQEBAQEBAQEBAQEBAQEBAQ==");
        ok(!merge(&w, &w.b) && xml_child(kdbxw_meta(&w.t), "CustomIcons") && xml_child(kdbxw_meta(&w.t), "CustomIcons")->nkids == 1, "an item goes with its picture, and only with it");
    }
    end(&w);
    start(&w);
    {
        VModel m;
        char longname[300];
        for (int i = 0; i < 5000; i++) { char k[24]; snprintf(k, sizeof k, "attribute %d", i); kdbxw_str_set(entry(&w.o, 1), k, "v", 0); }
        ok(!kmap_load(&m, &w.o) && m.n == 3, "an item with 5,000 attributes doesn't keep the vault from opening");
        vm_free(&m);
        lord(&w.o, 1, ED_PASSWORD, "ours", T0 + 5);
        ok(kdbxw_str(entry(&w.o, 1), "attribute 4999", NULL) && kdbxw_str(entry(&w.o, 1), "attribute 0", NULL) && eq(val(&w.o, 1), "ours"), "nor loses any when it is changed");
        memset(longname, 'n', sizeof longname - 1);
        longname[sizeof longname - 1] = 0;
        kdbxw_str_set(entry(&w.o, 2), longname, "v", 0);
        for (int i = 0; i < 3; i++) lord(&w.o, 2, ED_PASSWORD, i & 1 ? "a" : "b", T0 + 5 + i);
        int n = 0;
        for (int i = 0; i < entry(&w.o, 2)->nkids; i++) n += !strcmp(entry(&w.o, 2)->kids[i]->name, "String");
        ok(kdbxw_str(entry(&w.o, 2), longname, NULL) && n <= 6, "a very long name stays as it is, once");
    }
    end(&w);
    /* deleted by a computer that had only half of what another program did (story 401018), and one to the bin while it was changed */
    start(&w);
    {
        KSnap b[2], mine;
        ok(!ksnap_take(&b[1], &w.t), "the save");
        other(&w.t, 2, "Password", "half", T0 + 5);
        kdbxw_free(&w.o);
        copy_doc(&w.t, &w.o);
        other(&w.o, 1, "Password", "unseen", T0 + 6);
        ok(!ksnap_take(&b[0], &w.o) && b[0].ext && !kmap_rev_new(&w.o) && !ksnap_take(&mine, &w.o), "all of it, and saved");
        lord(&w.t, 1, ED_DELETE, NULL, T0 + 9);
        ok(!kmap_rev_new(&w.t) && !kmap_merge(&w.t, &w.o, &mine, b, 2, T0 + 20, &w.r), "merged");
        ok(eq(val(&w.t, 1), "unseen") && trashed(&w.t, 1) && asked(&w.r, 1) == KC_DELETED_THERE && eq(val(&w.t, 2), "half"), "in the Trash, and told");
        ksnap_free(&b[0]); ksnap_free(&b[1]); ksnap_free(&mine);
    }
    end(&w);
    /* the same, changed there from the version of before that program's (story 502097) */
    start(&w);
    {
        KSnap mine;
        other(&w.o, 1, "Password", "unseen", T0 + 6);
        ok(!ksnap_take(&mine, &w.o) && mine.ext, "ours, as that program left it");
        lord(&w.t, 1, ED_PASSWORD, "theirs", T0 + 9);
        ok(!kmap_rev_new(&w.t) && !kmap_merge(&w.t, &w.o, &mine, NULL, 0, T0 + 20, &w.r) && asked(&w.r, 1) == KC_BOTH && holds(&w.t, 1, "unseen") && holds(&w.t, 1, "theirs"), "asked, with both there");
        ksnap_free(&mine);
    }
    end(&w);
    start(&w);
    {
        XNode *was = entry(&w.t, 1)->parent;
        lord(&w.o, 1, ED_PASSWORD, "ours", T0 + 5);
        ok(!kdbxw_recycle(&w.t, entry(&w.t, 1), "Bin", T0 + 6) && !merge(&w, &w.b) && asked(&w.r, 1) == KC_DELETED_THERE && eq(val(&w.t, 1), "ours") && entry(&w.t, 1)->parent == was, "back in its category");
    }
    end(&w);
    /* three versions: what the third deleted doesn't come back from the second */
    start(&w);
    lord(&w.o, 1, ED_DELETE, NULL, T0 + 5);
    ok(!kmap_rev_new(&w.o), "saved");
    other(&w.t, 2, "Password", "theirs", T0 + 6);
    ok(!merge(&w, &w.b) && !entry(&w.t, 1) && eq(val(&w.t, 2), "theirs") && !w.r.n, "deleted, and it stays so");
    end(&w);
}

/* ---- what a program may leave out ---- */

static void leave_out(XNode *n, const char *what, int groups) {      /* groups: only from groups */
    for (int i = n->nkids - 1; i >= 0; i--) {
        XNode *k = n->kids[i];
        if (!strcmp(k->name, what) && (!groups || !strcmp(n->name, "Group"))) kdbxw_drop(k); else leave_out(k, what, groups);
    }
}
/* Nothing but the root group is needed for a file to open. So with each of the others missing in ours, in theirs or in both, in the tree
 * or in a file that is read: the two are merged, what each side typed is there, and it goes on working. */
static void left_out(void) {
    static const char *const what[] = { "Meta", "CustomData", "History", "Times", "DeletedObjects", "Binaries", "Binary", "CustomIcons", "AutoType", "Tags", "IconID", "Name", "UUID",
        "RecycleBinUUID", "HistoryMaxItems", "LastModificationTime", "LocationChanged", "Value" };
    for (size_t i = 0; i < sizeof what / sizeof *what; i++) for (int side = 1; side < 4; side++) for (int how = 0; how < 8; how++) {
        Two w;
        KdbxDoc d;
        KSnap s;
        int file = how & 1, known = how & 2, bin = how & 4, groups = !strcmp(what[i], "UUID"), empty = !strcmp(what[i], "Value");
        start(&w);
        for (int k = 0; k < 2; k++) {
            KdbxDoc *x = k ? &w.t : &w.o;
            lord_new(x, 5 + k, "cards", k ? "theirs too" : "ours too", T0 + 3);
            lord(x, 3, ED_ATT, k ? "their file" : "our file", T0 + 4);
            if (bin) lord(x, 3, ED_TRASH, "", T0 + 5);
            other(x, 1 + k, "AutoType", "x", T0 + 6);
            lord(x, 1 + k, ED_PASSWORD, k ? "theirs" : "ours", T0 + 7);
            if (bin && k) lord(x, 3, ED_DELETE, "", T0 + 8);
            if (side & (1 << k)) leave_out(x->root, what[i], groups);
            if (file) { copy_doc(x, &d); kdbxw_free(x); *x = d; }
        }
        int fine = !merge(&w, known ? &w.b : NULL) && (empty || (holds(&w.t, 1, "ours") && holds(&w.t, 2, "theirs") && holds(&w.t, 5, "ours too") && holds(&w.t, 6, "theirs too")));
        if (!fine) printf("  without %s: side %d, how %d\n", what[i], side, how);
        ok(fine, "merged, with what each side typed");
        copy_doc(&w.t, &d);                                  /* it is saved, opened again, changed, and merged with the one of before */
        lord(&d, 2, ED_PASSWORD, "later", T0 + 20);
        if (empty && !kdbxw_str(entry(&d, 2), "Password", NULL)[0]) kdbxw_str_set(entry(&d, 2), "Password", "later", 1);      /* it has no such field any more */
        if (!eq(val(&d, 2), "later")) printf("  later, without %s: side %d, how %d\n", what[i], side, how);
        ok(eq(val(&d, 2), "later") && kdbxw_meta(&d) && !kmap_rev_new(&d) && !ksnap_take(&s, &d) && s.rev[0], "it is changed and marked");
        kmerge_free(&w.r);
        ok(!kmap_merge(&d, &w.t, &s, NULL, 0, T0 + 9500, &w.r) && holds(&d, 2, "later"), "and merged again");
        ksnap_free(&s);
        kdbxw_free(&d);
        end(&w);
    }
}

/* contents that no entry uses, in each file: all of them stay */
static void of_nobody(void) {
    Two w;
    KdbxDoc d;
    start(&w);
    for (int k = 0; k < 2; k++) {
        KdbxDoc *x = k ? &w.t : &w.o;
        const char *own = k ? "only theirs" : "only ours";
        int a = kdbxw_bin(x, (const uint8_t *)"both", 4, 0), b = kdbxw_bin(x, (const uint8_t *)own, strlen(own), 0);
        ok(a >= 0 && b >= 0, "put in");
        x->bins[a].loose = x->bins[b].loose = 1;
        lord(x, 1 + k, ED_PASSWORD, k ? "theirs" : "ours", T0 + 7);
    }
    ok(!merge(&w, &w.b), "merged");
    copy_doc(&w.t, &d);
    int n = 0, seen = 0;
    for (int i = 0; i < d.nbins; i++) if (d.bins[i].loose) { n++; seen += d.bins[i].len == 4 ? 1 : d.bins[i].len == 11 ? 2 : d.bins[i].len == 9 ? 4 : 100; }
    ok(n == 3 && seen == 7, "the three are in the file");
    kdbxw_free(&d);
    end(&w);
    /* one that nobody uses there and an item uses here: here it is that item's, and it goes with it */
    start(&w);
    for (int k = 0; k < 2; k++) {
        XNode *e = entry(&w.t, 1);
        int b = kdbxw_bin(&w.o, (const uint8_t *)"both", 4, 0);
        w.o.bins[b].loose = 1;
        if (!k) ok(!kdbxw_attach(&w.t, e, "both", (const uint8_t *)"both", 4, 0) && !merge(&w, &w.b), "merged");
        else ok(kdbxw_detach(entry(&w.t, 1), "both"), "taken off");
    }
    copy_doc(&w.t, &d);
    n = 0;
    for (int i = 0; i < d.nbins; i++) n += d.bins[i].loose;
    ok(!n, "and it is gone");
    kdbxw_free(&d);
    end(&w);
}

/* no memory, at each step. Enough items for the lists to have to grow */
static void no_memory(void) {
    Two w;
    KdbxDoc t;
    int i, step = 1;
    start(&w);
    for (int n = 10; n < 90; n++) { uint8_t u[16]; uuid_n(n, u); kdbxw_str_set(kdbxw_entry_add(kdbxw_top(&w.o), u, T0), "Password", "v", 1); }
    lord(&w.o, 1, ED_PASSWORD, "ours", T0 + 5);
    lord(&w.t, 1, ED_PASSWORD, "theirs", T0 + 6);
    copy_doc(&w.o, &t);
    kdbxw_free(&w.t);
    w.t = t;
    for (i = 1; ; i += step) {
        copy_doc(&w.t, &t);
        sm_test_fail = i;
        int r = kmap_merge(&t, &w.o, i & 1 ? &w.b : NULL, NULL, 0, T0 + 9000, &w.r), ran = sm_test_fail > 0;
        sm_test_fail = 0;
        kdbxw_free(&t);
        if (ran) { ok(!r, "with all it needs"); kmerge_free(&w.r); break; }
        if (!r || w.r.v) { ok(0, "no memory, and it says it went well"); break; }
        if (i > 200) step = 37;                              /* what comes first, one by one */
    }
    ok(i > 100, "many steps");
    end(&w);
}

/* ---- stories ---- */

static unsigned long long sd;
static unsigned R(unsigned n) { sd ^= sd << 13; sd ^= sd >> 7; sd ^= sd << 17; return (unsigned)(sd >> 20) % n; }

#define VALS 400
static struct { int item, replaced, binned, freed, gone, kind; char v[16]; } typed[VALS];      /* gone, binned: by somebody who had it in front */
static int ntyped, nitems;
static int told[64], removed[64], again;
static const char *type_in(int item, int kind) {
    int i = ntyped < VALS ? ntyped++ : VALS - 1;
    memset(&typed[i], 0, sizeof typed[i]);
    typed[i].item = item;
    typed[i].kind = kind;
    snprintf(typed[i].v, sizeof typed[i].v, "v%d", i);
    return typed[i].v;
}
static int now_of(const KdbxDoc *d, int item) { const char *v = val(d, item); for (int i = 0; i < ntyped; i++) if (typed[i].item == item && !typed[i].kind && !strcmp(typed[i].v, v)) return i; return -1; }

#define KEPT 8
typedef struct { KdbxDoc d, file; int has_file; KSnap base, ring[KEPT]; int nring, dirty, seen; int64_t clock; const char *name; } Pc;
static KdbxDoc cloud;
static int cloud_v, cloud_by, keeps;
#define say(...) do { if (loud) { printf("   " __VA_ARGS__); printf("\n"); } } while (0)

static void ring(Pc *p) {
    if (!p->base.rev[0]) { ksnap_free(&p->base); return; }
    if (p->nring && p->base.ext == p->ring[0].ext && !strcmp(p->base.rev, p->ring[0].rev)) { ksnap_free(&p->ring[0]); p->ring[0] = p->base; return; }
    if (p->nring == keeps) ksnap_free(&p->ring[--p->nring]);
    memmove(p->ring + 1, p->ring, sizeof *p->ring * (size_t)p->nring++);
    p->ring[0] = p->base;
}
/* Of what is asked, how much could be answered field by field: the two versions changed different things of the last one both
 * come from. An item is one version whole on purpose (the user of one with the password of the other opens nothing); this says what
 * that costs in questions. */
static int questions, apart;
static int part_same(const XNode *a, const XNode *b, const char *k) { const char *x = k ? kdbxw_str(a, k, NULL) : NULL, *y = k ? kdbxw_str(b, k, NULL) : NULL; return (!x || !x[0]) == (!y || !y[0]) && (!x || !y || !strcmp(x, y)); }
static void count_apart(const KdbxDoc *d, const KConflict *c) {
    XNode *e = kdbxw_find(d, "Entry", c->id), *h = e ? xml_child(e, "History") : NULL;
    static const char *const k[] = { "Title", "UserName", "Password", "Notes", "An attribute" };
    questions++;
    if (!h || h->nkids < 2) return;
    const XNode *o = h->kids[h->nkids - 1], *b = h->kids[h->nkids - 2];
    int both = 0, x = 0, y = 0;
    for (int i = 0; i < 5; i++) { int p = !part_same(e, b, k[i]), q = !part_same(o, b, k[i]); both |= p && q; x |= p; y |= q; }
    apart += !both && x && y;
}
/* LordOS sees that its file changed (vkdbx.c absorb, kept_in) */
static void look(Pc *p) {
    KdbxDoc t;
    KSnap b;
    KMerge r;
    copy_doc(&p->file, &t);
    if (ksnap_take(&b, &t) || kmap_merge(&t, &p->d, &p->base, p->ring, p->nring, p->clock, &r)) { ok(0, "merge"); return; }
    say("%s reads the file: %s%s, after %s%s, %d asked, touched %d", p->name, b.rev, b.ext ? "+" : "", p->base.rev, p->base.ext ? "+" : "", r.n, r.touched);
    for (int i = 0; i < r.n; i++) if (r.v[i].kind == KC_BOTH) count_apart(&t, &r.v[i]);
    for (int i = 0; i < r.n; i++) { int n = r.v[i].id[14] << 8 | r.v[i].id[15]; if (r.v[i].id[0] == 0xe0 && n < 64) { told[n] = 1; say("  asked about %d (%d)", n, r.v[i].kind); } }
    if (loud) for (int i = 0; i < ntyped; i++) {
        int x = holds(&p->d, typed[i].item, typed[i].v), y = holds(&p->file, typed[i].item, typed[i].v), z = holds(&t, typed[i].item, typed[i].v);
        if (x != z || y != z) printf("     %s of %d: in ours %d, in theirs %d, after it %d\n", typed[i].v, typed[i].item, x, y, z);
    }
    kdbxw_free(&p->d);
    p->d = t;
    ring(p);
    p->base = b;
    p->dirty = r.touched;
    kmerge_free(&r);
}
static void save(Pc *p) {
    if (kmap_rev_new(&p->d)) exit(1);
    kdbxw_free(&p->file);
    copy_doc(&p->d, &p->file);
    ring(p);
    if (ksnap_take(&p->base, &p->d)) exit(1);
    p->dirty = 0;
    say("%s saves %s", p->name, p->base.rev);
}
static void pull(Pc *p) { kdbxw_free(&p->file); copy_doc(&cloud, &p->file); p->seen = cloud_v; say("%s gets the shared file", p->name); }
static void push(Pc *p, int who) { kdbxw_free(&cloud); copy_doc(&p->file, &cloud); cloud_by = who; p->seen = ++cloud_v; say("%s sends its file", p->name); }

static void edit(Pc *p, int is_lord) {
    int64_t now = p->clock += 1 + R(300);
    int item = 1 + (int)R((unsigned)nitems), k = (int)R(20);
    XNode *e = entry(&p->d, item);
    if (!e || k == 0) {
        if (nitems >= 40) return;
        item = ++nitems;
        const char *v = type_in(item, 0);
        say("%s: new item %d %s", p->name, item, v);
        if (is_lord) lord_new(&p->d, item, R(2) ? "internet" : "finance", v, now);
        else {
            uint8_t u[16];
            uuid_n(item, u);
            XNode *top = kdbxw_top(&p->d), *g = top;
            for (int i = 0; i < top->nkids; i++) if (!strcmp(top->kids[i]->name, "Group") && R(2)) g = top->kids[i];
            e = kdbxw_entry_add(g, u, now);
            kdbxw_str_set(e, "Title", "there", 0);
            kdbxw_str_set(e, "Password", v, 1);
            if (trashed(&p->d, item)) typed[ntyped - 1].binned = 1;
        }
        return;
    }
    int cur = now_of(&p->d, item), bin = trashed(&p->d, item);
    if (k < 10) {
        if (bin && is_lord) return;
        const char *v = type_in(item, 0);
        say("%s: %d is %s now, it was %s", p->name, item, v, val(&p->d, item));
        if (cur >= 0) typed[cur].replaced = 1;
        typed[ntyped - 1].binned = bin;
        if (is_lord) lord(&p->d, item, ED_PASSWORD, v, now); else other(&p->d, item, "Password", v, now);
    } else if (k < 14) {                                     /* something else of it: it has to be there at the end, now or in its past */
        static const int le[] = { ED_NOTES, ED_ATT, ED_TAG };
        static const char *const oe[] = { "AutoType", "<Another", "An attribute" };
        if (bin && is_lord) return;
        const char *v = type_in(item, 1);
        int w = (int)R(3);
        say("%s: %d also has %s (%d)", p->name, item, v, w);
        if (is_lord) lord(&p->d, item, le[w], v, now); else other(&p->d, item, oe[w], v, now);
        if (is_lord && w == 2) typed[ntyped - 1].kind = 2;   /* a tag is in a list with others */
    } else if (k < 16) {
        say("%s: %d %s", p->name, item, bin ? "out of the Trash" : "to the Trash");
        if (is_lord) lord(&p->d, item, bin ? ED_BACK : ED_TRASH, NULL, now);
        else if (bin) kdbxw_move(e, kdbxw_top(&p->d), now); else kdbxw_recycle(&p->d, e, "Bin", now);
        if (cur >= 0) typed[cur].binned = !bin;
        if (bin) for (int i = 0; i < ntyped; i++) if (typed[i].item == item) { typed[i].binned = 0; typed[i].freed = 1; }
    } else if (k == 16) {
        say("%s: %d deleted for good, with %s", p->name, item, val(&p->d, item));
        for (int i = 0; i < ntyped; i++) if (typed[i].item == item && holds(&p->d, item, typed[i].v)) typed[i].gone = 1;
        removed[item] = 1;
        if (is_lord) lord(&p->d, item, ED_DELETE, NULL, now); else kdbxw_delete(&p->d, e, now);
    } else if (k == 17 && is_lord) lord(&p->d, item, ED_CAT, R(2) ? "internet" : "email", now);
    else if (k == 18 && !is_lord && !bin && e->parent != kdbxw_top(&p->d)) {
        XNode *g = e->parent;
        say("%s: the group of %d to the Trash", p->name, item);
        for (int i = 1; i <= nitems; i++) { XNode *x = entry(&p->d, i); int c = now_of(&p->d, i); if (x && x->parent == g && c >= 0) typed[c].binned = 1; }
        kdbxw_recycle(&p->d, g, "Bin", now);
    }
}

static const char *wrong(int limited) {
    static char why[200];
    const KdbxDoc *d = &cloud;
    for (int i = 0; i < ntyped; i++) {
        int it = typed[i].item;
        for (int q = 1; q <= nitems; q++) if (q != it && holds(d, q, typed[i].v)) { snprintf(why, sizeof why, "%s of %d is in %d", typed[i].v, it, q); return why; }
        if (typed[i].gone || typed[i].kind == 2) continue;
        if (typed[i].replaced || typed[i].kind) {
            if (!limited && !removed[it] && !holds(d, it, typed[i].v)) { snprintf(why, sizeof why, "%s of %d isn't even in its past", typed[i].v, it); return why; }
            continue;
        }
        if (!entry(d, it)) { snprintf(why, sizeof why, "%d is gone, with %s that whoever deleted it hadn't seen", it, typed[i].v); return why; }
        if (strcmp(val(d, it), typed[i].v) && (!told[it] || (!limited && !holds(d, it, typed[i].v)))) { snprintf(why, sizeof why, "%s of %d isn't what it has now (%s) and nobody was asked", typed[i].v, it, val(d, it)); return why; }
        if (!strcmp(val(d, it), typed[i].v) && trashed(d, it) && !typed[i].binned && !told[it] && !removed[it]) {
            if (typed[i].freed) { again++; if (loud) printf("%d is in the Trash again\n", it); continue; } snprintf(why, sizeof why, "%d is in the Trash with %s, which nobody put there", it, typed[i].v); return why; }
    }
    return NULL;
}

static int story(int seed) {
    static const char *const maxes[] = { "20", "20", "-1", "-1", "2", "0" };
    static Pc pc[3];
    sd = (unsigned long long)seed * 0x9E3779B97F4A7C15ull + 1;
    for (int i = 0; i < 6; i++) R(9);
    rnd = sd;
    memset(pc, 0, sizeof pc);
    memset(told, 0, sizeof told);
    memset(removed, 0, sizeof removed);
    ntyped = nitems = 0;
    int skewed = (int)R(3), limited = (int)R(6);
    KdbxDoc d;
    keeps = R(2) ? 4 : KEPT;
    if (kdbxw_new(&d, "P", T0)) return 0;
    kdbxw_child_set(kdbxw_meta(&d), "HistoryMaxItems", maxes[limited]);
    pc[0].name = "one"; pc[1].name = "two"; pc[2].name = "the other program";
    for (int i = 0; i < 4; i++) { const char *v = type_in(++nitems, 0); lord_new(&d, nitems, i & 1 ? "finance" : "internet", v, T0); }
    if (kmap_rev_new(&d)) return 0;
    copy_doc(&d, &cloud);
    cloud_v = 1;
    for (int i = 0; i < 3; i++) {
        copy_doc(&d, &pc[i].d);
        copy_doc(&d, &pc[i].file);
        if (ksnap_take(&pc[i].base, &d)) return 0;
        pc[i].seen = 1;
        pc[i].clock = T0 + 100 + (skewed == 2 ? (int64_t)R(200000000) - 100000000 : skewed ? (int64_t)R(20000) - 10000 : 0);
        say("%s's clock: %+lld", pc[i].name, (long long)(pc[i].clock - T0));
    }
    kdbxw_free(&d);
    for (int step = 0, n = 10 + (int)R(40); step < n; step++) {
        int who = (int)R(3), what = (int)R(4);
        Pc *p = &pc[who];
        for (int i = 0; i < 3; i++) pc[i].clock += R(100);
        if (who == 2) {
            /* It reads the file, changes it, and writes it, all from memory. The service never throws away what it wrote (it leaves two
             * copies, and the person joins them); only LordOS puts back what the service writes over */
            if (what < 2) { edit(p, 0); p->dirty = 1; continue; }
            if (p->dirty) { kdbxw_free(&p->file); copy_doc(&p->d, &p->file); push(p, 2); p->dirty = 0; }
            else if (p->seen != cloud_v) { pull(p); kdbxw_free(&p->d); copy_doc(&p->file, &p->d); }
            continue;
        }
        if (what == 0) { edit(p, 1); p->dirty = 1; if (R(3)) save(p); }
        else if (what == 1) { pull(p); look(p); if (p->dirty) save(p); }
        else if (what == 2) {
            if (p->dirty) save(p);
            if (p->seen == cloud_v || (cloud_by != 2 && R(2))) push(p, who);       /* late, and over what the other one had sent */
            else { pull(p); look(p); save(p); push(p, who); }
        }
    }
    if (pc[2].dirty) { kdbxw_free(&pc[2].file); copy_doc(&pc[2].d, &pc[2].file); push(&pc[2], 2); }
    for (int i = 0; i < 3; i++) for (int who = 0; who < 2; who++) { pull(&pc[who]); look(&pc[who]); if (pc[who].dirty) { save(&pc[who]); push(&pc[who], who); } }
    const char *w = wrong(limited > 3);
    KSnap a, b;
    if (!w && (ksnap_take(&a, &pc[0].d) || ksnap_take(&b, &pc[1].d))) w = "memory";
    else if (!w) {
        if (a.n != b.n) w = "the two computers don't have the same items";
        for (int i = 0; !w && i < a.n; i++) if (memcmp(&a.v[i], &b.v[i], sizeof a.v[i])) w = "the two computers differ in one item";
        ksnap_free(&a);
        ksnap_free(&b);
    }
    if (!w && (pc[0].dirty || pc[1].dirty)) w = "they never stop saving";
    for (int i = 0; i < 3; i++) { kdbxw_free(&pc[i].d); kdbxw_free(&pc[i].file); ksnap_free(&pc[i].base); for (int k = 0; k < pc[i].nring; k++) ksnap_free(&pc[i].ring[k]); }
    kdbxw_free(&cloud);
    if (w && ++fails < 12) printf("FAIL story %d (clocks %d, past %s): %s\n", seed, skewed, maxes[limited], w);
    total++;
    return w == NULL;
}

static void on_disk(KdbxDoc *d, const char *path, const char *pw, int out) {
    uint8_t c[32], *f = NULL;
    size_t n = 0;
    char err[64] = "";
    kdbx_composite(pw, NULL, 0, c, err, sizeof err);
    FILE *o = fopen(path, out ? "wb" : "rb");
    if (!o) { printf("%s: can't open\n", path); exit(1); }
    if (out) {
        d->kdf = (KdbxKdf){ KDBX_KDF_ARGON2ID, 2, 8192, 2 };
        if (kdbxw_write(d, c, &f, &n, err, sizeof err) || fwrite(f, 1, n, o) != n) { printf("%s: %s\n", path, err); exit(1); }
        sm_free(f);
    } else {
        f = malloc(1 << 24);
        n = f ? fread(f, 1, 1 << 24, o) : 0;
        if (kdbxw_open(d, f, n, c, err, sizeof err)) { printf("%s: %s\n", path, err); exit(1); }
        free(f);
    }
    if (fclose(o)) exit(1);
}
static int files(int argc, char **a) {
    KdbxDoc d, o;
    if ((argc == 5 || argc == 6) && !strcmp(a[2], "make")) {
        Two w;
        memset(&w, 0, sizeof w);
        start(&w);
        if (!a[5]) lord(&w.o, 3, ED_TRASH, NULL, T0 + 5);        /* "nobin": it never had one */
        kmap_rev_new(&w.o);
        on_disk(&w.o, a[3], a[4], 1);
        end(&w);
    } else if (argc == 8 && !strcmp(a[2], "edit")) {
        on_disk(&d, a[3], a[5], 0);
        for (const char *x = a[7]; *x; x++) rnd += (unsigned char)*x * 7919u;       /* its own marks */
        lord(&d, atoi(a[6]), a[7][0] ? ED_PASSWORD : ED_DELETE, a[7], time(NULL));
        kmap_rev_new(&d);
        on_disk(&d, a[4], a[5], 1);
        kdbxw_free(&d);
    } else if (argc == 8 && !strcmp(a[2], "merge")) {
        KSnap b;
        KMerge r;
        on_disk(&d, a[3], a[7], 0);
        if (ksnap_take(&b, &d)) return 1;
        kdbxw_free(&d);
        on_disk(&o, a[4], a[7], 0);
        on_disk(&d, a[5], a[7], 0);
        rnd = (unsigned long long)time(NULL) * 2 + 1;           /* not the ids "make" gave */
        if (kmap_merge(&d, &o, &b, NULL, 0, time(NULL), &r)) return 1;
        printf("asked %d added %d changed %d deleted %d\n", r.n, r.added, r.changed, r.deleted);
        kmap_rev_new(&d);
        on_disk(&d, a[6], a[7], 1);
        kmerge_free(&r);
        ksnap_free(&b);
        kdbxw_free(&o);
        kdbxw_free(&d);
    } else return 2;
    return 0;
}

int main(int argc, char **argv) {
    if (argc > 2 && !strcmp(argv[1], "file")) return files(argc, argv);
    int n = argc > 1 ? atoi(argv[1]) : 1500, first = argc > 2 ? atoi(argv[2]) : 1, bad = 0;
    setvbuf(stdout, NULL, _IOLBF, 0);
    loud = n == 1;
    if (!loud) { cases(); left_out(); of_nobody(); no_memory(); }
    printf("kdbxmerge-test: the cases, %d/%d\n", total - fails, total);
    for (int i = 0; i < n; i++) bad += !story(first + i);
    ok(again * 500 <= n || n < 500, "few are in the Trash again");
    printf("kdbxmerge-test: %d/%d; %d stories, %d wrong; in the Trash again: %d; asked %d times, %d of them about different fields\n", total - fails, total, n, bad, again, questions, apart);
    return fails ? 1 : 0;
}
