/* fpfolders.h — folders a Flatpak app may change (docs/FLATPAK.md, "Folders an app may change"; AGENTS.md, Flatpak
 * entries; approved by the maintainer 2026-11-29).
 *
 * Why: a Flatpak app's home is read-only in its view (home_ro, E2) but for its own ~/.var/app/<id>, the person's folders
 * of user-dirs.dirs and the opened path. An app whose own file dialog saves a new document elsewhere (LibreOffice's
 * in-process GtkFileChooserDialog never asks the FileChooser portal) fails with EROFS, and LordOS never sees that dialog.
 * So the person may let one app change one more folder: asked where LordOS does see the intent (Files' "Open with" of a
 * file in such a folder, Files' "Let a Flatpak app save here…", Settings → Flatpak → the app's page), and kept in a list
 * only the person edits. At launch each listed folder is bound writable in that app's view, as the person's folders are,
 * and given to Flatpak with --filesystem=<folder>.
 *
 * The list: ~/.config/lordos/flatpak-folders.json (fsops_protected, with its .tmp; ~/.config/lordos is hidden from every
 * Flatpak app and read-only in its view), written only by lord-server from the person's own Settings and Files sheets
 * (lord.flatpak.allowFolder / revokeFolder / folderFileOnly, refused to an AI agent's input: hands_native_guard; not in
 * the broker nor in a community theme's realm). Every field is checked again when it is read; a folder that no longer
 * passes (gone, now a link, now protected) is skipped at launch with a log line and shown as unavailable in Settings.
 *
 *   { "version": 1, "apps": { "<id>": { "allow": ["/home/u/Projects/a"], "only": ["/home/u/x"] } } }
 *
 * "allow": the folders the app may change. "only": folders the person answered "Only this file" for (the lent copy, as
 * before; not asked again). Everything runs with lord-server's own user rights: no root, no admin action. */
#ifndef LORD_FPFOLDERS_H
#define LORD_FPFOLDERS_H

#include <limits.h>
#include <stddef.h>

#define FPF_FILE "flatpak-folders.json"          /* in ~/.config/lordos */
#define FPF_ALLOW_MAX 16                         /* folders per app (also FPAK_FOLDERS_MAX) */
#define FPF_ONLY_MAX 64                          /* "Only this file" answers per app */
#define FPF_APPS_MAX 128
#define FPF_TEXT_MAX (512u << 10)                /* the file's size cap */

/* Why a folder can't be allowed (FPF_OK when it can) */
enum {
    FPF_OK = 0,
    FPF_E_PATH,         /* not absolute, not canonical, a link on its way, a ':' or a control character, too long */
    FPF_E_NOTDIR,       /* not a folder (or gone) */
    FPF_E_OUTSIDE,      /* not inside the home or the user's mounts */
    FPF_E_ROOT,         /* the home itself or a mounts folder itself (/media/<user>, /run/media/<user>) */
    FPF_E_HIDDEN,       /* a hidden folder, or inside one (a '.' path element) */
    FPF_E_PROTECTED,    /* protected (fsops_protected, resolved), holds one, or the launcher's grant rules refuse it
                         * (apps_grant_ok: keys, startup, credential stores, ~/.var/app…) */
};
const char *fpf_reason(int e);                   /* "path", "notdir"…: flathub.folders.why.<x> in the catalogs; "" for FPF_OK */

/* A folder the person may let an app change: canonical (path_canonical), exactly what realpath gives (no link anywhere on
 * its way), a real folder, inside the home or the user's mounts (fsops_allowed) but never one of their roots, no element
 * starting with '.', no ':' (Flatpak's own syntax) and no control character, not protected (fsops_protected_resolved,
 * which also covers a folder holding a protected one) and allowed by apps_grant_ok (the launcher's sensitive and
 * lend_sensitive lists, which refuse ~/.var/app and every ancestor of those). → FPF_OK or FPF_E_*. */
int fpf_folder_ok(const char *path);

/* The list's folder: ~/.config/lordos of home (tests: any folder). 0, or -1. */
int fpf_init(const char *cfgdir);
int fpf_start(void);                             /* lord-server: fpf_init($HOME/.config/lordos) */

/* The folders app id may change, from the file, each checked again: shape always (canonical, no ':'), and with live
 * set fpf_folder_ok too (the launcher; a folder that fails is skipped with a log line). out gets up to max paths
 * (PATH_MAX each). → the number, 0 when none or the file can't be read. */
int fpf_list(const char *id, char (*out)[PATH_MAX], int max, int live);
enum { FPF_S_ASK, FPF_S_ALLOWED, FPF_S_ONLY };
int fpf_state(const char *id, const char *folder);   /* FPF_S_* for that exact folder */

/* The person's answers (the callers check hands_native_guard). Each re-reads the file, checks the id (fpak_id_ok) and
 * the folder (fpf_folder_ok; revoke and forget accept any well-formed listed path, so a vanished folder can be removed),
 * writes the whole file again (new file, fsync, rename) and logs one audit line. allow also drops a matching "only";
 * only drops a matching "allow". → 0, -1 (refused: bad id or folder, FPF_ALLOW_MAX reached, can't write), or FPF_E_* > 0
 * from fpf_folder_ok. */
int fpf_allow(const char *id, const char *folder);
int fpf_revoke(const char *id, const char *folder);
int fpf_only(const char *id, const char *folder, int on);

/* The whole list for Settings: {"apps":{"<id>":{"allow":[{"path":…,"ok":true|false}],"only":[…]}}}. → bytes, -1 */
int fpf_json(char *out, size_t n);

/* Policy hook, apps.c's (lord-server); tests replace it. */
int apps_grant_ok(const char *path);

#endif
