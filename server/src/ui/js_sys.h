/* js_sys.h — system APIs exposed to JS (files, system, settings, themes). */
#ifndef LORD_JS_SYS_H
#define LORD_JS_SYS_H

#include "quickjs.h"

void js_sys_init(void);                         /* takes $HOME (already unprivileged) */
void js_sys_register(JSContext *c, JSValue lord);
/* Process of an isolated app: only lord.text and lord.image (drawing and text direction). */
void js_sys_register_app(JSContext *c, JSValue lord);
void js_sys_set_greeter(int on);             /* login screen theme: lord.greeter */
/* Is somebody else at this desktop, connected from another computer or through the screen-sharing API? What only the person at
 * this computer may do waits until they aren't; without an answer it is refused too. */
void js_sys_set_watched(int (*fn)(void));
/* Hands' QA desktop (--hands-qa): "Alex Demo", login "demo", host "demo-pc" in lord.system.info and lord.users */
void js_sys_set_demo_identity(int on);
int  js_sys_demo_identity(void);
int js_sys_greeter(void);                    /* this lord-server draws the login screen */
void js_sys_set_assets(const char *dir);   /* assets/ folder (language catalogs) */
int js_sys_reserved_id(const char *id);     /* one of LordOS's string namespaces: no package may have it */
const char *js_sys_assets(void);          /* for src: 'asset:icons/x.png' */
void js_sys_cpu_name(char *out, size_t size);
/* Nobody sees the screen: the displays off after idle, or the session not on the monitor (locked, switched away)
 * with no remote viewer. Set by the main loop each iteration; lord.system.seen() reads it (sdk/widgetfeed.js). */
extern int js_sys_unseen;   /* processor (x86 or ARM; the Monitor uses it too) */
/* Valid destination path for writing (home folder or user mounts, never the
 * protected folders): 0 if it is OK; out receives the real path. */
/* lord.fs.watch's callbacks (fswatch.c): the function of watch id (a new reference, or undefined); every watch ended
 * and its function freed (the context is ending) */
JSValue js_sys_fswatch_fn(JSContext *c, int id);
void js_sys_fswatch_reset(JSContext *c);
int js_sys_resolve_target(const char *path, char *out, size_t n);

#endif
