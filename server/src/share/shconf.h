/* shconf.h — folder sharing's data (GitHub #528, docs/FOLDER-SHARING.md): what the root side accepts, the shares file and
 * the smb.conf made from it. Pure: no files, no accounts, nothing of the system, so all of it is tested and fuzzed without
 * root (tests/fileshare_test.c). Everything here runs as root on text a person or a damaged file supplied: closed sets,
 * fixed sizes, and anything that isn't exactly the format is refused whole. */
#ifndef LORD_SHARE_SHCONF_H
#define LORD_SHARE_SHCONF_H

#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

#define SH_USER      "lordos-share"             /* the account smbd runs as (sysusers.d/lordos-fileshare.conf) */
/* only a test puts something before the paths (tests/fileshare_admin_test.c, a scratch folder) */
#ifndef SH_PREFIX
#define SH_PREFIX    ""
#endif
#define SH_ETC       SH_PREFIX "/etc/lordos/fileshare"
#define SH_SHARES    SH_ETC "/shares"
#define SH_CONF      SH_ETC "/smb.conf"
#define SH_PENDING   SH_ETC "/pending"          /* a change is halfway: the service doesn't start while it is there */
#define SH_VAR       SH_PREFIX "/var/lib/lordos-fileshare"
#define SH_RUN       SH_PREFIX "/run/lordos-fileshare"
#define SH_LOCKDIR   SH_RUN "/lock"
#define SH_TOOLS     SH_RUN "/tools"             /* pdbedit's and testparm's locks: the service's own go with it when it stops */
#define SH_MOUNTS    SH_RUN "/s"

#define SH_MAX       32                         /* shares */
#define SH_PEOPLE    16                         /* other people on one share */
#define SH_NAME_CH   32                         /* characters of a share's name */
#define SH_NAME_MAX  (SH_NAME_CH * 4 + 1)
#define SH_USER_MAX  33
#define SH_FILE_MAX  (SH_MAX * (PATH_MAX + 1024))

typedef struct { char name[SH_USER_MAX]; int rw; } ShPerson;
typedef struct {
    int n;                                      /* 1..SH_MAX: the mount's folder, SH_MOUNTS/<n> */
    uid_t uid;                                  /* the owner */
    char user[SH_USER_MAX];
    uint64_t ino;                               /* the folder's inode when it was shared */
    int rw;                                     /* what the owner may do */
    int guests;                                 /* anyone may read, and nobody writes */
    ShPerson people[SH_PEOPLE];
    int npeople;
    char name[SH_NAME_MAX];
    char path[PATH_MAX];
} ShShare;
typedef struct { int older; int count; ShShare s[SH_MAX]; } ShList;

/* ---- what one field may hold ---- */
int sh_name_ok(const char *s);                  /* a share's name: letters and digits of any language, space - _ . */
int sh_name_same(const char *a, const char *b); /* the same name to a client (case doesn't count) */
int sh_user_ok(const char *s);                  /* an account's name, as users_admin.c makes them */
int sh_path_ok(const char *s);                  /* absolute, tidy, UTF-8, no control character, no hidden component */
int sh_path_in_home(const char *path, const char *home);   /* strictly below home (both resolved) */
int sh_people_parse(const char *s, const char *owner, ShShare *out);    /* "bob:ro,carla:rw" or "" → 0, or -1 */

/* ---- an action's argument: exactly n lines, a last newline allowed; the text is cut in place ---- */
int sh_lines(char *arg, size_t len, char **f, int n);       /* 0, or -1: another count, a NUL, a CR */
/* fileshare-folder's lines after "set": name, path, ro|rw, people, 0|1. owner: the caller's name */
int sh_folder_args(char *const f[5], const char *owner, ShShare *out);

/* ---- the shares file ---- */
int  sh_parse(const char *text, size_t len, ShList *out);   /* 0, or -1 and an empty list */
size_t sh_format(const ShList *l, char *out, size_t cap);   /* bytes, or 0 when it doesn't fit */
ShShare *sh_find(ShList *l, const char *name);
int  sh_free_number(const ShList *l);                       /* the lowest free 1..SH_MAX, or 0 */
/* an account that is gone: its shares go, and so does its name from the others' people. How many things changed */
int  sh_drop_user(ShList *l, uid_t uid, const char *user);

/* ---- smb.conf ---- */
size_t sh_smbconf(const ShList *l, char *out, size_t cap);  /* bytes, or 0 */

#endif
