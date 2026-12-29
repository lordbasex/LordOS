/* wpext_admin.h — the admin helper's one action for Passwords' extension (A8; approved by the maintainer 2026-12-29, AGENTS.md):
 *
 *   browser-ext <firefox-esr|google-chrome> <on|off>   puts, or takes away, one fixed link to files of LordOS's package in that
 *                                                      browser's system folder (webpw/wpext.h)                          admin
 *
 * Nothing else is taken from the caller. What LordOS didn't put there is left alone ("ERR other"). Only lord-server's own code
 * asks for it (sec/brokerext.c): lord.admin.request never sends it (adminjs.h). */
#ifndef LORD_WEBPW_EXT_ADMIN_H
#define LORD_WEBPW_EXT_ADMIN_H

#include "../admin.h"

void wpext_act(const AdminReq *r, const char *arg, size_t len);
#define WPEXT_ADMIN_ACTIONS { "browser-ext", wpext_act, 0 },

#endif
