/* install_plan_test.c — install-run's plan parser: what must never become an erase by accident. It
 * includes install.c for the static parse_plan; the helper is stubbed, nothing here runs a program. */
#include "install/install.c"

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
int admin_run(const char *const argv[]) { (void)argv; return 1; }
int admin_run_capture(const char *const argv[], char *out, size_t cap) { (void)argv; (void)cap; out[0] = 0; return 1; }

static int fails, checks;
#define T(c) do { checks++; if (!(c)) { fails++; printf("FAILED line %d: %s\n", __LINE__, #c); } } while (0)

int main(void) {
    static Plan p;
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
      T(!strstr(said, "EFI/BOOT"));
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
