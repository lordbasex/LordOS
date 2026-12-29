/* ime_phrase_test.c — how a Japanese phrase is split into words when it is converted (ime.c; GitHub #537, #697):
 *  - with a small dictionary of its own: a loanword the dictionary doesn't have is one word, without the particles and endings
 *    around it; なら, たり, ても… are endings only after another word; and the words the person chose, and the dictionary's, win;
 *  - with the computer's dictionary (skkdic), the phrases of ime-ja.txt, and how many of ime-ja-sets.txt come out right; skipped
 *    without it.
 * Run from server/. The person's own files are never read nor written. */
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

/* the readings in SKK's order: okuri-ari descending, okuri-nasi ascending (ー comes before the kana) */
static const char words[] =
    ";; okuri-ari entries.\n"
    "わすr /忘/\nとz /閉/綴/\nたべr /食べ/\nたr /垂/足/\nたb /食/賜/\nおしe /教/\nおくt /送/贈/\nおくr /送/贈/遅/後/\nおk /起/置/\n"
    "あたらしi /新し/\n"
    ";; okuri-nasi entries.\n"
    "ー /〜/\nあし /足/\nいん /印/\nえ /絵/\nおかね /お金/\nおくれ /遅れ/後れ/\nおしえ /押絵/\nか /蚊/\nがくせい /学生/\nき /木/\n"
    "こ /子/\nこーひー /珈琲/コーヒー/\nご /五/\nしごと /仕事/\nす /酢/\nそふ /祖父/\nた /田/他/\nたら /鱈/\nたり /足り/\n"
    "て /手/\nてがみ /手紙/\nでんわ /電話/\nと /戸/\nとーる /通る/\nなまえ /名前/\nなら /奈良/\nぴ /日/\nめ /目/芽/\nる /縷/\n"
    "わたし /私/\nん /ン/\n";

static void dictionary(const char *utf8) {
    static char in[4096], out[4096];
    char *ip = in, *op = out, path[256];
    snprintf(in, sizeof in, "%s", utf8);
    size_t il = strlen(in), ol = sizeof out;
    iconv_t cd = iconv_open("EUC-JP", "UTF-8");
    iconv(cd, &ip, &il, &op, &ol);
    iconv_close(cd);
    snprintf(path, sizeof path, "%s/SKK-JISYO.L", dir);
    FILE *f = fopen(path, "w");
    fwrite(out, 1, sizeof out - ol, f);
    fclose(f);
}

static char out[1024];
static void press(const char *key, const char *chr, int shift) {
    KeyInfo k;
    char c[1024];
    memset(&k, 0, sizeof k);
    snprintf(k.key, sizeof k.key, "%s", key);
    snprintf(k.chr, sizeof k.chr, "%s", chr);
    k.shift = shift;
    ime_key(&k, c, sizeof c);
    strncat(out, c, sizeof out - strlen(out) - 1);
}
/* keys as in ime_test.c: _ Space, ^ Enter, ~ Escape, > ArrowRight, ) Shift+ArrowRight, ( Shift+ArrowLeft */
static void type(const char *keys) {
    out[0] = 0;
    for (const char *p = keys; *p; p++) {
        char one[2] = { *p, 0 };
        if (*p == '_') press(" ", " ", 0);
        else if (*p == '^') press("Enter", "", 0);
        else if (*p == '~') press("Escape", "", 0);
        else if (*p == '>') press("ArrowRight", "", 0);
        else if (*p == ')' || *p == '(') press(*p == ')' ? "ArrowRight" : "ArrowLeft", "", 1);
        else press(one, one, 0);
    }
}
static void gives(const char *romaji, const char *want) {
    char keys[512], name[1600];
    snprintf(keys, sizeof keys, "%s_^", romaji);
    type(keys);
    int ok = !strcmp(out, want);
    snprintf(name, sizeof name, "%s: %s%s%s", romaji, want, ok ? "" : ", not ", ok ? "" : out);
    check(name, ok);
}
static void loanwords(void) {
    gives("me-ru", "メール");
    gives("konnpyu-ta-", "コンピューター");
    gives("fairu", "ファイル");
    gives("sofutowea", "ソフトウェア");               /* not 祖父|と|ウェア */
    gives("innsuto-ru", "インストール");               /* not 印|ストール */
    gives("me-rudesu", "メールです");
    gives("me-runonamae", "メールの名前");
    gives("me-rutodennwa", "メールと電話");
    gives("konome-ru", "このメール");
    gives("watasinome-ru", "私のメール");
    gives("atarasiime-ru", "新しいメール");
    gives("me-ruwookutte", "メールを送って");
    gives("no-towo", "ノートを");                       /* と is the word's here */
    gives("me-ru,me-ru", "メール、メール");
    gives("apuri", "アプリ");                           /* a whole reading nothing is known of */
    gives("ewota", "絵を田");                           /* a phrase of short words is not one */
}

