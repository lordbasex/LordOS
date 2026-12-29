/* luks2.h — LordOS's own reader and writer of LUKS2 headers, for safes (docs/ENCRYPTED-DISKS.md).
 *
 * A safe is an ordinary LUKS2 image: `cryptsetup` opens ours and we open its. This library only
 * works on the header: it creates one, reads one, opens a slot (the result is the volume key) and
 * adds or removes slots. It never touches the data area, and it does no path access, no ioctl, no
 * mounting and no process launch: everything goes through an L2Io (a descriptor or callbacks).
 *
 *   0          copy 1 of the header: 4 KiB binary part (magic, sequence number, SHA-256) + JSON
 *   hsize      copy 2, the same with its own magic and salt
 *   2*hsize    key slot areas: the volume key split in 4000 stripes (AF) and encrypted with AES-XTS
 *              under a key derived from the password (Argon2id) or from a strong secret (PBKDF2)
 *   16 MiB     the data (dm-crypt's job, not ours)
 *
 * The profile: one `crypt` segment, aes-xts-plain64, a 512-bit volume key, one PBKDF2 digest.
 * Anything else that is valid LUKS2 is LUKS2_EUNSUP, which is not the same as a wrong password
 * (LUKS2_EBADKEY) or a broken file (LUKS2_EDAMAGED).
 *
 * What the file says is never trusted: sizes, counts, JSON depth, Argon2 memory and total work are
 * bounded before anything is allocated or computed. Derived keys, the stripes and typed text live in
 * the secrets arena (smem.h) or are wiped. */
#ifndef LORD_VAULT_LUKS2_H
#define LORD_VAULT_LUKS2_H

#include <stddef.h>
#include <stdint.h>

#define L2_VK_LEN     64                       /* aes-256-xts: two 256-bit keys */
#define L2_MAX_SLOTS  32                       /* LUKS2's own limit */
#define L2_MAX_TOKENS 32
#define L2_PASS_MAX   1024
#define L2_DATA_OFF   (16u << 20)              /* where the data starts in the files we create */

/* Limits on what a file may ask for (a fuzz build lowers them). */
#ifndef L2_ARGON_KIB_MAX
#define L2_ARGON_KIB_MAX   (1u << 20)          /* 1 GiB */
#endif
#ifndef L2_ARGON_WORK_MAX
#define L2_ARGON_WORK_MAX  (12ull << 20)       /* KiB x passes of one slot: 1 GiB with 12 passes */
#endif
#ifndef L2_ARGON_WORK_OPEN
#define L2_ARGON_WORK_OPEN (40ull << 20)       /* the same for one luks2_open, all its slots together */
#endif
#ifndef L2_PBKDF2_MAX
#define L2_PBKDF2_MAX      20000000u           /* iterations of one slot, or of the digest */
#endif
#ifndef L2_PBKDF2_OPEN
#define L2_PBKDF2_OPEN     40000000ull         /* the same for one luks2_open */
#endif
#ifndef L2_STRIPES
#define L2_STRIPES 4000u                       /* fixed by the format */
#endif
#ifndef L2_STRONG_ITERS
#define L2_STRONG_ITERS 1000u                  /* PBKDF2 where the secret is already strong: the format's minimum, as systemd */
#endif
/* The least a new password slot may use (OWASP's minimum for Argon2id). */
#ifndef L2_NEW_KIB_MIN
#define L2_NEW_KIB_MIN    19456u
#endif
#define L2_NEW_PASSES_MIN 2u

enum {
    LUKS2_OK = 0,
    LUKS2_EIO       = -1,
    LUKS2_ENOTLUKS  = -2,      /* no LUKS header at all */
    LUKS2_EDAMAGED  = -3,      /* there was one, and no copy of it is intact (or the file is cut short) */
    LUKS2_EUNSUP    = -4,      /* valid, but outside the profile: `why` says what */
    LUKS2_EBADKEY   = -5,      /* no slot opens with this. A slot area with changed bytes looks the same */
    LUKS2_ELAST     = -6,      /* it is the last slot that can open the file: not removed */
    LUKS2_ELEFT     = -13,     /* removed: it no longer opens the file. But the disk failed when its old area was being cleared */
    LUKS2_EUNSURE   = -14,     /* the disk failed, and whether the change is on it can't be known. Every slot that isn't the one of the change opens */
    LUKS2_ENOSLOT   = -7,
    LUKS2_EFULL     = -8,      /* no free slot, or no room for it in the header */
    LUKS2_ECONFLICT = -9,      /* the header changed since it was read: load it again */
    LUKS2_EINVAL    = -10,
    LUKS2_ENOMEM    = -11,
};

