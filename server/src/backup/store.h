/* store.h — how a new encrypted backup is kept (docs/BACKUP-KEYS.md; docs/BACKUP-JOBS.md 6.4; AGENTS.md J4, J5). engine.c walks the home and restores, as it
 * always did; this is what it writes to and reads from in place of a tree of files. Everything is under the folder of one job on one disk:
 *
 *   keys-<n>.json              the key set (vault/bkset.h). Not read here
 *   encryption.json            {"v":2}
 *   data/<2 hex>/<32 hex>      a piece: age files one after the other. A small file goes with others, up to 64 MB; a large one has pieces of its own, up to
 *                              1 GB each. Its name is random. Once it has its name it never changes
 *   backups/<id>.list          an age file with the list of the backup: its segments, each an age file in a piece too
 *   backups/<id>.use           a head of a dozen lines, signed (what backup it is, of which set and job, the hash of the list and of what follows), and then the
 *                              pieces it uses, by name, size and SHA-256. No names of files. A backup exists when this is there and right
 *
 * A segment is some hundreds of lines, one for each folder, link and file, in the order of the walk ('/' before any other letter):
 *   d MODE TIME PATH      l MODE TIME PATH<tab>TARGET      f MODE TIME SIZE MADE HASH PARTS PATH
 * MODE four octal digits; TIME seconds.nanoseconds; MADE when that content was copied first, in seconds; HASH the SHA-256 of the content, where a hole told in
 * PARTS counts as the text "hole BYTES\n"; PARTS, joined by commas, PIECE:FROM:LENGTH:SHA256 (an age file in that piece) or 0:BYTES (a hole, of 16 MB or
 * more). Both are "-" for an empty file. In PATH and TARGET a control character, a backslash and 0x7f are \ooo. Where a segment ends depends only on the
 * paths, so an hour in which two files changed writes two segments and not the whole list.
 *
 * Making one needs no secret but the signing key: nothing here can open what it wrote. What there was before is known from `index`, kept in the
 * person's home (`state`), with its segments beside it by hash, in clear, as the home itself is.
 *
 * Reading: a .use whose signature isn't of a computer of the set, or that is of another folder, isn't a backup. The list has to be the one it says, each
 * segment the one the list says, and each part of a file the one its line says, by SHA-256, before anything of it is given a name. Whoever has the
 * public key can seal; they can't sign. Nothing is taken that isn't written exactly as it is written here.
 *
 * Deleting: retention and restoring only count what is signed, but a piece is deleted only when no .use there names it, whoever signed it; and none is while
 * one of them can't be read. */
#ifndef LORD_BACKUP_STORE_H
#define LORD_BACKUP_STORE_H

#include "engine.h"

#include <sys/stat.h>

#define BST_SIGNERS 16
#ifndef BST_PACK
#define BST_PACK    (64u << 20)
#endif
#ifndef BST_OWN
#define BST_OWN     (8u << 20)          /* from here on a file has pieces of its own */
#endif
#ifndef BST_PART
#define BST_PART    (1u << 30)
#endif
#define BST_REDO    (256u << 20)        /* the most that one backup copies again only to put pieces together, and twice as much has to be free */

/* What lord-server knows of the key set. seed: only to write; keys: only once it was opened, and they stay where they are (locked memory) */
struct BkSealed {
    const char *state;                  /* this destination's folder in the home: index, segments, what an interrupted run did. NULL: none (only reading) */
    const char *job;                    /* the folder's own name, <host>-<user>~<job>.v2: signed, so that one can't be put in another's place */
    uint8_t set[16]; uint32_t n;
    uint8_t pub[32];                    /* what is sealed is sealed to this. From this computer's own copy of the set, never from the disk */
    const uint8_t *seed;                /* 32 bytes: the signing key */
    const uint8_t (*signers)[32]; int nsigners;     /* the computers of the set. Its own is one of them. From this computer's copy of the set, or from a set that
                                         * was opened: never from the disk as it is */
    const uint8_t (*keys)[32]; int nkeys;           /* the private halves, or none */
};

typedef struct BkStore BkStore;
typedef int (*BstTick)(void *ud, size_t n);         /* != 0 stops */

/* ---- writing ---- */
/* mfd: the folder of the job, locked (bk_lock). rels: its sources, told apart from now on (bst_last_as). NULL: err. *known: 0 when what there was before isn't
 * known (no index, or its backup isn't there): all is copied again */
BkStore *bst_begin(int mfd, const BkSealed *k, const char *id, time_t now, const char *const *rels, int nrels, int *known, char *err, size_t en);
/* All of these in the walk's order. 0, -1 it couldn't read the file, -2 no room, -3 the disk or the memory failed (nothing else can be done), 1 stopped */
int  bst_dir(BkStore *s, const char *rel, const struct stat *st);
int  bst_link(BkStore *s, const char *rel, const struct stat *st, const char *target);
int  bst_same(BkStore *s, const char *rel, const struct stat *st);          /* 1: it is as it was, and what there was is used again. 2: it looks so, but something of it changed
                                                     * since it was looked at (bk_doubt): bst_reads_same */
/* fd: the file. 1: it is as it was, by what was read, and what there was is used again. 0: it isn't, or it can't be told: bst_file */
int  bst_reads_same(BkStore *s, const char *rel, const struct stat *st, int fd, BstTick tick, void *ud);
int  bst_file(BkStore *s, const char *rel, const struct stat *st, int fd, BstTick tick, void *ud);
void bst_undo(BkStore *s);                          /* the last bst_file that answered 0 isn't in it */
/* The last copy of rel (a file) goes on in this one, without comparing it. home: what there is now; if it looks the same and that is in doubt (bk_doubt), the next run reads it.
 * When it was made, or 0: there is none */
