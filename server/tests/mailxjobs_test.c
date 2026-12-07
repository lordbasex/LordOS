/* mailxjobs_test.c — Mail stage 7's local search never hands a hit to Mail that the person didn't tick in the session's
 * own sheet (src/mail/mailxjobs.c): nothing before the choice, only {name, excerpt} of the ticked hits after it, nothing at
 * all when cancelled or when the owner goes away; one search at a time and a gap between two; another owner takes nothing. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "../src/mail/mailxjobs.h"
#include "../src/mail/mailx.h"
#include "../src/cloud/cloud.h"

#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int fails, checks;
#define CHECK(c, what) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s\n", what); } } while (0)

/* what lord-server would provide */
static char ev_kind[32], ev_json[65536];
static int ev_count;
void brokersrv_shell_event(const char *kind, const char *json) { ev_count++; snprintf(ev_kind, sizeof ev_kind, "%s", kind); snprintf(ev_json, sizeof ev_json, "%s", json); }
int fsops_allowed(const char *real) { (void)real; return 1; }
int fsops_protected(const char *real) { return strstr(real, "/Protected") != NULL; }
void cloud_set_claim(int (*fn)(int, const char *)) { (void)fn; }
char *cloud_mail_accounts(void) { return strdup("[]"); }
int cloud_mail_target(const char *name, char *mount, size_t n, char *code, size_t cn) { (void)name; (void)mount; (void)n; snprintf(code, cn, "cloud.notFound"); return -1; }
char *cloud_link(const char *path, const char *expire, int *req) { (void)path; (void)expire; *req = 0; return strdup("{\"error\":\"cloud.failed\"}"); }

static char home[PATH_MAX];
static void put(const char *rel, const char *text) {
    char p[PATH_MAX * 2];
    snprintf(p, sizeof p, "%s/%s", home, rel);
    int f = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (f < 0 || write(f, text, strlen(text)) < 0) exit(2);
    close(f);
}

/* polls take until the sheet is announced (events > before) or an answer comes; the answer or NULL */
static char *wait_event(int owner, int id, int before) {
    for (int i = 0; i < 200; i++) {
        char *r = mailx_take(owner, id);
        if (r) return r;
        if (ev_count > before) return NULL;
        usleep(20000);
    }
    return strdup("TIMEOUT");
}

