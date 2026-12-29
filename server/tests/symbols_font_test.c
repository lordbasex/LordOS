/* symbols-font-test — the second part of Noto's symbols ("Noto Sans Symbols2" in Debian 13, "Noto Sans Symbols 2" in others) draws what no other font
 * has, in the interface and in the terminal, and only that: whatever was drawn, in colour too, is drawn as it was, with the file or without it. The fonts are this computer's
 * and some are hidden (fonts_pick is wrapped, -Wl,--wrap), each case in a process of its own because the lists are kept. `symbols-font-test print CASE`: the family that draws each
 * character, to compare two versions. */
#include "../src/ui/textlayout.c"
#include "../src/term/term_paint.c"

#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

void wl_paint(Canvas *c, int id, int node, float x, float y, float w, float h, float op) { (void)c; (void)id; (void)node; (void)x; (void)y; (void)w; (void)h; (void)op; }
void wl_paint_layer(int what, int dx, int dy) { (void)what; (void)dx; (void)dy; }
void wl_paint_kept(void) {}
void wl_paint_keep(void) {}
void wl_paint_begin(void) {}
void wl_paint_save(void) {}
void wl_paint_restore(void) {}
void wl_paint_popups(Canvas *c) { (void)c; }
void wl_tf_begin(int node, float sx, float sy, float tx, float ty, float op, int skip) { (void)node; (void)sx; (void)sy; (void)tx; (void)ty; (void)op; (void)skip; }
void wl_tf_end(void) {}
void wl_tf_nested(int d) { (void)d; }
void wl_tf_open_holes(Canvas *c) { (void)c; }
int wl_draws_meet(Rect r) { (void)r; return 0; }
void media_paint(Canvas *c, int id, int node, float x, float y, float w, float h, float r, float op) { (void)c; (void)id; (void)node; (void)x; (void)y; (void)w; (void)h; (void)r; (void)op; }
void media_paint_note(Canvas *c, int id, int node, float x, float y, float w, float h, float op) { (void)c; (void)id; (void)node; (void)x; (void)y; (void)w; (void)h; (void)op; }
int media_cover_node(float x0, float y0, float x1, float y1) { (void)x0; (void)y0; (void)x1; (void)y1; return 0; }
int media_frost_source(int node, float x0, float y0, float x1, float y1) { (void)node; (void)x0; (void)y0; (void)x1; (void)y1; return 0; }
int wl_paint_frost(int src, int node, float x, float y, float w, float h, float rad, float blur) { (void)src; (void)node; (void)x; (void)y; (void)w; (void)h; (void)rad; (void)blur; return 0; }
int media_id_protected(int id) { (void)id; return 0; }
int gpu_active(void) { return 0; }

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; if (fails < 20) { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } } while (0)

#define LAST 0x1FFFF
enum { NODEJAVU = 1, NOSYM2 = 2, OTHERNAME = 4 };         /* what this computer is made not to have; OTHERNAME: the file is there with its other name */
static const char *const SYM2[] = { "Noto Sans Symbols2", "Noto Sans Symbols 2" };
static int hide;

/* what draws each character, by the font's name: its number is of this process */
#define FONTS 256
typedef struct { int16_t ui, term; uint8_t has, ink, covered; } Pick;
typedef struct { char name[FONTS][96]; int sym2, done; Pick p[LAST + 1]; } Picks;
static const FontEntry *asked[FONTS];
static int nasked;

const FontEntry *__real_fonts_pick(const char *family, int bold, int italic);
static const FontEntry *second(int bold, int italic) { const FontEntry *e = __real_fonts_pick(SYM2[0], bold, italic); return e ? e : __real_fonts_pick(SYM2[1], bold, italic); }
const FontEntry *__wrap_fonts_pick(const char *family, int bold, int italic) {
    const FontEntry *e;
    if ((hide & NODEJAVU) && !strncasecmp(family, "DejaVu", 6)) return NULL;
    if (strcasecmp(family, SYM2[0]) && strcasecmp(family, SYM2[1])) e = __real_fonts_pick(family, bold, italic);
    else e = (hide & NOSYM2) || strcasecmp(family, SYM2[(hide & OTHERNAME) != 0]) ? NULL : second(bold, italic);
    if (e && nasked < FONTS) asked[nasked++] = e;
    return e;
}

