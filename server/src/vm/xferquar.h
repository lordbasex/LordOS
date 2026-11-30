/* xferquar.h — quarantine for what a machine writes into its transfer folder (docs/VIRTUALIZATION.md 6.7.1, "Writing from
 * the machine"; GitHub #292; approved by the maintainer on 2026-11-29; AGENTS.md "Machines' transfer folder").
 *
 * When the person let a machine write into its transfer folder (xferwrite.h), lord-vm runs one child process for as long
 * as the machine runs (xq_watch, forked before the folder's writable virtiofsd starts; it applies lord-vm's own Landlock
 * itself, so it has exactly lord-vm's rights there). It
 * watches the folder and each folder in it with inotify and puts each file in quarantine as soon as its event comes
 * (made, written, its mode changed, moved in; a folder made or moved in is walked at once), and walks the whole folder
 * again a moment after changes as a safety net. Every regular file:
 *
 *   - no exec bit: the mode loses 0111 and set-user-ID, set-group-ID and sticky (07111), so nothing in it runs here as a
 *     program and a desktop entry in it is never a trusted launcher;
 *   - marked as coming from the machine, with the marks a file sent with "Send to LordOS" has (vm/vmrecv.c):
 *     user.lordos.quarantine "1", user.lordos.from (the machine's name), user.lordos.machine (its id),
 *     user.xdg.origin.url "lordos-machine:<id>". Files shows "From <machine>" and never opens a program, installer,
 *     package or desktop entry with a double click (apps/files/quarantine.js); a copy keeps the marks (fsops_copy_marks).
 *     A file already marked keeps its marks (one sent by another machine stays that machine's).
 *
 * The guest can't remove or change the marks: the transfer folder's virtiofsd runs without --xattr. Anything in a
 * writable transfer folder is treated as the machine's, a file the person put there too (the machine could change it).
 *
 * The walk never follows a link and never leaves the folder: every step is openat() from the folder's descriptor with
 * O_NOFOLLOW, links, FIFOs, sockets and devices are left alone, a file's mode and marks are changed through an O_PATH
 * descriptor of exactly the file that was checked (/proc/self/fd/N), never through its name. At most XQ_DEPTH levels and
 * XQ_ENTRIES entries per walk and XQ_WATCHES folders watched: past any of them the child fails closed (lord-vm takes the
 * folder from the machine). Nothing is deleted, moved or read. */
#ifndef LORD_VM_XFERQUAR_H
#define LORD_VM_XFERQUAR_H

#ifndef XQ_DEPTH
#define XQ_DEPTH 64
#endif
#ifndef XQ_ENTRIES                /* (tests build with smaller limits) */
#define XQ_ENTRIES 200000
#endif
#ifndef XQ_WATCHES
#define XQ_WATCHES 4096
#endif
#define XQ_SETTLE_MS 250          /* a walk this long after the last change… */
#define XQ_LATEST_MS 2000         /* …and at most this long after the first one */

typedef struct {
    int files;          /* regular files seen */
    int changed;        /* files whose mode or marks were changed */
    int unmarked;       /* files that couldn't be marked (a file system without user xattrs) */
    int skipped;        /* entries left alone: links, FIFOs, sockets, devices */
    int toodeep;        /* folders past XQ_DEPTH (not walked: a limit reached) */
    int unreadable;     /* folders that couldn't be read even after u+rx was given back (a limit reached) */
    int truncated;      /* the walk stopped at XQ_ENTRIES */
    int watched;        /* folders the inotify descriptor watches after the walk */
    int unwatched;      /* folders left unwatched (XQ_WATCHES reached, or inotify refused one) */
} XqStats;

/* One file in quarantine: name in folder dfd (one path element: no '/', never "." or ".."), opened with O_PATH|O_NOFOLLOW.
 * → 1 changed, 0 nothing to change, -1 refused (a bad name, not a regular file, a link, gone) */
int xq_mark_at(int dfd, const char *name, const char *machine_name, const char *machine_id, int *unmarked);

/* The whole folder (root: a descriptor of the transfer folder), as above. ino: an inotify descriptor whose watches it adds
 * for each folder it walks (-1: none); the watches it holds are remembered across walks (one watcher per process), a
 * removed one is forgotten by xq_forget. → 0, -1 (root isn't a folder) */
int xq_sweep(int root, const char *machine_name, const char *machine_id, int ino, XqStats *st);
void xq_forget(int wd);

/* A walk that reached a limit (XQ_ENTRIES, XQ_DEPTH), found a folder it couldn't read (a guest's folder of mode 000 or
 * 0300 gets u+rx back through an O_PATH descriptor first) or left a folder unwatched (XQ_WATCHES, inotify's own limit, out of
 * descriptors): what's past it can't be quarantined, so the folder must be taken from the machine (fail closed) */
int xq_failed(const XqStats *st);

/* Whether the folder's file system keeps user xattrs (a probe file made and removed through root): without them the
 * marks can't be kept, and lord-vm keeps the folder read-only (the exec bits alone aren't enough). 1 or 0 */
int xq_xattrs_ok(int root);

#define XQ_FAIL 3

/* The child's loop: walks once, then for each inotify event puts that very file in quarantine at once (a folder made or
 * moved in is walked and watched at once), and walks the whole folder again a moment after changes (XQ_SETTLE_MS, at
 * most XQ_LATEST_MS: the safety net) and after an inotify overflow, until SIGTERM (one last walk, then 0). → XQ_FAIL as
 * soon as a limit is reached (xq_failed) or inotify can't be used: lord-vm then stops the folder's virtiofsd. Logs one
 * line on stderr for each walk that changed something and for the reason it fails */
int xq_watch(int root, const char *machine_name, const char *machine_id);
/* the same, and once the first walk is done and every folder is watched (before any event is read), one byte on ready_fd,
 * which is then closed (-1: none). lord-vm forks the watcher before the folder's writable virtiofsd and starts that
 * virtiofsd only after this byte, so nothing the machine writes comes before the watch (#292) */
int xq_watch_ready(int root, const char *machine_name, const char *machine_id, int ready_fd);

#endif
