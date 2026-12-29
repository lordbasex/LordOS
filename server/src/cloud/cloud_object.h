/* cloud_object.h — one object of one account, looked at, brought and sent as a whole through rclone's private service
 * (docs/CLOUD.md 11, docs/PASSWORDS-VAULTS.md 8). Never through the mount, so nothing of it is in the mount's cache or its queue, and what
 * was read or sent is known. For what keeps a file of LordOS in step with an account (vault/vcloud.c) or sends one there; not for JS.
 *
 * Every call blocks until the account answers: from a thread of its own, never the main loop's. Nothing here logs the object's name. */
#ifndef LORD_CLOUD_OBJECT_H
#define LORD_CLOUD_OBJECT_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    int there;              /* 1 it is; 0 it isn't, and its folder was listed; -1 the account didn't say */
    long long size;
    char when[40];          /* as the provider gives it, only to compare */
    char hash[200];         /* its hashes, "name=hex;…", "" when the provider has none. Only to compare too */
} CoStat;

/* what stops an account from being asked: "" nothing, "off", "signin", "locked", "network", "error", "removed" */
void  co_account(const char *id, char why[16]);
/* the accounts, for choosing one: [{"id","name","kind","provider","address","why"}]. No token, no folder and no path */
char *co_accounts_json(void);
/* the account `name` (its folder in ~/Cloud) → its id. 0, or -1 */
int   co_id_of(const char *name, char id[16]);

/* 0, or -1 with why: "network", "signin", "full", "gone" (bring: it isn't there), "big" (more than max bytes), "error", or co_account's */
int   co_look(const char *id, const char *rel, CoStat *s, char why[16]);
int   co_same(const CoStat *a, const CoStat *b);          /* 1 nothing the provider says of it is different, and it says enough to know */
/* The only place here that rclone reads or writes for that: a folder of lord-server's own for each vault (0700), where no lord-vault, app or isolated
 * program can write, so that no name in it can be made to be another file between looking at it and rclone opening it. It is said by who keeps
 * the vaults, never by a caller; no other local path can be asked for. Only the vault's encrypted file is ever in it, while it goes or comes */
enum { CO_OUT, CO_IN, CO_BACK };                          /* out.kdbx: what goes; in.kdbx: what came; back.kdbx: what was sent, read again */
void  co_set_folder(int (*fn)(const char *vault, char *out, size_t n));      /* 0 and its absolute path, made if it wasn't there */
int   co_put(const char *vault, int from, long long max, uint8_t sha[32]);   /* from's bytes to out.kdbx, and their sum: a regular file with one name */
int   co_open(const char *vault, int which, long long max, uint8_t sha[32]); /* one of the three to read, at its start, and its sum; -1 */
void  co_drop(const char *vault, int which);              /* which < 0: all */
/* that object into the vault's folder: whole, or not at all */
int   co_bring(const char *id, const char *rel, const char *vault, int which, long long max, char why[16]);
/* the vault's out.kdbx there, in the place of what is there. Known to have arrived only when it is looked at again */
int   co_send(const char *id, const char *vault, const char *rel, char why[16]);
int   co_rel_ok(const char *rel);                       /* a path below an account that can be asked for */
/* the names of the files of that one folder ("" the top), each given to one(); no other is looked into. 0, or -1 */
int   co_names(const char *id, const char *folder, void (*one)(void *u, const char *name), void *u, char why[16]);
/* rclone's words for a failure → one of the above. (Pure; tests/vcloud_test.c) */
const char *co_why(const char *msg);

#endif
