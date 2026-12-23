/* brokersafe.h — safes for the isolated Passwords app (BOP_SAFE, broker.h; docs/ENCRYPTED-DISKS.md 4.4): it lists them and asks
 * the desktop for a sheet. No password, no recovery key, no security key and no file goes through it. */
#ifndef LORD_SEC_BROKERSAFE_H
#define LORD_SEC_BROKERSAFE_H

#include <stddef.h>
#include <stdint.h>

#define BROKERSAFE_ROWS_MAX 65536

void brokersafe_handle(int conn, int fd, uint32_t reqid, const char *payload, uint32_t len);
int  brokersafe_publish(const char *json, size_t n);         /* the desktop's list (js_safe.c); 0, -1 not a list or too long */
void brokersafe_init(void (*ask)(const char *kind, const char *path));
void brokersafe_tick(void);                                  /* hands on what was asked, outside the app's own request */

#endif
