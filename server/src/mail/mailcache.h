/* mailcache.h — the key of Mail's cache at rest (docs/MAIL.md "The cache, encrypted"; approved by the maintainer on
 * 2026-11-30, Mail roadmap stage 7). lord-server keeps one random 256-bit key in the session keyring (lord-vault, sealed
 * owner "mail-cache": no app, no JS request, no listing reaches it) and hands it to lord-maild at start in a sealed memfd. */
#ifndef LORD_MAIL_MAILCACHE_H
#define LORD_MAIL_MAILCACHE_H

#include <stdint.h>

enum { MC_KEY = 0, MC_LOCKED = -2, MC_NOKEYRING = -3, MC_ERROR = -1 };
/* the key (made and stored on first use); MC_KEY with key filled, else why not */
int mail_cache_key(uint8_t key[32]);

#endif