/* How the file is read and written. read and write move all `len` bytes or fail (0 on success);
 * sync returns once what was written is on the medium. `size` is the size of the file. */
typedef struct {
    void *ctx;
    int (*read)(void *ctx, uint64_t off, void *buf, size_t len);
    int (*write)(void *ctx, uint64_t off, const void *buf, size_t len);
    int (*sync)(void *ctx);
    /* what the disk itself has there, not what the computer remembers of it (off and len: whole 4096-byte blocks): 0; -1 the disk doesn't give
     * it; 1 it can't be asked here. NULL: the same as 1 */
    int (*disk)(void *ctx, uint64_t off, void *buf, size_t len);
    /* where what isn't a hole of the file begins, from off on, and in *to where it ends; past the end of the file: nowhere. NULL: not known */
    uint64_t (*data)(void *ctx, uint64_t off, uint64_t *to);
    uint64_t size;
} L2Io;
int luks2_io_fd(L2Io *io, int fd);             /* a regular file; LUKS2_EINVAL for anything else */

typedef struct L2 L2;                          /* a header that was read (nothing secret in it) */

/* Reads and checks the header. argon_kib: the most memory a slot may ask for, up to
 * L2_ARGON_KIB_MAX (0 = that): a process with a memory limit passes what it can really give.
 * why (may be NULL): a short code with LUKS2_EUNSUP or LUKS2_EDAMAGED ("cipher", "luks1"…). */
int  luks2_load(const L2Io *io, uint32_t argon_kib, L2 **out, const char **why);
void luks2_free(L2 *l);

typedef struct {
    uint64_t data_off, data_len;               /* bytes; data_len is a multiple of sector_size */
    uint32_t sector_size;                      /* dm-crypt needs it too: 512, 1024, 2048 or 4096 */
    uint64_t seq;
    char uuid[40];
    int nslots;
    uint64_t max;                              /* a safe whose file grows: how large its data may get, in bytes (its lordos-safe token); 0: none, or not a
                                                * number of whole 4096-byte sectors within L2_GROW_MAX. Anybody can write it there: whoever uses it checks it */
    int one_copy;                              /* 1: only one of the two header copies is good (luks2_repair): as it was read, or, after a change or a
                                                * repair, as the disk took them */
} L2Info;
void luks2_info(const L2 *l, L2Info *i);

enum { L2S_PASSWORD = 1, L2S_FIDO2, L2S_RECOVERY, L2S_OTHER };       /* OTHER: a token we don't know (a TPM…) */
typedef struct {
    int slot, type;
    int usable;                                /* 0: LordOS can't open this one; why says what it asks for */
    const char *why;
    int argon2;                                /* 1 Argon2id, 0 PBKDF2 */
    uint32_t kib, passes, lanes;               /* Argon2id; with PBKDF2, passes are the iterations */
} L2SlotInfo;
int  luks2_slots(const L2 *l, L2SlotInfo out[L2_MAX_SLOTS]);         /* how many */

/* What a `systemd-fido2` token keeps (systemd's src/cryptenroll/cryptenroll-fido2.c): what the
 * security key needs to compute the secret again. pin, up and uv: 1, 0, or -1 when the token
 * doesn't say (systemd 248). The rp is the one the credential was made with. */
#define L2_FIDO_RP "io.systemd.cryptsetup"     /* what systemd uses, and assumes when the token has none */
typedef struct {
    uint8_t cred[1024]; size_t cred_len;
    uint8_t salt[64]; size_t salt_len;
    char rp[256];
    int pin, up, uv;
} L2Fido;
int  luks2_slot_fido(const L2 *l, int slot, L2Fido *f);              /* LUKS2_ENOSLOT if it isn't one */

/* What opens a slot. */
enum {
    L2K_PASSWORD = 1,          /* the bytes that were typed */
    L2K_FIDO2,                 /* the 32 bytes of hmac-secret (not the base64 text) */
    L2K_RECOVERY,              /* the recovery key as typed: case, spaces and dashes don't matter */
};
typedef struct {
    int kind;
    const void *data; size_t len;
    const L2Fido *fido;        /* only for luks2_add and luks2_create with L2K_FIDO2 */
} L2Key;
typedef struct { uint32_t kib, passes, lanes; } L2Kdf;               /* Argon2id of a new password slot */

/* Opens with a key. slot: which one, or -1 to try those the key can be for (a typed password is also
 * tried as a recovery key). LUKS2_OK → the volume key, checked against the digest, and in *res the slot;
 * res (may be NULL) also says how many were tried and how many were skipped because we can't use them. */
typedef struct { int slot, tried, skipped; } L2Opened;
int luks2_open(const L2 *l, const L2Key *k, int slot, uint8_t vk[L2_VK_LEN], L2Opened *res);
int luks2_check_vk(const L2 *l, const uint8_t vk[L2_VK_LEN]);        /* LUKS2_OK or LUKS2_EBADKEY */

