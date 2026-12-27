/* loginonce_test.c — build/loginonce-test: what starts with the session starts once (src/loginonce.c), over a throwaway
 * $XDG_RUNTIME_DIR: a theme switch asks again and gets nothing, a lord-server that died and was started again neither, a
 * session that ended starts them again; what was left to start goes on; a bad file, a link or another's file is ignored. */
#include "../src/loginonce.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int bad, n;
#define CHECK(name, ok) do { n++; if (!(ok)) { bad++; printf("FAIL %s\n", name); } else printf("ok   %s\n", name); } while (0)

static char dir[] = "/tmp/loginonce.XXXXXX", file[96], sub[64];
static char id[LOGIN_ID_MAX];
static int next_is(const char *kind, const char *want) {
    int r = login_next(kind, id);
    return want ? r && !strcmp(id, want) : !r;
}
static void put(const char *text) {
    FILE *f = fopen(file, "w");
    if (f) { fputs(text, f); fclose(f); }
}

int main(void) {
    if (!mkdtemp(dir)) return 1;
    setenv("XDG_RUNTIME_DIR", dir, 1);
    snprintf(sub, sizeof sub, "%.40s/lordos", dir);
    snprintf(file, sizeof file, "%.60s/login-started", sub);
    const char *const apps[] = { "app:notes", "desktop:org.example.App", "app:notes", "", "a\nmachines\tevil", "app:files" };

    CHECK("before a list there is nothing to start", next_is("apps", NULL));
    CHECK("the login's list is taken", login_begin("apps", apps, 6) == 1);
    CHECK("the first", next_is("apps", "app:notes"));
    const char *const other[] = { "app:mail" };
    CHECK("a theme switch: the session has its list", login_begin("apps", other, 1) == 0);
    CHECK("it goes on where the switch cut it, the double and the empty one left out", next_is("apps", "desktop:org.example.App"));
    struct stat st;
    CHECK("the file is the person's alone", !stat(file, &st) && (st.st_mode & 0777) == 0600);

    login_forget();                                     /* lord-server died: a new process */
    CHECK("after a crash: the session has its list", login_begin("apps", other, 1) == 0);
    CHECK("after a crash: only what had not started", next_is("apps", "app:files"));
    CHECK("then nothing (the id with a line break never entered)", next_is("apps", NULL));
    CHECK("another kind has its own list", login_begin("machines", other, 1) == 1 && next_is("machines", "app:mail"));
    CHECK("a kind with no ids", login_begin("kvm", NULL, 0) == 1 && login_begin("kvm", NULL, 0) == 0);
    CHECK("an unknown kind is refused", login_begin("evil", other, 1) == 0 && next_is("evil", NULL) && login_begin(NULL, NULL, 0) == 0);
    login_forget();
    CHECK("the firewall's notice, once", login_begin("firewall", NULL, 0) == 1 && login_begin("firewall", NULL, 0) == 0);
    CHECK("an empty list started is remembered too", login_begin("kvm", NULL, 0) == 0 && login_begin("machines", other, 1) == 0);

    login_end();                                        /* a log out */
    CHECK("the session ended: no file", access(file, F_OK) != 0);
    login_forget();
    CHECK("the next session starts them", login_begin("apps", other, 1) == 1 && next_is("apps", "app:mail"));
    login_end();

    login_forget();
    put("something else\napps\n");
    CHECK("a file that isn't ours to read: ignored", login_begin("apps", other, 1) == 1);
    login_end();
    login_forget();
    char target[96];
    snprintf(target, sizeof target, "%s/target", dir);
    FILE *f = fopen(target, "w");
    if (f) { fputs("lordos-login 1\napps\n", f); fclose(f); }
    CHECK("(a link in its place)", !symlink(target, file));
    CHECK("a link is not followed", login_begin("apps", other, 1) == 1);
    CHECK("nor written through", !stat(target, &st) && st.st_size == 20 && !lstat(file, &st) && S_ISREG(st.st_mode));
    login_end();
    login_forget();

    char big[LOGIN_ITEMS_MAX + 8][16];
    const char *many[LOGIN_ITEMS_MAX + 8];
    for (int i = 0; i < LOGIN_ITEMS_MAX + 8; i++) { snprintf(big[i], sizeof big[i], "app:a%d", i); many[i] = big[i]; }
    int k = 0;
    CHECK("a long list", login_begin("apps", many, LOGIN_ITEMS_MAX + 8) == 1);
    login_forget();
    while (login_next("apps", id)) k++;
    CHECK("at most LOGIN_ITEMS_MAX", k == LOGIN_ITEMS_MAX);
    login_end();

    unlink(target);
    rmdir(sub);
    login_forget();
    setenv("XDG_RUNTIME_DIR", "/nonexistent", 1);
    CHECK("no runtime folder: this process still starts them once", login_begin("apps", other, 1) == 1 && login_begin("apps", other, 1) == 0 && next_is("apps", "app:mail"));
    rmdir(dir);
    printf("loginonce-test: %d checks, %d failed\n", n, bad);
    return bad ? 1 : 0;
}
