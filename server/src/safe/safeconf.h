/* safeconf.h — what lord-server remembers of each safe, in ~/.config/lordos/safes.json (0600; on lord.fs's list of protected
 * files): when it closes by itself, whether Passwords was given its password, what each way to open it was called, and whether its recovery key
 * was changed and nobody has said that the new one is written down. The file knows a safe by the id in its header, so it may be moved. Nothing
 * secret. Main thread only, but for safeconf_wait. */
#ifndef LORD_SAFE_SAFECONF_H
#define LORD_SAFE_SAFECONF_H

#include <limits.h>
#include <stddef.h>

#define SAFECONF_MAX 64                 /* the oldest is forgotten */
#define SAFECONF_WAYS 32                /* LUKS2's slots */

typedef struct { char label[64]; double added; } SafeWay;        /* added: ms since 1970, 0 not known */
typedef struct {
    char uuid[40];
    int sleep, lock, idle;              /* idle: minutes, 0 never */
    int kept;
    SafeWay way[SAFECONF_WAYS];         /* by slot */
    char unnoted[PATH_MAX];             /* where it was when its recovery key was going to be changed: until the new one is written down. "" it is. "?" another safe is there now */
} SafeConf;

int  safeconf_uuid_ok(const char *u);
int  safeconf_idle_ok(double minutes);  /* 0, 5, 15 or 60 */
void safeconf_load(const char *home);
const SafeConf *safeconf_get(const char *uuid);      /* never NULL: the defaults for one not in the file */
void safeconf_set(const SafeConf *c);                /* and saves */
void safeconf_unnoted(const char *uuid, const char *path);    /* the mark, or "" without it */
void safeconf_is_at(const char *uuid, const char *path);      /* this one is there: a mark of another one, made there before, no longer says where it is */
/* a name for a new key: its model's, or "… (2)", "… (3)" when another way of this safe has it. out: as a label */
void safeconf_newname(const SafeConf *c, const char *model, char out[64]);
const SafeConf *safeconf_at(int i);                  /* each of them, from 0; NULL after the last */
void safeconf_wait(void);                            /* any thread: until what was set is on the disk */

#endif
