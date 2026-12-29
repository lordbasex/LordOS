/* vcloud_test.c — a vault in step with an account: what comes next (src/vault/vcloudp.c) and rclone's words (cloud_object.c co_why).
 * Several computers and a phone over one account, thousands of times: nothing is lost, nothing is replaced unread, and it stops. */
#include "../src/vault/vcloudp.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, all;
static void ok_(int c, const char *what, int line) { all++; if (!c) { fails++; printf("FAIL line %d: %s\n", line, what); } }
#define ok(c, w) ok_(!!(c), w, __LINE__)

/* a vault: the changes it has, one bit each; and a number that no two saves share */
typedef struct { unsigned has, save; int weak; } Doc;
static unsigned saves;
static void sum(const Doc *d, uint8_t o[32]) { memset(o, 0, 32); memcpy(o, d, sizeof *d); }
static CoStat stat_of(const Doc *d, int there, int hash) {
    CoStat s = { .there = there };
    if (there) { s.size = 1000 + d->has % 7; snprintf(s.when, sizeof s.when, "t%u", d->save / 3); if (hash) snprintf(s.hash, sizeof s.hash, "md5=%u;", d->save); }
    return s;
}
typedef struct { VcRec r; Doc here, in; int open; } Pc;
typedef struct { Doc d; int there; } Cloud;
static unsigned long lost, blind;

static VcHere here_(const Pc *p) { VcHere h = { .have = 1, .ours = 1 }; sum(&p->here, h.sha); return h; }

/* one look, as vcloud.c does it. The account may fail at any step. 1 if something moved */
static int turn(Pc *p, Cloud *c, int hash, int fail, int doubt) {
    VcHere h = here_(p);
    h.doubt = doubt;
    CoStat s = stat_of(&c->d, c->there, hash);
    uint8_t m[32];
    int k = vc_next(&p->r, &h, &s, p->open);
    if (fail == 1) return 1;
    if (k == VC_BRING) {
        VcRec was = p->r;
        p->in = c->d; sum(&p->in, m);
        return vc_came(&p->r, &h, &s, m) || memcmp(&was, &p->r, sizeof was) || turn(p, c, hash, 0, 0);
    }
    if (k == VC_JOIN) {
        unsigned was = p->here.has;
        if (p->in.weak && !p->here.weak) {
            if (p->in.has & ~was) { p->here.has |= p->in.has; p->here.save = ++saves; ok(!vc_done(&p->r, "joined"), "joined"); }
            else ok(!vc_done(&p->r, "weaker"), "weaker");
            return 1;
        }
        if ((p->in.has | was) == p->in.has) p->here = p->in;                 /* it has all of ours: the same bytes */
        else { p->here.has |= p->in.has; p->here.save = ++saves; }
        ok(!vc_done(&p->r, "joined"), "joined");
        return 1;
    }
    if (k == VC_SEND) {
        if (s.there && !hash) { sum(&c->d, m); if (memcmp(m, p->r.there, 32)) { p->in = c->d; vc_came(&p->r, &h, &s, m); return 1; } }
        if (s.there) { sum(&c->d, m); blind += memcmp(m, p->r.there, 32) != 0; }
        p->r.have_sending = 1; sum(&p->here, p->r.sending);
        if (fail == 2) return 1;                             /* cut before anything arrived */
        c->d = p->here; c->there = 1;
        if (fail == 3) return 1;                             /* it arrived, and nobody said so */
        s = stat_of(&c->d, 1, hash);
        vc_sent(&p->r, &s, h.sha);
        return 1;
    }
    return 0;
}

