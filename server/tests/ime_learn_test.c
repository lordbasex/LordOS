/* ime_learn_test.c — the words chosen when converting Japanese are offered first the next time (GitHub #537; ime.c,
 * imelearn.c), and what must never be remembered isn't. Each case runs in its own process with a home and a small
 * dictionary of its own; the person's real files are never read nor written. */
#include "bgsave.h"
#include "ime.h"
#include "imelearn.h"

#include <iconv.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static char home[64], dir[128];
static int fails;
static void check(const char *name, int ok) { printf("%s %s\n", ok ? "ok" : "FAIL", name); if (!ok) fails++; }

static const char *path_of(const char *name) {
    static char p[256];
    snprintf(p, sizeof p, "%s/%s", dir, name);
    return p;
}
static void dictionary(void) {
    char in[] = ";; okuri-ari entries.\nみr /見/観/\nかk /書/描/欠/\n"
                ";; okuri-nasi entries.\nかんじ /漢字/感じ/幹事/\nき /木/気/\nは /葉/歯/\nはし /橋/箸/端/\n";
    char out[1024], *ip = in, *op = out;
    size_t il = sizeof in - 1, ol = sizeof out;
    iconv_t cd = iconv_open("EUC-JP", "UTF-8");
    iconv(cd, &ip, &il, &op, &ol);
    iconv_close(cd);
    FILE *f = fopen(path_of("SKK-JISYO.L"), "w");
    fwrite(out, 1, sizeof out - ol, f);
    fclose(f);
}
static const char *file_text(void) {
    static char t[4096];
    bgsave_flush(NULL);
    FILE *f = fopen(path_of("learned"), "r");
    size_t n = f ? fread(t, 1, sizeof t - 1, f) : 0;
    t[n] = 0;
    if (f) fclose(f);
    return f ? t : "(none)";
}

static char out[1024];
/* keys as in ime_test.c: _ Space, ^ Enter, ~ Escape, > ArrowRight, * a key by an AI agent follows */
static void type(const char *keys) {
    out[0] = 0;
    for (const char *p = keys; *p; p++) {
        KeyInfo k;
        char c[512];
        if (*p == '*') { ime_agent_key(); continue; }
        memset(&k, 0, sizeof k);
        if (*p == '_') strcpy(k.key, " "), strcpy(k.chr, " ");
        else if (*p == '^') strcpy(k.key, "Enter");
        else if (*p == '~') strcpy(k.key, "Escape");
        else if (*p == '>') strcpy(k.key, "ArrowRight");
        else k.key[0] = k.chr[0] = *p;
        ime_key(&k, c, sizeof c);
        strcat(out, c);
    }
}
static int gives(const char *keys, const char *want) { type(keys); int ok = !strcmp(out, want); if (!ok) printf("  \"%s\" gave %s, not %s\n", keys, out, want); return ok; }
static int first(const char *keys, const char *want) {
    type(keys);
    int ok = !strcmp(ime_state()->cand[0], want);
    if (!ok) printf("  \"%s\" offers %s first, not %s\n", keys, ime_state()->cand[0], want);
    type("~~");
    return ok;
}
static void field(int mode) { ime_context(0); ime_context(1); ime_learn(mode); }

