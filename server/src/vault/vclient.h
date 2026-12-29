/* vclient.h — lord-server side of lord-vault (see vault.c and docs/PASSWORDS.md).
 *
 * lord-server launches the helper once per session (fixed path: <this binary's folder>/lord-vault,
 * no arguments, minimal environment), hands it the vaults folder
 * (~/.local/share/lordos/vault) and the socket already connected to the session D-Bus bus (for
 * Secret Service), and then talks to it over the control channel. A dedicated thread reads the
 * replies and events and leaves them in a queue that JS reads with vc_poll() (lord.vault.poll): the
 * compositor never waits for lord-vault. Decrypted data passing through here (what the UI shows)
 * is wiped from the C buffers as soon as it is delivered. */
#ifndef LORD_VAULT_VCLIENT_H
#define LORD_VAULT_VCLIENT_H

#include <stddef.h>
#include <stdint.h>

int   vc_available(void);                     /* 1 if the binary is present */
int   vc_start(void);                         /* launches it if not running; 0 on success */
/* Request (JSON) with optional fds (it takes ownership of them). Returns the id (> 0) or -1. */
int   vc_request(const char *json, size_t len, int *fds, int nfds);
/* Pending replies and events: [{"id":n,"kind":"rep"|"evt","data":{…}}] (malloc) or NULL. */
/* What is in the queue, one message at a time: how JavaScript gets it (ui/vaultch.h) */
void  vc_poll_each(void (*fn)(uint32_t id, int evt, const char *json, size_t n, void *ctx), void *ctx);
char *vc_poll(void);                            /* all of it as text, for the test programs */
void  vc_poll_free(char *s);                  /* wipes and frees what vc_poll returned */
int   vc_pending(void);                       /* requests without a reply */
/* Control (lord-server only) */
void  vc_lock_all(const char *why);           /* "screen", "switch", "logout", "idle" */
void  vc_lock_vaults(const char *why);        /* the person's vaults alone: Passwords' Lock All */
void  vc_session_password(const char *pass);  /* from lord-sessiond: open the session keyring */
int   vc_fido_attach(char *name, size_t n);   /* opens the first FIDO2 key and hands it to lord-vault */
void  vc_prompt_done(unsigned prompt, int ok);/* result of the Secret Service unlock prompt */
/* Dedicated channel for the sandboxed Passwords app process: returns the fd of the other end. */
/* tag (may be NULL): the channel's name for vc_app_request, > 0 */
int   vc_attach_app(unsigned *tag);
/* A request of the app whose channel is `tag`, put together by lord-server from a secret field (lord-vault's app-req:
 * handled there as that app's own request, answered to the app under `rid`). ctl: the whole control message, built by
 * secret/secuse_app.c (NUL-terminated); the files are taken. 0 sent */
int   vc_app_request(const char *ctl, int *fds, int nfds);

/* ---- several vaults (docs/PASSWORDS-VAULTS.md 10; AGENTS.md "Several vaults", V2) ----
 * The vault number 0 is the principal and its lord-vault is the one of all the rest of this file. Another one's is started when
 * Passwords asks for its channel, and ends when it is locked and Passwords isn't looking at it. */
#define VC_OPEN_MAX 8                         /* lord-vaults at once, the principal's one of them */
#define VC_MANY (-2)
int   vc_attach_app_of(unsigned no, unsigned *tag);      /* the fd of the other end; -1; VC_MANY: all of them are open */
void  vc_app_left(unsigned no, unsigned tag);            /* that channel of vc_attach_app_of is closed */
int   vc_app_request_of(unsigned no, const char *ctl, int *fds, int nfds);
int   vc_fido_attach_of(unsigned no, char *name, size_t n);      /* and the others let go of the key */
void  vc_person(int here);                                      /* 1: the person is at this computer and nobody else is using it. Told to every vault's process when it changes, and to a new one */
int   vc_fido_state_of(unsigned no, char *name, size_t n);       /* how many security keys are plugged in; one: its name, and it is given as above. -1: it can't be used */
/* an item from one open vault to another (vmove.h; AGENTS.md "Several vaults", V4): a pipe, an end for each lord-vault, and nothing of it
 * here. Its number, or -1: one of them isn't open */