static void test_many(void) {
    unsigned stuck = 0;
    for (int round = 0; round < 20000; round++) {
        Pc p[3];
        Cloud c = { .there = 0 };
        unsigned made = 0;
        int hash = round & 1, n = 2 + round % 2, bit = 0;
        srand((unsigned)round);
        memset(p, 0, sizeof p);
        for (int i = 0; i < n; i++) { p[i].here.save = ++saves; p[i].open = 1; snprintf(p[i].r.account, 16, "c0000000%d", i); snprintf(p[i].r.object, 20, "P/T.kdbx"); }
        for (int step = 0; step < 60; step++) {
            Pc *q = &p[rand() % n];
            int w = rand() % 10;
            if (w < 3 && bit < 24) { made |= 1u << bit; q->here.has |= 1u << bit++; q->here.save = ++saves; }
            else if (w == 3) q->open = !q->open;
            else if (w == 4 && c.there && bit < 24) { made |= 1u << bit; c.d.has |= 1u << bit++; c.d.save = ++saves; c.d.weak = round % 3 == 0; }      /* the phone */
            else if (w == 5) { char t[VC_TEXT]; VcRec r; int l = vc_text(&q->r, t, sizeof t); ok(l > 0 && !vc_parse(&r, t, (size_t)l) && !memcmp(&r, &q->r, sizeof r), "kept and read again"); q->r = r; }
            else turn(q, &c, hash, rand() % 5 == 0 ? 1 + rand() % 3 : 0, rand() % 4 == 0);
        }
        int moved = 1, k = 0;
        for (int i = 0; i < n; i++) p[i].open = 1;
        for (; moved && k < 60; k++) { moved = 0; for (int i = 0; i < n; i++) moved |= turn(&p[i], &c, hash, 0, 1); }
        stuck += moved;
        for (int i = 0; i < n; i++) lost += p[i].here.has != made || p[i].r.need[0];
        lost += c.d.has != made;
        for (int i = 1; i < n; i++) stuck += p[i].here.save != p[0].here.save;
    }
    ok(saves > 100000, "it was busy");
    ok(!lost, "every change of every one ends in all of them");
    ok(!blind, "nothing was replaced that hadn't been read");
    ok(!stuck, "and with nobody changing anything it stops, all with the same bytes");
    if (lost || blind || stuck) printf("  lost %lu blind %lu stuck %u\n", lost, blind, stuck);
}

static void test_cases(void) {
    Doc a = { 1, 1, 0 }, b = { 3, 2, 0 };
    VcRec r;
    VcHere h = { .have = 1, .ours = 1 };
    CoStat no = { .there = 0 }, sa = stat_of(&a, 1, 1), sb = stat_of(&b, 1, 1);
    uint8_t ma[32], mb[32];
    sum(&a, ma); sum(&b, mb);
    memset(&r, 0, sizeof r);
    memcpy(h.sha, ma, 32);
    ok(vc_next(&r, &h, &no, 0) == VC_SEND, "the first time there is nothing: it goes, also locked");
    h.ours = 0;
    ok(vc_next(&r, &h, &no, 0) == VC_OPEN, "a file nobody opened here isn't sent: it may be another one");
    h.ours = 1;
    ok(vc_next(&r, &h, &sb, 0) == VC_BRING && !r.have_there, "the first time there is one with that name: it is read before anything");
    ok(vc_came(&r, &h, &sb, mb) == 1 && vc_next(&r, &h, &sb, 0) == VC_OPEN && vc_next(&r, &h, &sb, 1) == VC_JOIN, "locked it waits, open it is joined");
    ok(!vc_done(&r, "other") && vc_next(&r, &h, &sb, 1) == VC_NEED && !strcmp(r.need, "other"), "another vault: never replaced");
    ok(vc_next(&r, &h, &sa, 1) == VC_BRING && !r.need[0], "it is another one now: looked at again");
    ok(vc_came(&r, &h, &sa, ma) == 0 && vc_next(&r, &h, &sa, 0) == VC_REST, "the same bytes: in step");
    ok(vc_next(&r, &h, &no, 1) == VC_NEED && !strcmp(r.need, "gone"), "deleted there: told, and not sent again by itself");
    ok(vc_next(&r, &h, &sa, 1) == VC_REST && !r.need[0], "it came back");
    ok(vc_next(&r, &h, &no, 1) == VC_NEED && vc_force(&r, "again", &sa) && !vc_force(&r, "again", &no) && vc_next(&r, &h, &no, 0) == VC_SEND, "the person sends it again, only if it is still gone");
    vc_sent(&r, &sa, ma);
    ok(vc_came(&r, &h, &sb, mb) && !vc_done(&r, "older") && vc_next(&r, &h, &sb, 1) == VC_NEED, "an old one that somebody put back waits for the person");
    ok(vc_force(&r, "send", &sa) == -1, "yes was for another one");
    ok(!vc_force(&r, "send", &sb) && vc_next(&r, &h, &sb, 0) == VC_SEND, "yes: it goes");
    ok(vc_force(&r, "send", &sb) == -1, "once");
    /* weaker with nothing new: ours goes once */
    memset(&r, 0, sizeof r);
    vc_sent(&r, &sa, ma);
    ok(vc_came(&r, &h, &sb, mb) && !vc_done(&r, "weaker") && vc_next(&r, &h, &sb, 0) == VC_SEND, "weaker: ours goes over it");
    vc_sent(&r, &sa, ma);
    ok(vc_came(&r, &h, &sb, mb) && !vc_done(&r, "weaker") && vc_next(&r, &h, &sb, 1) == VC_NEED && !strcmp(r.need, "again"), "and it came back the same: no more by itself");
    ok(vc_done(&r, "gone") && vc_done(&r, "whatever"), "answers that aren't");
    h.have = 0;
    ok(vc_next(&r, &h, &sa, 1) == VC_AWAY, "its disk isn't there");
    /* an upload that was cut */
    h.have = 1;
    memset(&r, 0, sizeof r);
    r.have_sending = 1; memcpy(r.sending, ma, 32);
    ok(vc_next(&r, &h, &no, 0) == VC_SEND, "cut before anything arrived: again");
    ok(vc_next(&r, &h, &sa, 0) == VC_BRING && !vc_came(&r, &h, &sa, ma) && !r.have_sending && vc_next(&r, &h, &sa, 0) == VC_REST, "it had arrived");
    CoStat q = sa, z = sa;
    q.hash[0] = 0;
    memset(&r, 0, sizeof r);
    vc_sent(&r, &q, ma);
    h.doubt = 1;
    ok(vc_next(&r, &h, &q, 0) == VC_BRING && !vc_came(&r, &h, &q, ma), "with no hash it is read, although it looks the same");
    h.doubt = 0;
    ok(vc_next(&r, &h, &q, 0) == VC_REST, "and not each time");
    q.when[0] = q.hash[0] = z.when[0] = z.hash[0] = 0;
    ok(!co_same(&q, &z) && co_same(&sa, &sa), "with only the size nothing is known");
    ok(vc_wait(0, 1) == 300 && vc_wait(0, 0) == 1800 && vc_wait(1, 0) == 300 && vc_wait(2, 1) == 900 && vc_wait(9, 1) == 3600, "how often");
}

