/* fonts.h — catalog of installed fonts (TTF/OTF/TTC) to pick the terminal's font.
 *
 * Searches LordOS's assets/fonts, /usr/share/fonts, /usr/local/share/fonts,
 * ~/.local/share/fonts and ~/.fonts. It only reads the name/OS-2/post/hmtx tables with our own
 * parser that validates bounds; stb_truetype loads only the font that is chosen. */
#ifndef LORD_FONTS_H
#define LORD_FONTS_H

#include <stddef.h>

typedef struct {
    char family[64], style[48], ps[64];
    char path[512];
    int index;                  /* inside a .ttc */
    int weight, italic, mono, color;
} FontEntry;

void fonts_set_builtin_dir(const char *dir);
/* Scans (once; force = rescan) and returns the catalog. */
/* The first catalog built on a thread of its own (startwarm.c, at the start of a session): own is the builtin folder,
 * home $HOME (copied: no getenv there). 0 started. fonts_list waits for it; fonts_ready() says whether it would have
 * to (0 while it runs: text layout then goes on with Inter alone, fonts.c). When fonts_bg_fd() (-1 when there is none)
 * is readable the main loop calls fonts_bg_dispatch(): the catalog is taken, and 1 means some text was laid out
 * without it, so every text must be laid out and painted again (text_layout_flush). */
int fonts_scan_async(const char *own, const char *home);
int fonts_ready(void);
int fonts_bg_fd(void);
int fonts_bg_dispatch(void);
/* The catalog's cache file (lord-server: ~/.cache/lordos/fonts.cache) and how a new one is saved (off the caller's
 * thread: bgsave). Without it (tests, the bench) every catalog is a full scan, as before. Set before any thread. */
void fonts_set_cache(const char *path, void (*save)(const char *path, const char *text, size_t len));
const FontEntry *fonts_list(int force, int *count);
/* Best variant of the family for bold/italic; NULL if none exists. */
const FontEntry *fonts_pick(const char *family, int bold, int italic);
/* By PostScript name (as terminal profiles exported by other terminal emulators save it: "JetBrainsMono-Regular"). */
const FontEntry *fonts_by_ps(const char *ps);
/* First installed color font (Noto Color Emoji...). */
const FontEntry *fonts_color(void);

#endif