static void endings(void) {
    gives("gakuseinara", "学生なら");
    gives("nara", "奈良");
    gives("naranonamae", "奈良の名前");
    gives("tarawotaberu", "鱈を食べる");
    gives("tarinai", "足りない");
    gives("okanegatarinai", "お金が足りない");
    gives("temoasimo", "手も足も");
    gives("tabetemiru", "食べてみる");
    gives("tabenai", "食べない");
    gives("osietekudasai", "教えてください");
    gives("okurete", "遅れて");                         /* not 送れて */
    gives("okite", "起きて");                           /* not 置きて */
    gives("tojite", "閉じて");                          /* not 閉じ手 */
    gives("wasureta", "忘れた");                        /* not 忘れ田 */
}

/* what the dictionary has and what was chosen before come before those rules */
static void chosen(void) {
    gives("ko-hi-desu", "珈琲です");
    gives("ko-hi-nonamae", "珈琲の名前");
    ime_learn(IME_LEARN_KEEP);
    type("ko-hi-__^");
    check("the dictionary's second word is chosen", !strcmp(out, "コーヒー"));
    gives("ko-hi-desu", "コーヒーです");
    type("gakuseinara_>_^");
    check("奈良 is chosen after a noun", !strcmp(out, "学生奈良"));
    gives("gakuseinara", "学生奈良");
    type("gakuseinara_>_^");
    check("and then the hiragana again", !strcmp(out, "学生なら"));
    gives("gakuseinara", "学生なら");
    type("okurete___^");
    int other = strcmp(out, "遅れて") != 0;
    char want[sizeof out];
    snprintf(want, sizeof want, "%s", out);
    check("another verb than the noun's (遅れ) is chosen before て", other);
    gives("okurete", want);
    type("me-ru__^");
    check("a loanword is left in hiragana", !strcmp(out, "めーる"));
    gives("me-rudesu", "めーるです");
}

/* a candidate holds 31 kana: a longer phrase keeps them all, and no character is cut in two */
static void longest(void) {
    char keys[256] = "";
    for (int i = 0; i < 100; i++) strcat(keys, "te");
    type(keys);
    type("_^");
    int n = 0;
    for (const char *p = out; *p; p++) n += (*p & 0xc0) != 0x80;
    printf("  100 kana gave %d characters\n", n);
    check("a phrase of 100 words is converted whole", n == 100);
    keys[80] = 0;
    type(keys);
    type("_");
    for (int i = 0; i < 39; i++) type(")");
    const char *s = ime_state()->preedit;
    size_t len = strlen(s);
    check("a segment made as long as it goes has whole characters", len >= 3 && len % 3 == 0 && ((unsigned char)s[len - 3] & 0xf0) == 0xe0);
    type("~~");
}

static void one(void (*test)(void), const char *title) {
    char path[256];
    snprintf(path, sizeof path, "%s/learned", dir);
    unlink(path);
    fflush(stdout);
    pid_t pid = fork();
    if (!pid) {
        printf("-- %s\n", title);
        ime_set("kana");
        ime_context(1);
        test();
        fflush(stdout);
        _exit(fails > 0);
    }
    int st = 1;
    waitpid(pid, &st, 0);
    if (!WIFEXITED(st) || WEXITSTATUS(st)) fails++;
}

