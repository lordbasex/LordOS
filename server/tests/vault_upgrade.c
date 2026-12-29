/* vault_upgrade.c — the vault of a version there is, opened by this one, and by that one again (docs/PASSWORDS-VAULTS.md 9 and 12).
 * Built twice by tests/vault_upgrade.sh, from the two trees; each with its own lord-vault, over a home of its own made here.
 *   make HOME kdbx|lvault   a vault with an item, its history, an attachment, a 2FA code and one in the Trash
 *   open HOME               locked, opened with its password, and everything read
 *   more HOME               (this version) a second one made, both open, and an item of the second
 *   both HOME               (this version) the two of them, after the other version was here
 *   edit HOME TITLE         an item more in the vault of always
 *   another HOME            Open Another…: Work.kdbx opened in the place of the one of always
 *   waits HOME FILE PW      Open Another…: FILE of another program's, never saved here, and a change with its folder away
 *   found HOME FILE PW      (this version) FILE added to the list: what waited is in it
 * It prints what was read; the script compares that, and the files. */
#include "vault/vclient.h"
#include "vault/vplace.h"
#include "vault/vwire.h"
#include "fsops.h"

#include <fcntl.h>
#include <signal.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static char last[1 << 20], home[PATH_MAX];
static const char *ask(int fd, const char *json, int kf) {
    static const VwAlloc al = { malloc, realloc, free };
    static uint32_t id;
    VMsg m;
    snprintf(last, sizeof last, "{\"error\":\"send\"}");
    int r = fd < 0 || vw_send(fd, VW_REQ, ++id, json, strlen(json), &kf, kf >= 0 ? 1 : 0);
    if (kf >= 0) close(kf);
    while (!r) {
        if (vw_recv(fd, &m, &al)) { snprintf(last, sizeof last, "{\"error\":\"gone\"}"); break; }
        int mine = m.kind == VW_REP && m.id == id;
        if (mine) snprintf(last, sizeof last, "%.*s", (int)m.len, m.json ? m.json : "");
        vw_msg_free(&m, &al);
        if (mine) break;
    }
    return last;
}
static int must(int fd, const char *json, int kf) { if (!strncmp(ask(fd, json, kf), "{\"ok\":true", 10)) return 1; printf("FAIL %.200s → %.300s\n", json, last); exit(1); }
static void field(const char *s, const char *key, char *out, size_t n) {
    char k[60];
    snprintf(k, sizeof k, "\"%s\":\"", key);
    const char *a = strstr(s, k), *b = a ? strchr(a += strlen(k), '"') : NULL;
    snprintf(out, n, "%.*s", b ? (int)(b - a) : 0, b ? a : "");
}
/* every item, whole */
static void read_all(int fd) {
    static char l[1 << 20];
    int secrets = 0;
    must(fd, "{\"op\":\"list\"}", -1);
    snprintf(l, sizeof l, "%s", last);
    printf("LIST %s\n", l);
    for (char *p = strstr(l, "\"entries\""); p && (p = strstr(p, "\"id\":\"")); p += 6) {
        char id[40], j[120];
        field(p, "id", id, sizeof id);
        snprintf(j, sizeof j, "{\"op\":\"get\",\"id\":\"%s\",\"reveal\":true,\"hist\":true}", id);
        must(fd, j, -1);
        printf("ITEM %s\n", last);
        snprintf(j, sizeof j, "{\"op\":\"reveal\",\"id\":\"%s\",\"k\":\"password\"}", id);
        if (strstr(ask(fd, j, -1), "\"ok\":true")) { printf("SECRET %s\n", last); secrets++; }
        else if (!strstr(last, "not-found")) { printf("SECRET? %s\n", last); exit(1); }      /* one without a password says that, and nothing else */
    }
    if (!secrets) { printf("no password was read\n"); exit(1); }
}
#define PW "una clave larga"

