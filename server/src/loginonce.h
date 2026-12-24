/* loginonce.h — what starts with the session (the Dock's Open at Login apps, the machines that start with the session)
 * starts once per session (docs/SESSIONS.md "What starts at login"). The interface asks each time its JavaScript starts:
 * at the login, but also after a theme switch or a restart of the interface, which are the same session. */
#ifndef LORD_LOGINONCE_H
#define LORD_LOGINONCE_H

#define LOGIN_ITEMS_MAX 64      /* per kind; what is past it doesn't start */
#define LOGIN_ID_MAX 256        /* a typed Dock id or a machine's id, with its NUL */

/* A new list for kind ("apps", "machines" or "kvm"), only the first time in this session: 1. 0: this session already has
 * one (the ids are ignored), or a bad kind. An id that is empty, too long or has a control character is left out. */
int login_begin(const char *kind, const char *const *ids, int n);

/* The next id of kind's list still to start, taken off it before this returns: 1; 0 when there is none. */
int login_next(const char *kind, char out[LOGIN_ID_MAX]);

/* The session ended (a log out, a shutdown): the next one starts them again. Not called when lord-server dies, so the
 * session signed in after a crash doesn't start them twice. */
void login_end(void);

/* forgets what this process knows, not the file (tests: a new lord-server) */
void login_forget(void);

#endif
