/* attlist_test.c — the attachments browser's list (src/mail/attlist.c, Mail stage 7): only messages with attachments,
 * Trash and Junk left out, newest first, the query on subject or sender (case-insensitive), the count capped at 1000,
 * a query over 200 bytes ignored. store_folders is stubbed: each test account carries its own folders. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "../src/mail/maild.h"
#include "../src/sec/json.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *__asan_default_options(void);
const char *__asan_default_options(void) { return "detect_leaks=0"; }   /* the fixtures live until exit */
pthread_mutex_t G = PTHREAD_MUTEX_INITIALIZER;
Account *accounts[1];
int naccounts;

static FolderList lists[4];
static Account *owners[4];
static int nl;
FolderList *store_folders(Account *a) {
    for (int i = 0; i < nl; i++) if (owners[i] == a) return &lists[i];
    return NULL;
}

static int fails, checks;
#define CHECK(c, what) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s\n", what); } } while (0)

static Msg mk(uint32_t uid, int64_t date, int att, const char *subj, const char *name, const char *email) {
    Msg m;
    memset(&m, 0, sizeof m);
    m.uid = uid; m.date = date; m.att = (uint16_t)att;
    m.subject = (char *)subj; m.from_name = (char *)name; m.from_email = (char *)email;
    return m;
}

static Folder *folder(const char *name, const char *special, Msg *msgs, int n) {
    Folder *f = calloc(1, sizeof *f);
    snprintf(f->name, sizeof f->name, "%s", name);
    snprintf(f->special, sizeof f->special, "%s", special);
    f->msgs = msgs; f->n = n;
    return f;
}

static char *run(Account *const *a, int n, const char *q, int max, JDoc *d) {
    JBuf b;
    jb_init(&b);
    att_list_json_in(&b, a, n, q, max);
    if (json_parse(b.p, b.n, d, NULL, 0)) { fprintf(stderr, "bad json: %s\n", b.p); exit(1); }
    return b.p;
}

static int uid_at(const JDoc *d, int i) {
    const JVal *it = json_get(d->root, "items");
    int k = 0;
    for (const JVal *x = it ? it->kid : NULL; x; x = x->next, k++) if (k == i) return (int)json_num(x, "uid", -1);
    return -1;
}
static int count(const JDoc *d) { const JVal *it = json_get(d->root, "items"); return it ? (int)it->len : -1; }

