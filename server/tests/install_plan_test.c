/* install_plan_test.c — install-run's plan parser: what must never become an erase by accident. It
 * includes install.c for the static parse_plan; the helper is stubbed, nothing here runs a program. */
/* what validate() and install-disks see of the disk, made up (t1_disk); everything else is the real code */
#define fp_probe  test_fp_probe
#define mpp_probe test_mpp_probe
#define mpp_check test_mpp_check
#define TARGET "build/plan-target"        /* the new system the boot step writes to (boot_steps) */
#include "install/install.c"
#undef fp_probe
#undef mpp_probe
#undef mpp_check
#include "fake_dmi.h"

static MppProbe t1_disk;
void test_fp_probe(const char *disk, FpProbe *p) { (void)disk; *p = t1_disk.fp; }
void test_mpp_probe(const char *disk, MppProbe *p) { (void)disk; *p = t1_disk; p->facts.table = &p->fp.table; }
const char *test_mpp_check(const char *disk, const char *tag, MpPlan *pl, MppProbe *p) {
    test_mpp_probe(disk, p);
    return strcmp(tag, p->tag) ? "install.manual.diskChanged" : mp_decide(&p->facts, pl);
}

#include <stdarg.h>
/* every line an action says, for the dry run's golden lists */
static char said[16384];
void admin_say(const char *kind, const char *fmt, ...) {
    size_t l = strlen(said);
    if (l + 600 > sizeof said) return;
    l += (size_t)snprintf(said + l, sizeof said - l, "%s ", kind);
    va_list ap;
    va_start(ap, fmt);
    l += (size_t)vsnprintf(said + l, sizeof said - l, fmt, ap);
    va_end(ap);
    snprintf(said + l, sizeof said - l, "\n");
}
/* the programs the boot step runs, one per line ("T:" inside the new system), with what grub-install leaves behind for the
 * steps after it. Every program fails while ran_on is 0 */
static char ran[8192];
static int ran_on;
static const char *ran_fail;             /* the one that fails */
static size_t ran_grub;                  /* the size of the GRUB grub-install makes; 0: a few bytes */
static void put_file(const char *path, const char *text, size_t size) {
    char dir[600];
    snprintf(dir, sizeof dir, "%s", path);
    for (char *q = dir; (q = strchr(q, '/')); q++) { *q = 0; mkdir(dir, 0755); *q = '/'; }
    FILE *f = fopen(path, "w");
    if (!f) { perror(path); return; }
    fputs(text, f);
    if (size && ftruncate(fileno(f), (off_t)size)) perror(path);
    fclose(f);
}
int admin_run(const char *const argv[]) {
    if (!ran_on) return 1;
    size_t l = strlen(ran), at = l;
    int i = 0;
    if (argv[1] && !strcmp(argv[0], "/usr/sbin/chroot")) { i = 2; l += (size_t)snprintf(ran + l, sizeof ran - l, "T:"); }
    for (; argv[i] && l < sizeof ran - 300; i++) l += (size_t)snprintf(ran + l, sizeof ran - l, "%s%s", l > at + 2 ? " " : "", argv[i]);
    snprintf(ran + l, sizeof ran - l, "\n");
    if (ran_fail && strstr(ran + at, ran_fail)) return 1;
    if (strstr(ran + at, "--bootloader-id=LordOS")) {
        char p[600];
        snprintf(p, sizeof p, TARGET "/boot/efi/EFI/LordOS/%s", strstr(ran + at, "--target=i386-efi") ? "grubia32.efi" : GRUB_EFI_FILE);
        put_file(p, "GRUB of this install", ran_grub);
    }
    if (strstr(ran + at, "debconf-set-selections")) {       /* the answers, in the list too */
        FILE *f = fopen(TARGET "/run/lordos-grub-meta.seed", "r");
        size_t n = strlen(ran);
        if (f) { n += fread(ran + n, 1, sizeof ran - n - 1, f); fclose(f); }
        ran[n] = 0;
    }
    return 0;
}
int admin_run_capture(const char *const argv[], char *out, size_t cap) { (void)argv; (void)cap; out[0] = 0; return 1; }

static int fails, checks;
#define T(c) do { checks++; if (!(c)) { fails++; printf("FAILED line %d: %s\n", __LINE__, #c); } } while (0)

/* ---- the boot loader's step on UEFI (efi_boot): the very commands, on a 64-bit EFI and on a 32-bit one ---- */
static int holds(const char *path, const char *text) {
    char b[100] = "", p[600];
    snprintf(p, sizeof p, TARGET "/boot/efi/%s", path);
    FILE *f = fopen(p, "r");
    if (!f) return text == NULL;
    size_t n = fread(b, 1, sizeof b - 1, f);
    fclose(f);
    b[n] = 0;
    return text && !strcmp(b, text);
}
static void set_firmware(const char *root, const char *size) {
    char p[600];
    snprintf(p, sizeof p, "%s/sys/firmware/efi/fw_platform_size", root);
    put_file(p, size, 0);
}

