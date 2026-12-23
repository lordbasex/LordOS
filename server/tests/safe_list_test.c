/* safe_list_test.c — what lord-server knows of open safes without root (src/safe/safelist.c), what it keeps of each one
 * (safeconf.c) and what the log hides (safehide.h), over folders made here in place of /sys and /proc. */
#include "bgsave.h"
#include "safe/safeconf.h"
#include "safe/safehide.h"
#include "safe/safelist.h"

#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int fails, total;
#define check(ok, ...) do { total++; if (!(ok)) { fails++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)

static char saved[1 << 20], root[256];
int bgsave_put(const char *dst, const char *tmp, const char *data, size_t len, unsigned flags) {
    check(strstr(dst, "/.config/lordos/safes.json") && !strcmp(tmp + strlen(tmp) - 4, ".tmp") && (flags & BGS_PRIVATE), "%s", dst);
    snprintf(saved, sizeof saved, "%.*s", (int)len, data);
    int fd = open(dst, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0 || write(fd, data, len) != (ssize_t)len) abort();
    return close(fd);
}

static void put(const char *text, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void put(const char *text, const char *fmt, ...) {
    char p[1024];
    int n = snprintf(p, sizeof p, "%s", root);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(p + n, sizeof p - (size_t)n, fmt, ap);
    va_end(ap);
    for (char *s = p + n + 1; (s = strchr(s, '/')); s++) { *s = 0; mkdir(p, 0700); *s = '/'; }
    if (!text) { mkdir(p, 0700); return; }
    FILE *f = fopen(p, "w");
    if (!f) abort();
    fputs(text, f);
    fclose(f);
}

int main(void) {
    snprintf(root, sizeof root, "/tmp/lordos-safelist-XXXXXX");
    if (!mkdtemp(root)) return 1;
    char sys[300], proc[300], u[160], real[600];
    snprintf(sys, sizeof sys, "%s/sys", root);
    snprintf(proc, sizeof proc, "%s/proc", root);
    safelist_sys = sys; safelist_proc = proc;
    put(NULL, "/sys/block");
    SafeOpen *o = calloc(16, sizeof *o);
    check(safelist(o, 16) == 0, "none");
    /* dm-0: mine and open. dm-1: another person's. dm-2: a disk of something else. dm-3: mine, unmounted and held */
    snprintf(u, sizeof u, "LORDSAFE-%u-8.1.4242\n", getuid());
    put(u, "/sys/block/dm-0/dm/uuid"); put("254:0\n", "/sys/block/dm-0/dev"); put(NULL, "/sys/block/dm-0/slaves/loop7");
    put("/home/ana/My papers.safe\n", "/sys/block/loop7/loop/backing_file");
    snprintf(u, sizeof u, "LORDSAFE-%u-8.1.4243\n", getuid() + 1);
    put(u, "/sys/block/dm-1/dm/uuid"); put("254:1\n", "/sys/block/dm-1/dev");
    put("CRYPT-LUKS2-0011\n", "/sys/block/dm-2/dm/uuid"); put("254:2\n", "/sys/block/dm-2/dev");
    snprintf(u, sizeof u, "LORDSAFE-%u-8.1.4244\n", getuid());
    put(u, "/sys/block/dm-3/dm/uuid"); put("254:3\n", "/sys/block/dm-3/dev");
    put(u, "/sys/block/sda/dm/uuid");
    put("8:1\n", "/sys/block/sda/dev");
    char mi[2048];
    snprintf(mi, sizeof mi, "22 1 8:1 / / rw - ext4 /dev/sda1 rw\n50 22 254:0 / /media/ana/My\\040papers rw,nosuid,nodev - ext4 /dev/dm-0 rw\n"
             "51 22 8:17 / /media/ana/USB rw - vfat /dev/sdb1 rw\n52 22 254:2 / /media/ana/Other rw - ext4 /dev/dm-2 rw\n");
    put(mi, "/proc/self/mountinfo");
    put("254:0", "/sys/dev/block/254:0/dev");
    snprintf(u, sizeof u, "LORDSAFE-%u-8.1.4242\n", getuid());
    put(u, "/sys/dev/block/254:0/dm/uuid");
    put("CRYPT-LUKS2-0011\n", "/sys/dev/block/254:2/dm/uuid");
    int n = safelist(o, 16), a = -1, b = -1;
    for (int i = 0; i < n; i++) { if (o[i].id.ino == 4242) a = i; if (o[i].id.ino == 4244) b = i; }
    check(n == 2 && a >= 0 && b >= 0, "%d", n);
    if (a >= 0) check(!strcmp(o[a].file, "/home/ana/My papers.safe") && !strcmp(o[a].mount, "/media/ana/My papers") && o[a].maj == 254, "%s %s", o[a].file, o[a].mount);
    if (b >= 0) check(!o[b].mount[0], "held");
    SafeId id = { 8, 1, 4242 };
    check(safelist_find(&id, NULL) == 1, "found");
    id.ino = 4243;
    check(safelist_find(&id, NULL) == 0, "another person's isn't");
    put("  10 0 800 5 20 0 1200 9 0 14 14\n", "/sys/dev/block/254:0/stat");
    uint64_t io = 0;
    check(a >= 0 && !safelist_io(&o[a], &io) && io == 2000, "%llu", (unsigned long long)io);

    check(!safelist_inside("/media/ana/My papers/x"), "before a refresh");
    safelist_refresh();
    check(safelist_inside("/media/ana/My papers/x/y") && safelist_inside("/media/ana/My papers") && !safelist_inside("/media/ana/My papers 2/x") &&
          !safelist_inside("/media/ana/USB/x") && !safelist_inside(NULL), "inside");

    check(safelist_holds("/home/ana/My papers.safe") && safelist_holds("/home/ana") && safelist_holds("/home") && !safelist_holds("/home/an") &&
          !safelist_holds("/home/ana/My papers.safe2") && !safelist_holds("/home/ana/x") && !safelist_holds("") && !safelist_holds(NULL), "an open safe's file, and the folders over it");

    /* the log */
    static const char *const lines[][2] = {
        { "js: can't open /media/ana/My papers/Divorce 2026.odt: No such file", "js: can't open /media/ana/My papers/*" },
        { "media: /media/ana/USB/song.mp3 has no tags", NULL }, { "media: /media/ana/Other/song.mp3", NULL },
        { "a safe that closed: /media/ana/Gone/letter.txt", "a safe that closed: /media/ana/Gone/*" },
        { "/media/ana/USB/a and /media/ana/My papers/b", "/media/ana/USB/a and /media/ana/My papers/*" },
        { "short: /media/ana/Gone/x", "short: /media/ana/Gone/*" },
        { "mounted at /media/ana/My papers", NULL }, { "/media/ana/My papers/", NULL }, { "/media/", NULL }, { "/media//x/y", NULL }, { "nothing", NULL }, { "", NULL } };
    for (size_t i = 0; i < sizeof lines / sizeof *lines; i++) {
        char t[512];
        snprintf(t, sizeof t, "%s", lines[i][0]);
        size_t l = safehide(t, strlen(t), sys, proc);
        check(!strcmp(t, lines[i][1] ? lines[i][1] : lines[i][0]) && l == strlen(t), "%s -> %s", lines[i][0], t);
    }

    /* what is kept of each one */
    put(NULL, "/home/.config/lordos");
    snprintf(real, sizeof real, "%s/home", root);
    safeconf_load(real);
    const char *id1 = "0123abcd-0000-4000-8000-0123456789ab";
    const SafeConf *c = safeconf_get(id1);
    check(c->sleep && !c->lock && !c->idle && !c->kept, "at first: closes when the computer sleeps");
    SafeConf v = *c;
    v.lock = 1; v.sleep = 0; v.idle = 15; v.kept = 1;
    snprintf(v.way[3].label, sizeof v.way[3].label, "Ana's \"key\"\n");
    v.way[3].added = 1790000000123.0;
    safeconf_set(&v);
    check(strstr(saved, "\\\"key\\\"\\u000a") && !strchr(strstr(saved, "Ana"), '\t'), "%s", saved);
    safeconf_load(real);
    c = safeconf_get(id1);
    check(!c->sleep && c->lock && c->idle == 15 && c->kept && !strcmp(c->way[3].label, v.way[3].label) && c->way[3].added == v.way[3].added, "read back: %s", saved);
    put("{\"x\":{},\"0123abcd-0000-4000-8000-0123456789ab\":{\"idle\":7,\"ways\":{\"99\":{\"label\":\"x\"},\"-1\":{}}},\"0123abcd-0000-4000-8000-0123456789a\":{\"lock\":true}}", "/home/.config/lordos/safes.json");
    safeconf_load(real);
    check(safeconf_get(id1)->idle == 0 && safeconf_get(id1)->sleep, "what isn't one of the choices is the usual one");
    put("not json", "/home/.config/lordos/safes.json");
    safeconf_load(real);
    check(safeconf_get(id1)->sleep, "a broken file");
    for (int i = 0; i < SAFECONF_MAX + 3; i++) { SafeConf x = *safeconf_get("0123abcd-0000-4000-8000-000000000000"); snprintf(x.uuid, sizeof x.uuid, "0123abcd-0000-4000-8000-%012d", i); x.idle = 5; safeconf_set(&x); }
    check(safeconf_get("0123abcd-0000-4000-8000-000000000002")->idle == 0 && safeconf_get("0123abcd-0000-4000-8000-000000000003")->idle == 5, "the oldest is forgotten");
    check(!safeconf_uuid_ok("../../../../../../../../etc/passwd----") && safeconf_uuid_ok(id1), "ids");

    free(o);
    char cmd[400];
    snprintf(cmd, sizeof cmd, "find '%s' -depth -delete", root);
    if (system(cmd)) { /* a leftover in /tmp */ }
    printf("safe-list-test: %d checks, %d failed\n", total, fails);
    return fails != 0;
}
