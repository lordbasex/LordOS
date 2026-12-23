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
/* {"f":{"holder":"Titular",…},"c":{"cards":"Tarjetas",…}}: kept in the file if it has none. */
int  kmap_names(KdbxDoc *d, const char *json);

/* Whether two sets of items are the same: every item, field, date, tag, attachment (its contents, through get),
 * version, category and setting. where: the title of the item that differs, or what does. A 2FA secret and the
 * otpauth:// address that says the same are the same. */
typedef const uint8_t *(*KmapGet)(void *ctx, const VAtt *a, size_t *len, void **drop);      /* drop: sm_free it after */
int  kmap_same(const VModel *a, KmapGet ga, void *ca, const VModel *b, KmapGet gb, void *cb, char *where, size_t n);

/* ---- merging ---- */

/* What each group and entry was when the two versions were last the same: its UUID and a hash of what matters in it (not
 * the order, nor the empty things and access times other programs change on every save). */
typedef struct { uint8_t id[16], h[16]; int group; } KSnapItem;
typedef struct { KSnapItem *v; int n; } KSnap;
int  ksnap_take(KSnap *s, const KdbxDoc *d);
void ksnap_free(KSnap *s);
char *ksnap_text(const KSnap *s);                       /* base64, in smem, to keep with changes that wait */
int  ksnap_parse(KSnap *s, const char *text);

enum { KC_BOTH = 1, KC_DELETED_THERE, KC_DELETED_HERE };
typedef struct { uint8_t id[16]; int kind, mine; } KConflict;    /* mine: the version left as the current one is ours */
typedef struct { KConflict *v; int n; int added, changed, deleted, back; } KMerge;    /* how many entries came from theirs; back: ours that theirs had written over without seeing them */
/* Puts into theirs what changed in ours since base (NULL: unknown, every difference is taken as changed on both sides).
 * When both changed the same entry, the newest stays as current and the other goes to its history: a conflict, nothing
 * is lost. 0, or -1 without memory (theirs is then to be thrown away). */
int  kmap_merge(KdbxDoc *theirs, const KdbxDoc *ours, const KSnap *base, int64_t now, KMerge *out);
/* 1: theirs was written over a version of ours it hadn't seen, so ours has to be put into it even with nothing pending. -1: no memory */
int  kmap_stale(const KdbxDoc *theirs, const KdbxDoc *ours, const KSnap *base);
void kmerge_free(KMerge *m);
/* The person chose the other version: the newest of the entry's history becomes current, and the current one goes there. */
int  kmap_swap(KdbxDoc *d, const uint8_t id[16], int64_t now);

#endif
