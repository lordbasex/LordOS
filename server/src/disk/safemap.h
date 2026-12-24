/* safemap.h — where what an open safe's file system uses ends, as the kernel says it (FS_IOC_GETFSMAP, which any user may ask of a folder they can open).
 * Shared by lord-server, which asks for the cut at closing (safe/safegrow.c), and root, which looks itself before it cuts (safe_grow.c). Header only.
 *
 * What counts is what files take, and the journal. ext4's own don't: the copies of its superblock and group descriptors, and the tables of each group, which go
 * with the groups that are cut. Whether a table that is needed, or a file without contents, is past a place is asked after the unmount, of the group
 * descriptors themselves (safe_grow.c g_beyond): nothing in use is moved. */
#ifndef LORD_DISK_SAFEMAP_H
#define LORD_DISK_SAFEMAP_H

#include <errno.h>
#include <linux/fsmap.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>

/* fs/ext4/fsmap.h */
#define SAFEMAP_FS FMR_OWNER('X', 1)
#define SAFEMAP_GDT FMR_OWNER('f', 1)
#define SAFEMAP_RESV_GDT FMR_OWNER('f', 2)
#define SAFEMAP_BLKBM FMR_OWNER('f', 3)
#define SAFEMAP_INOBM FMR_OWNER('f', 4)
#define SAFEMAP_INODES FMR_OWNER('X', 5)
#define SAFEMAP_GROUP (128ull << 20)        /* a group of 4096-byte blocks */
#define SAFEMAP_N 1024
#define SAFEMAP_ROUNDS 20000                /* 20 million pieces: a file system in more of them isn't cut */

/* bytes from its start; 0, or -errno. good (may be NULL): a place to cut at, past the tables that begin in the same group too, which are likely to be needed */
static inline int safemap_end(int top, uint64_t *end, uint64_t *good) {
    struct fsmap_head *h = calloc(1, fsmap_sizeof(SAFEMAP_N));
    int r = -E2BIG;
    if (!h) return -ENOMEM;
    h->fmh_count = SAFEMAP_N;
    h->fmh_keys[1].fmr_device = UINT32_MAX; h->fmh_keys[1].fmr_flags = UINT32_MAX;
    h->fmh_keys[1].fmr_physical = h->fmh_keys[1].fmr_owner = h->fmh_keys[1].fmr_offset = UINT64_MAX;
    uint64_t near_ = 0;                     /* where the last tables that begin before the end of the group *end is in, end */
    *end = 0;
    for (int i = 0; i < SAFEMAP_ROUNDS; i++) {
        if (ioctl(top, FS_IOC_GETFSMAP, h)) { r = -errno; break; }
        if (!h->fmh_entries) { r = 0; break; }
        if (h->fmh_entries > SAFEMAP_N) { r = -EIO; break; }
        for (uint32_t k = 0; k < h->fmh_entries; k++) {
            const struct fsmap *x = &h->fmh_recs[k];
            int special = (x->fmr_flags & FMR_OF_SPECIAL_OWNER) != 0;
            if (special && (x->fmr_owner == FMR_OWN_FREE || x->fmr_owner == SAFEMAP_FS || x->fmr_owner == SAFEMAP_GDT || x->fmr_owner == SAFEMAP_RESV_GDT)) continue;
            const uint64_t to = x->fmr_physical + x->fmr_length;
            if (special && (x->fmr_owner == SAFEMAP_BLKBM || x->fmr_owner == SAFEMAP_INOBM || x->fmr_owner == SAFEMAP_INODES)) {
                const uint64_t e = *end > near_ ? *end : near_;     /* they come in order, and those of a few groups are one after another */
                if (x->fmr_physical < (e + SAFEMAP_GROUP - 1) / SAFEMAP_GROUP * SAFEMAP_GROUP) near_ = to;
                continue;
            }
            if (to > *end) *end = to;
        }
        if (h->fmh_recs[h->fmh_entries - 1].fmr_flags & FMR_OF_LAST) { r = 0; break; }
        fsmap_advance(h);
    }
    free(h);
    if (!r && !*end) r = -EIO;
    if (good) *good = near_ > *end ? near_ : *end;
    return r;
}

#endif
