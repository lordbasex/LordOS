/* js_backup.h — lord.backup (Backups; see js_backup.c). */
#ifndef LORD_JS_BACKUP_H
#define LORD_JS_BACKUP_H

#include "quickjs.h"

/* 0 the person at this computer, 1 somebody who watches from afar (or the session is locked), 2 an agent: what keysAsk, keysNoted, keysLook and a new recovery
 * key are refused by. Not set: only agents are known */
void js_backup_set_who(int (*who)(void));
void js_backup_register(JSContext *c, JSValue lord);

#endif
