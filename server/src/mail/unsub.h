/* unsub.h — unsubscribing from a mailing list (Mail roadmap stage 6, docs/MAIL.md "Unsubscribe"; approved by the
 * maintainer on 2026-11-30). Pure (no I/O): lord-maild (unsubd.c), lord-server's grant (unsubgate.c) and
 * tests/mail_test.c.
 *
 * A message's List-Unsubscribe (RFC 2369) lists <uri>s. With "List-Unsubscribe-Post: List-Unsubscribe=One-Click"
 * (RFC 8058) its https URI takes one POST with the fixed body "List-Unsubscribe=One-Click"; that is the only request
 * Mail makes to a list's server, and only when the person presses Unsubscribe. A mailto: URI becomes a mail the person
 * sends from the compose window. An https URI without the Post field is a web page: Mail shows its address to copy (it
 * never opens a browser). */
#ifndef LORD_MAIL_UNSUB_H
#define LORD_MAIL_UNSUB_H

#include <stddef.h>

#define UNSUB_URL_MAX 1024
#define UNSUB_HOST_MAX 254

typedef struct {
    char https[UNSUB_URL_MAX];      /* the first https URI, "" none */
    char mailto[UNSUB_URL_MAX];     /* the first mailto URI, "" none */
    int one_click;                  /* List-Unsubscribe-Post says One-Click (and there is an https URI) */
} UnsubInfo;

/* The header values (NULL or "" absent). 0 when there is something to do, -1 nothing usable. */
int unsub_parse(const char *list_unsub, const char *list_unsub_post, UnsubInfo *out);
/* An https URL Mail may POST to: https only, a DNS name or an IP literal of at most UNSUB_HOST_MAX bytes, port 443
 * only (none or ":443"), no user@, printable ASCII without spaces, at most UNSUB_URL_MAX bytes. host lower-cased and
 * path ("/…" with the query, no fragment). 0 ok. */
int unsub_url_ok(const char *url, char *host, size_t hcap, char *path, size_t pcap);
/* A host name as lord-server takes it (letters, digits, '-', '.', or an IP literal in [ ] for IPv6): 1 ok. */
int unsub_host_ok(const char *host);
/* mailto:addr?subject=…&body=… — the address (one, checked), the subject and body percent-decoded (no control
 * characters but line breaks in the body). 0 ok. */
int unsub_mailto(const char *uri, char *addr, size_t acap, char *subject, size_t scap, char *body, size_t bcap);

#endif
