/* cloud_pure.h — the parts of Cloud (docs/CLOUD.md) that touch no socket, process or file: the closed table of rc
 * methods and the HTTP request built for one, argument and path checks, the provider table, the website table,
 * reading `rclone authorize`'s output, the VFS cache metadata, the per-file status and the eviction choice.
 * Everything here is tested by tests/cloud_test.c. */
#ifndef LORD_CLOUD_PURE_H
#define LORD_CLOUD_PURE_H

#include <stddef.h>

/* the binary of the lordos-rclone package; Connect to Server uses it too (lan/rconnect.c) */
#define CLOUD_RCLONE "/usr/lib/lordos/rclone/rclone"
/* firewall app desktop:lordos-cloud, scope app-lordos-lordos-cloud.scope (reserved: sec/cgroup.h app_scope_reserved) */
#define CLOUD_SCOPE "lordos-cloud"

/* ---- the closed rc method table (4.2) ----
 * A method is named by this enum only; its path comes from a fixed table. Nothing takes a method name as text, so
 * core/command, config/dump, config/show, options/set, every rc/ method and every operations/ method outside this list can't be sent. */
typedef enum {
    RCM_VERSION,        /* core/version */
    RCM_PROVIDERS,      /* config/providers */
    RCM_CREATE,         /* config/create */
    RCM_UPDATE,         /* config/update */
    RCM_DELETE,         /* config/delete */
    RCM_GET,            /* config/get: one remote, to write a refreshed token back to the keyring */
    RCM_MOUNT,          /* mount/mount */
    RCM_UNMOUNT,        /* mount/unmount */
    RCM_LISTMOUNTS,     /* mount/listmounts */
    RCM_ABOUT,          /* operations/about */
    RCM_PUBLICLINK,     /* operations/publiclink */
    RCM_FSINFO,         /* operations/fsinfo: whether the provider has public links */
    RCM_STATS,          /* core/stats */
    RCM_TRANSFERRED,    /* core/transferred: the last changes */
    RCM_BWLIMIT,        /* core/bwlimit */
    RCM_VFS_STATS,      /* vfs/stats */
    RCM_VFS_QUEUE,      /* vfs/queue */
    RCM_VFS_EXPIRY,     /* vfs/queue-set-expiry: Pause holds uploads back */
    RCM_VFS_REFRESH,    /* vfs/refresh */
    RCM_VFS_FORGET,     /* vfs/forget */
    RCM_QUIT,           /* core/quit */
    RCM_CLEANUP,        /* operations/cleanup: Empty Trash (17.2) */
    RCM_SIZE,           /* operations/size, as an _async job: Measure (17.2) */
    RCM_JOB_STATUS,     /* job/status of those two */
    RCM_JOB_STOP,       /* job/stop: cancel a Measure */
    RCM_LIST,           /* operations/list of an account's top folder only: a new account is checked before it counts */
    RCM_STAT,           /* operations/stat of one file about to go up: the conflict rule (7.2) */
    RCM_COPYFILE,       /* operations/copyfile, inside one account: the cloud's version kept before ours replaces it (7.2); and between the folder
                         * that lord-server has for a vault on its way and its one object of an account (cloud_object.h) */
    RCM_FSCACHE_CLEAR,  /* fscache/clear: FTP and SMB keep a dead connection after the server restarts (B18) */
    RCM_VFS_POLL,       /* vfs/poll-interval: a paused mount stops asking the provider for its changes (#194) */
    RCM_HASHSUMFILE,    /* operations/hashsumfile with download, of one file of an encrypted folder being opened: its key
                         * decrypts it, or the folder isn't added (#265 phase 2); reads only */
    RCM_COUNT
} RcMethod;

const char *rc_method_path(int m);   /* NULL outside the table */

/* "POST /<path> HTTP/1.0" with Basic auth and a JSON body of blen bytes: the header only, into out. Bytes, or -1 (no
 * such method, the auth isn't base64, or it doesn't fit). */
