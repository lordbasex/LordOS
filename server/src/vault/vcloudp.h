/* vcloudp.h — a vault in step with one object of an account: what is kept of it and what comes next (docs/PASSWORDS-VAULTS.md 8). Touches no
 * file, socket or clock: vcloud.c does, with this. tests/vcloud_test.c */
#ifndef LORD_VAULT_VCLOUDP_H
#define LORD_VAULT_VCLOUDP_H

#include "../cloud/cloud_object.h"

#include <stddef.h>
#include <stdint.h>

#define VC_OBJECT 1025
#define VC_TEXT 4096

/* What waits for the person. Each is about what is there now: when that changes it is looked at again */
#define VC_NEEDS "gone", "other", "older", "damaged", "key", "format", "again", "big"

typedef struct {
    char account[16], object[VC_OBJECT];
    int have_there; uint8_t there[32]; CoStat at;         /* the bytes that are known to be in the account, sent or read, and what it says of them */
    int have_brought; uint8_t brought[32]; CoStat brought_at;      /* in.kdbx: something else that came, and isn't joined yet */
    int have_sending; uint8_t sending[32];                /* it was being sent: until it is seen there, what is there may be a piece of it */
    char need[12];
    int again;                                            /* the last one had nothing new and was weaker than ours, which went over it: once, not for ever */
    long long checked;                                    /* when both were last known to be the same */
} VcRec;

typedef struct {
    int have;                                             /* the file here can be read */
    uint8_t sha[32];
    int ours;                                             /* lord-vault opened it or wrote it. Another one may be anybody's: it isn't sent before that */
    int doubt;                                            /* where the account gives no hash, two saves in one second with one size look the same: what is there
                                                           * is read although it looks as before. Set when the vault is opened and when the person asks */
} VcHere;

/* What comes next, with what the account says now (s->there is 0 or 1). r may lose what is out of date */
enum { VC_REST, VC_BRING, VC_JOIN, VC_SEND, VC_OPEN, VC_AWAY, VC_NEED };
int  vc_next(VcRec *r, const VcHere *h, const CoStat *s, int open);
/* in.kdbx came, with that sum, and the account said s of it. 1: it is news, and is kept as "brought"; 0: it is what was known to be there, or what is here */
int  vc_came(VcRec *r, const VcHere *h, const CoStat *s, const uint8_t sha[32]);
void vc_sent(VcRec *r, const CoStat *s, const uint8_t sha[32]);
/* what lord-vault did with in.kdbx: "joined" (here is what both had), "weaker" (it had nothing new, and it is easier to guess or of an
 * older format than ours, which stays as it is made and goes over it), or a need. 0; -1: no such answer */
int  vc_done(VcRec *r, const char *result);
/* the person's: "send" (the one here, over what is there now), "again" (the same as send, for one that is gone). 0; -1 it isn't a thing to do now */
int  vc_force(VcRec *r, const char *what, const CoStat *s);

int  vc_parse(VcRec *r, const char *text, size_t n);      /* 0; -1: it isn't one, and nothing is taken from it */
int  vc_text(const VcRec *r, char *out, size_t cap);      /* its length, or -1 */
/* seconds until it is looked at again: after n failures in a row, or 0 for none */
int  vc_wait(int fails, int open);

#endif
