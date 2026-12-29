/* brokervaults.h — the person's vaults for the isolated Passwords app (BOP_VAULTS, broker.h; docs/PASSWORDS-VAULTS.md 3 and 10;
 * AGENTS.md "Several vaults"). See brokervaults.c. */
#ifndef LORD_SEC_BROKERVAULTS_H
#define LORD_SEC_BROKERVAULTS_H

#include <stdint.h>

void brokervaults_handle(int conn, int fd, uint32_t reqid, const char *payload, uint32_t len);
/* 1 and the name of the channel that connection has to another vault (vc_attach_app_of), or 0: it has none, whatever it says */
int  brokervaults_has(int conn, unsigned no, unsigned *tag);
void brokervaults_conn_closed(int conn);
void brokervaults_links(void);          /* the browsers linked changed (webpw/webpw.c): Passwords is told */
void brokervaults_tick(void);           /* the list changed: Passwords is told */

#endif