/* Makes a header in a new file (io->size: its final size, at least 16 MiB and one sector) with a new
 * random volume key and one slot. What was before the data area is erased. */
int luks2_create(const L2Io *io, uint32_t sector_size, const L2Key *k, const L2Kdf *kdf, uint8_t vk[L2_VK_LEN], L2 **out);
/* The same for a safe whose file grows: it also says how large its data may get, in a token of its own that no slot uses and that other
 * programs leave alone: {"type":"lordos-safe","keyslots":[],"max":"<bytes>"}. max: whole 4096-byte sectors, no less than the data there is now */
#define L2_GROW_MAX (1ull << 46)               /* 64 TiB */
int luks2_create_growing(const L2Io *io, uint32_t sector_size, uint64_t max, const L2Key *k, const L2Kdf *kdf, uint8_t vk[L2_VK_LEN], L2 **out);

/* The same header in another new file, for a copy of the safe: every way opens both, with the same volume key and the same id. max: as above, for the new one. The
 * other file is only read. LUKS2_EUNSUP when its data doesn't start where ours does (made by another program): there is nowhere to put its slots */
int luks2_twin(const L2 *l, const L2Io *to, uint64_t max, L2 **out);

/* Changes. Each one leaves, at every moment, a file that opens with the ways it had before or with
 * the new ones: slot areas are written before the header that names them, and the two copies of the
 * header one after the other. When a write or a sync fails, what they answer is what the disk has, not what the computer
 * remembers of it (after a sync that failed, Linux gives back the new bytes, and the next sync says that all is well):
 *   LUKS2_OK          the change is on the disk: at least one copy of the header with it was written and waited for
 *   LUKS2_ELEFT       (remove) so it is, and the old area isn't cleared
 *   LUKS2_EUNSURE     neither the new header nor the old one could be put in the first copy; the second is the old one
 *   any other error   nothing changed
 *   - add: vk is what luks2_open gave (checked again here). kdf: needed for L2K_PASSWORD only.
 *   - remove: the last slot that can open the file stays (LUKS2_ELAST). Whether the others still open is not
 *     known without their keys: a caller that can should open one of them first. The area is overwritten once:
 *     a copy-on-write disk, an SSD or a backup may still hold the old bytes, and whoever has an old
 *     copy of the file and the old password still has the volume key.
 *   - repair: both copies are written again, the good one first and with the bytes it has, and waited for (add and remove begin with it too):
 *     a copy that is read may be only in the computer's memory. LUKS2_EIO: the disk didn't take one, and luks2_info says if it was the
 *     other one. At every moment one copy is good and on the disk, whatever ended before: this process, a write or a sync. */
int luks2_add(L2 *l, const uint8_t vk[L2_VK_LEN], const L2Key *k, const L2Kdf *kdf, int *slot);
int luks2_remove(L2 *l, int slot);
/* A new recovery key instead of the ones there are: the new one first, then the others go. LUKS2_OK: k opens the file, so it must reach
 * the person, whatever *left says of the old ones: LUKS2_OK they are gone, LUKS2_ELEFT they no longer open it, their old area isn't
 * cleared; LUKS2_EUNSURE one may still open it. LUKS2_EUNSURE: k may open the file or not, so it is shown too, and the old ones, which weren't
 * touched, do. Any other answer: k doesn't open it, and the old ones are where they were. */
int luks2_renew_recovery(L2 *l, const uint8_t vk[L2_VK_LEN], const L2Key *k, int *left);
int luks2_repair(L2 *l);

/* A new recovery key, in the format of Passwords: 40 Crockford base32 characters (200 bits) in 8
 * groups. On another Linux it is typed exactly like this, as a password. */
int luks2_recovery_new(char out[48]);

const char *luks2_strerror(int err);           /* a short code: "bad-key", "damaged"… */

/* ---- the pieces, for the tests ---- */
enum { L2_SHA256 = 1, L2_SHA512 };
void luks2_pbkdf2(int hash, const uint8_t *pass, size_t plen, const uint8_t *salt, size_t slen, uint32_t iters, uint8_t *out, size_t olen);
/* AES-XTS over 512-byte sectors numbered from `sector` (plain64). len: a multiple of 512. key: 32 or 64 bytes */
int  luks2_xts(int encrypt, const uint8_t *key, size_t klen, uint64_t sector, uint8_t *buf, size_t len);
void luks2_af_merge(int hash, const uint8_t *in, size_t klen, unsigned stripes, uint8_t *key);
int  luks2_af_split(int hash, const uint8_t *key, size_t klen, unsigned stripes, uint8_t *out);

#endif
