/* vplace.h — where the Passwords vault is, and saving it there (docs/PASSWORDS-KDBX.md, sections 6 to 9; AGENTS.md
 * "Passwords on a .kdbx", K1, K2, K3, K6; approved by the maintainer on 2026-12-23).
 *
 * lord-server's side. It keeps the file of each vault of the person's list (docs/PASSWORDS-VAULTS.md; one, usually, and at most
 * 16), where they chose. It never has its key: lord-vault hands over
 * bytes already encrypted in a memory file, and gets the file's bytes as a descriptor. lord-vault never learns to open a
 * folder.
 *
 *   - The place is in ~/.local/share/lordos/vault/place, a small text only lord-server writes. Without it the vault is the
 *     contrasenas.lvault of always, which lord-vault keeps by itself.
 *   - A place comes from the system's own dialog (or the suggested folder), is checked here, and is known to the Passwords
 *     app and to lord-vault by a number, never a path they could make up.
 *   - lord-vault asks over a socket of its own (vplace_serve), answered by a thread: the desktop never waits.
 *   - A save writes a new file beside, syncs it, swaps the two names and looks at what came out: if it isn't the version
 *     last read or written, another program changed it, everything goes back and lord-vault is told to merge.
 *   - The folder is watched. The last versions are kept in ~/.local/share/lordos/vault/kept, the one of now too: a
 *     damaged file or a disk that isn't there leave something to open.
 *
 * Not in an open safe (docs/ENCRYPTED-DISKS.md): vplace_check says why. */
#ifndef LORD_VAULT_VPLACE_H
#define LORD_VAULT_VPLACE_H

#include <stddef.h>
#include <stdint.h>

#define VPLACE_MAX (640u << 20)          /* the largest file handled: .lvault's own limit */
#define VPLACE_KEPT 4                    /* the vault as it is, and the three before */

enum { VPW_REMOVABLE = 1, VPW_FAT = 2 };

/* home: the person's; user: for /media/<user>. notify(json): a control message for lord-vault ("place-changed",
 * "place-state"), called from the watching thread. 0, or -1. */
int  vplace_init(const char *home, const char *user, void (*notify)(const char *json));
void vplace_stop(void);
/* A thread that answers lord-vault on this socket (it owns it). 0 started. */
int  vplace_serve(int sock);
/* One request, answered: what the thread does with each (and the tests, without it). fds: in, the request's; out, the
 * answer's in *outfd (or -1). rep: the answer's JSON. */
void vplace_handle(const char *json, size_t len, char *rep, size_t rcap, int *outfd);


/* ---- several vaults (docs/PASSWORDS-VAULTS.md; AGENTS.md "Several vaults", V1 and V3) ----
 * The principal is number 0 and all of the above is about it. The others are in ~/.local/share/lordos/vault/vaults (vlist.h),
 * which exists only while there is one, and each has its folder, vault/others/<no>. Except vplace_serve_of's thread, all of this
 * is for lord-server's own thread and doesn't wait for a disk. */
#define VPLACE_NONE (~0u)
#define VPLACE_FULL (-2)
int   vplace_count(void);                                    /* vaults in the list: 1, the principal alone */
void  vplace_told(void);                                     /* the person has seen "gone" */
/* {"max":16,"save":no,["gone":the name of one that left the list by itself at the start (vlist_settle), until vplace_told,]"vaults":[{"no","title","color","icon","typed","used","kind","state","disk","removable","file","folder"…}]}
 * (malloc). more: what else goes with each (",\"open\":true") */
char *vplace_list_json(void (*more)(unsigned no, char *out, size_t n));
void  vplace_set_notify(void (*fn)(unsigned no, const char *json));      /* as notify, for another vault's lord-vault */
void  vplace_set_list(void (*fn)(void));                     /* the list, or a vault's place, changed. From any thread */
/* A vault being added: its number, VPLACE_FULL or -1. It has no file until its lord-vault opens one, or makes it ("use"), and only
 * then does it enter the list */
int   vplace_new(const char *name, const char *color, const char *icon);
int   vplace_same(unsigned token);                           /* the vault of the list that has the file just chosen, or -1 */
int   vplace_copy_of(unsigned no);                           /* what "copy" was about: the vault that it turned out to be, or -1 */
int   vplace_known(unsigned no);
int   vplace_is_fresh(unsigned no);
int   vplace_folder(unsigned no);                            /* its folder, open: what its lord-vault gets */
int   vplace_serve_of(unsigned no, int sock);
int   vplace_set(unsigned no, const char *name, const char *color, const char *icon, int typed);
void  vplace_used(unsigned no);
const char *vplace_remove(unsigned no, int versions);        /* NULL, or why not: "main", "waiting", "io", "not-found", "no-file" (its versions, without its file at hand) */

