/* kdbxw.h — KeePass databases read, changed and written back: KDBX 3.1, 4.0 and 4.1 (docs/PASSWORDS-KDBX.md).
 *
 * Written from the published format, https://keepass.info/help/kb/kdbx.html and its KDBX_XML.xsd. The Passwords
 * vault as a .kdbx is built on it: kdbxmap.h turns the document into items and back, vkdbx.c opens and saves it.
 *
 * The document is the file's own XML tree, not a copy of the parts we know. What another program wrote and this code
 * doesn't understand stays in the tree and is written back: elements, attributes, custom data, header fields. Kept apart
 * from the tree: the attachments, and the header.
 *
 *   - Pure: bytes in, bytes out. No path, descriptor or lock; the caller saves.
 *   - Everything decrypted lives in the secrets arena (smem.h) and is wiped when freed.
 *   - Bounded: kdbxw_max_plain, the reader's own limits on depth, nodes and attachments. What this writes, kdbx.h reads.
 *   - Every write takes a new master seed, IV, KDF salt and inner key, as the format asks.
 *
 * Not kept, because the reader's tree doesn't hold them: XML comments and processing instructions, and white space
 * between elements. An attachment no entry refers to is dropped.
 *
 * A file goes on being of the version it was: programs that read only that one go on reading it. A 4.0 one becomes 4.1 when it gets
 * something that only 4.1 has (an entry that remembers the group it came from), as with KeePass and KeePassXC. A 3.1 one only with
 * kdbxw_to4, which is the person's to ask for. In memory every version is the same tree: 4.x's. */
#ifndef LORD_VAULT_KDBXW_H
#define LORD_VAULT_KDBXW_H

#include <stddef.h>
#include <stdint.h>
#include "kdbx.h"
#include "xmlmini.h"

enum { KDBX_KDF_AES = 0, KDBX_KDF_ARGON2D = 1, KDBX_KDF_ARGON2ID = 2 };
typedef struct { int alg; uint64_t iter, mem_kib; uint32_t lanes; } KdbxKdf;      /* AES-KDF: iter = rounds */

/* What opening found that the caller may have to tell the person (KdbxDoc.notes) */
enum {
    KDBXW_NEWER = 1,        /* a minor version above 4.1: something in it may be lost when it is written back */
    KDBXW_WAS_V3 = 2,       /* a 3.1 file */
    KDBXW_CANT_WRITE = 4,   /* kdbxw_write would refuse it: text or names no strict XML reader takes, or nested too deep */
    KDBXW_LOST_REF = 8,     /* an attachment whose contents aren't in the file or can't be read: it stays, empty. Written
                             * over that file, what was there is gone */
};

/* A key derivation made before it is needed, with its own fresh salt: kdbxw_ready can run in another thread, so that
 * saving doesn't wait for Argon2. It serves one write. In smem (it holds the key). */
typedef struct { int ok; KdbxKdf kdf; uint8_t comp[32], salt[32], tk[32]; } KdbxReady;
/* A file whose key has the answer of a security key in it (kdbx.h): that answer is to its salt. With another salt and the same key it would be a file that
 * nobody opens again, so the salt is kept with the key it goes with, and kdbxw_write refuses ("kept-salt") any other key, or another cost, for it. */
typedef struct { KdbxKdf kdf; uint8_t comp[32], salt[32], tk[32]; } KdbxKept;

typedef struct {
    XNode *root;                        /* <KeePassFile>; protected values in the clear */
    KdbxBin *bins; int nbins;           /* Ref="n" in the tree is an index here */
    KdbxFld *outer; int nouter;
    KdbxFld *inner; int ninner;
    int cipher, gzip;                   /* KDBX_AES256, KDBX_CHACHA20 or KDBX_TWOFISH */
    KdbxKdf kdf;
    uint8_t *kdfx; size_t kdfxlen;      /* the KDF dictionary's items this code doesn't set, as they came */
    int major, minor;                   /* of the file opened; 3 or 4 is what it is written as */
    unsigned notes;
    uint8_t *tk;                        /* smem: what the KDF gave for the file last opened or written */
    KdbxReady *ready;                   /* the caller's, or NULL */
    KdbxKept *kept;                     /* smem, the document's: written with this salt and no other */
} KdbxDoc;

