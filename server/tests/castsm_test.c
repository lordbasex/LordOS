/* castsm_test.c — the ScreenCast portal's sessions without a bus (src/cast/castsm.c): every call in the state it
 * belongs to and refused in the others, a session only its own app can reach, Cancel and the app's own Close of its
 * Start, the limits, every session of an app that leaves the bus, and who may get the chooser (csm_gate). */
#include "cast/castsm.h"

#include <stdio.h>
#include <string.h>

static int ok, bad;
#define CHECK(c) do { if (c) ok++; else { bad++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

#define APP ":1.42"
#define OTHER ":1.43"
#define REQ "/org/freedesktop/portal/desktop/request/1_42/r1"

static CsSess *made(CastSm *m, const char *sender, const char *token) {
    CsSess *s = NULL;
    return csm_create(m, sender, token, &s) == CSM_OK ? s : NULL;
}

int main(void) {
    CastSm m;
    csm_init(&m);
    char p[CSM_PATH_MAX];

    /* paths: the spec's form; a token with other characters is cut, an empty one is ours */
    csm_path("/o", "session", ":1.42", "tok_1", 7, p, sizeof p);
    CHECK(!strcmp(p, "/o/session/1_42/tok_1"));
    csm_path("/o", "session", ":1.42", "a/../b-c", 7, p, sizeof p);
    CHECK(!strcmp(p, "/o/session/1_42/abc"));
    csm_path("/o", "request", ":1.42", "", 7, p, sizeof p);
    CHECK(!strcmp(p, "/o/request/1_42/lordos7"));

    /* the whole way: create, select, start, pick, started */
    CsSess *s = made(&m, APP, "s1");
    CHECK(s && s->st == CS_CREATED && !strcmp(s->path, "/org/freedesktop/portal/desktop/session/1_42/s1"));
    CHECK(csm_find(&m, APP, s->path) == s);
    CHECK(csm_find(&m, OTHER, s->path) == NULL);            /* another app's session is not found */
    CHECK(csm_start(&m, s, REQ) == CSM_E_STATE);            /* Start before SelectSources */
    CHECK(csm_may_remote(s) == 0);
    CHECK(csm_select(&m, s, 0, 0, 0, 0) == CSM_OK && s->types == CSM_TYPE_MONITOR && s->cursor == CSM_CURSOR_HIDDEN);
    CHECK(csm_select(&m, s, CSM_TYPE_WINDOW, 0, 0, 0) == CSM_E_STATE);      /* once */
    CHECK(csm_start(&m, s, REQ) == CSM_OK && s->st == CS_CHOOSING && !csm_choosing(&m));    /* in line */
    CHECK(csm_up(&m, s) && csm_choosing(&m) == s && csm_up(&m, s));
    CHECK(csm_start(&m, s, REQ) == CSM_E_STATE);
    uint32_t mon = CSM_TYPE_MONITOR, win = CSM_TYPE_WINDOW, two[2] = { CSM_TYPE_MONITOR, CSM_TYPE_MONITOR };
    CHECK(csm_chosen(&m, s, &win, 1) == CSM_E_ARGS && s->st == CS_CHOOSING);  /* a window when only monitors were asked */
    CHECK(csm_chosen(&m, s, two, 2) == CSM_E_ARGS);          /* two when multiple is false */
    CHECK(csm_chosen(&m, s, &mon, 1) == CSM_OK && s->st == CS_STARTING);
    CHECK(csm_may_remote(s) == 0);
    CHECK(csm_started(s) == CSM_OK && s->st == CS_STARTED && !s->req[0]);
    CHECK(csm_may_remote(s) == 1);
    CHECK(csm_started(s) == CSM_E_STATE);
    CHECK(csm_start(&m, s, REQ) == CSM_E_STATE);            /* a running session isn't started again */

    /* the options SelectSources takes */
    CsSess *o = made(&m, APP, "s2");
    CHECK(o && csm_select(&m, o, 4, 0, 0, 0) == CSM_E_ARGS);              /* virtual: not offered */
    CHECK(csm_select(&m, o, CSM_TYPES, 1, CSM_CURSOR_METADATA, 0) == CSM_E_ARGS);   /* metadata: not offered */
    CHECK(csm_select(&m, o, CSM_TYPES, 1, CSM_CURSOR_HIDDEN | CSM_CURSOR_EMBEDDED, 0) == CSM_E_ARGS);   /* one mode */
    CHECK(csm_select(&m, o, CSM_TYPES, 1, 0, 3) == CSM_E_ARGS);
    CHECK(o->st == CS_CREATED);
    CHECK(csm_select(&m, o, CSM_TYPES, 1, CSM_CURSOR_EMBEDDED, 2) == CSM_OK && o->persist == 2 && o->multiple);

    /* Cancel: back to SELECTED, and Start may be called again */
    CHECK(csm_start(&m, o, "/r/2") == CSM_OK);
    CsSess *x = made(&m, OTHER, "s1");
    CHECK(x && csm_select(&m, x, 0, 0, 0, 0) == CSM_OK);
    CHECK(csm_up(&m, o) && csm_start(&m, x, "/r/3") == CSM_E_BUSY);         /* one chooser on screen at a time */
    CHECK(csm_chosen(&m, o, NULL, 0) == CSM_OK && !csm_up(&m, o) && csm_start(&m, o, "/r/2") == CSM_OK);
    CHECK(csm_start(&m, x, "/r/3") == CSM_OK && csm_up(&m, x) && !csm_up(&m, o) && csm_choosing(&m) == x);  /* both in line: one goes up, the other stays */
    CHECK(csm_chosen(&m, x, NULL, 0) == CSM_OK && csm_up(&m, o));
    CHECK(csm_chosen(&m, o, NULL, 0) == CSM_OK && o->st == CS_SELECTED && !o->req[0] && !csm_choosing(&m));
    CHECK(csm_start(&m, x, "/r/3") == CSM_OK);
    uint32_t both[2] = { CSM_TYPE_WINDOW, CSM_TYPE_MONITOR };
    CHECK(csm_chosen(&m, x, both, 2) == CSM_E_ARGS);        /* x selected monitors only, one */
    CHECK(csm_chosen(&m, x, NULL, 0) == CSM_OK);

    /* the app's own Request.Close of its Start: only that app, only that request */
    CHECK(csm_start(&m, o, "/r/4") == CSM_OK);
    CsSess *got = NULL;
    CHECK(csm_request_close(&m, OTHER, "/r/4", &got) == CSM_E_NOTFOUND);
    CHECK(csm_request_close(&m, APP, "/r/5", &got) == CSM_E_NOTFOUND);
    CHECK(csm_request_close(&m, APP, "/r/4", &got) == CSM_OK && got == o && o->st == CS_SELECTED);
    CHECK(csm_start(&m, o, "/r/6") == CSM_OK);
    CHECK(csm_chosen(&m, o, both, 2) == CSM_OK && o->st == CS_STARTING);
    CHECK(csm_request_close(&m, APP, "/r/6", &got) == CSM_OK && o->st == CS_SELECTED);   /* while the streams were made */
    /* the streams couldn't be made: back to SELECTED; only from STARTING */
    CHECK(csm_failed(o) == CSM_E_STATE);
    CHECK(csm_start(&m, o, "/r/7") == CSM_OK && csm_chosen(&m, o, &win, 1) == CSM_OK);
    CHECK(csm_failed(o) == CSM_OK && o->st == CS_SELECTED && !o->req[0]);
    CHECK(csm_started(o) == CSM_E_STATE);

    /* the same token twice, the limits */
    CHECK(made(&m, APP, "s1") == NULL);
    CHECK(made(&m, APP, "s3") != NULL);
    CHECK(made(&m, APP, "s4") != NULL);
    CHECK(made(&m, APP, "s5") == NULL);                      /* CSM_PER_APP */
    CHECK(csm_create(&m, "", "t", &got) == CSM_E_ARGS);

    /* the app leaves the bus: all of its sessions, none of the other's */
    int ids[CSM_MAX];
    int n = csm_gone(&m, APP, ids, CSM_MAX);
    CHECK(n == 4);
    for (int i = 0; i < n; i++) { CsSess *e = csm_by_id(&m, ids[i]); CHECK(e && !strcmp(e->sender, APP)); if (e) csm_end(e); }
    CHECK(csm_gone(&m, APP, ids, CSM_MAX) == 0);
    CHECK(csm_find(&m, OTHER, x->path) == x);
    CHECK(csm_by_id(&m, ids[0]) == NULL);
    csm_end(x);

    /* every slot can be used again, and no more than CSM_MAX at once */
    int made_n = 0;
    char who[16];
    for (int i = 0; i < CSM_MAX + 4; i++) {
        snprintf(who, sizeof who, ":2.%d", i);
        if (made(&m, who, "t")) made_n++;
    }
    CHECK(made_n == CSM_MAX);

    /* who asked: a verified app by its restriction; one LordOS can't tell fails closed while a restricted app runs */
    CHECK(csm_gate(1, 0, 0) == CSM_GATE_APP);
    CHECK(csm_gate(1, 0, 1) == CSM_GATE_APP);               /* another app's restriction isn't this one's */
    CHECK(csm_gate(1, 1, 0) == CSM_GATE_REFUSE);
    CHECK(csm_gate(1, 1, 1) == CSM_GATE_REFUSE);
    CHECK(csm_gate(0, 0, 0) == CSM_GATE_UNKNOWN);           /* the chooser, saying it is an unknown program */
    CHECK(csm_gate(0, 0, 1) == CSM_GATE_REFUSE);            /* it may be the restricted app, out of its scope */
    CHECK(csm_gate(0, 1, 1) == CSM_GATE_REFUSE);

    /* restore tokens of verified apps (approved 2026-11-22): in memory, the same sources, for seconds, once */
    {
        CastSm t;
        csm_init(&t);
        unsigned char rnd[16];
        for (int i = 0; i < 16; i++) rnd[i] = (unsigned char)(i * 17 + 3);
        const char src[] = "display 51";
        char tok[33], got[64];
        CHECK(csm_token_issue(&t, "", 7, src, sizeof src, 1000, rnd, tok) == CSM_E_ARGS);          /* nobody: none */
        CHECK(csm_token_issue(&t, "flatpak:org.chromium.Chromium", 7, src, 0, 1000, rnd, tok) == CSM_E_ARGS);
        CHECK(csm_token_issue(&t, "flatpak:org.chromium.Chromium", 7, src, sizeof src, 1000, rnd, tok) == CSM_OK && csm_token_ok(tok));
        CHECK(csm_token_take(&t, "flatpak:org.evil.App", tok, 2000, got, sizeof got) == -1);    /* another app's */
        CHECK(csm_token_take(&t, "flatpak:org.chromium.Chromium", tok, 2000, got, sizeof got) == (int)sizeof src && !strcmp(got, src));
        CHECK(csm_token_take(&t, "flatpak:org.chromium.Chromium", tok, 2001, got, sizeof got) == -1);   /* once */
        CHECK(csm_token_issue(&t, "desktop:obs", 7, src, sizeof src, 5000, rnd, tok) == CSM_OK);
        CHECK(csm_token_take(&t, "desktop:obs", tok, 5000 + CSM_TOKEN_MS, got, sizeof got) == -1);     /* expired */
        CHECK(csm_token_take(&t, "desktop:obs", tok, 5001, got, sizeof got) == -1);                     /* and gone */
        /* the two limits, the same for every program (approved 2026-12-29) */
        CHECK(CSM_TOKEN_MS == 30000 && CSM_TOKEN_CLOSED_MS == 5000);
        CHECK(csm_token_issue(&t, "desktop:obs", 7, src, sizeof src, 5000, rnd, tok) == CSM_OK);
        CHECK(csm_token_take(&t, "desktop:obs", tok, 5000 + CSM_TOKEN_MS - 1, got, sizeof got) == (int)sizeof src);
        CHECK(csm_token_issue(&t, "desktop:obs", 7, src, sizeof src, 5000, rnd, tok) == CSM_OK);
        csm_token_closed(&t, 8, 6000);                                                          /* another session's end */
        CHECK(csm_token_take(&t, "desktop:obs", tok, 6000 + CSM_TOKEN_CLOSED_MS, got, sizeof got) == (int)sizeof src);
        CHECK(csm_token_issue(&t, "desktop:obs", 7, src, sizeof src, 5000, rnd, tok) == CSM_OK);
        csm_token_closed(&t, 7, 6000);
        CHECK(csm_token_take(&t, "desktop:obs", tok, 6000 + CSM_TOKEN_CLOSED_MS, got, sizeof got) == -1);
        CHECK(csm_token_issue(&t, "desktop:obs", 7, src, sizeof src, 5000, rnd, tok) == CSM_OK);
        csm_token_closed(&t, 7, 6000);
        CHECK(csm_token_take(&t, "desktop:obs", tok, 6000 + CSM_TOKEN_CLOSED_MS - 1, got, sizeof got) == (int)sizeof src);
        CHECK(!csm_token_ok("ABCDEF0123456789abcdef0123456789") && !csm_token_ok("abc") && !csm_token_ok(NULL));
        CHECK(csm_token_take(&t, "desktop:obs", "../../etc/passwd", 5001, got, sizeof got) == -1);
        /* full: the oldest goes */
        char first[33], last[33];
        for (int i = 0; i < CSM_TOKENS; i++) { rnd[0] = (unsigned char)i; csm_token_issue(&t, "desktop:obs", 7, src, sizeof src, 100000 + i, rnd, i ? last : first); }
        rnd[0] = 200;
        CHECK(csm_token_issue(&t, "desktop:obs", 7, src, sizeof src, 100100, rnd, tok) == CSM_OK);
        CHECK(csm_token_take(&t, "desktop:obs", first, 100101, got, sizeof got) == -1);
        CHECK(csm_token_take(&t, "desktop:obs", last, 100101, got, sizeof got) == (int)sizeof src);
        CHECK(csm_token_take(&t, "desktop:obs", tok, 100101, got, 4) == -1);                   /* no room for it */
    }
    {   /* revoked (Claude Security F6/F7): the person's Stop drops that app's tokens only; a lock or cast_end_all every one */
        CastSm t;
        csm_init(&t);
        char src[16] = "a monitor", got[64], ta[33], tb[33], tc[33];
        unsigned char rnd[16] = { 1 };
        CHECK(csm_token_issue(&t, "flatpak:org.chromium.Chromium", 7, src, sizeof src, 1000, rnd, ta) == CSM_OK);
        rnd[0] = 2;
        CHECK(csm_token_issue(&t, "flatpak:org.chromium.Chromium", 7, src, sizeof src, 1000, rnd, tb) == CSM_OK);
        rnd[0] = 3;
        CHECK(csm_token_issue(&t, "desktop:obs", 7, src, sizeof src, 1000, rnd, tc) == CSM_OK);
        CHECK(csm_token_drop(&t, "flatpak:org.chromium.Chromium") == 2);
        CHECK(csm_token_take(&t, "flatpak:org.chromium.Chromium", ta, 1001, got, sizeof got) == -1);   /* dead after Stop */
        CHECK(csm_token_take(&t, "flatpak:org.chromium.Chromium", tb, 1001, got, sizeof got) == -1);
        CHECK(csm_token_drop(&t, "flatpak:org.chromium.Chromium") == 0);
        rnd[0] = 4;
        CHECK(csm_token_issue(&t, "flatpak:org.chromium.Chromium", 7, src, sizeof src, 1000, rnd, ta) == CSM_OK);
        CHECK(csm_token_drop(&t, NULL) == 2);                                                          /* every one */
        CHECK(csm_token_take(&t, "desktop:obs", tc, 1001, got, sizeof got) == -1);
        CHECK(csm_token_take(&t, "flatpak:org.chromium.Chromium", ta, 1001, got, sizeof got) == -1);
    }
    {   /* a program LordOS can't tell (approved 2026-12-29): a token of the bus connection the person answered */
        CastSm t;
        csm_init(&t);
        char src[16] = "a monitor", got[64], ta[33], tb[33], key[CSM_WHO_MAX], other[CSM_WHO_MAX], longer[CSM_WHO_MAX], tiny[8];
        unsigned char rnd[16] = { 9 };
        CHECK(csm_conn_key(":1.10", 4242, key, sizeof key) == 0 && !strcmp(key, "bus::1.10/4242"));
        CHECK(csm_conn_key("", 4242, other, sizeof other) == -1 && !other[0]);
        CHECK(csm_conn_key("com.google.Chrome", 4242, other, sizeof other) == -1 && !other[0]);     /* a name it took: never */
        CHECK(csm_conn_key(":1.10", 0, other, sizeof other) == -1 && !other[0]);                    /* the bus couldn't say */
        CHECK(csm_conn_key(":1.10/4", 4242, other, sizeof other) == -1);
        CHECK(csm_conn_key(":1.10", 4242, tiny, sizeof tiny) == -1 && !tiny[0]);                    /* cut: none */
        /* the same sources, once, and for no other connection, pid or app */
        CHECK(csm_token_issue(&t, key, 3, src, sizeof src, 1000, rnd, ta) == CSM_OK);
        csm_conn_key(":1.1", 4242, other, sizeof other);
        csm_conn_key(":1.10", 4243, longer, sizeof longer);
        CHECK(csm_token_take(&t, other, ta, 1001, got, sizeof got) == -1);
        CHECK(csm_token_take(&t, longer, ta, 1001, got, sizeof got) == -1);
        CHECK(csm_token_take(&t, "desktop:google-chrome", ta, 1001, got, sizeof got) == -1);
        CHECK(csm_token_take(&t, key, ta, 1001, got, sizeof got) == (int)sizeof src && !strcmp(got, src));
        CHECK(csm_token_take(&t, key, ta, 1002, got, sizeof got) == -1);
        /* the time to press Share in the program's own dialog... */
        CHECK(csm_token_issue(&t, key, 3, src, sizeof src, 1000, rnd, ta) == CSM_OK);
        CHECK(csm_token_take(&t, key, ta, 1000 + CSM_TOKEN_MS - 1, got, sizeof got) == (int)sizeof src);
        CHECK(csm_token_issue(&t, key, 3, src, sizeof src, 1000, rnd, ta) == CSM_OK);
        CHECK(csm_token_take(&t, key, ta, 1000 + CSM_TOKEN_MS, got, sizeof got) == -1);
        /* ...and a few seconds once it closed that session, never more than the first time */
        rnd[0] = 10;
        CHECK(csm_token_issue(&t, key, 3, src, sizeof src, 1000, rnd, ta) == CSM_OK);
        rnd[0] = 11;
        CHECK(csm_token_issue(&t, key, 4, src, sizeof src, 1000, rnd, tb) == CSM_OK);
        csm_token_closed(&t, 3, 2000);
        CHECK(csm_token_take(&t, key, ta, 2000 + CSM_TOKEN_CLOSED_MS, got, sizeof got) == -1);
        CHECK(csm_token_take(&t, key, tb, 2000 + CSM_TOKEN_CLOSED_MS, got, sizeof got) == (int)sizeof src);     /* another session's */
        CHECK(csm_token_issue(&t, key, 3, src, sizeof src, 1000, rnd, ta) == CSM_OK);
        csm_token_closed(&t, 3, 1000 + CSM_TOKEN_MS - 1000);
        CHECK(csm_token_take(&t, key, ta, 1000 + CSM_TOKEN_MS, got, sizeof got) == -1);
        /* one share in a real Google Meet, its measured times (Chrome, 2026-12-29): the choice at 12.627 s from its first
         * CreateSession, the preview closed at 17.683 (5.06 s after), Start of the share at 17.825 */
        CHECK(csm_token_issue(&t, key, 3, src, sizeof src, 12627, rnd, ta) == CSM_OK);
        csm_token_closed(&t, 3, 17683);
        CHECK(csm_token_take(&t, key, ta, 17825, got, sizeof got) == (int)sizeof src && !strcmp(got, src));
        /* the connection leaves the bus: its tokens go, and only its own (":1.1" isn't ":1.10") */
        CHECK(csm_token_issue(&t, key, 3, src, sizeof src, 1000, rnd, ta) == CSM_OK);
        CHECK(csm_token_gone(&t, ":1.1") == 0 && csm_token_gone(&t, ":1.10") == 1);
        CHECK(csm_token_take(&t, key, ta, 1001, got, sizeof got) == -1);
        /* Stop drops that connection's; a lock everyone's */
        CHECK(csm_token_issue(&t, key, 3, src, sizeof src, 1000, rnd, ta) == CSM_OK);
        CHECK(csm_token_drop(&t, other) == 0 && csm_token_drop(&t, key) == 1);
        CHECK(csm_token_issue(&t, key, 3, src, sizeof src, 1000, rnd, ta) == CSM_OK);
        CHECK(csm_token_drop(&t, NULL) == 1 && csm_token_take(&t, key, ta, 1001, got, sizeof got) == -1);
    }

    /* ---- the whole screen without asking ---- */
    {
        CsSess w = { .st = CS_CHOOSING, .types = CSM_TYPE_MONITOR };
        CHECK(csm_whole(&w, 1, 1, 1));
        CHECK(!csm_whole(&w, 0, 1, 1) && !csm_whole(&w, 1, 0, 1) && !csm_whole(&w, 1, 1, 0) && !csm_whole(NULL, 1, 1, 1));
        w.types = CSM_TYPE_MONITOR | CSM_TYPE_WINDOW;           /* something is to be chosen */
        CHECK(!csm_whole(&w, 1, 1, 1));
        w.types = CSM_TYPE_WINDOW;
        CHECK(!csm_whole(&w, 1, 1, 1));
        w.types = 0;
        CHECK(!csm_whole(&w, 1, 1, 1));
        w.types = CSM_TYPE_MONITOR; w.st = CS_STARTING;
        CHECK(!csm_whole(&w, 1, 1, 1));
    }

    /* ---- a program that insists ---- */
    CsInsist in;
    int tell;
    memset(&in, 0, sizeof in);
    csm_insist_cancel(&in, "", 0, 1000);
    csm_insist_cancel(&in, "", 0, 20000);
    CHECK(!csm_insist_wait(&in, "", 20001, &tell) && !tell);
    csm_insist_cancel(&in, "", 0, 60000);                          /* the third in a minute */
    CHECK(csm_insist_wait(&in, "", 60001, &tell) && tell && csm_insist_wait(&in, "", 119999, &tell) && !tell);     /* said once */
    CHECK(!csm_insist_wait(&in, "desktop:a", 60001, &tell));    /* nobody else */
    CHECK(!csm_insist_wait(&in, "", 120000, &tell));            /* a minute, no more */
    csm_insist_cancel(&in, "", 0, 120001);
    CHECK(!csm_insist_wait(&in, "", 120002, &tell));            /* and it counts from none again */
    memset(&in, 0, sizeof in);
    for (int i = 0; i < 10; i++) csm_insist_cancel(&in, "a", 0, i * 30000.0 + 1);
    CHECK(!csm_insist_wait(&in, "a", 270002, &tell));           /* two in any minute: never */
    memset(&in, 0, sizeof in);
    csm_insist_cancel(&in, "a", 0, 1); csm_insist_cancel(&in, "a", 0, 2);
    csm_insist_picked(&in, "a");
    csm_insist_cancel(&in, "a", 0, 3); csm_insist_cancel(&in, "a", 0, 4);
    CHECK(!csm_insist_wait(&in, "a", 5, &tell));                /* a choice in between: the count starts again */
    memset(&in, 0, sizeof in);
    for (int i = 0; i < 3; i++) csm_insist_cancel(&in, "held", 0, 10);
    char nm[16];
    for (int i = 0; i < 100; i++) { snprintf(nm, sizeof nm, "x%d", i); csm_insist_cancel(&in, nm, 0, 20); }
    CHECK(in.n == CSM_INSIST_MAX && csm_insist_wait(&in, "held", 30, &tell));   /* many others don't free one that waits */
    /* the ones the person's own press opened weigh a third */
    memset(&in, 0, sizeof in);
    for (int i = 0; i < 8; i++) csm_insist_cancel(&in, "tabs", 1, 100 + i);
    CHECK(!csm_insist_wait(&in, "tabs", 200, &tell));
    csm_insist_cancel(&in, "tabs", 1, 201);
    CHECK(csm_insist_wait(&in, "tabs", 202, &tell) && tell);
    memset(&in, 0, sizeof in);
    for (int i = 0; i < 3; i++) csm_insist_cancel(&in, "both", 1, 100 + i);
    csm_insist_cancel(&in, "both", 0, 110);
    CHECK(!csm_insist_wait(&in, "both", 111, &tell));
    csm_insist_cancel(&in, "both", 0, 112);
    CHECK(csm_insist_wait(&in, "both", 113, &tell));
    /* one that takes its own chooser away: a moment, and with nothing said; a minute the third time, said once; and nobody without a name */
    memset(&in, 0, sizeof in);
    csm_insist_closed(&in, "pid:7", 1000);
    CHECK(csm_insist_wait(&in, "pid:7", 1001, &tell) && !tell && csm_insist_wait(&in, "pid:7", 999 + CSM_CLOSED_MS, &tell) && !tell);
    CHECK(!csm_insist_wait(&in, "pid:7", 1000 + CSM_CLOSED_MS, &tell) && !csm_insist_wait(&in, "pid:8", 1001, &tell));
    csm_insist_closed(&in, "pid:7", 10000); csm_insist_closed(&in, "pid:7", 20000);
    CHECK(csm_insist_wait(&in, "pid:7", 20001, &tell) && tell && csm_insist_wait(&in, "pid:7", 19999 + CSM_INSIST_MS, &tell) && !tell && !csm_insist_wait(&in, "pid:7", 20000 + CSM_INSIST_MS, &tell));
    csm_insist_closed(&in, "", 1); csm_insist_closed(&in, NULL, 1);
    CHECK(!csm_insist_wait(&in, "", 2, &tell));
    csm_insist_cancel(&in, NULL, 0, 30); csm_insist_picked(&in, NULL);
    CHECK(!csm_insist_wait(&in, NULL, 30, &tell));

    printf("castsm-test: %d/%d\n", ok, ok + bad);
    return bad ? 1 : 0;
}