int   vc_move_pipe(unsigned from, unsigned to);
unsigned vc_vault_open(unsigned no);                     /* 0 locked; else which opening this is, never the same twice */
char *vc_vaults_json(void);                              /* the list (vplace_list_json), with "open" for the others; malloc */
const char *vc_vault_remove(unsigned no, int versions);  /* out of the list: NULL, or why not */
void  vc_set_vaults_hook(void (*fn)(void));              /* the list, or something in it, changed. From any thread */
/* Private requests from lord-server's own C code (the broker's keyring op for .lpk apps,
 * src/sec/brokerkr.c), on the system channel: the reply never reaches the JS queue (vc_poll).
 * vc_request_private returns the id (> 0) or -1; vc_take_private returns the next reply (malloc'd,
 * NUL-terminated; the caller wipes and frees it) or NULL; vc_private_fd becomes readable when a
 * reply is waiting (for poll). If lord-vault dies, every open private request gets
 * {"error":"crash"}. */
int   vc_request_private(const char *json, size_t len);
/* The same to any vault's process, only while that vault is unlocked: it starts none. Another vault's answer is taken by vc_take_private if
 * it is to this very question, came from that process, is the first one to it and isn't over max bytes ("failed" in its place): a process
 * that has open a file made to do harm may say anything. Once that vault is locked, gone or in another process, "locked" takes its place
 * (save: what is asked is to save, and a "saved" said before that is still true). It never waits for that process to read (32 KiB at most) */
#define VC_ANSWER 262144
int   vc_request_private_of(unsigned no, const char *json, size_t len, size_t max, int save);
void  vc_forget(uint32_t id);                 /* another vault's answer that nobody waits for any more: wiped when it comes */
char *vc_take_private(uint32_t *id, size_t *len);
int   vc_private_fd(void);
int   vc_private_pending(void);               /* private requests without a reply, or replies not taken */
/* A private request from a lord-server thread that may wait (never the main loop): 0 and the reply in *rep
 * (malloc'd; the caller wipes and frees it), -1 not sent, VC_TIMEOUT no reply within timeout_ms: it may still be at it. */
#define VC_TIMEOUT (-2)
int   vc_request_wait(const char *json, size_t len, char **rep, size_t *rlen, int timeout_ms);
/* the same with descriptors (closed after sending): Mail's keys (mail/mailkeys.c, mailkey-put / mailkey-take) */
int   vc_request_wait_fds(const char *json, size_t len, int *fds, int nfds, char **rep, size_t *rlen, int timeout_ms);
/* VW_CTL from lord-server's own C code with descriptors (closed after sending): "mailpriv-done". 0 sent */
int   vc_ctl_fds(const char *json, int *fds, int nfds);
/* fn(event, fds) on lord-vault's reader thread for {"ev":"mailpriv-job"} with descriptors; it returns 1 when it took
 * the event (the descriptors it keeps it sets to -1; the rest are closed); such an event never reaches JS */
void  vc_set_job_hook(int (*fn)(const char *json, size_t len, int *fds, int nfds));
/* fn(event) on lord-vault's reader thread for {"ev":"safe",…} (safe/safe.c); such an event never reaches JS */
void  vc_set_safe_hook(void (*fn)(const char *json, size_t len));
/* fn() first on every vc_lock_all: lord-server wipes secrets it holds itself (Machines' keys, vm/vmkeysrv.c) */
void  vc_set_lock_hook(void (*fn)(void));
/* fn(event JSON) on lord-vault's reader thread for every event ({"ev":"unlocked","v":"login"}…), before JS gets it */
void  vc_set_event_hook(void (*fn)(const char *json, size_t len));

#endif
