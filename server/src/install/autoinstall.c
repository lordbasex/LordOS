/* autoinstall.c — lord-autoinstall, the unattended install from the live ISO (docs/UNATTENDED.md).
 *
 * The boot menu's "Install automatically" entry (lordos.auto=1, never the default) starts
 * lordos-autoinstall.service before the login screen. This program then:
 *
 *   1. looks for lordos-auto.conf on a file system labelled LORDOSAUTO (a small second disk, USB stick
 *      or ISO; never the disk it installs to), mounted read-only;
 *   2. reads it: key = value lines, every key known, every value checked;
 *   3. checks the target: the disk named by `disk` has to exist, be installable (install-disks' own list)
 *      and have exactly `disk_bytes` bytes. An erase install also needs `erase = yes`; a manual install
 *      carries the person's plan in `plan` (install-run's own JSON fields: the partitions, `tableTag`, which
 *      must still be the disk's, `typed` for every partition it erases). A disk that holds Windows (winprobe:
 *      warnings W1-W4) stops every mode unless `accept_warnings` lists exactly its warnings, which go to
 *      install-run as the plan's acks. On a MacBook Pro with a T1 chip (t1mac.h) a plan that erases an EFI
 *      partition also needs `erase_apple_efi = yes`;
 *   4. calls install-run's own code (install.c) with the plan, plus the password as a hash, an SSH key
 *      and automatic login, which only this program may pass;
 *   5. reboots, powers off or stops, as `after` says.
 *
 * Anything missing or wrong stops it before any disk is touched: the live system then starts as usual
 * and the reason is on the console and in the journal (journalctl -u lordos-autoinstall).
 *
 *   lord-autoinstall                 the service (needs lordos.auto=1 on the kernel command line)
 *   lord-autoinstall --check FILE    reads FILE and checks it and the disk, installs nothing; with a plan
 *                                    (modes free and manual) it also asks install-run for its dry run: the
 *                                    exact list of writes, printed as `lordos-auto: LOG write {...}` lines
 *
 * admin_say and admin_run* are this program's own: what install.c reports goes to standard output. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "install.h"
#include "freepart.h"
#include "manualpart.h"
#include "t1mac.h"
#include "winprobe.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define CONF_LABEL  "LORDOSAUTO"
#define CONF_NAME   "lordos-auto.conf"
#define CONF_MOUNT  "/run/lordos-auto/media"
#define RESULT      "/run/lordos-auto/result"
#define CONF_MAX    16384
#define PLAN_MAX    8192

/* install.h defines INSTALL_PLAN_CONTRACT once install-run takes boot, dryRun, acks and typed (the 0.8.10
 * plan contract). Without it, mode manual, plan and dry_run stop the install: an older install-run would
 * ignore dryRun and install for real. */
#ifdef INSTALL_PLAN_CONTRACT
#define PLANS 1
#else
#define PLANS 0
#endif

/* ---- test failure injection (lordos.autotest=1 and test_fail; docs/UNATTENDED.md) ----
 * Makes install-run see one program fail AFTER it really ran, so its undo (table, sector 0, bios_grub) is
 * exercised on a test machine. A closed list; it can only turn a success into a failure. */

static const char *const fail_points[] = { "partition", "grub-pc", "grub-efi", "efibootmgr", NULL };
static int fail_at = -1;            /* index in fail_points, -1 = off */

static int argv_has(const char *const argv[], const char *tok) {
    for (int i = 0; argv[i]; i++) if (!strcmp(argv[i], tok)) return 1;
    return 0;
}

static int argv_ends(const char *a, const char *name) {
    size_t n = strlen(a), m = strlen(name);
    return n >= m && !strcmp(a + n - m, name) && (n == m || a[n - m - 1] == '/');
}

/* 1 when this program is the armed failure point (then disarmed: it fails once). */
static int fail_here(const char *const argv[]) {
    if (fail_at < 0) return 0;
    int hit = 0, sg = 0;
    for (int i = 0; argv[i]; i++) if (argv_ends(argv[i], "sgdisk")) sg = 1;
    switch (fail_at) {
    case 0: hit = sg && (argv_has(argv, "-n") || argv_has(argv, "-d") || argv_has(argv, "--new") || argv_has(argv, "--delete")); break;
    case 1: hit = argv_has(argv, "--target=i386-pc"); break;
    case 2: for (int i = 0; argv[i]; i++) if (!strncmp(argv[i], "--target=", 9) && strstr(argv[i], "-efi")) hit = 1; break;
    case 3: hit = argv_ends(argv[0], "efibootmgr") && argv_has(argv, "-c"); break;
    }
    if (!hit) return 0;
    printf("lordos-auto: TEST failure injected after %s (test_fail = %s)\n", argv[0], fail_points[fail_at]);
    fflush(stdout);
    fail_at = -1;
    return 1;
}

/* ---- the admin helper's interface, for install.c ---- */

static char last_kind[8];
static char last_line[2048];

