/* broker_int.h — internals shared by the broker's server-side files (brokersrv.c,
 * brokercam.c and brokerkr.c). Not for the rest of lord-server: use broker.h. */
#ifndef LORD_SEC_BROKER_INT_H
#define LORD_SEC_BROKER_INT_H

#include "broker.h"
#include "perms.h"

/* App id of broker connection `conn` (index), or NULL if it is not in use. */
const char *brokersrv_conn_app(int conn);
/* Event to that app (never blocks). 0 if sent, -1 if the socket is full or gone. */
int  brokersrv_conn_event(int conn, const char *kind, const char *data, size_t len);
/* Reply to request reqid on fd, optionally passing passfd (SCM_RIGHTS). */
int  brokersrv_reply(int fd, uint32_t reqid, int status, const void *data, uint32_t len, int passfd);
/* A live link's end to the companion of connection `conn`, with a line naming it. -1 if it has none running. */
int  brokersrv_conn_has_link(int conn);
int  brokersrv_conn_link(int conn, const char *msg, int passfd);
/* Camera/microphone indicator for the menu bar (only the session's JS draws it). */
void brokersrv_device(const char *app, const char *kind, int on);
/* System save dialog (powerbox) for `app`; the answer comes back as brokersrv_pick_result(reqid). */
void brokersrv_powerbox_save(uint32_t reqid, const char *app, const char *suggest);

/* A system consent prompt (privacy.js draws it; the answer comes back as brokersrv_resolve). */
void brokersrv_prompt_event(const char *json);

/* ---- brokerkr.c: the session keyring of isolated apps (BOP_KEYRING) ---- */
void brokerkr_handle(int conn, int fd, uint32_t reqid, const char *app, char *payload, uint32_t len);
int  brokerkr_resolve(uint32_t prompt, int allow);             /* 1 if it was a keyring prompt */
void brokerkr_conn_closed(int conn);
void brokerkr_tick(void);
int  brokerkr_pollfd(void);                                    /* lord-vault replies waiting, or -1 */

/* A keyring item of Mail's put by lord-server itself (sec/brokersecret.c "mail.auth": the password comes from a secret
 * field): the same kr-set BOP_KEYRING's "set" sends, owner "mail", service "mail:<acct>". answer 1: lord-vault's answer
 * is the reply to reqid (as BOP_KEYRING's); 0: nobody is told. 0 sent (and, with answer, the reply will come) */
int  brokerkr_put(int conn, int fd, uint32_t reqid, const char *acct, const char *user, const char *label, const char *secret, int answer);
/* "mail.reauth": the password kept for Mail's account `acct` read here and given to lord-maild (and, with to, kept for
 * the account `to` too: the provider's other account), never to the app. The reply to reqid: {"ok":true} or a keyring
 * error code. 0 started */
int  brokerkr_reauth(int conn, int fd, uint32_t reqid, const char *acct, const char *user, const char *to, const char *to_user, const char *to_label);
/* lord-maild's "auth" for Mail's account, with a password lord-server holds (never one the app sent). 0 sent */
int  brokermail_auth(int conn, int fd, const char *acct, const char *pass, size_t pass_n);

/* The one paste the person gave `app` (the compositor saw Ctrl+V or Shift+Insert reach its window, or the clipboard
 * panel pasted into it: brokersrv_paste_gesture), used up: 1 once, within its 2 seconds; 0 otherwise */
int  brokersrv_paste_take(const char *app);

/* ---- brokersecret.c: secret fields for the isolated system apps (BOP_SECRET) ---- */
/* fds: received with the request; the handler closes or passes on every one of them. */
void brokersecret_handle(int conn, int fd, uint32_t reqid, const char *app, int pid, unsigned vault_tag, char *payload, uint32_t len, int *fds, int nfds);
void brokersecret_conn_closed(int conn, int pid);

/* Is broker connection `conn` a system package? */
int  brokersrv_conn_system(int conn);
int  brokersrv_conn_pid(int conn);
int  brokersrv_conn_vault(int conn);           /* it has the channel to the principal vault */
/* The prompt of always for a permission that was never answered, for something lord-server itself is doing for that app; its answer is kept as always, and told to fn. -1: too many.
 * If the app goes first, fn isn't called */
int  brokersrv_ask_perm(int conn, Perm p, void (*fn)(int allowed));
/* Hands: an AI agent's input owns the input now (hands_agent_owns_input; the request it set off is refused when it
 * changes a security decision) */
int  brokersrv_hands_owns(void);
/* Event for the session's JS (privacy.js __lordBroker): kind, preformatted JSON (≤ 4 KiB). */
void brokersrv_shell_event(const char *kind, const char *json);

/* ---- brokermail.c: lord-maild for the isolated system Mail, Calendar, Contacts and Reminders ---- */
/* fds: received with the request; the handler closes or keeps every one of them. */
void brokermail_handle(int conn, int fd, uint32_t reqid, const char *app, char *payload, uint32_t len, int *fds, int nfds);
void brokermail_sys_open(int conn, int fd, uint32_t reqid, const char *app, char *payload, uint32_t len);
/* Hands (security scan 0.8.9.6.2, F3): 1 when the accounts file `nw` changes what only the person decides against `old`
 * (NULL or empty: none yet): an account added or removed, its servers, user, address, way in, trusted certificates or
 * any other field than the display ones (name, fullName, signature, color, collapsed, folded, sentSaved), or a
 * top-level key other than notify, mailPaused and davPaused (trustedSenders). Anything unparseable is 1. */
int  brokermail_cfg_guarded(const char *old, size_t ol, const char *nw, size_t nl);
void brokermail_conn_closed(int conn);
void brokermail_tick(void);
int  brokermail_pollfd(void);                                  /* lord-maild replies waiting, or -1 */
int  brokermail_wants_write(int conn);                         /* output queued for that app */

/* ---- brokerspell.c: the spell checker and ✨ AI Writing for the isolated system apps (BOP_SPELL, BOP_WRITING) ---- */
#define BS_SPELL_JOBS 16            /* a connection's spell jobs not taken yet */
#define BS_WRITE_JOBS 4             /* its writing jobs (writebus.h WRITEBUS_JOBS) */
void brokerspell_handle(int conn, int fd, uint32_t reqid, int op, char *payload, uint32_t len);
void brokerspell_conn_closed(int conn);

/* ---- brokersafe.c ---- */
#define BROKERSRV_CONNS 32              /* connections at once (brokersrv.c MAX_APPS) */


/* ---- brokervoice.c: reading aloud and dictation for the isolated system apps (BOP_VOICE) ---- */
void brokervoice_handle(int conn, int fd, uint32_t reqid, char *payload, uint32_t len);
void brokervoice_conn_closed(int conn);

/* ---- brokercam.c: the camera of isolated apps ---- */
void brokercam_handle(int conn, int fd, uint32_t reqid, const char *payload, uint32_t len);
int  brokercam_pick_result(uint32_t reqid, const char *path);   /* 1 if it was a camera save */
void brokercam_conn_closed(int conn);
void brokercam_revoke(const char *app);
void brokercam_revoke_mic(const char *app);                     /* stops recordings that use the microphone */
void brokercam_tick(void);

#endif
