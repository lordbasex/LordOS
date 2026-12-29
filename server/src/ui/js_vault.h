/* js_vault.h — lord.vault: Contraseñas y el llavero por el ayudante lord-vault (ver js_vault.c). */
#ifndef LORD_JS_VAULT_H
#define LORD_JS_VAULT_H

#include "quickjs.h"
#include <stddef.h>

void js_vault_register(JSContext *c, JSValue lord);
void js_vault_set_alone(int (*fn)(void));             /* main.c: no remote viewer and no share through the API (lord.vault.offer) */

/* App process (lord-server --app): lord.vault on the app's own channel to lord-vault (LORD_VAULT_FD). */
void js_vault_register_app(JSContext *c, JSValue lord);
void js_vault_came(const char *json, size_t n);          /* "vault-came" */
void js_vault_list(const char *json, size_t n);          /* the broker's event "vaults" */
void js_vault_key(void);                                 /* and "vault-key" */

#endif