time_t bst_keep(BkStore *s, const char *rel, const struct stat *home, uint64_t *size);
/* The same for all that is under the folder rel. want: 0 leaves that one out, and what is in it; of a file, it says what there is at home (zeros: nothing); did: for each one, size -1 for a folder */
int  bst_keep_under(BkStore *s, const char *rel, int (*want)(void *ud, const char *rel, int dir, struct stat *home), void (*did)(void *ud, const char *rel, int64_t size), void *ud);
uint64_t bst_wrote(const BkStore *s);               /* bytes on the destination so far */
/* Room, by deleting the oldest backups (never the newest, never what this one uses). How many went */
int  bst_room(BkStore *s, time_t now, uint64_t need, const char *const *stay, int nstay, const char *keep_id);
/* files, bytes: of the home. 0: it is a backup. It takes s in every case */
int  bst_finish(BkStore *s, uint64_t files, uint64_t bytes, char *err, size_t en);
void bst_stop(BkStore *s);                          /* what was finished is used by the next run */

/* ---- what there is ---- */
typedef struct { char id[BK_ID_LEN]; uint64_t files, bytes, fresh; } BstOne;       /* fresh: bytes written for it */
/* The backups that a computer of the set signed, oldest first; *others: how many .use there are that none did, or that aren't whole. -1: it can't be read */
int  bst_list(int mfd, const BkSealed *k, BstOne *out, int max, int *others);
/* The ones that aren't whole, by their names: how many, at most max. While there is one, bst_thin deletes nothing, because it may use any piece; bst_delete takes it
 * away. A head that is cut is seen here; a damage after it, when bst_thin tried. Two others stop bst_thin the same, and aren't damaged: *newer, how many there are of a version that this
 * LordOS doesn't know, and *unread, how many can't be read now (the disk fails, no permission): nobody knows whose those are.
 * *unsigned_: how many of the three bst_list counts in *others */
int  bst_damaged(int mfd, const BkSealed *k, char (*out)[BK_ID_LEN], int max, int *newer, int *unread, int *unsigned_);
/* What is left of one that isn't whole. NONE only when it is shown that no computer can open it: its head is broken, or its list is. SOME: its head and its list are right, and it was
 * opened with k's keys: what can be read of it can be restored here. ELSEWHERE: the same, for the computer that made it: k doesn't know it, or hasn't the keys it was made with. UNKNOWN: anything else, also
 * one of the set's while k has no keys, and a disk that fails. k: who may have signed it; NULL: not known */
enum { BST_NONE, BST_SOME, BST_ELSEWHERE, BST_UNKNOWN };
int  bst_left(int mfd, const BkSealed *k, const char *id);
int  bst_names(int mfd, char (*ids)[BK_ID_LEN], int max);                   /* the names there are, oldest first, whoever made them: nothing is trusted because of it. -1 */
int  bst_last_id(int mfd, char id[BK_ID_LEN]);      /* the newest name there is, whoever signed it: the next one is after it. 0: none */
/* One that a computer of the set signed and that is whole; and of the others, those of which it was shown what they are (bst_left: NONE, SOME). Any other stays: -1, EPERM. Its pieces go with the next bst_thin */
int  bst_delete(int mfd, const BkSealed *k, const char *id);
int  bst_sweep(int mfd, const BkSealed *k);         /* those pieces, now, and nothing else. 0, -1 as bst_thin */
/* retention as bk_thin, and the pieces nobody uses. How many went; -1: a .use can't be read, and nothing was deleted */
int  bst_thin(int mfd, const BkSealed *k, time_t now, uint64_t need, const char *const *stay, int nstay, const char *keep_id);
/* what the folder takes: every piece, used by one backup or by a hundred, and the lists */
uint64_t bst_used(int mfd);
/* as bk_last_as, of the backups this computer made: from the home, for the list is closed */
int  bst_last_as(const BkSealed *k, const char *rel);
/* Every piece of every backup against its hash, without any key. What is wrong isn't used again: the next backup copies it from the home. between != 0
 * stops. How many are wrong or missing, -1 stopped or it can't be read */
long bst_check(int mfd, const BkSealed *k, int (*between)(void *ud, uint64_t bytes), void *ud, uint64_t *pieces);

/* ---- one of them, open ---- */
typedef struct BkView BkView;
BkView *bst_view(int mfd, const BkSealed *k, const char *id, char *err, size_t en);        /* k and its keys, for as long as the view */
void bst_view_free(BkView *v);
/* rel "" is the top. As lstat: st_mode, st_size (of the file as it was), st_mtim. -1: it isn't there (errno ENOENT), or it can't be read */
int  bst_stat(BkView *v, const char *rel, struct stat *st);
long bst_readlink(BkView *v, const char *rel, char *out, size_t n);
/* what is right under rel, in order; fn != 0 stops. -1: not all could be read */
int  bst_under(BkView *v, const char *rel, int (*fn)(void *ud, const char *name, const struct stat *st), void *ud);
/* The file into out, an empty one; zeros come back as holes. 0, -1 I/O, -2 no room, -3 it isn't what was signed, 1 stopped. Only 0 may be given a name */
int  bst_read(BkView *v, const char *rel, int out, BstTick tick, void *ud);

/* the index of a store whose index was lost, from its newest backup of this computer, or of another of the set when there is none (the keys have to be there). 0 */
int  bst_reindex(int mfd, const BkSealed *k, char *err, size_t en);

#ifdef BST_TEST
extern int (*bst_step)(const char *what);           /* before each thing that changes a disk: the errno it fails with, or 0 */
#endif
#endif
