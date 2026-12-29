/* fake_dmi.h — a made-up /sys/class/dmi/id under a temporary folder, for the tests that ask which computer this is
 * (src/install/t1mac.h). fake_dmi(NULL, NULL) removes it; a NULL value alone leaves that file out. */
#ifndef FAKE_DMI_H
#define FAKE_DMI_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static const char *fake_dmi(const char *vendor, const char *product) {
    static char root[64];
    static const char *const dirs[] = { "/sys", "/sys/class", "/sys/class/dmi", "/sys/class/dmi/id" };
    char p[256];
    if (!root[0]) {
        snprintf(root, sizeof root, "/tmp/lordos-dmi-XXXXXX");
        if (!mkdtemp(root)) { root[0] = 0; return "/nonexistent"; }
        for (int i = 0; i < 4; i++) { snprintf(p, sizeof p, "%s%s", root, dirs[i]); mkdir(p, 0700); }
    }
    const char *const name[] = { "sys_vendor", "product_name" }, *const val[] = { vendor, product };
    for (int i = 0; i < 2; i++) {
        snprintf(p, sizeof p, "%s/sys/class/dmi/id/%s", root, name[i]);
        unlink(p);
        FILE *f = val[i] ? fopen(p, "w") : NULL;
        if (f) { fputs(val[i], f); fclose(f); }
    }
    if (!vendor && !product) {
        for (int i = 3; i >= 0; i--) { snprintf(p, sizeof p, "%s%s", root, dirs[i]); rmdir(p); }
        rmdir(root);
        root[0] = 0;
    }
    return root;
}

#endif
