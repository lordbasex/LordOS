/* secvault.h — a password read from, or written to, lord-vault by lord-server itself, so that it never passes through
 * JavaScript (docs/TEXT-INPUT-SECRET.md "From Passwords into a field", "The saved one"). Each request is one sdk/
 * vault.js sent before (kr-get, kr-set, reveal, save), with the same rights a request of the desktop's had: the
 * keyring owners are a closed list here (the desktop's own apps'), never a sealed one.
 * A read waits for lord-vault's answer (a moment; SECVAULT_MS at most) and hands the text to `use` once; every copy
 * made on the way is wiped. */
#ifndef LORD_SECRET_SECVAULT_H
#define LORD_SECRET_SECVAULT_H

#include <stddef.h>

#define SECVAULT_MS 1500
/* LOCKED: the keyring is closed (the system prompt can open it); NOKEYRING: this session has none yet */
enum { SECVAULT_OK = 0, SECVAULT_FAILED = -1, SECVAULT_LOCKED = -2, SECVAULT_NONE = -3, SECVAULT_BAD = -4, SECVAULT_NOKEYRING = -5 };
typedef void (*SecVaultUse)(const char *text, size_t bytes, void *ctx);

/* may the desktop's code keep or read a keyring item of that owner here? ("settings", "files", "databases", "player",
 * "mail": the owners sdk/ uses; never "cloud", "machines" or a sealed owner, which have their own C) */
int secvault_owner_ok(const char *owner);
/* the keyring item's secret → use. SECVAULT_OK, or why not (locked, no such item, not an owner of the list…) */
int secvault_keyring(const char *owner, const char *service, const char *account, SecVaultUse use, void *ctx);
/* The same read WITHOUT waiting: for what is not the person's click (lord-maild asking at login, a camera's widget
 * starting with the session), when lord-vault may be busy deriving a key and lord-server must not stand still for it.
 * The answer comes later, from the main loop (secvault_reply): done(result, text, bytes, ctx) once, with the text only
 * when result is SECVAULT_OK (then wiped). 0 asked, -1 not asked (done is not called). At most SECVAULT_ASYNC at once. */
#define SECVAULT_ASYNC 8
typedef void (*SecVaultDone)(int result, const char *text, size_t bytes, void *ctx);
int secvault_keyring_async(const char *owner, const char *service, const char *account, SecVaultDone done, void *ctx);
/* a private answer of lord-vault's (sec/brokerkr.c brokerkr_tick passes on what is not its own): 1 if it was one of
 * these. The answer is the caller's to wipe and free. */
int secvault_reply(unsigned id, const char *rep, size_t len);
/* a Passwords entry's password → use */
int secvault_entry(const char *entry, SecVaultUse use, void *ctx);
/* kept in the keyring (kr-set); nobody is told the answer. 0 sent */
int secvault_keyring_set(const char *owner, const char *service, const char *account, const char *label, const char *text, size_t bytes);
/* a login saved to Passwords (secuse_entry_save): 0 saved, or SECVAULT_* */
int secvault_entry_save(const char *entry, size_t entry_n, const char *text, size_t bytes);

#endif
