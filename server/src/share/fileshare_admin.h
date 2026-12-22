/* fileshare_admin.h — the fileshare-* admin actions (see fileshare_admin.c, docs/FOLDER-SHARING.md; the exception is in
 * AGENTS.md, "Folder sharing"). Administrators only: none is A_ANYONE. */
#ifndef LORD_SHARE_FILESHARE_ADMIN_H
#define LORD_SHARE_FILESHARE_ADMIN_H

#include "../admin.h"

void fileshare_act_prepare(const AdminReq *r, const char *arg, size_t len);
void fileshare_act_set(const AdminReq *r, const char *arg, size_t len);
void fileshare_act_folder(const AdminReq *r, const char *arg, size_t len);
void fileshare_act_password(const AdminReq *r, const char *arg, size_t len);
void fileshare_act_devices(const AdminReq *r, const char *arg, size_t len);
void fileshare_act_status(const AdminReq *r, const char *arg, size_t len);
void fileshare_act_remove(const AdminReq *r, const char *arg, size_t len);

/* An account is gone, or a new one took a uid or a name used before (user-del, user-add): its shares, its place in the
 * others' and its sharing password go. 0, or -1 when something is left */
int fileshare_user_gone(uid_t uid, const char *name);

#define FILESHARE_ADMIN_ACTIONS \
    { "fileshare-prepare", fileshare_act_prepare, A_FORK }, \
    { "fileshare-set", fileshare_act_set, A_FORK }, \
    { "fileshare-folder", fileshare_act_folder, A_FORK }, \
    { "fileshare-password", fileshare_act_password, A_FORK }, \
    { "fileshare-devices", fileshare_act_devices, A_FORK }, \
    { "fileshare-status", fileshare_act_status, A_FORK }, \
    { "fileshare-remove", fileshare_act_remove, A_FORK },

#endif
