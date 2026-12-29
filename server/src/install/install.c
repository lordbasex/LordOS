/* install.c — LordOS installer to disk (privileged helper actions, admin.c).
 *
 * It only works on the live ISO (/run/live/medium exists); on an installed system every
 * action answers ERR. Actions:
 *
 *   install-disks           one LOG with JSON per installable disk and finally OK <n>:
 *                           { name, path, size, model, vendor, transport, removable, parts: [...] }
 *                           (no loop, ram, zram, sr, dm or md, and not the disk the live system booted from)
 *                           and, read-only: ptable, esp, espPart, freeStart, freeEnd, freeBytes (the
 *                           largest free GPT region), freeOk, freeWhy (an error code when not freeOk);
 *                           for manual partitioning lsec, first, last, tableTag, manualOk, manualWhy,
 *                           and per partition num, start, end, esp, fs and (ESPs) loaders. Only on a MacBook Pro
 *                           with a T1 chip (t1mac.h): appleEfi, true
 *   install-run <json>      installs (in a separate process). Mode "erase": wipes the disk, GPT with
 *                           BIOS boot (1 MiB, x86-64 only), ESP (512 MiB, FAT32) and ext4 root; copies
 *                           the live system (unsquashfs), configures it and installs grub: UEFI and BIOS
 *                           on x86-64, UEFI only on arm64. Mode "free": see freepart.c: one new ext4
 *                           partition in free space of a GPT disk, grub in EFI/LordOS on its ESP.
 *                           Mode "manual": see manualpart.c: the partitions the person chose on a
 *                           GPT disk, or on a new GPT on a blank disk (fp_blank; tableTag "blank-...") (delete, create, format or keep; mount points from a closed list:
 *                           /, /boot, /boot/efi, /home, /var, /var/lib, /var/log, /srv, /opt, swap, and
 *                           the bios_grub partition). Booted through Legacy BIOS (x86-64), both shared
 *                           modes use the disk's one bios_grub partition (or make a 1 MiB one), leave the
 *                           ESP alone and write GRUB i386-pc last, with sector 0 and bios_grub saved and
 *                           restored on failure (fp_bios_grub; AGENTS.md exception E1).
 *                           Progress: "LOG progress <phase> <done> <total>", phases partition,
 *                           copy, configure, bootloader.
 *   install-account <json>  the OVA image's first boot: same plan without disk, mode and swap. It only
 *                           works while /etc/lordos/first-account exists (tools/iso/build-ova.sh), and
 *                           does the install-run steps that make the person's account on the running
 *                           system; the setup account goes at the next boot (lordos-live-prep)
 *   install-reboot          reboots (only on the live system or after install-account, to finish the wizard)
 *
 * The unattended install (lord-autoinstall, autoinstall.c, docs/UNATTENDED.md) calls install-run's own code with
 * install_set_unattended(1) and three more fields, refused from anywhere else: passwordHash (a crypt(3) hash
 * the maintainer made, instead of password), sshKey (one authorized_keys line for the user) and autologin.
 *
 * The install-run JSON: { mode ("erase", the default, or "free"), disk, user, fullname, password,
 * hostname, lang, locale, timezone, kblayout, kbvariant, swap (MiB, 0 = no swap), and in mode free
 * freeStart, freeEnd (the region install-disks reported, which has to still be it), and in mode
 * manual tableTag (install-disks' one, which has to still be it), delete ("2,5"), create
 * ("root:S:E,home:S:E,swap:S:E,esp:S:E", sectors), rootPart, homePart, swapPart, espPart (existing
 * partition numbers), homeFormat, espFormat, and bootPart, varPart, varlibPart, varlogPart, srvPart,
 * optPart, fs ("root:ext4,var:xfs"), typed ({"sda3":"sda3"} for every existing partition it erases) },
 * and in every mode boot ("uefi"|"bios", required in free and manual: the live firmware), dryRun (check
 * everything, write nothing, answer the ordered list of writes) and acks (["W1",…]: exactly the Windows
 * warnings winprobe.c finds on the disk now), and eraseAppleEfi (true or false): on a MacBook Pro with a T1 chip
 * (t1mac.h) a plan that erases an EFI partition is refused without it, and on any other computer a plan with it is
 * refused. /var/tmp/lordos-install/contract.md has examples. Every
 * field is validated here (root), without
 * trusting the UI: the disk has to be in the install-disks list, names
 * pass strict expressions, the region has to be in SUPPORTED, the zone in zoneinfo and
 * the layout in xkb. The password never goes into an argv: it's hashed here with crypt(3)
 * (yescrypt, like Debian) and written to the new system's /etc/shadow. Every program
 * has a fixed path and its arguments are built by this file. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "install.h"
#include "freepart.h"
#include "manualpart.h"
#include "t1mac.h"
#include "../users/homedirs.h"
/* Windows, BitLocker, hibernation and dirty NTFS (agent C's winprobe.c). WINPROBE HOOK: until it is in
 * the tree, no disk has warnings, so any acknowledgement is refused as not matching. */
#if defined(__has_include)
#if __has_include("winprobe.h")
#include "winprobe.h"
#define HAVE_WINPROBE 1
#endif
#endif
#ifndef HAVE_WINPROBE
#define HAVE_WINPROBE 0
#endif
#if HAVE_WINPROBE
/* The one place that decides whether winprobe may use #122's read-only ntfs3 probe mount (E-C1, being
 * asked): 0 makes hibernation, dirty and the Windows folder unknown, which counts as a warning. */
#define INSTALL_WP_FLAGS WP_MOUNT
static WpDisk v_wp;                         /* the disk's warnings as install-run found them (dry run) */
#endif
#include "../hw/tabletpower.h"
#include "../localename.h"
#include "../pkg/grubmeta.h"
#include "../pkg/efifallback.h"
#include "../hw/macwifi.h"

#include <crypt.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <libgen.h>
#include <limits.h>
#include <pwd.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/reboot.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <unistd.h>

#define LIVE_MEDIUM "/run/live/medium"
#define SQUASHFS    LIVE_MEDIUM "/live/filesystem.squashfs"
#ifndef TARGET                               /* tests: install_plan_test.c and macwifi_carry_test.c, folders of their own; no rule of the build sets it for lord-sessiond */
#define TARGET      "/run/lordos-install/target"
#endif
#ifndef MW_LIVE
#define MW_LIVE     ""                       /* the live system's root, for mac_wifi_carry */
#endif
#define MIN_DISK    FSP_MIN_BYTES              /* 8 GiB */
/* The OVA's first boot: pending, then done (lordos-live-prep removes the setup account and this file) */
#define FIRST_ACCOUNT       "/etc/lordos/first-account"
#define FIRST_ACCOUNT_DONE  "/etc/lordos/first-account.done"

/* What the architecture decides. x86-64: a BIOS boot partition and grub for both firmwares; arm64 is
 * UEFI only. The root partition's GPT type is the architecture's own (Linux root, x86-64 or ARM64). */
#if defined(__x86_64__)
#define INSTALL_BIOS     1
#define GRUB_EFI_TARGET  "--target=x86_64-efi"
#define GRUB_EFI_FILE    "grubx64.efi"
/* The Linux option for a 64-bit system on a 32-bit EFI, in the installed system as on the live ISO (tools/iso/build.sh):
 * Linux never calls the firmware once it runs. Debian's kernels (6.12, 7.3) crash in the first call on many starts there
 * when the computer has more than 2 GB, and nothing LordOS needs comes from it (docs/ISO.md, "Starts that stop"). Without
 * the firmware's variables no entry of LordOS's can be added: it starts from EFI/BOOT there, or not at all. */
#define EFI32_KERNEL_OPTION "efi=noruntime"
#define GRUB_EFI32_TARGET "--target=i386-efi"  /* the same 64-bit system on a computer whose firmware is 32-bit (fp_efi32) */
#elif defined(__aarch64__)
#define INSTALL_BIOS     0
#define GRUB_EFI_TARGET  "--target=arm64-efi"
#define GRUB_EFI_FILE    "grubaa64.efi"
#else
#error "the disk installer knows x86-64 and arm64"
#endif

static const char *dmi_root;              /* NULL: this computer (the tests point t1mac() at a made-up one) */
static const char *fw_root;               /* the same for fp_efi32() */
static const char *deb_root = "";         /* the live system (the tests: a made-up GRUBMETA_DEB_DIR) */

/* The GRUB for the UEFI this live system booted with. Root reads the firmware's word size itself (fp_efi32): it is no
 * field of the plan. file: its name in EFI/LordOS. */
typedef struct { const char *target, *file, *source, *entry; } GrubEfi;
static const GrubEfi *grub_efi(void) {
    static const GrubEfi native = { GRUB_EFI_TARGET, GRUB_EFI_FILE, "EFI/" FP_BOOT_FOLDER "/" GRUB_EFI_FILE, "\\EFI\\" FP_BOOT_FOLDER "\\" GRUB_EFI_FILE };
#ifdef GRUB_EFI32_TARGET
    static const GrubEfi efi32 = { GRUB_EFI32_TARGET, EFIFB_GRUB_IA32, "EFI/" FP_BOOT_FOLDER "/" EFIFB_GRUB_IA32, "\\EFI\\" FP_BOOT_FOLDER "\\" EFIFB_GRUB_IA32 };
    if (fp_booted_uefi() && fp_efi32(fw_root)) return &efi32;
#else
    (void)fw_root;                        /* a 32-bit EFI only starts a 64-bit system on x86-64 */
#endif
    return &native;
}
static int is_efi32(void) { return strcmp(grub_efi()->file, GRUB_EFI_FILE) != 0; }
/* Beside another system, does GRUB draw only through the firmware's GOP (see where /etc/default/grub is written)? Not on
 * a 32-bit EFI: Apple's of 2006 to 2008 is EFI 1.10, whose graphics are UGA, and GOP alone would leave the menu and the
 * kernel without a picture there. all_video, GRUB's default, tries both (docs/ISO.md has the source). */
static int grub_gop_only(int shared, int bios_shared) { return shared && !bios_shared && !is_efi32(); }
/* /etc/default/grub of the new system. GRUB_CMDLINE_LINUX and not _DEFAULT for a 32-bit EFI's option: the recovery
 * entries take only the first. Every later update-grub (a kernel update, a person's) reads it from here. */
static int grub_defaults(char *b, size_t n, int shared, int gop_only, int splash, int prober, int theme) {
    const char *extra = "";
#ifdef GRUB_EFI32_TARGET
    if (is_efi32()) extra = EFI32_KERNEL_OPTION;
#endif
    int w = snprintf(b, n,
           "# generated by the LordOS installer\nGRUB_DEFAULT=0\nGRUB_TIMEOUT=%d\nGRUB_DISTRIBUTOR=LordOS\n"
           "GRUB_CMDLINE_LINUX_DEFAULT=\"quiet %sloglevel=3\"\nGRUB_CMDLINE_LINUX=\"%s\"\nGRUB_DISABLE_OS_PROBER=%s\n"
           "GRUB_GFXMODE=auto\nGRUB_GFXPAYLOAD_LINUX=keep\n%s%s",
           shared ? 5 : 2,
           splash ? "splash vt.global_cursor_default=0 " : "",
           extra,
           prober ? "false" : "true",
           gop_only ? "GRUB_VIDEO_BACKEND=efi_gop\n" : "",
           theme ? "GRUB_TERMINAL_OUTPUT=gfxterm\nGRUB_THEME=/usr/share/grub/themes/lordos/theme.txt\n" : "");
    return w < 0 || (size_t)w >= n ? -1 : 0;
}
/* The firmware for grubmeta_pkg(): 0 Legacy BIOS, 1 UEFI, 32 a 32-bit EFI */
static int grub_meta_efi(void) { return is_efi32() ? 32 : fp_booted_uefi(); }

#ifdef FP_TEST
static int test_live;                     /* the tests' live system, and the one disk it lists (install_plan_test.c) */
#endif
static int is_live(void) {
#ifdef FP_TEST
    if (test_live) return 1;
#endif
    return access(SQUASHFS, R_OK) == 0;
}
static int is_first_account(void) { return access(FIRST_ACCOUNT, F_OK) == 0; }

/* ---- utilities ---- */

/* Bounded copy (without snprintf("%s"), which gcc flags with -Wformat-truncation). */
static void cpy(char *d, size_t n, const char *s) {
    size_t l = strnlen(s, n - 1);
    memcpy(d, s, l);
    d[l] = 0;
}

static int read_line(const char *path, char *out, size_t n) {
    FILE *f = fopen(path, "r");
    out[0] = 0;
    if (!f) return -1;
    if (!fgets(out, (int)n, f)) out[0] = 0;
    fclose(f);
    out[strcspn(out, "\n")] = 0;
    size_t l = strlen(out);                     /* no trailing spaces (model from /sys) */
    while (l && out[l - 1] == ' ') out[--l] = 0;
    return 0;
}

static void json_str(FILE *f, const char *s) {
    fputc('"', f);
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') fprintf(f, "\\%c", c);
        else if (c < 0x20) fprintf(f, "\\u%04x", c);
        else fputc(c, f);
    }
    fputc('"', f);
}

static int write_file(const char *path, const char *text, mode_t mode) {
    char tmp[PATH_MAX];
    snprintf(tmp, sizeof tmp, "%s.lordos-tmp", path);
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, mode);
    if (fd < 0) return -1;
    size_t n = strlen(text), off = 0;
    while (off < n) { ssize_t w = write(fd, text + off, n - off); if (w <= 0) { close(fd); unlink(tmp); return -1; } off += (size_t)w; }
    fchmod(fd, mode);
    if (close(fd) || rename(tmp, path)) { unlink(tmp); return -1; }
    return 0;
}

