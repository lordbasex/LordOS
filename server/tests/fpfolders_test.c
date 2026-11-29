/* fpfolders_test.c — folders a Flatpak app may change (src/fpfolders.c; docs/FLATPAK.md, "Folders an app may change").
 * With a temporary home:
 *   1. which folders may be allowed: a plain folder yes; a link, a folder through a link, a non-canonical spelling, a
 *      ':' or a newline in the name, a file, a missing folder, a folder outside the home and the mounts, the home
 *      itself, a mounts root, a hidden folder or one inside it, ~/.var/app and its app folders, a protected one and an
 *      ancestor of a protected file, one apps_grant_ok refuses: no, each with its reason;
 *   2. the person's answers: allow, the same again, "Only this file", revoke, forget; the state of each; the limit;
 *   3. the file read back: every field checked again (bad ids, relative and non-canonical paths, links, numbers,
 *      too many entries are left out); a file that is a link, another user's or group-writable is not read and nothing
 *      is written over it;
 *   4. at launch (live): a folder that vanished or became a link is skipped; Settings' list marks it unavailable;
 *   5. the written file: no .tmp left, mode 0600. */
#include "../src/fpfolders.h"
#include "../src/fpak.h"
#include "../src/fsops.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

static char home[PATH_MAX], cfgdir[PATH_MAX + 32];

/* the launcher's policy, as apps.c's in the parts that matter here: keys, credential stores, ~/.var/app (and every
 * ancestor of those), the home */
int apps_grant_ok(const char *path) {
    static const char *const deny[] = { "/.ssh", "/.aws", "/.var/app", "/Vault", NULL };
    char full[PATH_MAX + 64];
    if (!strcmp(path, home)) return 0;
    for (int i = 0; deny[i]; i++) {
        snprintf(full, sizeof full, "%s%s", home, deny[i]);
        size_t n = strlen(full), m = strlen(path);
        if ((!strncmp(path, full, n) && (path[n] == '/' || !path[n])) || (!strncmp(full, path, m) && full[m] == '/')) return 0;
    }
    return 1;
}

static void mk(const char *rel) {
    char p[PATH_MAX + 64];
    snprintf(p, sizeof p, "%s/%s", home, rel);
    for (char *s = strchr(p + strlen(home) + 1, '/'); s; s = strchr(s + 1, '/')) { *s = 0; mkdir(p, 0700); *s = '/'; }
    mkdir(p, 0700);
}
static const char *at(const char *rel) {
    static char p[4][PATH_MAX + 64];
    static int k;
    k = (k + 1) % 4;
    snprintf(p[k], sizeof p[k], "%s%s%s", home, rel[0] ? "/" : "", rel);
    return p[k];
}
static void put_file(const char *path, const char *text, mode_t mode) {
    unlink(path);
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, mode);
    if (fd >= 0) { if (write(fd, text, strlen(text)) < 0) {} fchmod(fd, mode); close(fd); }
}
static char *slurp(const char *path) {
    static char buf[65536];
    int fd = open(path, O_RDONLY);
    ssize_t n = fd >= 0 ? read(fd, buf, sizeof buf - 1) : -1;
    if (fd >= 0) close(fd);
    buf[n > 0 ? n : 0] = 0;
    return buf;
}

