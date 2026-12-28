/* wppeer.h — who is at the other end of the browser connector's socket (docs/PASSWORDS-BROWSER.md "Who is calling: what LordOS
 * can know"). It keeps out what isn't lord-pwproxy started by a browser of the system; it can't tell what that browser runs. */
#ifndef LORD_WEBPW_PEER_H
#define LORD_WEBPW_PEER_H

/* The process, looked at now (its pidfd, then its /proc folder held open): of this account, not in a sandbox, not traced, its
 * program the lord-pwproxy beside lord-server; its parent a browser of the closed list, whose file is root's, not in a sandbox
 * nor traced, still its parent afterwards; and the extension the browser says it speaks for is ours.
 * The browser's name ("Firefox", "Chromium"), or NULL and why (for the log: never anything the peer wrote) */
const char *wppeer_browser(int sock, const char **why);

/* pure: the extension, from the arguments the browser gives a native messaging host (n bytes, NUL after each).
 * family: 'c' for Chromium's way (chrome-extension://<id>/), 'f' for Firefox's (<manifest> <id>). ours: the id. 1: it is */
int wppeer_args(const char *cmdline, long n, char family, const char *ours);
/* pure: a number from a /proc/<pid>/status text ("PPid", "TracerPid"), or -1 */
long wppeer_status(const char *status, const char *name);

#endif
