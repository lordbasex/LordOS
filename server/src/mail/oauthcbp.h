/* oauthcbp.h — the request parser of lord-oauthcb (Mail's Microsoft sign-in, docs/MAIL.md "OAuth"; AGENTS.md).
 * Pure code, tested and fuzzed by build/oauthcb-test.
 *
 * Only "GET /?<query> HTTP/1.x" with headers, the request line and headers at most OAUTHCB_REQ_MAX bytes. In the
 * query: code + state (success) or error + state (Microsoft's error answer); error_description is read only for an
 * "AADSTS<digits>" code; any other parameter is ignored (at most OAUTHCB_PARAMS in all). A parameter we read that
 * appears twice, a bad percent-escape, a NUL or a character a code/state can't hold, a request that isn't GET, a
 * missing state, too many header lines or a request that doesn't end within the limit: CB_BAD (400). Another path
 * (the browser's /favicon.ico): CB_NOTFOUND (404). Nothing of the request ever goes into the page. */
#ifndef LORD_MAIL_OAUTHCBP_H
#define LORD_MAIL_OAUTHCBP_H

#include <stddef.h>

#define OAUTHCB_REQ_MAX   8192
#define OAUTHCB_HEADERS   64
#define OAUTHCB_PARAMS    16
#define OAUTHCB_STATE_MAX 128

enum { CB_MORE = 0, CB_CODE = 1, CB_ERROR = 2, CB_BAD = -1, CB_NOTFOUND = -2 };

typedef struct {
    char code[4097];
    char state[OAUTHCB_STATE_MAX + 1];
    char error[65];             /* [a-z_] */
    char aadsts[16];            /* "AADSTS65001" or "" */
} CbResult;

/* The bytes read so far (len ≤ OAUTHCB_REQ_MAX; the caller never reads more): CB_MORE while the headers haven't
 * ended, then one of the others. */
int oauthcb_parse(const char *req, size_t len, CbResult *out);

#endif
