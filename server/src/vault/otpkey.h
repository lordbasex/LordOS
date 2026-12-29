/* otpkey.h — the challenge-response (HMAC-SHA1) of a YubiKey's OTP application, over the feature reports of its keyboard interface
 * (docs/PASSWORDS-COMPAT.md section 3; AGENTS.md "Passwords: the challenge of a security key, KeePassXC's mode").
 *
 * What can be sent to the key is made here and nowhere else, from constants: the frame of command 0x30 (slot 1) or 0x38 (slot 2) with a challenge, and
 * the report that gives up a command that is waiting. Reading a report is how the status and the answer are had. There is no function that takes a command,
 * and nothing that reads what the keyboard types: the descriptor is only ever given to these two ioctls (otpkey_fd_io), and it is lent write-only.
 *
 * The frames are Yubico's own documentation's (YubiKey Manual 6.3 and 6.5; the .NET SDK's "Challenge-response" commands page; the documentation of
 * yubikey-manager's yubikit.core.otp). No code of a KeePass program was read for it. */
#ifndef LORD_VAULT_OTPKEY_H
#define LORD_VAULT_OTPKEY_H

#include <stdint.h>

#define OTPKEY_REPORT 9                      /* the report's number, always 0, and its 8 bytes */
#define OTPKEY_CHALLENGE 32
#define OTPKEY_ANSWER 20
#define OTPKEY_TOUCH_MS 30000                /* the key itself gives up before (about 15 s) */

typedef enum { OTPKEY_SLOT_1 = 1, OTPKEY_SLOT_2 = 2 } OtpSlot;
enum {
    OTPKEY_OK = 0,
    OTPKEY_EMPTY,                            /* that slot has nothing: it wasn't asked */
    OTPKEY_REFUSED,                          /* it has something that doesn't answer a challenge */
    OTPKEY_TIMEOUT,                          /* nobody touched it */
    OTPKEY_GONE,                             /* it was unplugged, or taken back */
    OTPKEY_BAD,                              /* what it said isn't an answer */
    OTPKEY_STOPPED,                          /* stop() */
};

typedef struct {
    int    (*set)(void *ud, const uint8_t r[OTPKEY_REPORT]);        /* 0, or -1 */
    int    (*get)(void *ud, uint8_t r[OTPKEY_REPORT]);
    double (*now)(void *ud);                 /* ms */
    void   (*nap)(void *ud, int ms);
    int    (*stop)(void *ud);                /* 1: give up now */
    void   (*touch)(void *ud);               /* the key waits for a finger; once for each question */
    void   *ud;
} OtpIo;

typedef struct { uint8_t version[3]; uint8_t slots; } OtpStatus;     /* slots: bit 0 slot 1, bit 1 slot 2 */

int otpkey_status(const OtpIo *io, OtpStatus *s);
/* The key's answer to these 32 bytes, padded to 64 as the KeePass programs do (each byte of the padding is how many there are). */
int otpkey_ask(const OtpIo *io, OtpSlot slot, const uint8_t challenge[OTPKEY_CHALLENGE], uint8_t answer[OTPKEY_ANSWER]);
/* set and get over a hidraw descriptor: HIDIOCSFEATURE(9) and HIDIOCGFEATURE(9). *fd is ud; now and nap too */
void otpkey_fd_io(OtpIo *io, int *fd);

#endif