int  rc_build_header(char *out, size_t cap, int m, const char *auth_b64, size_t blen);
/* One whole answer (HTTP/1.0 or 1.1, Content-Length, chunked or to the end): status and body, decoded in place.
 * 0, or -1 if it isn't HTTP. */
int  rc_parse_response(char *buf, size_t len, int *status, char **body, size_t *blen);
void cloud_b64(const unsigned char *in, size_t n, char *out);   /* out: 4 * ((n + 2) / 3) + 1 */

/* ---- names and paths ---- */
#define CLOUD_NAME_MAX 64           /* bytes of an account's name: its folder in ~/Cloud */
#define CLOUD_REL_MAX 1024
#define CLOUD_VALUE_MAX 2048
int  cloud_name_ok(const char *name);        /* a folder name: no '/', no leading '.', no control characters, UTF-8 */
int  cloud_rel_ok(const char *rel);          /* inside an account: "" (its top), no '/' at either end, no "." or ".." part, no "//" */
/* path = <root>/<name>[/<rel>], root being ~/Cloud: 0 and the two parts, -1 otherwise */
int  cloud_split(const char *root, const char *path, char *name, size_t nn, char *rel, size_t rn);
int  cloud_key_ok(const char *key);          /* an rclone option name: [a-z0-9_], 1 to 64 */
int  cloud_value_ok(const char *v);
void cloud_session_summary(const char *trust, const char *cookies, char *out, size_t n);   /* lengths and names only */          /* a field's value: no control characters, at most CLOUD_VALUE_MAX */
int  cloud_kept(const char *const *kept, int n, const char *rel);   /* rel is a kept folder or file, or inside one */
/* #206: b bytes of rel added to per[i] of each kept entry that holds it (entries may overlap: each gets its own total).
 * 1 if any did. Settings → Cloud's "Kept on this computer" shows per[i] for each row: the FUSE mount can't say it */
int  cloud_kept_tally(const char *const *kept, int n, const char *rel, long long b, long long *per);
/* #71: a folder still coming down as a whole: rel is inside a kept entry whose files aren't all here yet (busy[i]), or
 * holds one. Its glyph stays "coming down" between one file and the next instead of flipping to kept. */
int  cloud_kept_busy(const char *const *kept, const unsigned char *busy, int n, const char *rel);
/* #185: what Keep on This Computer couldn't read through the mount although the provider answers (OneDrive's Personal
 * Vault refuses every listing: "ObjectHandle is Invalid"). Until 0.8.8.10 the keeper's pass stopped at such a folder
 * every time (#85's rule for a provider that doesn't answer), so what came after it in the walk never came down and
 * the kept entry stayed "coming down" for good: every folder of the account kept the blue arrow. Now the failed path
 * is set aside for CLOUD_FAILS_RETRY_S: the next pass goes around it, it shows as an error, and it is tried again
 * after that. At most CLOUD_FAILS_MAX per account; the strings are the set's own (cloud_fails_clear frees them). */
#define CLOUD_FAILS_MAX 32
#define CLOUD_FAILS_RETRY_S 3600
typedef struct { char *rel[CLOUD_FAILS_MAX]; long long at[CLOUD_FAILS_MAX]; int n; } CloudFails;
/* 1 added, 0 already there (its time is kept: the hour counts from the first failure), -1 full or no memory */
int  cloud_fails_add(CloudFails *f, const char *rel, long long now);
/* rel is a failed path or inside one, failed less than CLOUD_FAILS_RETRY_S ago */
int  cloud_fails_has(const CloudFails *f, const char *rel, long long now);
void cloud_fails_expire(CloudFails *f, long long now);       /* drops what is due to be tried again */
void cloud_fails_clear(CloudFails *f);
/* #183: the account a failed rc call was about: its body starts {"fs":"<id>:" (every per-account call lord-server
 * makes). 1 and the id ("c" and 8 hex digits), else 0 */
int  cloud_body_account(const char *body, char *id, size_t n);

