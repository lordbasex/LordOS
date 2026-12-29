/* vault_int.h — what the parts of lord-vault share (vault.c: process, channels and requests;
 * keyring.c: the system keyring and Secret Service). */
#ifndef LORD_VAULT_INT_H
#define LORD_VAULT_INT_H

#include <stddef.h>
#include <stdint.h>
#include "vfile.h"
#include "vmodel.h"
#include "vjson.h"
#include "vwire.h"

enum { V_MAIN = 0, V_LOGIN = 1, V_COUNT };
enum { ROLE_SYSTEM = 1, ROLE_APP = 2 };

/* attachment added and not yet saved (encrypted, in memory) */
typedef struct { uint8_t id[16], nonce[24], mac[16]; uint8_t *cipher; size_t len; } PendAtt;

typedef struct {
    const char *file;          /* name in the vaults folder */
    int unlocked;
    VHeader h;                 /* slots (also when locked, if the file exists) */
    int exists;                /* 0: there is none, and only when the system says so (ENOENT, and no link to nowhere); 1: there is; -1: there is, or may be, and it can't be
                                * read now (damaged, its permissions, too many files). Only 0 may lead to making one or to "no keys" */
    uint8_t *vk;               /* 32 bytes in smem; NULL when locked */
    VModel m;
    int fd;                    /* current file open (source of the attachments) or -1 */
    PendAtt *pend; int npend;
    double last_use;
    int autolock_s;            /* 0 = never (the session keyring) */
    int took;                  /* the last save found another program's version, and that is what is open now: its ways in and its items, with the same key */
    int placed;                /* it is where the person chose, and lord-server keeps it (vkdbx.h) */
    struct Kd *k;              /* it is a .kdbx, and this is what is open (vkdbx.c) */
    unsigned gen;              /* another number each time it opens, closes or becomes another: a slow answer (a touched key)
                                * is for the vault it was asked for, or for none */
} Vault;

/* tag: an app channel's name for lord-server's control channel (attach's "tag", > 0; 0: none): the channel an app-req is for */
/* serial: a number of its own, never used again: what an answer that takes its time remembers it by */
typedef struct { int fd, role; VwRx rx; unsigned tag, serial; } Chan;

extern Vault vaults[V_COUNT];
extern int vault_dirfd;

/* replies */
void reply(Chan *c, uint32_t id, VjB *b);             /* frees b */
void reply_err(Chan *c, uint32_t id, const char *code);
void reply_ok(Chan *c, uint32_t id);
void broadcast_event(const char *json);               /* to all channels */

/* vaults */
int  vault_save(Vault *v);                            /* VF_OK or error */
void vault_lock(Vault *v);
int  vault_unlock_with(Vault *v, int type, const VFactors *f, char *err, size_t errn);
/* never over a vault that is there, whatever was true when it was asked for: nothing can ask for that */
void vault_probe(Vault *v);                    /* looks again: exists, the ways to open */
int  vault_create(Vault *v, int type, const VFactors *f, const VKdf *kdf, const char *label, const char *meta_json, char *recovery_out);

/* keyring (keyring.c) */
/* 1 if it handled the op. own: lord-server's own C code (VW_SREQ on the system channel), the only one that may name a
 * sealed owner (vmodel.h vm_owner_sealed) */
int  keyring_handle(Chan *c, uint32_t id, const char *op, const Vj *j, int own);
void keyring_session_password(const char *pass);      /* on login: open or create login.lvault */
void keyring_start_bus(int busfd);
int  keyring_bus_fd(void);
int  keyring_bus_wants_out(void);
void keyring_bus_dispatch(void);
void keyring_lock_changed(void);
void keyring_prompt_result(unsigned prompt, int ok);

/* Mail's keys (mailkeys.c, docs/MAIL-SIGN-ENCRYPT.md) */
int  mailkeys_handle(Chan *c, uint32_t id, const char *op, const Vj *j, VMsg *m, int own);   /* 1 if it handled op */
void mailkeys_done(const Vj *j, VMsg *m);             /* lord-server's VW_CTL "mailpriv-done" */
int  system_event_fds(const char *json, const int *fds, int nfds);
Chan *vault_chan_by_serial(unsigned serial);
int  vault_room(const Vault *v, uint64_t more);             /* whether an .lvault can take that many bytes of attachments more */
uint8_t *vault_read_fd(int fd, size_t max, size_t *len);   /* a regular file or memfd, into the secrets arena */

#endif
