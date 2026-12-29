/* fsprotect.h — the paths of a home that nothing outside LordOS's own code may write or be handed (fsops.c's deny list),
 * and the check that finds them behind links. No state of a session: lord.fs asks through fsops.c with its own home, and
 * the root side of folder sharing (share/shfolder.c) asks with the home of the person who shares, so there is one list
 * and not a copy of it. Header only: libc and nothing else. */
#ifndef LORD_FSPROTECT_H
#define LORD_FSPROTECT_H

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

/* p is root or lies under it */
static inline int fsprotect_under(const char *p, const char *root) {
    size_t n = strlen(root);
    return n > 1 && !strncmp(p, root, n) && (p[n] == 0 || p[n] == '/');
}

#define VAULT_DIR "/.local/share/lordos/vault"
#define VAULTS_DIR "/.local/share/lordos/vaults"       /* what lord-server says about the vaults, and no lord-vault may: which one each browser uses (webpw/wplinks.h) */

/* below the home; the last entry is NULL */
static const char *const fsprotect_paths[] = { "/.local/share/applications", "/.config/autostart",
                                           "/.local/share/lordos/apps", "/.config/lordos/settings.json",
                                           "/.config/lordos/permisos.json",
                                           "/.config/lordos/firewall.json", /* network permissions: an app does not write its own rules */
                                           "/.config/lordos/fwlists.json",  /* (0.8.5) subscribed blocklists: only lord.fw */
                                           "/.config/lordos/fwlists.txt",   /* their compiled entries, read by lord-netperm */
                                           "/.cache/lordos/fwlists",        /* their downloads: only lord-server writes them */
                                           "/.cache/lordos/web",            /* Web apps' own icons, shown as that app in the Dock: only lord.webapps (docs/WEBAPPS.md) */
                                           "/.config/lordos/safes.json",    /* when each safe closes by itself: only the person, through lord.safe.setClosing (src/safe/safeconf.h) */
                                           "/.config/lordos/safes-rescued.json", "/.config/lordos/safes-rescued.json.tmp",    /* the folders with what came out of a damaged safe (src/safe/saferescue.h) */
                                           "/.config/lordos/safes.json.tmp", /* and the file it is written to first */
                                           "/.config/lordos/backup.json",   /* Backups: decides where the data goes */
                                           "/.config/lordos/backup.json.new", /* and the file it is written to first */
                                           "/.config/lordos/backup-jobs.json",     /* (0.8.10.6) Backups' jobs: what is copied and where it goes, only lord-server (backup/jobs.h) */
                                           "/.config/lordos/backup-jobs.json.new", /* and the file it is written to first */
                                           "/.config/lordos/backup-jobs.json.bad", /* one that couldn't be read, kept */
                                           "/.config/lordos/backup.json.bad",
                                           "/.local/state/lordos/backup-state.json",     /* (0.8.10.6) when each destination's last backup was: only lord-server */
                                           "/.local/state/lordos/backup-state.json.new", /* and the file it is written to first */
                                           "/.config/lordos/mail",          /* Mail accounts and trusted certificates: only lord.mail.saveConfig (docs/MAIL.md) */
                                           "/.local/share/lordos/mail",     /* Mail cache: only lord-maild writes it */
                                           VAULT_DIR,    /* Passwords vaults: only lord-vault writes them (docs/PASSWORDS.md) */
                                           VAULTS_DIR,   /* only lord-server writes it, and lord-vault's sandbox doesn't have it */
                                           "/.config/lordos/databases",     /* Databases favorites (hosts, trusted certificates): only lord.sql.saveFavorites (docs/DATABASES.md) */
                                           "/.config/lordos/global-shortcuts.json",     /* the keys each Linux app may have: only the person, through the portal's sheet or Settings (docs/SHORTCUTS.md) */
                                           "/.config/lordos/global-shortcuts.json.tmp", /* and the file it is written to first */
                                           "/.config/lordos/web",           /* Web apps' registry (what lord-web starts, its permissions, the icons): only lord.webapps (docs/WEBAPPS.md) */
                                           "/.local/share/lordos/web",      /* Web apps' data, cookies and caches, per profile: only lord-web */
                                           "/.local/share/flatpak",         /* Flatpak installations, the trusted keys, overrides and exports: only `flatpak` run by the Store (docs/FLATPAK.md, E6) */
                                           "/.config/lordos/wl-sessions",   /* Linux apps' window sessions (xdg-session-management): only lord-server (src/wl/xsstore.h) */
                                           "/.config/lordos/sentinela",     /* (0.8.9.6) Sentinela's blocklist (programs ended whenever they start): only lord.sentinela.block/unblock (src/llm/blockwatch.h) */
                                           "/.local/share/lordos/themes",   /* (0.8.9.6.2) community themes: the code LordOS built and the person's confirmation, only lord-server (ui/themestore.c) */
                                           "/.local/share/lordos/lent",     /* (0.8.9.6.3) where a Flatpak app's lent copy is put back: only lord-server (src/fplent.c) */
                                           "/.local/share/lordos/themes-catalog", /* (0.8.9.6.3) the verified styles catalog, its rollback state and screenshots: only lord-server (fetch/tcsvc.c) */
                                           "/.config/lordos/flatpak-folders.json",     /* (0.8.9.6.3) the folders each Flatpak app may change: only the person, through lord.flatpak.allowFolder (src/fpfolders.c) */
                                           "/.config/lordos/flatpak-folders.json.tmp", /* and the file it is written to first */
                                           "/.config/lordos/machines-transfer.json",     /* (0.8.10, #292) which machines may write into their transfer folder: only the person, through lord.vm.setTransferWrite (src/vm/xferwrite.h) */
                                           "/.config/lordos/machines-transfer.json.tmp", /* and the file it is written to first */
                                           "/.local/share/lordos/ime/learned",     /* (#537) the words chosen in the Japanese input method: only lord-server writes them (src/imelearn.h); the person's dictionaries beside it stay theirs */
                                           "/.local/share/lordos/ime/learned.tmp", /* and the file it is written to first */
                                           "/.local/state/lordos/hands",    /* (step 2 of the Hands plan) the action log of what AI agents did: only lord-server writes it (hands/handslog.h) */
                                           "/Android/From LordOS",          /* (S2, 2026-12-07) the copies of files shared with Android apps: only lord-server writes them (droid/droidshare.h) */
                                           "/.local/share/lordos/android",  /* (X12, 2026-12-07) Android: the Store's pinned repository keys and verified caches, the app icons LordOS shows: only lord-server and LordOS's Android helpers (AGENTS.md "Android") */
                                           "/.config/chromium/External Extensions",   /* (0.8.10.6) what a browser installs or starts because a file of the person's says so, as its own programs read it (docs/PASSWORDS-BROWSER.md): extensions in Chromium */
                                           "/.config/chromium/NativeMessagingHosts",   /* the programs an extension may start */
                                           "/.config/google-chrome/NativeMessagingHosts",
                                           "/.config/google-chrome-beta/NativeMessagingHosts",
                                           "/.config/google-chrome-unstable/NativeMessagingHosts",
                                           "/.config/BraveSoftware/Brave-Browser/NativeMessagingHosts",   /* the same file starts a program in these too, though they have no connector of ours */
                                           "/.config/microsoft-edge/NativeMessagingHosts",
                                           "/.config/vivaldi/NativeMessagingHosts",
                                           "/.config/BraveSoftware/Brave-Browser-Beta/NativeMessagingHosts",
                                           "/.config/BraveSoftware/Brave-Browser-Nightly/NativeMessagingHosts",
                                           "/.config/BraveSoftware/Brave-Browser-Dev/NativeMessagingHosts",
                                           "/.config/microsoft-edge-beta/NativeMessagingHosts",
                                           "/.config/microsoft-edge-dev/NativeMessagingHosts",
                                           "/.config/microsoft-edge-canary/NativeMessagingHosts",
                                           "/.config/vivaldi-snapshot/NativeMessagingHosts",
                                           "/.config/opera/NativeMessagingHosts",
                                           "/.config/opera-beta/NativeMessagingHosts",
                                           "/.config/opera-developer/NativeMessagingHosts",
                                           "/.mozilla/native-messaging-hosts",   /* Firefox's, also when its profiles are in ~/.config/mozilla */
                                           "/.mozilla/extensions",
                                           "/.mozilla/pkcs11-modules",   /* libraries it loads */
                                           NULL };