/* ---- providers (6.1) ---- */
typedef struct {
    const char *kind;       /* ours: what JS names */
    const char *type;       /* rclone's backend */
    const char *label;      /* rclone's name for it (or ours for a variant), plain text in the provider list only */
    const char *group;      /* oauth | server | object | crypt */
    const char *hint;
    const char *preset;     /* fixed parameters, JSON object members ("\"vendor\":\"nextcloud\""), or NULL */
    const char *hidden;     /* fields the preset sets, comma separated, not shown */
    const char *website;    /* the provider's page, or NULL */
    const char *webfield;   /* or the account's own address in this field, only if https */
    int variant;            /* ours: a preset on rclone's backend `type` (Nextcloud on WebDAV), not one of rclone's own */
} CloudKind;
int              cloud_kind_count(void);
const CloudKind *cloud_kind_at(int i);
const CloudKind *cloud_kind(const char *kind);
int              cloud_field_hidden(const CloudKind *k, const char *field);
int              cloud_excluded(const char *name);      /* a backend that isn't a storage of its own (alias, union…) */
/* oauth (rclone's token, client_id and client_secret options), object (keys, endpoint, bucket), crypt, else server */
const char      *cloud_derive_group(const char *name, const char *const *opts, int n);
int              cloud_internal_question(const char *opt);
/* an rclone option JS may never set (4.2): it runs a program, reads or writes a local file, folder or socket, reaches the
 * environment or another program's credentials, or is one of rclone's config_ internals; and every type that isn't plain
 * data (a list given to a shell, …) is refused unless known. type: rclone's Type ("string", "bool", …), NULL unknown. */
int              cloud_option_refused(const char *name, const char *type);
/* rclone's words when an account didn't work → cloud.authFailed | cloud.unreachable | cloud.badAddress | NULL (other) */
const char      *cloud_failure_code(const char *msg);
/* #85: an account whose provider doesn't answer now (err is the account's cloud.* code): nothing walks its folder */
int              cloud_err_offline(const char *err);
/* #85: what a call through the mount failed with (errno) means the provider didn't answer (rclone's "IO error": EIO, or a
 * time out), not that the file is gone: the keeper stops its pass there instead of waiting on every folder */
int              cloud_mount_gave_up(int err);
/* a message fit for Get Info: HTML tags dropped, white space collapsed, cut at a character boundary to fit n (≤ n-1 bytes) */
void             cloud_clean_text(const char *in, char *out, size_t n);
/* #244: a file being moved, as the Cloud menu shows it: the last part of rel, with control characters, bidi controls and
 * broken UTF-8 dropped, cut at a character boundary to fit n (<= n-1 bytes); "" when nothing printable is left */
void             cloud_moving_name(const char *rel, char *out, size_t n);
/* #244: rclone's percentage as a whole 0..100; light (the state compared to decide a push) rounds down to steps of 5, so a
 * file moving slowly doesn't push the state more than its 20 steps */
int              cloud_moving_pct(double pct, int light);
#define CLOUD_MOVING_MAX 4            /* files per account in the state's "moving" list */
#define CLOUD_MOVING_NAME 128         /* bytes of each name, the NUL included */
/* the conflict rule (7.2): did the object in the cloud change since this copy came down? fingerprint as kept in vfsMeta,
 * the object now (size, modtime in seconds or < 0 unknown, its hashes). 1 changed, 0 the same, -1 can't tell */
int              cloud_remote_changed(const char *fingerprint, long long size, double mtime, const char *const *hashes, int nh, int precision_s);
/* "dir/name (cloud copy).ext", n > 1 adds " n" before the extension: 0, -1 too long */
/* the server an account talks to, for the state (not a secret there): host into h, the port returned, 0 when none
 * (an OAuth provider, or S3 on the provider's own endpoint). host/port/url/endpoint/tls as the account's fields */
int              cloud_server_of(const char *type, const char *host, const char *port, const char *url, const char *endpoint,
                                 const char *tls, char *h, size_t hn);
