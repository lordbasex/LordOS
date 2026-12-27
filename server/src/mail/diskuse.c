/* diskuse.c — what each mail account takes on this computer (GitHub #449, docs/MAIL.md "Disk space").
 *
 *   disk-use {}   {"accounts":[{"id","bytes","att","folders":[{"name","display","special","n","bytes"}]}]}
 *
 * Only looks: the sizes of the cache's own files, never what is in them. `bytes` is the room they take on the disk
 * (st_blocks), not the size of the messages on the server (Msg.size): a message's body is here only once it was
 * downloaded. An account's `bytes` is everything under <account>/ and att/<account>/ (`att`: the attachments opened);
 * a folder's, what is under <account>/f/<folder>/. The names are copied under G and the files counted without it. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "maild.h"

#include <dirent.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define DEPTH_MAX 6

typedef struct { char *name, *display, special[24], dir[20]; int n; } Fold;
typedef struct { char id[40]; Fold *f; int nf; } Acct;

/* everything under the open folder dfd (which it closes); links are counted as themselves, never followed */
static uint64_t under(int dfd, int depth) {
    uint64_t sum = 0;
    DIR *d = fdopendir(dfd);
    if (!d) { close(dfd); return 0; }
    struct dirent *e;
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        struct stat st;
        if (fstatat(dirfd(d), e->d_name, &st, AT_SYMLINK_NOFOLLOW)) continue;       /* gone meanwhile */
        sum += (uint64_t)st.st_blocks * 512;
        if (!S_ISDIR(st.st_mode) || depth >= DEPTH_MAX) continue;
        int sub = openat(dirfd(d), e->d_name, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
        if (sub >= 0) sum += under(sub, depth + 1);
    }
    closedir(d);
    return sum;
}

static uint64_t bytes_of(const char *rel) {
    int fd = fs_open_dir(rel);
    return fd < 0 ? 0 : under(fd, 0);
}

void diskuse_request(uint32_t id) {
    int n = 0, oom = 0;
    pthread_mutex_lock(&G);
    Acct *ac = calloc((size_t)(naccounts ? naccounts : 1), sizeof *ac);
    for (int i = 0; ac && i < naccounts; i++) {
        Account *a = accounts[i];
        if (!a || a->stop || strcmp(a->kind, "mail")) continue;
        Acct *x = &ac[n++];
        snprintf(x->id, sizeof x->id, "%s", a->id);
        FolderList *fl = store_folders(a);
        if (!fl || !fl->n) continue;
        if (!(x->f = calloc((size_t)fl->n, sizeof *x->f))) { oom = 1; continue; }
        for (int k = 0; k < fl->n; k++) {
            const Folder *f = fl->f[k];
            if (f->noselect) continue;
            Fold *o = &x->f[x->nf];
            o->name = strdup(f->name);
            o->display = strdup(f->display);
            if (!o->name || !o->display) { free(o->name); free(o->display); o->name = o->display = NULL; oom = 1; break; }
            snprintf(o->special, sizeof o->special, "%s", f->special);
            snprintf(o->dir, sizeof o->dir, "%s", f->dir);
            o->n = f->n;
            x->nf++;
        }
    }
    pthread_mutex_unlock(&G);
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"accounts\":[");
    for (int i = 0; i < n; i++) {
        char rel[128];
        snprintf(rel, sizeof rel, "att/%s", ac[i].id);
        uint64_t att = bytes_of(rel), all = att + bytes_of(ac[i].id);
        jb_raw(&b, i ? ",{\"id\":" : "{\"id\":"); jb_str(&b, ac[i].id);
        jb_printf(&b, ",\"bytes\":%llu,\"att\":%llu,\"folders\":[", (unsigned long long)all, (unsigned long long)att);
        for (int k = 0; k < ac[i].nf; k++) {
            Fold *f = &ac[i].f[k];
            snprintf(rel, sizeof rel, "%s/f/%s", ac[i].id, f->dir);
            jb_raw(&b, k ? ",{\"name\":" : "{\"name\":"); jb_str(&b, f->name);
            jb_raw(&b, ",\"display\":"); jb_str(&b, f->display);
            jb_raw(&b, ",\"special\":"); jb_str(&b, f->special);
            jb_printf(&b, ",\"n\":%d,\"bytes\":%llu}", f->n, (unsigned long long)bytes_of(rel));
        }
        jb_raw(&b, "]}");
    }
    jb_raw(&b, "]}");
    for (int i = 0; i < n; i++) {
        for (int k = 0; k < ac[i].nf; k++) { free(ac[i].f[k].name); free(ac[i].f[k].display); }
        free(ac[i].f);
    }
    if (!ac || oom) { free(ac); jb_free(&b); reply_err(id, "memory", ""); return; }
    free(ac);
    reply_done(id, &b);
}
