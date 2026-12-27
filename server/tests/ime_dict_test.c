/* ime_dict_test.c — the person's own dictionary in ~/.local/share/lordos/ime (GitHub #646): a large one is loaded whole
 * (it used to stop at 262,144 entries, and pinyin at 131,072, without a word), and one that can't be used, or only in
 * part, is said. Each case runs in its own process (a dictionary is loaded once) with a home of its own; the person's
 * real one is never read. */
#include "ime.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define ENTRIES 302000                  /* what SKK's recommended set merges to, in the report */

static char home[64], dir[128];
static int fails;

static void check(const char *name, int ok) { printf("%s %s\n", ok ? "ok" : "FAIL", name); if (!ok) fails++; }

static const char *path_of(const char *name) {
    static char p[256];
    snprintf(p, sizeof p, "%s/%s", dir, name);
    return p;
}

/* A reading of six kana, in the dictionary's order: か き く け こ さ し す せ そ as digits. EUC-JP 0xA4 and: */
static const unsigned char kana2[10] = { 0xAB, 0xAD, 0xAF, 0xB1, 0xB3, 0xB5, 0xB7, 0xB9, 0xBB, 0xBD };
static const char *const roman[10] = { "ka", "ki", "ku", "ke", "ko", "sa", "si", "su", "se", "so" };
static void digits(int n, int d[6]) { for (int i = 5; i >= 0; i--, n /= 10) d[i] = n % 10; }
static void reading(FILE *f, int n) { int d[6]; digits(n, d); for (int i = 0; i < 6; i++) { fputc(0xA4, f); fputc(kana2[d[i]], f); } }
static void typed(int n, char *out) { int d[6]; digits(n, d); out[0] = 0; for (int i = 0; i < 6; i++) strcat(out, roman[d[i]]); }

/* the text the first candidate has after typing keys (Space converts) */
static const char *convert(const char *keys) {
    char out[512];
    ime_reset();
    for (const char *p = keys; *p; p++) {
        KeyInfo k;
        memset(&k, 0, sizeof k);
        k.key[0] = k.chr[0] = *p;
        ime_key(&k, out, sizeof out);
    }
    return ime_state()->preedit;
}

static int found(int n) {
    char keys[32], want[32];
    typed(n, keys);
    strcat(keys, " ");
    snprintf(want, sizeof want, "W%d", n);
    return !strcmp(convert(keys), want);
}

static void large(void) {
    FILE *f = fopen(path_of("SKK-JISYO.L"), "w");
    fputs(";; okuri-ari entries.\n;; okuri-nasi entries.\n", f);
    for (int i = 0; i < ENTRIES; i++) { reading(f, i); fprintf(f, " /W%d/\n", i); }
    fclose(f);
    check("large: loaded", ime_set("kana") == 0);
    ime_context(1);
    check("large: the first entry", found(0));
    check("large: entry 262,144", found((1 << 18) - 1));
    check("large: entry 262,145", found(1 << 18));
    check("large: the last entry", found(ENTRIES - 1));
    const char *file;
    check("large: nothing to say", ime_dict_problem(&file) == IME_DICT_OK && !file[0]);
}

/* a file that isn't used: said, and the computer's takes its place (when it is installed) */
static void unused(const char *name, int problem) {
    char title[96];
    int r = ime_set("kana"), sys = !access("/usr/share/skk/SKK-JISYO.L", R_OK) || !access("/usr/share/skk/SKK-JISYO", R_OK);
    const char *file;
    snprintf(title, sizeof title, "%s: said, with its path", name);
    check(title, ime_dict_problem(&file) == problem && !strcmp(file, path_of("SKK-JISYO.L")));
    snprintf(title, sizeof title, "%s: the computer's dictionary instead", name);
    if (sys) { ime_context(1); check(title, r == 0 && !strcmp(convert("toukyou "), "東京")); }
    else check(title, r == 1);
    ime_set("hangul");
    snprintf(title, sizeof title, "%s: not said of another method", name);
    check(title, ime_dict_problem(&file) == IME_DICT_OK && !file[0]);
}
static void too_big(void) {
    FILE *f = fopen(path_of("SKK-JISYO.L"), "w");
    fclose(f);
    if (truncate(path_of("SKK-JISYO.L"), 64 << 20)) check("too big: file", 0);
    unused("too big", IME_DICT_BIG);
}
static void utf8(void) {
    FILE *f = fopen(path_of("SKK-JISYO.L"), "w");
    fputs(";; okuri-ari entries.\n;; okuri-nasi entries.\nかき /柿/\n", f);
    fclose(f);
    unused("in UTF-8", IME_DICT_BAD);
}
static void headerless(void) {
    FILE *f = fopen(path_of("SKK-JISYO.L"), "w");
    reading(f, 1);
    fputs(" /W1/\n", f);
    fclose(f);
    unused("without SKK's headers", IME_DICT_BAD);
}
static void unreadable(void) {
    if (!geteuid()) { printf("skipped unreadable: needs a user other than root\n"); return; }
    FILE *f = fopen(path_of("SKK-JISYO.L"), "w");
    fputs("x", f);
    fclose(f);
    chmod(path_of("SKK-JISYO.L"), 0);
    unused("unreadable", IME_DICT_BAD);
}

