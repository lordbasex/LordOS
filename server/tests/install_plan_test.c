/* install_plan_test.c — install-run's plan parser: what must never become an erase by accident. It
 * includes install.c for the static parse_plan; the helper is stubbed, nothing here runs a program. */
#include "install/install.c"

void admin_say(const char *kind, const char *fmt, ...) { (void)kind; (void)fmt; }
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