void admin_say(const char *kind, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(last_line, sizeof last_line, fmt, ap);
    va_end(ap);
    snprintf(last_kind, sizeof last_kind, "%s", kind);
    printf("lordos-auto: %s %s\n", kind, last_line);
    /* what the wizard tells the person above Install and at the end: here it is the log's reader who needs the sentence */
    if (!strcmp(last_line, "install.efi32BootTaken"))
        printf("lordos-auto: WARNING: this computer has a 32-bit EFI, and its EFI partition already has other startup files (EFI/BOOT), "
               "which LordOS doesn't change. It may start only those, and not LordOS (docs/UNATTENDED.md)\n");
    if (!strcmp(last_line, "install.efi32CopyFailed"))
        printf("lordos-auto: WARNING: this computer has a 32-bit EFI, and LordOS's startup files couldn't be copied to EFI/BOOT, "
               "the only place it may look. It may not start LordOS (docs/UNATTENDED.md)\n");
    fflush(stdout);
}
void admin_event(const char *fmt, ...) { (void)fmt; }

static int run_io(const char *const argv[], const char *input, char *out, size_t cap) {
    int in[2] = { -1, -1 }, p[2];
    if (pipe(p)) return -1;
    if (input && pipe(in)) { close(p[0]); close(p[1]); return -1; }
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        if (input) { dup2(in[0], 0); close(in[0]); close(in[1]); }
        else { int nul = open("/dev/null", O_RDONLY); if (nul >= 0) dup2(nul, 0); }
        dup2(p[1], 1);
        if (!out) dup2(p[1], 2);
        close(p[0]);
        char *const env[] = { "PATH=/usr/sbin:/usr/bin:/sbin:/bin", "LANG=C.UTF-8", NULL };
        execve(argv[0], (char *const *)argv, env);
        _exit(127);
    }
    close(p[1]);
    if (input) {
        close(in[0]);
        size_t n = strlen(input);
        if (write(in[1], input, n) != (ssize_t)n) { /* the program reads what it can */ }
        close(in[1]);
    }
    size_t n = 0;
    char buf[1024];
    for (ssize_t r; (r = read(p[0], buf, sizeof buf)) > 0;) {
        if (out) { if (n + (size_t)r < cap) { memcpy(out + n, buf, (size_t)r); n += (size_t)r; } }
        else fwrite(buf, 1, (size_t)r, stdout);
    }
    if (out) out[n] = 0;
    fflush(stdout);
    close(p[0]);
    int st = 0;
    waitpid(pid, &st, 0);
    int rc = WIFEXITED(st) ? WEXITSTATUS(st) : 128;
    if (!rc && fail_here(argv)) rc = 1;
    return rc;
}
int admin_run(const char *const argv[]) { return run_io(argv, NULL, NULL, 0); }
int admin_run_input(const char *const argv[], const char *input) { return run_io(argv, input, NULL, 0); }
int admin_run_capture(const char *const argv[], char *out, size_t cap) { return run_io(argv, NULL, out, cap); }

/* ---- the config file ---- */

typedef struct {
    char disk[32], mode[16], erase[8], user[33], fullname[128], password_hash[256], ssh_key[1024], hostname[64],
         lang[16], locale[64], timezone[64], keyboard[24], keyboard_variant[40], autologin[8], after[16],
         boot[8], dry_run[8], test_fail[16], accept_warnings[32], erase_apple_efi[8], plan[PLAN_MAX];
    unsigned long long disk_bytes;
    long swap;
    int has_disk_bytes;
} Conf;

static int fail(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static char last_stop[512];         /* the last STOP's reason (the tests read it) */
static int fail(const char *fmt, ...) {
    va_list ap;
    char *m = last_stop;
    va_start(ap, fmt);
    vsnprintf(m, sizeof last_stop, fmt, ap);
    va_end(ap);
    printf("lordos-auto: STOP %s. Nothing was changed on any disk.\n", m);
    fflush(stdout);
    FILE *f = fopen(RESULT, "w");
    if (f) { fprintf(f, "STOP %s\n", m); fclose(f); }
    return 1;
}

static char *trim(char *s) {
    while (isspace((unsigned char)*s)) s++;
    char *e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1])) *--e = 0;
    return s;
}

