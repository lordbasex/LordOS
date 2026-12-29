/* kdbxmap.h — Passwords' items in a KeePass document, and back (docs/PASSWORDS-KDBX.md, section 3), and merging two
 * versions of the same file (section 7).
 *
 * The document is the truth. kmap_load makes Passwords' view of it; kmap_store writes back only what differs between the
 * view and the items given, so what another program put there and we don't know stays where it is.
 *
 * What KeePass has no place for goes in custom data: LordOS_Item (which attribute is which field, its type and label;
 * never a value), LordOS_Category (of a group), LordOS_Settings, LordOS_Tags and LordOS_Names (the names given to
 * attributes and groups, in the person's language, when the file was made). */
#ifndef LORD_VAULT_KDBXMAP_H
#define LORD_VAULT_KDBXMAP_H

#include "kdbxw.h"
#include "vmodel.h"

/* An attachment of the view: VAtt.nonce says where its contents are (kmap_bin); its id comes from the item, the name and
 * the contents, so it is the same each time the file is read. */
int  kmap_bin(const VAtt *a);
void kmap_set_bin(VAtt *a, const char *entry_id, const uint8_t *data, size_t len, int bin);

/* m is made anew. 0, or -1 without memory. */
int  kmap_load(VModel *m, const KdbxDoc *d);
/* The items of m in the document. Mail's keys (VEntry.mailkey) are left out: they are kept elsewhere. 0, or -1: the
 * document may be half changed and must not be saved. */
int  kmap_store(KdbxDoc *d, const VModel *m, int64_t now);
/* Before converting a vault: changes the few things a .kdbx has no way to hold (two attachments of one item with the same
 * name, control characters in a name, an item in a category that no longer exists). How many it changed, or -1. */
int  kmap_fit(VModel *m);
/* the same for the name of e's attachment i, among the ones before it */
int  kmap_fit_att(VEntry *e, int i);
/* How a vault looks in the list of several (docs/PASSWORDS-VAULTS.md 4): its name is the file's own (DatabaseName); the colour and the
 * icon go in the settings' JSON, with how many times it was changed here: when two versions are merged, the one changed more times
 * stays. color, icon: "" when it doesn't say. kmap_look_put: the settings with these, in smem, or NULL. */
typedef struct { char color[8], icon[16]; int times; } KLook;
void kmap_look(const char *meta, KLook *l);
char *kmap_look_put(const char *meta, const KLook *l);

/* {"f":{"holder":"Titular",…},"c":{"cards":"Tarjetas",…}}: kept in the file if it has none. */
int  kmap_names(KdbxDoc *d, const char *json);

/* Whether two sets of items are the same: every item, field, date, tag, attachment (its contents, through get),
 * version, category and setting. where: the title of the item that differs, or what does. A 2FA secret and the
 * otpauth:// address that says the same are the same. */
typedef const uint8_t *(*KmapGet)(void *ctx, const VAtt *a, size_t *len, void **drop);      /* drop: sm_free it after */
int  kmap_same(const VModel *a, KmapGet ga, void *ca, const VModel *b, KmapGet gb, void *cb, char *where, size_t n);

/* ---- one item to another vault (vmove.c) ---- */

/* Entries that share a UUID with an earlier one get one of their own, the same each time these bytes are read. 0, or -1 without memory */
int kmap_ids_once(KdbxDoc *d);
/* the file says that this UUID was deleted for good */
int kmap_buried(const KdbxDoc *d, const uint8_t id[16]);
/* How many other entries, not in the Trash, have a field that takes its text from one of these by its UUID ({REF:P@I:…}); by: the first cap of them.
 * *has: how many of these have a {REF:…} themselves. An item that goes to another file has another UUID there, so none of them finds the other. -1: no memory */
int kmap_refs(const KdbxDoc *d, const uint8_t (*id)[16], int n, uint8_t (*by)[16], int cap, int *has);

/* Items id[] of from, whole (their past, attachments, picture, and what another program put in them), into to, as as[]. Each goes in the
 * category it was in: one everybody has, or the person's with the same name; else "general". make: to is the parcel on its way, and
 * the person's categories are made in it. 0; or -1 with to as it was, but for a category it may have got. */
int  kmap_bring(KdbxDoc *to, const KdbxDoc *from, const uint8_t (*id)[16], const uint8_t (*as)[16], int n, int make, int64_t now);
/* What the document has of that item and Passwords' model of it doesn't (a passkey, another program's fields and settings, its picture…),
 * so an .lvault can't hold it: 16 bytes of all of it, zeros if there is nothing, and what kinds of thing. 0, or -1 */
enum { KMAP_PASSKEY = 1, KMAP_FIELDS = 2, KMAP_ICON = 4, KMAP_EXPIRES = 8, KMAP_PAST = 16, KMAP_OTHER = 32 };
int  kmap_rest(const KdbxDoc *d, const uint8_t id[16], uint8_t out[16], unsigned *what);
/* What an item holds, in 16 bytes, with a key; neither its id nor its category. rest: kmap_rest's of its document; NULL: it is in an
 * .lvault, that has nothing else. Two sides of a move know by it that they have the same, all of it. -1: an attachment can't be read */