/* …and in the folder of any other browser of that family, known here or not: rel is a path from ~/.config. (Named above, a browser's own
 * folder isn't moved either. fsops.c looks for the same name in a folder that arrives there.) In any case: a disk may take both as one */
#define FSPROTECT_HOSTS "NativeMessagingHosts"
/* where the first folder of that name in p is ("/NativeMessagingHosts…"), or NULL */
static inline const char *fsprotect_hosts_at(const char *p) {
    const size_t n = sizeof FSPROTECT_HOSTS - 1;
    for (const char *s = p; (s = strchr(s, '/')); s++) if (!strncasecmp(s + 1, FSPROTECT_HOSTS, n) && (!s[n + 1] || s[n + 1] == '/')) return s;
    return NULL;
}
static inline int fsprotect_hosts(const char *rel) {
    const char *s = fsprotect_hosts_at(rel);
    return s && (s > rel || fsprotect_hosts_at(s + 1));
}

/* one of those of a browser: whoever moves the folder it is in is told why not, and what can be moved (fs.protectedBrowser) */
static inline int fsprotect_browser(const char *p) {
    return !strncmp(p, "/.mozilla/", 10) || strstr(p, "/NativeMessagingHosts") || strstr(p, "/External Extensions");
}

/* p with its longest existing prefix resolved and the rest added back as written: a protected file that doesn't exist
 * yet is still where its folder really is (~/.config a link elsewhere, terminal.json not written yet). 0, or -1. */