int main(int argc, char **argv) {
    if (argc < 3 || !realpath(argv[2], home)) return 2;
    signal(SIGPIPE, SIG_IGN);
    setenv("HOME", home, 1);
    setenv("XDG_RUNTIME_DIR", "/nonexistent", 1);
    unsetenv("DBUS_SESSION_BUS_ADDRESS");
    if (!vc_available()) { printf("skipped: needs lord-vault beside this program\n"); return 77; }
    fsops_init(home, "tester");
    unsigned tag;
    int fd = vc_attach_app(&tag);
    char j[9400], t[9000], id[40];
    if (!strcmp(argv[1], "make")) {
        const char *why;
        if (!strcmp(argv[3], "kdbx")) {
            unsigned to = vplace_suggested("Passwords", "Passwords.kdbx", &why, t, sizeof t);
            snprintf(j, sizeof j, "{\"op\":\"prepare\",\"what\":\"create\",\"to\":%u,\"title\":\"Passwords\"}", to);
            must(fd, j, -1);
        }
        must(fd, "{\"op\":\"create\",\"method\":\"password\",\"password\":\"" PW "\"}", -1);
        must(fd, "{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"Netflix\",\"f\":[{\"k\":\"username\",\"t\":\"text\",\"v\":\"ana\"},{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"first\"},{\"k\":\"url\",\"t\":\"url\",\"v\":\"https://netflix.example\"},"
                 "{\"k\":\"totp\",\"t\":\"totp\",\"v\":\"otpauth://totp/N:ana?secret=JBSWY3DPEHPK3PXP&issuer=N\"}]}}", -1);
        must(fd, "{\"op\":\"list\"}", -1);
        field(strstr(last, "\"entries\""), "id", id, sizeof id);
        snprintf(j, sizeof j, "{\"op\":\"save\",\"entry\":{\"id\":\"%s\",\"cat\":\"internet\",\"title\":\"Netflix\",\"f\":[{\"k\":\"username\",\"t\":\"text\",\"v\":\"ana\"},{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"second\"}]}}", id);
        must(fd, j, -1);
        snprintf(j, sizeof j, "%s/note.txt", home);
        int f = open(j, O_RDWR | O_CREAT | O_TRUNC, 0600);
        if (write(f, "an attachment", 13) != 13) return 1;
        lseek(f, 0, SEEK_SET);
        snprintf(j, sizeof j, "{\"op\":\"att-add\",\"id\":\"%s\",\"name\":\"note.txt\"}", id);
        must(fd, j, f);
        must(fd, "{\"op\":\"save\",\"entry\":{\"cat\":\"notes\",\"title\":\"A note\",\"f\":[{\"k\":\"notes\",\"t\":\"multi\",\"v\":\"text\"}]}}", -1);
        must(fd, "{\"op\":\"lock\"}", -1);
    } else if (!strcmp(argv[1], "open")) {
        must(fd, "{\"op\":\"status\"}", -1);
        must(fd, "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"" PW "\"}", -1);
        read_all(fd);
        must(fd, "{\"op\":\"lock\"}", -1);
    }
    else if (!strcmp(argv[1], "edit")) {
        must(fd, "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"" PW "\"}", -1);
        snprintf(j, sizeof j, "{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"%s\",\"f\":[]}}", argv[3]);
        must(fd, j, -1);
        must(fd, "{\"op\":\"lock\"}", -1);
    } else if (!strcmp(argv[1], "convert")) {             /* HOME FILE.kdbx: the .lvault, as the app converts it */
        const char *why = "";
        must(fd, "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"" PW "\"}", -1);
        unsigned to = vplace_candidate(argv[3], 0, &why, t, sizeof t);
        if (!to) { printf("FAIL candidate: %s\n", why); return 1; }
        snprintf(j, sizeof j, "{\"op\":\"prepare\",\"what\":\"convert\",\"to\":%u,\"title\":\"Passwords\"}", to);
        must(fd, j, -1);
        must(fd, "{\"op\":\"create\",\"method\":\"password\",\"password\":\"" PW "\"}", -1);
        must(fd, "{\"op\":\"lock\"}", -1);
    } else if (!strcmp(argv[1], "another")) {
        const char *why = "";
        snprintf(j, sizeof j, "%s/Passwords/Work.kdbx", home);
        unsigned to = vplace_candidate(j, 1, &why, t, sizeof t);
        if (!to) { printf("FAIL candidate: %s\n", why); return 1; }
        snprintf(j, sizeof j, "{\"op\":\"prepare\",\"what\":\"open\",\"to\":%u,\"leave\":true}", to);
        must(fd, j, -1);
        must(fd, "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"another one\"}", -1);
        must(fd, "{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"There\",\"f\":[]}}", -1);
        must(fd, "{\"op\":\"lock\"}", -1);
    }
    else if (!strcmp(argv[1], "waits") && argc > 4) {
        const char *why = "";
        char dir[PATH_MAX], away[PATH_MAX + 8];
        unsigned to = vplace_candidate(argv[3], 1, &why, t, sizeof t);
        if (!to) { printf("FAIL candidate: %s\n", why); return 1; }
        snprintf(j, sizeof j, "{\"op\":\"prepare\",\"what\":\"open\",\"to\":%u,\"leave\":true}", to);
        must(fd, j, -1);
        snprintf(j, sizeof j, "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"%s\"}", argv[4]);
        must(fd, j, -1);
        snprintf(dir, sizeof dir, "%s", argv[3]);
        *strrchr(dir, '/') = 0;
        snprintf(away, sizeof away, "%s-away", dir);
        if (rename(dir, away)) return 1;
        must(fd, "{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"It waits\",\"f\":[]}}", -1);
        must(fd, "{\"op\":\"status\"}", -1);
        int is = strstr(last, "\"waiting\"") != NULL;
        ask(fd, "{\"op\":\"lock\"}", -1);
        if (rename(away, dir) || !is) { printf("FAIL it doesn't wait: %.300s\n", last); return 1; }
        snprintf(j, sizeof j, "%s/Passwords/Passwords.kdbx", home);      /* and the one of always again */
        to = vplace_candidate(j, 1, &why, t, sizeof t);
        snprintf(j, sizeof j, "{\"op\":\"prepare\",\"what\":\"open\",\"to\":%u,\"leave\":true}", to);
        must(fd, j, -1);
        must(fd, "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"" PW "\"}", -1);
        must(fd, "{\"op\":\"lock\"}", -1);
    }
#ifdef NEW
    else if (!strcmp(argv[1], "says") && argc > 3) {     /* HOME PASSWORD: how many there are, what the principal is, what is said of the one from before, and whether it can be deleted */
        char *l = vc_vaults_json();
        int n = 0;
        for (const char *p = l; p && (p = strstr(p, "\"no\":")); p++) n++;
        must(fd, "{\"op\":\"status\"}", -1);
        printf("%d %s", n, strstr(last, "\"format\":\"kdbx\"") ? "kdbx" : "lvault");
        snprintf(j, sizeof j, "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"%s\"}", strcmp(argv[3], "MAINPW") ? argv[3] : PW);
        must(fd, j, -1);
        must(fd, "{\"op\":\"list\"}", -1);
        int own = strstr(last, "Netflix") != NULL;
        must(fd, "{\"op\":\"status\"}", -1);
        printf(" %s old:%s", own ? "own" : "other", !strstr(last, "\"old\":{") ? "none" : strstr(last, "\"made\":true") ? "made" : "unknown");
        if (argc > 4) printf(" %s", strstr(ask(fd, !strcmp(argv[4], "back") ? "{\"op\":\"place-back\"}" : "{\"op\":\"old-delete\"}", -1), "\"ok\":true") ? "done" : "refused");
        ask(fd, "{\"op\":\"lock\"}", -1);
        const char *g = l ? strstr(l, "\"gone\":") : NULL;
        printf(g ? " %.*s\n" : "\n", g ? (int)strcspn(g + 7, ",}") : 0, g ? g + 7 : "");
        free(l);
    }
    else if (!strcmp(argv[1], "found") && argc > 4) {
        const char *why = "";
        unsigned tg, to;
        int r = vplace_new("Found", "#ff9f0a", "briefcase");
        if (r < 0) return 1;
        int c = vc_attach_app_of((unsigned)r, &tg);
        if (!(to = vplace_candidate(argv[3], 1, &why, t, sizeof t))) { printf("FAIL candidate: %s\n", why); return 1; }
        snprintf(j, sizeof j, "{\"op\":\"prepare\",\"what\":\"open\",\"to\":%u,\"leave\":true}", to);
        must(c, j, -1);
        snprintf(j, sizeof j, "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"%s\"}", argv[4]);
        must(c, j, -1);
        must(c, "{\"op\":\"list\"}", -1);
        int in = strstr(last, "It waits") != NULL;
        must(c, "{\"op\":\"status\"}", -1);
        printf("%s %s\n", in ? "in" : "out", strstr(last, "\"kin\"") ? "asked" : "not asked");
        if (!in && strstr(last, "\"kin\":\"")) {              /* the person says that it is that vault */
            field(last, "kin", id, sizeof id);
            snprintf(j, sizeof j, "{\"op\":\"place-join\",\"kin\":\"%s\"}", id);
            must(c, j, -1);
            must(c, "{\"op\":\"list\"}", -1);
            printf("then %s\n", strstr(last, "It waits") ? "in" : "out");
        }
        must(c, "{\"op\":\"lock\"}", -1);
        close(c);
        vc_app_left((unsigned)r, tg);
    }
    else {
        unsigned no = 1, tg;
        int more = !strcmp(argv[1], "more");
        if (more) {
            int r = vplace_new("Work", "#ff9f0a", "briefcase");
            if (r < 0) return 1;
            no = (unsigned)r;
        }
        int c = vc_attach_app_of(no, &tg);
        if (more) {
            const char *why;
            unsigned to = vplace_suggested("Passwords", "Work.kdbx", &why, t, sizeof t);
            snprintf(j, sizeof j, "{\"op\":\"prepare\",\"what\":\"create\",\"to\":%u,\"title\":\"Work\"}", to);
            must(c, j, -1);
            must(c, "{\"op\":\"create\",\"method\":\"password\",\"password\":\"another one\"}", -1);
            must(c, "{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"Panel\",\"f\":[{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"p\"}]}}", -1);
        } else must(c, "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"another one\"}", -1);
        must(fd, "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"" PW "\"}", -1);
        read_all(fd);
        must(c, "{\"op\":\"list\"}", -1);
        if (!strstr(last, "Panel")) { printf("FAIL the second one's item: %s\n", last); return 1; }
        char *l = vc_vaults_json();
        if (!l || !strstr(l, "\"title\":\"Work\"") || !strstr(l, "Passwords.kdbx\"") == !strstr(l, "\"kind\":\"lvault\"")) { printf("FAIL the list: %s\n", l ? l : "-"); return 1; }
        free(l);
        must(fd, "{\"op\":\"lock\"}", -1);
        must(c, "{\"op\":\"lock\"}", -1);
        close(c);
        vc_app_left(no, tg);
    }
#endif
    close(fd);
    return 0;
}
