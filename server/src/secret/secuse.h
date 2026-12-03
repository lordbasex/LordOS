/* secuse.h — what a secret field's text becomes on its way to the code that uses it (docs/TEXT-INPUT-SECRET.md): the
 * requests that JavaScript used to build with the password inside, built here from the field's buffer instead. Pure:
 * no I/O, no state (tests/secuse_test.c). Each writes into the caller's buffer, which the caller wipes; none adds a
 * NUL. Each returns the request's length, or -1: it does not fit, or a part is not what the request allows. What the
 * request means is checked where it always was (the root helper's action, lord-vault). */
#ifndef LORD_SECRET_SECUSE_H
#define LORD_SECRET_SECUSE_H

#include <stddef.h>

#define SECUSE_MAX 2048         /* enough for every request here: three lines of at most PKF_MAX bytes and a name */

/* user-passwd's argument: name \n new password \n current password (the current one may be empty: an administrator
 * changing another account's). A part with a line end or a NUL is refused, and an empty name or new password. */
int secuse_user_passwd(char *out, size_t cap, const char *name, const char *pass, size_t pass_n, const char *cur, size_t cur_n);
/* user-add's argument: name \n full name \n password \n admin (0|1) */
int secuse_user_add(char *out, size_t cap, const char *name, const char *full, const char *pass, size_t pass_n, int admin);
/* the vault's request to open the login keyring: {"op":"unlock","v":"login","method":"session","password":"…"} with
 * the password as a JSON string (", \ and control characters escaped; the bytes above 0x7f as they are: UTF-8) */
int secuse_keyring_unlock(char *out, size_t cap, const char *pass, size_t pass_n);

/* ---- stage 1 (docs/TEXT-INPUT-SECRET.md "Who uses one") ---- */

/* an argument of lines, as [a, b, c].join('\n') gave: n parts (at most SECUSE_PARTS) of bytes[i] bytes each, joined by a
 * line end. A part with a line end or a NUL is refused; an empty part is a line with nothing (whether that is allowed is
 * the caller's to say). ssh-root (mode, password), ssh-root-key (add|remove, password, key or fingerprint),
 * ssh-root-password (password, new password), admin-rescue (the password alone) */
#define SECUSE_PARTS 8
int secuse_lines(char *out, size_t cap, const char *const *part, const size_t *bytes, int n);
/* remote-ice's argument: the lines JavaScript built without the password (turn=, turn_transport=, turn_fp=, turn_user=),
 * then turn_pass=<pass> as its last line. `lines` may not carry a turn_pass line of its own, nor a NUL or a \r */
int secuse_ice(char *out, size_t cap, const char *lines, const char *pass, size_t pass_n);
/* the login screen's request to lord-sessiond: {"t":"login","user":"…","pass":"…"}, as JSON.stringify gave. Only " and \
 * are escaped (lord-sessiond's reader knows no other escape); a control character in either is refused. An empty
 * password is a request too (an account without one, the live system's) */
int secuse_greeter_login(char *out, size_t cap, const char *user, const char *pass, size_t pass_n);
/* the installer's job (install-run, install-account) with the password as its "password" member: `job` is the JSON object
 * JavaScript built without it, and comes out as {"password":"…",<the rest>}. Refused: a job that is not one object, one
 * that already has a "password" member (the root side would take the last), a member name with an escape (it could
 * spell one), an empty password */
int secuse_install_job(char *out, size_t cap, const char *job, size_t job_n, const char *pass, size_t pass_n);
/* lord-vault's {"op":"strength","password":"…"} (secret/secstrength.c: how strong is what a field holds) */
int secuse_strength(char *out, size_t cap, const char *pass, size_t pass_n);
/* Terminal's Files mode as root: {"op":"open","sid":<sid>,"root":true,"password":"…"} (term/sftpc.c) */
int secuse_sftp_root(char *out, size_t cap, int sid, const char *pass, size_t pass_n);

/* ---- stage 3 (docs/TEXT-INPUT-SECRET.md) ---- */

/* A JSON object with one more text member, added first: `obj` is the object JavaScript built without it and comes out
 * as {"<name>":"…",<the rest>}. Refused: text that is not one object, one that already has that member (the reader
 * would take one of the two), a member name with an escape. (secuse_install_job is this with "password".) An empty
 * value is refused. lord-sql's open request with its "password". */
int secuse_json_member(char *out, size_t cap, const char *obj, size_t obj_n, const char *name, const char *val, size_t val_n);
/* A VPN's configuration for net-vpn-import / net-vpn-edit: head ("type\nname"), then the lines JavaScript built
 * (apps/settings/vpnform.js configLines), in which a secret the person typed is a line that is exactly "<key>=": that
 * line gets the field's text, trimmed of the spaces around it as configLines trims a value, or goes away when nothing
 * but spaces was typed. key[i]: "password" | "psk" | "key-password" (net/actions.c secret_key), each at most once and
 * each with its line; any other name is refused, and so is a line "<key>=" with no field for it. */
int secuse_vpn_config(char *out, size_t cap, const char *head, const char *lines, const char *const *key, const char *const *val, const size_t *val_n, int n);
/* lord-vault's keyring requests, as sdk/vault.js keyring.set / .get sent them */
int secuse_kr_set(char *out, size_t cap, const char *owner, const char *service, const char *account, const char *label, const char *secret, size_t secret_n);
int secuse_kr_get(char *out, size_t cap, const char *owner, const char *service, const char *account);
/* {"op":"reveal","v":"main","id":"<entry>","k":"password","i":0}: a Passwords entry's password (id: lord-vault's, hex) */
int secuse_entry_reveal(char *out, size_t cap, const char *entry);
/* {"op":"save","v":"main","entry":<entry>}: a login offered to Passwords (sdk/loginmodel.js loginEntry). `entry` is
 * the entry JavaScript built with its password field EMPTY, exactly {"k":"password","t":"hidden","v":""}, once: that
 * value is the kept password's. Anything else is refused. */
int secuse_entry_save(char *out, size_t cap, const char *entry, size_t entry_n, const char *pass, size_t pass_n);
/* A stream's address with its user and password, percent-encoded as sdk/streammodel.js withCredentials does
 * (encodeURIComponent): scheme://user[:password]@rest. url: the address without credentials (a lower-case scheme and
 * "://"; credentials already in it are refused). user may be empty only when there is a password. */
int secuse_stream_url(char *out, size_t cap, const char *url, const char *user, const char *pass, size_t pass_n);

/* What a stream's kept password is for: its scheme and host part, lower case ("rtsp://cam.example:554"), as sdk/
 * streammodel.js hostKey names the keyring's service without its "stream:". url: without credentials. → its length, -1 */
int secuse_stream_target(char *out, size_t cap, const char *url);

#endif
