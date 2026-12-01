/* mailx_test.c — the pure core of Mail stage 7's cloud link and local search (src/mail/mailx.c): folder and name rules,
 * the copy into a folder (no symlink followed, nothing overwritten, read-only regular files only, the size cap), the
 * query rules, excerpts on whole UTF-8 characters, and the walk of a home folder (no dot-directory, no symlink out, no
 * "Machines", the caller's veto, the bounds). */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "../src/mail/mailx.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int fails, checks;
#define CHECK(c, what) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s\n", what); } } while (0)

static char base[PATH_MAX];

static void put(const char *rel, const char *text) {
    char p[PATH_MAX * 2];
    snprintf(p, sizeof p, "%s/%s", base, rel);
    int f = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (f < 0) { perror(p); exit(2); }
    if (text && write(f, text, strlen(text)) < 0) exit(2);
    close(f);
}
static void dir(const char *rel) { char p[PATH_MAX * 2]; snprintf(p, sizeof p, "%s/%s", base, rel); mkdir(p, 0700); }
static int exists(const char *rel) { char p[PATH_MAX * 2]; struct stat st; snprintf(p, sizeof p, "%s/%s", base, rel); return !lstat(p, &st); }
static int open_rel(const char *rel, int flags) { char p[PATH_MAX * 2]; snprintf(p, sizeof p, "%s/%s", base, rel); return open(p, flags | O_CLOEXEC); }
static char *slurp(const char *rel) {
    static char buf[4096];
    int f = open_rel(rel, O_RDONLY);
    ssize_t n = f >= 0 ? read(f, buf, sizeof buf - 1) : -1;
    if (f >= 0) close(f);
    buf[n > 0 ? n : 0] = 0;
    return buf;
}

static int veto_secret(const char *real) { return strstr(real, "/Protected") != NULL; }

static int has_hit(const LfHit *h, int n, const char *rel) { for (int i = 0; i < n; i++) if (!strcmp(h[i].rel, rel)) return 1; return 0; }

