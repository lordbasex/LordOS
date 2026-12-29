/* vkdbx.h — lord-vault's side of a vault kept where the person chose (docs/PASSWORDS-KDBX.md; AGENTS.md "Passwords on a
 * .kdbx"): opening, saving, merging and converting, and the ways to open of kways.h.
 *
 * lord-vault opens no folder but its own: the file's bytes come from lord-server as a descriptor, and go to it, already
 * encrypted, in a memory file (vplace.h), over a socket only the two of them have. In our own folder each vault has one of its
 * own, v-<id>, with a copy of its wrapped keys ("ways"), its changes that couldn't be saved yet, encrypted with its own key
 * ("pending….kdbx"), and its last versions ("kept", lord-server's). Mail's private keys never go in the .kdbx: they are in
 * "mail-<id>.lvault" (K7 wasn't approved). */
#ifndef LORD_VAULT_VKDBX_H
#define LORD_VAULT_VKDBX_H

#include "vault_int.h"
#include "kdbxw.h"

extern int vault_no_place;                                 /* lord-server said that every vault is in the folder. Without that, no socket is "not known", never "none" */
extern int vault_place_fd;                                 /* the socket, or -1 */

/* the place, asked for now: NULL when the vault is the .lvault of always, in our own folder */
const char *vp_where(void);
/* 1: this lord-vault is of another vault than the principal (docs/PASSWORDS-VAULTS.md 10; AGENTS.md "Several vaults", V2): one .kdbx
 * and nothing else. No .lvault of its own, no session keyring, bus, safes nor Mail's keys, and its folder is its own */
extern int vault_other;
extern int vp_unknown;                                     /* the last vp_where got no answer it could trust: NULL isn't "none" */
int  vp_kdbx(const Vault *v);                              /* it is open, and is a .kdbx */

/* What the next create / unlock / slot-add is for, said beforehand by an ordinary request ("prepare"): those requests carry
 * a password, are built by lord-server from a secret field, and take no more members (secret/secuse_app.c). */
enum { VA_NONE = 0, VA_CREATE, VA_CONVERT, VA_OPEN, VA_COPY, VA_BACK, VA_CHANGE, VA_REKEY, VA_PROVE };
int  va_armed(void);
int  kd_for_both(const Vault *v);                          /* 1: it needs a password and a key, or a change of that is prepared */
void kd_forget(Vault *v);                                  /* what was proved, and a change that was prepared: not any more */
int  va_named(const char *label);                           /* 1: a key that goes in with the change that is prepared has that name */
int  va_both(void);                                         /* 1: a change after which it needs the password and a key */
unsigned va_gen(void);                                     /* it changes with everything prepared or given up */
/* the ways that a change leaves out, as this request says ("out": their ids); each request of a change says them again. va_out: 1, this one is; 2, it is the one
 * being taken off. A key that is left out is never the one that confirms, nor asked for its PIN or a touch */
const char *va_outs(const Vault *v, const Vj *j);           /* why not, or NULL: an id that isn't one of its ways any more is refused, never passed over */
int  va_out(const uint8_t id[8]);
uint32_t kd_new_ways(const Vault *v);                       /* the slots that don't show who is there before a change: added in this session. One bit each, as kd_stays */
uint32_t kd_stays(Vault *v);                                /* the slots that go on opening it after a change without being touched, one bit each */
void va_tick(void);                                        /* one prepared a long time ago is forgotten */
void va_disarm(void);

/* The vault's bytes: *fd open to read, and which kind it is. err: the place's state when it can't be had. */
int  vp_source(Vault *v, int *fd, int *kdbx, char *err, size_t errn);
int  vp_peek(void);                                        /* the vault's file as it is now, only to look: its descriptor or -1 */
void kd_probe(Vault *v);                                   /* locked: what is there and the ways to open it, without the key */
void kd_anyway(const char *mark);              /* the next unlock: the person was told that the file asks for less than this computer knows ("asks-less"), and wants it open: that file, by the mark
                                                * the status gave with it (lessMark), and no other. "": nobody said so. Only to look at (op ways-mine) */
int  vp_swapped(void);                         /* a file of another kind is where the vault was: never opened as it */
/* A file that KeePassXC, KeePassium or KeePassDX protect with a password and a YubiKey in challenge-response mode (docs/PASSWORDS-COMPAT.md 3). Nothing in it says so. When
 * what was typed doesn't open it, kd_ask says whether a key is to be asked, and what: vault.c keeps the factors, asks the key in its thread (otpkey.h), and does the same
 * unlock again with what it answered (VFactors.fit). It is said once for each unlock that ended in "bad-key".
 *   It is asked for a file that is known here to need it, or that has never been opened here and has no block of keys of ours. Of any other, a wrong password is a wrong password at
 * once: no key is looked for; but for one that another program changed since, when what was typed does open our last copy of it. */