static int writef(const char *path, mode_t mode, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static int writef(const char *path, mode_t mode, const char *fmt, ...) {
    char *buf = NULL;
    va_list ap;
    va_start(ap, fmt);
    int r = vasprintf(&buf, fmt, ap);
    va_end(ap);
    if (r < 0) return -1;
    r = write_file(path, buf, mode);
    free(buf);
    return r;
}

/* "/dev/mapper/NAME" whose node is missing: "/dev/dm-N" when a device-mapper device has that name. */
static int dm_by_name(const char *dev, char *out, size_t n) {
    if (strncmp(dev, "/dev/mapper/", 12) || !dev[12] || strchr(dev + 12, '/')) return 0;
    DIR *d = opendir("/sys/block");
    struct dirent *e;
    int found = 0;
    while (d && !found && (e = readdir(d))) {
        if (strncmp(e->d_name, "dm-", 3) || strlen(e->d_name) > 16) continue;
        char p[64], name[160] = "";
        snprintf(p, sizeof p, "/sys/block/%s/dm/name", e->d_name);
        FILE *f = fopen(p, "r");
        if (f && fgets(name, sizeof name, f)) { name[strcspn(name, "\n")] = 0; if (!strcmp(name, dev + 12)) { snprintf(out, n, "/dev/%s", e->d_name); found = 1; } }
        if (f) fclose(f);
    }
    if (d) closedir(d);
    return found;
}

/* Disk (sda, nvme0n1…) holding the live medium, or "". */
static void live_disk(char *out, size_t n) {
    out[0] = 0;
    FILE *f = fopen("/proc/self/mounts", "r");
    char dev[256], mnt[256], line[1024];
    while (f && fgets(line, sizeof line, f)) {
        if (sscanf(line, "%255s %255s", dev, mnt) == 2 && !strcmp(mnt, LIVE_MEDIUM)) {
            char real[PATH_MAX], sys[PATH_MAX], rs[PATH_MAX];
            /* Ventoy mounts the medium from /dev/mapper/ventoy, a node made in its initramfs that the running system
             * doesn't have: the dm device is found by its name in /sys/block/dm-N/dm/name instead (#333) */
            if (!realpath(dev, real) && !dm_by_name(dev, real, sizeof real)) break;
            const char *b = strrchr(real, '/') ? strrchr(real, '/') + 1 : real;
            /* booted through a device-mapper layer (Ventoy maps its USB partition as /dev/mapper/ventoy): the
             * medium is the disk under it, so that disk is left out like any live medium (#333) */
            char slave[256] = "";
            if (!strncmp(b, "dm-", 3) && strlen(b) < 32) {
                char sd[64];
                snprintf(sd, sizeof sd, "/sys/class/block/%s/slaves", b);
                DIR *dd = opendir(sd);
                struct dirent *de;
                while (dd && (de = readdir(dd))) if (de->d_name[0] != '.') { snprintf(slave, sizeof slave, "%s", de->d_name); break; }
                if (dd) closedir(dd);
                if (slave[0]) b = slave;
            }
            int w = snprintf(sys, sizeof sys, "/sys/class/block/%s", b);
            if (w < 0 || (size_t)w >= sizeof sys || !realpath(sys, rs)) { cpy(out, n, b); break; }
            char part[PATH_MAX + 16];
            w = snprintf(part, sizeof part, "%s/partition", rs);
            if (w > 0 && (size_t)w < sizeof part && access(part, F_OK) == 0) { char *p = dirname(rs); cpy(out, n, strrchr(p, '/') + 1); }
            else cpy(out, n, b);
            break;
        }
    }
    if (f) fclose(f);
}

static int disk_name_ok(const char *d) {
    static const char *const skip[] = { "loop", "ram", "zram", "sr", "dm-", "md", "fd", "nbd", NULL };
    size_t n = strlen(d);
    if (!n || n > 31) return 0;
    for (const char *p = d; *p; p++) if (!isalnum((unsigned char)*p)) return 0;
    for (int i = 0; skip[i]; i++) if (!strncmp(d, skip[i], strlen(skip[i]))) return 0;
    return 1;
}

typedef struct { char name[32], model[96], vendor[64], transport[16]; unsigned long long size; int removable; } Disk;

#ifdef FP_TEST
static Disk test_disk;
#endif

/* Installable disks, with the live medium left out. */
static int list_disks(Disk *out, int max) {
#ifdef FP_TEST
    if (test_live) { out[0] = test_disk; return 1; }
#endif
    char live[32];
    live_disk(live, sizeof live);
    DIR *d = opendir("/sys/block");
    int n = 0;
    struct dirent *e;
    while (d && (e = readdir(d)) && n < max) {
        if (!disk_name_ok(e->d_name) || !strcmp(e->d_name, live)) continue;
        char p[PATH_MAX], v[128], real[PATH_MAX];
        snprintf(p, sizeof p, "/sys/block/%s/device", e->d_name);
        if (access(p, F_OK)) continue;                          /* no real device */
        Disk *k = &out[n];
        memset(k, 0, sizeof *k);
        cpy(k->name, sizeof k->name, e->d_name);
        snprintf(p, sizeof p, "/sys/block/%s/size", e->d_name);
        read_line(p, v, sizeof v);
        k->size = strtoull(v, NULL, 10) * 512ull;
        if (!k->size) continue;
        snprintf(p, sizeof p, "/sys/block/%s/ro", e->d_name);
        read_line(p, v, sizeof v);
        if (v[0] == '1') continue;                              /* read-only */
        snprintf(p, sizeof p, "/sys/block/%s/removable", e->d_name);
        read_line(p, v, sizeof v);
        k->removable = v[0] == '1';
        snprintf(p, sizeof p, "/sys/block/%s/device/model", e->d_name);
        read_line(p, k->model, sizeof k->model);
        snprintf(p, sizeof p, "/sys/block/%s/device/vendor", e->d_name);
        read_line(p, k->vendor, sizeof k->vendor);
        snprintf(p, sizeof p, "/sys/block/%s", e->d_name);
        const char *t = "sata";
        if (realpath(p, real)) {
            if (strstr(real, "/usb")) t = "usb";
            else if (!strncmp(e->d_name, "nvme", 4)) t = "nvme";
            else if (!strncmp(e->d_name, "mmcblk", 6)) t = "mmc";
            else if (!strncmp(e->d_name, "vd", 2) || strstr(real, "/virtio")) t = "virtio";
        }
        cpy(k->transport, sizeof k->transport, t);
        n++;
    }
    if (d) closedir(d);
    return n;
}

static void part_path(const char *disk, int num, char *out, size_t n) {
    size_t l = strlen(disk);
    snprintf(out, n, "/dev/%s%s%d", disk, l && isdigit((unsigned char)disk[l - 1]) ? "p" : "", num);
}

/* ---- install-disks ---- */

/* Value of KEY="…" in an lsblk -P line. */
static void pair(const char *line, const char *key, char *out, size_t n) {
    out[0] = 0;
    char k[40];
    snprintf(k, sizeof k, "%s=\"", key);
    const char *p = strstr(line, k);
    if (p && (p == line || p[-1] == ' ')) {
        p += strlen(k);
        size_t i = 0;
        while (*p && *p != '"' && i + 1 < n) out[i++] = *p++;
        out[i] = 0;
    }
}

void install_act_disks(const AdminReq *r, const char *arg, size_t len) {
    (void)r; (void)arg; (void)len;
    if (!is_live()) { admin_err("install.liveOnly", NULL); return; }
    Disk disks[32];
    int n = list_disks(disks, 32);
    for (int i = 0; i < n; i++) {
        Disk *k = &disks[i];
        char dev[48], out[16384];
        int w = snprintf(dev, sizeof dev, "/dev/%s", k->name);
        if (w < 0 || (size_t)w >= sizeof dev) continue;
        const char *const argv[] = { "/usr/bin/lsblk", "-n", "-P", "-b", "-o", "NAME,TYPE,FSTYPE,LABEL,SIZE", dev, NULL };
        if (admin_run_capture(argv, out, sizeof out) != 0) out[0] = 0;
        char *js = NULL;
        size_t jl = 0;
        FILE *f = open_memstream(&js, &jl);
        if (!f) continue;
        fprintf(f, "{\"name\":"); json_str(f, k->name);
        fprintf(f, ",\"path\":"); json_str(f, dev);
        fprintf(f, ",\"size\":%llu,\"model\":", k->size); json_str(f, k->model);
        fprintf(f, ",\"vendor\":"); json_str(f, k->vendor);
        fprintf(f, ",\"transport\":"); json_str(f, k->transport);
        fprintf(f, ",\"removable\":%s,\"usable\":%s", k->removable ? "true" : "false", k->size >= MIN_DISK ? "true" : "false");
        static MppProbe mp;
        char espname[48] = "";
        unsigned espnum = 0;
        mpp_probe(k->name, &mp);
        if (mp.fp.esps == 1) { fsp_esp_count(&mp.fp.table, &espnum); fsp_part_path(k->name, espnum, espname, sizeof espname); }
        fprintf(f, ",\"ptable\":"); json_str(f, fsp_mbr_name(mp.fp.facts.mbr));
        fprintf(f, ",\"esp\":%s,\"espPart\":", mp.fp.esps > 0 ? "true" : "false"); json_str(f, espname);
        fprintf(f, ",\"freeStart\":%llu,\"freeEnd\":%llu,\"freeBytes\":%llu,\"freeOk\":%s,\"freeWhy\":",
                (unsigned long long)mp.fp.region.start, (unsigned long long)mp.fp.region.end, (unsigned long long)mp.fp.region.bytes, mp.fp.why ? "false" : "true");
        json_str(f, mp.fp.why ? mp.fp.why : "");
        /* manual partitioning (manualpart.c): the table in sectors, and its tag for install-run */
        fprintf(f, ",\"lsec\":%u,\"first\":%llu,\"last\":%llu,\"tableTag\":", mp.fp.table.lsec,
                (unsigned long long)mp.fp.table.first, (unsigned long long)mp.fp.table.last);
        json_str(f, mp.why ? "" : mp.tag);
        fprintf(f, ",\"manualOk\":%s,\"manualWhy\":", mp.why ? "false" : "true");
        json_str(f, mp.why ? mp.why : "");
        /* what holds the disk, when something does (#333: the person needs the partition and what holds it) */
        { FpBusy bz;
          if (fp_busy_what(k->name, &bz)) {
              fprintf(f, ",\"busy\":{\"part\":"); json_str(f, bz.part);
              fprintf(f, ",\"how\":"); json_str(f, bz.how);
              fprintf(f, ",\"at\":"); json_str(f, bz.at);
              fputc('}', f);
          } }
        /* the firmware the live system booted with, the disk's bios_grub partition (0 none, -1 several), whether
         * the free space mode makes one, and the file systems a new partition may get */
        { unsigned bn = 0;
          int bc = mp.facts.table_ok ? fsp_bios_count(&mp.fp.table, &bn) : 0;
          fprintf(f, ",\"firmware\":\"%s\",\"biosPart\":%d,\"biosNeeded\":%s,\"fsAvail\":[\"ext4\"%s%s]",
                  mp.facts.uefi ? "uefi" : "bios", bc > 1 ? -1 : (int)bn,
                  !mp.fp.why && mp.fp.choice.bios_new ? "true" : "false",
                  mp.facts.fs_avail & 1u << MP_FS_XFS ? ",\"xfs\"" : "", mp.facts.fs_avail & 1u << MP_FS_BTRFS ? ",\"btrfs\"" : ""); }
#if HAVE_WINPROBE
        static WpDisk wp;
        winprobe_disk(k->name, INSTALL_WP_FLAGS, &wp);
        winprobe_json_disk(f, &wp);
#endif
        if (is_efi32()) fprintf(f, ",\"efi32\":true");           /* only then: no boot entry is added, and the wizard promises none */
        if (t1mac(dmi_root)) fprintf(f, ",\"appleEfi\":true");
        fprintf(f, ",\"parts\":[");
        int first = 1;
        for (char *l = out, *next; l && *l; l = next) {
            next = strchr(l, '\n');
            if (next) *next++ = 0;
            char name[64], type[16], fs[32], label[64], size[32];
            pair(l, "NAME", name, sizeof name); pair(l, "TYPE", type, sizeof type);
            pair(l, "FSTYPE", fs, sizeof fs); pair(l, "LABEL", label, sizeof label); pair(l, "SIZE", size, sizeof size);
            if (strcmp(type, "part")) continue;
            fprintf(f, "%s{\"name\":", first ? "" : ","); json_str(f, name);
            fprintf(f, ",\"fstype\":"); json_str(f, fs);
            fprintf(f, ",\"label\":"); json_str(f, label);
            fprintf(f, ",\"size\":%llu", strtoull(size, NULL, 10));
#if HAVE_WINPROBE
            winprobe_json_part(f, winprobe_find(&wp, name));
#endif
            /* the table's own entry for it, when the table could be believed */
            for (int q = 0; !mp.why && q < mp.fp.table.n; q++) {
                char pp[48];
                fsp_part_path(k->name, mp.fp.table.p[q].num, pp, sizeof pp);
                if (strcmp(strrchr(pp, '/') + 1, name)) continue;
                const FspPart *tp = &mp.fp.table.p[q];
                fprintf(f, ",\"num\":%u,\"start\":%llu,\"end\":%llu,\"esp\":%s,\"biosboot\":%s,\"fs\":", tp->num,
                        (unsigned long long)tp->start, (unsigned long long)tp->end, tp->esp ? "true" : "false", tp->bios ? "true" : "false");
                json_str(f, mp.facts.fstype[tp->num]);
                if (tp->esp) {
                    char names[8][33];
                    int nl = mpp_esp_loaders(pp, names, 8);
                    fprintf(f, ",\"loaders\":[");
                    for (int z = 0; z < nl; z++) { if (z) fputc(',', f); json_str(f, names[z]); }
                    fputc(']', f);
                }
            }
            fputc('}', f);
            first = 0;
        }
        fprintf(f, "]}");
        fclose(f);
        /* a line holds at most ADMIN_LINE_MAX (#280: seven partitions didn't fit the old 1200 bytes and the disk
         * vanished from the list): a disk whose description is longer still goes in it, as one that can't be used */
        if (js && jl + 64 > ADMIN_LINE_MAX) {
            free(js);
            js = NULL;
            f = open_memstream(&js, &jl);
            if (!f) continue;
            fprintf(f, "{\"name\":"); json_str(f, k->name);
            fprintf(f, ",\"path\":"); json_str(f, dev);
            fprintf(f, ",\"size\":%llu,\"model\":", k->size); json_str(f, k->model);
            fprintf(f, ",\"vendor\":"); json_str(f, k->vendor);
            fprintf(f, ",\"transport\":"); json_str(f, k->transport);
            fprintf(f, ",\"removable\":%s,\"usable\":false,\"freeOk\":false,\"manualOk\":false,\"parts\":[],"
                       "\"listWhy\":\"install.diskTooManyParts\"}", k->removable ? "true" : "false");
            fclose(f);
        }
        if (js) admin_say("LOG", "%s", js);
        free(js);
    }
    admin_say("OK", "%d", n);   /* i18n-ok */
}

/* ---- flat JSON of install-run ---- */

#define PLAN_TYPED_MAX 32
typedef struct { char mode[16], disk[32], user[33], fullname[128], password[257], hostname[64], lang[16], locale[64], timezone[64], kblayout[24], kbvariant[40]; long swap; unsigned long long free_start, free_end;
                 /* the unattended install only (install_set_unattended) */
                 char password_hash[256], ssh_key[1024]; int autologin, has_extra;
                 /* mode manual (manual.c): partitions to delete and create, the roles of existing ones */
                 char del[MP_LIST_MAX + 1], create[MP_LIST_MAX + 1], table_tag[64], fs[MP_LIST_MAX + 1];
                 long part[MP_ROLES]; int home_format, esp_format;
                 /* every mode: the firmware the wizard saw ("uefi"/"bios"), a dry run, the warnings the person
                  * acknowledged ("W1,W3", from the JSON array), and the names typed for erased partitions */
                 char boot[8], acks[32]; int dry_run, nacks;
                 int mac_wifi_asked;    /* "Not now" to Broadcom's driver in the live session: only a note in the new settings */
                 int erase_apple_efi;     /* -1 absent; 1: "I know what erasing the EFI partition of this T1 Mac turns off" */
                 struct { char part[40], typed[40]; } typed[PLAN_TYPED_MAX]; int ntyped; } Plan;

static int unattended;
void install_set_unattended(int on) { unattended = on; }

/* A crypt(3) hash as /etc/shadow keeps it: yescrypt ($y$, Debian's default) or SHA-512 ($6$), only the
 * characters crypt uses, and one crypt itself accepts as a setting. */
int install_hash_ok(const char *h) {
    size_t n = strlen(h);
    if (n < 20 || n > 255) return 0;
    if (strncmp(h, "$y$", 3) && strncmp(h, "$6$", 3)) return 0;
    for (const char *p = h; *p; p++) if (!isalnum((unsigned char)*p) && !strchr("./$", *p)) return 0;
    struct crypt_data cd;
    memset(&cd, 0, sizeof cd);
    const char *out = crypt_r("lordos-hash-check", h, &cd);
    int ok = out && out[0] == '$' && !strncmp(out, h, 3);
    explicit_bzero(&cd, sizeof cd);
    return ok;
}

/* One authorized_keys line: a known key type, base64, an optional comment; no options, no control characters. */
int install_ssh_key_ok(const char *k) {
    static const char *const types[] = { "ssh-ed25519 ", "ssh-rsa ", "ecdsa-sha2-nistp256 ", "ecdsa-sha2-nistp384 ", "ecdsa-sha2-nistp521 ", "sk-ssh-ed25519@openssh.com ", NULL };
    size_t n = strlen(k);
    if (n < 40 || n > 1000) return 0;
    const char *b = NULL;
    for (int i = 0; types[i]; i++) if (!strncmp(k, types[i], strlen(types[i]))) b = k + strlen(types[i]);
    if (!b) return 0;
    const char *e = b;
    while (isalnum((unsigned char)*e) || *e == '+' || *e == '/' || *e == '=') e++;
    if (e - b < 16 || (*e && *e != ' ')) return 0;
    for (const char *p = k; *p; p++) if ((unsigned char)*p < 0x20 || *p == 0x7f) return 0;
    return 1;
}

/* Reads a JSON string (with escapes and \uXXXX → UTF-8). Returns the pointer past the closing quote. */
static const char *jstring(const char *p, char *out, size_t n, int *ok) {
    size_t o = 0;
    if (*p != '"') { *ok = 0; return p; }
    for (p++; *p && *p != '"'; p++) {
        unsigned cp = (unsigned char)*p;
        if (*p == '\\') {
            p++;
            switch (*p) {
            case 'n': cp = '\n'; break; case 't': cp = '\t'; break; case 'r': cp = '\r'; break;
            case 'b': cp = '\b'; break; case 'f': cp = '\f'; break;
            case 'u': {
                char h[5] = { 0 };
                for (int i = 0; i < 4; i++) { if (!isxdigit((unsigned char)p[1 + i])) { *ok = 0; return p; } h[i] = p[1 + i]; }
                cp = (unsigned)strtoul(h, NULL, 16);
                p += 4;
                if (cp >= 0xd800 && cp < 0xe000) { *ok = 0; return p; }      /* no surrogate pairs */
                break;
            }
            case 0: *ok = 0; return p;
            default: cp = (unsigned char)*p;
            }
        }
        char u[4];
        int ul = 1;
        if (cp < 0x80 || (unsigned char)p[0] >= 0x80) u[0] = (char)cp;          /* UTF-8 bytes as-is */
        else if (cp < 0x800) { u[0] = (char)(0xc0 | cp >> 6); u[1] = (char)(0x80 | (cp & 63)); ul = 2; }
        else { u[0] = (char)(0xe0 | cp >> 12); u[1] = (char)(0x80 | ((cp >> 6) & 63)); u[2] = (char)(0x80 | (cp & 63)); ul = 3; }
        if (o + (size_t)ul >= n) { *ok = 0; return p; }
        memcpy(out + o, u, (size_t)ul);
        o += (size_t)ul;
    }
    if (*p != '"') { *ok = 0; return p; }
    out[o] = 0;
    return p + 1;
}

static int parse_plan(const char *s, Plan *pl) {
    memset(pl, 0, sizeof *pl);
    pl->erase_apple_efi = -1;
    int ok = 1;
    const char *p = s;
    while (isspace((unsigned char)*p)) p++;
    if (*p++ != '{') return -1;
    while (ok) {
        while (isspace((unsigned char)*p) || *p == ',') p++;
        if (*p == '}') break;
        char key[32];
        p = jstring(p, key, sizeof key, &ok);
        while (isspace((unsigned char)*p)) p++;
        if (!ok || *p++ != ':') return -1;
        while (isspace((unsigned char)*p)) p++;
        /* the mode decides whether a disk gets erased: it is a string, once, or the plan is refused */
        if (!strcmp(key, "mode") && (*p != '"' || pl->mode[0])) return -1;
        /* the same for the T1 acknowledgement: true or false, once */
        if (!strcmp(key, "eraseAppleEfi")) {
            if (pl->erase_apple_efi >= 0 || (strncmp(p, "true", 4) && strncmp(p, "false", 5))) return -1;
            pl->erase_apple_efi = p[0] == 't';
        }
        if (*p == '[') {
            /* acks: ["W1","W3"], once, at most four distinct W1..W4 */
            if (strcmp(key, "acks") || pl->nacks || pl->acks[0]) return -1;
            p++;
            int any = 0;
            for (;;) {
                while (isspace((unsigned char)*p)) p++;
                if (*p == ']') { p++; break; }
                if (any) { if (*p++ != ',') return -1; while (isspace((unsigned char)*p)) p++; }
                char id[8];
                p = jstring(p, id, sizeof id, &ok);
                if (!ok || strlen(id) != 2 || id[0] != 'W' || id[1] < '1' || id[1] > '4' || pl->nacks >= 4) return -1;
                if (strstr(pl->acks, id)) return -1;
                if (pl->acks[0]) strcat(pl->acks, ",");
                strcat(pl->acks, id);
                pl->nacks++;
                any = 1;
            }
            continue;
        }
        if (*p == '{') {
            /* typed: {"sda3":"sda3",...}, once, flat strings only */
            if (strcmp(key, "typed") || pl->ntyped) return -1;
            p++;
            int any = 0;
            for (;;) {
                while (isspace((unsigned char)*p)) p++;
                if (*p == '}') { p++; break; }
                if (any) { if (*p++ != ',') return -1; while (isspace((unsigned char)*p)) p++; }
                if (pl->ntyped >= PLAN_TYPED_MAX) return -1;
                p = jstring(p, pl->typed[pl->ntyped].part, sizeof pl->typed[0].part, &ok);
                while (isspace((unsigned char)*p)) p++;
                if (!ok || *p++ != ':') return -1;
                while (isspace((unsigned char)*p)) p++;
                p = jstring(p, pl->typed[pl->ntyped].typed, sizeof pl->typed[0].typed, &ok);
                if (!ok) return -1;
                for (int i = 0; i < pl->ntyped; i++) if (!strcmp(pl->typed[i].part, pl->typed[pl->ntyped].part)) return -1;
                pl->ntyped++;
                any = 1;
            }
            continue;
        }
        if (*p == '"') {
            char val[1100];
            p = jstring(p, val, sizeof val, &ok);
            if (!ok) return -1;
            struct { const char *k; char *dst; size_t n; } f[] = {
                { "mode", pl->mode, sizeof pl->mode }, { "disk", pl->disk, sizeof pl->disk }, { "user", pl->user, sizeof pl->user },
                { "fullname", pl->fullname, sizeof pl->fullname }, { "password", pl->password, sizeof pl->password },
                { "hostname", pl->hostname, sizeof pl->hostname }, { "lang", pl->lang, sizeof pl->lang },
                { "locale", pl->locale, sizeof pl->locale }, { "timezone", pl->timezone, sizeof pl->timezone },
                { "kblayout", pl->kblayout, sizeof pl->kblayout }, { "kbvariant", pl->kbvariant, sizeof pl->kbvariant },
                { "passwordHash", pl->password_hash, sizeof pl->password_hash }, { "sshKey", pl->ssh_key, sizeof pl->ssh_key },
                { "delete", pl->del, sizeof pl->del }, { "create", pl->create, sizeof pl->create }, { "tableTag", pl->table_tag, sizeof pl->table_tag },
                { "fs", pl->fs, sizeof pl->fs }, { "boot", pl->boot, sizeof pl->boot },
            };
            if (!strcmp(key, "passwordHash") || !strcmp(key, "sshKey")) pl->has_extra = 1;
            for (size_t i = 0; i < sizeof f / sizeof *f; i++)
                if (!strcmp(key, f[i].k)) { if (strlen(val) >= f[i].n) return -1; cpy(f[i].dst, f[i].n, val); }
        } else if (isdigit((unsigned char)*p) || *p == '-') {
            char *end;
            long v = strtol(p, &end, 10);
            if (!strcmp(key, "swap")) pl->swap = v;
            for (int r = 0; r < MP_ROLES; r++) {
                char k[24];
                snprintf(k, sizeof k, "%sPart", mp_role_name((MpRole)r));
                if (!strcmp(key, k)) pl->part[r] = r == MP_BIOS ? -1 : v;     /* bios_grub is found, never named */
            }
            if (!strcmp(key, "freeStart") || !strcmp(key, "freeEnd")) {
                char *e2;
                errno = 0;
                unsigned long long u = strtoull(p, &e2, 10);
                if (*p == '-' || errno || e2 != end) return -1;
                *(key[4] == 'S' ? &pl->free_start : &pl->free_end) = u;
            }
            p = end;
        } else if (!strncmp(p, "true", 4) || !strncmp(p, "null", 4)) {
            if (!strcmp(key, "autologin")) { pl->has_extra = 1; pl->autologin = p[0] == 't'; }
            if (!strcmp(key, "homeFormat")) pl->home_format = p[0] == 't';
            if (!strcmp(key, "espFormat")) pl->esp_format = p[0] == 't';
            if (!strcmp(key, "dryRun")) pl->dry_run = p[0] == 't';
            if (!strcmp(key, "macWifiAsked")) pl->mac_wifi_asked = p[0] == 't';
            p += 4;
        } else if (!strncmp(p, "false", 5)) { if (!strcmp(key, "autologin")) pl->has_extra = 1; p += 5; }
        else return -1;
    }
    /* the unattended fields come only from lord-autoinstall; the interface can't send them */
    if (pl->has_extra && !unattended) return -1;
    return ok ? 0 : -1;
}

static int re_user(const char *s) {
    size_t n = strlen(s);
    if (!n || n > 32 || !(islower((unsigned char)s[0]) || s[0] == '_')) return 0;
    for (; *s; s++) if (!islower((unsigned char)*s) && !isdigit((unsigned char)*s) && *s != '_' && *s != '-') return 0;
    return 1;
}

static int re_host(const char *s) {
    size_t n = strlen(s);
    if (!n || n > 63 || s[0] == '-' || s[n - 1] == '-') return 0;
    for (; *s; s++) if (!islower((unsigned char)*s) && !isdigit((unsigned char)*s) && *s != '-') return 0;
    return 1;
}

static int re_simple(const char *s, size_t max, const char *extra, int allow_empty) {
    size_t n = strlen(s);
    if ((!n && !allow_empty) || n > max) return 0;
    for (; *s; s++) if (!isalnum((unsigned char)*s) && !strchr(extra, *s)) return 0;
    return 1;
}

static int locale_supported(const char *name) {
    return re_simple(name, 48, "_.-@", 0) && locale_supported_utf8(name);
}

/* NULL if `tz` names a zone in /usr/share/zoneinfo ("Australia/Melbourne"), or the error. */
static const char *timezone_check(const char *tz) {
    if (!re_simple(tz, 60, "/_+-", 0) || strstr(tz, "..") || tz[0] == '/') return "install.badTimezone";
    char p[PATH_MAX];
    struct stat st;
    snprintf(p, sizeof p, "/usr/share/zoneinfo/%s", tz);
    if (stat(p, &st) || !S_ISREG(st.st_mode)) return "install.unknownTimezone";
    return NULL;
}

/* What the person chose: the account, the computer's name, language, zone and keyboard. */
static const char *validate_person(Plan *pl) {
    static const char *const reserved[] = { "root", "daemon", "bin", "sys", "sync", "games", "man", "lp", "mail", "news", "uucp",
        "proxy", "www-data", "backup", "list", "irc", "nobody", "systemd-network", "messagebus", "pipewire", "sudo", "admin", NULL };
    if (!re_user(pl->user)) return "install.badUser";
    for (int i = 0; reserved[i]; i++) if (!strcmp(pl->user, reserved[i])) return "install.userReserved";
    struct passwd *pw = getpwnam(pl->user);
    if (pw && (strcmp(pl->user, "lordos") || is_first_account())) return "install.userTaken";
    for (const unsigned char *p = (const unsigned char *)pl->fullname; *p; p++) if (*p < 0x20 || *p == ':' || *p == ',' || *p == 0x7f) return "install.badFullName";
    /* a dry run writes nothing, so it needs no password: the installer's password is in a secret field
     * (lord.install.start) and only the real run takes it */
    if (!pl->dry_run && !pl->password[0] && !pl->password_hash[0]) return "install.noPassword";
    if (pl->password_hash[0] && (pl->password[0] || !install_hash_ok(pl->password_hash))) return "install.badPasswordHash";
    if (pl->ssh_key[0] && !install_ssh_key_ok(pl->ssh_key)) return "install.badSshKey";
    if (!re_host(pl->hostname)) return "install.badHostname";
    if (!re_simple(pl->lang, 10, "-", 0)) return "install.badLanguage";
    if (!locale_supported(pl->locale)) return "install.badRegion";
    const char *tz = timezone_check(pl->timezone);
    if (tz) return tz;
    char p[PATH_MAX];
    if (!re_simple(pl->kblayout, 20, "_", 0)) return "install.badKbLayout";
    snprintf(p, sizeof p, "/usr/share/X11/xkb/symbols/%s", pl->kblayout);
    if (access(p, R_OK)) return "install.unknownKbLayout";
    if (!re_simple(pl->kbvariant, 36, "_-", 1)) return "install.badKbVariant";
    return NULL;
}

/* The manual fields of the plan as manual.c takes them; -1 if one is malformed. */
static int manual_plan(const Plan *pl, MpPlan *m) {
    memset(m, 0, sizeof *m);
    for (int r = 0; r < MP_ROLES; r++) {
        if (pl->part[r] < 0 || pl->part[r] > FSP_MAX_PARTS) return -1;
        m->part[r] = (unsigned)pl->part[r];
    }
    if (mp_parse_delete(pl->del, m) || mp_parse_create(pl->create, m) || mp_parse_fs(pl->fs, m)) return -1;
    m->home_format = pl->home_format;
    m->esp_format = pl->esp_format;
    m->swap_file = pl->swap;
    return 0;
}

/* What validate() decided, for the dry run and the run itself. */
static MpPlan v_mpl;
static MppProbe v_mp;
static FpProbe v_fp;

/* The person typed the name of every existing partition the plan erases, and nothing else. */
static const char *typed_check(const Plan *pl, const MpPlan *m) {
    unsigned er[FSP_MAX_PARTS + MP_ROLES];
    int n = mp_erased(m, er, (int)(sizeof er / sizeof *er));
    if (pl->ntyped != n) return "install.typedMismatch";
    for (int i = 0; i < n; i++) {
        char path[48];
        fsp_part_path(pl->disk, er[i], path, sizeof path);
        const char *name = strrchr(path, '/') + 1;
        int found = 0;
        for (int k = 0; k < pl->ntyped; k++)
            if (!strcmp(pl->typed[k].part, name)) { if (strcmp(pl->typed[k].typed, name)) return "install.typedMismatch"; found = 1; }
        if (!found) return "install.typedMismatch";
    }
    return NULL;
}

/* The acknowledgements are exactly the warnings this side finds on the disk now. */
static const char *acks_check(const Plan *pl) {
#if HAVE_WINPROBE
    winprobe_disk(pl->disk, INSTALL_WP_FLAGS, &v_wp);
    return winprobe_acks_check(&v_wp, pl->acks);
#else
    return pl->acks[0] ? "install.warningNotAcknowledged" : NULL;      /* WINPROBE HOOK */
#endif
}

/* The firmware the wizard planned for is the one the live system booted with: required in the shared
 * modes, whose boot loader differs (EFI/LordOS + firmware entry, or GRUB i386-pc in bios_grub). */
static const char *boot_check(const Plan *pl, int uefi) {
    if (pl->boot[0] && strcmp(pl->boot, "uefi") && strcmp(pl->boot, "bios")) return "install.badPlan";
    /* lord-autoinstall plans without a person looking: it may leave boot out (the firmware is still this side's) */
    if (fsp_mode(pl->mode) != 0 && !pl->boot[0] && !unattended) return "install.badPlan";
    if (pl->boot[0] && (strcmp(pl->boot, "uefi") == 0) != (uefi != 0)) return "install.bootMismatch";
    return NULL;
}

/* On a MacBook Pro with a T1 chip (t1mac.h), a plan that erases an EFI partition (the whole disk, or that partition
 * deleted or formatted in mode manual) needs the acknowledgement of its own. `m` and `t`: the manual plan after
 * mp_decide and the disk's table, unused in the other modes. Any EFI partition counts, on any disk: asking once too
 * often costs a tick. On another computer nothing is asked, and the acknowledgement, which nobody could have been
 * shown there, makes the plan wrong. */
static const char *apple_efi_check(const Plan *pl, int t1, const MpPlan *m, const FspTable *t) {
    if (!t1) return pl->erase_apple_efi > 0 ? "install.badPlan" : NULL;
    int erases = fsp_mode(pl->mode) == 0;
    if (fsp_mode(pl->mode) == 2) {
        unsigned er[FSP_MAX_PARTS + MP_ROLES];
        int n = mp_erased(m, er, (int)(sizeof er / sizeof *er));
        for (int i = 0; i < n; i++)
            for (int k = 0; k < t->n; k++) if (t->p[k].num == er[i] && t->p[k].esp) erases = 1;
    }
    return erases && pl->erase_apple_efi != 1 ? "install.appleEfiNotAcknowledged" : NULL;
}

/* The .deb of pkg among those the live ISO keeps for the installer, under root ("" or TARGET): its path inside root.
 * 0 when there is exactly one. */
static int grub_deb(const char *root, const char *pkg, char *out, size_t n) {
    char dir[PATH_MAX];
    snprintf(dir, sizeof dir, "%s" GRUBMETA_DEB_DIR, root);
    DIR *d = opendir(dir);
    struct dirent *e;
    int found = 0;
    while (d && (e = readdir(d))) {
        size_t l = strlen(e->d_name);
        if (strncmp(e->d_name, pkg, strlen(pkg)) || e->d_name[strlen(pkg)] != '_' || l < 4 || strcmp(e->d_name + l - 4, ".deb")) continue;
        snprintf(out, n, GRUBMETA_DEB_DIR "/%s", e->d_name);
        found++;
    }
    if (d) closedir(d);
    return found == 1 ? 0 : -1;
}

/* A computer with a 32-bit EFI needs the 32-bit GRUB, which only waits as .deb files on the live ISO */
static int efi32_debs_ready(void) {
    char p[PATH_MAX];
    return !grub_deb(deb_root, GRUBMETA_IA32, p, sizeof p) && !grub_deb(deb_root, GRUBMETA_IA32_BIN, p, sizeof p) && !grub_deb(deb_root, GRUBMETA_IA32_RAW, p, sizeof p);
}

/* A 32-bit EFI finds LordOS in EFI/BOOT only (EFI32_KERNEL_OPTION: no entry), so beside another system that folder has to
 * be free, or an earlier LordOS's marked copy. Asked before anything is written; an EFI partition that can't be read is
 * refused too. After fp_probe or mpp_check, which choose the partition. */
static const char *efi32_boot_check(const Plan *pl) {
    const int mode = fsp_mode(pl->mode);
    if (!is_efi32() || mode == 0 || (mode == 2 && v_mpl.slot[MP_ESP].format)) return NULL;
    char esp[48];
    fsp_part_path(pl->disk, mode == 1 ? v_fp.choice.esp_num : v_mpl.slot[MP_ESP].num, esp, sizeof esp);
    int other = mpp_esp_has_boot(esp);
    if (other == 1) {
        int ours = mpp_esp_has_our_boot(esp, grub_efi()->source);
        other = ours < 0 ? -1 : !ours;
    }
    return other < 0 ? "install.manual.espUnreadable" : other ? "install.efi32BootTaken" : NULL;
}

static const char *validate(Plan *pl) {
    if (fsp_mode(pl->mode) < 0) return "install.badMode";
    Disk disks[32];
    int n = list_disks(disks, 32), found = 0;
    for (int i = 0; i < n; i++) if (!strcmp(disks[i].name, pl->disk)) { found = 1; if (disks[i].size < MIN_DISK) return "install.diskTooSmall"; }
    if (!found) return "install.diskNotListed";
    const char *why = validate_person(pl);
    if (why) return why;
    if (pl->swap < 0 || pl->swap > 16384) return "install.badSwap";
    if ((why = boot_check(pl, fp_booted_uefi()))) return why;
    if (is_efi32() && !efi32_debs_ready()) return "install.efi32Missing";     /* before anything is written */
    if (fsp_mode(pl->mode) == 1) {
        /* every rule of the free space mode, from the disk itself (freespace.c) */
        fp_probe(pl->disk, &v_fp);
        if (v_fp.why) return v_fp.why;
        if (!pl->free_start || pl->free_start != v_fp.choice.region.start || pl->free_end != v_fp.choice.region.end) return "install.free.diskChanged";
    }
    if (fsp_mode(pl->mode) != 2 && (pl->ntyped || pl->fs[0] || pl->del[0] || pl->create[0])) return "install.badPlan";
    if (fsp_mode(pl->mode) == 2) {
        /* every rule of manual partitioning, from the disk itself (manual.c) */
        if (manual_plan(pl, &v_mpl)) return "install.badPlan";
        const char *why2 = mpp_check(pl->disk, pl->table_tag, &v_mpl, &v_mp);
        if (why2) return why2;
        if ((why2 = typed_check(pl, &v_mpl))) return why2;
    }
    if ((why = efi32_boot_check(pl))) return why;
    if ((why = apple_efi_check(pl, t1mac(dmi_root), &v_mpl, &v_mp.fp.table))) return why;
    return acks_check(pl);
}
/* ---- install-run steps ---- */

static void progress(const char *phase, int done, int total) { admin_say("LOG", "progress %s %d %d", phase, done, total); }   /* i18n-ok */

static int run(const char *const argv[]) {
    int r = admin_run(argv);
    if (r) admin_log("install.stepFailed", "program", argv[0], "code", lerr_int(r), NULL);
    return r;
}

/* Program inside the new system: chroot TARGET argv... */
static int in_target(const char *const argv[]) {
    const char *full[24] = { "/usr/sbin/chroot", TARGET };
    int i = 0;
    for (; argv[i] && i < 21; i++) full[2 + i] = argv[i];
    full[2 + i] = NULL;
    return run(full);
}

/* unsquashfs with its percentage as progress of the copy phase. */
static int copy_system(void) {
    const char *const argv[] = { "/usr/bin/unsquashfs", "-f", "-percentage", "-d", TARGET, SQUASHFS, NULL };
    int p[2];
    if (pipe2(p, O_CLOEXEC)) return -1;
    pid_t pid = fork();
    if (pid == 0) {
        int null = open("/dev/null", O_RDWR);
        dup2(null, 0); dup2(p[1], 1); dup2(p[1], 2);
        syscall(SYS_close_range, 3, ~0u, 0);
        char *const env[] = { "PATH=/usr/sbin:/usr/bin:/sbin:/bin", "LANG=C.UTF-8", NULL };
        execve(argv[0], (char *const *)argv, env);
        _exit(127);
    }
    close(p[1]);
    if (pid < 0) { close(p[0]); return -1; }
    char buf[256];
    int last = -1, cur = 0, any = 0;
    ssize_t n;
    while ((n = read(p[0], buf, sizeof buf)) > 0)
        for (ssize_t i = 0; i < n; i++) {
            if (isdigit((unsigned char)buf[i])) { cur = cur * 10 + (buf[i] - '0'); any = 1; }
            else { if (any && cur <= 100 && cur != last) { progress("copy", cur, 100); last = cur; } cur = 0; any = 0; }
        }
    close(p[0]);
    int st = 0;
    waitpid(pid, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : 128;
}

static int uuid_of(const char *dev, char *out, size_t n) {
    const char *const argv[] = { "/usr/sbin/blkid", "-s", "UUID", "-o", "value", dev, NULL };
    char buf[128];
    if (admin_run_capture(argv, buf, sizeof buf)) return -1;
    buf[strcspn(buf, "\n")] = 0;
    if (!re_simple(buf, 64, "-", 0)) return -1;
    cpy(out, n, buf);
    return 0;
}

/* Changes a user's hash in the new system's etc/shadow (without going through argv). */
static int set_shadow(const char *user, const char *hash) {
    const char *path = TARGET "/etc/shadow";
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    char *out = NULL;
    size_t ol = 0;
    FILE *m = open_memstream(&out, &ol);
    char line[1024];
    size_t ul = strlen(user);
    int done = 0;
    while (m && fgets(line, sizeof line, f)) {
        char *c = strchr(line, ':');
        if (c && (size_t)(c - line) == ul && !strncmp(line, user, ul)) {
            char *rest = strchr(c + 1, ':');
            fprintf(m, "%s:%s%s", user, hash, rest ? rest : ":\n");
            done = 1;
        } else fputs(line, m);
    }
    fclose(f);
    if (!m) return -1;
    fclose(m);
    struct stat st;
    stat(path, &st);
    int r = done ? write_file(path, out, st.st_mode & 07777) : -1;
    if (!r) if (chown(path, st.st_uid, st.st_gid)) admin_log("install.chownWarning", NULL);
    explicit_bzero(out, ol);
    free(out);
    return r;
}

/* User's uid and gid in the new system's etc/passwd. */
static int target_ids(const char *user, uid_t *uid, gid_t *gid) {
    FILE *f = fopen(TARGET "/etc/passwd", "r");
    char line[1024];
    int ok = -1;
    size_t ul = strlen(user);
    while (f && ok && fgets(line, sizeof line, f)) {
        if (strncmp(line, user, ul) || line[ul] != ':') continue;
        unsigned u, g;
        if (sscanf(line + ul, ":%*[^:]:%u:%u:", &u, &g) == 2) { *uid = u; *gid = g; ok = 0; }
    }
    if (f) fclose(f);
    return ok;
}

static void umount_target(void) {
    static const char *const sub[] = { "/sys/firmware/efi/efivars", "/run", "/sys", "/proc", "/dev/pts", "/dev", "/boot/efi", "/home",
                                       "/opt", "/srv", "/var/log", "/var/lib", "/var", "/boot", "", NULL };
    sync();
    for (int i = 0; sub[i]; i++) {
        char p[PATH_MAX];
        snprintf(p, sizeof p, TARGET "%s", sub[i]);
        umount2(p, MNT_DETACH);
    }
}

static int bind(const char *what) {
    char p[PATH_MAX];
    snprintf(p, sizeof p, TARGET "%s", what);
    mkdir(p, 0755);
    if (mount(what, p, NULL, MS_BIND | MS_REC, NULL)) return -1;
    /* slave: whatever gets unmounted in here doesn't propagate to the live system (under systemd /run,
     * /dev and /sys are "shared": unmounting TARGET/run used to unmount /run/live/medium) */
    return mount(NULL, p, NULL, MS_REC | MS_SLAVE, NULL);
}

static int disk_busy(const char *disk) {
    char line[1024], part[40];
    int busy = 0;
    /* whole device names: "sdb" is not "sdba" */
    FILE *f = fopen("/proc/self/mounts", "r");
    while (f && !busy && fgets(line, sizeof line, f)) if (fp_dev_of_disk(line, disk, part, sizeof part)) busy = 1;
    if (f) fclose(f);
    f = fopen("/proc/swaps", "r");
    while (f && !busy && fgets(line, sizeof line, f)) if (fp_dev_of_disk(line, disk, part, sizeof part)) busy = 1;
    if (f) fclose(f);
    return busy;
}

/* Mode free: what a failed install has to give back. Empty in mode erase. */
static FpUndo undo;
static int undo_boot_folder;
/* LordOS's copy on the removable path, written because EFI/BOOT didn't exist (src/pkg/efifallback.h) */
static int undo_fallback;
/* Mode manual: the same, from manualpart.c. */
static MppResult mres;
/* Legacy BIOS on a shared disk: the first sector and the bios_grub partition as they were just before
 * GRUB i386-pc (AGENTS.md, exception E1) */
static FpBoot bootsave;

static void free_abort(void) {
    if (bootsave.active && fp_boot_restore(&bootsave)) admin_log("install.bios.notRestored", NULL);
    if (undo_fallback) {                        /* only ever ours: efifb_remove checks the marker and the hash */
        efifb_remove(TARGET "/boot/efi");
        undo_fallback = 0;
    }
    if (undo_boot_folder) {                     /* EFI/LordOS didn't exist before (freespace.c): it's all ours */
        const char *const a[] = { "/usr/bin/rm", "-rf", "--", TARGET "/boot/efi/EFI/" FP_BOOT_FOLDER, NULL };
        run(a);
        undo_boot_folder = 0;
    }
    if (!undo.active && !mres.undo.active) {
        /* deleted partitions were formatted over: their table entries can't honestly come back */
        if (mres.kept_new_table) admin_log("install.manual.tableKept", NULL);
        return;
    }
    umount_target();
    fp_undo(&undo);
    fp_undo(&mres.undo);
}

#define FAIL(...) do { free_abort(); admin_err(__VA_ARGS__, NULL); umount_target(); explicit_bzero(&pl, sizeof pl); return; } while (0)

/* The person's settings before the first start: what the wizard already asked */
static void first_settings(const char *path, const Plan *pl) {
    writef(path, 0600, "{\n  \"language\": \"%s\",\n  \"keyboards\": [{ \"layout\": \"%s\", \"variant\": \"%s\" }],\n  \"keyboardIndex\": 0%s\n}\n", pl->lang, pl->kblayout, pl->kbvariant,
           pl->mac_wifi_asked ? ",\n  \"macWifi\": { \"asked\": true }" : "");
}

/* The steps both ways of making the person's account share, under TARGET: the new system in
 * install-run, the running one (a bind mount) in install-account. Returns an error code or NULL. */
static const char *setup_person(Plan *pl, int *step, int steps) {
    writef(TARGET "/etc/hostname", 0644, "%s\n", pl->hostname);
    writef(TARGET "/etc/hosts", 0644, "127.0.0.1\tlocalhost\n127.0.1.1\t%s\n::1\tlocalhost ip6-localhost ip6-loopback\n", pl->hostname);

    /* a kept /home (mode manual) may already have this user's folder: it stays, with its files */
    char home[PATH_MAX];
    struct stat hst;
    snprintf(home, sizeof home, TARGET "/home/%s", pl->user);
    const int had_home = lstat(home, &hst) == 0;
    if (had_home && !S_ISDIR(hst.st_mode)) return "install.manual.homeNotFolder";

    /* the user, with their password hashed here (yescrypt) */
    { const char *const a[] = { "/usr/sbin/useradd", "-m", "-s", "/bin/bash", "-c", pl->fullname, "-G", "sudo,audio,video,input,render,pipewire", pl->user, NULL };
      if (in_target(a)) return "install.userFailed"; }
    /* CUPS printer administrator (lpadmin group, docs/PRINTING.md); if CUPS didn't come in
     * the image, the group doesn't exist and nothing happens */
    { const char *const a[] = { "/usr/sbin/usermod", "--append", "--groups", "lpadmin", pl->user, NULL }; if (in_target(a)) { /* no CUPS */ } }
    { const char *const a[] = { "/usr/sbin/usermod", "--append", "--groups", "plugdev", pl->user, NULL }; if (in_target(a)) { /* no plugdev group */ } }   /* FIDO2 keys (docs/PASSWORDS.md) */
    /* USB scanners (GitHub #370, docs/SESSIONS.md): the image has the scanner group from migration 019 */
    { const char *const a[] = { "/usr/sbin/usermod", "--append", "--groups", "scanner", pl->user, NULL }; if (in_target(a)) { /* no scanner group */ } }
    struct crypt_data cd;
    memset(&cd, 0, sizeof cd);
    const char *hash;
    if (pl->password_hash[0]) hash = pl->password_hash;            /* unattended: made by the maintainer */
    else {
        char *salt = crypt_gensalt_ra("$y$", 0, NULL, 0);
        hash = salt ? crypt_r(pl->password, salt, &cd) : NULL;
        free(salt);
    }
    if (!hash || hash[0] == '*') return "install.hashFailed";
    if (set_shadow(pl->user, hash) || set_shadow("root", "*")) { explicit_bzero(&cd, sizeof cd); return "install.passwordFailed"; }
    explicit_bzero(&cd, sizeof cd);
    explicit_bzero(pl->password, sizeof pl->password);
    mkdir(TARGET "/var/lib/systemd/linger", 0755);
    { char p[PATH_MAX]; snprintf(p, sizeof p, TARGET "/var/lib/systemd/linger/%s", pl->user); write_file(p, "", 0644); }
    mkdir(TARGET "/etc/lordos", 0755);
    /* lord-sessiond (docs/SESSIONS.md): the user logs in through the login screen; autologin
     * is turned on in Settings → Users (AUTOLOGIN=). USER= is for the pre-M8
     * lordos-session. */
    writef(TARGET "/etc/lordos/session.conf", 0644, "# Written by the LordOS installer. See docs/SESSIONS.md\n"
           "# AUTOLOGIN=user logs in automatically at boot; empty: login screen\nAUTOLOGIN=%s\nUSER=%s\n", pl->autologin ? pl->user : "", pl->user);
    progress("configure", ++*step, steps);

    /* language, region, time zone and keyboard */
    { char p[PATH_MAX], line[256]; snprintf(p, sizeof p, TARGET "/etc/locale.gen");
      FILE *f = fopen(p, "r"); int has = 0; size_t ll = strlen(pl->locale);
      while (f && fgets(line, sizeof line, f)) if (!strncmp(line, pl->locale, ll) && line[ll] == ' ') has = 1;
      if (f) fclose(f);
      if (!has) { f = fopen(p, "a"); if (f) { fprintf(f, "%s UTF-8\n", pl->locale); fclose(f); }
                  const char *const a[] = { "/usr/sbin/locale-gen", NULL }; in_target(a); } }
    /* systemd reads /etc/locale.conf first, and Debian 13 makes /etc/default/locale a symlink to it: writing
     * /etc/default/locale alone (temp + rename) replaced that link with a file and left locale.conf at the live
     * system's LANG=en_US.UTF-8, whatever language was chosen (D7). Both get the language now; the link is kept
     * as a link (never followed: it is the copied system's, not ours to resolve) */
    writef(TARGET "/etc/locale.conf", 0644, "LANG=%s\n", pl->locale);
    { struct stat ls;
      if (lstat(TARGET "/etc/default/locale", &ls) || !S_ISLNK(ls.st_mode))
          writef(TARGET "/etc/default/locale", 0644, "LANG=%s\n", pl->locale); }
    { char zp[PATH_MAX]; snprintf(zp, sizeof zp, "/usr/share/zoneinfo/%s", pl->timezone);
      unlink(TARGET "/etc/localtime"); if (symlink(zp, TARGET "/etc/localtime")) admin_log("install.timezoneWarning", NULL);
      writef(TARGET "/etc/timezone", 0644, "%s\n", pl->timezone); }
    writef(TARGET "/etc/default/keyboard", 0644, "XKBMODEL=\"pc105\"\nXKBLAYOUT=\"%s\"\nXKBVARIANT=\"%s\"\nXKBOPTIONS=\"\"\nBACKSPACE=\"guess\"\n", pl->kblayout, pl->kbvariant);
    progress("configure", ++*step, steps);

    /* the user's LordOS settings: chosen language and keyboard */
    uid_t uid; gid_t gid;
    if (target_ids(pl->user, &uid, &gid)) return "install.userMissing";
    /* the kept folder belonged to another uid (an earlier system): only that owner's files become
     * this user's; -h never follows a link out of the folder */
    if (had_home && hst.st_uid != uid) {
        char from[32], to[48];
        snprintf(from, sizeof from, "--from=%u", (unsigned)hst.st_uid);
        snprintf(to, sizeof to, "%u:%u", (unsigned)uid, (unsigned)gid);
        const char *const a[] = { "/usr/bin/chown", "-R", "-h", from, to, "--", home, NULL };
        if (run(a)) admin_log("install.chownWarning", NULL);
    }
    /* a kept folder keeps its own settings, and nothing is made or written through a link in it */
    { char p[PATH_MAX];
      struct stat cst;
      snprintf(p, sizeof p, TARGET "/home/%s/.config", pl->user); mkdir(p, 0755);
      int may = lstat(p, &cst) == 0 && S_ISDIR(cst.st_mode);
      if (may && lchown(p, uid, gid)) admin_log("install.chownWarning", NULL);
      snprintf(p, sizeof p, TARGET "/home/%s/.config/lordos", pl->user);
      if (may) { mkdir(p, 0755); may = lstat(p, &cst) == 0 && S_ISDIR(cst.st_mode); }
      if (may && lchown(p, uid, gid)) admin_log("install.chownWarning", NULL);
      snprintf(p, sizeof p, TARGET "/home/%s/.config/lordos/settings.json", pl->user);
      if (may && (!had_home || access(p, F_OK))) {
          first_settings(p, pl);
          if (lchown(p, uid, gid)) admin_log("install.chownWarning", NULL);
      }
      snprintf(p, sizeof p, TARGET "/home/%s/.config/locale.conf", pl->user);
      if (may && (!had_home || access(p, F_OK))) { writef(p, 0644, "LANG=%s\n", pl->locale); if (lchown(p, uid, gid)) admin_log("install.chownWarning", NULL); } }
    /* Escritorio, Documentos, Descargas… in the chosen language and ~/.config/user-dirs.dirs (the
     * same list as Settings → Users and the live system: users/homedirs.c) */
    { char p[PATH_MAX]; snprintf(p, sizeof p, TARGET "/home/%s", pl->user);
      if (homedirs_create(p, uid, gid, pl->locale)) admin_log("install.homedirsWarning", NULL); }
    /* unattended: the maintainer's SSH key, for when remote login is turned on (Settings → Sharing) */
    if (pl->ssh_key[0]) {
        char p[PATH_MAX];
        snprintf(p, sizeof p, TARGET "/home/%s/.ssh", pl->user);
        mkdir(p, 0700);
        if (chown(p, uid, gid)) admin_log("install.chownWarning", NULL);
        snprintf(p, sizeof p, TARGET "/home/%s/.ssh/authorized_keys", pl->user);
        if (writef(p, 0600, "%s\n", pl->ssh_key)) return "install.sshKeyFailed";
        if (chown(p, uid, gid)) admin_log("install.chownWarning", NULL);
    }
    progress("configure", ++*step, steps);
    return NULL;
}

/* Roles of manual mode mounted before the copy, in this order (each inside the ones before it). */
static const MpRole early_mounts[] = { MP_BOOT, MP_VAR, MP_VARLIB, MP_VARLOG, MP_SRV, MP_OPT };
#define N_EARLY ((int)(sizeof early_mounts / sizeof *early_mounts))

/* ---- dryRun: what install-run would write, in order, from the same decisions ---- */

static int dry_n;
static void dry_line(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void dry_line(const char *fmt, ...) {
    char *buf = NULL;
    va_list ap;
    va_start(ap, fmt);
    int r = vasprintf(&buf, fmt, ap);
    va_end(ap);
    if (r < 0) return;
    admin_say("LOG", "write %s", buf);   /* i18n-ok */
    free(buf);
    dry_n++;
}

static void dry_argv(const char *op, const char *const argv[]) {
    char *js = NULL;
    size_t jl = 0;
    FILE *f = open_memstream(&js, &jl);
    if (!f) return;
    fprintf(f, "{\"op\":\"%s\",\"argv\":[", op);
    for (int i = 0; argv[i]; i++) { if (i) fputc(',', f); json_str(f, argv[i]); }
    fprintf(f, "]}");
    fclose(f);
    dry_line("%s", js);
    free(js);
}

static void dry_format(const char *dev, const char *fs, const char *role, const char *erases) {
    dry_line("{\"op\":\"format\",\"dev\":\"%s\",\"fs\":\"%s\",\"role\":\"%s\",\"erases\":\"%s\"}", dev, fs, role, erases);
}

static void dry_run(const Plan *pl) {
    char dev[48], root[48] = "", esp[48] = "", bios[48] = "";
    uint64_t bios_len = 0;
    const int mode = fsp_mode(pl->mode), uefi = fp_booted_uefi();
    snprintf(dev, sizeof dev, "/dev/%s", pl->disk);
    dry_n = 0;
    if (mode == 0) {
        const char *const w[] = { "/usr/sbin/wipefs", "-a", dev, NULL };
        dry_argv("wipe", w);
        const char *const z[] = { "/usr/sbin/sgdisk", "--zap-all", dev, NULL };
        dry_argv("table", z);
        part_path(pl->disk, INSTALL_BIOS ? 2 : 1, esp, sizeof esp);
        part_path(pl->disk, INSTALL_BIOS ? 3 : 2, root, sizeof root);
        dry_line("{\"op\":\"table\",\"layout\":\"%s\",\"dev\":\"%s\"}", INSTALL_BIOS ? "biosboot+efi+root" : "efi+root", dev);
        dry_format(esp, "vfat", "esp", "");
        dry_format(root, "ext4", "root", "");
    } else if (mode == 1) {
        static char buf[512];
        const char *a[24];
        if (fp_create_argv(&v_fp.choice, dev, buf, sizeof buf, a) >= 0) dry_argv("table", a);
        fsp_part_path(pl->disk, v_fp.choice.num, root, sizeof root);
        dry_format(root, "ext4", "root", "");
        if (uefi) fsp_part_path(pl->disk, v_fp.choice.esp_num, esp, sizeof esp);
        else {
            fsp_part_path(pl->disk, v_fp.choice.bios_num, bios, sizeof bios);
            uint64_t s0 = v_fp.choice.bios_start, e0 = v_fp.choice.bios_end;
            if (!v_fp.choice.bios_new)
                for (int i = 0; i < v_fp.table.n; i++) if (v_fp.table.p[i].num == v_fp.choice.bios_num) { s0 = v_fp.table.p[i].start; e0 = v_fp.table.p[i].end; }
            bios_len = (e0 - s0 + 1) * v_fp.table.lsec;
        }
    } else {
        const MpPlan *m = &v_mpl;
        if (mp_changes_table(m)) {
            static char buf[8192];
            const char *argv[MP_ARGV_MAX];
            if (mp_sgdisk_argv(m, "/usr/sbin/sgdisk", dev, fp_root_code, buf, sizeof buf, argv) >= 0) dry_argv("table", argv);
        }
        /* what was deleted and may lie under a new partition is named as erased by the first format over it */
        for (int r = 0; r < MP_ROLES; r++) {
            if (!m->slot[r].num || !m->slot[r].format) continue;
            char pp[48], er[48] = "";
            fsp_part_path(pl->disk, m->slot[r].num, pp, sizeof pp);
            if (!m->slot[r].is_new) cpy(er, sizeof er, strrchr(pp, '/') + 1);
            dry_format(pp, r == MP_SWAP ? "swap" : r == MP_ESP ? "vfat" : mp_fs_name(m->fs[r]), mp_role_name((MpRole)r), er);
        }
        fsp_part_path(pl->disk, m->slot[MP_ROOT].num, root, sizeof root);
        if (uefi) fsp_part_path(pl->disk, m->slot[MP_ESP].num, esp, sizeof esp);
        else {
            fsp_part_path(pl->disk, m->slot[MP_BIOS].num, bios, sizeof bios);
            bios_len = (m->slot[MP_BIOS].end - m->slot[MP_BIOS].start + 1) * v_mp.fp.table.lsec;
        }
        for (int r = 0; r < MP_ROLES; r++) {
            if (!m->slot[r].num || r == MP_BIOS) continue;
            char pp[48];
            fsp_part_path(pl->disk, m->slot[r].num, pp, sizeof pp);
            const char *fs = r == MP_SWAP ? "swap" : r == MP_ESP ? "vfat" : m->slot[r].format ? mp_fs_name(m->fs[r]) : v_mp.facts.fstype[m->slot[r].num];
            if (r == MP_ESP && !uefi) continue;
            dry_line("{\"op\":\"fstab\",\"mount\":\"%s\",\"dev\":\"%s\",\"fs\":\"%s\"}", mp_role_mount((MpRole)r), pp, fs);
        }
    }
    dry_line("{\"op\":\"copy\",\"dev\":\"%s\"}", root);
    if (pl->swap > 0) dry_line("{\"op\":\"swapfile\",\"mib\":%ld}", pl->swap);
    if (mode == 0) {
        dry_line("{\"op\":\"efi\",\"dev\":\"%s\",\"folder\":\"EFI/BOOT\"}", esp);
#if INSTALL_BIOS
        dry_line("{\"op\":\"bootcode\",\"dev\":\"%s\",\"offset\":0,\"length\":440}", dev);
#endif
    } else if (uefi) {
        dry_line("{\"op\":\"efi\",\"dev\":\"%s\",\"folder\":\"EFI/" FP_BOOT_FOLDER "\"}", esp);
        /* the removable path: an EFI partition manual mode formats is LordOS's alone; on any other, LordOS's copy only
         * when EFI/BOOT doesn't exist there (efifallback.h). Unreadable now: said, since install-run may write it */
        int taken = !(mode == 2 && v_mpl.slot[MP_ESP].format) && mpp_esp_has_boot(esp) == 1;
        /* with a 32-bit EFI always: validate() refused another system's, and an earlier LordOS's copy is refreshed */
        if (!taken || is_efi32()) dry_line("{\"op\":\"efi\",\"dev\":\"%s\",\"folder\":\"" EFIFB_DIR "\"}", esp);
        if (!is_efi32()) dry_line("{\"op\":\"nvram\",\"entry\":\"LordOS\"}");      /* EFI32_KERNEL_OPTION */
    } else {
        dry_line("{\"op\":\"biosgrub\",\"dev\":\"%s\",\"bytes\":%llu}", bios, (unsigned long long)bios_len);
        dry_line("{\"op\":\"bootcode\",\"dev\":\"%s\",\"offset\":0,\"length\":440}", dev);
    }
    /* not a write: the warnings found on the disk now, which the plan acknowledged */
    { static const char *const ids[] = { "W1", "W2", "W3", "W4" };
      unsigned w = 0;
#if HAVE_WINPROBE
      w = v_wp.warn;
#endif
      char list[32] = "";
      for (int i = 0; i < 4; i++) if (w & 1u << i) { if (list[0]) strcat(list, ","); strcat(list, "\""); strcat(list, ids[i]); strcat(list, "\""); }
      admin_say("LOG", "warnings [%s]", list); }   /* i18n-ok */
    admin_ok("install.dryRun", "count", lerr_int(dry_n), NULL);
}

/* GRUB i386-pc for the disk, from inside the new system (fp_bios_grub's step). */
static int grub_bios(const char *dev, void *ctx) {
    (void)ctx;
    const char *const a[] = { "/usr/sbin/grub-install", "--target=i386-pc", dev, NULL };
    return in_target(a);
}

/* GRUB's firmware package in the new system (src/pkg/grubmeta.h, 0.8.10): grub-pc after a Legacy BIOS install,
 * grub-efi-amd64 (grub-efi-arm64; grub-efi-ia32 where the UEFI is 32-bit) after a UEFI one, never both, from the copy the ISO keeps in GRUBMETA_DEB_DIR, with
 * debconf answers that keep what was just written: grub-pc's install device is this disk by its by-id name;
 * grub-efi's leaves the firmware's entries alone and uses the removable path only where the installer did. Its
 * postinst runs grub-install and update-grub once more (the same boot loader), and from then on Debian's GRUB updates
 * rewrite the boot loader on the disk. Last, after the boot loader is in place: a failure here is logged and the
 * package removed again (never purged: its purge deletes /etc/default/grub), and the system still boots. */
static void install_grub_meta(const char *disk, int efi, int removable) {
    const char *pkg = grubmeta_pkg(efi);
    if (!pkg) return;
    char deb[PATH_MAX] = "", id[PATH_MAX] = "", seed[512];
    if (grub_deb(TARGET, pkg, deb, sizeof deb)) { admin_log("install.grubMetaWarning", "package", pkg, NULL); return; }
    if (!efi && grubmeta_disk_id("/dev/disk/by-id", disk, id, sizeof id)) {
        admin_log("install.grubMetaWarning", "package", pkg, NULL);
        return;
    }
    if (grubmeta_seed(seed, sizeof seed, pkg, efi ? NULL : id, removable) < 0) return;
    if (write_file(TARGET "/run/lordos-grub-meta.seed", seed, 0600)) return;
    const char *const sel[] = { "/usr/bin/debconf-set-selections", "/run/lordos-grub-meta.seed", NULL };
    int bad = in_target(sel);
    unlink(TARGET "/run/lordos-grub-meta.seed");
    if (!bad) {
        const char *const a[] = { "/usr/bin/env", "DEBIAN_FRONTEND=noninteractive", "DEBCONF_NONINTERACTIVE_SEEN=true",
                                  "UCF_FORCE_CONFFOLD=1", "/usr/bin/dpkg", "--force-confdef", "--force-confold", "--install", deb, NULL };
        bad = in_target(a);
        if (bad) { const char *const b[] = { "/usr/bin/dpkg", "--remove", pkg, NULL }; in_target(b); }
    }
    if (bad) admin_log("install.grubMetaWarning", "package", pkg, NULL);
}

/* Only on a computer with a 32-bit EFI: the 32-bit GRUB's files in the new system, before grub-install needs them. The
 * copied system has the other GRUBs' already; no other computer gets this package. */
static int install_grub_ia32(void) {
    char bin[PATH_MAX], raw[PATH_MAX];
    if (grub_deb(TARGET, GRUBMETA_IA32_BIN, bin, sizeof bin) || grub_deb(TARGET, GRUBMETA_IA32_RAW, raw, sizeof raw)) return -1;
    const char *const a[] = { "/usr/bin/env", "DEBIAN_FRONTEND=noninteractive", "/usr/bin/dpkg", "--install", raw, bin, NULL };
    return in_target(a);
}

/* The live system's copies of those packages have no use in the installed one */
static void drop_grub_debs(void) {
    DIR *d = opendir(TARGET GRUBMETA_DEB_DIR);
    struct dirent *e;
    while (d && (e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char p[PATH_MAX];
        if (snprintf(p, sizeof p, TARGET GRUBMETA_DEB_DIR "/%s", e->d_name) < (int)sizeof p) unlink(p);
    }
    if (d) closedir(d);
    rmdir(TARGET GRUBMETA_DEB_DIR);
    rmdir(TARGET "/usr/lib/lordos/installer");
}

/* The boot loader on UEFI, in the new system under TARGET: the last steps of install-run, after /etc/default/grub. The
 * same commands on every computer; with a 32-bit EFI, that EFI's GRUB (grub_efi). NULL, or the error. */
static const char *efi_boot(const char *disk, int beside, int manual) {
    const int shared = beside || manual;
    char dev[48];
    snprintf(dev, sizeof dev, "/dev/%s", disk);
    const int boot_steps = shared ? 3 : INSTALL_BIOS ? 3 : 2;
    int boot_step = 0;
    progress("bootloader", 0, boot_steps);
    const GrubEfi *ge = grub_efi();
    const int in_boot = manual && mres.esp_formatted;          /* grub-install --removable puts it in EFI/BOOT itself */
    if (is_efi32() && install_grub_ia32()) return "install.grubEfiFailed";
    if (shared) {
        /* mode manual may reuse a folder an earlier LordOS left: then it isn't ours to remove */
        undo_boot_folder = beside || mres.esp_formatted || access(TARGET "/boot/efi/EFI/" FP_BOOT_FOLDER, F_OK) != 0;
        const char *const a[] = { "/usr/sbin/grub-install", ge->target, "--efi-directory=/boot/efi", "--bootloader-id=" FP_BOOT_FOLDER, "--no-nvram", NULL };
        char made[PATH_MAX];
        snprintf(made, sizeof made, TARGET "/boot/efi/%s", ge->source);
        if (in_target(a) || access(made, R_OK)) return "install.grubEfiFailed";
        /* the removable path too, so it boots on firmware that forgets its entries (or after someone deletes ours):
         * an EFI partition LordOS formatted holds nobody else's loader, so GRUB's own --removable; on any other, a
         * copy only when EFI/BOOT doesn't exist there, marked as ours (src/pkg/efifallback.h, decided 2026-12-21).
         * Another system's EFI/BOOT is never written to. A failed copy isn't fatal: the firmware entry still boots */
        if (manual && mres.esp_formatted) {
            const char *const b[] = { "/usr/sbin/grub-install", ge->target, "--efi-directory=/boot/efi", "--removable", "--no-nvram", NULL };
            if (in_target(b)) return "install.grubEfiFailed";
        } else {
            int w = efifb_write(TARGET "/boot/efi", ge->source);
            undo_fallback = w == 0;
            admin_say("LOG", "efi fallback %s", w == 0 ? "written" : w == 1 ? "skipped: EFI/BOOT exists" : "failed");   /* i18n-ok */
        }
    } else {
    { const char *const a[] = { "/usr/sbin/grub-install", ge->target, "--efi-directory=/boot/efi", "--removable", "--no-nvram", NULL };
      if (in_target(a)) return "install.grubEfiFailed"; }
    }
    progress("bootloader", ++boot_step, boot_steps);
#if INSTALL_BIOS
    if (!shared) {          /* an erased disk is LordOS's alone: its first sectors too */
    { const char *const a[] = { "/usr/sbin/grub-install", "--target=i386-pc", dev, NULL };
      if (in_target(a)) return "install.grubBiosFailed"; }
    progress("bootloader", ++boot_step, boot_steps);
    }
#endif
    { const char *const a[] = { "/usr/sbin/grub-mkconfig", "-o", "/boot/grub/grub.cfg", NULL };
      if (in_target(a)) return "install.grubConfigFailed"; }
    progress("bootloader", ++boot_step, boot_steps);
    if (shared) {
        /* a 32-bit EFI gets no entry (EFI32_KERNEL_OPTION), so this install's GRUB has to be the one in EFI/BOOT: an
         * earlier LordOS's marked copy (mode manual keeping its EFI partition) follows EFI/LordOS as after a GRUB update;
         * another system's was refused before anything was written (efi32_boot_check). Without it there the new system
         * couldn't start, so the install fails and is undone */
        if (is_efi32()) {
            if (!in_boot) efifb_refresh(TARGET "/boot/efi", ge->source);
            if (!in_boot && !efifb_has(TARGET "/boot/efi", ge->source)) return "install.efi32CopyFailed";
        } else {
        /* last on purpose: after this nothing can fail, so no entry needs undoing. It only adds an
         * entry: the others stay, this one goes first in the boot order */
        char pn[16];
        snprintf(pn, sizeof pn, "%u", manual ? mres.esp_num : undo.esp_num);
        const char *const a[] = { "/usr/bin/efibootmgr", "-q", "-c", "-d", dev, "-p", pn, "-L", "LordOS",
                                  "-l", ge->entry, NULL };
        if (run(a)) return "install.free.bootEntryFailed";
        }
        progress("bootloader", ++boot_step, boot_steps);
        fp_commit(&undo);
        fp_commit(&mres.undo);
        mres.kept_new_table = 0;
        undo_fallback = 0;
    }
    /* the firmware this live system booted with is the one the new system boots with; Debian's removable path where
     * the installer gave it all of EFI/BOOT: a disk that was LordOS's alone, or an EFI partition it formatted. The
     * marked copy on a shared one (efifallback.h) is refreshed by the package engine instead, only while it is ours */
    install_grub_meta(disk, grub_meta_efi(), !shared || (manual && mres.esp_formatted));
    return NULL;
}

/* ---- Broadcom's Wi-Fi driver on a Mac (hw/macwifi.h, docs/PACKAGES.md "Broadcom Wi-Fi on Macs") ---- */

/* The names in the store's Packages file, one per line in names; the count */
static int mac_wifi_names(char names[][64], int max) {
    FILE *f = fopen(TARGET MACWIFI_STORE "/Packages", "re");
    char line[2048];
    int n = 0;
    while (f && fgets(line, sizeof line, f)) {
        if (strncmp(line, "Package: ", 9) || n == max) continue;
        line[strcspn(line, "\n")] = 0;
        const char *v = line + 9;
        if (!*v || strlen(v) > 63 || strspn(v, "abcdefghijklmnopqrstuvwxyz0123456789+-.") != strlen(v)) continue;
        snprintf(names[n++], 64, "%s", v);
    }
    if (f) fclose(f);
    return n;
}

static int target_has(const char *pkg) {
    char p[PATH_MAX];
    snprintf(p, sizeof p, TARGET "/var/lib/dpkg/info/%s.list", pkg);
    if (!access(p, F_OK)) return 1;
    snprintf(p, sizeof p, TARGET "/var/lib/dpkg/info/%s:amd64.list", pkg);
    return !access(p, F_OK);
}

/* Before the initramfs is made. The packages the ISO keeps for the Macs that need the driver stay on such a Mac (the Store
 * offers it later, without Internet) and go from any other computer. The person said yes in the live session when the
 * driver is installed there: then it is installed in the new system from those same files, whose hashes are in the image.
 * The new system copies the live medium, not the live session, so nothing carries over by itself. A failure is logged,
 * what was put in is purged, and the installation goes on: the Store still offers it. */
static void mac_wifi_carry(void) {
    MacWifi m;
    if (!macwifi_match(MW_LIVE, MW_LIVE MACWIFI_LIST, &m)) {
        DIR *d = opendir(TARGET MACWIFI_STORE);
        struct dirent *e;
        while (d && (e = readdir(d))) {
            char p[PATH_MAX];
            if (e->d_name[0] != '.' && snprintf(p, sizeof p, TARGET MACWIFI_STORE "/%s", e->d_name) < (int)sizeof p) unlink(p);
        }
        if (d) closedir(d);
        rmdir(TARGET MACWIFI_STORE);
        unlink(TARGET MACWIFI_DIR "/LICENSE.broadcom-sta");
        return;
    }
    if (access(MW_LIVE "/var/lib/dkms/broadcom-sta", F_OK) || access(TARGET MACWIFI_STORE "/Packages", F_OK)) return;
    static char names[96][64], fresh[96][64];
    int n = mac_wifi_names(names, 96), nf = 0;
    for (int i = 0; i < n; i++) if (!target_has(names[i])) memcpy(fresh[nf++], names[i], 64);
    const char *const a[] = { "/usr/bin/env", "DEBIAN_FRONTEND=noninteractive", "/usr/bin/dpkg", "--force-confdef", "--force-confold",
                              "--install", "--recursive", MACWIFI_STORE, NULL };
    struct utsname u;
    char ko[PATH_MAX] = "";
    glob_t g;
    int bad = in_target(a), built = 0;
    if (!bad && !uname(&u) && snprintf(ko, sizeof ko, TARGET "/lib/modules/%.100s/updates/dkms/wl.ko*", u.release) > 0 && !glob(ko, GLOB_NOSORT, NULL, &g)) {
        built = g.gl_pathc > 0;
        globfree(&g);
    }
    if (bad || !built) {
        for (int i = 0; i < nf; i += 16) {              /* in_target takes few arguments: in pieces */
            const char *b[20] = { "/usr/bin/dpkg", "--force-depends", "--purge" };
            int k = 3;
            for (int j = i; j < nf && j < i + 16; j++) if (target_has(fresh[j])) b[k++] = fresh[j];
            b[k] = NULL;
            if (k > 3) in_target(b);
        }
        admin_log("install.macWifiWarning", NULL);
        return;
    }
    /* what came only as a dependency, so that taking the driver away takes it too (pkg.c auto_update's list) */
    mkdir(TARGET "/var/lib/lordos", 0755);
    mkdir(TARGET "/var/lib/lordos/pkg", 0755);
    FILE *f = fopen(TARGET "/var/lib/lordos/pkg/auto", "ae");
    for (int i = 0; f && i < nf; i++)
        if (strcmp(fresh[i], MACWIFI_PKG) && strcmp(fresh[i], "linux-headers-amd64")) fprintf(f, "%s\n", fresh[i]);
    if (f) fclose(f);
}

/* fstab options and pass of / for its file system */
static void root_opts(const char *fs, const char **opts, int *pass) {
    if (!strcmp(fs, "ext4")) { *opts = "errors=remount-ro"; *pass = 1; }
    else { *opts = "defaults"; *pass = 0; }
}

void install_act_run(const AdminReq *r, const char *arg, size_t len) {
    (void)r; (void)len;
    Plan pl;
    if (!is_live()) { admin_err("install.liveOnly", NULL); return; }
    if (parse_plan(arg, &pl)) { admin_err("install.badPlan", NULL); return; }
    const char *why = validate(&pl);
    if (why) { explicit_bzero(&pl, sizeof pl); admin_err(why, NULL); return; }
    if (disk_busy(pl.disk)) { admin_err("install.diskBusy", "disk", pl.disk, NULL); explicit_bzero(&pl, sizeof pl); return; }
    /* nothing is written: the exact list of what would be */
    if (pl.dry_run) { dry_run(&pl); explicit_bzero(&pl, sizeof pl); return; }

    const int beside = fsp_mode(pl.mode) == 1, manual = fsp_mode(pl.mode) == 2;
    /* both share a disk with other systems: on UEFI grub in EFI/LordOS with its own firmware entry; on
     * Legacy BIOS grub i386-pc in the disk's one bios_grub partition, written last and undone on failure */
    const int shared = beside || manual;
    const int bios_shared = shared && !fp_booted_uefi();
    char dev[48], esp[48] = "", root[48], root_fs[16] = "ext4";
    snprintf(dev, sizeof dev, "/dev/%s", pl.disk);
    if (!shared) {
    part_path(pl.disk, INSTALL_BIOS ? 2 : 1, esp, sizeof esp);
    part_path(pl.disk, INSTALL_BIOS ? 3 : 2, root, sizeof root);
    }
    admin_log(beside ? "install.free.installing" : manual ? "install.manual.installing" : "install.installingTo", "dev", dev, NULL);
    memset(&bootsave, 0, sizeof bootsave);

    /* 1. partition. Mode free: one new partition, nothing else (freepart.c). Mode manual: what the
     * person chose, deleted, created and formatted in manualpart.c */
    progress("partition", 0, 4);
    static MpPlan mpl;
    if (manual) {
        if (manual_plan(&pl, &mpl)) FAIL("install.badPlan");
        const char *why2 = mpp_apply(pl.disk, pl.table_tag, &mpl, &mres);
        if (why2) FAIL(why2);
        cpy(esp, sizeof esp, bios_shared ? "" : mres.dev[MP_ESP]);
        cpy(root, sizeof root, mres.dev[MP_ROOT]);
        cpy(root_fs, sizeof root_fs, mres.fs[MP_ROOT]);
        progress("partition", 3, 4);
    } else if (beside) {
        const char *why2 = fp_create(pl.disk, pl.free_start, pl.free_end, &undo);
        if (why2) FAIL(why2);
        cpy(esp, sizeof esp, bios_shared ? "" : undo.esp);
        cpy(root, sizeof root, undo.root);
        progress("partition", 3, 4);
    } else {
    /* GPT with BIOS boot (1 MiB, x86-64 only), ESP (512 MiB) and root */
    { const char *const a[] = { "/usr/sbin/wipefs", "-a", dev, NULL }; if (run(a)) FAIL("install.wipeFailed"); }
    { const char *const a[] = { "/usr/sbin/sgdisk", "--zap-all", dev, NULL }; run(a); }
#if INSTALL_BIOS
    { const char *const a[] = { "/usr/sbin/sgdisk", "-n", "1:0:+1M", "-t", "1:ef02", "-c", "1:biosboot",
                                "-n", "2:0:+512M", "-t", "2:ef00", "-c", "2:EFI",
                                "-n", "3:0:0", "-t", "3:8304", "-c", "3:LordOS", dev, NULL };
      if (run(a)) FAIL("install.partitionFailed"); }
#else
    { const char *const a[] = { "/usr/sbin/sgdisk", "-n", "1:0:+512M", "-t", "1:ef00", "-c", "1:EFI",
                                "-n", "2:0:0", "-t", "2:8305", "-c", "2:LordOS", dev, NULL };
      if (run(a)) FAIL("install.partitionFailed"); }
#endif
    progress("partition", 1, 4);
    { const char *const a[] = { "/usr/bin/udevadm", "settle", "--timeout=10", NULL }; run(a); }
    for (int i = 0; i < 50 && (access(esp, F_OK) || access(root, F_OK)); i++) usleep(200000);
    if (access(esp, F_OK) || access(root, F_OK)) FAIL("install.noPartitions");
    { const char *const a[] = { "/usr/sbin/mkfs.vfat", "-F", "32", "-n", "EFI", esp, NULL }; if (run(a)) FAIL("install.formatEfiFailed"); }
    progress("partition", 2, 4);
    { const char *const a[] = { "/usr/sbin/mkfs.ext4", "-F", "-q", "-L", "LordOS", root, NULL }; if (run(a)) FAIL("install.formatRootFailed"); }
    progress("partition", 3, 4);
    }
    mkdir("/run/lordos-install", 0700);
    mkdir(TARGET, 0755);
    umount_target();
    if (mount(root, TARGET, root_fs, 0, NULL)) FAIL("install.mountFailed", "path", root, "errno", lerr_errno(errno));
    /* mode manual: /boot, /var, /var/lib, /var/log, /srv and /opt before the copy, so it fills them */
    for (int i = 0; manual && i < N_EARLY; i++) {
        MpRole ro = early_mounts[i];
        if (!mres.dev[ro][0]) continue;
        char mp[PATH_MAX];
        snprintf(mp, sizeof mp, TARGET "%s", mp_role_mount(ro));
        /* every level: /var/log and /var/lib on a new root whose /var doesn't exist yet (the copy comes after) */
        for (char *s = mp + strlen(TARGET) + 1; *s; s++) if (*s == '/') { *s = 0; mkdir(mp, 0755); *s = '/'; }
        mkdir(mp, 0755);
        /* ENOENT is the mount point's (a missing folder), anything else the partition's */
        if (mount(mres.dev[ro], mp, mres.fs[ro], 0, NULL)) { int e = errno;
            FAIL("install.mountFailed", "path", e == ENOENT ? mp_role_mount(ro) : mres.dev[ro], "errno", lerr_errno(e)); }
    }
    progress("partition", 4, 4);

    /* 2. copy the live system */
    progress("copy", 0, 100);
    if (copy_system()) FAIL("install.copyFailed");
    progress("copy", 100, 100);
    if (esp[0]) {
        mkdir(TARGET "/boot/efi", 0755);
        if (mount(esp, TARGET "/boot/efi", "vfat", 0, "umask=0077")) FAIL("install.mountEfiFailed");
    }
    if (bind("/dev") || bind("/proc") || bind("/sys") || bind("/run")) FAIL("install.prepareFailed");

    /* 3. configure */
    const int steps = 9;
    int step = 0;
    progress("configure", step, steps);
    char ru[80], eu[80] = "";
    if (uuid_of(root, ru, sizeof ru) || (esp[0] && uuid_of(esp, eu, sizeof eu))) FAIL("install.uuidFailed");
    /* fstab, one line per mount point, by UUID */
    { char *ft = NULL;
      size_t fl = 0;
      FILE *f = open_memstream(&ft, &fl);
      if (!f) FAIL("sys.writeFailed", "path", "/etc/fstab");
      const char *ro; int rp;
      root_opts(root_fs, &ro, &rp);
      fprintf(f, "# /etc/fstab — generated by the LordOS installer\nUUID=%s / %s %s 0 %d\n", ru, root_fs, ro, rp);
      /* a shared ESP is never checked or repaired at boot, and its absence doesn't stop this system;
       * one LordOS formatted is its own, as in an erase install. On Legacy BIOS it isn't mounted at all */
      if (esp[0]) {
          const int esp_shared = beside || (manual && !mres.esp_formatted);
          fprintf(f, esp_shared ? "UUID=%s /boot/efi vfat umask=0077,nofail 0 0\n" : "UUID=%s /boot/efi vfat umask=0077 0 1\n", eu);
      }
      int bad = 0;
      for (int i = 0; manual && i < N_EARLY; i++) {
          MpRole ro2 = early_mounts[i];
          char u2[80];
          if (!mres.dev[ro2][0]) continue;
          if (uuid_of(mres.dev[ro2], u2, sizeof u2)) { bad = 1; break; }
          fprintf(f, "UUID=%s %s %s defaults 0 %d\n", u2, mp_role_mount(ro2), mres.fs[ro2], mp_fsck_pass(mres.fs[ro2]));
      }
      /* mode manual: a /home and a swap partition of their own */
      if (!bad && manual && mres.dev[MP_HOME][0]) {
          char hu[80];
          if (uuid_of(mres.dev[MP_HOME], hu, sizeof hu)) bad = 1;
          else fprintf(f, "UUID=%s /home %s defaults 0 %d\n", hu, mres.home_fs, mp_fsck_pass(mres.home_fs));
      }
      if (!bad && manual && mres.dev[MP_SWAP][0]) {
          char su[80];
          if (uuid_of(mres.dev[MP_SWAP], su, sizeof su)) bad = 1;
          else fprintf(f, "UUID=%s none swap sw 0 0\n", su);
      } else if (!bad && pl.swap > 0) fprintf(f, "/swapfile none swap sw 0 0\n");
      fclose(f);
      if (bad) { free(ft); FAIL("install.uuidFailed"); }
      int w = write_file(TARGET "/etc/fstab", ft, 0644);
      free(ft);
      if (w) FAIL("sys.writeFailed", "path", "/etc/fstab"); }
    progress("configure", ++step, steps);

    /* drop the live-only bits: live-boot, the test user and its passwordless sudo */
    unlink(TARGET "/etc/sudoers.d/lordos-live");
    unlink(TARGET "/var/lib/systemd/linger/lordos");
    unlink(TARGET "/etc/sysctl.d/50-lordos-ping.conf.dpkg-old");
    { const char *const a[] = { "/usr/bin/dpkg", "--purge", "live-boot", "live-boot-initramfs-tools", NULL }; in_target(a); }
    { const char *const a[] = { "/usr/sbin/userdel", "-r", "lordos", NULL }; in_target(a); }
    /* a tablet (chassis 30 or 32, read from this machine: the live system runs on it): a tap on the power
     * button sleeps and a 5 s hold shuts down (issue #131, src/hw/tabletpower.h); Settings shows and
     * changes it. Migration 008 does the same for systems installed before, and is already recorded as
     * applied in the image, so it is done here. */
    if (tablet_power_install(NULL, TARGET) < 0) admin_log("install.tabletPowerWarning", NULL);
    /* mode manual: /home goes on its partition only now, after the live user's folder is gone, so
     * that removal can never reach a kept /home */
    if (manual && mres.dev[MP_HOME][0]) {
        mkdir(TARGET "/home", 0755);
        if (mount(mres.dev[MP_HOME], TARGET "/home", mres.home_fs, MS_NOSUID | MS_NODEV, NULL))
            FAIL("install.mountFailed", "path", mres.dev[MP_HOME], "errno", lerr_errno(errno));
    }
    progress("configure", ++step, steps);

    { const char *why = setup_person(&pl, &step, steps);
      if (why) FAIL(why); }

    /* swap as a file */
    if (pl.swap > 0) {
        char sz[24]; snprintf(sz, sizeof sz, "%ldM", pl.swap);
        const char *const a[] = { "/usr/bin/fallocate", "-l", sz, TARGET "/swapfile", NULL };
        if (!run(a)) { chmod(TARGET "/swapfile", 0600); const char *const b[] = { "/usr/sbin/mkswap", "-q", TARGET "/swapfile", NULL }; run(b); }
    }
    progress("configure", ++step, steps);

    /* machine identity and boot */
    unlink(TARGET "/etc/machine-id");
    { const char *const a[] = { "/usr/bin/systemd-machine-id-setup", NULL }; in_target(a); }
    /* the boot menu theme and the boot splash (docs/ISO.md, "Boot splash and boot menu"): the theme
     * and Plymouth come in the copied system; without them, the plain menu and text boot as before */
    int splash = access(TARGET "/usr/bin/plymouth", X_OK) == 0 && access(TARGET "/usr/share/plymouth/themes/lordos/lordos.plymouth", R_OK) == 0;
    int theme = access(TARGET "/usr/share/grub/themes/lordos/theme.txt", R_OK) == 0;
    /* beside another system: a menu with time to choose, and that system in it when os-prober came
     * in the image */
    int prober = shared && access(TARGET "/usr/bin/os-prober", X_OK) == 0;
    /* beside another system on UEFI, GRUB draws only through the firmware's GOP (GRUB_VIDEO_BACKEND=efi_gop, which
     * keeps the mode the firmware set): all_video also loads GRUB's own bochs and cirrus drivers, which on QEMU's
     * standard display (Proxmox, Machines) program the card behind the firmware's back, so a system chainloaded from the
     * menu (Windows Boot Manager) drew for the firmware's mode into GRUB's 800x600 and the screen was garbage (rc1
     * dual-boot test, VM 135). On real hardware neither driver matches, so only the VM case changes. Legacy BIOS shares
     * nothing of this: there each system sets its own mode, and efi_gop doesn't exist there. Migration 015 does the
     * same for systems installed before (packaging/migrations). */
    const int gop_only = grub_gop_only(shared, bios_shared);
    char defaults[1024];
    if (grub_defaults(defaults, sizeof defaults, shared, gop_only, splash, prober, theme)) FAIL("install.grubConfigFailed");
    writef(TARGET "/etc/default/grub", 0644, "%s", defaults);
    progress("configure", ++step, steps);
    mac_wifi_carry();
    { const char *const a[] = { "/usr/sbin/update-initramfs", "-u", "-k", "all", NULL }; if (in_target(a)) FAIL("install.initramfsFailed"); }
    progress("configure", ++step, steps);
    progress("configure", steps, steps);

    /* 4. boot: grub for UEFI (removable path, works on any firmware) and, on x86-64, for BIOS.
     * Shared modes on UEFI: their own folder and their own firmware entry, and the removable path only
     * when nobody has it (EFI/BOOT absent: LordOS's marked copy; another system's is never touched). Shared modes on Legacy BIOS: grub i386-pc into the disk's one
     * bios_grub partition and the boot code of its first sector, as the very last step, saved before
     * and put back on failure (AGENTS.md, exception E1) */
    if (bios_shared) {
        const int boot_steps = 2;
        progress("bootloader", 0, boot_steps);
        /* grub-install (which makes /boot/grub) comes after this here, and neither the copied live
         * system nor a new /boot partition has the folder: grub-mkconfig can't write grub.cfg without it */
        if (mkdir(TARGET "/boot/grub", 0755) && errno != EEXIST) FAIL("install.grubConfigFailed");
        { const char *const a[] = { "/usr/sbin/grub-mkconfig", "-o", "/boot/grub/grub.cfg", NULL };
          if (in_target(a)) FAIL("install.grubConfigFailed"); }
        progress("bootloader", 1, boot_steps);
        uint64_t boff = manual ? mres.bios_off : undo.bios_off, blen = manual ? mres.bios_len : undo.bios_len;
        const char *bw = fp_bios_grub(pl.disk, boff, blen, "/run/lordos-install", grub_bios, NULL, &bootsave);
        if (bw) FAIL(bw);
        progress("bootloader", 2, boot_steps);
        fp_boot_commit(&bootsave);
        fp_commit(&undo);
        fp_commit(&mres.undo);
        mres.kept_new_table = 0;
        install_grub_meta(pl.disk, 0, 0);
        drop_grub_debs();
        umount_target();
        explicit_bzero(&pl, sizeof pl);
        admin_ok("install.done", "dev", dev, NULL);
        return;
    }
    { const char *why3 = efi_boot(pl.disk, beside, manual);
      if (why3) FAIL(why3); }
    drop_grub_debs();
    umount_target();
    explicit_bzero(&pl, sizeof pl);
    admin_ok("install.done", "dev", dev, NULL);
}

/* The OVA's first boot. No disk and no copy: the system is already there, and the person's account is
 * made in it with install-run's own steps. TARGET is the running system (a private bind mount, so
 * nothing else needs mounting: these steps only touch /etc and /home). lordos, the setup account the
 * session runs as, can't be removed from inside it: it loses what lets it log in here and
 * lordos-live-prep removes it on the next boot. */
void install_act_account(const AdminReq *r, const char *arg, size_t len) {
    (void)r; (void)len;
    Plan pl;
    if (!is_first_account()) { admin_err("install.noFirstAccount", NULL); return; }
    if (parse_plan(arg, &pl)) { admin_err("install.badPlan", NULL); return; }
    const char *why = validate_person(&pl);
    if (why) { explicit_bzero(&pl, sizeof pl); admin_err(why, NULL); return; }
    admin_log("install.creatingAccount", "user", pl.user, NULL);
    mkdir("/run/lordos-install", 0700);
    mkdir(TARGET, 0755);
    umount_target();
    if (mount("/", TARGET, NULL, MS_BIND, NULL) || mount(NULL, TARGET, NULL, MS_PRIVATE, NULL))
        FAIL("install.mountFailed", "path", "/", "errno", lerr_errno(errno));
    int step = 0;
    const int steps = 3;
    progress("configure", step, steps);
    why = setup_person(&pl, &step, steps);
    if (why) {                                  /* nothing half made is left in the way of a new try */
        const char *const a[] = { "/usr/sbin/userdel", "-r", pl.user, NULL };
        in_target(a);
        FAIL(why);
    }
    /* last, and in this order: until the first file is written the setup still logs in */
    unlink("/var/lib/systemd/linger/lordos");
    if (write_file(FIRST_ACCOUNT_DONE, "", 0644) || unlink(FIRST_ACCOUNT)) FAIL("sys.writeFailed", "path", FIRST_ACCOUNT);
    umount_target();
    explicit_bzero(&pl, sizeof pl);
    admin_ok("install.accountDone", NULL);
}

/* Reboots without waiting around: a separate process (outlives the helper, which dies with
 * lord-server when the session shuts down) asks systemd to reboot without blocking (--no-block) and, if
 * after 20 s the system is still alive and nobody killed it, does sync + reboot(2). */
void install_act_reboot(const AdminReq *r, const char *arg, size_t len) {
    (void)r; (void)arg; (void)len;
    if (!is_live() && access("/run/live", F_OK) && access(FIRST_ACCOUNT_DONE, F_OK)) { admin_err("install.liveOnly", NULL); return; }
    sync();
    pid_t pid = fork();
    if (pid == 0) {
        setsid();
        if (fork() != 0) _exit(0);
        signal(SIGHUP, SIG_IGN);            /* SIGTERM stays default: if systemd sends it, shutdown is already underway */
        prctl(PR_SET_NAME, "lordos-reboot");
        int null = open("/dev/null", O_RDWR);
        if (null >= 0) { dup2(null, 0); dup2(null, 1); dup2(null, 2); }
        syscall(SYS_close_range, 3, ~0u, 0);
        pid_t c = fork();
        if (c == 0) {
            char *const argv[] = { "/usr/bin/systemctl", "--no-block", "reboot", NULL };
            char *const env[] = { "PATH=/usr/sbin:/usr/bin:/sbin:/bin", NULL };
            execve(argv[0], argv, env);
            _exit(127);
        }
        if (c > 0) waitpid(c, NULL, 0);
        sleep(20);
        sync();
        reboot(RB_AUTOBOOT);
        _exit(0);
    }
    if (pid < 0) { admin_err("install.rebootFailed", NULL); return; }
    waitpid(pid, NULL, 0);
    admin_ok("install.rebooting", NULL);
}