int main(void) {
    snprintf(base, sizeof base, "/tmp/mailx-test-%d", (int)getpid());
    mkdir(base, 0700);

    /* folders */
    CHECK(mx_folder_ok(""), "the account's top");
    CHECK(mx_folder_ok("Mail attachments"), "a folder");
    CHECK(mx_folder_ok("Trabajo/Adjuntos 2026"), "two folders");
    CHECK(mx_folder_ok("Año/Ñandú"), "UTF-8");
    CHECK(!mx_folder_ok(".."), "..");
    CHECK(!mx_folder_ok("a/../b"), "a .. part");
    CHECK(!mx_folder_ok("/abs"), "an absolute path");
    CHECK(!mx_folder_ok("a//b"), "an empty part");
    CHECK(!mx_folder_ok("a/"), "a trailing slash");
    CHECK(!mx_folder_ok(".hidden"), "a dot folder");
    CHECK(!mx_folder_ok(" lead"), "a leading space");
    CHECK(!mx_folder_ok("trail "), "a trailing space");
    CHECK(!mx_folder_ok("a\\b"), "a backslash");
    CHECK(!mx_folder_ok("a\nb"), "a control byte");
    CHECK(!mx_folder_ok("bad\xff"), "invalid UTF-8");
    CHECK(!mx_folder_ok("a/b/c/d/e/f/g"), "too deep");
    CHECK(mx_folder_ok("a/b/c/d/e/f"), "six deep");
    CHECK(!mx_folder_ok(NULL), "NULL");

    /* a path the session's Mail may share */
    {   /* mx_open_beneath: what is opened is what is checked; no link on any part of the way */
        char d[] = "/tmp/mxob-XXXXXX";
        CHECK(mkdtemp(d) != NULL, "a folder for mx_open_beneath");
        char p1[256];
        snprintf(p1, sizeof p1, "%s/a", d); mkdir(p1, 0700);
        snprintf(p1, sizeof p1, "%s/a/b", d); mkdir(p1, 0700);
        snprintf(p1, sizeof p1, "%s/out", d); mkdir(p1, 0700);
        snprintf(p1, sizeof p1, "%s/a/b/f.txt", d); { int f = open(p1, O_WRONLY | O_CREAT, 0600); if (f >= 0) { if (write(f, "hi", 2) != 2) {} close(f); } }
        snprintf(p1, sizeof p1, "%s/out/secret", d); { int f = open(p1, O_WRONLY | O_CREAT, 0600); if (f >= 0) close(f); }
        char l[256], t[256];
        snprintf(l, sizeof l, "%s/a/mid", d); snprintf(t, sizeof t, "%s/out", d); CHECK(!symlink(t, l), "a symlinked middle part");
        snprintf(l, sizeof l, "%s/a/b/link.txt", d); snprintf(t, sizeof t, "%s/out/secret", d); CHECK(!symlink(t, l), "a symlinked file");
        snprintf(l, sizeof l, "%s/a/b/hard.txt", d); snprintf(t, sizeof t, "%s/out/secret", d); CHECK(!link(t, l), "a hard link");
        snprintf(l, sizeof l, "%s/a/b/fifo", d); CHECK(!mkfifo(l, 0600), "a fifo");
        int dir = open(d, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        int f = mx_open_beneath(dir, "a/b/f.txt");
        char got[512] = "", want[512];
        snprintf(want, sizeof want, "%s/a/b/f.txt", d);
        CHECK(f >= 0 && !mx_fd_path(f, got, sizeof got) && !strcmp(got, want), "a plain file opens, and its path is the one asked for");
        CHECK(f >= 0 && (fcntl(f, F_GETFL) & O_ACCMODE) == O_RDONLY, "read-only");
        if (f >= 0) close(f);
        CHECK(mx_open_beneath(dir, "a/mid/secret") < 0, "a symlinked middle part is refused");
        CHECK(mx_open_beneath(dir, "a/b/link.txt") < 0, "a symlink as the file is refused");
        CHECK(mx_open_beneath(dir, "a/b/hard.txt") < 0 && mx_open_beneath(dir, "out/secret") < 0, "a file with a second name is refused");
        CHECK(mx_open_beneath(dir, "a/b/fifo") < 0 && mx_open_beneath(dir, "a/b") < 0, "a fifo or a folder is refused");
        CHECK(mx_open_beneath(dir, "../x") < 0 && mx_open_beneath(dir, "a/../a/b/f.txt") < 0 && mx_open_beneath(dir, "/etc/passwd") < 0
              && mx_open_beneath(dir, "a//b/f.txt") < 0 && mx_open_beneath(dir, "a/b/") < 0 && mx_open_beneath(dir, "") < 0 && mx_open_beneath(-1, "a") < 0,
              "\"..\", an absolute path, an empty part: refused");
        if (dir >= 0) close(dir);
        char cmd[300];
        snprintf(cmd, sizeof cmd, "rm -rf '%s'", d);
        if (system(cmd)) {}
    }
    CHECK(mx_path_plain("/home/u/Docs/report.pdf"), "a plain path");
    CHECK(!mx_path_plain("/home/u/.config/lordos/settings.json"), "a dot-folder on the way");
    CHECK(!mx_path_plain("/home/u/.local/share/lordos/mail/accounts.json"), "Mail's own data");
    CHECK(!mx_path_plain("/home/u/Docs/.hidden"), "a dot-file");
    CHECK(!mx_path_plain("/home/u/.ssh/id_ed25519"), "~/.ssh");
    CHECK(!mx_path_plain("relative/x") && !mx_path_plain(NULL) && !mx_path_plain("/a//b"), "not a resolved path");

    /* names */
    char nm[MX_NAME_MAX + 1];
    mx_name_clean("report.pdf", nm, sizeof nm);
    CHECK(!strcmp(nm, "report.pdf"), "a plain name");
    mx_name_clean("../../etc/passwd", nm, sizeof nm);
    CHECK(!strcmp(nm, "passwd"), "only the last part");
    mx_name_clean("C:\\Users\\x\\a.doc", nm, sizeof nm);
    CHECK(!strcmp(nm, "a.doc"), "a Windows path");
    mx_name_clean("...hidden", nm, sizeof nm);
    CHECK(!strcmp(nm, "hidden"), "leading dots dropped");
    mx_name_clean("a\nb\x01" "c.txt", nm, sizeof nm);
    CHECK(!strcmp(nm, "a_b_c.txt"), "control bytes made _");
    mx_name_clean("bad\xff.txt", nm, sizeof nm);
    CHECK(!strcmp(nm, "bad_.txt"), "invalid UTF-8 made _");
    mx_name_clean("", nm, sizeof nm);
    CHECK(!strcmp(nm, "attachment"), "nothing left");
    mx_name_clean(". . .", nm, sizeof nm);
    CHECK(!strcmp(nm, "attachment"), "only dots and spaces");
    char lng[600];
    memset(lng, 0, sizeof lng);
    for (int i = 0; i < 299; i++) memcpy(lng + i * 2, "\xc3\xb1", 2);       /* ñ × 299 */
    mx_name_clean(lng, nm, sizeof nm);
    CHECK(strlen(nm) <= MX_NAME_MAX && strlen(nm) % 2 == 0, "cut on a character boundary");

    /* the copy */
    dir("cloud");
    put("src.bin", "hello cloud");
    int root = open_rel("cloud", O_DIRECTORY | O_RDONLY);
    int src = open_rel("src.bin", O_RDONLY);
    char rel[1024], code[32];
    CHECK(!mx_copy_into(root, "Mail/2026", "src.bin", src, MX_FILE_MAX, rel, sizeof rel, code, sizeof code) && !strcmp(rel, "Mail/2026/src.bin"),
          "copied, folders made");
    CHECK(!strcmp(slurp("cloud/Mail/2026/src.bin"), "hello cloud"), "the bytes");
    CHECK(!mx_copy_into(root, "Mail/2026", "src.bin", src, MX_FILE_MAX, rel, sizeof rel, code, sizeof code) && !strcmp(rel, "Mail/2026/src (2).bin"),
          "never overwritten: (2)");
    CHECK(!mx_copy_into(root, "", "src.bin", src, MX_FILE_MAX, rel, sizeof rel, code, sizeof code) && !strcmp(rel, "src.bin"), "the account's top");
    CHECK(mx_copy_into(root, "Mail", "big.bin", src, 4, rel, sizeof rel, code, sizeof code) && !strcmp(code, "tooLarge") && !exists("cloud/Mail/big.bin"),
          "the size cap");
    char outside[PATH_MAX * 2];
    snprintf(outside, sizeof outside, "%s/outside", base);
    mkdir(outside, 0700);
    char lk[PATH_MAX * 2];
    snprintf(lk, sizeof lk, "%s/cloud/escape", base);
    CHECK(!symlink(outside, lk), "made a symlink");
    CHECK(mx_copy_into(root, "escape", "x.bin", src, MX_FILE_MAX, rel, sizeof rel, code, sizeof code) && !strcmp(code, "notFolder") && !exists("outside/x.bin"),
          "a symlinked folder is not followed");
    snprintf(lk, sizeof lk, "%s/cloud/Mail/link.bin", base);
    CHECK(!symlink("/tmp/should-not-exist-mailx", lk), "made a file symlink");
    CHECK(!mx_copy_into(root, "Mail", "link.bin", src, MX_FILE_MAX, rel, sizeof rel, code, sizeof code) && !strcmp(rel, "Mail/link (2).bin"),
          "a symlink where the file goes is not written through");
    CHECK(access("/tmp/should-not-exist-mailx", F_OK) != 0, "nothing written at the symlink's target");
    put("cloud/plain", "x");
    CHECK(mx_copy_into(root, "plain", "y.bin", src, MX_FILE_MAX, rel, sizeof rel, code, sizeof code) && !strcmp(code, "notFolder"), "a file where a folder goes");
    CHECK(mx_copy_into(root, "../outside", "y.bin", src, MX_FILE_MAX, rel, sizeof rel, code, sizeof code) && !strcmp(code, "badFolder"), "no .. in the folder");
    int rw = open_rel("src.bin", O_RDWR);
    CHECK(mx_copy_into(root, "", "rw.bin", rw, MX_FILE_MAX, rel, sizeof rel, code, sizeof code) && !strcmp(code, "badFile"), "a writable source is refused");
    close(rw);
    int dfd = open_rel("cloud", O_RDONLY | O_DIRECTORY);
    CHECK(mx_copy_into(root, "", "d.bin", dfd, MX_FILE_MAX, rel, sizeof rel, code, sizeof code) && !strcmp(code, "badFile"), "a folder as the source is refused");
    close(dfd);
    int op = open_rel("src.bin", O_PATH);
    CHECK(mx_copy_into(root, "", "p.bin", op, MX_FILE_MAX, rel, sizeof rel, code, sizeof code) && !strcmp(code, "badFile"), "an O_PATH source is refused");
    close(op);
    close(src);
    close(root);

    /* queries and excerpts */
    char q[256];
    CHECK(lf_query_ok("  budget  ", q, sizeof q) && !strcmp(q, "budget"), "trimmed");
    CHECK(!lf_query_ok("a", q, sizeof q), "too short");
    CHECK(!lf_query_ok("a\tb", q, sizeof q), "a control byte");
    char longq[300];
    memset(longq, 'x', 201);
    longq[201] = 0;
    CHECK(!lf_query_ok(longq, q, sizeof q), "over 200 bytes");
    char ex[2000];
    const char *t = "line one\nthe Budget for Q3\r\nend";
    lf_excerpt(t, strlen(t), 13, ex, sizeof ex);
    CHECK(!strcmp(ex, "line one the Budget for Q3 end"), "line breaks made spaces");
    char big[3000];
    for (int i = 0; i < 1000; i++) memcpy(big + i * 2, "\xc3\xa9", 2);    /* é × 1000 */
    lf_excerpt(big, 2000, 1001, ex, sizeof ex);                               /* off in the middle of a character */
    int chars = 0, valid = 1;
    for (size_t i = 0; ex[i]; i += 2) { if ((unsigned char)ex[i] != 0xc3 || (unsigned char)ex[i + 1] != 0xa9) valid = 0; chars++; }
    CHECK(valid && chars == LF_EXCERPT_CHARS, "300 whole characters");

    /* the walk */
    dir("home");
    dir("home/Notes"); dir("home/Notes/plan"); dir("home/.secret"); dir("home/Machines"); dir("home/Protected"); dir("home/Docs");
    put("home/Notes/plan/nota.md", "# Plan\nThe quarterly Budget review is on Monday.\n");
    put("home/.secret/budget.txt", "budget");
    put("home/Machines/budget.md", "budget");
    put("home/Protected/budget.md", "budget");
    put("home/Docs/budget-2026.pdf", "%PDF");
    put("home/Docs/notes.txt", "nothing here");
    put("home/.budget.md", "budget");
    char tgt[PATH_MAX * 2];
    snprintf(tgt, sizeof tgt, "%s/outside/budget.md", base);
    { int f = open(tgt, O_WRONLY | O_CREAT, 0600); if (f >= 0) { if (write(f, "budget", 6) < 0) exit(2); close(f); } }
    snprintf(lk, sizeof lk, "%s/home/Docs/out", base);
    CHECK(!symlink(outside, lk), "a folder symlink out of home");
    snprintf(lk, sizeof lk, "%s/home/Docs/budget-link.md", base);
    CHECK(!symlink(tgt, lk), "a file symlink out of home");
    /* a large text file: its words are not read, its name still matches */
    char bp[PATH_MAX * 2];
    snprintf(bp, sizeof bp, "%s/home/Docs/large.txt", base);
    { int f = open(bp, O_WRONLY | O_CREAT, 0600); if (f >= 0) { if (ftruncate(f, LF_TEXT_MAX + 10) || pwrite(f, "budget", 6, 5) < 0) exit(2); close(f); } }
    char home[PATH_MAX * 2];
    snprintf(home, sizeof home, "%s/home", base);
    LfHit hits[LF_HITS_MAX];
    int visited = 0;
    int n = lf_search(home, "BUDGET", hits, LF_HITS_MAX, LF_FILES_MAX, veto_secret, &visited);
    CHECK(n == 2, "two hits");
    CHECK(has_hit(hits, n, "Notes/plan/nota.md"), "a note's words, case-insensitive");
    CHECK(has_hit(hits, n, "Docs/budget-2026.pdf"), "a file's name");
    int ix = -1;
    for (int i = 0; i < n; i++) if (!strcmp(hits[i].rel, "Notes/plan/nota.md")) ix = i;
    CHECK(ix >= 0 && strstr(hits[ix].excerpt, "quarterly Budget review") && !strchr(hits[ix].excerpt, '\n'), "the excerpt");
    CHECK(!has_hit(hits, n, ".secret/budget.txt") && !has_hit(hits, n, ".budget.md"), "no dot-files or dot-folders");
    CHECK(!has_hit(hits, n, "Machines/budget.md"), "no Machines");
    CHECK(!has_hit(hits, n, "Protected/budget.md"), "the caller's veto");
    CHECK(!has_hit(hits, n, "Docs/out/budget.md") && !has_hit(hits, n, "Docs/budget-link.md"), "no symlink out of home");
    CHECK(!has_hit(hits, n, "Docs/large.txt"), "a large text file's words are not read");
    n = lf_search(home, "large", hits, LF_HITS_MAX, LF_FILES_MAX, NULL, NULL);
    CHECK(n == 1 && !strcmp(hits[0].rel, "Docs/large.txt"), "its name still matches");
    n = lf_search(home, "budget", hits, 1, LF_FILES_MAX, veto_secret, NULL);
    CHECK(n == 1, "at most max hits");
    n = lf_search(home, "budget", hits, LF_HITS_MAX, 1, veto_secret, &visited);
    CHECK(visited == 1 && n <= 1, "at most max files");
    CHECK(lf_search(home, "x", hits, LF_HITS_MAX, LF_FILES_MAX, NULL, NULL) == 0, "a too-short query finds nothing");
    CHECK(lf_search("/nonexistent-mailx", "budget", hits, LF_HITS_MAX, LF_FILES_MAX, NULL, NULL) == -1, "no home");

    char cmd[PATH_MAX + 32];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", base);
    if (system(cmd)) { /* best effort */ }
    printf("mailx-test: %d/%d checks passed\n", checks - fails, checks);
    return fails ? 1 : 0;
}