extern size_t kdbxw_max_plain;          /* contents before encrypting, attachments included: 256 MiB */

/* From 3.1 to 4.1, at the next write. */
void kdbxw_to4(KdbxDoc *d);
/* An empty database with its root group. ChaCha20, gzip, Argon2id 64 MiB x 3, 4 lanes until the caller changes them. */
int  kdbxw_new(KdbxDoc *d, const char *name, int64_t now);
/* comp: kdbx_composite. err: kdbx_parse's codes. */
int  kdbxw_open(KdbxDoc *d, const uint8_t *data, size_t len, const uint8_t comp[32], char *err, size_t errn);
void kdbxw_free(KdbxDoc *d);
/* The same for a file that a security key's answer goes into. tk: what its derivation gives (kdbx_key_fits). mix: for a 3.1 one, and then it is never written */
int  kdbxw_open_key(KdbxDoc *d, const uint8_t *data, size_t len, const uint8_t comp[32], const uint8_t tk[32], const uint8_t *mix, char *err, size_t errn);
/* d, just opened with comp from these bytes, is written from now on with the salt it has. -1: it can't be (3.1, no memory, no salt of 32 bytes) */
int  kdbxw_keep_salt(KdbxDoc *d, const uint8_t *data, size_t len, const uint8_t comp[32]);
/* The file, in smem. It runs the KDF. err: "memory", "too-big", "too-deep", "bad-text", "bad-kdf", "random", "corrupt",
 * "old-format": a 3.1 file with what only 4.x can hold (Argon2, public custom data). */
int  kdbxw_write(KdbxDoc *d, const uint8_t comp[32], uint8_t **out, size_t *outlen, char *err, size_t errn);
/* Runs the KDF for the next write. 0, or -1 (ok stays 0). A document with KDF items of its own (kdfx) can't use it. */
int  kdbxw_ready(KdbxReady *r, const KdbxKdf *kdf, const uint8_t comp[32]);
/* Whether these bytes, just made by kdbxw_write from d, open again and hold the same as d. Doesn't run the KDF. */
int  kdbxw_verify(const KdbxDoc *d, const uint8_t *file, size_t n, const uint8_t comp[32], char *err, size_t errn);
/* 1 if both hold the same: every element, attribute, value, attachment and kept header field. where (optional) gets the
 * path of the first difference: element names only, never a value. To check a file just written before trusting it. */
int  kdbxw_equal(const KdbxDoc *a, const KdbxDoc *b, char *where, size_t n);

/* ---- the tree. A setter answers 0, or -1 (no memory, or text XML can't carry) with nothing changed. ---- */

XNode *kdbxw_meta(const KdbxDoc *d);
XNode *kdbxw_top(const KdbxDoc *d);                                     /* the root group */
XNode *kdbxw_find(const KdbxDoc *d, const char *kind, const uint8_t uuid[16]);   /* "Group" or "Entry"; never in a history */
int    kdbxw_uuid(const XNode *n, uint8_t out[16]);                    /* 0, or -1 if it has none */
/* uuid NULL: a random one. The times are now. */
XNode *kdbxw_group_add(XNode *parent, const char *name, const uint8_t uuid[16], int64_t now);
XNode *kdbxw_entry_add(XNode *group, const uint8_t uuid[16], int64_t now);
int    kdbxw_child_set(XNode *n, const char *name, const char *text);  /* a simple child element, such as IconID */

/* Strings ("Title", "UserName", "Password", "URL", "Notes" or any other name). A value with characters XML can't carry is
 * stored protected, whatever prot says. */
