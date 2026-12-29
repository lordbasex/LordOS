/* autoinstall_test.c — lordos-auto.conf's reader (src/install/autoinstall.c): defaults, refusals and the
 * checks that decide whether a disk gets erased. Nothing here touches a disk. */
#define AUTOINSTALL_TEST
#define INSTALL_PLAN_CONTRACT 1      /* the plan contract's paths (install.h defines it once install-run takes plans) */
#define mpp_probe test_mpp_probe      /* a made-up look at the disk: what the T1 stop says depends on it */
#include "install/autoinstall.c"
#undef mpp_probe
#include "fake_dmi.h"

static MppProbe test_mp;
static char test_mp_disk[32];
void test_mpp_probe(const char *disk, MppProbe *p) { snprintf(test_mp_disk, sizeof test_mp_disk, "%s", disk); *p = test_mp; }

static int fails, checks;
#define T(c) do { checks++; if (!(c)) { fails++; printf("FAILED line %d: %s\n", __LINE__, #c); } } while (0)

static const char *parse(const char *text, Conf *c) {
    static char buf[CONF_MAX];
    int ln;
    snprintf(buf, sizeof buf, "%s", text);
    return parse_conf(buf, c, &ln);
}

int main(void) {
    static Conf c;
    /* the defaults */
    T(parse("# only comments\n\n", &c) == NULL);
    T(!strcmp(c.mode, "erase") && !strcmp(c.lang, "en") && !strcmp(c.locale, "en_US.UTF-8") && !strcmp(c.timezone, "UTC"));
    T(!strcmp(c.keyboard, "us") && !strcmp(c.autologin, "no") && !strcmp(c.after, "reboot") && !c.has_disk_bytes && !c.erase[0]);
    /* a full file, spaces around '=' and values with spaces */
    T(parse("disk = vda\ndisk_bytes = 34359738368\nmode = erase\nerase = yes\nuser = alex\nfullname = Alex Rivera\n"
            "password_hash = $6$abc$def\nhostname = lordos-test\nswap = 2048\nautologin = yes\nafter = poweroff\n", &c) == NULL);
    T(!strcmp(c.disk, "vda") && c.has_disk_bytes && c.disk_bytes == 34359738368ull && !strcmp(c.fullname, "Alex Rivera"));
    T(c.swap == 2048 && !strcmp(c.after, "poweroff") && !strcmp(c.password_hash, "$6$abc$def"));
    /* refusals: an unknown key (a typo must never fall back to a default), a line without '=', bad numbers */
    T(parse("dsik = vda\n", &c) != NULL);
    T(parse("erase yes\n", &c) != NULL);
    T(parse("disk_bytes = -1\n", &c) != NULL);
    T(parse("disk_bytes = 12GB\n", &c) != NULL);
    T(parse("disk_bytes = 99999999999999999999999\n", &c) != NULL);
    T(parse("swap = 20000\n", &c) != NULL);
    T(parse("hostname = 0123456789012345678901234567890123456789012345678901234567890123456789\n", &c) != NULL);
    /* the target: no disk, no exact size, a disk that doesn't exist → stop before anything */
    unsigned long long fs, fe;
    static PlanFrag pf;
    T(parse("user = alex\n", &c) == NULL && check(&c, NULL, &pf, &fs, &fe) == 1);
    T(parse("disk = vda\n", &c) == NULL && check(&c, NULL, &pf, &fs, &fe) == 1);
    T(parse("disk = ../sda\ndisk_bytes = 1\n", &c) == NULL && check(&c, NULL, &pf, &fs, &fe) == 1);
    T(parse("disk = nosuchdisk0\ndisk_bytes = 1\n", &c) == NULL && check(&c, NULL, &pf, &fs, &fe) == 1);
    /* a key given twice never lets the later value win */
    T(parse("disk = vda\ndisk = vdb\n", &c) != NULL);
    T(parse("mode = free\nmode = erase\n", &c) != NULL);
    T(parse("swap = 1\nswap = 2\n", &c) != NULL);
    T(parse("disk_bytes = 1\ndisk_bytes = 1\n", &c) != NULL);
    /* the new keys */
    T(parse("mode = manual\nboot = bios\ndry_run = yes\ntest_fail = grub-pc\nplan = {\"rootPart\":3}\n", &c) == NULL);
    T(!strcmp(c.mode, "manual") && !strcmp(c.boot, "bios") && !strcmp(c.dry_run, "yes") && !strcmp(c.test_fail, "grub-pc"));
    T(!strcmp(c.plan, "{\"rootPart\":3}"));

    /* the plan: the contract's manual fields, each of one kind */
    static PlanFrag f;
    T(plan_parse("{}", 1, &f) == NULL && !f.inner[0]);
    T(plan_parse(" { } ", 0, &f) == NULL && !f.inner[0]);
    T(plan_parse("{\"boot\":\"bios\",\"tableTag\":\"0011-abcd\",\"delete\":\"3\",\"create\":\"root:1052672:63967231,swap:63967232:68161535\","
                 "\"typed\":{\"sda3\":\"sda3\"},\"homePart\":6,\"homeFormat\":false,\"fs\":\"root:ext4\"}", 1, &f) == NULL);
    T(!strcmp(f.boot, "bios") && !strcmp(f.table_tag, "0011-abcd") && f.ntyped == 1);
    T(f.inner[0] == '"' && strstr(f.inner, "\"homePart\":6") && f.inner[strlen(f.inner) - 1] == '"');
    T(plan_parse("{ \"boot\" : \"uefi\" , \"typed\" : { } }", 1, &f) == NULL && f.ntyped == 0);
    /* the Windows acknowledgements come only from accept_warnings, never from the plan */
    T(plan_parse("{\"acks\":[\"W1\"]}", 1, &f) != NULL);
    T(plan_parse("{\"acks\":[]}", 0, &f) != NULL);
    T(plan_parse("{\"rootPart\":3,\"varPart\":0,\"varlibPart\":12,\"optPart\":128,\"espFormat\":true}", 1, &f) == NULL);
    /* fields this program owns: never from the plan */
    T(plan_parse("{\"mode\":\"erase\"}", 1, &f) != NULL);
    T(plan_parse("{\"disk\":\"sdb\"}", 1, &f) != NULL);
    T(plan_parse("{\"passwordHash\":\"$6$x\"}", 1, &f) != NULL);
    T(plan_parse("{\"autologin\":true}", 1, &f) != NULL);
    T(plan_parse("{\"dryRun\":false}", 1, &f) != NULL);
    T(plan_parse("{\"swap\":0}", 1, &f) != NULL);
    T(plan_parse("{\"freeStart\":1}", 1, &f) != NULL);
    T(plan_parse("{\"user\":\"root\"}", 1, &f) != NULL);
    /* manual fields outside mode manual */
    T(plan_parse("{\"boot\":\"uefi\"}", 0, &f) == NULL);
    T(plan_parse("{\"rootPart\":3}", 0, &f) != NULL);
    T(plan_parse("{\"typed\":{}}", 0, &f) != NULL);
    /* shapes */
    T(plan_parse("{\"rootPart\":3,\"rootPart\":4}", 1, &f) != NULL);          /* twice */
    T(plan_parse("{\"rootPart\":\"3\"}", 1, &f) != NULL);                     /* wrong kind */
    T(plan_parse("{\"rootPart\":-3}", 1, &f) != NULL);
    T(plan_parse("{\"rootPart\":03}", 1, &f) != NULL);
    T(plan_parse("{\"rootPart\":1234}", 1, &f) != NULL);
    T(plan_parse("{\"homeFormat\":1}", 1, &f) != NULL);
    T(plan_parse("{\"boot\":\"efi\"}", 1, &f) != NULL);
    T(plan_parse("{\"delete\":\"3\\\",\\\"mode\\\":\\\"erase\"}", 1, &f) != NULL);  /* escapes: never */
    T(plan_parse("{\"delete\":{\"x\":1}}", 1, &f) != NULL);
    T(plan_parse("{\"typed\":{\"sda3\":{\"x\":\"y\"}}}", 1, &f) != NULL);    /* nested */
    T(plan_parse("{\"typed\":{\"sda3\":3}}", 1, &f) != NULL);
    T(plan_parse("{\"rootPart\":3,}", 1, &f) != NULL);
    T(plan_parse("{\"rootPart\":3} x", 1, &f) != NULL);
    T(plan_parse("{\"rootPart\":3", 1, &f) != NULL);
    T(plan_parse("[1]", 1, &f) != NULL);
    T(plan_parse("{\"rootPart\" 3}", 1, &f) != NULL);
    T(plan_parse("{\"rootPart\":3 \"homePart\":4}", 1, &f) != NULL);
    T(plan_parse("{\"create\":\"root:1:2\u00e9\"}", 1, &f) != NULL);

    /* accept_warnings */
    unsigned m;
    T(accept_mask("", &m) == 0 && m == 0);
    T(accept_mask("none", &m) == 0 && m == 0);
    T(accept_mask("W1,W2,W3,W4", &m) == 0 && m == (WP_W1 | WP_W2 | WP_W3 | WP_W4));
    T(accept_mask("W3, W1", &m) == 0 && m == (WP_W1 | WP_W3));
    T(accept_mask("W1,W1", &m) != 0);
    T(accept_mask("W5", &m) != 0);
    T(accept_mask("W1 maybe", &m) != 0);
    T(accept_mask("[\"W1\"]", &m) != 0);
    T(parse("disk = nosuchdisk0\ndisk_bytes = 1\nerase = yes\naccept_warnings = all\n", &c) == NULL && check(&c, NULL, &pf, &fs, &fe) == 1 && strstr(last_stop, "accept_warnings is"));
    static WpDisk wd;
    memset(&wd, 0, sizeof wd);
    wd.n = 3;
    snprintf(wd.p[0].name, 40, "sda3"); wd.p[0].ntfs = 1; wd.p[0].hib = 1; wd.p[0].dirty = 0;
    snprintf(wd.p[1].name, 40, "sda5"); wd.p[1].bitlocker = WPB_FVE; wd.p[1].hib = wd.p[1].dirty = -1;
    snprintf(wd.p[2].name, 40, "sda6"); wd.p[2].ntfs = 1; wd.p[2].hib = 0; wd.p[2].dirty = -1;
    char wt[400];
    warn_text(&wd, WP_W1 | WP_W3 | WP_W4, wt, sizeof wt);
    T(!strcmp(wt, "W1 (BitLocker: sda5), W3 (Windows hibernated or closed with Fast Startup: sda3), W4 (an NTFS volume not closed cleanly: sda6)"));
    warn_text(&wd, WP_W2, wt, sizeof wt);
    T(!strcmp(wt, "W2 (Windows may turn on encryption by itself)"));
    warn_text(&wd, WP_W1 | WP_W2 | WP_W3 | WP_W4, wt, 20);
    T(strlen(wt) == 19 && !strcmp(wt + 16, "..."));

    /* the checks before any disk is looked at */
    T(parse("disk = nosuchdisk0\ndisk_bytes = 1\nmode = manual\n", &c) == NULL && check(&c, NULL, &pf, &fs, &fe) == 1 && strstr(last_stop, "needs plan"));
    T(parse("disk = nosuchdisk0\ndisk_bytes = 1\nmode = manual\nerase = yes\nplan = {}\n", &c) == NULL && check(&c, NULL, &pf, &fs, &fe) == 1 && strstr(last_stop, "leave erase"));
    T(parse("disk = nosuchdisk0\ndisk_bytes = 1\nmode = free\nerase = yes\n", &c) == NULL && check(&c, NULL, &pf, &fs, &fe) == 1 && strstr(last_stop, "only for mode erase"));
    T(parse("disk = nosuchdisk0\ndisk_bytes = 1\nmode = manual\nplan = {\"mode\":\"erase\"}\n", &c) == NULL && check(&c, NULL, &pf, &fs, &fe) == 1 && strstr(last_stop, "can't set"));
    T(parse("disk = nosuchdisk0\ndisk_bytes = 1\nmode = free\nplan = {\"rootPart\":3}\n", &c) == NULL && check(&c, NULL, &pf, &fs, &fe) == 1 && strstr(last_stop, "in this mode"));
    T(parse("disk = nosuchdisk0\ndisk_bytes = 1\nmode = manual\nboot = bios\nplan = {\"boot\":\"uefi\"}\n", &c) == NULL && check(&c, NULL, &pf, &fs, &fe) == 1 && strstr(last_stop, "but the plan says"));
    T(parse("disk = nosuchdisk0\ndisk_bytes = 1\nmode = erase\nerase = yes\ndry_run = maybe\n", &c) == NULL && check(&c, NULL, &pf, &fs, &fe) == 1 && strstr(last_stop, "dry_run"));
    T(parse("disk = nosuchdisk0\ndisk_bytes = 1\nmode = manual\nplan = {}\n", &c) == NULL && check(&c, NULL, &pf, &fs, &fe) == 1 && strstr(last_stop, "no disk /dev/nosuchdisk0"));

    /* a MacBook Pro with a T1 chip: an erase needs erase_apple_efi = yes, and the disk is only read for what the stop says */
    #define STOPS(text, what) (parse(text, &c) == NULL && check(&c, NULL, &pf, &fs, &fe) == 1 && strstr(last_stop, what) != NULL)
    #define ERASE "disk = nosuchdisk0\ndisk_bytes = 1\nerase = yes\n"
    #define MANUAL "disk = nosuchdisk0\ndisk_bytes = 1\nmode = manual\nplan = {}\n"
    #define FREE "disk = nosuchdisk0\ndisk_bytes = 1\nmode = free\n"
    dmi_root = fake_dmi("Apple Inc.\n", "MacBookPro14,3\n");
    test_mp.why = "install.gpt.unreadable";
    T(STOPS(ERASE, "erase_apple_efi = yes"));
    T(strstr(last_stop, "Touch Bar") && strstr(last_stop, "until macOS is installed again") && strstr(last_stop, "docs/UNATTENDED.md)"));
    T(STOPS(ERASE "erase_apple_efi = no\n", "erase_apple_efi = yes"));
    T(STOPS(ERASE "erase_apple_efi = true\n", "is yes or no"));
    T(STOPS(ERASE "erase_apple_efi = yes\n", "no disk /dev/nosuchdisk0"));        /* past it */
    T(STOPS(FREE, "no disk /dev/nosuchdisk0"));
    T(STOPS(FREE "erase_apple_efi = yes\n", "never erases the EFI partition"));
    T(STOPS(MANUAL, "no disk /dev/nosuchdisk0"));                                   /* install-run's dry run decides */
    T(STOPS(MANUAL "erase_apple_efi = yes\n", "no disk /dev/nosuchdisk0"));
    T(parse("erase_apple_efi = yes\nerase_apple_efi = yes\n", &c) != NULL);
    T(plan_parse("{\"eraseAppleEfi\":true}", 1, &f) != NULL && plan_parse("{\"eraseAppleEfi\":true}", 0, &f) != NULL);   /* never from the plan */
    /* it stops whichever the disk, but says that this one loses those files only when it may hold them */
    { static const struct { const char *why, *tag; int esps, fat, usb, elsewhere; } d[] = {
          { NULL, "tag", 1, 0, 0, 0 }, { NULL, "tag", 2, 0, 0, 0 },       /* an EFI partition on a disk inside */
          { NULL, "tag", 0, 0, 0, 1 }, { NULL, "blank-512-1-0", 0, 0, 0, 1 },
          { NULL, "tag", 0, 1, 0, 0 },                                    /* a FAT partition that may be it */
          { "install.gpt.unreadable", "", 0, 0, 0, 0 }, { "install.manual.mbr", "", 0, 0, 0, 0 }, { "install.manual.busy", "tag", 0, 0, 0, 0 },
          { NULL, "tag", 1, 0, 1, 2 }, { "install.manual.mbr", "", 0, 0, 1, 2 },
      };
      char blk[128], dir[128], usb[128], ata[128];
      snprintf(blk, sizeof blk, "%s/sys/block", dmi_root); snprintf(dir, sizeof dir, "%s/sys/block/nosuchdisk0", dmi_root);
      snprintf(usb, sizeof usb, "%s/sys/usb1", dmi_root); snprintf(ata, sizeof ata, "%s/sys/ata1", dmi_root);
      T(!mkdir(blk, 0700) && !mkdir(usb, 0700) && !mkdir(ata, 0700));
      for (size_t i = 0; i < sizeof d / sizeof *d; i++) {
          memset(&test_mp, 0, sizeof test_mp);
          test_mp.why = d[i].why; test_mp.fp.esps = d[i].esps; test_mp.fp.facts.fat_not_esp = d[i].fat;
          snprintf(test_mp.tag, sizeof test_mp.tag, "%s", d[i].tag);
          T(!symlink(d[i].usb ? "../usb1" : "../ata1", dir));
          test_mp_disk[0] = 0;
          T(STOPS(ERASE, "erase_apple_efi = yes") && strstr(last_stop, "docs/UNATTENDED.md)"));
          T(d[i].usb || !strcmp(test_mp_disk, "nosuchdisk0"));
          T((strstr(last_stop, "this install erases it: they stop working") != NULL) == !d[i].elsewhere);
          T((strstr(last_stop, "isn't expected to hold them") != NULL) == !!d[i].elsewhere);
          T((strstr(last_stop, "/dev/nosuchdisk0 has no EFI partition") != NULL) == (d[i].elsewhere == 1));
          T((strstr(last_stop, "/dev/nosuchdisk0 is a USB disk") != NULL) == (d[i].elsewhere == 2));
          unlink(dir);
      }
      rmdir(blk); rmdir(usb); rmdir(ata); }
    /* any other computer: as before, and the key says it's the wrong computer */
    for (int i = 0; i < 3; i++) {
        dmi_root = i == 0 ? fake_dmi("Apple Inc.\n", "MacBookPro14,1\n") : i == 1 ? fake_dmi("QEMU\n", "MacBookPro14,3\n") : "/nonexistent";
        T(STOPS(ERASE, "no disk /dev/nosuchdisk0"));
        T(STOPS(ERASE "erase_apple_efi = no\n", "no disk /dev/nosuchdisk0"));
        T(STOPS(ERASE "erase_apple_efi = yes\n", "this computer isn't one"));
        T(STOPS(MANUAL "erase_apple_efi = yes\n", "this computer isn't one"));
        T(STOPS(FREE, "no disk /dev/nosuchdisk0") && STOPS(MANUAL, "no disk /dev/nosuchdisk0"));
    }
    fake_dmi(NULL, NULL);
    dmi_root = NULL;
    /* it reaches install-run only when the file says yes */
    { size_t l;
      T(parse("disk = sda\nerase_apple_efi = yes\n", &c) == NULL);
      memset(&pf, 0, sizeof pf);
      char *j = plan_json(&c, &pf, 0, 0, 0, &l);
      T(j && strstr(j, "\"acks\":[],\"eraseAppleEfi\":true}"));
      free(j);
      T(parse("disk = sda\nerase_apple_efi = no\n", &c) == NULL);
      j = plan_json(&c, &pf, 0, 0, 0, &l);
      T(j && !strstr(j, "eraseAppleEfi"));
      free(j); }

    /* install-run's JSON: this program's fields, then the plan's members; boot only once */
    T(parse("disk = sda\nmode = manual\nuser = alex\nhostname = pc\npassword_hash = $6$abc\nboot = bios\n"
            "plan = {\"tableTag\":\"t\",\"rootPart\":3,\"typed\":{\"sda3\":\"sda3\"}}\n", &c) == NULL);
    T(plan_parse(c.plan, 1, &pf) == NULL);
    pf.accept = WP_W1 | WP_W3;
    size_t jl;
    char *js = plan_json(&c, &pf, 0, 0, 1, &jl);
    T(js && strstr(js, "{\"mode\":\"manual\",\"disk\":\"sda\"") == js);
    T(js && strstr(js, ",\"boot\":\"bios\",\"dryRun\":true,\"acks\":[\"W1\",\"W3\"],\"tableTag\":\"t\",\"rootPart\":3,\"typed\":{\"sda3\":\"sda3\"}}"));
    free(js);
    T(parse("disk = sda\nmode = manual\nuser = alex\nhostname = pc\npassword_hash = $6$abc\nplan = {\"boot\":\"uefi\"}\n", &c) == NULL);
    T(plan_parse(c.plan, 1, &pf) == NULL);
    js = plan_json(&c, &pf, 0, 0, 0, &jl);
    char *b1 = js ? strstr(js, "\"boot\"") : NULL;
    T(b1 && !strstr(b1 + 1, "\"boot\"") && strstr(js, "\"dryRun\":false,\"acks\":[]"));
    free(js);

    /* test failure points: only after the program they name, once */
    const char *sg_new[] = { "/usr/sbin/sgdisk", "-d", "3", "-n", "4:2048:4095", "/dev/sda", NULL };
    const char *sg_read[] = { "/usr/sbin/sgdisk", "--backup=/run/x", "/dev/sda", NULL };
    const char *grub_pc[] = { "/usr/sbin/chroot", "/target", "/usr/sbin/grub-install", "--target=i386-pc", "/dev/sda", NULL };
    const char *grub_efi[] = { "/usr/sbin/chroot", "/target", "/usr/sbin/grub-install", "--target=x86_64-efi", "--efi-directory=/boot/efi", NULL };
    const char *efib[] = { "/usr/bin/efibootmgr", "-q", "-c", "-d", "/dev/sda", NULL };
    T(!fail_here(grub_pc));                       /* off */
    fail_at = 0; T(!fail_here(sg_read) && !fail_here(grub_pc) && fail_here(sg_new) && fail_at == -1 && !fail_here(sg_new));
    fail_at = 1; T(!fail_here(grub_efi) && fail_here(grub_pc) && !fail_here(grub_pc));
    fail_at = 2; T(!fail_here(grub_pc) && fail_here(grub_efi));
    fail_at = 3; T(!fail_here(sg_new) && fail_here(efib));
    T(parse("test_fail = everything\n", &c) == NULL);
    T(parse("disk = nosuchdisk0\ndisk_bytes = 1\nerase = yes\ntest_fail = everything\n", &c) == NULL && check(&c, NULL, &pf, &fs, &fe) == 1 && strstr(last_stop, "test_fail is"));

    /* the whole-disk name of a device */
    char par[64];
    parent_disk("/dev/nosuchdisk9", par, sizeof par);
    T(!strcmp(par, "nosuchdisk9"));
    printf("autoinstall-test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
