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
static int emit(const char *app, const char *kind, const char *d) { return handsapp_emit(HANDSAPP_BROKER, app, kind, d, 0, now); }
static int emit_agent(const char *app, const char *kind, const char *d) { return handsapp_emit(HANDSAPP_BROKER, app, kind, d, 1, now); }
static int msg(const char *app, const char *m) { return handsapp_message(HANDSAPP_BROKER, app, m, strlen(m), 0, now); }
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
    CHECK(emit("passwords", "sync-finished", "acct=0") == HANDSAPP_REFUSED && emit("store", "page-changed", "page=home") == HANDSAPP_REFUSED
          && handsapp_emit(HANDSAPP_SHELL, "store", "page-changed", "page=home", 0, now) == HANDSAPP_REFUSED
          && handsapp_emit(HANDSAPP_SHELL, "passwords", "list-loaded", "count=1", 0, now) == HANDSAPP_REFUSED, "an app with no table (a person-only app has none)");
    CHECK(emit("", "sync-finished", NULL) == HANDSAPP_REFUSED && emit(NULL, "sync-finished", NULL) == HANDSAPP_REFUSED, "no app");
    CHECK(handsapp_emit(HANDSAPP_SHELL, "mail", "sync-finished", "acct=0", 0, now) == HANDSAPP_REFUSED, "an isolated app's name from the shell's side");
    CHECK(emit("files", "folder-loaded", "count=1") == HANDSAPP_REFUSED, "a shell app's name through the broker");
    CHECK(handsapp_emit(HANDSAPP_SHELL, "files", "folder-loaded", "count=12,place=home", 0, now) == HANDSAPP_OK, "the shell's own app");
    CHECK(emit("mail", "folder-loaded", "count=1") == HANDSAPP_REFUSED, "another app's kind");

    /* the other apps (docs/HANDS.md "App events"): each through its own way in, with its own words only */