const char *kdbxw_str(const XNode *entry, const char *key, int *prot);  /* NULL if there is none. Of several, the first */
const char *kdbxw_str_value(const XNode *string, int *prot);            /* of one <String> */
int    kdbxw_str_set(XNode *entry, const char *key, const char *value, int prot);
int    kdbxw_str_del(XNode *entry, const char *key);                    /* 1 if there was one */
/* Tags of an entry or a group. One holding ';' or ',' is refused: other programs would split it. */
int    kdbxw_tags_set(XNode *n, const char *const *tags, int ntags);
/* A time of Times (CreationTime, ExpiryTime…) or of Meta, in Unix seconds. 0: absent or not understood. */
int64_t kdbxw_time(const XNode *n, const char *name);
int    kdbxw_time_set(XNode *n, const char *name, int64_t t);
/* Custom data of Meta, a group or an entry: the only place where KeePassXC keeps what isn't its own. value NULL: remove. */
const char *kdbxw_custom(const XNode *n, const char *key);
int    kdbxw_custom_set(XNode *n, const char *key, const char *value);

/* Attachments. The same contents are stored once. */
int    kdbxw_attach(KdbxDoc *d, XNode *entry, const char *name, const uint8_t *data, size_t len, int prot);
/* the same in two steps: the contents once, then their name in an entry. -1 on failure */
int    kdbxw_bin(KdbxDoc *d, const uint8_t *data, size_t len, int prot);
/* contents of src that no entry of it uses, as they came in its file: into d, once. -1: no memory */
int    kdbxw_loose_into(KdbxDoc *d, const KdbxDoc *src);
int    kdbxw_attach_bin(KdbxDoc *d, XNode *entry, const char *name, int bin);
int    kdbxw_bin_of(const KdbxDoc *d, const XNode *binary);              /* of a <Binary> of an entry; -1 */
int    kdbxw_detach(XNode *entry, const char *name);
const KdbxBin *kdbxw_attachment(const KdbxDoc *d, const XNode *entry, const char *name);

/* Before changing an entry: keeps it as it is in its history, at most max versions (-1: any number), oldest out first. */
int    kdbxw_history_push(XNode *entry, int max);
/* An empty version of the entry's past, the newest so far, changed at t. */
XNode *kdbxw_history_add(XNode *entry, int64_t t);
/* A copy of a node of src (its history included) as a child of parent, in d, with its attachments. NULL: no memory. */
XNode *kdbxw_copy_into(KdbxDoc *d, XNode *parent, const KdbxDoc *src, const XNode *n);
void   kdbxw_drop(XNode *n);                                            /* out of the tree, leaving no record */
/* To another group, remembering the one it came from. -1 for a group moved into itself, the root group, or groups nested too deep. */
int    kdbxw_move(XNode *n, XNode *group, int64_t now);
/* To the recycle bin, made with this name if there is none. */
int    kdbxw_recycle(KdbxDoc *d, XNode *n, const char *bin_name, int64_t now);
/* For good, leaving in DeletedObjects the record that keeps a merge from bringing it back. */
int    kdbxw_delete(KdbxDoc *d, XNode *n, int64_t now);

/* Public custom data (header field 12): byte strings anyone can read without the key, authenticated once it is open.
 * v NULL: remove. get answers NULL if there is none or its dictionary isn't valid. */
const uint8_t *kdbxw_public(const KdbxDoc *d, const char *name, size_t *len);
/* the same from a file's own bytes, before it is opened (nothing of it is authenticated yet) */
const uint8_t *kdbxw_public_of(const uint8_t *file, size_t n, const char *name, size_t *len);
/* how long its header is, with its end; 0: it has none that can be read */
size_t kdbxw_header_len(const uint8_t *file, size_t n);
/* what its header says its derivation is, before anything is typed: only to say it. 0, or -1 */
int kdbxw_kdf_of(const uint8_t *file, size_t n, KdbxKdf *k);
int    kdbxw_public_set(KdbxDoc *d, const char *name, const uint8_t *v, size_t len);

#endif