enum { ERASE, FREE, MANUAL, MANUAL_FORMAT };
enum { NO_BOOT, OTHERS, OURS_OLD, OURS_64 };       /* EFI/BOOT before: none, another system's, an earlier LordOS's copy */
static void boot_steps(void) {
    static const struct { int is32, how, boot, huge; const char *fail, *err; int in_boot; } c[] = {
        /* a 64-bit EFI, as always: an entry that can't be written ends the install, whatever is in EFI/BOOT */
        { 0, ERASE, NO_BOOT, 0, NULL, NULL, 0 }, { 0, FREE, NO_BOOT, 0, NULL, NULL, 1 }, { 0, FREE, OTHERS, 0, NULL, NULL, 0 },
        { 0, MANUAL, NO_BOOT, 0, NULL, NULL, 1 }, { 0, MANUAL, OURS_64, 0, NULL, NULL, 0 }, { 0, MANUAL_FORMAT, NO_BOOT, 0, NULL, NULL, 0 },
        { 0, FREE, NO_BOOT, 1, NULL, NULL, 0 },
        { 0, FREE, NO_BOOT, 0, "efibootmgr", "install.free.bootEntryFailed", 1 }, { 0, FREE, OTHERS, 0, "efibootmgr", "install.free.bootEntryFailed", 0 },
        { 0, MANUAL, OURS_64, 0, "efibootmgr", "install.free.bootEntryFailed", 0 }, { 0, MANUAL_FORMAT, NO_BOOT, 0, "efibootmgr", "install.free.bootEntryFailed", 0 },
        { 0, FREE, NO_BOOT, 0, "--bootloader-id", "install.grubEfiFailed", 0 }, { 0, ERASE, NO_BOOT, 0, "grub-mkconfig", "install.grubConfigFailed", 0 },
#if INSTALL_BIOS
        /* a 32-bit EFI: never an entry, so this install's GRUB is in EFI/BOOT or the install fails. Another system's there was
         * refused before (efi32_boot_check); one that came since then ends it here, untouched */
        { 1, ERASE, NO_BOOT, 0, NULL, NULL, 0 }, { 1, FREE, NO_BOOT, 0, NULL, NULL, 1 }, { 1, MANUAL, NO_BOOT, 0, NULL, NULL, 1 },
        { 1, FREE, OTHERS, 0, NULL, "install.efi32CopyFailed", 0 }, { 1, MANUAL, OURS_OLD, 0, NULL, NULL, 1 },
        { 1, MANUAL, OURS_64, 0, NULL, "install.efi32CopyFailed", 0 }, { 1, MANUAL_FORMAT, NO_BOOT, 0, NULL, NULL, 0 },
        { 1, FREE, NO_BOOT, 1, NULL, "install.efi32CopyFailed", 0 }, { 1, MANUAL, OURS_OLD, 1, NULL, "install.efi32CopyFailed", 0 },
        { 1, FREE, NO_BOOT, 0, "efibootmgr", NULL, 1 }, { 1, MANUAL_FORMAT, NO_BOOT, 0, "efibootmgr", NULL, 0 },
        { 1, FREE, NO_BOOT, 0, "ia32-bin", "install.grubEfiFailed", 0 }, { 1, FREE, NO_BOOT, 0, "grub-mkconfig", "install.grubConfigFailed", 1 },
#endif
    };
    char froot[] = "/tmp/lordos-fw-XXXXXX", cmd[200];
    T(mkdtemp(froot) != NULL);
    fw_root = froot;
    fp_test_uefi = 1;
    ran_on = 1;
    for (size_t i = 0; i < sizeof c / sizeof *c; i++) {
        const int is32 = c[i].is32, shared = c[i].how != ERASE, formatted = c[i].how == MANUAL_FORMAT;
        const char *target = is32 ? "--target=i386-efi" : GRUB_EFI_TARGET, *file = is32 ? "grubia32.efi" : GRUB_EFI_FILE;
        const char *pkg = is32 ? "grub-efi-ia32" : grubmeta_pkg(1), *loader = is32 ? "EFI/BOOT/BOOTIA32.EFI" : "EFI/BOOT/" EFIFB_LOADER;
        T(system("rm -rf " TARGET) == 0);
        set_firmware(froot, is32 ? "32\n" : "64\n");
        T(is_efi32() == is32 && grub_meta_efi() == (is32 ? 32 : 1));
        static const char *const deb[] = { "grub-efi-amd64", "grub-efi-arm64", "grub-efi-ia32", "grub-efi-ia32-bin", "grub-efi-ia32-unsigned", "grub-pc" };
        char f[600];
        for (int k = 0; k < 6; k++) { snprintf(f, sizeof f, TARGET GRUBMETA_DEB_DIR "/%s_1_amd64.deb", deb[k]); put_file(f, "deb", 0); }
        mkdir(TARGET "/run", 0755);
        put_file(TARGET "/boot/efi/EFI/APPLE/keep", "Apple's", 0);
        if (c[i].boot == OTHERS) { snprintf(f, sizeof f, TARGET "/boot/efi/%s", loader); put_file(f, "another system's", 0); }
        if (c[i].boot == OURS_OLD || c[i].boot == OURS_64) {
            const char *src = c[i].boot == OURS_OLD ? EFIFB_SOURCE_IA32 : EFIFB_SOURCE;
            snprintf(f, sizeof f, TARGET "/boot/efi/%s", src);
            put_file(f, "GRUB of an earlier LordOS", 0);
            T(efifb_write(TARGET "/boot/efi", src) == 0);
        }
        memset(&undo, 0, sizeof undo);
        memset(&mres, 0, sizeof mres);
        undo.esp_num = 1; mres.esp_num = 4; mres.esp_formatted = formatted;
        undo_fallback = 0;
        ran[0] = said[0] = 0;
        ran_fail = c[i].fail;
        ran_grub = c[i].huge ? 65u << 20 : 0;          /* over what efifallback.c copies: a copy that fails */
        const char *err = efi_boot("sda", c[i].how == FREE, c[i].how >= MANUAL);

        char want[4096] = "", num[8], bios[80] = "";
        size_t w = 0;
#define W(...) (w += (size_t)snprintf(want + w, sizeof want - w, __VA_ARGS__))
        snprintf(num, sizeof num, "%d", c[i].how == FREE ? 1 : 4);
        if (INSTALL_BIOS) snprintf(bios, sizeof bios, "T:/usr/sbin/grub-install --target=i386-pc /dev/sda\n");
        if (is32) W("T:/usr/bin/env DEBIAN_FRONTEND=noninteractive /usr/bin/dpkg --install " GRUBMETA_DEB_DIR "/grub-efi-ia32-unsigned_1_amd64.deb " GRUBMETA_DEB_DIR "/grub-efi-ia32-bin_1_amd64.deb\n");
        if (shared) W("T:/usr/sbin/grub-install %s --efi-directory=/boot/efi --bootloader-id=LordOS --no-nvram\n", target);
        if (!shared || formatted) W("T:/usr/sbin/grub-install %s --efi-directory=/boot/efi --removable --no-nvram\n", target);
        if (!shared) W("%s", bios);
        W("T:/usr/sbin/grub-mkconfig -o /boot/grub/grub.cfg\n");
        if (shared && !is32) W("/usr/bin/efibootmgr -q -c -d /dev/sda -p %s -L LordOS -l \\EFI\\LordOS\\%s\n", num, file);
        const int removable = !shared || formatted;
        W("T:/usr/bin/debconf-set-selections /run/lordos-grub-meta.seed\n%s grub2/update_nvram boolean false\n%s grub2/force_efi_extra_removable boolean %s\n", pkg, pkg, removable ? "true" : "false");
        W("T:/usr/bin/env DEBIAN_FRONTEND=noninteractive DEBCONF_NONINTERACTIVE_SEEN=true UCF_FORCE_CONFFOLD=1 /usr/bin/dpkg --force-confdef --force-confold --install " GRUBMETA_DEB_DIR "/%s_1_amd64.deb\n", pkg);
        /* the same list to the end, or up to the step that ended the install */
        char *stop = c[i].err ? strstr(want, c[i].fail ? c[i].fail : "grub-mkconfig") : NULL;
        if (stop) *(strchr(stop, '\n') + 1) = 0;
        T(!strcmp(ran, want));
        if (strcmp(ran, want)) printf("  case %zu ran:\n%s  wanted:\n%s", i, ran, want);
        T(c[i].err ? err && !strcmp(err, c[i].err) : !err);
        if (c[i].err ? !err || strcmp(err, c[i].err) : !!err) printf("  case %zu: %s\n", i, err ? err : "done");
        T(!is32 || !strstr(ran, "efibootmgr"));
        T(holds("EFI/APPLE/keep", "Apple's"));
        T(!c[i].in_boot || holds(loader, "GRUB of this install"));
        T(c[i].boot != OTHERS || (holds(loader, "another system's") && holds("EFI/BOOT/LORDOS.TXT", NULL)));
        T(c[i].boot != OURS_64 || holds("EFI/BOOT/" EFIFB_LOADER, "GRUB of an earlier LordOS"));     /* the package engine's, or none of this EFI's */
        T(c[i].boot != NO_BOOT || c[i].in_boot || holds(loader, NULL));
        T(undo_fallback == (c[i].err && c[i].in_boot));                   /* a failed install takes back only what it wrote */
    }
    /* started through Legacy BIOS, whatever that file says: both boot loaders, and grub-pc (which this disk has no lasting
     * name for, so it is only a warning) */
    fp_test_uefi = -1; ran_fail = NULL; ran_grub = 0;
    set_firmware(froot, "32\n");
    ran[0] = said[0] = 0;
    T(!efi_boot("nodisk9", 0, 0) && (!INSTALL_BIOS || strstr(said, "install.grubMetaWarning package=grub-pc")) && !strstr(said, "efi32"));
    T(!strcmp(ran, "T:/usr/sbin/grub-install " GRUB_EFI_TARGET " --efi-directory=/boot/efi --removable --no-nvram\n"
                   "T:/usr/sbin/grub-install --target=i386-pc /dev/nodisk9\nT:/usr/sbin/grub-mkconfig -o /boot/grub/grub.cfg\n") || !INSTALL_BIOS);
    ran_on = 0; ran_fail = NULL; ran_grub = 0; fw_root = NULL; fp_test_uefi = 0; undo_fallback = 0;
    memset(&mres, 0, sizeof mres);
    memset(&undo, 0, sizeof undo);
    snprintf(cmd, sizeof cmd, "rm -rf " TARGET " '%s'", froot);
    T(system(cmd) == 0);
}

