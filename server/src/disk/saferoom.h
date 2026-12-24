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
