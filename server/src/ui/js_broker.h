/* js_broker.h — lado app del broker (ver appclient.c, sec/broker.h). Provee el objeto `lord` del
 * proceso de la app: las primitivas de dibujo (locales) más fs/clipboard/perms, que van por el
 * broker a lord-server, que verifica los permisos. */
#ifndef LORD_JS_BROKER_H
#define LORD_JS_BROKER_H

#include "quickjs.h"

int  js_broker_fd(void);              /* fd del broker para poll; -1 si no hay */
void js_broker_poll(void);            /* mensajes del servidor sin pedir (indicadores, tema) */
int  js_broker_pending(void);         /* events queued during an RPC, not dispatched yet */
int  js_broker_companion_fd(void);       /* the socket to the companion, or -1 */
void js_broker_companion_read(void);     /* it has something: → __lordBrokerEvent("companion", data) */
void js_broker_set_pkgdir(const char *dir, int system);   /* before the sandbox; system: assets/sysapps */
int  js_broker_code_refused(void);    /* the system app's app.js was refused (verified code) */
int  js_broker_wants_network(void);   /* la app declaró `network` y lo tiene permitido */
void js_broker_register(JSContext *c, JSValue lord, const char *app_id);
/* lord.appWindows: the app's own windows (app/appclient.c, docs/PRIVACY.md) */
void app_windows_register(JSContext *c, JSValue lord);

/* RPCs over the broker for the app-side modules (js_brokercam.c). rpc_fd returns the passed fd
 * (or -1) and copies the reply text to info; js_broker_send does not wait for a reply. */
#include <stddef.h>
#include <stdint.h>
int  js_broker_rpc(int op, const void *payload, uint32_t len, int *status, char **out, uint32_t *outlen);
int  js_broker_rpc_fd(int op, const void *payload, uint32_t len, char *info, size_t n);
int  js_broker_send(int op, const void *payload, uint32_t len);
/* Hands: the sync number the session asked for ("hands-sync"), 0 none; taken once */
uint32_t js_broker_hands_sync_take(void);
/* Hands: the session's question about this app's own tree ("hands-ask"), 0 none; its JSON into out */
size_t js_broker_hands_ask_take(char *out, size_t n);
/* the same RPC passing fds (SCM_RIGHTS, at most 16) with the request: files for lord-maild */
int  js_broker_rpc_fds(int op, const void *payload, uint32_t len, const int *fds, int nfds, int *status, char **out, uint32_t *outlen);
/* lord.mail of the isolated system Mail, Calendar, Contacts and Reminders (js_brokermail.c) */
void js_brokermail_register(JSContext *c, JSValue lord, const char *app_id);
void js_brokermail_chunk(const char *data, size_t len);
/* lord.spell and lord.writing of an isolated system app (js_brokerspell.c; nothing for a third-party one) */
void js_brokerspell_register(JSContext *c, JSValue lord, int system);
void js_brokervoice_register(JSContext *c, JSValue lord, int system);
/* lord.media of an isolated app: the camera (js_brokercam.c) */
void js_brokercam_register(JSContext *c, JSValue lord);
void js_brokercam_event(const char *data, size_t len);

/* Passwords (app mode): ask lord-server to hand the FIDO2 key to lord-vault (see js_broker.c). */
int js_broker_vault_fido(unsigned vault, char *name, size_t n, char *err, size_t en);
int js_broker_vault_fido_state(unsigned vault, char **json, char *err, size_t en);     /* {"keys":…}, to free; or -1 and err */
/* Where the vault goes (BOP_VAULT_PLACE): 0 and the answer's JSON (malloc'd) in *out; 1 the person cancelled; -1 and why in err */
int js_broker_vault_place(const char *kind, const char *a, const char *b, char **out, char *err, size_t en);

#endif
