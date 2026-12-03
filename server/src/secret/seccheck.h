/* seccheck.h — what a form may ask about a secret field's text without reading it (docs/TEXT-INPUT-SECRET.md "Checks"):
 * the rules JavaScript ran on the string as it was typed, run here on the field's buffer instead. Each answers a closed
 * word or a number, never text, and consumes nothing: the field stays as it is (secfield_check). A closed table: a new
 * rule is a change to AGENTS.md's "Secret fields". Pure (tests/secuse_test.c). */
#ifndef LORD_SECRET_SECCHECK_H
#define LORD_SECRET_SECCHECK_H

#include <stddef.h>

typedef int (*SecCheck)(const char *text, size_t bytes);
/* the rule of that name, or NULL: not one of the table's */
SecCheck seccheck_rule(const char *name);
/* "hex64": is it 64 hex digits, spaces and dashes aside (a machine's recovery key as typed or pasted; what
 * vmkey_enter accepts and apps/machines/storagemodel.js normalizeRecoveryKey said)? 1 yes, 0 no */
int seccheck_hex64(const char *text, size_t bytes);

#endif
