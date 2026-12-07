/* rdap.h — how old a link's domain is, from the registry's RDAP server (RFC 9082, 9083; docs/MAIL.md "Domain age").
 * Optional and off by default (the accounts file's "rdapLookups", Mail → Settings → Privacy & Security). Only a
 * registrable domain is ever sent (never an address, a path or anything else from the mail), only to the RDAP server
 * that IANA's bootstrap names for its top-level domain (rdap_data.h, a copy built in; tools/gen-mail-safety.mjs), over
 * HTTPS through lord-server, which allows exactly those hosts on port 443 while the switch is on. Pure functions here
 * (shared by lord-maild, lord-server and tests/mail_test.c); the lookups and their cache are lord-maild's (rdapd.c). */
#ifndef LORD_MAIL_RDAP_H
#define LORD_MAIL_RDAP_H

#include <stddef.h>
#include <stdint.h>

#define RDAP_MAX_DOMAINS 10            /* looked up for one message */
#define RDAP_YOUNG_DAYS 30             /* registered fewer days ago than this: a scam reason (SCAM_NEW_DOMAIN) */
#define RDAP_MAX_BODY (256u << 10)

/* a lower-case registrable domain of letters, digits and hyphens, two labels or more, at most 253 bytes */
int     rdap_domain_ok(const char *d);
/* https://<the TLD's RDAP server>/domain/<d>; 0, or -1 when d is not valid or its TLD has no RDAP server */
int     rdap_url(const char *d, char *url, size_t cap);
/* is this one of the RDAP servers of the bootstrap? (lord-server's allow list) */
int     rdap_host_allowed(const char *host);
/* the registration date in an RDAP domain answer (its "registration" event), as UNIX seconds; 0 when it has none */
int64_t rdap_registered(const char *json, size_t len);
/* an RFC 3339 date ("2024-05-01T10:20:30Z", "…+02:00", fractions) → UNIX seconds, or 0 */
int64_t rdap_date(const char *s);

#endif
