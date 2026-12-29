/* vaultch.h — Passwords' channels to its vaults' lord-vaults, and what comes from them as JavaScript has it (js_vault.c;
 * docs/PASSWORDS-VAULTS.md 10). A lord-vault may have open a file made to do harm, so what one of them says is only about its own vault:
 * each message is read by itself, and the vault's number is put here, from the channel it came by. */
#ifndef LORD_UI_VAULTCH_H
#define LORD_UI_VAULTCH_H

#include "../vault/vclient.h"
#include "quickjs.h"

int  vaultch_add(unsigned no, int fd);       /* 0: it has the descriptor; -1: that vault has one already, or there is no room */
int  vaultch_fd(unsigned no);                /* -1: none */
void vaultch_close(unsigned no);
int  vaultch_free(void);                     /* is there room for one more, the first one's place left out? */
void vaultch_each(void (*fn)(int fd));
/* { id, kind, vault, data } at the end of list. data: the message, when it is exactly one JSON object; if not, { error: "bad-reply" }.
 * kind: "evt", "rep", or "vaults" and "key", which only lord-server says */
void vaultch_msg(JSContext *c, JSValueConst list, uint32_t id, const char *kind, unsigned no, const char *json, size_t n);
/* What has arrived by all of them, in a list; JS_NULL when there is nothing. replies: how many were answers */
JSValue vaultch_poll(JSContext *c, int *replies);

#endif
