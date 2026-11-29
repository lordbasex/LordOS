/* themesxchg.c — lord-fetch's FQ_THEMES exchange on a connection that is up (see themesget.h). */
#include "themesget.h"

#include <stdio.h>
#include <string.h>

int tf_exchange(Conn *c, int what, const char *host, const char *path, size_t max, HttpResp *r, char *err, size_t errlen) {
    memset(r, 0, sizeof *r);
    if (what == TF_CATALOG) { host = TF_HOST; path = TF_CATALOG_PATH; if (!max || max > TF_CATALOG_MAX) max = TF_CATALOG_MAX; }
    else if (what == TF_SIG) { host = TF_HOST; path = TF_SIG_PATH; if (!max || max > TF_SIG_MAX) max = TF_SIG_MAX; }
    else if (what != TF_ASSET || !tf_asset_ok(host, path) || !max || max > TF_ASSET_MAX) { snprintf(err, errlen, "bad-request"); return -1; }
    int rc = http_request(c, "GET", host, path, "Accept: */*\r\nUser-Agent: LordOS\r\n", NULL, 0, max, TF_TIMEOUT_MS, r);
    if (rc == -2) { snprintf(err, errlen, "big"); http_resp_free(r); return -1; }
    if (rc) { snprintf(err, errlen, "http"); http_resp_free(r); return -1; }
    if (r->status == 301 || r->status == 302 || r->status == 303 || r->status == 307 || r->status == 308) {
        /* only a release asset on github.com is redirected (to GitHub's file host); everything else is a failure */
        int ok = what == TF_ASSET && !strcmp(host, "github.com") && r->location[0] && strlen(r->location) < sizeof r->location - 1;
        if (!ok) { snprintf(err, errlen, "redirect"); http_resp_free(r); return -1; }
        return 1;
    }
    if (r->status != 200) { int st = r->status; snprintf(err, errlen, "status"); http_resp_free(r); r->status = st; return -1; }   /* kept for the log */
    if (r->blen > max) { snprintf(err, errlen, "big"); http_resp_free(r); return -1; }
    return 0;
}