static void look(Picks *o) {
    static TermProfile prof;
    term_profile_defaults(&prof);
    for (uint32_t cp = 0x20; cp <= LAST; cp++) {
        int centred, u = font_for_cp(cp, 0, uc_script(cp), 0, 0), t = pick_font(&prof, cp, 0, 0, &centred);
        o->p[cp].ui = (int16_t)(text_font_has(u, cp) ? u : -1);
        o->p[cp].term = (int16_t)t;
    }
    for (int i = 0; i < nasked; i++) {
        int f = text_font_load(asked[i]->path, asked[i]->index);
        if (f >= 0 && f < FONTS) snprintf(o->name[f], sizeof o->name[f], "%s", asked[i]->family);
    }
    const FontEntry *e = second(0, 0), *c = fonts_color();
    int f = c ? text_font_load(c->path, c->index) : -1;
    if (f >= 0 && f < FONTS) snprintf(o->name[f], sizeof o->name[f], "%s", c->family);
    o->sym2 = e ? text_font_load(e->path, e->index) : -1;
    for (uint32_t cp = 0x20; cp <= LAST && o->sym2 >= 0; cp++) {
        if (!(o->p[cp].has = text_font_has(o->sym2, cp) != 0)) continue;
        const char u[5] = { (char)(cp < 0x80 ? cp : cp < 0x800 ? 0xC0 | cp >> 6 : cp < 0x10000 ? 0xE0 | cp >> 12 : 0xF0 | cp >> 18), (char)(cp < 0x80 ? 0 : cp < 0x800 ? 0x80 | (cp & 63) : cp < 0x10000 ? 0x80 | (cp >> 6 & 63) : 0x80 | (cp >> 12 & 63)),
            (char)(cp < 0x800 ? 0 : cp < 0x10000 ? 0x80 | (cp & 63) : 0x80 | (cp >> 6 & 63)), (char)(cp < 0x10000 ? 0 : 0x80 | (cp & 63)), 0 };
        o->p[cp].covered = text_covered(u) != 0;
        const Glyph *g = text_glyph(cp, o->sym2, 32);
        o->p[cp].ink = g && g->w > 0 && g->h > 0;
    }
    for (int i = 0; i < FONTS; i++) if (!o->name[i][0]) snprintf(o->name[i], sizeof o->name[i], "LordOS %d", i);
    o->done = 1;
}
static const char *nm(const Picks *o, int f) { return f < 0 ? "none" : f < FONTS ? o->name[f] : "?"; }

static Picks *run_case(int h, const char *dir) {
    Picks *o = mmap(NULL, sizeof *o, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (o == MAP_FAILED) exit(2);
    fflush(stdout);
    pid_t p = fork();
    if (!p) { hide = h; if (!text_init(dir)) look(o); _exit(0); }
    int st;
    waitpid(p, &st, 0);
    CHECK(o->done, "case %d ended (%d)", h, st);
    return o;
}

static int is2(const char *n) { return !strcasecmp(n, SYM2[0]) || !strcasecmp(n, SYM2[1]); }

/* was: without the file, now: with it */
static void compare(const char *what, const Picks *was, const Picks *now) {
    int ui = 0, term = 0, blank = 0;
    for (uint32_t cp = 0x20; cp <= LAST; cp++) {
        const Pick *a = &was->p[cp], *b = &now->p[cp];
        const char *u0 = nm(was, a->ui), *u1 = nm(now, b->ui), *t0 = nm(was, a->term), *t1 = nm(now, b->term);
        CHECK(!is2(u0) && !is2(t0), "%s: U+%04X drawn with a font that isn't there", what, cp);
        CHECK(!strcmp(u0, u1) || (a->ui < 0 && is2(u1) && b->has), "%s: U+%04X in the interface: %s, now %s", what, cp, u0, u1);
        CHECK(!strcmp(t0, t1) || (a->term < 0 && is2(t1) && b->has), "%s: U+%04X in the terminal: %s, now %s", what, cp, t0, t1);
        if (b->has) {
            CHECK(b->ui >= 0 && b->term >= 0, "%s: U+%04X is in the font and nothing draws it", what, cp);
            CHECK(b->covered, "%s: U+%04X is drawn, and Emoji & Symbols would leave it out", what, cp);
            if (is2(u1) && !b->ink) { blank++; if (getenv("BLANK")) printf("%X\n", cp); }
        }
        ui += is2(u1); term += is2(t1);
    }
    printf("  %s: %d characters of the interface and %d of the terminal were an empty box and are drawn with it; %d of them have no ink\n", what, ui, term, blank);
    CHECK(ui > 100 && term > 100, "%s: it draws what nothing else had", what);
}

int main(int argc, char **argv) {
    const char *dir = getenv("LORD_FONTS") ? getenv("LORD_FONTS") : "../assets/fonts";
    if (argc == 3 && !strcmp(argv[1], "print")) {
        Picks *o = run_case(atoi(argv[2]), dir);
        for (uint32_t cp = 0x20; cp <= LAST; cp++) printf("%04X %s | %s\n", cp, nm(o, o->p[cp].ui), nm(o, o->p[cp].term));
        return fails != 0;
    }
    if (access("../assets/fonts", R_OK) && !getenv("LORD_FONTS")) { printf("symbols-font-test: skipped: needs the fonts in %s\n", dir); return 0; }
    if (!second(0, 0)) { printf("symbols-font-test: skipped: needs \"Noto Sans Symbols2\" (fonts-noto-core)\n"); return 0; }
    for (int dj = 0; dj < 2; dj++) {
        const int d = dj ? NODEJAVU : 0;
        Picks *was = run_case(d | NOSYM2, dir), *now = run_case(d, dir), *other = run_case(d | OTHERNAME, dir);
        compare(dj ? "without DejaVu" : "with DejaVu", was, now);
        for (uint32_t cp = 0x20; cp <= LAST; cp++)
            CHECK(!strcmp(nm(now, now->p[cp].ui), nm(other, other->p[cp].ui)) && !strcmp(nm(now, now->p[cp].term), nm(other, other->p[cp].term)), "U+%04X: the same with its other name", cp);
    }
    printf("symbols-font-test: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