int              cloud_conflict_name(const char *rel, int n, char *out, size_t cap);   /* config/create's questions LordOS answers itself */
/* a question's state as JS sees it, "<account id>:<rclone's state>": 0 and both parts */
int              cloud_answer_state(const char *s, char *id, size_t n, const char **state);
/* the page of an account: 1 and out, 0 none. field: the value of k->webfield (NULL if none). */
int  cloud_site_url(const CloudKind *k, const char *field, char *out, size_t n);
int  cloud_url_ok(const char *url);          /* https://, printable ASCII without quotes, spaces or backslashes, at most 4096 (presigned links) */

/* ---- signing in (6.2): rclone authorize <type> --auth-no-open-browser ---- */
/* a line of its log: 1 and the address (http://127.0.0.1:53682/auth?state=…, nothing else accepted) */
int  cloud_auth_url(const char *line, char *url, size_t n);
/* its stdout: 1 and the token (one JSON object). Started with a config blob ("{}" in base64) as its second argument,
 * rclone prints every option the sign-in set (configmap.Simple.Encode: base64 of a JSON object), not the token alone:
 * pCloud's API host for the account's region (eapi.pcloud.com in Europe), which only comes back with the redirect.
 * Those options go into opts as JSON members after the token (",\"hostname\":\"…\"", "" when none); a client's id
 * or secret and any option refused by name (cloud_option_refused) are left out. */
int  cloud_auth_token(const char *out, char *tok, size_t n, char *opts, size_t on);
/* config/create's next question asked non-interactively: what to answer (the default, except these) */
const char *cloud_default_answer(const char *option, const char *def);
/* #87: a choice rclone offers that may not work, the drive of a browser sign-in (OneDrive's config_driveid lists every
 * drive /me/drives gives, a stale one sometimes first, and the account's own drive last). When the next step fails and
 * rclone's state machine goes back (its ConfigError), the choice is made again with one not tried yet. One run of
 * answer_states keeps one CloudChoices (zeroed). */
#define CLOUD_CHOICES_MAX 8
#define CLOUD_CHOICE_RETRIES 4
typedef struct {
    char name[64];                  /* the question whose choices are tried */
    int n;                          /* how many it offers (at most CLOUD_CHOICES_MAX count) */
    char tried[CLOUD_CHOICES_MAX][256];
    int ntried;
    int last;                       /* the last answer given was this question's */
    int retries;
} CloudChoices;
/* the answer to give: ans (the default, cloud_default_answer's) unless the question was asked again after a failure, then
 * the first example not tried yet. ex: the question's example values, nex of them. */
const char *cloud_choose(CloudChoices *c, const char *name, const char *ans, const char *const *ex, int nex);
/* rclone answered an error that goes back to a state: 1 to go there again (another choice remains), 0 to give up */
int         cloud_choice_retry(CloudChoices *c);
/* rclone's words when a sign-in worked but the account has no drive LordOS can use (OneDrive: none listed, or none that
 * opens): cloud.signinNoDrive instead of cloud.signinFailed */
int         cloud_no_drive_msg(const char *msg);

/* ---- options ---- */
#define CLOUD_BW_MAX (10L * 1024 * 1024)        /* KiB/s */
int  cloud_bw_rate(long up_kib, long down_kib, char *out, size_t n);   /* core/bwlimit's rate ("off", "512Ki:off"): 0, -1 out of range */
/* '1d' | '7d' | '30d' | 'never' → publiclink's expire ("" for never) and its seconds (0); -1 anything else */
int  cloud_expire(const char *e, char *arg, size_t n, long long *secs);

/* ---- browsing (7.3) ----
 * rclone's VFS lists a folder from the provider when it is first read and again on the first read after its directory
 * cache expires; that listing holds the reader (Files) for the whole round trip. The mounts keep listings an hour
 * (CLOUD_DIR_CACHE_S) and stay current otherwise: the provider's change notifications polled every minute where rclone
 * has them (ChangeNotify), elsewhere a folder Files shows listed again in the background once it is 5 minutes old, kept
 * folders by the keeper. */
