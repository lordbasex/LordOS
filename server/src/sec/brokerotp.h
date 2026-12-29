/* brokerotp.h — a YubiKey's keyboard interface, for one opening of a vault (docs/PASSWORDS-COMPAT.md 3; AGENTS.md "Passwords: the challenge of a security key, KeePassXC's
 * mode"). lord-vault says that what was typed didn't open the file and that such a key may be what is missing. Whether it may is decided here, for that one request: Passwords
 * is in front and is whose vault it is, a person is at this computer, nothing restricts its USB, and it has the permission `usb` (asked for with the prompt of always when it
 * was never answered, and only with such a key plugged in). Then lord-sessiond, as root, opens the interface and lends it (remote/monitor.c), and its descriptor goes straight to
 * lord-vault. One at a time. */
#ifndef LORD_SEC_BROKEROTP_H
#define LORD_SEC_BROKEROTP_H

typedef struct {
    int    (*front)(int pid);                            /* that process has the keyboard */
    int    (*person)(void);                              /* somebody is here, and no agent has the input nor a viewer is connected */
    int    (*present)(void);                             /* one of the listed keys is plugged in */
    int    (*lend)(unsigned seq, int on);                /* lord-sessiond: asked for it, or told that it is over. 0 sent */
    void   (*give)(unsigned no, unsigned n, int fd, const char *why);        /* to that vault's lord-vault. fd is taken; -1: there is none, and why */
    double (*now)(void);                                 /* ms */
} BrokerOtpHost;

void brokerotp_init(const BrokerOtpHost *h);
void brokerotp_event(unsigned no, const char *json);     /* {"ev":"otp-want"|"otp-done","n":N} of vault no's lord-vault; from its reading thread */
void brokerotp_lent(unsigned seq, int fd, int why);      /* lord-sessiond's answer (RP_OTP_KEY); fd is taken */
void brokerotp_away(void);                               /* locked, or the monitor was taken: it is over */
int  brokerotp_pollfd(void);                             /* it wakes the loop for brokerotp_tick */
void brokerotp_tick(void);

#endif