int main(void) {
    static Plan p;
    boot_steps();
    /* the wizard's two plans */
    T(parse_plan("{\"mode\":\"erase\",\"disk\":\"sda\",\"swap\":2048}", &p) == 0 && fsp_mode(p.mode) == 0 && !strcmp(p.disk, "sda") && p.swap == 2048);
    T(parse_plan("{\"mode\":\"free\",\"disk\":\"sda\",\"freeStart\":41943040,\"freeEnd\":209713151}", &p) == 0 && fsp_mode(p.mode) == 1);
    T(p.free_start == 41943040 && p.free_end == 209713151);
    /* above 2^53 a number from JavaScript would be wrong anyway; here it is exact */
    T(parse_plan("{\"freeStart\":281474976710655}", &p) == 0 && p.free_start == 281474976710655ull);
    /* the old plan, without a mode, is an erase as it always was */
    T(parse_plan("{\"disk\":\"sda\"}", &p) == 0 && fsp_mode(p.mode) == 0);

    /* a mode that isn't a plain string doesn't fall through to erase: the plan is refused */
    T(parse_plan("{\"mode\":1,\"disk\":\"sda\"}", &p) != 0);
    T(parse_plan("{\"mode\":true,\"disk\":\"sda\"}", &p) != 0);
    T(parse_plan("{\"mode\":null,\"disk\":\"sda\"}", &p) != 0);
    T(parse_plan("{\"mode\":{},\"disk\":\"sda\"}", &p) != 0);
    T(parse_plan("{\"mode\":[\"free\"],\"disk\":\"sda\"}", &p) != 0);
    T(parse_plan("{\"mo\\u0064e\":1}", &p) != 0);
    T(parse_plan("{\"mode\":\"free\",\"mode\":\"erase\"}", &p) != 0);
    T(parse_plan("{\"mode\":\"erase\",\"mode\":\"free\"}", &p) != 0);
    T(parse_plan("{\"mode\":\"a-mode-much-too-long-for-its-field\"}", &p) != 0);
    /* an unknown mode parses and validate() refuses it first of all, before looking at any disk */
    T(parse_plan("{\"mode\":\"FREE\",\"disk\":\"sda\"}", &p) == 0);
    T(!strcmp(validate(&p), "install.badMode"));
    /* install-account is not a mode: on its own action it never reaches a disk, and here it is refused */
    T(parse_plan("{\"mode\":\"account\",\"disk\":\"sda\"}", &p) == 0);
    T(!strcmp(validate(&p), "install.badMode"));
    /* outside the OVA's first boot the action does nothing (no such marker on a test machine) */
    T(!is_first_account());
    /* bad region numbers */
    T(parse_plan("{\"mode\":\"free\",\"freeStart\":-5}", &p) != 0);
    T(parse_plan("{\"mode\":\"free\",\"freeEnd\":99999999999999999999999}", &p) != 0);

    /* the unattended install's fields: refused from the interface, taken only with install_set_unattended */
    static const char *hash = "$6$saltsalt$CnZ0Yx4vF1lW2bq8Qm1sT2uPq7mO0wQ2B6X1y9pC1hW3s5lKj8Gm0uTn2aY4eRz6iV8bN1cD3fH5jL7nP9rS0tU";
    T(parse_plan("{\"disk\":\"sda\",\"passwordHash\":\"$y$j9T$abc$def\"}", &p) != 0);
    T(parse_plan("{\"disk\":\"sda\",\"sshKey\":\"ssh-ed25519 AAAA\"}", &p) != 0);
    T(parse_plan("{\"disk\":\"sda\",\"autologin\":true}", &p) != 0);
    T(parse_plan("{\"disk\":\"sda\",\"autologin\":false}", &p) != 0);
    install_set_unattended(1);
    T(parse_plan("{\"disk\":\"sda\",\"autologin\":true}", &p) == 0 && p.autologin == 1);
    T(parse_plan("{\"disk\":\"sda\",\"autologin\":false}", &p) == 0 && p.autologin == 0);
    install_set_unattended(0);
    /* hashes: yescrypt or SHA-512 that crypt accepts; nothing else */
    T(install_hash_ok(hash));
    T(!install_hash_ok("plain-password-not-a-hash"));
    T(!install_hash_ok("$1$md5salt$abcdefghijklmnopqrstuv"));
    T(!install_hash_ok("$6$salt$with:colon:inside:xxxxxxxxxxxxxxxxxxx"));
    T(!install_hash_ok("$6$salt$with\nnewline-xxxxxxxxxxxxxxxxxxxx"));
    T(!install_hash_ok("!$6$locked$xxxxxxxxxxxxxxxxxxxxxxxx"));
    T(!install_hash_ok(""));
    /* SSH keys: one plain public key line */
    T(install_ssh_key_ok("ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIGq7yT1pM4xK0bZ9w2vQe8Lh3sN5uR6tY7iO8pA9sD0f maintainer@lordos"));
    T(install_ssh_key_ok("ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIGq7yT1pM4xK0bZ9w2vQe8Lh3sN5uR6tY7iO8pA9sD0f"));
    T(!install_ssh_key_ok("command=\"rm -rf /\" ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIGq7yT1pM4xK0bZ9w2vQe8Lh3sN5"));
    T(!install_ssh_key_ok("ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIGq7yT1pM4xK0bZ9w2vQe8Lh3sN5uR6t\nssh-rsa AAAAB3NzaC1yc2EAAAADAQABAAABAQ"));
    T(!install_ssh_key_ok("ssh-dss AAAAB3NzaC1kc3MAAACBAP1/U4EddRIpUt9KnC7s5Of2EbdSPO9EAMMeP4C2USZpRV1AIlH7WT2NWPq/xfW6M"));
    T(!install_ssh_key_ok("ssh-ed25519 short"));

    /* mode manual: its fields reach manual.c as they were sent, and malformed ones refuse the plan */
    static MpPlan m;
    T(parse_plan("{\"mode\":\"manual\",\"disk\":\"sda\",\"tableTag\":\"00112233445566778899aabbccddeeff-deadbeef\",\"delete\":\"3\","
                 "\"create\":\"root:41943040:83886079\",\"homePart\":2,\"homeFormat\":false,\"espPart\":1,\"espFormat\":true,\"swapPart\":5,\"swap\":0}", &p) == 0);
    T(fsp_mode(p.mode) == 2 && !strcmp(p.table_tag, "00112233445566778899aabbccddeeff-deadbeef") && !strcmp(p.del, "3"));
    T(p.part[MP_HOME] == 2 && !p.home_format && p.part[MP_ESP] == 1 && p.esp_format && p.part[MP_SWAP] == 5 && p.part[MP_ROOT] == 0);
    T(manual_plan(&p, &m) == 0 && m.ndel == 1 && m.del[0] == 3 && m.nadd == 1 && m.add[0].role == MP_ROOT && m.part[MP_HOME] == 2 && m.esp_format);
    T(parse_plan("{\"mode\":\"manual\",\"rootPart\":-1}", &p) == 0 && manual_plan(&p, &m) != 0);
    T(parse_plan("{\"mode\":\"manual\",\"rootPart\":129}", &p) == 0 && manual_plan(&p, &m) != 0);
    T(parse_plan("{\"mode\":\"manual\",\"delete\":\"3,3\"}", &p) == 0 && manual_plan(&p, &m) != 0);
    T(parse_plan("{\"mode\":\"manual\",\"create\":\"root:1:2,root:3:4\"}", &p) == 0 && manual_plan(&p, &m) != 0);
    T(parse_plan("{\"mode\":\"manual\",\"create\":\"bogus:1:2\"}", &p) == 0 && manual_plan(&p, &m) != 0);
    /* a list too long for its field refuses the plan instead of being cut */
    { static char big[1300]; strcpy(big, "{\"mode\":\"manual\",\"delete\":\""); size_t l = strlen(big);
      while (l < sizeof big - 8) { memcpy(big + l, "1,", 2); l += 2; } strcpy(big + l, "1\"}");
      T(parse_plan(big, &p) != 0); }
    /* it is refused like any other plan when the disk isn't listed */
    T(parse_plan("{\"mode\":\"manual\",\"disk\":\"zzz9\",\"rootPart\":4,\"espPart\":1}", &p) == 0 && !strcmp(validate(&p), "install.diskNotListed"));

    /* ---- advanced install (contract.md): boot, dryRun, acks, typed, the new roles and fs ---- */
    T(parse_plan("{\"mode\":\"manual\",\"boot\":\"bios\",\"dryRun\":true,\"acks\":[\"W1\",\"W3\"],\"typed\":{\"sda3\":\"sda3\",\"sda4\":\"sdaX\"},"
                 "\"varPart\":6,\"varlibPart\":7,\"varlogPart\":8,\"srvPart\":9,\"optPart\":10,\"bootPart\":11,\"fs\":\"root:ext4,var:xfs\"}", &p) == 0);
    T(!strcmp(p.boot, "bios") && p.dry_run == 1 && !strcmp(p.acks, "W1,W3") && p.nacks == 2 && p.ntyped == 2);
    T(!strcmp(p.typed[0].part, "sda3") && !strcmp(p.typed[1].typed, "sdaX"));
    T(p.part[MP_VAR] == 6 && p.part[MP_VARLIB] == 7 && p.part[MP_VARLOG] == 8 && p.part[MP_SRV] == 9 && p.part[MP_OPT] == 10 && p.part[MP_BOOT] == 11);
    T(manual_plan(&p, &m) == 0 && m.fs[MP_VAR] == MP_FS_XFS && m.part[MP_BOOT] == 11);
    T(parse_plan("{\"acks\":[]}", &p) == 0 && !p.acks[0] && p.nacks == 0);
    T(parse_plan("{\"dryRun\":false}", &p) == 0 && p.dry_run == 0);
    /* acks: only W1..W4, once each, at most four, strings only, the key once */
    const char *bad_acks[] = { "[\"W5\"]", "[\"W0\"]", "[\"w1\"]", "[\"W1\",\"W1\"]", "[1]", "[\"W1\",]", "[,\"W1\"]", "[\"W1\" \"W2\"]",
                               "[\"W11\"]", "[[\"W1\"]]", "[\"W1\"", "[\"bitlocker\"]", NULL };
    for (int i = 0; bad_acks[i]; i++) { char js[128]; snprintf(js, sizeof js, "{\"acks\":%s}", bad_acks[i]); T(parse_plan(js, &p) != 0); }
    T(parse_plan("{\"acks\":[\"W1\"],\"acks\":[\"W2\"]}", &p) != 0);
    T(parse_plan("{\"acks\":[\"W1\",\"W2\",\"W3\",\"W4\"]}", &p) == 0 && !strcmp(p.acks, "W1,W2,W3,W4"));
    /* any other key may not carry an array or an object */
    T(parse_plan("{\"disk\":[\"sda\"]}", &p) != 0);
    T(parse_plan("{\"create\":{\"root\":1}}", &p) != 0);
    T(parse_plan("{\"typed\":[\"sda3\"]}", &p) != 0);
    T(parse_plan("{\"typed\":{\"sda3\":3}}", &p) != 0);
    T(parse_plan("{\"typed\":{\"sda3\":{}}}", &p) != 0);
    T(parse_plan("{\"typed\":{\"sda3\":\"a\",\"sda3\":\"b\"}}", &p) != 0);
    T(parse_plan("{\"typed\":{\"sda3\":\"sda3\"},\"typed\":{}}", &p) != 0);
    /* biosPart is never taken: the bios_grub partition is found on the disk */
    T(parse_plan("{\"mode\":\"manual\",\"biosPart\":1}", &p) == 0 && manual_plan(&p, &m) != 0);
    T(parse_plan("{\"mode\":\"manual\",\"fs\":\"root:ntfs\"}", &p) == 0 && manual_plan(&p, &m) != 0);
    /* boot: required in free and manual, and the live firmware's */
    T(parse_plan("{\"mode\":\"manual\"}", &p) == 0 && !strcmp(boot_check(&p, 1), "install.badPlan"));
    T(parse_plan("{\"mode\":\"free\"}", &p) == 0 && !strcmp(boot_check(&p, 0), "install.badPlan"));
    T(parse_plan("{\"mode\":\"erase\"}", &p) == 0 && boot_check(&p, 0) == NULL);
    install_set_unattended(1);
    T(parse_plan("{\"mode\":\"free\"}", &p) == 0 && boot_check(&p, 0) == NULL);           /* lord-autoinstall may leave it out */
    T(parse_plan("{\"mode\":\"free\",\"boot\":\"uefi\"}", &p) == 0 && !strcmp(boot_check(&p, 0), "install.bootMismatch"));
    install_set_unattended(0);
    T(parse_plan("{\"mode\":\"manual\",\"boot\":\"bios\"}", &p) == 0 && boot_check(&p, 0) == NULL && !strcmp(boot_check(&p, 1), "install.bootMismatch"));
    T(parse_plan("{\"mode\":\"free\",\"boot\":\"uefi\"}", &p) == 0 && boot_check(&p, 1) == NULL && !strcmp(boot_check(&p, 0), "install.bootMismatch"));
    T(parse_plan("{\"mode\":\"erase\",\"boot\":\"uefi\"}", &p) == 0 && !strcmp(boot_check(&p, 0), "install.bootMismatch"));
    T(parse_plan("{\"mode\":\"manual\",\"boot\":\"BIOS\"}", &p) == 0 && !strcmp(boot_check(&p, 0), "install.badPlan"));
    T(parse_plan("{\"mode\":\"manual\",\"boot\":\"legacy\"}", &p) == 0 && !strcmp(boot_check(&p, 0), "install.badPlan"));
    /* typed: exactly the erased partitions, each with its own name */
    { static MpPlan d;
      memset(&d, 0, sizeof d);
      d.del[0] = 3; d.ndel = 1;
      d.slot[MP_ROOT].num = 6; d.slot[MP_ROOT].is_new = 1; d.slot[MP_ROOT].format = 1;
      d.slot[MP_SWAP].num = 4; d.slot[MP_SWAP].format = 1;
      d.slot[MP_HOME].num = 5;                          /* kept */
      T(parse_plan("{\"disk\":\"sda\",\"typed\":{\"sda3\":\"sda3\",\"sda4\":\"sda4\"}}", &p) == 0 && typed_check(&p, &d) == NULL);
      T(parse_plan("{\"disk\":\"sda\",\"typed\":{\"sda4\":\"sda4\",\"sda3\":\"sda3\"}}", &p) == 0 && typed_check(&p, &d) == NULL);
      T(parse_plan("{\"disk\":\"sda\",\"typed\":{\"sda3\":\"sda3\"}}", &p) == 0 && !strcmp(typed_check(&p, &d), "install.typedMismatch"));
      T(parse_plan("{\"disk\":\"sda\",\"typed\":{\"sda3\":\"sda3\",\"sda4\":\"sda 4\"}}", &p) == 0 && !strcmp(typed_check(&p, &d), "install.typedMismatch"));
      T(parse_plan("{\"disk\":\"sda\",\"typed\":{\"sda3\":\"SDA3\",\"sda4\":\"sda4\"}}", &p) == 0 && !strcmp(typed_check(&p, &d), "install.typedMismatch"));
      T(parse_plan("{\"disk\":\"sda\",\"typed\":{\"sda3\":\"sda3\",\"sda5\":\"sda5\"}}", &p) == 0 && !strcmp(typed_check(&p, &d), "install.typedMismatch"));
      T(parse_plan("{\"disk\":\"sda\",\"typed\":{\"sda3\":\"sda3\",\"sda4\":\"sda4\",\"sda5\":\"sda5\"}}", &p) == 0 && !strcmp(typed_check(&p, &d), "install.typedMismatch"));
      T(parse_plan("{\"disk\":\"sda\"}", &p) == 0 && !strcmp(typed_check(&p, &d), "install.typedMismatch"));
      /* nvme names */
      memset(&d, 0, sizeof d); d.slot[MP_ROOT].num = 3; d.slot[MP_ROOT].format = 1;
      T(parse_plan("{\"disk\":\"nvme0n1\",\"typed\":{\"nvme0n1p3\":\"nvme0n1p3\"}}", &p) == 0 && typed_check(&p, &d) == NULL);
      T(parse_plan("{\"disk\":\"nvme0n1\",\"typed\":{\"nvme0n13\":\"nvme0n13\"}}", &p) == 0 && typed_check(&p, &d) != NULL);
      /* a plan that erases nothing needs nothing typed, and gets nothing extra */
      memset(&d, 0, sizeof d); d.slot[MP_ROOT].num = 6; d.slot[MP_ROOT].is_new = 1; d.slot[MP_ROOT].format = 1;
      T(parse_plan("{\"disk\":\"sda\"}", &p) == 0 && typed_check(&p, &d) == NULL);
      T(parse_plan("{\"disk\":\"sda\",\"typed\":{\"sda2\":\"sda2\"}}", &p) == 0 && typed_check(&p, &d) != NULL); }
    /* ---- a MacBook Pro with a T1 chip (t1mac.h): erasing its EFI partition needs its own acknowledgement ---- */
    { static const char *const yes[] = { "MacBookPro13,2\n", "MacBookPro13,3\n", "MacBookPro14,2\n", "MacBookPro14,3\n", "MacBookPro14,3", NULL };
      static const char *const no[] = { "MacBookPro13,1\n", "MacBookPro14,1\n", "MacBookPro15,1\n", "MacBookPro13,20\n", "MacBookPro13,2 \n", " MacBookPro13,2\n",
                                        "macbookpro13,2\n", "MacBookPro13,2\n\n", "MacBookPro13", "iMac18,3\n", "\n", "", NULL };
      for (int i = 0; yes[i]; i++) T(t1mac(fake_dmi("Apple Inc.\n", yes[i])) == 1);
      for (int i = 0; no[i]; i++) T(t1mac(fake_dmi("Apple Inc.\n", no[i])) == 0);
      T(t1mac(fake_dmi("QEMU\n", "MacBookPro13,2\n")) == 0);
      T(t1mac(fake_dmi("Apple Inc. \n", "MacBookPro13,2\n")) == 0);
      T(t1mac(fake_dmi("Apple\n", "MacBookPro13,2\n")) == 0);
      T(t1mac(fake_dmi(NULL, "MacBookPro13,2\n")) == 0);
      T(t1mac(fake_dmi("Apple Inc.\n", NULL)) == 0);
      fake_dmi(NULL, NULL);
      T(t1mac("/nonexistent") == 0);
      /* the field: true or false, once, nothing else */
      T(parse_plan("{\"disk\":\"sda\"}", &p) == 0 && p.erase_apple_efi == -1);
      T(parse_plan("{\"eraseAppleEfi\":true,\"disk\":\"sda\"}", &p) == 0 && p.erase_apple_efi == 1 && !strcmp(p.disk, "sda"));
      T(parse_plan("{\"eraseAppleEfi\":false}", &p) == 0 && p.erase_apple_efi == 0);
      static const char *const bad[] = { "null", "1", "\"true\"", "[\"W1\"]", "{}", "{\"sda1\":\"sda1\"}", "true,\"eraseAppleEfi\":true", "false,\"eraseAppleEfi\":true", NULL };
      for (int i = 0; bad[i]; i++) { char js[128]; snprintf(js, sizeof js, "{\"eraseAppleEfi\":%s}", bad[i]); T(parse_plan(js, &p) != 0); }
      /* the plans: 1 the EFI partition, 2 and 3 others, 4 a second EFI partition */
      static FspTable t;
      static MpPlan keep, del, fmt, other, second;
      t.n = 4;
      for (int i = 0; i < 4; i++) t.p[i] = (FspPart){ (unsigned)i + 1, 2048ull * (unsigned)(i + 1), 2048ull * (unsigned)(i + 2) - 1, i == 0 || i == 3, 0 };
      keep.slot[MP_ROOT].num = 2; keep.slot[MP_ROOT].format = 1; keep.slot[MP_ESP].num = 1;
      del = keep; del.del[0] = 3; del.del[1] = 1; del.ndel = 2; del.slot[MP_ESP].num = 1; del.slot[MP_ESP].is_new = 1; del.slot[MP_ESP].format = 1;
      fmt = keep; fmt.slot[MP_ESP].format = 1;
      other = keep; other.del[0] = 3; other.ndel = 1;
      second = keep; second.del[0] = 4; second.ndel = 1;
      static const struct { const char *mode; const MpPlan *m; int asks; } c[] = {
          { "erase", &keep, 1 }, { "", &keep, 1 }, { "free", &del, 0 }, { "manual", &keep, 0 }, { "manual", &other, 0 },
          { "manual", &del, 1 }, { "manual", &fmt, 1 }, { "manual", &second, 1 },
      };
      for (size_t i = 0; i < sizeof c / sizeof *c; i++)
          for (int a = -1; a <= 1; a++) {
              memset(&p, 0, sizeof p);
              snprintf(p.mode, sizeof p.mode, "%s", c[i].mode);
              p.erase_apple_efi = a;
              const char *w = apple_efi_check(&p, 1, c[i].m, &t);
              T(c[i].asks && a != 1 ? w && !strcmp(w, "install.appleEfiNotAcknowledged") : w == NULL);
              /* any other computer: never asked for, and an acknowledgement nobody was shown is a wrong plan */
              w = apple_efi_check(&p, 0, c[i].m, &t);
              T(a == 1 ? w && !strcmp(w, "install.badPlan") : w == NULL);
          }
    }

    /* the same, with whole plans through mp_decide: 1 a T1 Mac's EFI partition (300 MiB), 2 its system, 3 a second EFI partition */
    { static FspTable t;
      static MpFacts f;
      static MpPlan m;
      const uint64_t M = 2048, G = 2097152;
      t.lsec = 512; t.max_entries = 128; t.total = 256 * G; t.first = 34; t.last = t.total - 34; t.n = 3;
      t.p[0] = (FspPart){ 1, M, 301 * M - 1, 1, 0 };
      t.p[1] = (FspPart){ 2, 301 * M, 301 * M + 200 * G - 1, 0, 0 };
      t.p[2] = (FspPart){ 3, 301 * M + 200 * G, 301 * M + 220 * G - 1, 1, 0 };
      f.uefi = 1; f.boot_tool = 1; f.mbr = FSP_MBR_PROTECTIVE; f.table_ok = 1; f.table = &t; f.fs_avail = 1;
      f.esp_fat = f.esp_read = 1; f.esp_free = 64ull << 20;
      strcpy(f.fstype[2], "apfs"); strcpy(f.fstype[3], "vfat");
      char all[96];
      snprintf(all, sizeof all, "root:%llu:%llu", (unsigned long long)(301 * M), (unsigned long long)(301 * M + 200 * G - 1));
      static const struct { const char *del, *create; int root, swap, home, home_format, refused; } c[] = {
          { "2", "*", 0, 0, 0, 0, 0 },         /* everything of the other system goes, the EFI partition stays: nothing to ask */
          { "", "", 2, 0, 0, 0, 0 },           /* LordOS in the other system's partition */
          { "", "", 3, 0, 0, 0, 1 },           /* an EFI partition can't be erased by another role: only deleted, or formatted as one */
          { "", "", 2, 3, 0, 0, 1 },
          { "", "", 2, 0, 3, 1, 1 },
      };
      for (size_t i = 0; i < sizeof c / sizeof *c; i++) {
          memset(&m, 0, sizeof m);
          T(mp_parse_delete(c[i].del, &m) == 0 && mp_parse_create(*c[i].create ? all : "", &m) == 0 && mp_parse_fs("", &m) == 0);
          m.part[MP_ESP] = 1; m.part[MP_ROOT] = (unsigned)c[i].root; m.part[MP_SWAP] = (unsigned)c[i].swap; m.part[MP_HOME] = (unsigned)c[i].home;
          m.home_format = c[i].home_format;
          const char *w = mp_decide(&f, &m);
          T(c[i].refused ? w && !strcmp(w, "install.manual.espForData") : w == NULL);
          memset(&p, 0, sizeof p);
          strcpy(p.mode, "manual");
          p.erase_apple_efi = -1;
          T(c[i].refused || apple_efi_check(&p, 1, &m, &t) == NULL);
      }
    }

    /* ---- the same through validate() and install-disks, as the wizard and lord-autoinstall reach them ---- */
    if (access("/usr/share/i18n/SUPPORTED", R_OK) || access("/usr/share/zoneinfo/UTC", R_OK) || access("/usr/share/X11/xkb/symbols/us", R_OK))
        printf("install-plan-test: the T1 plans through validate() skipped: needs locales, tzdata and xkb-data\n");
    else {
      const uint64_t M = 2048, G = 2097152;
      FspTable *t = &t1_disk.fp.table;
      t->lsec = 512; t->max_entries = 128; t->total = 256 * G; t->first = 34; t->last = t->total - 34; t->n = 2;
      t->p[0] = (FspPart){ 1, M, 301 * M - 1, 1, 0 };
      t->p[1] = (FspPart){ 2, 301 * M, 301 * M + 200 * G - 1, 0, 0 };
      t1_disk.fp.esps = 1;
      t1_disk.fp.facts.mbr = FSP_MBR_PROTECTIVE;
      t1_disk.fp.choice.region.start = 301 * M + 200 * G; t1_disk.fp.choice.region.end = 301 * M + 240 * G - 1;
      MpFacts *f = &t1_disk.facts;
      f->uefi = 1; f->boot_tool = 1; f->mbr = FSP_MBR_PROTECTIVE; f->table_ok = 1; f->fs_avail = 1; f->esp_fat = f->esp_read = 1; f->esp_free = 64ull << 20;
      strcpy(f->fstype[2], "apfs");
      strcpy(t1_disk.tag, "scene");
      strcpy(test_disk.name, "t1disk0"); strcpy(test_disk.transport, "nvme"); test_disk.size = 256ull << 30;
      test_live = 1;
      fp_test_uefi = 1;
      char region[128], newroot[160];
      snprintf(region, sizeof region, "\"mode\":\"free\",\"freeStart\":%llu,\"freeEnd\":%llu", (unsigned long long)(301 * M + 200 * G), (unsigned long long)(301 * M + 240 * G - 1));
      snprintf(newroot, sizeof newroot, "\"mode\":\"manual\",\"tableTag\":\"scene\",\"create\":\"root:%llu:%llu\"", (unsigned long long)(301 * M + 200 * G), (unsigned long long)(301 * M + 240 * G - 1));
      char fmt[256], keep[256], del[320];
      snprintf(keep, sizeof keep, "%s,\"espPart\":1", newroot);
      snprintf(fmt, sizeof fmt, "%s,\"espPart\":1,\"espFormat\":true,\"typed\":{\"t1disk0p1\":\"t1disk0p1\"}", newroot);
      /* the EFI partition deleted, a new one in its place */
      snprintf(del, sizeof del, "\"mode\":\"manual\",\"tableTag\":\"scene\",\"delete\":\"1\",\"create\":\"esp:%llu:%llu,root:%llu:%llu\",\"typed\":{\"t1disk0p1\":\"t1disk0p1\"}",
               (unsigned long long)M, (unsigned long long)(301 * M - 1), (unsigned long long)(301 * M + 200 * G), (unsigned long long)(301 * M + 240 * G - 1));
      const struct { const char *plan; int asks; } c[] = { { "\"mode\":\"erase\"", 1 }, { "\"swap\":0", 1 }, { region, 0 }, { keep, 0 }, { fmt, 1 }, { del, 1 } };
      static const char *const field[] = { "", ",\"eraseAppleEfi\":false", ",\"eraseAppleEfi\":true" };
      static const struct { const char *vendor, *product; int t1; } pc[] = {
          { "Apple Inc.\n", "MacBookPro13,2\n", 1 }, { "Apple Inc.\n", "MacBookPro14,3\n", 1 },
          { "Apple Inc.\n", "MacBookPro14,1\n", 0 }, { "Apple Inc.\n", "MacBookPro15,1\n", 0 }, { "QEMU\n", "Standard PC\n", 0 },
      };
      static char disks[sizeof pc / sizeof *pc][sizeof said];
      for (size_t i = 0; i < sizeof pc / sizeof *pc; i++) {
          dmi_root = fake_dmi(pc[i].vendor, pc[i].product);
          for (size_t k = 0; k < sizeof c / sizeof *c; k++)
              for (int a = 0; a < 3; a++) {
                  char js[1024];
                  snprintf(js, sizeof js, "{%s,\"boot\":\"uefi\",\"dryRun\":true,\"disk\":\"t1disk0\",\"user\":\"ana\",\"fullname\":\"Ana\",\"hostname\":\"ana-pc\",\"lang\":\"en\","
                           "\"locale\":\"en_US.UTF-8\",\"timezone\":\"UTC\",\"kblayout\":\"us\",\"kbvariant\":\"\"%s}", c[k].plan, field[a]);
                  T(parse_plan(js, &p) == 0);
                  const char *w = validate(&p), *want = pc[i].t1 ? (c[k].asks && a != 2 ? "install.appleEfiNotAcknowledged" : NULL) : a == 2 ? "install.badPlan" : NULL;
                  T(want ? w && !strcmp(w, want) : !w);
                  if (want ? !w || strcmp(w, want) : !!w) printf("  computer %zu, plan %zu, field %d: %s\n", i, k, a, w ? w : "accepted");
              }
          said[0] = 0;
          static AdminReq rq;
          install_act_disks(&rq, "", 0);
          strcpy(disks[i], said);
          T(strstr(said, "\"name\":\"t1disk0\"") != NULL);
          T((strstr(said, ",\"appleEfi\":true,\"parts\":[") != NULL) == pc[i].t1 && (pc[i].t1 || !strstr(said, "appleEfi")));
      }
      /* on any other computer the disk is told exactly as on every other, and here with that one field more */
      T(!strcmp(disks[2], disks[3]) && !strcmp(disks[2], disks[4]));
      T(strlen(disks[0]) == strlen(disks[2]) + strlen(",\"appleEfi\":true"));
      fake_dmi(NULL, NULL);
      dmi_root = NULL;
      /* a 32-bit EFI and an ISO without that EFI's GRUB: refused here, before anything is written, in every mode. On any
       * other computer nobody looks for those packages */
      { char froot[] = "/tmp/lordos-fw-XXXXXX", cmd[200], d[400];
        T(mkdtemp(froot) != NULL);
        fw_root = deb_root = froot;
        for (int e = 0; e < 2; e++) for (int have = 0; have < 2; have++) {
            set_firmware(froot, e ? "64\n" : "32\n");
            snprintf(cmd, sizeof cmd, "rm -rf '%s/usr'", froot);
            T(system(cmd) == 0);
            /* the wizard is told, so that it promises no place in the boot order; a 64-bit EFI's list has no such field */
            static AdminReq rq;
            said[0] = 0;
            install_act_disks(&rq, "", 0);
            T(strstr(said, "\"name\":\"t1disk0\"") && !strstr(said, "\"efi32\"") == !(INSTALL_BIOS && !e) && (!INSTALL_BIOS || e || strstr(said, ",\"efi32\":true,\"parts\":[")));
            static const char *const deb[] = { GRUBMETA_IA32, GRUBMETA_IA32_BIN, GRUBMETA_IA32_RAW };
            for (int k = 0; have && k < 3; k++) { snprintf(d, sizeof d, "%s" GRUBMETA_DEB_DIR "/%s_1_amd64.deb", froot, deb[k]); put_file(d, "deb", 0); }
            for (size_t k = 0; k < sizeof c / sizeof *c; k++) {
                char js[1024];
                snprintf(js, sizeof js, "{%s,\"boot\":\"uefi\",\"dryRun\":true,\"disk\":\"t1disk0\",\"user\":\"ana\",\"fullname\":\"Ana\",\"hostname\":\"ana-pc\",\"lang\":\"en\","
                         "\"locale\":\"en_US.UTF-8\",\"timezone\":\"UTC\",\"kblayout\":\"us\",\"kbvariant\":\"\"}", c[k].plan);
                T(parse_plan(js, &p) == 0);
                const char *w = validate(&p);
                T(INSTALL_BIOS && !e && !have ? w && !strcmp(w, "install.efi32Missing") : !w);
                /* EFI/BOOT on a 32-bit EFI: free or LordOS's, or its partition erased (asks); everything else is refused here, before
                 * the first write. A 64-bit EFI is never asked */
                static const struct { int boot; const char *why; } eb[] = { { -1, NULL }, { 2, NULL }, { 1, "install.efi32BootTaken" }, { 3, "install.manual.espUnreadable" } };
                for (int b = 0; have && b < 4; b++) {
                    mpp_test_esp_boot = eb[b].boot;
                    T(parse_plan(js, &p) == 0);
                    w = validate(&p);
                    const char *ww = INSTALL_BIOS && !e && !c[k].asks ? eb[b].why : NULL;
                    T(ww ? w && !strcmp(w, ww) : !w);
                    if (ww ? !w || strcmp(w, ww) : !!w) printf("  plan %zu, firmware %d, EFI/BOOT %d: %s\n", k, e ? 64 : 32, eb[b].boot, w ? w : "accepted");
                }
                mpp_test_esp_boot = -1;
            }
        }
        mpp_test_esp_boot = 0;
        fw_root = NULL; deb_root = "";
        snprintf(cmd, sizeof cmd, "rm -rf '%s'", froot);
        T(system(cmd) == 0); }
      test_live = 0;
      fp_test_uefi = 0;
    }

#if !HAVE_WINPROBE
    /* without winprobe no disk has warnings: any acknowledgement is one too many */
    T(parse_plan("{\"disk\":\"sda\",\"acks\":[\"W1\"]}", &p) == 0 && !strcmp(acks_check(&p), "install.warningNotAcknowledged"));
    T(parse_plan("{\"disk\":\"sda\",\"acks\":[]}", &p) == 0 && acks_check(&p) == NULL);
#endif

    /* ---- dryRun: the exact ordered write list, from the same decisions ---- */
    { static FspTable t;
      static Plan dp;
      memset(&t, 0, sizeof t);
      t.lsec = 512; t.max_entries = 128; t.total = 128ull * 2097152; t.first = 34; t.last = t.total - 34;
      /* contract example D on BIOS: 1 bios_grub, 2 ESP, 3 old Linux (deleted), 4 old swap (reused), 5 /home kept */
      const uint64_t M = 2048, G = 2097152;
      t.p[0] = (FspPart){ 1, M, 2 * M - 1, 0, 1 };
      t.p[1] = (FspPart){ 2, 2 * M, 515 * M - 1, 1, 0 };
      t.p[2] = (FspPart){ 3, 515 * M, 515 * M + 40 * G - 1, 0, 0 };
      t.p[3] = (FspPart){ 4, 515 * M + 40 * G, 515 * M + 44 * G - 1, 0, 0 };
      t.p[4] = (FspPart){ 5, 515 * M + 44 * G, 515 * M + 56 * G - 1, 0, 0 };
      t.n = 5;
      memset(&v_mp, 0, sizeof v_mp);
      v_mp.fp.table = t;
      MpFacts *f = &v_mp.facts;
      f->uefi = 0; f->mbr = FSP_MBR_PROTECTIVE; f->table_ok = 1; f->table = &v_mp.fp.table; f->fs_avail = 1;
      strcpy(f->fstype[5], "ext4");
      memset(&v_mpl, 0, sizeof v_mpl);
      char cr[300];
      snprintf(cr, sizeof cr, "root:%llu:%llu,boot:%llu:%llu", (unsigned long long)(515 * M), (unsigned long long)(515 * M + 20 * G - 1),
               (unsigned long long)(515 * M + 20 * G), (unsigned long long)(515 * M + 20 * G + 512 * M - 1));
      T(mp_parse_delete("3", &v_mpl) == 0 && mp_parse_create(cr, &v_mpl) == 0 && mp_parse_fs("", &v_mpl) == 0);
      v_mpl.part[MP_SWAP] = 4; v_mpl.part[MP_HOME] = 5;
      T(mp_decide(f, &v_mpl) == NULL);
      memset(&dp, 0, sizeof dp);
      strcpy(dp.mode, "manual"); strcpy(dp.disk, "sda"); dp.swap = 0;
      fp_test_uefi = -1;
      said[0] = 0;
      dry_run(&dp);
      static const char *const want_bios =
        "LOG write {\"op\":\"table\",\"argv\":[\"/usr/sbin/sgdisk\",\"-d\",\"3\",\"-n\",\"3:1054720:42997759\",\"-t\",\"3:8304\",\"-c\",\"3:LordOS\","
            "\"-n\",\"6:42997760:44046335\",\"-t\",\"6:8300\",\"-c\",\"6:boot\",\"/dev/sda\"]}\n"
        "LOG write {\"op\":\"format\",\"dev\":\"/dev/sda3\",\"fs\":\"ext4\",\"role\":\"root\",\"erases\":\"\"}\n"
        "LOG write {\"op\":\"format\",\"dev\":\"/dev/sda4\",\"fs\":\"swap\",\"role\":\"swap\",\"erases\":\"sda4\"}\n"
        "LOG write {\"op\":\"format\",\"dev\":\"/dev/sda6\",\"fs\":\"ext4\",\"role\":\"boot\",\"erases\":\"\"}\n"
        "LOG write {\"op\":\"fstab\",\"mount\":\"/\",\"dev\":\"/dev/sda3\",\"fs\":\"ext4\"}\n"
        "LOG write {\"op\":\"fstab\",\"mount\":\"/home\",\"dev\":\"/dev/sda5\",\"fs\":\"ext4\"}\n"
        "LOG write {\"op\":\"fstab\",\"mount\":\"swap\",\"dev\":\"/dev/sda4\",\"fs\":\"swap\"}\n"
        "LOG write {\"op\":\"fstab\",\"mount\":\"/boot\",\"dev\":\"/dev/sda6\",\"fs\":\"ext4\"}\n"
        "LOG write {\"op\":\"copy\",\"dev\":\"/dev/sda3\"}\n"
        "LOG write {\"op\":\"biosgrub\",\"dev\":\"/dev/sda1\",\"bytes\":1048576}\n"
        "LOG write {\"op\":\"bootcode\",\"dev\":\"/dev/sda\",\"offset\":0,\"length\":440}\n";
      T(!strncmp(said, want_bios, strlen(want_bios)));
      if (strncmp(said, want_bios, strlen(want_bios))) printf("dry run said:\n%s", said);
      T(strstr(said, "OK install.dryRun count=11") != NULL);
      T(!strstr(said, "efi") && !strstr(said, "nvram"));             /* nothing of the ESP on BIOS */
      /* the same plan's typed names: sda3 (deleted) and sda4 (mkswap), not the kept /home */
      T(parse_plan("{\"disk\":\"sda\",\"typed\":{\"sda3\":\"sda3\",\"sda4\":\"sda4\"}}", &p) == 0 && typed_check(&p, &v_mpl) == NULL);

      /* UEFI: the ESP kept, grub in EFI/LordOS and a firmware entry, no boot code */
      t.p[0] = (FspPart){ 1, M, 101 * M - 1, 1, 0 }; t.n = 1;
      memset(&v_mp, 0, sizeof v_mp);
      v_mp.fp.table = t;
      f->uefi = 1; f->boot_tool = 1; f->mbr = FSP_MBR_PROTECTIVE; f->table_ok = 1; f->table = &v_mp.fp.table; f->fs_avail = 1;
      f->esp_fat = f->esp_read = 1; f->esp_free = 64ull << 20;
      memset(&v_mpl, 0, sizeof v_mpl);
      snprintf(cr, sizeof cr, "root:%llu:%llu,varlog:%llu:%llu", (unsigned long long)(101 * M), (unsigned long long)(101 * M + 30 * G - 1),
               (unsigned long long)(101 * M + 30 * G), (unsigned long long)(101 * M + 34 * G - 1));
      T(mp_parse_create(cr, &v_mpl) == 0);
      v_mpl.part[MP_ESP] = 1;
      T(mp_decide(f, &v_mpl) == NULL);
      dp.swap = 2048;
      fp_test_uefi = 1;
      mpp_test_esp_boot = 1;          /* another system's EFI/BOOT on that EFI partition: never written to */
      said[0] = 0;
      dry_run(&dp);
      T(strstr(said, "\"-n\",\"2:206848:63121407\",\"-t\",\"2:8304\"") && strstr(said, "\"-n\",\"3:63121408:71510015\",\"-t\",\"3:8300\",\"-c\",\"3:varlog\""));
      T(strstr(said, "{\"op\":\"fstab\",\"mount\":\"/boot/efi\",\"dev\":\"/dev/sda1\",\"fs\":\"vfat\"}") != NULL);
      T(strstr(said, "{\"op\":\"swapfile\",\"mib\":2048}") != NULL);
      T(strstr(said, "{\"op\":\"efi\",\"dev\":\"/dev/sda1\",\"folder\":\"EFI/LordOS\"}\nLOG write {\"op\":\"nvram\",\"entry\":\"LordOS\"}") != NULL);
      T(!strstr(said, "EFI/BOOT") && !strstr(said, "efi32"));
      /* with a 32-bit EFI: EFI/BOOT always (another system's was refused by validate(), below) and never an entry. On every
       * other computer it is the same list whoever's it is */
      { static char before[sizeof said];
        strcpy(before, said);
        char froot[] = "/tmp/lordos-fw-XXXXXX", cmd[100];
        T(mkdtemp(froot) != NULL);
        fw_root = froot;
        static const struct { int boot, format, efi_line; } dc[] = { { 1, 0, 0 }, { 2, 0, 0 }, { -1, 0, 1 }, { 1, 1, 1 } };
        for (int e = 0; e < 2; e++) for (size_t k = 0; k < sizeof dc / sizeof *dc; k++) {
            set_firmware(froot, e ? "64\n" : "32\n");
            mpp_test_esp_boot = dc[k].boot;
            v_mpl.slot[MP_ESP].format = dc[k].format;
            said[0] = 0;
            dry_run(&dp);
            const int is32 = INSTALL_BIOS && !e;
            T((strstr(said, "\"folder\":\"EFI/BOOT\"") != NULL) == (is32 || dc[k].efi_line));
            T((strstr(said, "\"op\":\"nvram\"") != NULL) == !is32 && !strstr(said, "install.efi32"));
            if (!is32 && dc[k].boot > 0 && !dc[k].format) T(!strcmp(said, before));
        }
        v_mpl.slot[MP_ESP].format = 0;
        fw_root = NULL;
        snprintf(cmd, sizeof cmd, "rm -rf '%s'", froot);
        T(system(cmd) == 0); }
      /* no EFI/BOOT there (2026-12-21): LordOS's copy on the removable path, between its folder and its entry */
      mpp_test_esp_boot = -1;
      said[0] = 0;
      dry_run(&dp);
      T(strstr(said, "{\"op\":\"efi\",\"dev\":\"/dev/sda1\",\"folder\":\"EFI/LordOS\"}\n"
                     "LOG write {\"op\":\"efi\",\"dev\":\"/dev/sda1\",\"folder\":\"EFI/BOOT\"}\n"
                     "LOG write {\"op\":\"nvram\",\"entry\":\"LordOS\"}") != NULL);
      if (!strstr(said, "\"folder\":\"EFI/BOOT\"}\nLOG write {\"op\":\"nvram\"")) printf("dry run said:\n%s", said);
      /* an EFI partition manual mode formats is LordOS's alone: the removable path whatever was there before */
      mpp_test_esp_boot = 1;
      v_mpl.slot[MP_ESP].format = 1;
      said[0] = 0;
      dry_run(&dp);
      T(strstr(said, "{\"op\":\"efi\",\"dev\":\"/dev/sda1\",\"folder\":\"EFI/BOOT\"}\nLOG write {\"op\":\"nvram\"") != NULL);
      v_mpl.slot[MP_ESP].format = 0;
      mpp_test_esp_boot = 1;
      said[0] = 0;
      dry_run(&dp);                   /* the kept EFI partition's list again, for the checks below */
      mpp_test_esp_boot = 0;
      T(!strstr(said, "bootcode") && !strstr(said, "biosgrub"));
      T(!strstr(said, "\"op\":\"format\",\"dev\":\"/dev/sda1\""));    /* the kept ESP is never formatted */

      /* free space on BIOS without a bios_grub partition: both entries in one sgdisk call */
      memset(&v_fp, 0, sizeof v_fp);
      v_fp.table = t; v_fp.table.n = 0;
      v_fp.facts.uefi = 0; v_fp.facts.mbr = FSP_MBR_PROTECTIVE; v_fp.facts.table_ok = 1; v_fp.facts.table = &v_fp.table;
      T(fsp_decide(&v_fp.facts, &v_fp.choice) == NULL && v_fp.choice.bios_new);
      memset(&dp, 0, sizeof dp);
      strcpy(dp.mode, "free"); strcpy(dp.disk, "nvme0n1");
      fp_test_uefi = -1;
      said[0] = 0;
      dry_run(&dp);
      T(strstr(said, "LOG write {\"op\":\"table\",\"argv\":[\"/usr/sbin/sgdisk\",\"-n\",\"1:4096:268433407\",\"-t\",\"1:8304\",\"-c\",\"1:LordOS\","
                     "\"-n\",\"2:2048:4095\",\"-t\",\"2:ef02\",\"-c\",\"2:biosboot\",\"/dev/nvme0n1\"]}") != NULL);
      T(strstr(said, "{\"op\":\"biosgrub\",\"dev\":\"/dev/nvme0n1p2\",\"bytes\":1048576}") != NULL);
      T(strstr(said, "{\"op\":\"format\",\"dev\":\"/dev/nvme0n1p1\",\"fs\":\"ext4\",\"role\":\"root\",\"erases\":\"\"}") != NULL);
      if (!strstr(said, "1:4096:")) printf("dry run said:\n%s", said);

      /* erase the whole disk (0.8.10.2): the list the summary shows for the most common install. It was never
       * tested here, and the wizard didn't know "wipe" nor render the layout line, so Install stayed off on
       * every erase (tests/installer_disk_model_test.mjs feeds these same lines to apps/installer/diskmodel.js) */
      memset(&dp, 0, sizeof dp);
      strcpy(dp.mode, "erase"); strcpy(dp.disk, "sda"); dp.swap = 2048;
      said[0] = 0;
      dry_run(&dp);
#if INSTALL_BIOS
      static const char *const want_erase =
        "LOG write {\"op\":\"wipe\",\"argv\":[\"/usr/sbin/wipefs\",\"-a\",\"/dev/sda\"]}\n"
        "LOG write {\"op\":\"table\",\"argv\":[\"/usr/sbin/sgdisk\",\"--zap-all\",\"/dev/sda\"]}\n"
        "LOG write {\"op\":\"table\",\"layout\":\"biosboot+efi+root\",\"dev\":\"/dev/sda\"}\n"
        "LOG write {\"op\":\"format\",\"dev\":\"/dev/sda2\",\"fs\":\"vfat\",\"role\":\"esp\",\"erases\":\"\"}\n"
        "LOG write {\"op\":\"format\",\"dev\":\"/dev/sda3\",\"fs\":\"ext4\",\"role\":\"root\",\"erases\":\"\"}\n"
        "LOG write {\"op\":\"copy\",\"dev\":\"/dev/sda3\"}\n"
        "LOG write {\"op\":\"swapfile\",\"mib\":2048}\n"
        "LOG write {\"op\":\"efi\",\"dev\":\"/dev/sda2\",\"folder\":\"EFI/BOOT\"}\n"
        "LOG write {\"op\":\"bootcode\",\"dev\":\"/dev/sda\",\"offset\":0,\"length\":440}\n";
      T(strstr(said, "OK install.dryRun count=9") != NULL);
#else
      static const char *const want_erase =
        "LOG write {\"op\":\"wipe\",\"argv\":[\"/usr/sbin/wipefs\",\"-a\",\"/dev/sda\"]}\n"
        "LOG write {\"op\":\"table\",\"argv\":[\"/usr/sbin/sgdisk\",\"--zap-all\",\"/dev/sda\"]}\n"
        "LOG write {\"op\":\"table\",\"layout\":\"efi+root\",\"dev\":\"/dev/sda\"}\n"
        "LOG write {\"op\":\"format\",\"dev\":\"/dev/sda1\",\"fs\":\"vfat\",\"role\":\"esp\",\"erases\":\"\"}\n"
        "LOG write {\"op\":\"format\",\"dev\":\"/dev/sda2\",\"fs\":\"ext4\",\"role\":\"root\",\"erases\":\"\"}\n"
        "LOG write {\"op\":\"copy\",\"dev\":\"/dev/sda2\"}\n"
        "LOG write {\"op\":\"swapfile\",\"mib\":2048}\n"
        "LOG write {\"op\":\"efi\",\"dev\":\"/dev/sda1\",\"folder\":\"EFI/BOOT\"}\n";
      T(strstr(said, "OK install.dryRun count=8") != NULL);
#endif
      T(!strncmp(said, want_erase, strlen(want_erase)));
      if (strncmp(said, want_erase, strlen(want_erase))) printf("dry run said:\n%s", said);
      /* ---- a 64-bit computer with a 32-bit EFI (fp_efi32): only GRUB's build and its file's name change. Whatever the
       * file says on another computer, the writes are the ones above, byte for byte ---- */
      { static const struct { const char *size; int is32; } fw[] = {
            { NULL, 0 }, { "64\n", 0 }, { "64", 0 }, { "", 0 }, { "\n", 0 }, { "3\n", 0 }, { "320\n", 0 }, { "032\n", 0 }, { " 32\n", 0 }, { "32 \n", 0 },
            { "32\n\n", 0 }, { "x32\n", 0 }, { "32\n", INSTALL_BIOS }, { "32", INSTALL_BIOS } };
        char froot[] = "/tmp/lordos-fw-XXXXXX", fp[128], cmd[160];
        T(mkdtemp(froot) != NULL);
        fw_root = froot;
        snprintf(cmd, sizeof cmd, "mkdir -p '%s/sys/firmware/efi'", froot);
        T(system(cmd) == 0);
        snprintf(fp, sizeof fp, "%s/sys/firmware/efi/fw_platform_size", froot);
        for (size_t i = 0; i < sizeof fw / sizeof *fw; i++) {
            unlink(fp);
            FILE *ff = fw[i].size ? fopen(fp, "w") : NULL;
            if (ff) { fputs(fw[i].size, ff); fclose(ff); }
            fp_test_uefi = 1;
            T(fp_efi32(froot) == fw[i].is32 && is_efi32() == fw[i].is32);
            /* /etc/default/grub: a 64-bit EFI's is what it always was, to the byte; a 32-bit one's has the option, once, where
             * the recovery entries read it too */
            { static const char *const want_def[2] = {
                "# generated by the LordOS installer\nGRUB_DEFAULT=0\nGRUB_TIMEOUT=2\nGRUB_DISTRIBUTOR=LordOS\n"
                "GRUB_CMDLINE_LINUX_DEFAULT=\"quiet splash vt.global_cursor_default=0 loglevel=3\"\nGRUB_CMDLINE_LINUX=\"\"\n"
                "GRUB_DISABLE_OS_PROBER=true\nGRUB_GFXMODE=auto\nGRUB_GFXPAYLOAD_LINUX=keep\n",
                "# generated by the LordOS installer\nGRUB_DEFAULT=0\nGRUB_TIMEOUT=2\nGRUB_DISTRIBUTOR=LordOS\n"
                "GRUB_CMDLINE_LINUX_DEFAULT=\"quiet splash vt.global_cursor_default=0 loglevel=3\"\nGRUB_CMDLINE_LINUX=\"efi=noruntime\"\n"
                "GRUB_DISABLE_OS_PROBER=true\nGRUB_GFXMODE=auto\nGRUB_GFXPAYLOAD_LINUX=keep\n" };
              char def[1024];
              T(!grub_defaults(def, sizeof def, 0, 0, 1, 0, 0) && !strcmp(def, want_def[fw[i].is32]));
              T(!grub_defaults(def, sizeof def, 1, 1, 1, 1, 1) && strstr(def, "\nGRUB_VIDEO_BACKEND=efi_gop\n") && !!strstr(def, "noruntime") == fw[i].is32);
              volatile size_t small = 64;                                /* no room: an error, never half a file */
              T(grub_defaults(def, small, 0, 0, 1, 0, 0) == -1); }
            T(grub_gop_only(1, 0) == !fw[i].is32 && !grub_gop_only(1, 1) && !grub_gop_only(0, 0));    /* GOP alone: never on a 32-bit EFI */
            T(!strcmp(grub_efi()->target, fw[i].is32 ? "--target=i386-efi" : GRUB_EFI_TARGET));
            T(!strcmp(grub_efi()->file, fw[i].is32 ? "grubia32.efi" : GRUB_EFI_FILE));
            T(!strcmp(grub_efi()->entry, fw[i].is32 ? "\\EFI\\LordOS\\grubia32.efi" : "\\EFI\\LordOS\\" GRUB_EFI_FILE));
            T(!strcmp(grub_efi()->source, fw[i].is32 ? "EFI/LordOS/grubia32.efi" : "EFI/LordOS/" GRUB_EFI_FILE));
            said[0] = 0;
            dry_run(&dp);
            T(!strncmp(said, want_erase, strlen(want_erase)));
            fp_test_uefi = -1;                                     /* started through Legacy BIOS: the file isn't asked */
            T(!is_efi32());
            { char def[1024]; T(!grub_defaults(def, sizeof def, 1, 0, 1, 1, 1) && !strstr(def, "efi")); }
            said[0] = 0;
            dry_run(&dp);
            T(!strncmp(said, want_erase, strlen(want_erase)));
        }
        /* the 32-bit GRUB's three packages have to be on the live ISO, exactly one of each, or nothing starts */
        static const char *const deb[] = { "grub-efi-ia32_1_amd64.deb", "grub-efi-ia32-bin_1_amd64.deb", "grub-efi-ia32-unsigned_1_amd64.deb", "grub-efi-ia32_2_amd64.deb" };
        deb_root = froot;
        T(!efi32_debs_ready());
        snprintf(cmd, sizeof cmd, "mkdir -p '%s" GRUBMETA_DEB_DIR "'", froot);
        T(system(cmd) == 0);
        for (int i = 0; i < 4; i++) {
            char d[256];
            snprintf(d, sizeof d, "%s" GRUBMETA_DEB_DIR "/%s", froot, deb[i]);
            FILE *df = fopen(d, "w");
            if (df) fclose(df);
            T(efi32_debs_ready() == (i == 2));
        }
        deb_root = "";
        fw_root = NULL;
        snprintf(cmd, sizeof cmd, "rm -r '%s'", froot);
        T(system(cmd) == 0); }
      /* an NVMe disk's partitions take the "p" */
      strcpy(dp.disk, "nvme0n1"); dp.swap = 0;
      said[0] = 0;
      dry_run(&dp);
      T(strstr(said, "{\"op\":\"wipe\",\"argv\":[\"/usr/sbin/wipefs\",\"-a\",\"/dev/nvme0n1\"]}") != NULL);
      T(strstr(said, INSTALL_BIOS ? "{\"op\":\"copy\",\"dev\":\"/dev/nvme0n1p3\"}" : "{\"op\":\"copy\",\"dev\":\"/dev/nvme0n1p2\"}") != NULL);
      T(!strstr(said, "swapfile"));
      fp_test_uefi = 0; }

    /* regions (#53): SUPPORTED lists some UTF-8 regions without the codeset ("en_IN UTF-8"); the
     * wizard always sends it, before any modifier (sdk/localename.js localeOf) */
    { char form[64];
      locale_utf8_form("en_IN", form, sizeof form); T(!strcmp(form, "en_IN.UTF-8"));
      locale_utf8_form("ca_ES@valencia", form, sizeof form); T(!strcmp(form, "ca_ES.UTF-8@valencia"));
      locale_utf8_form("en_GB.UTF-8", form, sizeof form); T(!strcmp(form, "en_GB.UTF-8"));
      static const char sup[] = "en_GB.UTF-8 UTF-8\nen_GB ISO-8859-1\nen_IN UTF-8\nca_ES@valencia UTF-8\nde_DE ISO-8859-1\n";
      static const char *const yes[] = { "en_GB.UTF-8", "en_IN.UTF-8", "en_IN", "ca_ES.UTF-8@valencia", NULL };
      static const char *const no[] = { "en_GB", "de_DE.UTF-8", "en_IN.UTF-8.UTF-8", "ca_ES@valencia.UTF-8", "xx_YY.UTF-8", NULL };
      for (int i = 0; yes[i]; i++) { FILE *f = fmemopen((void *)sup, sizeof sup - 1, "r"); T(f && locale_listed(f, yes[i])); if (f) fclose(f); }
      for (int i = 0; no[i]; i++) { FILE *f = fmemopen((void *)sup, sizeof sup - 1, "r"); T(f && !locale_listed(f, no[i])); if (f) fclose(f); }
      T(!locale_supported("en_GB.UTF-8;rm"));
      T(!strcmp(timezone_check("../etc/passwd"), "install.badTimezone"));
      T(!strcmp(timezone_check("/etc/passwd"), "install.badTimezone")); }
    /* every UTF-8 region this machine's glibc lists, in the wizard's spelling, and every zone the wizard
     * offers (zone1970.tab) passes the root side's checks */
    { FILE *f = fopen("/usr/share/i18n/SUPPORTED", "r");
      char line[256], loc[128], cs[64], form[160];
      int n = 0, bad = 0;
      while (f && fgets(line, sizeof line, f)) {
          if (sscanf(line, "%127s %63s", loc, cs) != 2 || strcmp(cs, "UTF-8")) continue;
          locale_utf8_form(loc, form, sizeof form);
          n++;
          if (!locale_supported(form)) { bad++; printf("region refused: %s (%s)\n", form, loc); }
      }
      if (f) fclose(f);
      if (!f) printf("install-plan-test: skipped the regions: needs /usr/share/i18n/SUPPORTED (locales)\n");
      else T(n > 100 && !bad);
      f = fopen("/usr/share/zoneinfo/zone1970.tab", "r");
      n = bad = 0;
      while (f && fgets(line, sizeof line, f)) {
          char zone[128];
          if (line[0] == '#' || sscanf(line, "%63s %63s %127s", loc, cs, zone) != 3) continue;
          n++;
          if (timezone_check(zone)) { bad++; printf("zone refused: %s\n", zone); }
      }
      if (f) fclose(f);
      if (!f) printf("install-plan-test: skipped the zones: needs /usr/share/zoneinfo (tzdata)\n");
      else T(n > 100 && !bad && !timezone_check("Australia/Melbourne")); }
    printf("install-plan-test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
