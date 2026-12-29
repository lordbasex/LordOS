/* efifallback_test.c — LordOS's copy of GRUB on a shared EFI partition's removable path (src/pkg/efifallback.c), on a
 * plain folder standing in for the mounted EFI partition: absent -> written, another system's -> untouched (with or
 * without our marker), ours -> refreshed, and the undo removes only ours. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "../src/pkg/efifallback.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int ok, bad;
#define CHECK(c, what) do { if (c) ok++; else { bad++; printf("FAIL %s (line %d)\n", what, __LINE__); } } while (0)

static char root[64];

static void put(const char *rel, const char *text) {
    char p[256];
    snprintf(p, sizeof p, "%s/%s", root, rel);
    FILE *f = fopen(p, "w");
    if (f) { fputs(text, f); fclose(f); }
}
static int same(const char *rel, const char *text) {
    char p[256], b[4096];
    snprintf(p, sizeof p, "%s/%s", root, rel);
    FILE *f = fopen(p, "r");
    if (!f) return 0;
    size_t n = fread(b, 1, sizeof b - 1, f);
    fclose(f);
    b[n] = 0;
    return !strcmp(b, text);
}
static int exists(const char *rel) {
    char p[256];
    struct stat st;
    snprintf(p, sizeof p, "%s/%s", root, rel);
    return lstat(p, &st) == 0;
}
static void sub(const char *rel) {
    char p[256];
    snprintf(p, sizeof p, "%s/%s", root, rel);
    mkdir(p, 0755);
}
static void fresh(void) {
    char cmd[128];
    snprintf(cmd, sizeof cmd, "rm -rf -- '%s/EFI'", root);
    if (system(cmd)) {}
    sub("EFI");
    sub("EFI/LordOS");
    put(EFIFB_SOURCE, "GRUB one");
}

#define LOADER EFIFB_DIR "/" EFIFB_LOADER
#define MARKER EFIFB_DIR "/" EFIFB_MARKER

int main(void) {
    snprintf(root, sizeof root, "/tmp/efifallback-test-XXXXXX");
    if (!mkdtemp(root)) return 2;

    /* absent -> written, with the marker; it is ours */
    fresh();
    CHECK(efifb_state(root) == EFIFB_ABSENT, "no EFI/BOOT: absent");
    CHECK(efifb_write(root, EFIFB_SOURCE) == 0, "absent: written");
    CHECK(same(LOADER, "GRUB one") && exists(MARKER), "the copy and its marker");
    CHECK(!exists(EFIFB_DIR "/LORDOS.NEW") && !exists(EFIFB_DIR "/LORDOS.TMP"), "no temporary file left");
    CHECK(efifb_state(root) == EFIFB_OURS, "written: ours");
    CHECK(efifb_write(root, EFIFB_SOURCE) == 1, "a second write: EFI/BOOT exists now, nothing written");

    /* ours -> refreshed when GRUB changed, nothing when it didn't */
    CHECK(efifb_refresh(root, EFIFB_SOURCE) == 1, "same GRUB: nothing to do");
    put(EFIFB_SOURCE, "GRUB two, after an update");
    CHECK(efifb_refresh(root, EFIFB_SOURCE) == 0, "ours: refreshed");
    CHECK(same(LOADER, "GRUB two, after an update"), "the new GRUB is on the removable path");
    CHECK(efifb_state(root) == EFIFB_OURS, "still ours after the refresh");
    CHECK(efifb_refresh(root, EFIFB_SOURCE) == 1, "refreshed once only");
    CHECK(efifb_refresh(root, "EFI/LordOS/missing.efi") == 1, "no GRUB to copy: nothing");

    /* another system replaced the loader and left our marker: not ours any more, never touched again */
    put(LOADER, "Windows Boot Manager");
    CHECK(efifb_state(root) == EFIFB_OTHER, "marker beside another loader: other");
    put(EFIFB_SOURCE, "GRUB three");
    CHECK(efifb_refresh(root, EFIFB_SOURCE) == 1 && same(LOADER, "Windows Boot Manager"), "replaced loader: untouched by a refresh");
    CHECK(efifb_remove(root) == 1 && same(LOADER, "Windows Boot Manager"), "replaced loader: untouched by the undo");

    /* exists (another system's, no marker) -> untouched by every call */
    fresh();
    sub(EFIFB_DIR);
    put(LOADER, "another system's loader");
    CHECK(efifb_state(root) == EFIFB_OTHER, "another system's EFI/BOOT: other");
    CHECK(efifb_write(root, EFIFB_SOURCE) == 1, "exists: not written");
    CHECK(efifb_refresh(root, EFIFB_SOURCE) == 1 && efifb_remove(root) == 1, "exists: no refresh, no removal");
    CHECK(same(LOADER, "another system's loader") && !exists(MARKER), "exists: loader as it was, no marker added");

    /* an empty EFI/BOOT, or a file named so, is someone's too */
    fresh();
    sub(EFIFB_DIR);
    CHECK(efifb_write(root, EFIFB_SOURCE) == 1 && !exists(LOADER), "empty EFI/BOOT: not written");
    fresh();
    put(EFIFB_DIR, "a file");
    CHECK(efifb_write(root, EFIFB_SOURCE) == 1 && same(EFIFB_DIR, "a file"), "a file named EFI/BOOT: not written");

    /* a marker that isn't ours in format (forged, extra lines) makes nothing ours */
    fresh();
    CHECK(efifb_write(root, EFIFB_SOURCE) == 0, "written again");
    put(MARKER, "LordOS removable-path fallback (a copy of EFI/LordOS's GRUB)\nsha256 zz\n");
    CHECK(efifb_state(root) == EFIFB_OTHER, "a broken marker: other");

    /* the undo removes ours, and only when EFI/BOOT holds nothing else */
    fresh();
    CHECK(efifb_write(root, EFIFB_SOURCE) == 0, "written for the undo");
    put(EFIFB_DIR "/fbx64.efi", "added by another system");
    CHECK(efifb_remove(root) == 1 && exists(LOADER), "another file beside ours: left");
    fresh();
    CHECK(efifb_write(root, EFIFB_SOURCE) == 0 && efifb_remove(root) == 0 && !exists(EFIFB_DIR), "ours alone: removed with its folder");

    /* nothing to copy: a failed write leaves no EFI/BOOT behind */
    fresh();
    CHECK(efifb_write(root, "EFI/LordOS/missing.efi") == -1 && !exists(EFIFB_DIR), "failed write: EFI/BOOT removed again");
    /* a 64-bit computer with a 32-bit EFI: the same rules, with BOOTIA32.EFI and EFI/LordOS/grubia32.efi */
    fresh();
    put(EFIFB_SOURCE_IA32, "GRUB ia32 one");
    CHECK(efifb_write(root, EFIFB_SOURCE_IA32) == 0 && same(EFIFB_DIR "/" EFIFB_LOADER_IA32, "GRUB ia32 one") && !exists(LOADER), "ia32: written under its own name only");
    CHECK(efifb_state(root) == EFIFB_OURS, "ia32: ours");
    put(EFIFB_SOURCE, "GRUB two");
    CHECK(efifb_refresh(root, EFIFB_SOURCE) == 1 && same(EFIFB_DIR "/" EFIFB_LOADER_IA32, "GRUB ia32 one") && !exists(LOADER), "ia32: the 64-bit GRUB never lands there");
    put(EFIFB_SOURCE_IA32, "GRUB ia32 two");
    CHECK(efifb_refresh(root, EFIFB_SOURCE_IA32) == 0 && same(EFIFB_DIR "/" EFIFB_LOADER_IA32, "GRUB ia32 two"), "ia32: refreshed");
    put(LOADER, "another system's 64-bit loader");
    CHECK(efifb_remove(root) == 1 && exists(EFIFB_DIR "/" EFIFB_LOADER_IA32), "ia32: another loader beside ours: left");
    fresh();
    put(EFIFB_SOURCE_IA32, "GRUB ia32 one");
    CHECK(efifb_write(root, EFIFB_SOURCE_IA32) == 0 && efifb_remove(root) == 0 && !exists(EFIFB_DIR), "ia32: ours alone, removed");
    /* on every other computer the ia32 GRUB doesn't exist: its refresh finds nothing to do */
    fresh();
    CHECK(efifb_write(root, EFIFB_SOURCE) == 0 && efifb_refresh(root, EFIFB_SOURCE_IA32) == 1 && same(LOADER, "GRUB one"), "64-bit EFI: the ia32 refresh does nothing");

    /* the package engine's step after a GRUB update (efifb_follow), and "does the computer find our GRUB there?" */
    fresh();
    CHECK(efifb_follow(root) == 1 && !exists(EFIFB_DIR), "follow: no copy, none made");
    CHECK(!efifb_has(root, EFIFB_SOURCE), "has: no EFI/BOOT");
    CHECK(efifb_write(root, EFIFB_SOURCE) == 0 && efifb_has(root, EFIFB_SOURCE) && efifb_follow(root) == 1, "follow: already the same");
    CHECK(!efifb_has(root, EFIFB_SOURCE_IA32), "has: a 64-bit copy is none for a 32-bit EFI");
    put(EFIFB_SOURCE, "GRUB two");
    CHECK(!efifb_has(root, EFIFB_SOURCE), "has: an older copy of ours isn't the GRUB just installed");
    CHECK(efifb_ours(root, EFIFB_SOURCE) && !efifb_ours(root, EFIFB_SOURCE_IA32), "ours: the older copy is, and only under its own name");
    CHECK(efifb_follow(root) == 0 && same(LOADER, "GRUB two") && efifb_has(root, EFIFB_SOURCE), "follow: the 64-bit copy");
    put(LOADER, "another system's");
    CHECK(efifb_follow(root) == 1 && same(LOADER, "another system's") && !efifb_has(root, EFIFB_SOURCE) && !efifb_ours(root, EFIFB_SOURCE), "follow: another system's is left alone");
    fresh();
    put(EFIFB_SOURCE_IA32, "GRUB ia32 one");
    CHECK(efifb_write(root, EFIFB_SOURCE_IA32) == 0 && efifb_has(root, EFIFB_SOURCE_IA32) && !efifb_has(root, EFIFB_SOURCE), "has: the 32-bit copy");
    put(EFIFB_SOURCE_IA32, "GRUB ia32 two");
#if defined(__x86_64__)
    CHECK(!efifb_has(root, EFIFB_SOURCE_IA32) && efifb_follow(root) == 0 && same(EFIFB_DIR "/" EFIFB_LOADER_IA32, "GRUB ia32 two") && efifb_has(root, EFIFB_SOURCE_IA32), "follow: the 32-bit copy");
#endif

    /* a symlink as the loader is not read through */
    fresh();
    CHECK(efifb_write(root, EFIFB_SOURCE) == 0, "written before the link");
    {
        char p[256], t[256];
        snprintf(p, sizeof p, "%s/%s", root, LOADER);
        snprintf(t, sizeof t, "%s/%s", root, EFIFB_SOURCE);
        unlink(p);
        if (symlink(t, p)) perror(p);
        CHECK(efifb_state(root) == EFIFB_OTHER, "a link as the loader: other");
    }

    char cmd[128];
    snprintf(cmd, sizeof cmd, "rm -rf -- '%s'", root);
    if (system(cmd)) {}
    printf("efifallback-test: %d ok, %d failed\n", ok, bad);
    return bad ? 1 : 0;
}