/* Returns NULL, or what is wrong with line `ln`. */
static const char *parse_conf(char *text, Conf *c, int *ln) {
    memset(c, 0, sizeof *c);
    snprintf(c->mode, sizeof c->mode, "erase");
    snprintf(c->lang, sizeof c->lang, "en");
    snprintf(c->locale, sizeof c->locale, "en_US.UTF-8");
    snprintf(c->timezone, sizeof c->timezone, "UTC");
    snprintf(c->keyboard, sizeof c->keyboard, "us");
    snprintf(c->autologin, sizeof c->autologin, "no");
    snprintf(c->after, sizeof c->after, "reboot");
    snprintf(c->dry_run, sizeof c->dry_run, "no");
    *ln = 0;
    unsigned long seen = 0;
    for (char *save = NULL, *line = strtok_r(text, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        ++*ln;
        char *l = trim(line);
        if (!*l || *l == '#') continue;
        char *eq = strchr(l, '=');
        if (!eq) return "a line without '='";
        *eq = 0;
        char *k = trim(l), *v = trim(eq + 1);
        struct { const char *k; char *dst; size_t n; } f[] = {
            { "disk", c->disk, sizeof c->disk }, { "mode", c->mode, sizeof c->mode }, { "erase", c->erase, sizeof c->erase },
            { "user", c->user, sizeof c->user }, { "fullname", c->fullname, sizeof c->fullname },
            { "password_hash", c->password_hash, sizeof c->password_hash }, { "ssh_key", c->ssh_key, sizeof c->ssh_key },
            { "hostname", c->hostname, sizeof c->hostname }, { "lang", c->lang, sizeof c->lang }, { "locale", c->locale, sizeof c->locale },
            { "timezone", c->timezone, sizeof c->timezone }, { "keyboard", c->keyboard, sizeof c->keyboard },
            { "keyboard_variant", c->keyboard_variant, sizeof c->keyboard_variant }, { "autologin", c->autologin, sizeof c->autologin },
            { "after", c->after, sizeof c->after }, { "boot", c->boot, sizeof c->boot }, { "dry_run", c->dry_run, sizeof c->dry_run },
            { "test_fail", c->test_fail, sizeof c->test_fail }, { "plan", c->plan, sizeof c->plan },
            { "accept_warnings", c->accept_warnings, sizeof c->accept_warnings },
            { "erase_apple_efi", c->erase_apple_efi, sizeof c->erase_apple_efi },
        };
        int known = 0;
        for (size_t i = 0; i < sizeof f / sizeof *f; i++)
            if (!strcmp(k, f[i].k)) {
                /* a key twice is a mistake: the later value must never quietly win (a second disk, mode or plan) */
                if (seen & 1ul << i) return "a key given twice";
                seen |= 1ul << i;
                if (strlen(v) >= f[i].n) return "a value that is too long";
                snprintf(f[i].dst, f[i].n, "%s", v);
                known = 1;
            }
        if (!strcmp(k, "disk_bytes") || !strcmp(k, "swap")) {
            unsigned long bit = 1ul << (k[0] == 'd' ? 30 : 31);
            if (seen & bit) return "a key given twice";
            seen |= bit;
            char *end;
            errno = 0;
            if (!isdigit((unsigned char)*v)) return "a number that isn't one";
            unsigned long long u = strtoull(v, &end, 10);
            if (errno || *end) return "a number that isn't one";
            if (k[0] == 'd') { c->disk_bytes = u; c->has_disk_bytes = 1; }
            else { if (u > 16384) return "swap over 16384 MiB"; c->swap = (long)u; }
            known = 1;
        }
        if (!known) return "an unknown key (a typo?)";
    }
    return NULL;
}

static int yes(const char *s) { return !strcmp(s, "yes"); }
static int yes_no(const char *s) { return !strcmp(s, "yes") || !strcmp(s, "no"); }

/* ---- the plan (`plan = {...}`, one line): install-run's own fields, in the plan contract's shape ----
 * Only the fields that describe the partitions and the person's confirmations may come from the file; every
 * other field (mode, disk, the account, swap, freeStart/freeEnd, dryRun, the unattended-only ones) is this
 * program's, so the plan can never override them (the Windows acknowledgements come only from accept_warnings).
 * Each key has one kind; nothing is nested beyond typed (a flat object of strings); strings are plain printable ASCII. install-run then
 * checks the meaning of every field against the disk, exactly as for the graphical installer. */

enum { PK_STR, PK_NUM, PK_BOOL, PK_OBJ };
static const struct { const char *k; int kind, manual_only; } plan_keys[] = {
    { "boot", PK_STR, 0 },
    { "typed", PK_OBJ, 1 }, { "tableTag", PK_STR, 1 }, { "delete", PK_STR, 1 }, { "create", PK_STR, 1 }, { "fs", PK_STR, 1 },
    { "rootPart", PK_NUM, 1 }, { "homePart", PK_NUM, 1 }, { "swapPart", PK_NUM, 1 }, { "espPart", PK_NUM, 1 },
    { "bootPart", PK_NUM, 1 }, { "varPart", PK_NUM, 1 }, { "varlibPart", PK_NUM, 1 }, { "varlogPart", PK_NUM, 1 },
    { "srvPart", PK_NUM, 1 }, { "optPart", PK_NUM, 1 }, { "homeFormat", PK_BOOL, 1 }, { "espFormat", PK_BOOL, 1 },
};
#define PLAN_KEYS (sizeof plan_keys / sizeof *plan_keys)

typedef struct {
    unsigned accept;            /* accept_warnings as WP_W* bits (set by check) */
    char inner[PLAN_MAX];       /* the object's members without the braces, "" for {} */
    char boot[8];               /* its boot, "" when absent */
    char table_tag[64];         /* its tableTag, "" when absent */
    int ntyped;
} PlanFrag;

static const char *pws(const char *p) { while (*p == ' ' || *p == '\t') p++; return p; }

/* A JSON string of plain printable ASCII (no escapes); the pointer past it, or NULL. */
static const char *pstr(const char *p, char *out, size_t n) {
    size_t o = 0;
    if (*p++ != '"') return NULL;
    for (; *p && *p != '"'; p++) {
        unsigned char ch = (unsigned char)*p;
        if (ch < 0x20 || ch >= 0x7f || ch == '\\' || o + 1 >= n) return NULL;
        out[o++] = (char)ch;
    }
    if (*p != '"') return NULL;
    out[o] = 0;
    return p + 1;
}

/* Returns NULL, or what is wrong with the plan (a static string). */
static const char *plan_parse(const char *s, int manual, PlanFrag *pf) {
    static char why[160];
    memset(pf, 0, sizeof *pf);
    const char *p = pws(s);
    if (*p++ != '{') return "plan isn't a JSON object on one line";
    const char *first = p;
    unsigned long seen = 0;
    p = pws(p);
    while (*p != '}') {
        char key[24], v[1100];
        if (!(p = pstr(p, key, sizeof key))) return "plan has a key that isn't a short plain string";
        size_t i = 0;
        while (i < PLAN_KEYS && strcmp(key, plan_keys[i].k)) i++;
        if (i == PLAN_KEYS || (plan_keys[i].manual_only && !manual)) {
            snprintf(why, sizeof why, "plan has \"%s\", which lordos-auto.conf can't set%s", key, i < PLAN_KEYS ? " in this mode" : "");
            return why;
        }
        if (seen & 1ul << i) { snprintf(why, sizeof why, "plan has \"%s\" twice", key); return why; }
        seen |= 1ul << i;
        p = pws(p);
        if (*p++ != ':') return "plan isn't valid JSON (a key without ':')";
        p = pws(p);
        switch (plan_keys[i].kind) {
        case PK_STR:
            if (!(p = pstr(p, v, sizeof v))) { snprintf(why, sizeof why, "plan's \"%s\" isn't a plain string", key); return why; }
            if (!strcmp(key, "boot")) {
                if (strcmp(v, "uefi") && strcmp(v, "bios")) return "plan's boot is \"uefi\" or \"bios\"";
                memcpy(pf->boot, v, 5);
            }
            if (!strcmp(key, "tableTag")) {
                size_t tl = strlen(v);
                if (tl >= sizeof pf->table_tag) return "plan's tableTag is too long";
                memcpy(pf->table_tag, v, tl + 1);
            }
            break;
        case PK_NUM: {
            const char *d = p;
            while (isdigit((unsigned char)*p)) p++;
            if (p == d || p - d > 3 || (*d == '0' && p - d > 1)) { snprintf(why, sizeof why, "plan's \"%s\" isn't a partition number", key); return why; }
            break;
        }
        case PK_BOOL:
            if (!strncmp(p, "true", 4)) p += 4;
            else if (!strncmp(p, "false", 5)) p += 5;
            else { snprintf(why, sizeof why, "plan's \"%s\" is true or false", key); return why; }
            break;
        case PK_OBJ: {                   /* typed: {"sda3": "sda3", ...} */
            if (*p++ != '{') return "plan's typed isn't an object";
            p = pws(p);
            while (*p != '}') {
                char k2[40];
                if (!(p = pstr(p, k2, sizeof k2)) || *(p = pws(p)) != ':' || !(p = pstr(pws(p + 1), v, 40)) || ++pf->ntyped > 32)
                    return "plan's typed holds at most 32 \"partition\": \"name typed\" pairs of plain strings";
                p = pws(p);
                if (*p == ',') p = pws(p + 1);
                else if (*p != '}') return "plan's typed isn't valid JSON";
            }
            p++;
            break;
        }
        }
        p = pws(p);
        if (*p == ',') { p = pws(p + 1); if (*p == '}') return "plan isn't valid JSON (a ',' before '}')"; }
        else if (*p != '}') return "plan isn't valid JSON (a member without ',' or '}' after it)";
    }
    const char *last = p;
    if (*pws(p + 1)) return "plan has text after its closing '}'";
    while (first < last && (*first == ' ' || *first == '\t')) first++;
    while (last > first && (last[-1] == ' ' || last[-1] == '\t')) last--;
    if ((size_t)(last - first) >= sizeof pf->inner) return "plan is too long";
    memcpy(pf->inner, first, (size_t)(last - first));
    pf->inner[last - first] = 0;
    return NULL;
}

/* accept_warnings: "none", or "W1,W3" (each once). -1 when malformed or absent: it must be said either way only
 * when the disk raises warnings, so absent is 0 here and the check below explains what to write. */
static int accept_mask(const char *s, unsigned *mask) {
    *mask = 0;
    if (!*s || !strcmp(s, "none")) return 0;
    if (strchr(s, '[') || strchr(s, '"')) return -1;
    return winprobe_acks_parse(s, mask);
}

/* "W1 (BitLocker: sda5, sda6), W3 (...)": the warnings in `mask`, with the partitions that raise them. */
static void warn_text(const WpDisk *d, unsigned mask, char *out, size_t n) {
    static const char *const what[4] = { "BitLocker", "Windows may turn on encryption by itself",
                                         "Windows hibernated or closed with Fast Startup", "an NTFS volume not closed cleanly" };
    size_t o = 0;
    out[0] = 0;
    for (int w = 0; w < 4; w++) {
        if (!(mask & 1u << w)) continue;
        o += (size_t)snprintf(out + o, o < n ? n - o : 0, "%sW%d (%s", o ? ", " : "", w + 1, what[w]);
        int first = 1;
        for (int i = 0; i < d->n && w != 1; i++) {
            const WpPart *p = &d->p[i];
            int hit = w == 0 ? p->bitlocker != WPB_NONE : w == 2 ? p->ntfs && p->hib != 0 && !p->bitlocker : p->ntfs && p->dirty != 0 && !p->bitlocker;
            if (hit && o < n) { o += (size_t)snprintf(out + o, n - o, "%s%s", first ? ": " : ", ", p->name); first = 0; }
        }
        if (o < n) o += (size_t)snprintf(out + o, n - o, ")");
    }
    if (o >= n && n > 4) memcpy(out + n - 4, "...", 4);
}

/* How the live system started: what install-run itself compares the plan's boot with. */
static const char *booted_with(void) { return access("/sys/firmware/efi", F_OK) == 0 ? "uefi" : "bios"; }

/* The whole-disk name of a partition or disk device ("vdb1" → "vdb", "nvme0n1p2" → "nvme0n1", "sr0" → "sr0"). */
static void parent_disk(const char *dev, char *out, size_t n) {
    const char *b = strrchr(dev, '/');
    b = b ? b + 1 : dev;
    char p[PATH_MAX], real[PATH_MAX];
    snprintf(p, sizeof p, "/sys/class/block/%s", b);
    if (realpath(p, real)) {
        char part[PATH_MAX + 16];
        snprintf(part, sizeof part, "%s/partition", real);
        if (!access(part, F_OK)) {               /* a partition: its parent is the directory above */
            char *s = strrchr(real, '/');
            if (s) { *s = 0; s = strrchr(real, '/'); if (s) { snprintf(out, n, "%s", s + 1); return; } }
        }
    }
    snprintf(out, n, "%s", b);
}

static unsigned long long disk_size(const char *disk) {
    char p[PATH_MAX], v[64] = "";
    snprintf(p, sizeof p, "/sys/block/%s/size", disk);
    FILE *f = fopen(p, "r");
    if (!f) return 0;
    if (!fgets(v, sizeof v, f)) v[0] = 0;
    fclose(f);
    return strtoull(v, NULL, 10) * 512ull;
}

static void json_str(FILE *f, const char *s) {
    fputc('"', f);
    for (; *s; s++) {
        unsigned char ch = (unsigned char)*s;
        if (ch == '"' || ch == '\\') fprintf(f, "\\%c", ch);
        else if (ch < 0x20) fprintf(f, "\\u%04x", ch);
        else fputc(ch, f);
    }
    fputc('"', f);
}

static const char *dmi_root;        /* NULL: this computer (the tests point t1mac() at a made-up one) */
/* What erasing the EFI partition of a MacBook Pro with a T1 chip does, and the line that accepts it */
#define T1_WHY "this computer's Touch Bar (with Escape and F1-F12), camera and light sensor start from files on the disk's EFI partition, " \
               "and this install erases it: they stop working until macOS is installed again and started once. To go on, write " \
               "erase_apple_efi = yes; mode = free leaves that partition alone (docs/UNATTENDED.md)"
#define T1_ELSEWHERE "this computer's Touch Bar (with Escape and F1-F12), camera and light sensor start from files on the EFI partition of its " \
               "own disk. /dev/%s %s, so it isn't expected to hold them, but on this computer an install that erases a disk or an EFI " \
               "partition always has to say so. If it's the right disk, write erase_apple_efi = yes (docs/UNATTENDED.md)"

/* Stops a T1 Mac's install that erases without saying so. The disk is only read, and only for what the text may say (as
 * apps/installer/warningsmodel.js efiElsewhere): those files aren't expected on a USB disk, nor where the table could be
 * read and has no EFI partition, nor a FAT one that could be it with another type. When it can't be told, T1_WHY. */
static int t1_stop(const char *disk) {
    char p[PATH_MAX], real[PATH_MAX];
    snprintf(p, sizeof p, "%s/sys/block/%s", dmi_root ? dmi_root : "", disk);
    if (realpath(p, real) && strstr(real, "/usb")) return fail(T1_ELSEWHERE, disk, "is a USB disk");
    static MppProbe mp;
    mpp_probe(disk, &mp);
    if (!mp.why && mp.tag[0] && !mp.fp.esps && !mp.fp.facts.fat_not_esp) return fail(T1_ELSEWHERE, disk, "has no EFI partition");
    return fail(T1_WHY);
}

/* Everything that can be checked before touching anything; fills the free-space region in mode free. */
static int check(Conf *c, const char *conf_dev, PlanFrag *pf, unsigned long long *free_start, unsigned long long *free_end) {
    if (!c->disk[0]) return fail("lordos-auto.conf names no disk");
    for (const char *p = c->disk; *p; p++) if (!isalnum((unsigned char)*p)) return fail("the disk name \"%s\" isn't a plain device name", c->disk);
    /* the file's own consistency first, before any disk is looked at */
    const int manual = !strcmp(c->mode, "manual");
    if (strcmp(c->mode, "erase") && strcmp(c->mode, "free") && !manual) return fail("mode is \"%s\": erase, free or manual", c->mode);
    if (!strcmp(c->mode, "erase") && !yes(c->erase)) return fail("mode erase wipes /dev/%s: say so with erase = yes", c->disk);
    if (!PLANS && (manual || c->plan[0] || c->boot[0] || yes(c->dry_run)))
        return fail("this live system's installer doesn't take plans yet (mode manual, plan, boot and dry_run need 0.8.10)");
    if (c->erase[0] && !manual && strcmp(c->mode, "erase")) return fail("erase = is only for mode erase");
    if (manual && c->erase[0]) return fail("mode manual erases only what its plan names (typed): leave erase = out");
    if (manual && !c->plan[0]) return fail("mode manual needs plan = {...}: the partitions, tableTag and typed");
    if (c->erase_apple_efi[0]) {
        if (!yes_no(c->erase_apple_efi)) return fail("erase_apple_efi is yes or no");
        if (yes(c->erase_apple_efi) && !strcmp(c->mode, "free")) return fail("mode free never erases the EFI partition: leave erase_apple_efi = out");
        if (yes(c->erase_apple_efi) && !t1mac(dmi_root)) return fail("erase_apple_efi = yes is only for a MacBook Pro with a T1 chip, and this computer isn't one");
    }
    /* mode manual's plan is looked at by install-run's dry run, which knows the partitions */
    if (!strcmp(c->mode, "erase") && !yes(c->erase_apple_efi) && t1mac(dmi_root)) return t1_stop(c->disk);
    if (c->boot[0] && strcmp(c->boot, "uefi") && strcmp(c->boot, "bios")) return fail("boot is uefi or bios");
    if (!yes_no(c->dry_run)) return fail("dry_run is yes or no");
    if (c->test_fail[0]) {
        int k = 0;
        while (fail_points[k] && strcmp(fail_points[k], c->test_fail)) k++;
        if (!fail_points[k]) return fail("test_fail is partition, grub-pc, grub-efi or efibootmgr");
    }
    if (c->plan[0]) {
        const char *why = plan_parse(c->plan, manual, pf);
        if (why) return fail("%s", why);
        if (pf->boot[0] && c->boot[0] && strcmp(pf->boot, c->boot)) return fail("boot = %s but the plan says \"%s\"", c->boot, pf->boot);
    } else memset(pf, 0, sizeof *pf);
    if (accept_mask(c->accept_warnings, &pf->accept)) return fail("accept_warnings is none, or warning names among W1, W2, W3, W4, each once (W1,W3)");
    if (!c->has_disk_bytes) return fail("lordos-auto.conf has no disk_bytes (the disk's exact size, so no other disk is ever erased)");
    unsigned long long size = disk_size(c->disk);
    if (!size) return fail("there is no disk /dev/%s on this computer", c->disk);
    if (size != c->disk_bytes) return fail("/dev/%s has %llu bytes, lordos-auto.conf expects %llu", c->disk, size, c->disk_bytes);
    if (conf_dev) {
        char parent[64];
        parent_disk(conf_dev, parent, sizeof parent);
        if (!strcmp(parent, c->disk)) return fail("/dev/%s holds lordos-auto.conf itself", c->disk);
    }
    if (!c->user[0] || !c->hostname[0]) return fail("user and hostname are required");
    if (!c->password_hash[0]) return fail("password_hash is required (the password itself never goes in this file)");
    if (!install_hash_ok(c->password_hash)) return fail("password_hash isn't a yescrypt ($y$) or SHA-512 ($6$) hash");
    if (c->ssh_key[0] && !install_ssh_key_ok(c->ssh_key)) return fail("ssh_key isn't one public key line");
    if (!yes_no(c->autologin)) return fail("autologin is yes or no");
    if (strcmp(c->after, "reboot") && strcmp(c->after, "poweroff") && strcmp(c->after, "stay")) return fail("after is reboot, poweroff or stay");
    {
        /* Windows on the disk (winprobe, the same probe install-run makes): an unattended install goes on only when
         * the file accepts exactly the warnings this disk raises now, in every mode */
        static WpDisk wp;
        char t[400];
        if (winprobe_disk(c->disk, WP_MOUNT, &wp)) return fail("/dev/%s can't be checked for Windows", c->disk);
        if (wp.warn & ~pf->accept) {
            warn_text(&wp, wp.warn & ~pf->accept, t, sizeof t);
            char list[16] = "";
            for (int w = 0, o = 0; w < 4; w++) if (wp.warn & 1u << w) o += snprintf(list + o, sizeof list - (size_t)o, "%sW%d", o ? "," : "", w + 1);
            return fail("/dev/%s raises Windows warnings the file doesn't accept: %s. An unattended install goes on only with "
                        "accept_warnings = %s (exactly the warnings of this disk; docs/UNATTENDED.md)", c->disk, t, list);
        }
        if (pf->accept & ~wp.warn) {
            warn_text(&wp, pf->accept & ~wp.warn, t, sizeof t);
            return fail("accept_warnings names %s, which /dev/%s doesn't raise: it must list exactly this disk's warnings", t, c->disk);
        }
        if (wp.warn) { warn_text(&wp, wp.warn, t, sizeof t); printf("lordos-auto: /dev/%s holds Windows; warnings accepted by the file: %s\n", c->disk, t); }
    }
    if (!strcmp(c->mode, "free")) {
        static FpProbe fp;
        fp_probe(c->disk, &fp);
        if (fp.why) return fail("/dev/%s can't take an install in free space (%s)", c->disk, fp.why);
        *free_start = fp.choice.region.start;
        *free_end = fp.choice.region.end;
    }
    if (manual) {
        /* the plan was written for one partition table: the disk's tag (install-disks' tableTag) must still be it */
        static MppProbe mp;
        mpp_probe(c->disk, &mp);
        if (!mp.tag[0]) return fail("/dev/%s has no GPT partition table that can be read (%s)", c->disk, mp.why ? mp.why : "no tag");
        if (!pf->table_tag[0]) return fail("the plan has no tableTag. /dev/%s's table is \"%s\": put it in the plan once the plan is checked against this table", c->disk, mp.tag);
        if (strcmp(pf->table_tag, mp.tag)) return fail("/dev/%s's partition table is \"%s\", not the plan's \"%s\": the plan was written for another table", c->disk, mp.tag, pf->table_tag);
    }
    return 0;
}

/* install-run's JSON: this program's fields, then the plan's own members. */
static char *plan_json(const Conf *c, const PlanFrag *pf, unsigned long long fs, unsigned long long fe, int dry, size_t *len) {
    char *json = NULL;
    FILE *j = open_memstream(&json, len);
    if (!j) return NULL;
    fprintf(j, "{\"mode\":"); json_str(j, c->mode);
    fprintf(j, ",\"disk\":"); json_str(j, c->disk);
    fprintf(j, ",\"user\":"); json_str(j, c->user);
    fprintf(j, ",\"fullname\":"); json_str(j, c->fullname[0] ? c->fullname : c->user);
    fprintf(j, ",\"passwordHash\":"); json_str(j, c->password_hash);
    if (c->ssh_key[0]) { fprintf(j, ",\"sshKey\":"); json_str(j, c->ssh_key); }
    fprintf(j, ",\"autologin\":%s", yes(c->autologin) ? "true" : "false");
    fprintf(j, ",\"hostname\":"); json_str(j, c->hostname);
    fprintf(j, ",\"lang\":"); json_str(j, c->lang);
    fprintf(j, ",\"locale\":"); json_str(j, c->locale);
    fprintf(j, ",\"timezone\":"); json_str(j, c->timezone);
    fprintf(j, ",\"kblayout\":"); json_str(j, c->keyboard);
    fprintf(j, ",\"kbvariant\":"); json_str(j, c->keyboard_variant);
    fprintf(j, ",\"swap\":%ld", c->swap);
    if (!strcmp(c->mode, "free")) fprintf(j, ",\"freeStart\":%llu,\"freeEnd\":%llu", fs, fe);
    if (PLANS) {
        /* boot: the plan's, else the file's, else how this live system started (install-run compares it with that) */
        if (!pf->boot[0]) { fprintf(j, ",\"boot\":"); json_str(j, c->boot[0] ? c->boot : booted_with()); }
        fprintf(j, ",\"dryRun\":%s,\"acks\":[", dry ? "true" : "false");
        for (int w = 0, k = 0; w < 4; w++) if (pf->accept & 1u << w) fprintf(j, "%s\"W%d\"", k++ ? "," : "", w + 1);
        fprintf(j, "]");
        if (yes(c->erase_apple_efi)) fprintf(j, ",\"eraseAppleEfi\":true");
        if (pf->inner[0]) fprintf(j, ",%s", pf->inner);
    }
    fprintf(j, "}");
    fclose(j);
    return json;
}

__attribute__((unused)) static char *read_conf(const char *path) {
    int fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return NULL;
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0 || st.st_size > CONF_MAX) { close(fd); return NULL; }
    char *buf = calloc(1, (size_t)st.st_size + 1);
    ssize_t r = buf ? read(fd, buf, (size_t)st.st_size) : -1;
    close(fd);
    if (r != st.st_size) { free(buf); return NULL; }
    return buf;
}

