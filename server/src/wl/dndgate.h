/* dndgate.h — who may drop files on LordOS (wl.c, the dnd_* code; see dndgate.c). */
#ifndef LORD_DNDGATE_H
#define LORD_DNDGATE_H

#include <stddef.h>

#define DNDG_READ_MS 5000               /* how long a claimed drop's list may take to arrive */

/* 1 if rootfd (a directory: a client's /proc/<pid>/root) is a Flatpak sandbox's root: .flatpak-info is
 * there (any kind of entry; a symlink is not followed). Also 1 if rootfd < 0: what can't be looked at counts
 * as sandboxed. */
int dndg_root_sandboxed(int rootfd);

/* 0 only on positive evidence that the process is not sandboxed: its /proc/<pid>/root has no .flatpak-info
 * and is our own "/", and its mount, pid and user namespaces are ours. 1 for anything else, and if it can't be
 * looked at (pid <= 0, gone, not ours). Its drags and clipboard file lists never hand files to LordOS. */
int dndg_pid_sandboxed(int pid);
/* The same, for a process's /proc/<pid> directory already open (procfd): what it says is that process's,
 * even if its pid is someone else's by then. 1 if procfd < 0. */
int dndg_proc_sandboxed(int procfd);

/* 1 if a drag's type mime is a list of files (text/uri-list, and the file managers' and the portals' lists): left
 * out of a contained drag's offer to a target that would open those files and hand them on (wl.c: lord-web gives a
 * page the files of a drop). */
int dndg_file_mime(const char *mime);

/* What a Linux app's drag released over LordOS may give it (0.8.10, QA ws231: a browser's drag of a link or an image
 * dropped nothing on Terminal or Files). Files: a text/uri-list of this machine's files (urilist.c); text: a link or
 * plain text (text/plain, UTF8_STRING, text/x-moz-url, a text/uri-list of anything); data: one file's bytes, as
 * Chromium offers a page's image (application/octet-stream;name="<file name>"), which Files saves under that name. */
enum { DNDG_FILES = 1, DNDG_TEXT = 2, DNDG_DATA = 4 };
#define DNDG_TEXT_MAX (1u << 20)        /* the most bytes of text read (the raw type; its text is no longer) */
#define DNDG_DATA_MAX (32u << 20)       /* the most bytes of one file's data (lord.fs.write's own limit) */
#define DNDG_NAME_MAX 255

/* the kinds (DNDG_*) a drag offering these types carries */
int dndg_kinds(const char *const *mimes, int n);
/* the type to read for a taker of want (DNDG_* bits): files first, then data, then text, each its best type; the kind,
 * with *mime one of mimes, or 0 */
int dndg_pick(const char *const *mimes, int n, int want, const char **mime);
/* the file name in application/octet-stream;name="…" (Chromium's quoting: \\ and \"), checked: 1..DNDG_NAME_MAX bytes of
 * valid UTF-8, no '/', no control character (C0, DEL, C1), no bidi, zero-width or other invisible format character, no
 * line separator or noncharacter, not hidden (no leading '.', so neither "." nor ".."), no space or dot at either end,
 * not a device name Windows reserves (CON, NUL, COM1…); 0 and out filled, or -1 */
int dndg_data_name(const char *mime, char *out, size_t n);
/* a dropped text of type mime as UTF-8 for LordOS (malloc'd, NUL-ended, *outlen its length), or NULL if nothing is
 * left: text/x-moz-url is UTF-16 "URL\nTitle" (the URL kept), a text/uri-list its URIs one a line (comments left out);
 * invalid UTF-8 and control characters (but tab and newline; CR LF becomes LF) are left out, so an escape sequence
 * can't reach a terminal */
char *dndg_text(const char *mime, const char *buf, size_t len, size_t *outlen);

/* A Linux app's drop on LordOS, and who may take it: only what runs while the UI handles the release that
 * made the drop. pending: a drop is waiting; claimable: that release is being handled; claimed: someone took it. */
typedef struct { int pending, claimable, claimed; } DropGate;
void dndg_drop(DropGate *g);            /* the release dropped on LordOS: claimable until dndg_release_done */
int  dndg_claim(DropGate *g);           /* 1 once, and only while claimable */
int  dndg_release_done(DropGate *g);    /* the release went to the UI: 1 if its drop was not claimed (cancel it) */
void dndg_reset(DropGate *g);           /* the drop ended (read, cancelled, or its source gone) */

#endif