int main(void) {
    static Msg inbox[] = { { 0 } }, in2[5], trash[2], junk[1];
    (void)inbox;
    in2[0] = mk(1, 100, 1, "Invoice March", "Acme Billing", "billing@acme.test");
    in2[1] = mk(2, 300, 0, "No attachment", "Bob", "bob@x.test");
    in2[2] = mk(3, 200, 2, "Photos", "Carla", "carla@y.test");
    in2[3] = mk(4, 400, 1, "Contract", "Dana", "DANA@Z.TEST");
    in2[4] = mk(5, 50, 1, NULL, NULL, NULL);
    trash[0] = mk(6, 999, 1, "Old invoice", "Acme", "billing@acme.test");
    trash[1] = mk(7, 998, 1, "x", "y", "z@z");
    junk[0] = mk(8, 997, 1, "Spam invoice", "S", "s@s");
    Account *a = calloc(1, sizeof *a), *dav = calloc(1, sizeof *dav), *stopped = calloc(1, sizeof *stopped);
    snprintf(a->id, sizeof a->id, "a1"); snprintf(a->kind, sizeof a->kind, "mail");
    snprintf(dav->id, sizeof dav->id, "d1"); snprintf(dav->kind, sizeof dav->kind, "dav");
    snprintf(stopped->id, sizeof stopped->id, "s1"); snprintf(stopped->kind, sizeof stopped->kind, "mail"); stopped->stop = 1;
    Folder *fs[3] = { folder("INBOX", "inbox", in2, 5), folder("Trash", "trash", trash, 2), folder("Junk", "junk", junk, 1) };
    lists[0] = (FolderList){ fs, 3 }; owners[0] = a;
    static Msg dm[1];
    dm[0] = mk(9, 5000, 1, "dav", "d", "d@d");
    Folder *dfs[1] = { folder("INBOX", "inbox", dm, 1) };
    lists[1] = (FolderList){ dfs, 1 }; owners[1] = dav;
    lists[2] = (FolderList){ dfs, 1 }; owners[2] = stopped;
    nl = 3;
    Account *all[3] = { a, dav, stopped };
    JDoc d;
    char *s;

    s = run(all, 3, NULL, 200, &d);
    CHECK(count(&d) == 4, "only messages with attachments, Trash, Junk, dav and stopped accounts left out");
    CHECK(uid_at(&d, 0) == 4 && uid_at(&d, 1) == 3 && uid_at(&d, 2) == 1 && uid_at(&d, 3) == 5, "newest first");
    CHECK((int)json_num(d.root, "total", -1) == 4, "total");
    CHECK(strstr(s, "\"date\":400000") != NULL, "dates in ms");
    json_free(&d); free(s);

    s = run(all, 3, "invoice", 200, &d);
    CHECK(count(&d) == 1 && uid_at(&d, 0) == 1, "query on the subject, case-insensitive; Trash/Junk invoices left out");
    json_free(&d); free(s);
    s = run(all, 3, "dana@z.test", 200, &d);
    CHECK(count(&d) == 1 && uid_at(&d, 0) == 4, "query on the sender's address, case-insensitive");
    json_free(&d); free(s);
    s = run(all, 3, "carla", 200, &d);
    CHECK(count(&d) == 1 && uid_at(&d, 0) == 3, "query on the sender's name");
    json_free(&d); free(s);
    s = run(all, 3, "", 200, &d);
    CHECK(count(&d) == 4, "an empty query lists all");
    json_free(&d); free(s);

    char longq[260];
    memset(longq, 'q', sizeof longq - 1);
    longq[sizeof longq - 1] = 0;
    s = run(all, 3, longq, 200, &d);
    CHECK(count(&d) == 4, "a query over 200 bytes is ignored");
    json_free(&d); free(s);

    s = run(all, 3, NULL, 2, &d);
    CHECK(count(&d) == 2 && (int)json_num(d.root, "total", -1) == 4, "count limits the items, total stays");
    json_free(&d); free(s);

    /* many messages: count capped at 1000 (anything above is the default 200) */
    int big = 3000;
    Msg *many = calloc((size_t)big, sizeof *many);
    for (int i = 0; i < big; i++) many[i] = mk((uint32_t)(100 + i), i, 1, "m", "n", "e@e");
    Folder *bf[1] = { folder("INBOX", "inbox", many, big) };
    Account *b2 = calloc(1, sizeof *b2);
    snprintf(b2->id, sizeof b2->id, "b2"); snprintf(b2->kind, sizeof b2->kind, "mail");
    lists[3] = (FolderList){ bf, 1 }; owners[3] = b2; nl = 4;
    Account *one[1] = { b2 };
    s = run(one, 1, NULL, 1000, &d);
    CHECK(count(&d) == 1000 && uid_at(&d, 0) == 100 + big - 1, "at most 1000, newest first");
    json_free(&d); free(s);
    s = run(one, 1, NULL, 5000, &d);
    CHECK(count(&d) == 200, "a count over 1000 falls back to 200");
    json_free(&d); free(s);
    s = run(one, 1, NULL, 0, &d);
    CHECK(count(&d) == 200, "a count under 1 falls back to 200");
    json_free(&d); free(s);
    s = run(NULL, 0, NULL, 200, &d);
    CHECK(count(&d) == 0, "no accounts");
    json_free(&d); free(s);

    printf("attlist-test: %d/%d checks passed\n", checks - fails, checks);
    return fails ? 1 : 0;
}
