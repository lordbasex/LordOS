/* wpext.h — LordOS's browser extension in the browsers it was tried with (docs/PASSWORDS-BROWSER.md "Installing from Passwords";
 * approved by the maintainer 2026-12-29: A8 and A9). In each browser it is one symbolic link of ours, in one fixed place, to files of
 * LordOS's package: no copy, so a new version of LordOS is a new version of the extension, and what is ours is told from what
 * isn't by where the link points. Chrome's and Firefox's place is the system's (root: webpw/wpext_admin.c); Chromium's is in the
 * person's own folder (lord-server: sec/brokerext.c). The browser reads it when it starts. */
#ifndef LORD_WEBPW_EXT_H
#define LORD_WEBPW_EXT_H

#include <stddef.h>

enum { WPX_CHROMIUM, WPX_CHROME, WPX_FIREFOX, WPX_N };
enum { WPX_OFF, WPX_ON, WPX_OTHER };            /* other: something in that place that LordOS didn't put */

const char *wpext_id(int i);                    /* "chromium", "google-chrome", "firefox-esr" */
const char *wpext_name(int i);                  /* as wppeer_browser says it */
int  wpext_find(const char *id, size_t n);      /* its number; -1 none */
int  wpext_system(int i);                       /* 1: for every account of the computer, and only root changes it */
/* the browser is here, from the system's own package, and so is the extension (a build without the signature has none) */
int  wpext_offered(int i);
/* base: "/" for a system one, the home folder for Chromium (a test gives its own) */
int  wpext_state(int i, const char *base);
/* puts or takes away. 0 done, or it was so already; -1 it couldn't be; -2 WPX_OTHER, left as it is */
int  wpext_set(int i, const char *base, int on);
int  wpext_path(int i, const char *base, char *out, size_t n);
/* for a browser named as wppeer_browser does, in this account: 1 when it is there */
int  wpext_on(const char *browser);

/* The extension's identity in each family of browsers. Chromium's and Chrome's comes from the key that signs the package, whose
 * public half is "key" in assets/browser/passwords/manifest.json (server/tests/passwords_ext_test.mjs checks they agree) */
#define WPEXT_FIREFOX_ID "passwords@lordos.org"
#ifndef WEBPW_CHROMIUM_ID
#define WEBPW_CHROMIUM_ID "jdkpbifmlakdgfakopchnlcdolcaldka"
#endif

#endif