/* ime-ja.txt with the computer's dictionary: romaji|expected; a line with ? is a phrase known to come out wrong */
static void phrases(void) {
    FILE *f = fopen("tests/ime-ja.txt", "r");
    char l[1024];
    int n = 0, right = 0, known = 0;
    if (!f) { check("tests/ime-ja.txt", 0); return; }
    while (fgets(l, sizeof l, f)) {
        l[strcspn(l, "\n")] = 0;
        char *want = strchr(l, '|');
        int wrong = l[0] == '?';
        if (l[0] == '#' || !want) continue;
        *want++ = 0;
        type(l + wrong);
        type("_^");
        int ok = !strcmp(out, want);
        n++;
        right += ok;
        if (ok && wrong) printf("  %s comes out right now: take its ? away\n", want);
        if (ok || wrong) { known += !ok; continue; }
        printf("  %s gives %s\n", l, out);
        check(want, 0);
    }
    fclose(f);
    printf("  %d of %d right, %d known to be wrong\n", right, n, known);
    check("the phrases of ime-ja.txt", n > 100 && right + known == n);
}

/* ime-ja-sets.txt with the computer's dictionary: how many of each set come out right at the first try, wrong ones too. Nothing is
 * chosen, so nothing is learned from one phrase to the next. */
static void sets(void) {
    FILE *f = fopen("tests/ime-ja-sets.txt", "r");
    char l[1024], name[200] = "";
    int n = 0, right = 0, least = 0, total = 0;
    if (!f) { check("tests/ime-ja-sets.txt", 0); return; }
    for (int more = 1; more;) {
        more = fgets(l, sizeof l, f) != NULL;
        if (!more || l[0] == '=') {
            if (name[0]) {
                printf("  %s: %d of %d right%s\n", name, right, n, right > least ? "; more than what is written there" : "");
                check(name, n > 100 && right >= least);
            }
            total += n;
            n = right = 0;
            if (!more) break;
        }
        l[strcspn(l, "\n")] = 0;
        char *want = strchr(l, '|'), *at = NULL;
        if (l[0] == '#' || !want) continue;
        *want++ = 0;
        if (l[0] == '=') { snprintf(name, sizeof name, "%s", l + 1); least = atoi(want); continue; }
        type(l);
        type("_");
        for (char *w = strtok_r(want, "/", &at); w; w = strtok_r(NULL, "/", &at)) if (!strcmp(w, ime_state()->preedit)) { right++; break; }
        type("~~");
        n++;
    }
    fclose(f);
    check("both sets of ime-ja-sets.txt, whole", total == 481 + 304);
}

int main(void) {
    snprintf(home, sizeof home, "/tmp/ime-phrase-XXXXXX");
    if (!mkdtemp(home)) return 2;
    setenv("HOME", home, 1);
    snprintf(dir, sizeof dir, "%s/.local/share/lordos/ime", home);
    char cmd[512];
    snprintf(cmd, sizeof cmd, "%s/.local", home); mkdir(cmd, 0700);
    snprintf(cmd, sizeof cmd, "%s/.local/share", home); mkdir(cmd, 0700);
    snprintf(cmd, sizeof cmd, "%s/.local/share/lordos", home); mkdir(cmd, 0700);
    mkdir(dir, 0700);
    dictionary(words);
    one(loanwords, "loanwords");
    one(endings, "endings");
    one(chosen, "the words chosen");
    one(longest, "long phrases");
    snprintf(cmd, sizeof cmd, "%s/SKK-JISYO.L", dir);
    unlink(cmd);
    if (!access("/usr/share/skk/SKK-JISYO.L", R_OK)) { one(phrases, "the computer's dictionary"); one(sets, "how often a whole phrase comes out right"); }
    else printf("skipped: the phrases of ime-ja.txt and ime-ja-sets.txt need skkdic\n");
    static const char *const made[] = { "/.local/share/lordos/ime/learned", "/.local/share/lordos/ime", "/.local/share/lordos", "/.local/share", "/.local", "" };
    for (size_t i = 0; i < sizeof made / sizeof *made; i++) { snprintf(cmd, sizeof cmd, "%s%s", home, made[i]); remove(cmd); }
    printf("%s\n", fails ? "FAILED" : "all right");
    return fails > 0;
}
