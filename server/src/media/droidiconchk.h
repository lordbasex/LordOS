/* droidiconchk.h — the plain checks of Android app icons (AGENTS.md "Android app icons through lord-media"; LordOS-bridge
 * docs/ANDROID.md §3.2): the package grammar, the structural gate of an exported icon (the same as lord-droid-wm's
 * dw_png_check_export: a check, never a decoder) and the limits of a sync. No I/O: tests/droidicon_test.c. */
#ifndef LORD_DROIDICONCHK_H
#define LORD_DROIDICONCHK_H

#include <stddef.h>
#include <stdint.h>

#define DROIDICON_DIM        256                 /* LordOSIconExport: every icon exactly 256 x 256, 8-bit RGBA */
#define DROIDICON_MAX_BYTES  (512 * 1024)        /* one icon file, as lord-droid-wm's DW_ICON_MAX */
#define DROIDICON_PKG_MAX    200                 /* as lord-droid-wm's DW_PKG_MAX */
/* a sync's limits: at most this many re-encodes and bytes handed to lord-media in any window of DROIDICON_WINDOW_MS
 * (lord-droid-wm's sync writes them together; a folder that keeps changing can't keep lord-media busy) */
#define DROIDICON_WINDOW_MS  60000.0
#define DROIDICON_COUNT_CAP  128
#define DROIDICON_BYTES_CAP  (16u * 1024 * 1024)

/* Android's package grammar: two or more dot-separated segments, each [A-Za-z][A-Za-z0-9_]*, at most DROIDICON_PKG_MAX
 * bytes. The only shape that becomes a file name here. */
int droidicon_pkg_ok(const char *pkg);

/* The exporter's PNG: signature, IHDR first, exactly DROIDICON_DIM square, bit depth 8, colour type 6 (RGBA), no
 * interlace, compression and filter 0, every chunk inside the file, an IDAT and an IEND, at most DROIDICON_MAX_BYTES.
 * NULL if it passes, else a short reason. Not a decoder: the pixels are only ever read by lord-media. */
const char *droidicon_check(const unsigned char *b, size_t n);

typedef struct { double start; int count; size_t bytes; } DroidBudget;
/* Takes one icon of `bytes` from the budget at time now (ms): 0, or -1 when the window's count or bytes would pass
 * their caps (the icon is then the generic one until the window passes). */
int droidicon_budget_take(DroidBudget *b, double now, size_t bytes);

/* FNV-1a 64 of the bytes: tells apart two versions of one app's icon in the image cache's key */
uint64_t droidicon_hash(const unsigned char *b, size_t n);

#endif
