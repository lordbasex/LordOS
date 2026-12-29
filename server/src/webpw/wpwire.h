/* wpwire.h — what a browser's extension may ask of Passwords, and nothing else (docs/PASSWORDS-BROWSER.md "What it may
 * ask"). Pure: text in, a filled structure or an error out; no memory asked for, no files. Fuzzed (tests/webpw_test.c). */
#ifndef LORD_WEBPW_WIRE_H
#define LORD_WEBPW_WIRE_H

#include <stddef.h>

#define WP_SOCK "lordos-passwords.sock"     /* in $XDG_RUNTIME_DIR */
#define WP_VERSION 2
#define WP_MAX 32768                        /* the longest question; an answer is at most WP_ANSWER */
#define WP_ANSWER 65536
#define WP_GO "{\"go\":2}"                  /* lord-server's first message: it looked at who is calling, and listens */

enum { WP_HELLO = 1, WP_UNLOCK, WP_PAIR, WP_CODE, WP_SITE, WP_LOGINS, WP_PICK, WP_FILL, WP_CHECK, WP_SAVE, WP_NEVER, WP_MAKE, WP_OPEN, WP_COPY, WP_LOCK };

typedef struct {
    int op, on;
    char vault[33], key[65], origin[272], id[33], what[6], pair[33], code[7];
    char user[1025], host[272], password[4097];
} WpReq;

/* A flat object of exactly the members its op takes, each once: {"v":2,"op":"fill",…}. 0; WP_BAD: not one of ours; WP_OLD:
 * another version's. r is wiped when it isn't 0 */
enum { WP_BAD = -1, WP_OLD = -2 };
int  wp_parse(const char *s, size_t n, WpReq *r);
void wp_wipe(WpReq *r);

/* The question for lord-vault: {"op":verb,"v":"main",…} with the members of r named in with ("koiuhwpn": key, origin, id, user,
 * host, what, password, on) and more ("" or ",\"always\":true"). Its length, or 0 when it doesn't fit */
size_t wp_vault(const WpReq *r, const char *verb, const char *with, const char *more, char *out, size_t cap);

/* lord-vault's answer as the browser gets it: "{\"ok\":true,…}" loses its ok. NULL when it was an error, whose code goes in err */
const char *wp_answer(char *rep, size_t n, char *err, size_t errn);

/* lord-vault's answer to web-copy, {"seconds":N,"password":"…"}: the password in out (its length), or -1 */
long wp_copy(const char *answer, char *out, size_t cap, int *secs);

#endif
