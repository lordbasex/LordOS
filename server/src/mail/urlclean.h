/* urlclean.h — the address a mail link really goes to, without its trackers (docs/MAIL.md "Trackers"). Pure functions
 * (no I/O, no network: nothing is ever fetched), shared by html.c, lord-maild and tests/mail_test.c.
 *
 * A link through a known redirector (safety/redirectors.txt: google.com/url?q=…, l.facebook.com/l.php?u=…, Outlook's
 * Safe Links, …) is unwrapped to the http(s) address its parameter carries, up to URLCLEAN_MAX_HOPS times; then the
 * query parameters that only track the click (safety/tracking.txt: utm_*, fbclid, gclid, …) are removed. Anything else
 * (another scheme, a redirector whose parameter is not an http(s) address, a control character) stays as it was. */
#ifndef LORD_MAIL_URLCLEAN_H
#define LORD_MAIL_URLCLEAN_H

#include <stddef.h>

#define URLCLEAN_MAX_HOPS 3
#define URLCLEAN_MAX_LEN 8192        /* longer links are left alone */

/* The cleaned link (malloc; equal to url when there was nothing to do), or NULL when out of memory. *params grows by
 * the tracking parameters removed and *redirs by the redirectors unwrapped (either may be NULL). */
char *url_clean(const char *url, int *params, int *redirs);

/* The registrable domain of a host ("mail.bancogalicia.com.ar" → "bancogalicia.com.ar", "a.b.example.com" →
 * "example.com"), lower case, from a fixed list of two-label public suffixes (safety/suffix2.txt). "" for no host. */
void url_base_domain(const char *host, char *out, size_t cap);

/* Is the host this domain or one of its subdomains? (both lower case) */
int  url_host_under(const char *host, const char *domain);

#endif
