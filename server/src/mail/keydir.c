/* keydir.c — see keydir.h */
#include "keydir.h"

#include <dirent.h>
#include <string.h>
#include <unistd.h>

int mail_key_file(const char *name) {
    if (!name || strlen(name) != 20) return 0;
    if (!strcmp(name + 16, ".asc")) return MAIL_KEY_PGP;
    if (!strcmp(name + 16, ".pem")) return MAIL_KEY_SMIME;
    return 0;
}

int mail_keys_count(int dfd) {
    if (dfd < 0) return -1;
    int own = dup(dfd);                            /* closedir closes its own copy, never the caller's */
    if (own < 0) return -1;
    DIR *d = fdopendir(own);
    if (!d) { close(own); return -1; }
    rewinddir(d);
    int n = 0;
    for (struct dirent *e; (e = readdir(d));) if (mail_key_file(e->d_name)) n++;
    closedir(d);
    return n;
}

int mail_keys_full(int dfd) {
    int n = mail_keys_count(dfd);
    return n < 0 || n >= MAIL_KEYS_MAX;
}
