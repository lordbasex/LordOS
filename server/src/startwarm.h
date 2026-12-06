/* startwarm.h — the files a session's first seconds read, read first on threads of their own (QA 0.8.10~ws229).
 *
 * lord-server is one thread for input, layout, painting and JS, and the first start after an upgrade read a lot from a
 * cold disk on it: every language's meta.json (lord.locale.languages), the .desktop files and their icons
 * (lord.apps.linux), the font catalog (the first text Inter can't draw), the GTK themes the portal looks for. On a
 * busy host that was 17 s of the main thread in uninterruptible disk waits, with the watchdog stopping the JS twice.
 *
 *   startwarm_start(&plan);   // once, after dropping root; returns at once
 *
 * Two threads start while the theme's bundle is checked and compiled (seconds of CPU on the main thread):
 *  - the font catalog (fonts.c fonts_scan_async): built there and taken by the main loop, which doesn't wait for it
 *    in text layout (fonts_ready);
 *  - the rest: in the order the session needs them, what the main thread will read next, read and thrown away. Only
 *    the kernel's caches (inodes, folders, pages) keep it; nothing computed is used, so what the main thread reads
 *    and decides is exactly what it was. It only finds the disk work already done (or under way: it then waits for
 *    that read instead of starting its own).
 * Neither writes anything (the catalog's cache is saved by the main thread through bgsave), follows the plan's paths
 * anywhere else, or calls getenv (the main thread changes the environment meanwhile). The warming thread runs at
 * nice 10 and the lowest best-effort disk priority, and ends when its list is done. */
#ifndef LORD_STARTWARM_H
#define LORD_STARTWARM_H

#include <limits.h>
#include <stddef.h>

typedef struct {
    char home[PATH_MAX];        /* $HOME */
    char assets[PATH_MAX];      /* LordOS's assets folder (locales/) */
    char fonts[PATH_MAX];       /* the builtin fonts folder (fonts.c's own) */
    char lang[32];              /* $LANG's language ("es" of es_AR.UTF-8): used when settings.json names none */
    int greeter;                /* the login screen: only the locales and the fonts */
} StartWarm;

/* 0 started; -1 not (no thread: nothing is lost, the main thread reads as before) */
int startwarm_start(const StartWarm *plan);
/* the language warmed: settings.json's "language", else plan->lang; "" none (tests) */
void startwarm_language(const char *settings_text, const char *fallback, char *out, size_t n);
/* 1 when the thread has finished its list (tests, logs) */
int startwarm_done(void);

#endif
