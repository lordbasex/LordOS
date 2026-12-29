/* users_admin.h — the machine's users (Settings → Users), in the administration helper. */
#ifndef LORD_USERS_ADMIN_H
#define LORD_USERS_ADMIN_H

#include "../admin.h"

void users_act_add(const AdminReq *r, const char *arg, size_t len);
void users_act_del(const AdminReq *r, const char *arg, size_t len);
void users_act_passwd(const AdminReq *r, const char *arg, size_t len);
void users_act_verify(const AdminReq *r, const char *arg, size_t len);
void users_act_admin(const AdminReq *r, const char *arg, size_t len);
void users_act_avatar(const AdminReq *r, const char *arg, size_t len);
void users_act_autologin(const AdminReq *r, const char *arg, size_t len);
void users_act_rescue_status(const AdminReq *r, const char *arg, size_t len);
void users_act_rescue(const AdminReq *r, const char *arg, size_t len);

/* The user's own password against /etc/shadow, as root (also ssh_root.c: re-authorization). 1 if it matches. */
int users_check_password(const char *user, const char *pass);
/* Is pass the login password of that account? For a password that must not be the same (folder sharing's): 1 yes, 0 no,
 * -1 no attempt was made (*secs: what a lockout has left, 0 when another is being checked or it failed). It tells
 * whether a guess is right, so it has verify_limit.h's limit, per account, in a count of its own: there "no" is the
 * expected answer and must not lock the person out of user-verify. */
int users_same_as_login(const char *user, uid_t uid, const char *pass, long long *secs);

/* The login password of the person who asked, for another action that asks for it (android-adb): user-verify's check, with
 * the same count and lockout per account. 1: right, and nothing was answered; 0: not, and the ERR was (users.wrongPassword,
 * users.verifyLocked seconds=, users.noPassword, users.rescueBusy, admin.invalidArgument). what: the action, for the log. */
int users_verify_requester(const AdminReq *r, const char *pass, const char *what);

/* user-passwd and user-avatar: everyone can change their own (validated inside).
 * admin-rescue-status and admin-rescue: for a system with no administrator, whose users can't reach
 * anything else (admin_rescue.h); each one decides again as root. */
#define USERS_ADMIN_ACTIONS \
    { "user-add", users_act_add, A_FORK }, \
    { "user-del", users_act_del, A_FORK }, \
    { "user-passwd", users_act_passwd, A_FORK | A_ANYONE }, \
    { "user-verify", users_act_verify, A_FORK | A_ANYONE }, \
    { "user-admin", users_act_admin, 0 }, \
    { "user-avatar", users_act_avatar, A_FORK | A_ANYONE }, \
    { "user-autologin", users_act_autologin, 0 }, \
    { "admin-rescue-status", users_act_rescue_status, A_ANYONE }, \
    { "admin-rescue", users_act_rescue, A_FORK | A_ANYONE },

#endif