#define CLOUD_DIR_CACHE_S 3600
#define CLOUD_POLL_S 60
#define CLOUD_STALE_S 300             /* a folder shown, on a provider without change notifications, listed again after this */
#define CLOUD_TREE_POLL_S 1800        /* kept folders listed whole again, on a provider with change notifications */
#define CLOUD_AHEAD_MAX 24            /* subfolders of a folder shown listed ahead, at most */
/* mount/mount's "vfsOpt" and "mountOpt" members (a leading comma, no braces around them): 0, -1 doesn't fit */
int  cloud_mount_opts(char *out, size_t n);
/* the folders listed in this run of an account's mount: when, by a 64-bit key of account, mount and folder */
#define CLOUD_SEEN_MAX 2048
typedef struct { unsigned long long key; long long at; } CloudSeenItem;
typedef struct { CloudSeenItem it[CLOUD_SEEN_MAX]; int n; } CloudSeen;
unsigned long long cloud_seen_key(const char *id, unsigned gen, const char *rel);
long long cloud_seen_at(const CloudSeen *s, unsigned long long key);      /* ms, -1 never */
void cloud_seen_put(CloudSeen *s, unsigned long long key, long long now); /* full: the oldest goes */
/* a folder Files shows: 1 list it again in the background now. seen: when it was last listed (ms, -1 never: it was just
 * listed by Files itself), polls: the provider sends changes, kept: the keeper lists it */
int  cloud_browse_due(long long seen, long long now, int polls, int kept);
/* the same folder asked for by the person (Files' Refresh, GitHub #602): 1 list it now, whatever the provider or the
 * keeper do; at most once every CLOUD_ASK_S. asked: when it was last listed that way (ms, -1 never) */
#define CLOUD_ASK_S 5
#define CLOUD_ASK_MAX 16              /* folders waiting for it at once */
int  cloud_ask_due(long long asked, long long now);

/* ---- files on demand (7.2) ---- */
typedef struct {
    long long size;         /* of the file */
    long long cached;       /* bytes present in the cache (the ranges) */
    long long atime;        /* last use, seconds */
    int dirty;              /* changed here, not uploaded */
    char fingerprint[256];  /* rclone's of the object as it was when it came down: "size[,modtime][,hash]" */
} CloudMeta;
long long cloud_rfc3339(const char *s);       /* seconds since the epoch, -1 */
int  cloud_meta_parse(const char *json, size_t len, CloudMeta *m);   /* a vfsMeta file: 0 */

typedef struct {
    int queued;             /* in vfs/queue */
    int uploading;          /* being sent: core/stats with dstFs */
    double up_pct;
    int downloading;        /* coming down: core/stats with srcFs */
    double down_pct;
    int kept;               /* Keep on This Computer */
    int busy;               /* kept, and the keeper's pass over its kept entry hasn't read it all yet (#71) */
    int error;              /* the last transfer of it failed */
    int unread;             /* its record doesn't read: CLOUD_UNREAD_* */
} CloudLive;
/* rclone's record of a cached file (vfsMeta) that doesn't read: just now, as one being written looks (a change not uploaded),
 * or for a while: nobody will finish it, and whether its changes went up can't be told */
enum { CLOUD_UNREAD_NOW = 1, CLOUD_UNREAD_STUCK = 2 };
int cloud_unread(long long mtime, long long now);
/* "cloud" | "down" | "here" | "kept" | "up" | "error"; pct (when it's a transfer or a kept file still coming) or -1 */
const char *cloud_file_status(const CloudMeta *m, const CloudLive *l, double *pct);

