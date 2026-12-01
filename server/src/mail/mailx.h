/* mailx.h — Mail stage 7's two lord-server verbs for the isolated Mail (docs/MAIL.md "Beyond the classic client"):
 *
 *   - a large attachment through LordOS Cloud: one file Mail holds is copied into a folder of a cloud account the person
 *     chose, then shared with the cloud code's own public link (mailxjobs.c, cloud_link);
 *   - meeting prep's local search: names and short excerpts of the person's files and notes that match a query.
 *
 * This file is the pure, testable core (tests/mailx_test.c): the name and folder rules, the copy into an already open
 * folder (no path outside it, no symlink followed, nothing overwritten), and the walk of the home folder (no symlink,
 * no dot-directory, no other filesystem, a caller's veto on every path, bounded). mailxjobs.c runs them on threads. */
#ifndef LORD_MAILX_H
#define LORD_MAILX_H

#include <stddef.h>
#include <stdint.h>

#define MX_NAME_MAX 180            /* bytes of a file name made in the cloud */
#define MX_COMP_MAX 120            /* bytes of one folder of the path the person typed */
#define MX_FOLDER_MAX 500
#define MX_DEPTH_MAX 6             /* folders deep */
#define MX_FILE_MAX ((uint64_t)4 << 30)

/* a folder the person typed: "" (the account's top) or up to MX_DEPTH_MAX names joined by '/', none empty, ".", "..",
 * starting with '.' or a space, ending with a space, or with a control byte or invalid UTF-8. 1 if valid */
int mx_folder_ok(const char *folder);

/* a file name from an attachment's name: the last path part, control bytes, '/' and '\' and invalid UTF-8 made '_',
 * leading dots and spaces and trailing spaces and dots dropped, cut at MX_NAME_MAX on a character boundary;
 * "attachment" when nothing is left. Always writes a valid name */
void mx_name_clean(const char *in, char *out, size_t n);

/* a resolved path the session's Mail may share: absolute, with no part that starts with '.' (no dot-file, no ~/.config,
 * ~/.local or ~/.cache: LordOS's and Mail's own settings, data and caches live there). 1 if so */
int mx_path_plain(const char *real);

/* a read-only fd of dir/rel, where no part of rel is a symlink or leaves dir (openat2 RESOLVE_BENEATH | NO_SYMLINKS |
 * NO_MAGICLINKS; on a kernel without it, one openat(O_NOFOLLOW) per part), and the file is a regular file with one
 * name (no hard link). rel: relative, no empty, "." or ".." part. Never a check and then an open by path: what was
 * opened is what is checked. -1 otherwise */
int mx_open_beneath(int dir, const char *rel);
/* the path a descriptor was opened at (/proc/self/fd), for checking only, never to open again. 0, or -1 */
int mx_fd_path(int fd, char *out, size_t n);

/* copies src (a read-only regular file, read from offset 0, at most max bytes) into root/folder/name, making the folders
 * (mode 0700) and never following a symlink; a name already there gets " (2)", " (3)"… before its extension (never
 * overwritten). rel gets "folder/final name". 0, or -1 with a short code: "badFolder", "badFile", "tooLarge",
 * "notFolder", "exists", "writeFailed" */
int mx_copy_into(int root, const char *folder, const char *name, int src, uint64_t max, char *rel, size_t rn, char *code, size_t cn);

/* ---- meeting prep's local search ---- */
#define LF_QUERY_MAX 200
#define LF_EXCERPT_CHARS 300
#define LF_TEXT_MAX (1u << 20)     /* bytes of a text file read for its words */
#define LF_HITS_MAX 30
#define LF_FILES_MAX 20000

typedef struct {
    char name[256];                /* the file's name */
    char rel[1024];                /* its path from the home folder */
    char excerpt[LF_EXCERPT_CHARS * 4 + 4];   /* ≤ 300 characters around the match ("" when only the name matched) */
} LfHit;

/* a query: 2 to LF_QUERY_MAX bytes after trimming spaces, valid UTF-8, no control byte. Writes the trimmed query */
int lf_query_ok(const char *q, char *out, size_t n);

/* walks home (resolved first) for files whose name or, for text files (.md .txt .markdown .org .csv) of at most
 * LF_TEXT_MAX bytes, whose words contain q (ASCII letters without case). Skips dot-files and dot-directories, "Machines",
 * symlinks, other filesystems (cloud mounts, drives), and every path blocked(real) refuses; visits at most max_files files,
 * at most 16 folders deep. Returns the number of hits (≤ max_hits), -1 if home can't be opened; *visited (optional) the
 * files looked at */
int lf_search(const char *home, const char *q, LfHit *hits, int max_hits, int max_files, int (*blocked)(const char *real), int *visited);

/* the excerpt of text around the first match at off (len bytes): ≤ LF_EXCERPT_CHARS characters, whole UTF-8 characters,
 * control bytes and line breaks made spaces */
void lf_excerpt(const char *text, size_t len, size_t off, char *out, size_t n);

#endif
