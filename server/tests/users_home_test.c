/* users_home_test.c — the files Settings → Users puts in a new account's home folder (users_admin.c prepare_home): whose
 * they are, and who can read them. settings.json is the person's alone from the start (GitHub #638: it was 0644 until
 * lord-server first saved it). A scratch folder stands for the home; the account is whoever runs the test. */
#include "../src/users/users_admin.c"

#include <dirent.h>

/* what users_admin.c needs to link: nothing here calls them */
void admin_say(const char *kind, const char *fmt, ...) { (void)kind; (void)fmt; }
int admin_run(const char *const a[]) { (void)a; return 127; }
int admin_run_quiet(const char *const a[]) { (void)a; return 127; }
int admin_run_input(const char *const a[], const char *in) { (void)a; (void)in; return 127; }
int admin_run_capture(const char *const a[], char *out, size_t cap) { (void)a; if (cap) *out = 0; return 127; }
int droid_user_gone(uid_t uid) { (void)uid; return 0; }
int fileshare_user_gone(uid_t uid, const char *name) { (void)uid; (void)name; return 0; }

static int n, fails;
#define OK(c, ...) do { n++; if (!(c)) { fails++; printf("FAIL " __VA_ARGS__); printf("\n"); } } while (0)

static unsigned mode_of(const char *home, const char *name) {
    char p[PATH_MAX];
    struct stat st;
    snprintf(p, sizeof p, "%s/%s", home, name);
    if (lstat(p, &st) || st.st_uid != getuid()) return 07777;
    return st.st_mode & 07777;
}
static void wipe(const char *dir) {
    DIR *d = opendir(dir);
    for (struct dirent *e; d && (e = readdir(d));) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char p[PATH_MAX];
        if (snprintf(p, sizeof p, "%s/%s", dir, e->d_name) >= (int)sizeof p) continue;
        if (e->d_type == DT_DIR) wipe(p); else unlink(p);
    }
    if (d) closedir(d);
    rmdir(dir);
}

int main(void) {
    static const mode_t masks[] = { 0022, 0, 0077 };        /* whatever the helper was started with */
    for (size_t i = 0; i < sizeof masks / sizeof *masks; i++) {
        char home[] = "/tmp/lordos-users-home-XXXXXX", p[PATH_MAX], text[96] = "";
        if (!mkdtemp(home)) { perror("mkdtemp"); return 1; }
        struct passwd pw = { .pw_name = "ana", .pw_dir = home, .pw_uid = getuid(), .pw_gid = getgid() };
        umask(masks[i]);
        prepare_home(&pw);
        umask(0022);
        OK(mode_of(home, ".config/lordos/settings.json") == 0600, "umask %03o: settings.json is %o, not 600", masks[i], mode_of(home, ".config/lordos/settings.json"));
        OK(mode_of(home, ".config/locale.conf") == 0644, "umask %03o: locale.conf is %o", masks[i], mode_of(home, ".config/locale.conf"));
        snprintf(p, sizeof p, "%s/.config/lordos/settings.json", home);
        FILE *f = fopen(p, "r");
        if (f) { text[fread(text, 1, sizeof text - 1, f)] = 0; fclose(f); }
        OK(!strncmp(text, "{\n  \"language\": \"", 17) && !strcmp(text + strlen(text) - 4, "\"\n}\n"), "what it says: %s", text);
        snprintf(p, sizeof p, "%s/.config/lordos/settings.json.lordos", home);
        OK(access(p, F_OK), "the temporary copy stayed");
        wipe(home);
    }
    printf("users-home-test: %d checks, %d failures\n", n, fails);
    return fails ? 1 : 0;
}