enum { CE_OK = 0, CE_OPEN, CE_PENDING, CE_KEPT, CE_UNREAD };
typedef struct {
    long long bytes, atime;
    int open, dirty, queued, kept, unread;       /* unread: CLOUD_UNREAD_* */
} CloudCand;
int  cloud_evict_why(const CloudCand *c);                   /* CE_*: only CE_OK may go */
const char *cloud_skip_name(int why);                      /* "open" | "pending" | "kept" */
/* the automatic pass: the least recently used that may go, oldest first, until need bytes; their indexes in pick */
int  cloud_evict_lru(const CloudCand *c, int n, long long need, int *pick);

/* #408: an account used "Only in the cloud" keeps nothing here by itself: a file that went up through the mount (a copy
 * made in Files) is freed once its upload has fully ended, as Free Up Space would. Each one rclone reported uploaded
 * (core/transferred, no error) waits in a list until it is clean (not kept, not changed again, not in vfs/queue, not
 * being sent, not open); then the cloud is asked for it and only an object of the same size lets the copy go.
 * UF_WAIT look again later, UF_CHECK ask the cloud, UF_DROP leave the list (kept, nothing cached, or given up). */
enum { UF_WAIT = 0, UF_CHECK, UF_DROP };
#define CLOUD_UPFREE_GIVEUP_S 3600   /* a file still not clean an hour after its upload stays (Free Up Space frees it) */
int  cloud_upfree_step(int have_meta, const CloudCand *c, int sending, long long age_s);
/* the cloud's answer: 1 when the copy may go (the object is there with the size the cached copy has, and nothing
 * changed it here meanwhile) */
int  cloud_upfree_verified(long long remote_size, long long meta_size, long long data_size, int dirty);

/* ---- on and off ----
 * An account turned off ("Desactivada") is not given to rclone at all: not configured, not mounted, no token check, no
 * sign-in asked, nothing in Files or the menu bar. Its record (accounts.json, rclone.conf) and its secrets in the keyring
 * stay as they were, so turning it on mounts it again without a new sign-in. */
enum { CS_NOTHING, CS_ON, CS_OFF, CS_BUSY, CS_WAIT };   /* what cloud_switch decides */
enum { CS_ASK, CS_WAIT_IDLE, CS_FORCE };                /* how an account is turned off while it is busy */
/* busy: files open in its folder, changes waiting to go up, or transfers running */
int  cloud_busy(int queued, int open, int moving);
/* disabled: it is off; waiting: it turns off once it isn't busy. on: what the person asked. */
int  cloud_switch(int disabled, int waiting, int on, int how, int busy);
/* a waiting account turns off now */
int  cloud_off_due(int waiting, int busy);
/* The reason an account turned itself off (what accounts.json keeps, JS words it), or NULL: an account of rclone's
 * iclouddrive backend that needs a new sign-in (err cloud.signInAgain) before its first mount of this session
 * (starting): rclone asks for a new code after each restart (rclone issues 9966 and 9658), so it waits, off, for the
 * person instead of asking at every start. */
#define CLOUD_OFF_SIGNIN "signinAtStart"
/* an encrypted folder turned off with the account it is in (it comes back on with it) */
#define CLOUD_OFF_PARENT "parentOff"
const char *cloud_auto_off(const char *type, const char *err, int starting);
/* a reason read back from accounts.json: one of ours, else "" */
const char *cloud_off_reason(const char *saved);

/* ---- Pause (#194) ----
 * A paused account sends nothing to its provider by itself: no listing to check it still answers, no quota, no
 * background listing of the folders Files shows, no keeper, its mount's change polling off (vfs/poll-interval 0), and
 * no mount. An account paused by the person (Pause, Pause All: own) is not mounted at all until it is resumed; one
 * paused only by the battery (any) keeps its first mount, but one that failed (failed: its error) isn't tried again
 * every 30 seconds. Only what the person does reaches the provider: opening a file not on this computer, Measure, Empty
 * Trash. 1: bring_up may run. */