static void test_text(void) {
    static const char *const bad[] = { "", "lordos-vault-cloud 2\nend\n", "lordos-vault-cloud 1\naccount c12345678\nobject a\n", "lordos-vault-cloud 1\naccount x12345678\nobject a\nend\n",
        "lordos-vault-cloud 1\naccount c12345678\nend\n", "lordos-vault-cloud 1\naccount c12345678\nobject a\nobject b\nend\n", "lordos-vault-cloud 1\naccount c12345678\nobject a\nneed money\nend\n",
        "lordos-vault-cloud 1\naccount c12345678\nobject a\nthere 00\nend\n", "lordos-vault-cloud 1\naccount c12345678\nobject a\nat 5|x|y\nend\n", "lordos-vault-cloud 1\naccount c12345678\nobject a\nend\nmore\n", NULL };
    VcRec r = { 0 }, was = r;
    char t[VC_TEXT];
    for (int i = 0; bad[i]; i++) ok(vc_parse(&r, bad[i], strlen(bad[i])) && !memcmp(&r, &was, sizeof r), "not a record");
    const char *good = "lordos-vault-cloud 1\naccount c12345678\nobject Contrase\xc3\xb1""as/T.kdbx\nlater something\nend\n";
    ok(!vc_parse(&r, good, strlen(good)) && !strcmp(r.object, "Contrase\xc3\xb1""as/T.kdbx"), "one of a later version, with what is known of it");
    int n = vc_text(&r, t, sizeof t);
    for (int i = 0; i < n; i++) { VcRec x; char c = t[i]; t[i] = (char)(c ^ 0x80); vc_parse(&x, t, (size_t)n); t[i] = 0; ok(vc_parse(&x, t, (size_t)n), "a zero"); t[i] = c; vc_parse(&x, t, (size_t)i); }
}

static void test_why(void) {
    static const char *const w[][2] = { { "googleapi: Error 403: The user's Drive storage quota has been exceeded., storageQuotaExceeded", "full" }, { "507 Insufficient Storage", "full" },
        { "googleapi: Error 403: User Rate Limit Exceeded, userRateLimitExceeded: quota", "network" }, { "couldn't fetch token: invalid_grant", "signin" }, { "401 Unauthorized", "signin" },
        { "dial tcp: lookup x: no such host", "network" }, { "no answer", "network" }, { "object not found", "gone" }, { "error in ListJSON: directory not found", "gone" }, { "something else", "error" }, { "", "error" }, { NULL, NULL } };
    for (int i = 0; w[i][1]; i++) ok(!strcmp(co_why(w[i][0]), w[i][1]), w[i][0]);
}

int main(void) {
    test_cases();
    test_text();
    test_why();
    test_many();
    printf("vcloud-test: %d/%d\n", all - fails, all);
    return fails != 0;
}
