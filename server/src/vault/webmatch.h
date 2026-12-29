/* webmatch.h — which saved login belongs to which page (docs/PASSWORDS-BROWSER.md, "Matching"): lord-vault's own copy of
 * the rules of assets/browser/passwords/match.js. Pure: no I/O, no state but the suffix list it is given. It may be
 * stricter than match.js, never looser (tests/webmatch_test.c runs both over the same addresses).
 *
 *   exact     the same host, port and scheme; or saved for http and the page is that same host on https
 *   site      another host of the same registrable domain, both on https and the default port
 *   insecure  saved for https, and the page is this computer's own without it
 *   none      nothing to do with this page
 *
 * A page is https, or this computer's (localhost, *.localhost, 127.x.x.x, [::1]) on http: any other http page is none
 * (web_origin refuses it). Without the suffix list nothing is ever "site". */
#ifndef LORD_VAULT_WEBMATCH_H
#define LORD_VAULT_WEBMATCH_H

#include <stddef.h>

#define WEB_HOST 254                    /* a host's bytes, its NUL included */
#define WEB_ORIGIN 272                  /* "https://" + host + ":65535" + NUL */
#define WEB_PSL_MAX (2u << 20)          /* the largest suffix list taken */

enum { WM_NONE = 0, WM_INSECURE, WM_SITE, WM_EXACT };

typedef struct {
    int https, port, plain;             /* plain: the scheme's own port */
    int local, addr;                    /* this computer's own; an IP address */
    char host[WEB_HOST];                /* lower case, xn-- as such; [..] around an IPv6 address */
} WebAddr;

/* An origin exactly as a browser writes it ("https://www.example.com:8443"), and nothing else: no path, no user, no upper
 * case, no trailing dot. 0, or -1 (also an http page that isn't this computer's) */
int  web_origin(const char *text, WebAddr *a);
/* What a person wrote as an entry's address: no scheme means https; a path is dropped; one with a user name in it is
 * refused, and so is anything a browser would have to correct. 0, or -1 */
int  web_saved(const char *text, WebAddr *a);
/* the origin as text. out: WEB_ORIGIN bytes */
void web_text(const WebAddr *a, char *out);

int  web_compare(const WebAddr *saved, const WebAddr *page);
/* the page isn't the saved address's site, but was given a name to pass for it: the saved name written whole inside a longer one
 * ("www.example.com.entrar.test", "example-com.test"), one letter away, or with letters of another alphabet. Only for a warning
 * of LordOS's own prompt: nothing is ever filled for it, and it can't tell every such name */
int  web_alike(const WebAddr *saved, const WebAddr *page);
const char *web_kind(int k);            /* "exact", "site", "insecure" or "" */

/* publicsuffix.org's list, its text as Debian's publicsuffix ships it. It takes text (malloc'd, len bytes and a NUL after).
 * 0; -1: not such a list, text freed, and the one before stays */
int  web_psl_load(char *text, size_t len);
int  web_psl_ready(void);
void web_psl_drop(void);
/* the registrable domain within host ("example.co.uk"), or NULL: a public suffix itself, a name no rule covers, no list */
const char *web_site(const char *host);

/* a label as xn--… (RFC 3492) when it isn't ASCII. The length written without its NUL, or -1 */
int  web_puny(const char *label, size_t n, char *out, size_t cap);

#endif