__attribute__((unused)) static int cmdline_has(const char *token) {
    char line[4096] = "";
    FILE *f = fopen("/proc/cmdline", "r");
    if (!f) return 0;
    if (!fgets(line, sizeof line, f)) line[0] = 0;
    fclose(f);
    for (char *save = NULL, *t = strtok_r(line, " \n", &save); t; t = strtok_r(NULL, " \n", &save))
        if (!strcmp(t, token)) return 1;
    return 0;
}

/* Mounts the LORDOSAUTO file system read-only and returns its device, or NULL. */
__attribute__((unused)) static const char *mount_conf(void) {
    static char dev[PATH_MAX];
    if (!realpath("/dev/disk/by-label/" CONF_LABEL, dev)) return NULL;
    mkdir("/run/lordos-auto", 0700);
    mkdir(CONF_MOUNT, 0700);
    umount2(CONF_MOUNT, MNT_DETACH);
    static const char *const fs[] = { "vfat", "iso9660", "ext4", NULL };
    for (int i = 0; fs[i]; i++)
        if (!mount(dev, CONF_MOUNT, fs[i], MS_RDONLY | MS_NOSUID | MS_NODEV | MS_NOEXEC, NULL)) return dev;
    return NULL;
}

#ifndef AUTOINSTALL_TEST
/* after = reboot or poweroff */
static int restart(const char *after) {
    sync();
    printf("lordos-auto: %s in 10 seconds\n", !strcmp(after, "reboot") ? "restarting" : "powering off");
    sleep(10);
    sync();
    const char *const a[] = { "/usr/bin/systemctl", !strcmp(after, "reboot") ? "reboot" : "poweroff", NULL };
    if (admin_run(a)) reboot(!strcmp(after, "reboot") ? RB_AUTOBOOT : RB_POWER_OFF);
    return 0;
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    const char *check_only = argc == 3 && !strcmp(argv[1], "--check") ? argv[2] : NULL;
    if (argc > 1 && !check_only) { fprintf(stderr, "usage: lord-autoinstall [--check lordos-auto.conf]\n"); return 2; }
    if (geteuid() != 0) { fprintf(stderr, "lord-autoinstall: run as root\n"); return 2; }
    mkdir("/run/lordos-auto", 0700);

    const char *conf_dev = NULL;
    char path[PATH_MAX];
    if (check_only) snprintf(path, sizeof path, "%s", check_only);
    else {
        if (!cmdline_has("lordos.auto=1")) return fail("the computer wasn't started with the boot menu's Install automatically entry");
        if (access("/run/live/medium/live/filesystem.squashfs", R_OK)) return fail("this isn't the live system");
        printf("lordos-auto: looking for %s on a disk labelled %s\n", CONF_NAME, CONF_LABEL);
        for (int i = 0; i < 20 && !(conf_dev = mount_conf()); i++) sleep(1);     /* a USB stick may come late */
        if (!conf_dev) return fail("no file system labelled %s was found", CONF_LABEL);
        snprintf(path, sizeof path, CONF_MOUNT "/" CONF_NAME);
    }
    char *text = read_conf(path);
    if (conf_dev) umount2(CONF_MOUNT, MNT_DETACH);
    if (!text) return fail("%s can't be read (missing, empty, not a regular file or over %d bytes)", check_only ? path : CONF_NAME, CONF_MAX);

    Conf c;
    int ln;
    const char *why = parse_conf(text, &c, &ln);
    explicit_bzero(text, strlen(text));
    free(text);
    if (why) return fail("lordos-auto.conf, line %d: %s", ln, why);
    unsigned long long fs = 0, fe = 0;
    static PlanFrag pf;
    if (check(&c, conf_dev, &pf, &fs, &fe)) return 1;
    const int planned = PLANS && strcmp(c.mode, "erase");        /* free and manual: install-run can dry-run them */
    const int dry = yes(c.dry_run);
    if (c.test_fail[0] && !check_only) {
        /* only on a test machine: the boot entry's command line must also say so */
        if (!cmdline_has("lordos.autotest=1")) return fail("test_fail needs lordos.autotest=1 on the kernel command line too");
    }
    printf("lordos-auto: the plan: %s install on /dev/%s (%llu bytes), user %s, computer %s, %s, %s, %s, keyboard %s%s%s, "
           "swap %ld MiB, automatic login %s, SSH key %s, then %s\n",
           c.mode, c.disk, c.disk_bytes, c.user, c.hostname, c.lang, c.locale, c.timezone, c.keyboard,
           c.keyboard_variant[0] ? " " : "", c.keyboard_variant, c.swap, c.autologin, c.ssh_key[0] ? "yes" : "no", c.after);
    if (PLANS) printf("lordos-auto: boot %s, plan {%s}%s%s%s\n", pf.boot[0] ? pf.boot : c.boot[0] ? c.boot : booted_with(),
                      pf.inner, dry ? ", dry run only" : "", c.test_fail[0] ? ", test_fail " : "", c.test_fail);
    install_set_unattended(1);
    AdminReq req = { .id = 1, .user = "root", .home = "/root", .uid = 0, .gid = 0, .admin = 1 };

    /* free and manual: install-run's own dry run first (the same checks as a real run, nothing written), so
     * every refusal of the plan stops here with nothing changed, and the exact writes are in the log */
    const int live = access("/run/live/medium/live/filesystem.squashfs", R_OK) == 0;
    if (check_only && (planned || dry) && !live)
        printf("lordos-auto: not the live system, so install-run's dry run of the plan is left out\n");
    else if (planned || dry) {
        size_t jl = 0;
        char *json = plan_json(&c, &pf, fs, fe, 1, &jl);
        if (!json) return fail("out of memory");
        printf("lordos-auto: dry run: what install-run would write\n");
        last_kind[0] = 0;
        install_act_run(&req, json, jl);
        explicit_bzero(json, jl);
        free(json);
        if (strcmp(last_kind, "OK")) {
            explicit_bzero(&c.password_hash, sizeof c.password_hash);
            if (strstr(last_line, "install.appleEfiNotAcknowledged")) return t1_stop(c.disk);
            return fail("install-run refused the plan: %s", last_line);
        }
        if (check_only || dry) {
            explicit_bzero(&c.password_hash, sizeof c.password_hash);
            FILE *f = fopen(RESULT, "w");
            if (f) { fprintf(f, "DRYRUN %s\n", last_line); fclose(f); }
            printf("lordos-auto: %s OK (%s), nothing installed\n", check_only ? "CHECK" : "DRY RUN", last_line);
            if (check_only || !strcmp(c.after, "stay")) return 0;
            return restart(c.after);
        }
    }
    if (check_only) { printf("lordos-auto: CHECK OK, nothing installed\n"); return 0; }

    {
        size_t jl = 0;
        char *json = plan_json(&c, &pf, fs, fe, 0, &jl);
        if (!json) return fail("out of memory");
        printf("lordos-auto: installing; this takes a few minutes\n");
        if (c.test_fail[0])         /* armed only now: the dry run above ran without it */
            for (int k = 0; fail_points[k]; k++) if (!strcmp(fail_points[k], c.test_fail)) fail_at = k;
        last_kind[0] = 0;
        install_act_run(&req, json, jl);
        explicit_bzero(json, jl);
        free(json);
    }
    explicit_bzero(&c.password_hash, sizeof c.password_hash);

    int ok = !strcmp(last_kind, "OK");
    FILE *f = fopen(RESULT, "w");
    if (f) { fprintf(f, "%s %s\n", ok ? "DONE" : "FAILED", last_line); fclose(f); }
    if (!ok) { printf("lordos-auto: FAILED %s\n", last_line); return 1; }
    printf("lordos-auto: DONE, LordOS is installed on /dev/%s\n", c.disk);
    sync();
    if (!strcmp(c.after, "stay")) return 0;
    return restart(c.after);
}
#endif
