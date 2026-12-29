/* otpdev.h — which hidraw node is the keyboard interface of a YubiKey with the OTP application (docs/PASSWORDS-COMPAT.md 3; AGENTS.md "Passwords: the challenge of a
 * security key, KeePassXC's mode"). lord-server looks in sysfs whether there is one before asking for anything; lord-sessiond, as root, opens it and looks again at what it
 * opened. Nothing is sent to the key here. */
#ifndef LORD_VAULT_OTPDEV_H
#define LORD_VAULT_OTPDEV_H

#include <stddef.h>
#include <stdint.h>

int otpdev_id(unsigned vid, unsigned pid);              /* 1: of the closed list */
/* 1: a keyboard with no report numbers, that has one feature report of 8 bytes: that interface, and not the key's FIDO or another's */
int otpdev_desc(const uint8_t *d, size_t n);
int otpdev_find(char name[16], int from);               /* "hidrawN" with N >= from, from sysfs: N, or -1. It is only a candidate */
int otpdev_open(const char *name);                      /* only to write (what is typed can't be read through it), and looked at again once it is open; -1 */
void otpdev_roots(const char *sys, const char *dev);    /* tests; NULL: the real ones */

#endif
