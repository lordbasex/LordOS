/* t1mac.c — is this computer a MacBook Pro with a T1 chip? (see t1mac.h) */
#include "t1mac.h"

#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

/* The file is exactly `want` and at most one newline. */
static int dmi_is(const char *root, const char *name, const char *want) {
    char p[512], b[64];
    int w = snprintf(p, sizeof p, "%s/sys/class/dmi/id/%s", root ? root : "", name);
    if (w < 0 || (size_t)w >= sizeof p) return 0;
    int fd = open(p, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    ssize_t r = read(fd, b, sizeof b - 1);
    close(fd);
    if (r <= 0) return 0;
    b[r] = 0;
    if (b[r - 1] == '\n') b[r - 1] = 0;
    return !strcmp(b, want);
}

int t1mac(const char *root) {
    static const char *const models[] = { "MacBookPro13,2", "MacBookPro13,3", "MacBookPro14,2", "MacBookPro14,3" };
    if (!dmi_is(root, "sys_vendor", "Apple Inc.")) return 0;
    for (size_t i = 0; i < sizeof models / sizeof *models; i++) if (dmi_is(root, "product_name", models[i])) return 1;
    return 0;
}