typedef struct {
    int known;                                             /* it is known to need it: with no key, that is what is missing */
    int slot, only;                                        /* the slot that answered the last time, or 0; only: the other one isn't asked */
    uint8_t challenge[32];
    int v3, same;                                          /* same: it is the key of the vault that is open that is looked for (VA_PROVE), and comp is that */
    uint8_t comp[32];
    uint8_t *head; size_t nhead;                           /* the file's header and its code (4.x), or all of it (3.1) */
} KdAsk;
typedef struct KdFit { uint8_t challenge[32], comp[32], tk[32], mix[32]; int v3, slot, blank; } KdFit;      /* blank: with an empty password, that isn't none */
int  kd_ask(KdAsk *a);                                     /* 1: it is, and *a is the caller's (kd_ask_free); it isn't said again */
void kd_ask_free(KdAsk *a);
/* the key's answer with what was typed: 0, and it is the file's key (out). It only looks at the header's code: nothing that is inside. In vault.c's thread */
int  kd_ask_fits(const KdAsk *a, int type, const VFactors *f, const uint8_t answer[20], int slot, KdFit *out);
int  kd_ask_both(Vault *v);                                /* 1: "a password and a key" was chosen for a file with no such way of ours: it is this kind that is meant (kd_ask) */
int  kd_ways_old(Vault *v);                                /* 1: locked, and the keys of ours it has are of the salt before: another program saved it, and they don't open it */
int  kd_unlock(Vault *v, int fd, int type, const VFactors *f, char *err, size_t errn);
void kd_lock(Vault *v);
int  kd_save(Vault *v);
int  vp_lvault_save(Vault *v, const uint8_t *plain, size_t plen, const VAttOut *outs, int no);   /* an .lvault the person moved */
int  vp_opened(Vault *v, char *err, size_t errn);          /* an .lvault opened with VA_OPEN: it is the vault now */
int  kd_att_add(Vault *v, VEntry *e, VAtt *a, const uint8_t *data, size_t len);
const uint8_t *kd_att(Vault *v, const VAtt *a, size_t *len);
/* one item to another vault (vmove.c) */
const KdbxDoc *kd_doc(const Vault *v);
int  kd_fixed(const Vault *v);                             /* it can only be read */
int  kd_waits(const Vault *v);                             /* what it has can't go to its file now */
void kd_id(const Vault *v, char id[33]);
int  kd_in_place(Vault *v);                                /* 1: the file, read from the disk, is what is here */
int  kd_bring(Vault *v, const KdbxDoc *from, const uint8_t (*id)[16], const uint8_t (*as)[16], int n);     /* kmap_bring, and the items read again; not saved yet. -1: nothing changed */
void kd_unbring(Vault *v, const uint8_t (*as)[16], int n);
int  kd_export(Vault *v, int fd);                          /* a copy of the .kdbx, with the same key */

/* requests; each answers */
int  kd_handle(Chan *c, uint32_t id, const char *op, const Vj *j, Vault *v);      /* 1 if it was one of its own */
void kd_create(Chan *c, uint32_t id, Vault *v, int type, const VFactors *f, const char *label, const VSlot *fido);
void kd_slot(Chan *c, uint32_t id, Vault *v, const char *op, int type, const VFactors *f, const char *old, const char *label, const VSlot *fido, const char *slot_id);
void kd_not_first(void);                                   /* another lord-vault ran in this session: the keys it saw added aren't known */
int  kd_room(const Vault *v);                              /* 1: there is a place for one more key (kd_for_both) */
int  kd_proved(Vault *v);                                  /* the person showed a moment ago who they are ("prove") */
/* a way to keep, proved: of today's vault, for the new one (VA_CONVERT), or through a change of keys (VA_CHANGE) */
void kd_gather(Chan *c, uint32_t id, Vault *v, int type, const VFactors *f);
void kd_gather_new(Chan *c, uint32_t id, Vault *v, const VFactors *f, const char *label, const VSlot *fido);      /* a key just made, for a vault that is to need both (va_both) */
void kd_tick(Vault *v);                                    /* what was kept of a proof goes when the proof does */
/* unlock while it is open: another vault, another program's password, or going back to the one before. 1: answered */
int  kd_unlock_armed(Chan *c, uint32_t id, Vault *v, int type, const VFactors *f);
void vp_good(Vault *v);                                    /* an .lvault in a place of the person's, opened: whose it is */
void kd_place_event(const char *op, const char *state);    /* "place-changed", "place-state" */
void kd_status(VjB *b, Vault *v);                          /* members of the status, in the vault's object */

/* vault.c's */
void vault_wrong(Chan *c, uint32_t id, Vault *v, int type, const VFactors *f, const char *err);      /* it answers with err; or, for a "bad-key" that may be a YubiKey that is missing, later (kd_ask) */
void vault_event(const char *ev, int v);
uint8_t *vault_att_plain(Vault *v, const VAtt *a, size_t *len);
int  vault_load_lvault(Vault *v, int fd, int type, const VFactors *f, char *err, size_t errn);
void vault_release(Vault *v);                              /* everything the open vault holds, with no event */
void vault_hear_system(void);           /* what lord-server has sent and hasn't been read yet, now. It may lock the vault */
int  vault_att_add(Vault *v, VEntry *e, const char *name, const char *mime, const uint8_t *data, size_t len);
int  vault_write_all(int fd, const void *p, size_t n);
const char *vault_slot_type(int t);
int  vault_hex(const char *s, uint8_t *out, size_t n);

#endif