static void remembers(void) {
    field(IME_LEARN_KEEP);
    check("before: the dictionary's order", first("hasi_", "橋"));
    check("the default accepted writes nothing", gives("hasi_^", "橋") && !strcmp(file_text(), "(none)") && imelearn_count() == 0);
    check("another one chosen", gives("hasi__^", "箸"));
    check("comes first", first("hasi_", "箸"));
    check("chosen by its number", gives("kanzi_3", "幹事") && first("kanzi_", "幹事"));
    check("the others keep their order", (type("kanzi_"), !strcmp(ime_state()->cand[1], "漢字") && !strcmp(ime_state()->cand[2], "感じ")));
    type("~~");
    check("typed and not converted: nothing", gives("hasi^", "はし") && imelearn_count() == 2);
    check("cancelled: nothing", (type("hasi__~~"), first("hasi_", "箸")));
    check("typing on confirms it too", (type("hasi___ka^"), first("hasi_", "端")));
    struct stat sb;
    const char *t = file_text();
    check("the file: readings and words, 0600", strstr(t, "かんじ\t幹事\n") && !stat(path_of("learned"), &sb) && (sb.st_mode & 0777) == 0600);
}
static void back(void) {
    field(IME_LEARN_KEEP);
    type("hasi__^");
    check("the dictionary's first chosen again: forgotten", gives("hasi__^", "橋") && first("hasi_", "橋") && imelearn_count() == 0 && !strcmp(file_text(), ""));
}
static void okurigana(void) {
    field(IME_LEARN_KEEP);
    check("書く before", first("kaku_", "書く"));
    check("描く chosen", gives("kaku__^", "描く"));
    check("描き comes first as well", first("kakimasu_", "描き"));
    type("kaku_");
    int kata = 0;
    while (kata < ime_state()->ncand && strcmp(ime_state()->cand[kata], "カク")) kata++;
    type("~~");
    char keys[16] = "kaku_x";
    keys[5] = (char)('1' + kata);
    check("カク chosen", gives(keys, "カク") && first("kaku_", "カク"));
    check("and not of 描き", first("kakimasu_", "描き"));
    check("観 before ます", gives("mimasu__^", "観ます") && first("mimasu_", "観"));
}
static void particles(void) {
    field(IME_LEARN_KEEP);
    type("ki_");
    check("a particle chosen as a word", gives("~~ha__^", "葉"));
    check("は still comes first", first("ha_", "は"));
    type("ha__");
    check("歯 chosen", (type("_^"), !strcmp(out, "歯")));
    type("ha_");
    check("and is the next one", !strcmp(ime_state()->cand[0], "は") && !strcmp(ime_state()->cand[1], "歯"));
    type("~~");
}
static void private(void) {
    field(IME_LEARN_KEEP);
    type("hasi__^");
    field(IME_LEARN_USE);
    check("private field: what was learned is offered", first("hasi_", "箸"));
    check("private field: nothing remembered", gives("kanzi__^", "感じ") && imelearn_count() == 1 && !strstr(file_text(), "感じ"));
    field(IME_LEARN_OFF);
    check("off: the dictionary's order", first("hasi_", "橋"));
    check("off: nothing remembered", gives("kanzi__^", "感じ") && imelearn_count() == 1);
    field(IME_LEARN_KEEP);
    ime_context(0);
    ime_context(1);
    check("a field that says nothing: off", gives("kanzi__^", "感じ") && first("hasi_", "橋") && imelearn_count() == 1);
}
static void session(void) {
    field(IME_LEARN_KEEP);
    type("hasi__^");
    field(IME_LEARN_SESSION);
    type("kanzi__^");
    check("session: offered first", first("kanzi_", "感じ"));
    check("session: a kept one replaced meanwhile", gives("hasi___^", "端") && first("hasi_", "端"));
    field(IME_LEARN_KEEP);
    type("kaku__^");
    check("session: never written, nor by a later save", !strcmp(file_text(), "はし\t箸\nかk\t描\n"));
}
/* decided when the word is committed, whatever the field said when it took the focus */
static int most = IME_LEARN_KEEP;
static int limit(void) { return most; }
static void later(void) {
    ime_learn_limit(limit);
    field(IME_LEARN_KEEP);
    type("hasi__^");
    type("kanzi__");                        /* a safe is opened meanwhile, the field keeping the focus */
    most = IME_LEARN_SESSION;
    type("^");
    check("a safe opened while composing: used, not written", first("kanzi_", "感じ") && !strcmp(file_text(), "はし\t箸\n"));
    type("kaku__^");
    check("and nothing after it", first("kaku_", "描く") && !strcmp(file_text(), "はし\t箸\n"));
    most = IME_LEARN_USE;
    check("a password asked for while composing: nothing", gives("ki__^", "気") && first("ki_", "木"));
    most = IME_LEARN_KEEP;
    field(IME_LEARN_USE);
    check("the limit gives a private field nothing more", gives("ki__^", "気") && first("ki_", "木"));
    field(IME_LEARN_KEEP);
    type("ki__");
    ime_learn(IME_LEARN_OFF);               /* the switch, with the field focused */
    check("switched off while composing: nothing", (type("^"), !strcmp(out, "気")) && !strstr(file_text(), "気"));
}
static void agent(void) {
    field(IME_LEARN_KEEP);
    check("typed by an AI agent: nothing", gives("*h*a*s*i*_*_*^", "箸") && imelearn_count() == 0);
    check("confirmed by one: nothing", gives("hasi__*^", "箸") && imelearn_count() == 0);
    check("begun by one: nothing", gives("*hasi__^", "箸") && imelearn_count() == 0);
    check("the person's next: yes", gives("hasi__^", "箸") && imelearn_count() == 1);
}
static void forgets(void) {
    field(IME_LEARN_KEEP);
    type("hasi__^kanzi__^");
    imelearn_forget();                      /* with a save on its way */
    check("forgotten, on the disk too", first("hasi_", "橋") && imelearn_count() == 0 && !strcmp(file_text(), ""));
    check("no copy left", access(path_of("learned.tmp"), F_OK));
}
/* what another program could have written: used only to order what the dictionary offers */
static void hostile(void) {
    FILE *f = fopen(path_of("learned"), "w");
    fputs("はし\trm -rf\nかんじ\t幹事\nno tab\n\t\nき\t\xff\xfe\nき\t気\x1b[31m\nき\t気\nかんじ\t感じ\n", f);
    for (int i = 0; i < 90; i++) fputs("か", f);
    fputs("\t漢\nき\tcut", f);
    fclose(f);
    field(IME_LEARN_KEEP);
    check("a word the dictionary doesn't have isn't offered", first("hasi_", "橋"));
    check("the last line of a reading counts", first("kanzi_", "感じ"));
    check("lines that aren't entries are skipped", imelearn_count() == 3 && first("ki_", "気"));
}
static void linked(void) {
    char other[160];
    snprintf(other, sizeof other, "%s/other", home);
    FILE *f = fopen(other, "w");
    fputs("はし\t箸\n", f);
    fclose(f);
    if (symlink(other, path_of("learned"))) check("link", 0);
    field(IME_LEARN_KEEP);
    check("a link isn't read", first("hasi_", "橋") && imelearn_count() == 0);
    type("kanzi__^");
    bgsave_flush(NULL);
    struct stat sb;
    check("nor written through", !stat(other, &sb) && sb.st_size == (off_t)strlen("はし\t箸\n") && !lstat(path_of("learned"), &sb) && S_ISREG(sb.st_mode));
    unlink(other);
}
static void bounded(void) {
    char k[IMEL_KEY + 8];
    for (int i = 0; i < IMEL_MAX + 10; i++) { snprintf(k, sizeof k, "k%d", i); imelearn_put(k, "w", 0); }
    check("at most IMEL_MAX, the oldest leaves", imelearn_count() == IMEL_MAX && !imelearn_get("k9") && imelearn_get("k10"));
    imelearn_put("k10", "w", 0);
    imelearn_put("one more", "w", 0);
    check("used again: not the oldest any more", imelearn_get("k10") && !imelearn_get("k11"));
    memset(k, 'a', IMEL_KEY);
    k[IMEL_KEY] = 0;
    imelearn_put(k, "w", 0);
    check("a reading as long as a sentence isn't remembered", !imelearn_get(k));
}