/* used, but the search can't find everything */
static void partial(const char *name) {
    char title[96];
    const char *file;
    int r = ime_set("kana");
    snprintf(title, sizeof title, "%s: used, and said", name);
    check(title, r == 0 && ime_dict_problem(&file) == IME_DICT_ORDER && !strcmp(file, path_of("SKK-JISYO.L")));
}
static void unordered(void) {
    FILE *f = fopen(path_of("SKK-JISYO.L"), "w");
    fputs(";; okuri-ari entries.\n;; okuri-nasi entries.\n", f);
    reading(f, 5); fputs(" /W5/\n", f);
    reading(f, 3); fputs(" /W3/\n", f);
    fclose(f);
    partial("out of order");
}
static void joined(void) {
    FILE *f = fopen(path_of("SKK-JISYO.L"), "w");
    for (int i = 0; i < 2; i++) {
        fputs(";; okuri-ari entries.\n;; okuri-nasi entries.\n", f);
        reading(f, i); fprintf(f, " /W%d/\n", i);
    }
    fclose(f);
    partial("two files put together");
}
static void repeated(void) {
    FILE *f = fopen(path_of("SKK-JISYO.L"), "w");
    fputs(";; okuri-nasi entries.\n", f);
    reading(f, 5); fputs(" /W5/\n", f);
    reading(f, 5); fputs(" /X5/\n", f);
    fclose(f);
    partial("a reading twice");
}

static void pinyin(void) {
    const int n = 140000;                   /* over 131,072 entries and over 1 MB of keys */
    FILE *f = fopen(path_of("pinyin_simp.dict.yaml"), "w");
    fputs("---\nname: test\n...\n", f);
    for (int i = 0; i < n; i++) {
        fprintf(f, "W%d\tq", i);
        for (int k = 0, v = i; k < 6; k++, v /= 26) fputc('a' + v % 26, f);
        fputs("nihao\t1\n", f);
    }
    fclose(f);
    check("pinyin: loaded", ime_set("pinyin") == 0 && ime_dict_problem(NULL) == IME_DICT_OK);
    ime_context(1);
    char keys[32] = "q", want[16];
    for (int k = 0, v = n - 1; k < 6; k++, v /= 26) { keys[k + 1] = (char)('a' + v % 26); keys[k + 2] = 0; }
    strcat(keys, "nihao");
    snprintf(want, sizeof want, "W%d", n - 1);
    convert(keys);
    check("pinyin: the last entry", ime_state()->ncand > 0 && !strcmp(ime_state()->cand[0], want));
}
static void pinyin_bad(void) {
    FILE *f = fopen(path_of("pinyin_simp.dict.yaml"), "w");
    fputs("not a dictionary\n", f);
    fclose(f);
    const char *file;
    ime_set("pinyin");
    check("pinyin: a bad file is said", ime_dict_problem(&file) == IME_DICT_BAD && !strcmp(file, path_of("pinyin_simp.dict.yaml")));
}

int main(void) {
    static void (*const cases[])(void) = { large, too_big, utf8, headerless, unreadable, unordered, joined, repeated, pinyin, pinyin_bad };
    int bad = 0;
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        fflush(stdout);
        pid_t p = fork();
        if (!p) {
            snprintf(home, sizeof home, "/tmp/ime-dict-test.XXXXXX");
            if (!mkdtemp(home)) _exit(1);
            setenv("HOME", home, 1);
            char sub[96];
            const char *const parts[] = { ".local", ".local/share", ".local/share/lordos", ".local/share/lordos/ime" };
            for (int k = 0; k < 4; k++) { snprintf(sub, sizeof sub, "%s/%s", home, parts[k]); mkdir(sub, 0700); }
            snprintf(dir, sizeof dir, "%s", sub);
            cases[i]();
            unlink(path_of("SKK-JISYO.L"));
            unlink(path_of("pinyin_simp.dict.yaml"));
            for (int k = 3; k >= 0; k--) { snprintf(sub, sizeof sub, "%s/%s", home, parts[k]); rmdir(sub); }
            rmdir(home);
            fflush(stdout);
            _exit(fails != 0);
        }
        int st;
        if (p < 0 || waitpid(p, &st, 0) != p || st) bad = 1;
    }
    if (bad) printf("ime-dict-test: FAILED\n");
    return bad;
}