#define SH(app, kind, d) handsapp_emit(HANDSAPP_SHELL, app, kind, d, 0, now)
    CHECK(emit("calendar", "view-changed", "view=week") == HANDSAPP_OK && emit("calendar", "events-loaded", "count=99999,view=month") == HANDSAPP_OK
          && emit("calendar", "editor-opened", "mode=new") == HANDSAPP_OK && emit("calendar", "editor-closed", NULL) == HANDSAPP_OK
          && emit("calendar", "event-saved", "op=create,by=person") == HANDSAPP_OK && emit("calendar", "event-deleted", "by=person") == HANDSAPP_OK
          && emit("calendar", "calendar-changed", "op=delete,by=person") == HANDSAPP_OK && emit("calendar", "change-failed", "op=save,by=person") == HANDSAPP_OK
          && emit("calendar", "load-failed", NULL) == HANDSAPP_OK, "Calendar's kinds");
    CHECK(emit("calendar", "view-changed", "view=year") == HANDSAPP_REFUSED && emit("calendar", "events-loaded", "count=100000") == HANDSAPP_REFUSED
          && emit("calendar", "event-saved", "title=Dentist") == HANDSAPP_REFUSED && emit("calendar", "event-saved", "op=Dentist") == HANDSAPP_REFUSED
          && emit("calendar", "view-changed", "view=2026-12-03") == HANDSAPP_REFUSED && emit("calendar", "calendar-changed", "op=Work") == HANDSAPP_REFUSED
          && SH("calendar", "view-changed", "view=week") == HANDSAPP_REFUSED, "Calendar: no title, date or calendar name fits, and never from the shell's side");
    CHECK(emit("contacts", "list-loaded", "count=120,view=search") == HANDSAPP_OK && emit("contacts", "contact-opened", NULL) == HANDSAPP_OK
          && emit("contacts", "editor-opened", "mode=edit") == HANDSAPP_OK && emit("contacts", "editor-closed", NULL) == HANDSAPP_OK
          && emit("contacts", "contact-saved", "op=update,kind=group,by=person") == HANDSAPP_OK && emit("contacts", "contact-deleted", "by=person") == HANDSAPP_OK
          && emit("contacts", "import-finished", "count=40,by=person") == HANDSAPP_OK && emit("contacts", "change-failed", "op=import,by=person") == HANDSAPP_OK
          && emit("contacts", "load-failed", NULL) == HANDSAPP_OK, "Contacts' kinds");
    CHECK(emit("contacts", "contact-opened", "name=ana") == HANDSAPP_REFUSED && emit("contacts", "list-loaded", "view=ana") == HANDSAPP_REFUSED
          && emit("contacts", "contact-saved", "kind=ana@example.com") == HANDSAPP_REFUSED && emit("contacts", "list-loaded", "query=ana") == HANDSAPP_REFUSED
          && emit("contacts", "event-saved", "op=create") == HANDSAPP_REFUSED, "Contacts: no name, address or search fits, nor Calendar's kinds");
    CHECK(SH("notes", "list-loaded", "count=12") == HANDSAPP_OK && SH("notes", "note-opened", "mode=edit") == HANDSAPP_OK && SH("notes", "note-created", "by=person") == HANDSAPP_OK
          && SH("notes", "note-deleted", "result=ok,by=person") == HANDSAPP_OK && SH("notes", "note-saved", NULL) == HANDSAPP_OK && SH("notes", "save-failed", NULL) == HANDSAPP_OK
          && SH("notes", "import-finished", "count=2,failed=1,by=person") == HANDSAPP_OK, "Notes' kinds");
    CHECK(SH("notes", "note-opened", "title=shopping") == HANDSAPP_REFUSED && SH("notes", "note-opened", "mode=shopping") == HANDSAPP_REFUSED
          && SH("notes", "note-saved", "by=person") == HANDSAPP_REFUSED && SH("notes", "import-finished", "count=1000") == HANDSAPP_REFUSED
          && emit("notes", "note-saved", NULL) == HANDSAPP_REFUSED, "Notes: no title fits, a save says nobody, and never through the broker");
    CHECK(SH("terminal", "tab-opened", "tabs=2") == HANDSAPP_OK && SH("terminal", "tab-closed", "tabs=0") == HANDSAPP_OK
          && SH("terminal", "command-finished", "exit=ok") == HANDSAPP_OK && SH("terminal", "command-finished", "exit=failed") == HANDSAPP_OK, "the Terminal's kinds");
    CHECK(SH("terminal", "command-finished", "exit=127") == HANDSAPP_REFUSED && SH("terminal", "command-finished", "cmd=ls") == HANDSAPP_REFUSED
          && SH("terminal", "command-finished", "exit=ok,cwd=home") == HANDSAPP_REFUSED && SH("terminal", "tab-opened", "title=ssh") == HANDSAPP_REFUSED
          && SH("terminal", "tab-opened", "tabs=100") == HANDSAPP_REFUSED && SH("terminal", "secret-asked", NULL) == HANDSAPP_REFUSED
          && SH("terminal", "output", NULL) == HANDSAPP_REFUSED, "the Terminal: only ok or failed, never a command, an exit number, a folder, a title or the vault bars");
    CHECK(SH("settings", "page-changed", "page=appearance") == HANDSAPP_OK && SH("settings", "page-changed", "page=ai") == HANDSAPP_OK
          && SH("settings", "search-finished", "count=3") == HANDSAPP_OK, "Settings' kinds");
    const char *denied[] = { "network", "sharing", "cloud", "privacy", "users", "webapps", "flatpak", "updates", "session", "hands", NULL };
    for (int i = 0; denied[i]; i++) {
        char d[48];
        snprintf(d, sizeof d, "page=%s", denied[i]);
        CHECK(SH("settings", "page-changed", d) == HANDSAPP_REFUSED, "Settings: a person-only page has no word: [%s]", denied[i]);
    }
    CHECK(SH("settings", "search-finished", "query=wifi") == HANDSAPP_REFUSED && SH("settings", "page-changed", "page=appearance,by=person") == HANDSAPP_REFUSED, "Settings: no search text, no by");
    CHECK(SH("editor", "file-opened", "tabs=3,by=person") == HANDSAPP_OK && SH("editor", "open-failed", "by=person") == HANDSAPP_OK && SH("editor", "file-saved", "by=person") == HANDSAPP_OK
          && SH("editor", "save-failed", "by=person") == HANDSAPP_OK && SH("editor", "tab-closed", "tabs=1,by=person") == HANDSAPP_OK, "the Editor's kinds");
    CHECK(SH("editor", "file-saved", "name=notes.txt") == HANDSAPP_REFUSED && SH("editor", "file-opened", "path=/home/x") == HANDSAPP_REFUSED
          && SH("editor", "file-opened", "lang=c") == HANDSAPP_REFUSED && SH("editor", "file-saved", "by=hands") == HANDSAPP_REFUSED, "the Editor: no name, path or language fits; hands is not its to say");
    CHECK(SH("files", "trash-finished", "op=trash,count=3,failed=0,by=person") == HANDSAPP_OK && SH("files", "trash-finished", "op=restore,count=1,failed=1") == HANDSAPP_OK
          && SH("files", "trash-finished", "op=delete,count=1") == HANDSAPP_REFUSED && SH("files", "trash-finished", "op=empty") == HANDSAPP_REFUSED,
          "Files: to the Trash and back; deleting for good and emptying it have no word");
    CHECK(handsapp_emit(HANDSAPP_SHELL, "editor", "file-saved", "by=person", 1, now) == HANDSAPP_OK && has("\"src\":\"editor\",\"kind\":\"file-saved\",\"detail\":\"by=hands\""),
          "the agent's input last: the Editor's save is recorded as by=hands");
    CHECK(handsapp_emit(HANDSAPP_SHELL, "terminal", "command-finished", "exit=ok", 1, now) == HANDSAPP_OK && has("\"kind\":\"command-finished\",\"detail\":\"exit=ok\""),
          "a kind without by is never stamped (the Terminal says nobody)");
    CHECK(!has("Dentist") && !has("ana") && !has("shopping") && !has("notes.txt") && !has("wifi") && !has("cmd="), "none of the refused content reached the ring");
    handsapp_reset();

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

    /* who caused it: person, rule or alma are the app's to say; hands is lord-server's */
    CHECK(emit("mail", "messages-moved", "count=1,to=trash,by=person") == HANDSAPP_OK && has("count=1,to=trash,by=person"), "by=person, the person's own input last");
    CHECK(emit("mail", "messages-moved", "count=2,by=rule") == HANDSAPP_OK && emit("mail", "messages-marked", "by=alma") == HANDSAPP_OK, "by=rule and by=alma");
    CHECK(emit("mail", "messages-moved", "count=1,by=hands") == HANDSAPP_REFUSED && emit("mail", "messages-moved", "by=hands,count=1") == HANDSAPP_REFUSED
          && emit("mail", "draft-saved", "by=hands") == HANDSAPP_REFUSED && emit_agent("mail", "draft-saved", "by=hands") == HANDSAPP_REFUSED,
          "an app that says by=hands is refused, agent or not");
    CHECK(msg("mail", "messages-deleted count=1,by=hands") == HANDSAPP_REFUSED, "over the broker's message too");
    CHECK(emit("mail", "messages-moved", "by=agent") == HANDSAPP_REFUSED && emit("mail", "messages-moved", "by=") == HANDSAPP_REFUSED
          && emit("mail", "messages-moved", "by=3f2a9c1e") == HANDSAPP_REFUSED, "by is one of the closed words, never an id");
    CHECK(emit("mail", "list-loaded", "count=1,by=person") == HANDSAPP_REFUSED, "a kind that reports no change has no by");
    CHECK(emit_agent("mail", "messages-moved", "count=3,to=trash,by=person") == HANDSAPP_OK && has("count=3,to=trash,by=hands"), "the agent's input last: by=person is recorded as by=hands");
    CHECK(emit_agent("mail", "messages-deleted", "by=person,count=4") == HANDSAPP_OK && has("by=hands,count=4"), "wherever the key is");
    CHECK(emit_agent("mail", "messages-deleted", "count=5") == HANDSAPP_OK && has("count=5,by=hands"), "none said: by=hands is added");
    CHECK(emit_agent("mail", "compose-closed", NULL) == HANDSAPP_OK && has("\"kind\":\"compose-closed\",\"detail\":\"by=hands\""), "to a kind with no other detail too");
    CHECK(emit_agent("mail", "messages-moved", "count=6,by=rule") == HANDSAPP_OK && has("count=6,by=rule"), "a rule's work keeps its word under the agent's input");
    CHECK(emit_agent("mail", "messages-marked", "count=7,by=alma") == HANDSAPP_OK && has("count=7,by=alma"), "Alma's too");
    CHECK(emit_agent("mail", "list-loaded", "count=8") == HANDSAPP_OK && has("\"detail\":\"count=8\""), "a kind without by is never stamped");
    CHECK(handsapp_emit(HANDSAPP_SHELL, "files", "transfer-finished", "op=copy,count=2,failed=0,by=person", 1, now) == HANDSAPP_OK && has("op=copy,count=2,failed=0,by=hands"), "the shell's apps the same");
    CHECK(handsapp_message(HANDSAPP_BROKER, "mail", "send-accepted by=person", 23, 1, now) == HANDSAPP_OK && has("\"kind\":\"send-accepted\",\"detail\":\"by=hands\""), "and the broker's message");
    CHECK(emit_agent("mail", "new-mail", "acct=63,count=9999,folder=archive") == HANDSAPP_OK, "the longest detail still fits");
    CHECK(emit_agent("mail", "change-failed", "op=delete,why=not-found,by=person") == HANDSAPP_OK && has("op=delete,why=not-found,by=hands"), "a failure's by");
    handsapp_reset();

    /* the broker's message */
    CHECK(msg("mail", "sync-started acct=2") == HANDSAPP_OK && has("\"kind\":\"sync-started\",\"detail\":\"acct=2\""), "kind and detail");
    CHECK(msg("mail", "compose-closed") == HANDSAPP_OK, "a kind alone");
    CHECK(msg("mail", "sync-started  acct=2") == HANDSAPP_REFUSED && msg("mail", " sync-started") == HANDSAPP_REFUSED && msg("mail", "sync-started ") == HANDSAPP_REFUSED,
          "one space, no more");
    CHECK(handsapp_message(HANDSAPP_BROKER, "mail", "", 0, 0, now) == HANDSAPP_REFUSED && handsapp_message(HANDSAPP_BROKER, "mail", NULL, 3, 0, now) == HANDSAPP_REFUSED, "an empty message");
    CHECK(handsapp_message(HANDSAPP_BROKER, "mail", "compose-closed\0x", 16, 0, now) == HANDSAPP_REFUSED, "a NUL inside");
    CHECK(handsapp_message(HANDSAPP_BROKER, "mail", longd, HANDSAPP_MSG + 1, 0, now) == HANDSAPP_REFUSED, "over the limit");
    /* not NUL-terminated: only len bytes are read (ASan sees an overread) */
    char *heap = malloc(14);
    memcpy(heap, "compose-closed", 14);
    CHECK(handsapp_message(HANDSAPP_BROKER, "mail", heap, 14, 0, now) == HANDSAPP_OK, "len bytes, no terminator needed");
    free(heap);

    /* the rate limit: per app, a burst then HANDSAPP_RATE a second */
    handsapp_reset();
    now = 100000;
    int ok = 0, limited = 0;
    for (int i = 0; i < 200; i++) { int r = emit("mail", "draft-saved", NULL); if (r == HANDSAPP_OK) ok++; else if (r == HANDSAPP_LIMITED) limited++; }
    CHECK(ok == (int)HANDSAPP_BURST && limited == 200 - ok, "a burst of %d then limited (%d ok, %d limited)", (int)HANDSAPP_BURST, ok, limited);
    CHECK(handsapp_emit(HANDSAPP_SHELL, "files", "folder-failed", NULL, 0, now) == HANDSAPP_OK, "another app has its own bucket");
    CHECK(emit("mail", "nonsense", NULL) == HANDSAPP_REFUSED, "a refused one says refused, limited or not");
    now += 1000;
    ok = 0;
    for (int i = 0; i < 200; i++) if (emit("mail", "draft-saved", NULL) == HANDSAPP_OK) ok++;
    CHECK(ok == (int)HANDSAPP_RATE, "a second later: %d more (got %d)", (int)HANDSAPP_RATE, ok);
    now -= 5000;                        /* a clock going back gives nothing */
    CHECK(emit("mail", "draft-saved", NULL) == HANDSAPP_LIMITED, "a clock going back gives no tokens");

    /* QA ws219 (EV-1): Mail said "list-loaded count=14864,view=unified" at every reload, several a second for minutes.
     * The same event again is one place in the ring with a count, and whatever else happened is still there to read. */
    handsev_enable(0);
    handsev_enable(1);
    handsapp_reset();
    now += 100000;
    unsigned long long flood0 = handsev_last();
    CHECK(handsapp_emit(HANDSAPP_SHELL, "notes", "note-saved", NULL, 0, now) == HANDSAPP_OK && emit("mail", "sync-started", "acct=0") == HANDSAPP_OK, "two events of another kind first");
    ok = 0;
    for (int i = 0; i < 600; i++) { now += 250; if (emit("mail", "list-loaded", "count=14864,view=unified") == HANDSAPP_OK) ok++; }
    CHECK(ok == 600, "600 reloads at four a second are all taken (%d)", ok);
    {
        char *j = handsev_since(flood0, 0);
        int n = 0;
        for (const char *q = j; q && (q = strstr(q, "\"seq\":")); q++) n++;
        CHECK(j && n == 3 && strstr(j, "note-saved") && strstr(j, "sync-started") && strstr(j, "\"detail\":\"count=14864,view=unified\",\"n\":600") && strstr(j, "\"missed\":0"),
              "and they are one event with n 600; the note saved and the sync are still in the ring, nothing missed: %s", j ? j : "");
        free(j);
    }

    /* off again: the ring is emptied and nothing more is taken */
    handsev_enable(0);
    CHECK(emit("mail", "draft-saved", NULL) == HANDSAPP_OFF && !has("draft-saved"), "off: dropped, the ring empty");

    /* the table as text: every line is "<app> <kind> …", and every word in it passes handsev's alphabet */
    char *tab = handsapp_table();
    CHECK(tab && strstr(tab, "mail sync-finished acct:#63\n") && strstr(tab, "mail service-ready\n") && strstr(tab, "mail draft-saved by:person|rule|alma|hands\n"), "the table as text");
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
            int where = !strcmp(app, "mail") || !strcmp(app, "calendar") || !strcmp(app, "contacts") ? HANDSAPP_BROKER : HANDSAPP_SHELL;
            if (handsapp_emit(where, app, kind, NULL, 0, now) != HANDSAPP_OK) bad_lines++;
        }
        s = e + 1;
    }
    CHECK(lines > 60 && !bad_lines, "every kind of the table reaches the ring (%d kinds, %d refused)", lines, bad_lines);
    free(tab);
    handsev_enable(0);

    printf("handsapp-test: %d passed, %d failed\n", pass, fail);
    return fail ? 1 : 0;
}