int main(void) {
    static void (*const cases[])(void) = { remembers, back, okurigana, particles, private, session, later, agent, forgets, hostile, linked, bounded };
    int bad = 0;
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        fflush(stdout);
        pid_t p = fork();
        if (!p) {
            snprintf(home, sizeof home, "/tmp/ime-learn-test.XXXXXX");
            if (!mkdtemp(home)) _exit(1);
            setenv("HOME", home, 1);
            char sub[96];
            const char *const parts[] = { ".local", ".local/share", ".local/share/lordos", ".local/share/lordos/ime" };
            for (int k = 0; k < 4; k++) { snprintf(sub, sizeof sub, "%s/%s", home, parts[k]); mkdir(sub, 0700); }
            snprintf(dir, sizeof dir, "%s", sub);
            dictionary();
            if (ime_set("kana")) check("dictionary", 0);
            cases[i]();
            bgsave_flush(NULL);
            unlink(path_of("SKK-JISYO.L"));
            unlink(path_of("learned"));
            for (int k = 3; k >= 0; k--) { snprintf(sub, sizeof sub, "%s/%s", home, parts[k]); rmdir(sub); }
            if (rmdir(home)) check("nothing else left in the home", 0);
            fflush(stdout);
            _exit(fails != 0);
        }
        int st;
        if (p < 0 || waitpid(p, &st, 0) != p || st) bad = 1;
    }
    if (bad) printf("ime-learn-test: FAILED\n");
    return bad;
}
