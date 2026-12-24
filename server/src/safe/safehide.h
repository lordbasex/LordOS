/* safehide.h — the names of the files inside a safe don't go into LordOS's logs (docs/ENCRYPTED-DISKS.md section 7). Used by
 * lordlog.c's stamping child, where every line of lord-server's and the shell's passes. libc only, no file is looked at.
 *
 * Until a safe is opened, nothing changes. Once one has been open in the session (safe/safelist.c leaves a flag in the session's
 * runtime folder before root is asked), a line that names something of the person's is cut there: in the home folder, but for
 * LordOS's own folders in it, and in /media, /mnt and /run/media. A link, a safe that closed or a path that is gone need no rule
 * of their own. The names have spaces, so nothing says where a path ends: the rest of the line goes with it, and "*" stands for it. */
#ifndef LORD_SAFE_SAFEHIDE_H
#define LORD_SAFE_SAFEHIDE_H

#include <stddef.h>
#include <string.h>

#define SAFEHIDE_FLAG "safe-was-open"

/* cuts line in place, once a safe was open; the new length. home: the person's, no slash at the end ("" or NULL: none) */
static inline size_t safehide(char *line, size_t n, const char *home) {
    static const char *const disks[] = { "/media/", "/mnt/", "/run/media/" };
    static const char *const own[] = { ".config/lordos/", ".local/share/lordos/", ".local/state/lordos/", ".cache/lordos/" };
    char *cut = NULL;
    for (size_t i = 0; i < sizeof disks / sizeof *disks; i++) for (char *p = line; (p = strstr(p, disks[i])); p += strlen(disks[i])) {
        char *c = p + strlen(disks[i]);
        if (*c && *c != ' ' && (!cut || c < cut)) { cut = c; break; }
    }
    size_t hl = home ? strlen(home) : 0;
    const char *const roots[] = { home, "~" };
    for (int r = 0; r < 2; r++) {
        size_t l = r ? 1 : hl;
        for (char *p = line; l > 0 && (l > 1 || r) && (p = strstr(p, roots[r])); p += l) {
            if (p[l] != '/' || !p[l + 1] || p[l + 1] == ' ') continue;
            int mine = 0;
            for (size_t i = 0; i < sizeof own / sizeof *own; i++) mine |= !strncmp(p + l + 1, own[i], strlen(own[i]));
            if (!mine && (!cut || p + l + 1 < cut)) { cut = p + l + 1; break; }
        }
    }
    if (!cut) return n;
    cut[0] = '*';
    if (cut < line + n) cut[1] = 0;
    return (size_t)(cut + 1 - line);
}

#endif
