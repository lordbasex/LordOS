/* keydir.h — the person's imported public keys in lord-maild's "keys" folder (mailsigd.c key_import, key_list): which
 * files are keys and how many there are. Pure over a folder's fd (tests/mail_test.c test_keydir). */
#pragma once

#define MAIL_KEYS_MAX 200               /* imported public keys: OpenPGP (.asc) and S/MIME certificates (.pem) together */
enum { MAIL_KEY_PGP = 1, MAIL_KEY_SMIME = 2 };

/* "<16 chars>.asc" → MAIL_KEY_PGP, "<16 chars>.pem" → MAIL_KEY_SMIME, anything else (a ".name", NULL) → 0 */
int mail_key_file(const char *name);
/* the key files in that folder (dfd stays open and usable), -1 if it can't be read */
int mail_keys_count(int dfd);
/* 1 when one more key can't be kept: the limit is reached, or the folder can't be read (fail closed) */
int mail_keys_full(int dfd);
