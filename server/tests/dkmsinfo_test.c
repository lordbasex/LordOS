/* dkmsinfo_test.c — which kernels a DKMS driver works on (src/hw/dkmsinfo.c), over a fake tree.
 *   build/dkmsinfo-test             the tests (make test)
 *   build/dkmsinfo-test dump [root] the JSON of a tree, or of this machine */
#include "hw/dkmsinfo.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int bad;
static void sh(const char *root, const char *cmd) {
    char c[1024];
    snprintf(c, sizeof c, "cd '%s' && %s", root, cmd);
    if (system(c)) { printf("setup failed: %s\n", cmd); exit(2); }
}
static void is(const char *root, const char *what, const char *want) {
    char *j = dkmsinfo_json(root);
    if (!j || strcmp(j, want)) { bad++; printf("FAIL %s\n  got  %s\n  want %s\n", what, j ? j : "(null)", want); }
    free(j);
}

int main(int argc, char **argv) {
    if (argc > 1 && !strcmp(argv[1], "dump")) { char *j = dkmsinfo_json(argc > 2 ? argv[2] : ""); puts(j ? j : ""); free(j); return 0; }
    char root[] = "/tmp/dkmsinfo.XXXXXX";
    if (!mkdtemp(root)) return 2;
    is(root, "an empty tree", "{\"running\":\"\",\"kernels\":[],\"drivers\":[]}");
    sh(root, "mkdir -p proc/sys/kernel lib/modules/7.3.8+deb13-amd64/kernel lib/modules/6.12.99+deb13-amd64/kernel "
             "lib/modules/6.12.122+deb13-amd64/kernel lib/modules/7.4.1+deb13-amd64/updates 'lib/modules/bad name/kernel' && "
             "echo 6.12.122+deb13-amd64 > proc/sys/kernel/osrelease");
#define KERNELS "{\"running\":\"6.12.122+deb13-amd64\",\"kernels\":[\"6.12.99+deb13-amd64\",\"6.12.122+deb13-amd64\",\"7.3.8+deb13-amd64\"],"
    is(root, "kernels in version order, not a folder with only the headers", KERNELS "\"drivers\":[]}");
    sh(root, "mkdir -p var/lib/dkms/v4l2loopback/0.15.0/build var/lib/dkms/nvidia var/lib/dkms/broadcom-sta && "
             "ln -s 0.15.0/6.12.122+deb13-amd64/x86_64 var/lib/dkms/v4l2loopback/kernel-6.12.122+deb13-amd64-x86_64 && "
             "ln -s x var/lib/dkms/v4l2loopback/kernel-7.3.8+deb13-amd64-rt-x86_64");
    is(root, "only the drivers LordOS leads to, each with its kernels; another flavour's name doesn't count",
       KERNELS "\"drivers\":[{\"id\":\"broadcom-sta\",\"built\":[]},{\"id\":\"v4l2loopback\",\"built\":[\"6.12.122+deb13-amd64\"]}]}");
    char c[64];
    snprintf(c, sizeof c, "rm -rf '%s'", root);
    if (system(c)) bad++;
    printf("dkmsinfo-test: %s\n", bad ? "FAILED" : "ok");
    return bad != 0;
}
