/* cachecrypt.c — Mail's cache encrypted at rest (docs/MAIL.md "The cache, encrypted"; approved by the maintainer on
 * 2026-11-30, Mail roadmap stage 7). Every file lord-maild keeps in its cache folder goes through fs_read / fs_write
 * (maild.c), and those seal it here: "LMC1" + a 12-byte random nonce + AES-256-GCM ciphertext + its 16-byte tag, with the
 * file's path inside the cache as additional data (a file moved to another name no longer opens). The key comes from
 * the session keyring through lord-server (mailcache.c) at start; it is never written to disk by lord-maild.
 *
 * Three states:
 *   - encrypted: the key came. A plain file from before is read once and written back sealed; a background pass seals
 *     the rest of the cache at start.
 *   - locked: the keyring exists but was locked or did not answer. Sealed files can't be read (they are synced again
 *     from the server when needed) and nothing new is written in plain text: the cache lives in memory this session.
 *   - plain: there is no keyring at all (a system without lord-vault): the cache stays as before, and Settings says so.
 * Not sealed: att/ (an attachment the person opened: another program reads it by its path; it is removed after use). */
#include "maild.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static uint8_t K[32];
static int mode = CC_PLAIN;

void cc_init(int m, const uint8_t *key) {
    mode = m;
    if (m == CC_KEY && key) memcpy(K, key, 32);
    else explicit_bzero(K, sizeof K);
}

/* the key that came late (MQ_CACHEKEY): only out of CC_LOCKED, the key before the mode */
int cc_unlock(int m, const uint8_t *key) {
    if (mode != CC_LOCKED || (m != CC_KEY && m != CC_PLAIN) || (m == CC_KEY && !key)) return -1;
    if (m == CC_KEY) memcpy(K, key, 32);
    __atomic_store_n(&mode, m, __ATOMIC_SEQ_CST);
    return 0;
}

int cc_mode(void) { return __atomic_load_n(&mode, __ATOMIC_SEQ_CST); }
const char *cc_state(void) { return mode == CC_KEY ? "encrypted" : mode == CC_LOCKED ? "locked" : "plain"; }

int cc_excluded(const char *rel) { return !strncmp(rel, "att/", 4); }

int cc_is_sealed(const char *b, size_t n) { return n >= CC_OVERHEAD && !memcmp(b, "LMC1", 4); }

char *cc_seal(const char *rel, const void *data, size_t n, size_t *out) {
    if (mode != CC_KEY || n > (size_t)1 << 30) return NULL;
    char *o = malloc(n + CC_OVERHEAD);
    if (!o) return NULL;
    memcpy(o, "LMC1", 4);
    if (RAND_bytes((unsigned char *)o + 4, 12) != 1) { free(o); return NULL; }
    EVP_CIPHER_CTX *c = EVP_CIPHER_CTX_new();
    int l1 = 0, l2 = 0, ok = c && EVP_EncryptInit_ex(c, EVP_aes_256_gcm(), NULL, K, (unsigned char *)o + 4) == 1 &&
                            EVP_EncryptUpdate(c, NULL, &l1, (const unsigned char *)rel, (int)strlen(rel)) == 1 &&
                            EVP_EncryptUpdate(c, (unsigned char *)o + 16, &l1, data, (int)n) == 1 &&
                            EVP_EncryptFinal_ex(c, (unsigned char *)o + 16 + l1, &l2) == 1 &&
                            EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_GCM_GET_TAG, 16, o + 16 + n) == 1;
    EVP_CIPHER_CTX_free(c);
    if (!ok || (size_t)(l1 + l2) != n) { free(o); return NULL; }
    *out = n + CC_OVERHEAD;
    return o;
}

/* in place: the plaintext is moved to the start of b; -1 when the key is missing or the file was changed */
int cc_open(const char *rel, char *b, size_t n, size_t *out) {
    if (mode != CC_KEY || !cc_is_sealed(b, n)) return -1;
    size_t pl = n - CC_OVERHEAD;
    unsigned char nonce[12], tag[16];
    memcpy(nonce, b + 4, 12);
    memcpy(tag, b + 16 + pl, 16);
    char *p = malloc(pl + 1);
    if (!p) return -1;
    EVP_CIPHER_CTX *c = EVP_CIPHER_CTX_new();
    int l1 = 0, l2 = 0, ok = c && EVP_DecryptInit_ex(c, EVP_aes_256_gcm(), NULL, K, nonce) == 1 &&
                            EVP_DecryptUpdate(c, NULL, &l1, (const unsigned char *)rel, (int)strlen(rel)) == 1 &&
                            EVP_DecryptUpdate(c, (unsigned char *)p, &l1, (unsigned char *)b + 16, (int)pl) == 1 &&
                            EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_GCM_SET_TAG, 16, tag) == 1 &&
                            EVP_DecryptFinal_ex(c, (unsigned char *)p + l1, &l2) == 1;
    EVP_CIPHER_CTX_free(c);
    if (!ok) { explicit_bzero(p, pl); free(p); return -1; }
    memcpy(b, p, pl);
    b[pl] = 0;
    explicit_bzero(p, pl);
    free(p);
    *out = pl;
    return 0;
}

/* ---- the pass that seals what an older version left in plain text ---- */

static long sealed_count;

static void walk(const char *rel, int depth) {
    if (depth > 12) return;
    int dfd = rel[0] ? fs_open_dir(rel) : dup(cache_fd);
    if (dfd < 0) return;
    DIR *d = fdopendir(dfd);
    if (!d) { close(dfd); return; }
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.' ) continue;
        size_t nl = strlen(e->d_name);
        if (nl > 4 && !strcmp(e->d_name + nl - 4, ".tmp")) continue;
        char sub[1200];
        if (rel[0]) snprintf(sub, sizeof sub, "%s/%s", rel, e->d_name);
        else snprintf(sub, sizeof sub, "%s", e->d_name);
        if (cc_excluded(sub) || (!rel[0] && !strcmp(e->d_name, "att"))) continue;
        if (e->d_type == DT_DIR) { walk(sub, depth + 1); continue; }
        if (e->d_type != DT_REG) continue;
        /* fs_read seals a plain file as it reads it (when nothing changed it meanwhile) */
        size_t n;
        char *b = fs_read(sub, &n, (size_t)1 << 30);
        if (b) { explicit_bzero(b, n); free(b); sealed_count++; }
    }
    closedir(d);
}

static void *migrate(void *arg) {
    (void)arg;
    walk("", 0);
    dbg("cache: %ld files checked", sealed_count);
    return NULL;
}

void cc_migrate_start(void) {
    if (mode != CC_KEY) return;
    pthread_t t;
    if (!pthread_create(&t, NULL, migrate, NULL)) pthread_detach(t);
}