int main(void) {
    snprintf(home, sizeof home, "/tmp/mailxjobs-test-%d", (int)getpid());
    mkdir(home, 0700);
    char d[PATH_MAX * 2];
    snprintf(d, sizeof d, "%s/Notes", home); mkdir(d, 0700);
    snprintf(d, sizeof d, "%s/Protected", home); mkdir(d, 0700);
    put("Notes/plan.md", "The secret budget is 42 million.\n");
    put("Notes/other.md", "Budget notes for the picnic.\n");
    put("Protected/budget.md", "budget hidden");
    setenv("HOME", home, 1);
    mailx_init();
    char code[40] = "";

    int id = mailx_search_start(1, "budget", code, sizeof code);
    CHECK(id > 0, "a search starts");
    CHECK(mailx_search_start(1, "other", code, sizeof code) < 0 && !strcmp(code, "busy"), "one search at a time per owner");
    char *r = wait_event(1, id, 0);
    CHECK(!r && ev_count == 1 && !strcmp(ev_kind, "mailpick"), "the session's sheet is announced, Mail gets nothing");
    CHECK(strstr(ev_json, "\"app\":\"mail\"") && strstr(ev_json, "\"query\":\"budget\"") && strstr(ev_json, "Notes/plan.md") && strstr(ev_json, "Notes/other.md") &&
          strstr(ev_json, "42 million") && !strstr(ev_json, "Protected"), "the sheet has the hits (the session only), protected paths left out");
    r = mailx_take(1, id);
    CHECK(!r, "still nothing for Mail while the sheet is open");
    r = mailx_take(2, id);
    CHECK(r && strstr(r, "unknown"), "another owner has no such job");
    free(r);
    /* which index is plan.md in the sheet? */
    const char *pp = strstr(ev_json, "Notes/plan.md"), *po = strstr(ev_json, "Notes/other.md");
    int plan = pp < po ? 0 : 1;
    int pick[4] = { plan, 99, -1, plan };
    mailx_pick_resolve(id + 1000, pick, 1, 0);
    CHECK(!mailx_take(1, id), "an answer for another id changes nothing");
    mailx_pick_resolve(id, pick, 4, 0);
    r = mailx_take(1, id);
    CHECK(r && strstr(r, "\"name\":\"plan.md\"") && strstr(r, "42 million"), "the ticked hit's name and excerpt");
    CHECK(r && !strstr(r, "other.md") && !strstr(r, "picnic"), "nothing of the hit not ticked");
    CHECK(r && !strstr(r, "\"path\"") && !strstr(r, "Notes/"), "no path");
    { int c = 0; for (const char *p = r; p && (p = strstr(p, "\"name\"")); p++) c++; CHECK(c == 1, "an index twice or out of range adds nothing"); }
    free(r);
    r = mailx_take(1, id);
    CHECK(r && strstr(r, "unknown"), "taken once");
    free(r);

    CHECK(mailx_search_start(1, "budget", code, sizeof code) < 0 && !strcmp(code, "busy"), "a gap between two searches of one owner");
    CHECK(mailx_search_start(3, "budget", code, sizeof code) > 0, "another owner is not held back");
    sleep(MX_SEARCH_GAP + 1);

    /* cancelled: nothing at all */
    int before = ev_count;
    id = mailx_search_start(1, "budget", code, sizeof code);
    r = wait_event(1, id, before);
    CHECK(id > 0 && !r && ev_count == before + 1, "a second sheet");
    mailx_pick_resolve(id, NULL, 0, 1);
    r = mailx_take(1, id);
    CHECK(r && strstr(r, "\"cancelled\":true") && !strstr(r, "plan") && !strstr(r, "million") && !strstr(r, "name"), "cancelled: no hit at all");
    free(r);
    sleep(MX_SEARCH_GAP + 1);

    /* nothing ticked: the same */
    before = ev_count;
    id = mailx_search_start(1, "budget", code, sizeof code);
    r = wait_event(1, id, before);
    int none[1] = { 0 };
    mailx_pick_resolve(id, none, 0, 0);
    r = mailx_take(1, id);
    CHECK(r && strstr(r, "\"cancelled\":true") && !strstr(r, "name"), "nothing ticked: no hit at all");
    free(r);
    sleep(MX_SEARCH_GAP + 1);

    /* a query with no match still goes through the sheet: Mail can't learn what exists without the person seeing it */
    before = ev_count;
    id = mailx_search_start(1, "zzzz-no-such-word", code, sizeof code);
    r = wait_event(1, id, before);
    CHECK(!r && ev_count == before + 1 && strstr(ev_json, "\"hits\":[]"), "no match: still the sheet, nothing for Mail");
    /* the owner goes away with the sheet open: the sheet is closed and the job dropped */
    before = ev_count;
    mailx_drop_owner(1);
    CHECK(ev_count == before + 1 && strstr(ev_json, "\"closed\":true"), "the owner went away: the sheet closes");
    r = mailx_take(1, id);
    CHECK(r && strstr(r, "unknown"), "and its job is gone");
    free(r);
    /* an answer before the sheet was announced is ignored */
    sleep(MX_SEARCH_GAP + 1);
    id = mailx_search_start(1, "budget", code, sizeof code);
    usleep(300000);                                   /* the walk is done, take not called yet: not announced */
    int zero[1] = { 0 };
    before = ev_count;
    mailx_pick_resolve(id, zero, 1, 0);
    r = wait_event(1, id, before);
    CHECK(!r && ev_count == before + 1, "an answer before the sheet is ignored; the sheet still opens");
    mailx_drop_owner(1);
    mailx_drop_owner(3);

    CHECK(mailx_search_start(4, "x", code, sizeof code) < 0 && !strcmp(code, "badQuery"), "a bad query");

    char cmd[PATH_MAX + 32];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", home);
    if (system(cmd)) { /* best effort */ }
    printf("mailxjobs-test: %d/%d checks passed\n", checks - fails, checks);
    return fails ? 1 : 0;
}