int main(void) {
    char tmpl[] = "/tmp/fpfolders-test-XXXXXX";
    if (!mkdtemp(tmpl) || !realpath(tmpl, home)) { perror("mkdtemp"); return 1; }
    fsops_init(home, "nobody-fpf-test");
    snprintf(cfgdir, sizeof cfgdir, "%s/.config/lordos", home);
    mk(".config/lordos");
    CHECK(fpf_init(cfgdir) == 0, "fpf_init");
    const char *id = "org.libreoffice.LibreOffice", *id2 = "org.gnome.TextEditor";

    /* ---- 1. which folders ---- */
    mk("a-validar/qa-flatpak");
    mk("Projects/web");
    mk(".hidden/inner");
    mk(".var/app/org.libreoffice.LibreOffice");
    mk("Vault/inner");
    mk("Work/sub");
    mk("odd:name");
    mk("odd\nline");
    put_file(at("plain.txt"), "x", 0600);
    if (symlink(at("Projects"), at("link-to-projects"))) {}
    char p[PATH_MAX + 64];
    CHECK(fpf_folder_ok(at("a-validar/qa-flatpak")) == FPF_OK, "a plain folder may be allowed");
    CHECK(fpf_folder_ok(at("Projects")) == FPF_OK, "a plain top folder may be allowed");
    CHECK(fpf_folder_ok(at("link-to-projects")) == FPF_E_PATH, "a link is refused");
    CHECK(fpf_folder_ok(at("link-to-projects/web")) == FPF_E_PATH, "a folder through a link is refused");
    snprintf(p, sizeof p, "%s//Projects", home);
    CHECK(fpf_folder_ok(p) == FPF_E_PATH, "a '//' spelling is refused");
    snprintf(p, sizeof p, "%s/Projects/./web", home);
    CHECK(fpf_folder_ok(p) == FPF_E_PATH, "a '/./' spelling is refused");
    snprintf(p, sizeof p, "%s/Projects/web/..", home);
    CHECK(fpf_folder_ok(p) == FPF_E_PATH, "a '..' spelling is refused");
    snprintf(p, sizeof p, "%s/Projects/", home);
    CHECK(fpf_folder_ok(p) == FPF_E_PATH, "a '/' at the end is refused");
    CHECK(fpf_folder_ok("Projects") == FPF_E_PATH && fpf_folder_ok("") == FPF_E_PATH && fpf_folder_ok(NULL) == FPF_E_PATH,
          "a relative, empty or missing path is refused");
    CHECK(fpf_folder_ok(at("odd:name")) == FPF_E_PATH, "a ':' (Flatpak's own syntax) is refused");
    CHECK(fpf_folder_ok(at("odd\nline")) == FPF_E_PATH, "a newline is refused");
    CHECK(fpf_folder_ok(at("plain.txt")) == FPF_E_NOTDIR, "a file is refused");
    CHECK(fpf_folder_ok(at("not-there")) == FPF_E_NOTDIR, "a missing folder is refused");
    CHECK(fpf_folder_ok("/tmp") == FPF_E_OUTSIDE && fpf_folder_ok("/usr/share") == FPF_E_OUTSIDE, "outside the home and mounts: refused");
    CHECK(fpf_folder_ok(home) == FPF_E_ROOT, "the home itself is refused");
    CHECK(fpf_folder_ok(at(".hidden")) == FPF_E_HIDDEN && fpf_folder_ok(at(".hidden/inner")) == FPF_E_HIDDEN, "hidden folders are refused");
    CHECK(fpf_folder_ok(at(".var/app")) == FPF_E_HIDDEN && fpf_folder_ok(at(".var/app/org.libreoffice.LibreOffice")) == FPF_E_HIDDEN,
          "~/.var/app and an app's folder are refused");
    CHECK(fpf_folder_ok(at("Vault")) == FPF_E_PROTECTED && fpf_folder_ok(at("Vault/inner")) == FPF_E_PROTECTED,
          "a folder the launcher's grant rules refuse, and inside it");
    put_file(at("Work/sub/state.json"), "{}", 0600);
    fsops_protect_file(FSOPS_PF_TERMINAL, at("Work/sub/state.json"));
    CHECK(fpf_folder_ok(at("Work/sub")) == FPF_E_PROTECTED, "a folder holding a protected file is refused");
    CHECK(fpf_folder_ok(at("Work")) == FPF_E_PROTECTED, "an ancestor of a protected file is refused");
    fsops_protect_file(FSOPS_PF_TERMINAL, NULL);
    CHECK(fpf_folder_ok(at("Work")) == FPF_OK, "the same folder once nothing protected is in it");
    CHECK(!strcmp(fpf_reason(FPF_E_HIDDEN), "hidden") && !strcmp(fpf_reason(FPF_OK), ""), "reasons");

    /* ---- 2. answers ---- */
    char out[FPF_ALLOW_MAX][PATH_MAX];
    char qa[PATH_MAX + 64], proj[PATH_MAX + 64];
    snprintf(qa, sizeof qa, "%s", at("a-validar/qa-flatpak"));
    snprintf(proj, sizeof proj, "%s", at("Projects"));
    CHECK(fpf_state(id, qa) == FPF_S_ASK, "nothing listed: asked");
    CHECK(fpf_list(id, out, FPF_ALLOW_MAX, 1) == 0, "nothing listed: no folder");
    CHECK(fpf_allow(id, qa) == 0, "allow");
    CHECK(fpf_state(id, qa) == FPF_S_ALLOWED, "allowed");
    CHECK(fpf_allow(id, qa) == 0, "allowing again is fine");
    CHECK(fpf_list(id, out, FPF_ALLOW_MAX, 1) == 1 && !strcmp(out[0], qa), "listed once");
    CHECK(fpf_state(id2, qa) == FPF_S_ASK, "another app still asks");
    CHECK(fpf_allow("not an id", proj) == -1 && fpf_allow("org..bad", proj) == -1, "a bad id is refused");
    CHECK(fpf_allow(id, at("link-to-projects")) == FPF_E_PATH, "a link is refused when allowed");
    CHECK(fpf_allow(id, home) == FPF_E_ROOT, "the home is refused when allowed");
    CHECK(fpf_only(id2, proj, 1) == 0 && fpf_state(id2, proj) == FPF_S_ONLY, "only this file: remembered");
    CHECK(fpf_allow(id2, proj) == 0 && fpf_state(id2, proj) == FPF_S_ALLOWED, "allowing replaces only-this-file");
    CHECK(fpf_only(id2, proj, 1) == 0 && fpf_state(id2, proj) == FPF_S_ONLY && fpf_list(id2, out, FPF_ALLOW_MAX, 1) == 0,
          "only-this-file replaces allowing");
    CHECK(fpf_only(id2, proj, 0) == 0 && fpf_state(id2, proj) == FPF_S_ASK, "forgotten: asked again");
    CHECK(fpf_revoke(id2, proj) == 0, "revoking what isn't listed is fine");
    CHECK(fpf_revoke(id, qa) == 0 && fpf_state(id, qa) == FPF_S_ASK && fpf_list(id, out, FPF_ALLOW_MAX, 1) == 0, "revoked");
    char name[64];
    int okn = 1;
    for (int i = 0; i < FPF_ALLOW_MAX; i++) {
        snprintf(name, sizeof name, "many/f%02d", i);
        mk(name);
        okn &= fpf_allow(id, at(name)) == 0;
    }
    CHECK(okn && fpf_list(id, out, FPF_ALLOW_MAX, 1) == FPF_ALLOW_MAX, "up to FPF_ALLOW_MAX folders");
    mk("many/extra");
    CHECK(fpf_allow(id, at("many/extra")) == -1, "one more is refused");
    for (int i = 0; i < FPF_ALLOW_MAX; i++) { snprintf(name, sizeof name, "many/f%02d", i); fpf_revoke(id, at(name)); }
    CHECK(fpf_list(id, out, FPF_ALLOW_MAX, 1) == 0, "all revoked");

    /* ---- 5. the written file ---- */
    CHECK(fpf_allow(id, qa) == 0, "allow again");
    char file[PATH_MAX + 64], tmpf[PATH_MAX + 96];
    snprintf(file, sizeof file, "%s/%s", cfgdir, FPF_FILE);
    snprintf(tmpf, sizeof tmpf, "%s.tmp", file);
    struct stat st;
    CHECK(!stat(file, &st) && (st.st_mode & 0777) == 0600, "written 0600");
    CHECK(access(tmpf, F_OK) != 0, "no .tmp left");
    CHECK(strstr(slurp(file), "\"version\":1") != NULL, "the version is written");

    /* ---- 3. read back ---- */
    static char text[65536];
    snprintf(text, sizeof text,
             "{\"version\":1,\"apps\":{"
             "\"%s\":{\"allow\":[\"%s\",\"Projects\",\"%s//Projects\",\"%s/Projects/\",42,null,\"%s\",\"%s\"],\"only\":[\"%s\",{}]},"
             "\"bad id\":{\"allow\":[\"%s\"]},"
             "\"org.example.Number\":17,"
             "\"%s\":{\"allow\":\"%s\"}}}",
             id, qa, home, home, qa, proj, proj, proj, id2, proj);
    put_file(file, text, 0600);
    int n = fpf_list(id, out, FPF_ALLOW_MAX, 0);
    CHECK(n == 2 && !strcmp(out[0], qa) && !strcmp(out[1], proj), "only well-formed paths are read, once each (%d)", n);
    CHECK(fpf_state(id, proj) == FPF_S_ALLOWED, "allowed wins over a stale only-this-file");
    CHECK(fpf_list(id2, out, FPF_ALLOW_MAX, 0) == 0, "an \"allow\" that isn't a list gives nothing");
    char json[16384];
    CHECK(fpf_json(json, sizeof json) > 0 && !strstr(json, "bad id") && !strstr(json, "org.example.Number") && !strstr(json, "\"Projects\""),
          "Settings' list leaves out what was refused: %s", json);
    /* too many entries in the file: only the first FPF_ALLOW_MAX */
    {
        size_t o = (size_t)snprintf(text, sizeof text, "{\"apps\":{\"%s\":{\"allow\":[", id);
        for (int i = 0; i < FPF_ALLOW_MAX + 4; i++) {
            snprintf(name, sizeof name, "many/f%02d", i < FPF_ALLOW_MAX ? i : 0);
            o += (size_t)snprintf(text + o, sizeof text - o, "%s\"%s\"", i ? "," : "", at(i < FPF_ALLOW_MAX ? name : "many/extra"));
        }
        snprintf(text + o, sizeof text - o, "]}}}");
        put_file(file, text, 0600);
        static char big[FPF_ALLOW_MAX + 8][PATH_MAX];
        CHECK(fpf_list(id, big, FPF_ALLOW_MAX + 8, 0) == FPF_ALLOW_MAX, "at most FPF_ALLOW_MAX read");
    }
    put_file(file, "not json", 0600);
    CHECK(fpf_list(id, out, FPF_ALLOW_MAX, 0) == 0 && fpf_allow(id, qa) == -1 && !strcmp(slurp(file), "not json"),
          "a file that isn't JSON: nothing read, nothing written over it");
    put_file(file, "{\"apps\":{}}", 0644);
    chmod(file, 0664);
    CHECK(fpf_allow(id, qa) == -1, "a group-writable file is not trusted");
    unlink(file);
    put_file(at("elsewhere.json"), text, 0600);
    if (symlink(at("elsewhere.json"), file)) {}
    CHECK(fpf_list(id, out, FPF_ALLOW_MAX, 0) == 0 && fpf_allow(id, qa) == -1, "a link in the file's place is not followed");
    CHECK(!lstat(file, &st) && S_ISLNK(st.st_mode), "and is left as it was");
    unlink(file);
    /* the folder of the list a link: nothing read or written */
    {
        char real_cfg[PATH_MAX + 64];
        snprintf(real_cfg, sizeof real_cfg, "%s/.config/lordos-real", home);
        rename(cfgdir, real_cfg);
        if (symlink(real_cfg, cfgdir)) {}
        CHECK(fpf_allow(id, qa) == -1, "a list folder that is a link is refused");
        unlink(cfgdir);
        rename(real_cfg, cfgdir);
    }

    /* ---- 4. live at launch ---- */
    CHECK(fpf_allow(id, qa) == 0 && fpf_allow(id, proj) == 0, "two folders");
    mk("gone-soon");
    CHECK(fpf_allow(id, at("gone-soon")) == 0, "a third");
    rmdir(at("gone-soon"));
    rename(proj, at("Projects-moved"));
    if (symlink(at("Projects-moved"), proj)) {}
    n = fpf_list(id, out, FPF_ALLOW_MAX, 1);
    CHECK(n == 1 && !strcmp(out[0], qa), "a folder that vanished or became a link is skipped at launch (%d)", n);
    CHECK(fpf_list(id, out, FPF_ALLOW_MAX, 0) == 3, "still listed (the person removes it)");
    CHECK(fpf_json(json, sizeof json) > 0 && strstr(json, "\"ok\":false") && strstr(json, "\"ok\":true"), "Settings marks it unavailable: %s", json);
    CHECK(fpf_revoke(id, proj) == 0 && fpf_revoke(id, at("gone-soon")) == 0 && fpf_list(id, out, FPF_ALLOW_MAX, 0) == 1,
          "an unavailable folder can be removed");

    printf("fpfolders-test: %d checks, %d failed\n", checks, fails);
    char cmd[PATH_MAX + 32];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", home);
    if (system(cmd)) {}
    return fails ? 1 : 0;
}
