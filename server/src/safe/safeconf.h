/* safeconf.h — what lord-server remembers of each safe, in ~/.config/lordos/safes.json (0600; on lord.fs's list of protected
 * files): when it closes by itself, whether Passwords was given its password, and what each way to open it was called. The file
 * knows a safe by the id in its header, so it may be moved. No path, and nothing secret. Main thread only. */
#ifndef LORD_SAFE_SAFECONF_H
#define LORD_SAFE_SAFECONF_H

#include <stddef.h>

#define SAFECONF_MAX 64                 /* the oldest is forgotten */
#define SAFECONF_WAYS 32                /* LUKS2's slots */

typedef struct { char label[64]; double added; } SafeWay;        /* added: ms since 1970, 0 not known */
typedef struct {
    char uuid[40];
    int sleep, lock, idle;              /* idle: minutes, 0 never */
    int kept;
    SafeWay way[SAFECONF_WAYS];         /* by slot */
} SafeConf;

int  safeconf_uuid_ok(const char *u);
int  safeconf_idle_ok(double minutes);  /* 0, 5, 15 or 60 */
void safeconf_load(const char *home);
const SafeConf *safeconf_get(const char *uuid);      /* never NULL: the defaults for one not in the file */
void safeconf_set(const SafeConf *c);                /* and saves */

#endif
