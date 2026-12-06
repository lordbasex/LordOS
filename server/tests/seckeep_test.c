/* seckeep_test.c — a password kept for more than one use (src/secret/seckeep.c), and a field filled by lord-server
 * (secfield_set): a token is its family's alone, never reused, gone at its time limit and at every wipe; the pages are
 * zeros afterwards. Synthetic passwords only. */
#include "../src/secret/seckeep.h"
#include "../src/secret/secfield.h"
#include "../src/hw/pkfield.h"
#include "../src/keyboard.h"

#include <linux/input-event-codes.h>
#include <stdio.h>
#include <string.h>

static int run, bad;
#define CHECK(c) do { run++; if (!(c)) { bad++; printf("FAILED line %d: %s\n", __LINE__, #c); } } while (0)

void kb_key(int code, int value, KeyInfo *k) { memset(k, 0, sizeof *k); if (value && code == KEY_A) snprintf(k->chr, sizeof k->chr, "a"); }
static double clock_ms = 5000;
static double now(void) { return clock_ms; }
static char got[600];
static size_t got_n;
static int uses;
static void use(const char *text, size_t bytes, void *ctx) { (void)ctx; uses++; got_n = bytes < sizeof got ? bytes : 0; memcpy(got, text, got_n); got[got_n] = 0; }
static char evs[256];
static void on_event(int h, const char *what, size_t chars) { size_t l = strlen(evs); snprintf(evs + l, sizeof evs - l, "%d:%s:%zu ", h, what, chars); }
static const SecFieldHost host = { on_event, now, NULL, NULL };