int  cloud_bring_up_ok(int own_pause, int any_pause, int failed);
/* An upload already running when the account is paused (QA 0.8.9.6.2, BUG-C): rclone has no rc call that stops a VFS
 * upload, and vfs/queue-set-expiry doesn't touch one that started. Its own way is a write to the file through the mount
 * (the VFS cancels the upload in progress, and the closed file goes back in the queue, where Pause holds it): lord-server
 * rewrites the file's first byte with itself. 1: stop it now (held, uploading, and not already stopped in the last
 * CLOUD_CANCEL_AGAIN_MS: last_ms 0 never was). */
#define CLOUD_CANCEL_AGAIN_MS 30000
int  cloud_cancel_due(int held, int uploading, long long last_ms, long long now_ms);
/* the mount's change polling, as vfs/poll-interval's body: off for a paused account. 0, -1 doesn't fit */
int  cloud_poll_body(const char *id, int off, char *out, size_t n);

/* ---- Encrypted folders (docs/design/CLOUD-ENCRYPTION.md, #265) ----
 * An encrypted folder is an account of kind "crypt" whose remote is "<parent id>:<folder>" (rclone's crypt backend over
 * one of this person's accounts). LordOS makes its key, refuses the options that would weaken it (cloud_option_refused)
 * and writes the recovery kit; rclone does the encryption, in the format plain rclone reads anywhere. */
#define CLOUD_CRYPT_MAGIC "RCLONE\0\0"          /* the first 8 bytes of every file rclone crypt wrote */
#define CLOUD_CRYPT_PASS_MIN 12                    /* characters of a person's own passphrase */
#define CLOUD_CRYPT_PASS_MAX 256                   /* bytes */
#define CLOUD_KIT_MAX 16384                        /* bytes of a recovery kit */
/* bytes in Crockford base32 (0-9, A-Z without I L O U), in groups of 4 joined by '-': 32 bytes give 52 characters in 13
 * groups. 0, or -1 when out (n bytes) doesn't fit */
int  cloud_crypt_key_text(const unsigned char *bytes, size_t nb, char *out, size_t n);
/* rclone crypt's name options: names standard | obfuscate | off; encoding base32 | base64 | base32768 */
int  cloud_crypt_names_ok(const char *names);
int  cloud_crypt_encoding_ok(const char *enc);
/* the encoding LordOS suggests for a provider (rclone's backend type): base64 where names are case-sensitive (object
 * storage, WebDAV, SFTP, FTP), base32768 where the limit counts UTF-16 characters (OneDrive, Box), else base32 */
const char *cloud_crypt_encoding_for(const char *type);
/* an encrypted name's length in bytes for a plain name of n bytes (PKCS#7 to 16-byte blocks, then the encoding; base32768
 * counts 3 UTF-8 bytes per character), and the longest plain name that fits in limit bytes */
size_t cloud_crypt_name_len(const char *enc, size_t n);
size_t cloud_crypt_name_max(const char *enc, size_t limit);
/* a person's own passphrase: CLOUD_CRYPT_PASS_MIN characters or more, at most CLOUD_CRYPT_PASS_MAX bytes, valid UTF-8,
 * no control characters */
int  cloud_crypt_pass_ok(const char *p);
/* the first bytes of a file are rclone crypt's header */
int  cloud_crypt_magic_ok(const unsigned char *b, size_t n);
/* what a folder chosen for an encrypted folder holds, from a look at it: entries (0: empty or missing), regular files
 * read, of them with rclone's header → CLOUD_CRYPT_NEW (nothing in it), CLOUD_CRYPT_EXISTING (every file read is rclone
 * crypt's, at least one), CLOUD_CRYPT_PLAIN (anything else: ordinary files, or folders with no file to tell) */