int  kmap_sum(const uint8_t key[32], const VEntry *e, const uint8_t rest[16], KmapGet get, void *ctx, uint8_t out[16]);

/* ---- merging ---- */

/* What each group and entry was in one version of the file: its UUID, a hash of all it holds (h; not the order, nor the empty
 * things and access times other programs change on every save), another without what a program may drop when it writes the
 * file (l; of a group, its name), where it is (p), and its past (q: how many versions, and a sum of their dates), and when it was put where it is (w). And which version it was: the mark of the last save of LordOS in it;
 * ext: it had changes after that one, another program's (or it never had a mark). mh: the settings, the tags and the names. */
typedef struct { uint8_t id[16], h[16], l[16], p[16], q[8], w[8]; int group; } KSnapItem;
typedef struct { KSnapItem *v; int n; uint8_t mh[3][16]; char rev[17]; int ext; } KSnap;
int  ksnap_take(KSnap *s, const KdbxDoc *d);
void ksnap_free(KSnap *s);
char *ksnap_text(const KSnap *s);                       /* base64, in smem, to keep with changes that wait */
int  ksnap_parse(KSnap *s, const char *text);
/* Before each save: a new mark, at random, in the document's list of marks. */
int  kmap_rev_new(KdbxDoc *d);
int  kmap_rev(const KdbxDoc *d, char rev[17]);          /* the last one; 0: none */
/* 1: this file was made from the version with that mark, or from a later one (rev "": there is none to have seen). */
int  kmap_seen(const KdbxDoc *d, const char *rev);

enum { KC_BOTH = 1, KC_DELETED_THERE, KC_DELETED_HERE };
/* mine: the version left as the current one is ours (-1: it isn't known any more); other: the hash of the other one, in its past */
typedef struct { uint8_t id[16], other[16]; int kind, mine; } KConflict;
/* added, changed, deleted: entries that came so from theirs; back: ours that theirs had written over without seeing them;
 * touched: theirs isn't what it was, so it has to be saved */
typedef struct { KConflict *v; int n; int added, changed, deleted, back, touched; } KMerge;
/* Three versions of one file: puts into theirs what ours has that it doesn't. last: what the file had when ours was read
 * from it or saved in it (NULL: it isn't known); before: the times before that, the newest first. The base is the newest of them
 * that theirs has seen (kmap_seen): the last version both come from.
 *   - What only one side changed since base is that side's.
 *   - Without base, or if both changed it: the version that has the other one in its past is the later one. No clock is asked.
 *   - Neither has the other: a conflict. The later date stays as current, the other goes to its past, and it is told.
 * An entry is always one version whole, never the user of one and the password of the other. Where it is (its group, the bin)
 * goes apart. Nothing goes to the bin or away if the other side was changing it. Nothing that was typed is dropped unless it is
 * in the result or in the entry's past. 0, or -1 without memory (theirs is then to be thrown away). */
int  kmap_merge(KdbxDoc *theirs, const KdbxDoc *ours, const KSnap *last, const KSnap *before, int nbefore, int64_t now, KMerge *out);
/* ours goes into theirs when only the person says that they are of one vault, and they may be wrong: nothing is known of what came before, so nothing is
 * taken away. What ours deleted, or had in the Trash, stays in theirs and is asked (KC_DELETED_HERE), and so is what theirs deleted and ours has; of an item in both, the one that comes from the other,
 * or the newest and asked. */
int kmap_join_said(KdbxDoc *theirs, const KdbxDoc *ours, int64_t now, KMerge *out);
/* Puts into file what another copy of it has (one a sync service left, that the person chose). file is the one that goes on: in
 * what is told, ours is the file's. seen: the versions the file has been, the newest first; the base is one the copy also was. */
int  kmap_join(KdbxDoc *file, const KdbxDoc *copy, const KSnap *seen, int nseen, int64_t now, KMerge *out);
void kmerge_free(KMerge *m);
/* What the person still has to decide, as the file says: how many. sm_free it. */
int  kmap_conflicts(const KdbxDoc *d, KConflict **out);
int  kmap_conflict_done(KdbxDoc *d, const KConflict *c);
int  kmap_conflict_is(const KConflict *a, const KConflict *b);    /* the same question: one item may be asked about against several versions */
/* The person chose the other version (other: which; NULL, the newest of the past): it becomes current, and the current one goes
 * to the past (was, if it isn't NULL: its hash). */
int  kmap_swap(KdbxDoc *d, const uint8_t id[16], const uint8_t *other, int64_t now, uint8_t was[16]);
/* that version as JSON, without what is hidden; in smem */
char *kmap_past(const KdbxDoc *d, const uint8_t id[16], const uint8_t other[16]);

#endif
