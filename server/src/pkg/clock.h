/* clock.h — is a wrong clock why no package source could be verified? (GitHub #637; docs/UPDATES.md, "A wrong clock")
 *
 * Over HTTPS a certificate isn't valid before or after its dates, so a computer whose clock is wrong (a Raspberry Pi has no
 * clock battery, and starts at the time it was turned off) can check no source until its clock is set. lord-tls only says
 * that the certificate wasn't accepted, so this looks at the clock itself. Never a reason to accept anything: it only
 * chooses the message. Pure: the tests give it the times. */
#ifndef LORD_PKG_CLOCK_H
#define LORD_PKG_CLOCK_H

#include "../errcode.h"

#include <stdint.h>
#include <sys/timex.h>

/* reason: why a source failed (a code line); now: this computer's clock; built: when this LordOS was built, a time that has
 * passed for sure; synced: the clock was set from the network (0: by hand, or not yet). */
static inline int clock_doubt(const char *reason, int64_t now, int64_t built, int synced) {
    /* signed with a date after today: the signature is good, so it is the clock */
    if (lerr_has(reason, "pkg.release.future") || lerr_has(reason, "pkg.pgp.futureSignature")) return 1;
    return lerr_has(reason, "pkg.http.tlsFailed") && (now < built || !synced);
}

/* The kernel's word on it, as systemd-timedated reads it (only asks: changing the clock needs a privilege and other modes). */
static inline int clock_synced(void) {
    struct timex tx = { .modes = 0 };
    return adjtimex(&tx) >= 0 && tx.maxerror < 16000000;
}

#endif