static inline int fsprotect_resolve(const char *p, char *out, size_t n) {
    char head[PATH_MAX], r[PATH_MAX];
    if (snprintf(head, sizeof head, "%s", p) >= (int)sizeof head) return -1;
    size_t cut = strlen(head);
    for (;;) {
        head[cut] = 0;
        if (realpath(cut ? head : "/", r)) break;
        char *s = strrchr(head, '/');
        if (!s) return -1;
        cut = (size_t)(s - head);
    }
    const char *tail = p + cut;                     /* "" or "/rest/of/path" */
    if (!strcmp(r, "/") && tail[0] == '/') tail++;
    int w = snprintf(out, n, "%s%s", r, tail);
    return w < 0 || (size_t)w >= n ? -1 : 0;
}

/* Everything a path goes through: at gets each folder, link and file on its way, by its real path, and the end. A link is
 * whoever may write in its folder's to point elsewhere, so where a path ends isn't all there is to ask. What doesn't exist is
 * taken as written. 1 as soon as at says so, or when it can't be told */
static inline int fsprotect_walk(const char *path, int (*at)(const char *real, const void *u), const void *u) {
    char todo[2 * PATH_MAX], done[PATH_MAX] = "", to[PATH_MAX], rest[2 * PATH_MAX];
    int links = 0;
    if (!path || path[0] != '/' || strlen(path) >= PATH_MAX) return 1;
    snprintf(todo, sizeof todo, "%s", path);
    for (char *p = todo;;) {
        p += strspn(p, "/");
        if (!*p) return 0;
        size_t n = strcspn(p, "/"), dl = strlen(done);
        if (n == 1 && p[0] == '.') { p += n; continue; }
        if (n == 2 && p[0] == '.' && p[1] == '.') { char *s = strrchr(done, '/'); if (s) *s = 0; p += n; continue; }
        if (dl + n + 2 > sizeof done) return 1;
        done[dl] = '/';
        memcpy(done + dl + 1, p, n);
        done[dl + 1 + n] = 0;
        p += n;
        if (at(done, u)) return 1;
        struct stat st;
        if (lstat(done, &st) || !S_ISLNK(st.st_mode)) continue;
        ssize_t r = readlink(done, to, sizeof to - 1);
        if (r <= 0 || (size_t)r >= sizeof to - 1 || ++links > 40) return 1;
        to[r] = 0;
        if (snprintf(rest, sizeof rest, "%s%s", to, p) >= (int)sizeof rest) return 1;
        snprintf(todo, sizeof todo, "%s", rest);
        p = todo;
        char *s = strrchr(done, '/');
        if (to[0] == '/') done[0] = 0; else if (s) *s = 0;
    }
}

static inline int fsprotect_hit(const char *real, const char *p) {
    char q[PATH_MAX];
    if (fsprotect_resolve(p, q, sizeof q)) return 1;   /* can't tell where it is: treated as a hit */
    return fsprotect_under(real, q) || (strcmp(q, real) && fsprotect_under(q, real));
}

#endif
