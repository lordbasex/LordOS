/* attlist.c — the attachments browser's list (Mail stage 7, docs/MAIL.md "Beyond the classic client"), from lord-maild's
 * in-memory cache: pure over the accounts it is given (tests/attlist_test.c stubs store_folders). */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "maild.h"
#include <stdlib.h>
#include <string.h>

/* ---- the attachments browser (Mail stage 7): every cached message with attachments, newest first ----
 * {"items":[{acct,folder,uid,date,from,email,subject}…]} from the in-memory cache (G held by the caller); q filters by
 * subject or sender (case-insensitive substring); at most max (≤ 1000). Opening one goes through the usual requests. */
typedef struct { const Account *a; const Folder *f; const Msg *m; } AttHit;

static int att_cmp(const void *x, const void *y) {
    const AttHit *a = x, *b = y;
    return a->m->date < b->m->date ? 1 : a->m->date > b->m->date ? -1 : 0;
}

static int has_ci(const char *s, const char *q) { return !q || !*q || (s && strcasestr(s, q)); }

void att_list_json_in(JBuf *b, Account *const *accts, int nacc, const char *q, int max) {
    if (max < 1 || max > 1000) max = 200;
    if (q && strlen(q) > 200) q = NULL;                 /* a query over 200 bytes is ignored */
    size_t cap = 4096, n = 0;
    AttHit *h = malloc(cap * sizeof *h);
    for (int i = 0; h && i < nacc; i++) {
        Account *a = accts[i];
        if (!a || a->stop || strcmp(a->kind, "mail")) continue;
        FolderList *fl = store_folders(a);
        for (int k = 0; fl && k < fl->n; k++) {
            const Folder *f = fl->f[k];
            if (!strcmp(f->special, "trash") || !strcmp(f->special, "junk")) continue;
            for (int j = 0; j < f->n; j++) {
                const Msg *m = &f->msgs[j];
                if (!m->att || (!has_ci(m->subject, q) && !has_ci(m->from_name, q) && !has_ci(m->from_email, q))) continue;
                if (n == cap) {
                    if (cap >= 200000) break;
                    AttHit *g = realloc(h, cap * 2 * sizeof *h);
                    if (!g) break;
                    h = g;
                    cap *= 2;
                }
                h[n++] = (AttHit){ a, f, m };
            }
        }
    }
    if (h) qsort(h, n, sizeof *h, att_cmp);
    jb_raw(b, "{\"items\":[");
    for (size_t i = 0; h && i < n && i < (size_t)max; i++) {
        const Msg *m = h[i].m;
        if (i) jb_raw(b, ",");
        jb_raw(b, "{\"acct\":"); jb_str(b, h[i].a->id);
        jb_raw(b, ",\"folder\":"); jb_str(b, h[i].f->name);
        jb_printf(b, ",\"uid\":%u,\"date\":%lld", m->uid, (long long)m->date * 1000);
        jb_raw(b, ",\"from\":"); jb_str(b, m->from_name ? m->from_name : "");
        jb_raw(b, ",\"email\":"); jb_str(b, m->from_email ? m->from_email : "");
        jb_raw(b, ",\"subject\":"); jb_str(b, m->subject ? m->subject : "");
        jb_raw(b, "}");
    }
    jb_printf(b, "],\"total\":%zu}", n);
    free(h);
}