/* Why a place can't be used, as a code for the interface (place.<code> in the catalogs), or NULL when it can. existing:
 * the file must be there (a vault the person has) or must not (a new one). real: the path to use. */
const char *vplace_check(const char *path, int existing, char *real, size_t n, unsigned *warn);
/* Asked for every place (any thread): 1 when this folder, or one it is in, is given to a virtual machine (vm_dir_shared). Set
 * by ui/js_vm.c */
/* says whether a folder is in an open safe (docs/ENCRYPTED-DISKS.md): refused, as K8 isn't approved. From any thread */
void vplace_set_safe(int (*fn)(const char *dir));
void vplace_set_shared(int (*fn)(const char *dir));
/* The place the person just chose, checked: its number (> 0), or 0 with *why. It is good for 15 minutes and one use. */
unsigned vplace_candidate(const char *path, int existing, const char **why, char *json, size_t jn);
/* A file opened from outside Passwords (double click, xdg-open; V7 of docs/PASSWORDS-VAULTS.md 11): what it is, for a question that only
 * the person answers. One of: {"listed":n}; {"token":…,"name":…,"folder":…,…} as vplace_candidate, for a file that begins as a .kdbx in
 * a place one can be; or {"why":code,"name":…}. No more than its first 12 bytes are read, nothing is written and nothing is logged. */
void vplace_offer(const char *path, char *json, size_t jn);
/* the main loop says each time around whether the person is the one at this computer (no viewer, no screen share, no agent acting): only then is
 * anything done with a file offered. Read by each vault's thread */
int  vplace_here(void);                                     /* what vplace_set_alone last said */
void vplace_set_alone(int yes);
/* <home>/<folder>/<name>: the suggested place. Both are plain names; the folder is made when it is used. */
unsigned vplace_bring(const char *folder, const char **why, char *json, size_t jn);    /* the last file refused for being loose in the home, moved to that folder of it */
unsigned vplace_suggested(const char *folder, const char *name, const char **why, char *json, size_t jn);

/* ---- a vault in step with an account (vcloud.c; docs/PASSWORDS-VAULTS.md 8) ----
 * By its identity, which is inside its file: the number may change. What lord-vault says of it is about that vault only. */
enum { VPC_OPENED, VPC_SAVED, VPC_CLOSED, VPC_GONE };      /* gone: that lord-vault ended, and another one of the same vault is there already */
typedef struct {
    int  (*open)(const char *vault);                      /* what came from the account, to read (lord-vault's {"op":"read","cloud":true}); -1 */
    void (*done)(const char *vault, const char *result, const uint8_t sum[32], int choose);     /* and what it did with the file that has that sum ("cloud-done").
                                                            * choose: 1 the password of there is the later one, 0 ours is */
    void (*event)(const char *vault, int what);
    void (*json)(const char *vault, char *out, size_t n);     /* ,"cloud":{…} for the list, or "" */
} VPlaceCloud;
void vplace_set_cloud(const VPlaceCloud *h);
/* whose it is: 0. "lvault", "unsaved" (its file doesn't say who it is yet: the next save writes it), "none" */
const char *vplace_identity(unsigned no, char id[33]);
unsigned vplace_with(const char *id);                     /* its number in the list; VPLACE_NONE */
/* its file, to read, and its sum. ours: lord-vault opened or wrote that version. -1: it isn't there, or its disk */
int  vplace_file(const char *id, uint8_t sha[32], int *ours);
int  vplace_tell(const char *id, const char *json);       /* to its lord-vault: 0; -1 it has none */
/* a file that came from an account, as if it had been chosen in the dialog: put in that folder with that name, never over another. As vplace_candidate */
unsigned vplace_came(int fd, const char *folder, const char *name, const char **why, char *json, size_t jn);

#ifdef VPLACE_TEST
extern void (*vplace_step)(const char *where);          /* called between every two things that touch the disk */
extern const char *vplace_test_fs;                      /* the file system name to believe */
extern int vplace_test_noswap;                          /* as a file system that can't swap two names */
void vplace_test_again(void);
void vplace_test_as(unsigned no);                       /* whose vplace_handle is, in this thread */
#endif

#endif
