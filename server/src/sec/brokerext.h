/* brokerext.h — Passwords' extension in the browsers, for the isolated Passwords app (BOP_BROWSER_EXT, broker.h). */
#ifndef LORD_BROKEREXT_H
#define LORD_BROKEREXT_H

#include <stdint.h>

void brokerext_handle(int conn, int fd, uint32_t reqid, const char *payload, uint32_t len);
void brokerext_conn_closed(int conn);
int  brokerext_admin_reply(int id, const char *kind, const char *text);      /* 1: it was browser-ext's answer */
void brokerext_tick(void);                                                   /* the helper that never answers */

#endif
