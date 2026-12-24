/* saferoom.h — how much has to be left on the disk below an open safe (docs/ENCRYPTED-DISKS.md 16.5, measured in stage 0): what the
 * computer still has to write, plus 512 MB. Shared by lord-server, which looks (safe/saferoom.c), and root, which looks again before it
 * freezes and until it thaws (safe_room.c). Pure, header only. */
#ifndef LORD_DISK_SAFEROOM_H
#define LORD_DISK_SAFEROOM_H

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define SAFE_ROOM_MIN (512ull << 20)
#define SAFE_ROOM_MORE (512ull << 20)       /* thawed only with this much over the limit: not on and off all the time */

/* ---- a safe whose file grows (docs/ENCRYPTED-DISKS.md section 18) ---- */

/* THE SWITCH of the cut at closing: resize2fs on the person's only file, to take off the free space at its end. It stays 0 in anything that is shipped until
 * 20 real power cuts in the middle of it have been tried (AGENTS.md "Safes: a file that is small and grows"). Off, lord-server doesn't ask for it and
 * root refuses the number. The tests build it with 1 */
#ifndef SAFE_CUT_ON
#define SAFE_CUT_ON 0
#endif
/* With less than this inside, who writes waits while it grows: on a disk that keeps holes, on one that takes the space (exFAT), and on one where every byte ahead is really
 * written (FAT32) */
static inline uint64_t saferoom_grow_low(int kind) { return (kind == 2 ? 1024ull : kind == 1 ? 384 : 256) << 20; }      /* (safedm.h SAFE_HOLES, SAFE_TAKEN, SAFE_WRITTEN) */
/* and it waits until this much more is there, not for the first piece of it: a program at full speed fills a small one before the next.
 * On FAT32 the most: there the file gets longer slower than it is filled, and ext4 takes a while to grow after the pause */
static inline uint64_t saferoom_grow_step(int kind) { return (kind == 2 ? 512ull : kind == 1 ? 384 : 512) << 20; }
#define SAFE_CUT_LEAST (64ull << 20)        /* less than this isn't worth a check and a cut */

/* a line of /proc/meminfo, in bytes; -1 it isn't there */
static inline int64_t saferoom_meminfo(const char *text, const char *name) {
    size_t n = strlen(name);
    for (const char *p = text; p && *p; p = strchr(p, '\n'), p = p ? p + 1 : p)
        if (!strncmp(p, name, n) && p[n] == ':') return (int64_t)strtoull(p + n + 1, NULL, 10) * 1024;
    return -1;
}
/* under this it is about to fill. Without the numbers: 1 GB */
static inline uint64_t saferoom_limit(const char *meminfo) {
    int64_t d = saferoom_meminfo(meminfo, "Dirty"), w = saferoom_meminfo(meminfo, "Writeback");
    return d < 0 || w < 0 ? 1ull << 30 : (uint64_t)d + (uint64_t)w + SAFE_ROOM_MIN;
}

#endif
