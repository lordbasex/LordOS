/* xferquar.h — quarantine for what a machine writes into its transfer folder (docs/VIRTUALIZATION.md 6.7.1, "Writing from
 * the machine"; GitHub #292; approved by the maintainer on 2026-11-29; AGENTS.md "Machines' transfer folder").
 *
 * When the person let a machine write into its transfer folder (xferwrite.h), lord-vm runs one child process for as long
 * as the machine runs (xq_watch, forked after lord-vm's own Landlock, so it has exactly lord-vm's rights there). It
 * watches the folder and each folder in it with inotify and, a moment after anything changed, walks the folder again
 * and puts every regular file in quarantine:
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
 * XQ_ENTRIES entries per walk, XQ_WATCHES folders watched (past that, a walk every XQ_RESCAN_MS while anything is left
 * unwatched). Nothing is deleted, moved or read. */
#ifndef LORD_VM_XFERQUAR_H
#define LORD_VM_XFERQUAR_H

#define XQ_DEPTH 64
#define XQ_ENTRIES 200000
#define XQ_WATCHES 4096
#define XQ_SETTLE_MS 250          /* a walk this long after the last change… */
#define XQ_LATEST_MS 2000         /* …and at most this long after the first one */
#define XQ_RESCAN_MS 10000

typedef struct {
    int files;          /* regular files seen */
    int changed;        /* files whose mode or marks were changed */
    int unmarked;       /* files that couldn't be marked (a file system without user xattrs) */
    int skipped;        /* entries left alone: links, FIFOs, sockets, devices, folders past XQ_DEPTH */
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

/* The child's loop: walks once, then again after each change, until SIGTERM (one last walk, then it returns 0). Logs one
 * line on stderr for each walk that changed something. → 0, or -1 when inotify can't be used (a walk every XQ_RESCAN_MS
 * instead, until SIGTERM) */
int xq_watch(int root, const char *machine_name, const char *machine_id);

#endif
