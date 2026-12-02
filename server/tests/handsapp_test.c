/* handsapp_test.c — what an app may tell Hands' events bus (src/hands/handsapp.c): the closed table, per app. */
#include "../src/hands/handsapp.h"
#include "../src/hands/handsev.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int pass, fail;
#define CHECK(c, ...) do { if (c) pass++; else { fail++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static double now;
static double clk(void) { return now; }
static int emit(const char *app, const char *kind, const char *d) { return handsapp_emit(HANDSAPP_BROKER, app, kind, d, now); }
static int msg(const char *app, const char *m) { return handsapp_message(HANDSAPP_BROKER, app, m, strlen(m), now); }
static int has(const char *needle) {
    char *j = handsev_since(0, 0);
    int r = j && strstr(j, needle) != NULL;
    free(j);
    return r;
}

int main(int argc, char **argv) {
    /* --check <app> <kind> <detail>: the table's answer for one event (tests/mail_hands_events_test.mjs: what Mail's JS
     * makes is what lord-server takes); the broker's side first, then the shell's */
    if (argc == 5 && !strcmp(argv[1], "--check"))
        return handsapp_check(HANDSAPP_BROKER, argv[2], argv[3], argv[4]) && handsapp_check(HANDSAPP_SHELL, argv[2], argv[3], argv[4]) ? 1 : 0;
    handsev_clock(clk);

    /* Hands off: dropped before anything is looked at, even what the table would refuse */
    handsev_enable(0);
    CHECK(emit("mail", "sync-finished", "acct=0") == HANDSAPP_OFF, "off: a good event is dropped");
    CHECK(emit("nobody", "x", "y") == HANDSAPP_OFF, "off: a bad one too, unseen");
    CHECK(msg("mail", "sync-finished acct=0") == HANDSAPP_OFF, "off: the broker's message");
    CHECK(handsev_last() == 0, "off: nothing recorded");

    handsev_enable(1);
    handsapp_reset();

    /* the table */
    CHECK(emit("mail", "sync-finished", "acct=0") == HANDSAPP_OK, "a kind with its key");
    CHECK(has("\"src\":\"mail\",\"kind\":\"sync-finished\",\"detail\":\"acct=0\""), "recorded with the app's own id as its source");
    CHECK(emit("mail", "service-ready", NULL) == HANDSAPP_OK && emit("mail", "service-ready", "") == HANDSAPP_OK, "a kind with no detail");
    CHECK(emit("mail", "messages-moved", "count=3,to=trash") == HANDSAPP_OK, "two keys");
    CHECK(emit("mail", "messages-moved", "to=archive") == HANDSAPP_OK, "a key may be left out");
    CHECK(emit("mail", "new-mail", "acct=63,count=9999,folder=inbox") == HANDSAPP_OK, "numbers at their bounds");
    CHECK(emit("mail", "message-opened", "attachments=0,safety=danger") == HANDSAPP_OK, "zero and a closed word");

    /* the app */
    CHECK(emit("calendar", "sync-finished", "acct=0") == HANDSAPP_REFUSED, "an app with no table");
    CHECK(emit("", "sync-finished", NULL) == HANDSAPP_REFUSED && emit(NULL, "sync-finished", NULL) == HANDSAPP_REFUSED, "no app");
    CHECK(handsapp_emit(HANDSAPP_SHELL, "mail", "sync-finished", "acct=0", now) == HANDSAPP_REFUSED, "an isolated app's name from the shell's side");
    CHECK(emit("files", "folder-loaded", "count=1") == HANDSAPP_REFUSED, "a shell app's name through the broker");
    CHECK(handsapp_emit(HANDSAPP_SHELL, "files", "folder-loaded", "count=12,place=home", now) == HANDSAPP_OK, "the shell's own app");
    CHECK(emit("mail", "folder-loaded", "count=1") == HANDSAPP_REFUSED, "another app's kind");

    /* the kind */
    const char *kinds[] = { "", "sync", "sync-finishedx", "SYNC-FINISHED", "sync finished", "sync-finished\n", "../x", "sync-finished,acct=0", NULL };
    for (int i = 0; kinds[i]; i++) CHECK(emit("mail", kinds[i], NULL) == HANDSAPP_REFUSED, "an unknown kind refused: [%s]", kinds[i]);
    CHECK(emit("mail", NULL, NULL) == HANDSAPP_REFUSED, "no kind");

    /* the detail: nothing that looks like content fits */
    const char *bad[] = {
        "subject=hello",                    /* a key the kind doesn't have */
        "acct=someone@example.com",         /* an address where a number goes */
        "acct=64", "acct=-1", "acct=1.5", "acct=01", "acct=1234567", "acct=", "acct", "=1", "acct==1",
        "acct=0,acct=1",                    /* a key twice */
        "acct=0,", ",acct=0", "acct=0,,why=auth", "acct=0 ",
        "acct=0,why=the server said no",    /* a word outside the closed list */
        "acct=0,why=AUTH", "acct=0,why=auth|cert", "acct=0,why=aut",
        "acct=0;why=auth", "acct=0,why=auth\n",
        NULL };
    for (int i = 0; bad[i]; i++) CHECK(emit("mail", "sync-failed", bad[i]) == HANDSAPP_REFUSED, "a detail refused: [%s]", bad[i]);
    CHECK(emit("mail", "service-ready", "acct=0") == HANDSAPP_REFUSED, "a detail on a kind that has none");
    CHECK(emit("mail", "messages-moved", "to=Invoices") == HANDSAPP_REFUSED, "a folder's own name is not a role");
    CHECK(emit("mail", "dialog-opened", "id=password") == HANDSAPP_REFUSED && emit("mail", "dialog-opened", "id=accounts") == HANDSAPP_REFUSED,
          "a person-only dialog has no word");
    CHECK(emit("mail", "settings-page", "page=security") == HANDSAPP_REFUSED && emit("mail", "settings-page", "page=labels") == HANDSAPP_OK,
          "a person-only Settings page has no word");
    char five[] = "acct=0,count=1,folder=inbox,acct2=0,x=1";
    CHECK(emit("mail", "new-mail", five) == HANDSAPP_REFUSED, "too many keys");
    char longd[400];
    memset(longd, 'a', sizeof longd - 1);
    longd[sizeof longd - 1] = 0;
    CHECK(emit("mail", "sync-failed", longd) == HANDSAPP_REFUSED, "a long detail");
    CHECK(!has("example.com") && !has("Invoices") && !has("hello") && !has("server said"), "none of it reached the ring");

    /* the broker's message */
    CHECK(msg("mail", "sync-started acct=2") == HANDSAPP_OK && has("\"kind\":\"sync-started\",\"detail\":\"acct=2\""), "kind and detail");
    CHECK(msg("mail", "compose-closed") == HANDSAPP_OK, "a kind alone");
    CHECK(msg("mail", "sync-started  acct=2") == HANDSAPP_REFUSED && msg("mail", " sync-started") == HANDSAPP_REFUSED && msg("mail", "sync-started ") == HANDSAPP_REFUSED,
          "one space, no more");
    CHECK(handsapp_message(HANDSAPP_BROKER, "mail", "", 0, now) == HANDSAPP_REFUSED && handsapp_message(HANDSAPP_BROKER, "mail", NULL, 3, now) == HANDSAPP_REFUSED, "an empty message");
    CHECK(handsapp_message(HANDSAPP_BROKER, "mail", "compose-closed\0x", 16, now) == HANDSAPP_REFUSED, "a NUL inside");
    CHECK(handsapp_message(HANDSAPP_BROKER, "mail", longd, HANDSAPP_MSG + 1, now) == HANDSAPP_REFUSED, "over the limit");
    /* not NUL-terminated: only len bytes are read (ASan sees an overread) */
    char *heap = malloc(14);
    memcpy(heap, "compose-closed", 14);
    CHECK(handsapp_message(HANDSAPP_BROKER, "mail", heap, 14, now) == HANDSAPP_OK, "len bytes, no terminator needed");
    free(heap);

    /* the rate limit: per app, a burst then HANDSAPP_RATE a second */
    handsapp_reset();
    now = 100000;
    int ok = 0, limited = 0;
    for (int i = 0; i < 200; i++) { int r = emit("mail", "draft-saved", NULL); if (r == HANDSAPP_OK) ok++; else if (r == HANDSAPP_LIMITED) limited++; }
    CHECK(ok == (int)HANDSAPP_BURST && limited == 200 - ok, "a burst of %d then limited (%d ok, %d limited)", (int)HANDSAPP_BURST, ok, limited);
    CHECK(handsapp_emit(HANDSAPP_SHELL, "files", "folder-failed", NULL, now) == HANDSAPP_OK, "another app has its own bucket");
    CHECK(emit("mail", "nonsense", NULL) == HANDSAPP_REFUSED, "a refused one says refused, limited or not");
    now += 1000;
    ok = 0;
    for (int i = 0; i < 200; i++) if (emit("mail", "draft-saved", NULL) == HANDSAPP_OK) ok++;
    CHECK(ok == (int)HANDSAPP_RATE, "a second later: %d more (got %d)", (int)HANDSAPP_RATE, ok);
    now -= 5000;                        /* a clock going back gives nothing */
    CHECK(emit("mail", "draft-saved", NULL) == HANDSAPP_LIMITED, "a clock going back gives no tokens");

    /* off again: the ring is emptied and nothing more is taken */
    handsev_enable(0);
    CHECK(emit("mail", "draft-saved", NULL) == HANDSAPP_OFF && !has("draft-saved"), "off: dropped, the ring empty");

    /* the table as text: every line is "<app> <kind> …", and every word in it passes handsev's alphabet */
    char *tab = handsapp_table();
    CHECK(tab && strstr(tab, "mail sync-finished acct:#63\n") && strstr(tab, "mail service-ready\n"), "the table as text");
    handsev_enable(1);
    handsapp_reset();
    now += 100000;
    int lines = 0, bad_lines = 0;
    for (char *s = tab; s && *s;) {
        char *e = strchr(s, '\n');
        *e = 0;
        char app[32], kind[40];
        if (sscanf(s, "%31s %39s", app, kind) == 2) {
            lines++;
            now += 1000;
            int where = !strcmp(app, "mail") ? HANDSAPP_BROKER : HANDSAPP_SHELL;
            if (handsapp_emit(where, app, kind, NULL, now) != HANDSAPP_OK) bad_lines++;
        }
        s = e + 1;
    }
    CHECK(lines > 30 && !bad_lines, "every kind of the table reaches the ring (%d kinds, %d refused)", lines, bad_lines);
    free(tab);
    handsev_enable(0);

    printf("handsapp-test: %d passed, %d failed\n", pass, fail);
    return fail ? 1 : 0;
}