enum { CLOUD_CRYPT_NEW = 0, CLOUD_CRYPT_EXISTING = 1, CLOUD_CRYPT_PLAIN = 2 };
int  cloud_crypt_classify(int entries, int files, int magic);
/* "<id>:<folder>" → the id (an account id: "c" and 8 hex digits) and the folder (cloud_rel_ok, not empty). 0 ok */
int  cloud_crypt_remote(const char *remote, char *id, size_t idn, char *folder, size_t fn);
/* The recovery kit's text (docs/design/CLOUD-ENCRYPTION.md 4.4). labels: the person's language, JSON object of short
 * texts (title, made, warning, stored, names, password, salt, plain, conf, reveal, keep; each at most 600 bytes, no control
 * characters, else the English one); values from lord-server. pass/salt: the plain forms (only when LordOS has them),
 * opass/osalt: rclone's obscured ones (an existing folder's keyring item), either may be NULL. Returns malloc'd text, or
 * NULL. Only remote, filename_encryption, directory_name_encryption, filename_encoding and the passwords are ever
 * written: never a refused option, never the parent account's secrets. */
typedef struct {
    const char *name, *parent, *folder, *provider, *names, *encoding, *made_on, *date;
    const char *pass, *salt, *opass, *osalt;
    const char *kind;           /* the parent account's kind (ours), for the import's "LordOS-Kit: 1; provider: <kind>" line */
} CloudKit;
char *cloud_kit_text(const CloudKit *k, const char *labels_json);
/* lord.cloud's encrypted-folder calls (cryptDraft, exportKit, addCrypt, remove with its encrypted folders) are the
 * person's own: while Hands is injecting an agent's input lord-server refuses them itself, besides the React tree's
 * handsDeny and hands_native_guard (security review of #265). The error code, or NULL to go on. */
const char *cloud_person_gate(int hands_injecting);

/* Phase 2: a recovery kit read back (Import Encrypted Folder…). The exact format cloud_kit_text writes, read strictly
 * and never run: at most CLOUD_KIT_MAX bytes of UTF-8 text without NUL or control characters, lines ending in LF or
 * CRLF (a lone CR is refused), the first line "LordOS Cloud — …". Only three kinds of line mean something: the one
 * "  rclone config create lordos-crypt crypt <words> --obscure" command (single-quoted words or bare words of
 * [A-Za-z0-9_=:./-] only; anything a shell would read as more than a word is refused, never interpreted), the one
 * "[lordos-crypt]" section up to a blank line (only type, remote, filename_encryption, directory_name_encryption,
 * filename_encoding, password and password2, each once) and "LordOS-Kit: 1; provider: <kind>". Every other line is
 * prose in some language and ignored, except that any other "[section]" or "  rclone" line refuses the kit. remote is
 * "provider:<folder>" with a folder cloud_rel_ok, not ending in white space; the options are crypt's closed values and
 * agree with each other and between the two forms. 0 and *o filled, or -1 and *err a cloud.* code. */
typedef struct {
    char name[CLOUD_NAME_MAX + 1];             /* the folder's name in Files, from the first line, or "" */
    char folder[CLOUD_REL_MAX + 1], names[12], enc[12], kind[24];
    char pass[CLOUD_CRYPT_PASS_MAX + 1], salt[CLOUD_CRYPT_PASS_MAX + 1];   /* plain, from the command (pass "" if none) */
    char opass[1025], osalt[1025];             /* obscured, from the section ("" if none) */
} CloudKitParsed;
int  cloud_kit_parse(const char *text, size_t n, CloudKitParsed *o, const char **err);
void cloud_kit_wipe(CloudKitParsed *o);

/* On battery (#297), read from a power_supply folder (/sys/class/power_supply, or a test tree): a battery of the
 * computer discharges and nothing powers it. A wireless mouse's or keyboard's battery (scope Device) is not the
 * computer's. A computer battery that charges or is full says power is there, even when the charger's own "online" is
 * stale (some firmware reports the AC adapter late after a resume from sleep). 1: on battery. */
int cloud_power_on_battery(const char *dir);
/* Why an account is paused (#297), for the state the menu and Settings show: "self" (its own Pause), "all" (Pause
 * All), "battery" (Pause on battery, while on battery), or "" (not paused). */
const char *cloud_pause_reason(int own, int all, int batt_opt, int on_batt);

#endif
