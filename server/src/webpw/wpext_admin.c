/* wpext_admin.c — see wpext_admin.h. Runs as root in the admin helper. */
#include "wpext_admin.h"
#include "wpext.h"

#include <string.h>

void wpext_act(const AdminReq *r, const char *arg, size_t len) {
    (void)r;
    const char *sp = memchr(arg, ' ', len);
    int i = sp ? wpext_find(arg, (size_t)(sp - arg)) : -1;
    size_t n = sp ? len - (size_t)(sp - arg) - 1 : 0;
    int on = n == 2 && !memcmp(sp + 1, "on", 2), off = n == 3 && !memcmp(sp + 1, "off", 3);
    if (i < 0 || !wpext_system(i) || on == off) { admin_err("admin.invalidArgument", NULL); return; }
    if (on && !wpext_offered(i)) { admin_say("ERR", "none"); return; }          /* i18n-ok: read by sec/brokerext.c alone */
    int k = wpext_set(i, "/", on);
    if (k) admin_say("ERR", "%s", k == -2 ? "other" : "io");                    /* i18n-ok */
    else admin_say("OK", "%s", on ? "on" : "off");                              /* i18n-ok */
}
