/* safemap.h — where what an open safe's file system uses ends, as the kernel says it (FS_IOC_GETFSMAP, which any user may ask of a folder they can open).
 * Shared by lord-server, which asks for the cut at closing (safe/safegrow.c), and root, which looks itself before it cuts (safe_grow.c). Header only.
 *
 * The copies of the superblock and of the group descriptors don't count: they are ext4's own, and go with the part that is cut. Everything else does, its
 * other tables too, so a cut there moves nothing. */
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
#define SAFEMAP_N 1024
#define SAFEMAP_ROUNDS 20000                /* 20 million pieces: a file system in more of them isn't cut */

/* bytes from its start; 0, or -errno */
static inline int safemap_end(int top, uint64_t *end) {
    struct fsmap_head *h = calloc(1, fsmap_sizeof(SAFEMAP_N));
    int r = -E2BIG;
    if (!h) return -ENOMEM;
    h->fmh_count = SAFEMAP_N;
    h->fmh_keys[1].fmr_device = UINT32_MAX; h->fmh_keys[1].fmr_flags = UINT32_MAX;
    h->fmh_keys[1].fmr_physical = h->fmh_keys[1].fmr_owner = h->fmh_keys[1].fmr_offset = UINT64_MAX;
    *end = 0;
    for (int i = 0; i < SAFEMAP_ROUNDS; i++) {
        if (ioctl(top, FS_IOC_GETFSMAP, h)) { r = -errno; break; }
        if (!h->fmh_entries) { r = 0; break; }
        if (h->fmh_entries > SAFEMAP_N) { r = -EIO; break; }
        for (uint32_t k = 0; k < h->fmh_entries; k++) {
            const struct fsmap *x = &h->fmh_recs[k];
            int special = (x->fmr_flags & FMR_OF_SPECIAL_OWNER) != 0;
            if (special && (x->fmr_owner == FMR_OWN_FREE || x->fmr_owner == SAFEMAP_FS || x->fmr_owner == SAFEMAP_GDT || x->fmr_owner == SAFEMAP_RESV_GDT)) continue;
            if (x->fmr_physical + x->fmr_length > *end) *end = x->fmr_physical + x->fmr_length;
        }
        if (h->fmh_recs[h->fmh_entries - 1].fmr_flags & FMR_OF_LAST) { r = 0; break; }
        fsmap_advance(h);
    }
    free(h);
    if (!r && !*end) r = -EIO;
    return r;
}

#endif