int main(void) {
    seckeep_init(now);
    secfield_init(&host);

    /* ---- kept: a token, for one family ---- */
    CHECK(seckeep_count() == 0 && seckeep_use(1, "lan", "nas", use, NULL) == -1 && seckeep_drop(1) == -1 && !seckeep_is(1, "lan", "nas"));
    int a = seckeep_put("lan", "nas", "clave ñ 1", 10, 0);
    CHECK(a > 0 && seckeep_count() == 1 && seckeep_is(a, "lan", "nas") && seckeep_test_bytes() == 10);
    CHECK(seckeep_use(a, "lan", "nas", use, NULL) == 0 && uses == 1 && got_n == 10 && !strcmp(got, "clave ñ 1"));
    CHECK(seckeep_use(a, "lan", "nas", use, NULL) == 0 && uses == 2 && seckeep_count() == 1);           /* used again: that is what it is for */
    /* the owner tag: another family's native is given nothing */
    CHECK(seckeep_use(a, "rdesk", "nas", use, NULL) == -1 && seckeep_use(a, "sql", "nas", use, NULL) == -1 && seckeep_use(a, "la", "nas", use, NULL) == -1 && seckeep_use(a, "lan ", "nas", use, NULL) == -1);
    CHECK(seckeep_use(a, NULL, "nas", use, NULL) == -1 && seckeep_use(a, "", "nas", use, NULL) == -1 && !seckeep_is(a, "rdesk", "nas") && uses == 2 && seckeep_use(a, "lan", "nas", NULL, NULL) == -1);
    /* the target: a password kept for one server is not one for another, whatever the family */
    CHECK(seckeep_use(a, "lan", "otro-nas", use, NULL) == -1 && seckeep_use(a, "lan", "NAS", use, NULL) == -1 && seckeep_use(a, "lan", "nas ", use, NULL) == -1 && seckeep_use(a, "lan", "na", use, NULL) == -1);
    CHECK(seckeep_use(a, "lan", "", use, NULL) == -1 && seckeep_use(a, "lan", NULL, use, NULL) == -1 && !seckeep_is(a, "lan", "otro-nas") && uses == 2);
    { int fa = seckeep_put("sql", "fav-a", "clave a", 7, 0), fb = seckeep_put("sql", "fav-b", "clave b", 7, 0);
      CHECK(seckeep_use(fa, "sql", "fav-b", use, NULL) == -1 && seckeep_use(fb, "sql", "fav-a", use, NULL) == -1);       /* kept for favourite A: refused for B */
      CHECK(seckeep_use(fa, "sql", "fav-a", use, NULL) == 0 && !strcmp(got, "clave a") && seckeep_use(fb, "sql", "fav-b", use, NULL) == 0 && !strcmp(got, "clave b"));
      uses = 2; seckeep_drop(fa); seckeep_drop(fb); }
    CHECK(seckeep_put("lan", "", "x", 1, 0) == -1 && seckeep_put("lan", NULL, "x", 1, 0) == -1 && seckeep_put("lan", "a\nb", "x", 1, 0) == -1);       /* no target, no keeping */
    { static char longt[SECKEEP_TARGET + 8]; memset(longt, 'h', SECKEEP_TARGET); CHECK(seckeep_put("lan", longt, "x", 1, 0) == -1); }
    /* what can't be kept */
    CHECK(seckeep_put("LAN", "nas", "x", 1, 0) == -1 && seckeep_put("lan1", "nas", "x", 1, 0) == -1 && seckeep_put("", "nas", "x", 1, 0) == -1 && seckeep_put(NULL, "nas", "x", 1, 0) == -1);
    CHECK(seckeep_put("averyverylongtagname", "nas", "x", 1, 0) == -1 && seckeep_put("lan", "nas", "", 0, 0) == -1 && seckeep_put("lan", "nas", NULL, 3, 0) == -1 && seckeep_put("lan", "nas", "a\0b", 3, 0) == -1);
    { static char big[PKF_MAX + 4]; memset(big, 'x', sizeof big); CHECK(seckeep_put("lan", "nas", big, PKF_MAX, 0) == -1 && seckeep_put("lan", "nas", big, PKF_MAX - 1, 0) > 0); }
    CHECK(seckeep_count() == 2);
    /* dropped: wiped and gone, and its number is never anyone's again */
    int b = seckeep_put("rdesk", "nas", "otra", 4, 0);
    CHECK(b > a + 1 && seckeep_drop(a) == 0 && seckeep_drop(a) == -1 && seckeep_use(a, "lan", "nas", use, NULL) == -1 && seckeep_count() == 2);
    int c = seckeep_put("lan", "nas", "nueva", 5, 0);
    CHECK(c > b && c != a && seckeep_use(a, "lan", "nas", use, NULL) == -1);                           /* a's slot is reused; its token is not */
    CHECK(seckeep_use(b, "rdesk", "nas", use, NULL) == 0 && !strcmp(got, "otra") && seckeep_use(c, "lan", "nas", use, NULL) == 0 && !strcmp(got, "nueva"));
    /* no more than SECKEEP_MAX */
    seckeep_wipe_all();
    CHECK(seckeep_count() == 0 && seckeep_test_clean());
    int t[SECKEEP_MAX + 1], prev = c;
    for (int i = 0; i <= SECKEEP_MAX; i++) t[i] = seckeep_put("sql", "nas", "p", 1, 0);
    CHECK(t[SECKEEP_MAX - 1] > prev && t[SECKEEP_MAX] == -1 && seckeep_count() == SECKEEP_MAX);
    for (int i = 1; i < SECKEEP_MAX; i++) CHECK(t[i] == t[i - 1] + 1);

    /* ---- the time limit: ten minutes, by the tick or by the next look ---- */
    seckeep_wipe_all();
    int k1 = seckeep_put("lan", "nas", "diez minutos", 12, 0), k2 = seckeep_put("rdesk", "nas", "mientras viva", 13, 1);
    clock_ms += SECKEEP_MS - 1;
    seckeep_tick();
    CHECK(seckeep_count() == 2 && seckeep_use(k1, "lan", "nas", use, NULL) == 0);
    clock_ms += 1;
    CHECK(seckeep_use(k1, "lan", "nas", use, NULL) == -1 && !seckeep_is(k1, "lan", "nas"));                   /* gone at its time even before the tick */
    CHECK(seckeep_count() == 1 && seckeep_test_bytes() == 13);
    int k3 = seckeep_put("lan", "nas", "otro", 4, 0);
    clock_ms += SECKEEP_MS;
    seckeep_tick();
    CHECK(seckeep_count() == 1 && seckeep_use(k3, "lan", "nas", use, NULL) == -1);
    clock_ms += 100.0 * SECKEEP_MS;
    seckeep_tick();
    CHECK(seckeep_use(k2, "rdesk", "nas", use, NULL) == 0 && !strcmp(got, "mientras viva"));           /* one kept for its owner's life has no time limit… */
    /* ---- the wipe triggers (the lock, a switch, the session leaving the monitor, the shell's end): everything ---- */
    seckeep_put("lan", "nas", "x", 1, 0);
    seckeep_wipe_all();
    CHECK(seckeep_count() == 0 && seckeep_use(k2, "rdesk", "nas", use, NULL) == -1 && seckeep_test_bytes() == 0 && seckeep_test_clean());      /* …but is wiped with the rest */
    int after = seckeep_put("lan", "nas", "x", 1, 0);
    CHECK(after > k3);                                                                       /* numbers go on after a wipe */
    seckeep_wipe_all();

    /* ---- a field filled by lord-server (lord.secret.fill): in place of what it held, whole or not at all ---- */
    int f = secfield_add();
    secfield_focus(f);
    secfield_key(KEY_A, 1); secfield_key(KEY_A, 0);
    evs[0] = 0;
    CHECK(secfield_set(f, "de la bóveda", 13) == 0 && secfield_chars(f) == 12 && secfield_test_bytes() == 13);
    { char want[32]; snprintf(want, sizeof want, "%d:change:12 ", f); CHECK(!strcmp(evs, want)); }
    uses = 0;
    CHECK(secfield_set(f, "corta", 5) == 0 && secfield_chars(f) == 5 && secfield_test_bytes() == 5);      /* a shorter one: nothing of the longer is left */
    CHECK(secfield_set(f, "con\nsalto", 9) == -1 && secfield_set(f, "tab\taqui", 8) == -1 && secfield_set(f, "bad \xff", 5) == -1 && secfield_set(f, "", 0) == -1 && secfield_set(f, "a\0b", 3) == -1);
    { static char big[PKF_MAX + 4]; memset(big, 'x', sizeof big); CHECK(secfield_set(f, big, PKF_MAX) == -1); }
    CHECK(secfield_chars(f) == 5 && secfield_set(f + 1, "x", 1) == -1 && secfield_set(0, "x", 1) == -1);  /* refused: the field is as it was */
    CHECK(secfield_take(f, use, NULL) == 0 && uses == 1 && !strcmp(got, "corta") && secfield_test_clean());
    int app = secfield_add_for(4001);
    CHECK(secfield_set(app, "x", 1) == -1);                                                  /* the desktop's fill never reaches an app's field */
    secfield_wipe_all();

    printf("seckeep-test: %d checks, %d failed\n", run, bad);
    return bad ? 1 : 0;
}
