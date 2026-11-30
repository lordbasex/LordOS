/* oauthnet.c — see oauthnet.h. */
#include "oauthnet.h"
#include "http.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int oauth_token_http(Conn *c, const char *host, const char *path, const char *body, size_t blen, OauthTok *t, char *err, size_t ecap) {
    memset(t, 0, sizeof *t);
    HttpResp r;
    int rc = http_request(c, "POST", host, path,
                          "Content-Type: application/x-www-form-urlencoded\r\nAccept: application/json\r\nCache-Control: no-store\r\nConnection: close\r\n",
                          body, blen, 256 * 1024, 30000, &r);
    if (rc) { snprintf(err, ecap, rc == -2 ? "too-big" : "http"); return -1; }
    int pr = oauth_parse_token(r.body, r.blen, t);
    int status = r.status;
    if (r.body) explicit_bzero(r.body, r.blen);
    http_resp_free(&r);
    if (status == 200 && pr == 0) return 0;
    if (pr == 0) oauth_tok_free(t);
    if (pr == 1 && status >= 400 && status < 500) return 1;
    snprintf(err, ecap, "status %d", status);
    return -1;
}
