/* droidicon.h — Android app icons for lord-server's images (AGENTS.md "Android app icons through lord-media", approved by
 * the maintainer on 2026-12-07; LordOS-bridge docs/ANDROID.md §3.2, item N4 for icons only).
 *
 * An <Image> whose src is "android:<package>" (sdk/androidicon.js) shows that app's icon from lord-droid-wm's checked
 * export, ~/.local/share/lordos/android/icons/<package>.png (XDG_DATA_HOME), and nothing else: the package name passes
 * Android's grammar before it becomes a file name, the file is opened O_NOFOLLOW (a regular file of at most
 * DROIDICON_MAX_BYTES) and must pass droidicon_check (256 x 256, 8-bit RGBA). Its bytes go into a sealed memfd and
 * lord-media re-encodes them (MW_EDIT "format=png", after sandbox_apply_helper) into an O_EXCL file in
 * $XDG_RUNTIME_DIR/lordos; only that output is read here, and only if it is 256 x 256 again. lord-server never decodes
 * the exported file. Anything that fails (the check, the budget of a sync, lord-media, its time limit, the output's
 * size) leaves the image empty and tells the shell "androidIcon" { pkg, ok: false }; only { ok: true } makes
 * sdk/androidicon.js show it, so anything else is the generic Android icon, never the raw file. JS gets no way to read
 * the container's files: no new lord.* call, and the folder is refused as a plain image path (droidicon_path_refused). */
#ifndef LORD_DROIDICON_H
#define LORD_DROIDICON_H

#include "../ui/ui.h"
#include "droidiconchk.h"

/* Called by the desktop session before its theme loads; app mode (lord-server --app) never asks lord-media. */
void droidicon_enable(void);

/* "android:<package>" → the icon's image (one holder: image_release); empty until lord-media answers; NULL when the
 * spec or the package name is bad. */
Image *droidicon_get_spec(const char *spec);

/* media.c: a JP_DROIDICON job ended (tag: the src media_job was given; ok: lord-media wrote tmp) */
void droidicon_done(int tag, int ok, const char *tmp, const char *dst);

/* 1 when path (any spelling, links followed) is in lord-droid-wm's icon folder: js.c refuses such a path as a plain
 * <Image> src or thumbnail, so the exported file is never decoded by lord-server; only "android:<package>" shows it. */
int droidicon_path_refused(const char *path);
/* the same of a file already open, by where it really is: for a picture on another computer, whose path is never looked at on
 * the interface's thread (GitHub #698). Any thread. */
int droidicon_fd_refused(int fd);

#endif
