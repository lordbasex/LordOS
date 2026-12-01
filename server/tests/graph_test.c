/* graph_test.c — the pure part of Mail's Microsoft Graph support (src/mail/graphp.c, Mail roadmap stage 5): ids and
 * the links a server hands back, times, collections, delta pages into iCalendar/vCard and back, recurrence, automatic
 * replies, server rules (forwarding is never written and locks a rule), scheduled send's pieces; and a fuzz loop that
 * feeds every reader mutated server answers. `make mail-asan` runs it under AddressSanitizer + UBSan. */
#include "mail/graphp.h"
#include "mail/ical.h"
#include "mail/vcard.h"
#include "sec/json.h"
#include "doc/wire.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
#define CHECKS(a, b) do { checks++; if (strcmp((a), (b))) { fails++; fprintf(stderr, "FAIL %s:%d: \"%s\" != \"%s\"\n", __FILE__, __LINE__, (a), (b)); } } while (0)

static unsigned long long rng = 88172645463325252ull;
static unsigned rnd(void) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return (unsigned)rng; }

static char *mutate(const char *s, size_t n, size_t *olen) {
    size_t cap = n * 2 + 64;
    char *o = malloc(cap);
    memcpy(o, s, n);
    size_t len = n;
    int k = 1 + (int)(rnd() % 8);
    static const char tokens[][8] = { "\"", "{", "}", "[", "]", ":", ",", "\\", "\\u0000", "null", "true", "1e999", "-", "T", "Z", "@" };
    for (int i = 0; i < k; i++) {
        unsigned op = rnd() % 5;
        size_t at = len ? rnd() % len : 0;
        if (op == 0 && len) o[at] = (char)rnd();
        else if (op == 1 && len + 8 < cap) { const char *t = tokens[rnd() % (sizeof tokens / sizeof tokens[0])]; size_t tl = strlen(t); memmove(o + at + tl, o + at, len - at); memcpy(o + at, t, tl); len += tl; }
        else if (op == 2 && len) { size_t d = 1 + rnd() % 8; if (d > len - at) d = len - at; memmove(o + at, o + at + d, len - at - d); len -= d; }
        else if (op == 3 && len) { size_t d = 1 + rnd() % 32; if (at + d > len) d = len - at; if (len + d < cap) { memmove(o + at + d, o + at, len - at); memcpy(o + at, o + at + d, d); len += d; } }
        else if (op == 4) len = at;
    }
    *olen = len;
    return o;
}

static int has(const char *hay, const char *needle) { return hay && strstr(hay, needle) != NULL; }

static const char EVENTS[] =
    "{\"@odata.context\":\"x\",\"value\":["
    "{\"id\":\"AAMkAGI2=\",\"iCalUId\":\"040000008200E00074C5B7101A82E008\",\"changeKey\":\"DwAAABYAAAA=\",\"subject\":\"Planning, Q1\","
    "\"body\":{\"contentType\":\"text\",\"content\":\"Agenda:\\nbudget\"},\"start\":{\"dateTime\":\"2026-12-01T13:00:00.0000000\",\"timeZone\":\"UTC\"},"
    "\"end\":{\"dateTime\":\"2026-12-01T14:30:00.0000000\",\"timeZone\":\"UTC\"},\"isAllDay\":false,\"location\":{\"displayName\":\"Room 4\"},"
    "\"isReminderOn\":true,\"reminderMinutesBeforeStart\":15,\"showAs\":\"busy\",\"type\":\"singleInstance\",\"isOrganizer\":true,"
    "\"categories\":[\"Work\",\"Blue, category\"],"
    "\"organizer\":{\"emailAddress\":{\"name\":\"Ana\",\"address\":\"ana@contoso.com\"}},"
    "\"attendees\":[{\"type\":\"required\",\"status\":{\"response\":\"accepted\"},\"emailAddress\":{\"name\":\"Bo\",\"address\":\"bo@contoso.com\"}},"
    "{\"type\":\"optional\",\"status\":{\"response\":\"tentativelyAccepted\"},\"emailAddress\":{\"name\":\"Cy\",\"address\":\"cy@contoso.com\"}},"
    "{\"type\":\"required\",\"status\":{\"response\":\"none\"},\"emailAddress\":{\"name\":\"no address\",\"address\":\"\"}}]},"
    "{\"id\":\"AAMkAGI3=\",\"subject\":\"Holiday\",\"isAllDay\":true,\"start\":{\"dateTime\":\"2026-12-24T00:00:00.0000000\",\"timeZone\":\"UTC\"},"
    "\"end\":{\"dateTime\":\"2026-12-26T00:00:00.0000000\",\"timeZone\":\"UTC\"},\"type\":\"occurrence\",\"isCancelled\":true},"
    "{\"id\":\"AAMkAGI4=\",\"@removed\":{\"reason\":\"deleted\"}},"
    "{\"id\":\"AAMkSeries=\",\"type\":\"seriesMaster\",\"subject\":\"series\",\"start\":{\"dateTime\":\"2026-12-01T13:00:00\",\"timeZone\":\"UTC\"},"
    "\"end\":{\"dateTime\":\"2026-12-01T13:30:00\",\"timeZone\":\"UTC\"}},"
    "{\"id\":\"bad id with spaces\",\"subject\":\"x\"},"
    "{\"id\":\"AAMkNoTime=\",\"subject\":\"no start\"}"
    "],\"@odata.deltaLink\":\"https://graph.microsoft.com/v1.0/me/calendars/AA=/calendarView/delta?$deltatoken=abc123\"}";

static void test_ids_links(void) {
    CHECK(graph_id_ok("AAMkAGI2TG93AAA="));
    CHECK(graph_id_ok("a-b_c+d/e="));
    CHECK(!graph_id_ok(""));
    CHECK(!graph_id_ok("a b"));
    CHECK(!graph_id_ok("a\"b"));
    CHECK(!graph_id_ok("../x"));
    CHECK(!graph_id_ok(NULL));
    char big[400];
    memset(big, 'A', sizeof big - 1);
    big[sizeof big - 1] = 0;
    CHECK(!graph_id_ok(big));
    JBuf b;
    jb_init(&b);
    graph_path_id(&b, "a+b/c=");
    CHECKS(b.p, "a%2Bb%2Fc%3D");
    jb_free(&b);
    char p[GRAPH_PATH_MAX + 1];
    CHECK(graph_link_path("https://graph.microsoft.com/v1.0/me/events?$skiptoken=X", p, sizeof p) == 0);
    CHECKS(p, "/v1.0/me/events?$skiptoken=X");
    CHECK(graph_link_path("https://graph.microsoft.com.evil.com/v1.0/me", p, sizeof p) == -1);
    CHECK(graph_link_path("https://evil.com/v1.0/me", p, sizeof p) == -1);
    CHECK(graph_link_path("http://graph.microsoft.com/v1.0/me", p, sizeof p) == -1);
    CHECK(graph_link_path("https://graph.microsoft.com:444/v1.0/me", p, sizeof p) == -1);
    CHECK(graph_link_path("https://user@graph.microsoft.com/v1.0/me", p, sizeof p) == -1);
    CHECK(graph_link_path("https://graph.microsoft.com/beta/me", p, sizeof p) == -1);
    CHECK(graph_link_path("https://graph.microsoft.com/v1.0/me/../../x", p, sizeof p) == -1);
    CHECK(graph_link_path("https://graph.microsoft.com/v1.0/me/%2e%2e/x", p, sizeof p) == -1);
    CHECK(graph_link_path("https://graph.microsoft.com/v1.0/me\r\nHost: evil", p, sizeof p) == -1);
    CHECK(graph_link_path("https://graph.microsoft.com/v1.0/me x", p, sizeof p) == -1);
    CHECK(graph_link_path("https://graph.microsoft.com/v1.0/me#frag", p, sizeof p) == -1);
    CHECK(graph_link_path("https://graph.microsoft.com/v1.0/me", p, 5) == -1);
    CHECK(graph_link_path(NULL, p, sizeof p) == -1);
}

static void test_time(void) {
    int64_t t;
    int d;
    CHECK(graph_time("2026-12-01T13:00:00.0000000", "UTC", &t, &d) == 0);
    CHECK(t == 1796130000LL);
    CHECK(graph_time("2026-12-01T13:00:00Z", "Pacific Standard Time", &t, NULL) == 0 && t == 1796130000LL);
    CHECK(graph_time("2026-12-01T05:00:00", "Pacific Standard Time", &t, NULL) == 0 && t == 1796130000LL);
    CHECK(graph_time("2026-12-01", "UTC", &t, &d) == 0 && d == (int)ic_days_from_civil(2026, 12, 1));
    CHECK(graph_time("2026-13-01T00:00:00", "UTC", &t, NULL) == -1);
    CHECK(graph_time("2026-12-01T25:00:00", "UTC", &t, NULL) == -1);
    CHECK(graph_time("2026-12-01T10:00:00junk", "UTC", &t, NULL) == -1);
    CHECK(graph_time("x", "UTC", &t, NULL) == -1);
    CHECK(graph_time(NULL, "UTC", &t, NULL) == -1);
    char s[40];
    graph_fmt_utc(1796130000LL, s, sizeof s);
    CHECKS(s, "2026-12-01T13:00:00");
    graph_fmt_utc(-1, s, sizeof s);
    CHECKS(s, "1969-12-31T23:59:59");
}

static void test_colls(void) {
    const char *j = "{\"value\":[{\"id\":\"AAA=\",\"name\":\"Calendar\",\"hexColor\":\"#e3008c\",\"canEdit\":true,\"isDefaultCalendar\":true},"
                    "{\"id\":\"BBB=\",\"name\":\"Shared\\nwith tab\",\"hexColor\":\"red\",\"canEdit\":false},{\"id\":\"bad id\",\"name\":\"x\"},7],"
                    "\"@odata.nextLink\":\"https://graph.microsoft.com/v1.0/me/calendars?$skip=10\"}";
    GraphColl *c;
    char next[GRAPH_PATH_MAX + 1];
    int n = graph_parse_colls(j, strlen(j), GRAPH_CAL, &c, next, sizeof next);
    CHECK(n == 2);
    if (n == 2) {
        CHECKS(c[0].id, "AAA=");
        CHECKS(c[0].color, "#e3008c");
        CHECK(c[0].can_edit && c[0].is_default);
        CHECKS(c[1].color, "");
        CHECK(!c[1].can_edit);
        CHECK(!strchr(c[1].name, '\n'));
    }
    CHECKS(next, "/v1.0/me/calendars?$skip=10");
    free(c);
    const char *evil = "{\"value\":[],\"@odata.nextLink\":\"https://attacker.example/v1.0/steal\"}";
    CHECK(graph_parse_colls(evil, strlen(evil), GRAPH_CAL, &c, next, sizeof next) == -1);
    const char *todo = "{\"value\":[{\"id\":\"L1=\",\"displayName\":\"Tasks\",\"wellknownListName\":\"defaultList\"},{\"id\":\"L2=\",\"displayName\":\"Shop\"}]}";
    n = graph_parse_colls(todo, strlen(todo), GRAPH_TODO, &c, next, sizeof next);
    CHECK(n == 2 && c[0].is_default && !c[1].is_default);
    CHECKS(next, "");
    free(c);
    CHECK(graph_parse_colls("[]", 2, GRAPH_CAL, &c, next, sizeof next) == -1);
    CHECK(graph_parse_colls("{\"value\":{}}", 12, GRAPH_CAL, &c, next, sizeof next) == -1);
}

static void test_events(void) {
    GraphItem *it;
    char next[GRAPH_PATH_MAX + 1], delta[GRAPH_PATH_MAX + 1];
    int n = graph_parse_delta(EVENTS, strlen(EVENTS), GRAPH_CAL, &it, next, sizeof next, delta, sizeof delta);
    CHECK(n == 3);                          /* two events, one removal; the series master, the bad id and no time skipped */
    CHECKS(delta, "/v1.0/me/calendars/AA=/calendarView/delta?$deltatoken=abc123");
    CHECKS(next, "");
    if (n == 3) {
        CHECKS(it[0].id, "AAMkAGI2=");
        CHECKS(it[0].etag, "DwAAABYAAAA=");
        CHECKS(it[0].uid, "040000008200E00074C5B7101A82E008");
        CHECK(it[0].organizer && !it[0].occurrence);
        IcEvent *ev;
        char m[24];
        int ne = ical_events(it[0].text, it[0].len, &ev, m, sizeof m);
        CHECK(ne == 1);
        if (ne == 1) {
            CHECKS(ev[0].summary, "Planning, Q1");
            CHECKS(ev[0].location, "Room 4");
            CHECK(ev[0].start == 1796130000LL && ev[0].end == 1796130000LL + 5400);
            CHECK(!ev[0].allday);
            CHECK(ev[0].nalarms == 1 && ev[0].alarms[0] == 15);
            CHECK(ev[0].description && !strcmp(ev[0].description, "Agenda:\nbudget"));
            CHECKS(ev[0].organizer, "ana@contoso.com");
            CHECK(ev[0].natt == 2);
            if (ev[0].natt == 2) { CHECKS(ev[0].att[0].partstat, "ACCEPTED"); CHECKS(ev[0].att[1].partstat, "TENTATIVE"); CHECKS(ev[0].att[1].role, "OPT-PARTICIPANT"); }
            CHECKS(ev[0].categories, "Work");      /* a category with a comma can't be one of CATEGORIES' values */
            /* and back: what goes up to Graph */
            JBuf b;
            jb_init(&b);
            CHECK(graph_event_json(&b, &ev[0], 1, 1) == 0);
            JDoc d;
            int parsed = b.p && !json_parse(b.p, b.n, &d, NULL, 0);
            CHECK(parsed);
            if (parsed) {
                CHECKS(json_str(d.root, "subject"), "Planning, Q1");
                CHECKS(json_str(json_get(d.root, "start"), "dateTime"), "2026-12-01T13:00:00");
                CHECKS(json_str(json_get(d.root, "start"), "timeZone"), "UTC");
                const JVal *att = json_get(d.root, "attendees");
                CHECK(att && att->len == 2);        /* the organizer is not an attendee */
                CHECK(!json_get(d.root, "recurrence"));
                json_free(&d);
            }
            jb_free(&b);
        }
        ical_events_free(ev, ne);
        ne = ical_events(it[1].text, it[1].len, &ev, m, sizeof m);
        CHECK(ne == 1 && ev[0].allday && it[1].occurrence);
        if (ne == 1) {
            CHECK(ev[0].edate - ev[0].sdate == 2);
            CHECKS(ev[0].status, "CANCELLED");
            JBuf b;
            jb_init(&b);
            graph_event_json(&b, &ev[0], 0, 0);
            CHECK(has(b.p, "\"isAllDay\":true") && has(b.p, "\"dateTime\":\"2026-12-24T00:00:00\"") && has(b.p, "\"dateTime\":\"2026-12-26T00:00:00\""));
            jb_free(&b);
        }
        ical_events_free(ev, ne);
        CHECK(it[2].removed && !it[2].text);
    }
    graph_items_free(it, n);
    /* a delta link elsewhere: the whole page is refused */
    const char *evil = "{\"value\":[],\"@odata.deltaLink\":\"https://graph.microsoft.com@evil.com/v1.0/x\"}";
    CHECK(graph_parse_delta(evil, strlen(evil), GRAPH_CAL, &it, next, sizeof next, delta, sizeof delta) == -1);
    /* hostile fields: control bytes, huge text, odd types */
    char *big = malloc(300000);
    const char *head = "{\"value\":[{\"id\":\"A=\",\"subject\":\"a\\u0001b\\r\\nSUMMARY:evil\",\"body\":{\"contentType\":\"text\",\"content\":\"";
    size_t k = strlen(head);
    memcpy(big, head, k);
    for (int i = 0; i < 200000; i++) big[k++] = 'x';
    const char *tail = "\"},\"start\":{\"dateTime\":\"2026-12-01T13:00:00\",\"timeZone\":\"UTC\"},\"end\":{\"dateTime\":\"2026-12-01T13:00:00\",\"timeZone\":\"UTC\"},\"attendees\":7}]}";
    memcpy(big + k, tail, strlen(tail));
    k += strlen(tail);
    n = graph_parse_delta(big, k, GRAPH_CAL, &it, next, sizeof next, delta, sizeof delta);
    CHECK(n == 1);
    if (n == 1) {
        IcEvent *ev;
        char m[24];
        int ne = ical_events(it[0].text, it[0].len, &ev, m, sizeof m);
        CHECK(ne == 1);                     /* one event: the subject's CR LF never makes a property of its own */
        if (ne == 1) { CHECK(strstr(ev[0].summary, "SUMMARY:evil") != NULL); CHECK(ev[0].description && strlen(ev[0].description) <= 64 * 1024); CHECK(ev[0].end > ev[0].start); }
        ical_events_free(ev, ne);
    }
    graph_items_free(it, n);
    free(big);
}

static void test_tasks_contacts(void) {
    const char *t = "{\"value\":[{\"@odata.etag\":\"W/\\\"abc\\\"\",\"id\":\"T1=\",\"title\":\"Buy milk\",\"status\":\"completed\",\"importance\":\"high\","
                    "\"completedDateTime\":{\"dateTime\":\"2026-11-20T10:00:00.0000000\",\"timeZone\":\"UTC\"},"
                    "\"dueDateTime\":{\"dateTime\":\"2026-11-21T00:00:00.0000000\",\"timeZone\":\"UTC\"},\"body\":{\"content\":\"2 liters\",\"contentType\":\"text\"}},"
                    "{\"id\":\"T2=\",\"title\":\"Call\",\"status\":\"notStarted\",\"importance\":\"normal\"}]}";
    GraphItem *it;
    char next[GRAPH_PATH_MAX + 1], delta[GRAPH_PATH_MAX + 1];
    int n = graph_parse_delta(t, strlen(t), GRAPH_TODO, &it, next, sizeof next, delta, sizeof delta);
    CHECK(n == 2);
    if (n == 2) {
        CHECKS(it[0].etag, "W/\"abc\"");
        CHECKS(it[0].uid, "T1=");
        IcEvent *ev;
        char m[24];
        int ne = ical_events(it[0].text, it[0].len, &ev, m, sizeof m);
        CHECK(ne == 1 && ev[0].is_todo && ev[0].completed && ev[0].priority == 1 && ev[0].due_allday);
        if (ne == 1) {
            JBuf b;
            jb_init(&b);
            graph_task_json(&b, &ev[0]);
            CHECK(has(b.p, "\"status\":\"completed\"") && has(b.p, "\"importance\":\"high\"") && has(b.p, "\"dateTime\":\"2026-11-21T00:00:00\""));
            jb_free(&b);
        }
        ical_events_free(ev, ne);
        ne = ical_events(it[1].text, it[1].len, &ev, m, sizeof m);
        CHECK(ne == 1 && !ev[0].completed && !ev[0].due);
        if (ne == 1) { JBuf b; jb_init(&b); graph_task_json(&b, &ev[0]); CHECK(has(b.p, "\"dueDateTime\":null") && has(b.p, "\"status\":\"notStarted\"")); jb_free(&b); }
        ical_events_free(ev, ne);
    }
    graph_items_free(it, n);
    const char *c = "{\"value\":[{\"id\":\"C1=\",\"changeKey\":\"ck\",\"displayName\":\"Ana Ruiz\",\"givenName\":\"Ana\",\"surname\":\"Ruiz\",\"companyName\":\"Contoso\","
                    "\"jobTitle\":\"CTO\",\"emailAddresses\":[{\"name\":\"Ana\",\"address\":\"ana@contoso.com\"},{\"address\":\"ana@home.net\"}],"
                    "\"mobilePhone\":\"+54 11 5555 0000\",\"businessPhones\":[\"+1 555 0100\"],\"homePhones\":[],\"birthday\":\"1990-05-04T11:59:00Z\","
                    "\"businessAddress\":{\"street\":\"Main 1\",\"city\":\"BA\",\"state\":\"\",\"postalCode\":\"1000\",\"countryOrRegion\":\"AR\"},"
                    "\"personalNotes\":\"likes tea\",\"categories\":[\"VIP\"]}]}";
    n = graph_parse_delta(c, strlen(c), GRAPH_BOOK, &it, next, sizeof next, delta, sizeof delta);
    CHECK(n == 1);
    if (n == 1) {
        CHECK(has(it[0].text, "FN:Ana Ruiz") && has(it[0].text, "ana@home.net") && has(it[0].text, "BDAY;VALUE=date:1990-05-04") && has(it[0].text, "Contoso"));
        JBuf j;
        jb_init(&j);
        CHECK(vcard_json(it[0].text, it[0].len, &j) == 1);
        JDoc d;
        if (j.p && !json_parse(j.p, j.n, &d, NULL, 0)) {
            JBuf b;
            jb_init(&b);
            CHECK(graph_contact_json(&b, d.root) == 0);
            CHECK(has(b.p, "\"givenName\":\"Ana\"") && has(b.p, "\"mobilePhone\":\"+54 11 5555 0000\"") && has(b.p, "\"birthday\":\"1990-05-04T11:59:00Z\"") &&
                  has(b.p, "\"address\":\"ana@contoso.com\"") && has(b.p, "\"city\":\"BA\""));
            JDoc bd;
            int parsed = b.p && !json_parse(b.p, b.n, &bd, NULL, 0);
            CHECK(parsed);
            if (parsed) json_free(&bd);
            jb_free(&b);
            json_free(&d);
        } else CHECK(0);
        jb_free(&j);
    }
    graph_items_free(it, n);
}

static void test_recurrence(void) {
    JBuf b;
    int sd = (int)ic_days_from_civil(2026, 12, 1);     /* a Tuesday */
#define REC(rule, ok, needle) do { jb_init(&b); int _r = graph_recurrence_json(&b, rule, sd); CHECK((_r == 0) == (ok)); if (ok && needle) CHECK(has(b.p, needle)); jb_free(&b); } while (0)
    REC("FREQ=DAILY", 1, "\"type\":\"daily\"");
    REC("FREQ=DAILY;INTERVAL=3;COUNT=10", 1, "\"numberOfOccurrences\":10");
    REC("FREQ=WEEKLY", 1, "\"daysOfWeek\":[\"tuesday\"]");
    REC("FREQ=WEEKLY;BYDAY=MO,WE,FR;UNTIL=20270301T000000Z", 1, "\"endDate\":\"2027-03-01\"");
    REC("FREQ=MONTHLY", 1, "\"dayOfMonth\":1");
    REC("FREQ=MONTHLY;BYDAY=2TU", 1, "\"index\":\"second\"");
    REC("FREQ=MONTHLY;BYDAY=-1FR", 1, "\"index\":\"last\"");
    REC("FREQ=MONTHLY;BYDAY=FR;BYSETPOS=-1", 1, "\"index\":\"last\"");
    REC("FREQ=YEARLY", 1, "\"month\":12");
    REC("FREQ=YEARLY;BYMONTH=3;BYDAY=1SU", 1, "\"relativeYearly\"");
    REC("FREQ=MONTHLY;BYMONTHDAY=1,15", 0, NULL);
    REC("FREQ=HOURLY", 0, NULL);
    REC("FREQ=WEEKLY;BYHOUR=9", 0, NULL);
    REC("FREQ=MONTHLY;BYDAY=5MO", 0, NULL);
    REC("FREQ=MONTHLY;BYDAY=-2MO", 0, NULL);
    REC("FREQ=WEEKLY;BYDAY=XX", 0, NULL);
    REC("FREQ=DAILY;COUNT=0", 0, NULL);
    REC("garbage", 0, NULL);
    REC("", 0, NULL);
#undef REC
}

static void test_autoreply(void) {
    const char *j = "{\"automaticRepliesSetting\":{\"status\":\"scheduled\",\"externalAudience\":\"contactsOnly\","
                    "\"scheduledStartDateTime\":{\"dateTime\":\"2026-12-20T00:00:00.0000000\",\"timeZone\":\"UTC\"},"
                    "\"scheduledEndDateTime\":{\"dateTime\":\"2027-01-05T00:00:00.0000000\",\"timeZone\":\"UTC\"},"
                    "\"internalReplyMessage\":\"<html><body><p>Away &amp; back</p><p>Jan 5</p></body></html>\",\"externalReplyMessage\":\"\"}}";
    GraphAutoReply r;
    CHECK(graph_parse_autoreply(j, strlen(j), &r) == 0);
    CHECK(r.status == GRAPH_AR_SCHEDULED && r.audience == GRAPH_AUD_CONTACTS && r.end > r.start);
    CHECKS(r.internal, "Away & back\nJan 5");
    CHECKS(r.external, "");
    graph_autoreply_free(&r);
    CHECK(graph_parse_autoreply("{}", 2, &r) == -1);
    const char *app = "{\"status\":\"on\",\"audience\":\"all\",\"internal\":\"Out <until> Monday\\nthanks\",\"external\":\"x\"}";
    JDoc d;
    CHECK(!json_parse(app, strlen(app), &d, NULL, 0));
    CHECK(graph_autoreply_from_app(d.root, &r) == 0);
    JBuf b;
    jb_init(&b);
    graph_autoreply_patch(&b, &r);
    CHECK(has(b.p, "\"status\":\"alwaysEnabled\"") && has(b.p, "Out &lt;until&gt; Monday<br>thanks") && !has(b.p, "scheduledStart"));
    jb_free(&b);
    json_free(&d);
    const char *bad[] = { "{\"status\":\"scheduled\",\"audience\":\"all\",\"internal\":\"\",\"external\":\"\",\"start\":5,\"end\":1}",
                          "{\"status\":\"maybe\",\"audience\":\"all\",\"internal\":\"\",\"external\":\"\"}",
                          "{\"status\":\"on\",\"audience\":\"world\",\"internal\":\"\",\"external\":\"\"}",
                          "{\"status\":\"on\",\"audience\":\"all\"}" };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        CHECK(!json_parse(bad[i], strlen(bad[i]), &d, NULL, 0));
        CHECK(graph_autoreply_from_app(d.root, &r) == -1);
        json_free(&d);
    }
}

static void test_rules(void) {
    const char *j = "{\"value\":["
                    "{\"id\":\"R1=\",\"displayName\":\"Invoices\",\"sequence\":1,\"isEnabled\":true,\"conditions\":{\"senderContains\":[\"billing@\"]},"
                    "\"actions\":{\"moveToFolder\":\"F1=\",\"markAsRead\":true,\"stopProcessingRules\":true}},"
                    "{\"id\":\"R2=\",\"displayName\":\"Leak\",\"sequence\":2,\"isEnabled\":true,\"conditions\":{\"subjectContains\":[\"x\"]},"
                    "\"actions\":{\"forwardTo\":[{\"emailAddress\":{\"address\":\"evil@x.com\"}}]}},"
                    "{\"id\":\"R3=\",\"displayName\":\"Other cond\",\"sequence\":3,\"isEnabled\":false,\"conditions\":{\"hasAttachments\":true},\"actions\":{\"delete\":true}},"
                    "{\"id\":\"R4=\",\"displayName\":\"Empty lists ok\",\"sequence\":4,\"isEnabled\":true,\"conditions\":{\"bodyContains\":[\"hi\"],\"fromAddresses\":[]},"
                    "\"actions\":{\"assignCategories\":[\"Red\"],\"forwardTo\":[],\"permanentDelete\":false}},"
                    "{\"id\":\"R5=\",\"displayName\":\"Exceptions\",\"conditions\":{\"bodyContains\":[\"a\"]},\"actions\":{\"delete\":true},\"exceptions\":{\"isApprovalRequest\":true}}"
                    "]}";
    GraphRule *r;
    int n = graph_parse_rules(j, strlen(j), &r);
    CHECK(n == 5);
    if (n == 5) {
        CHECK(!r[0].locked && r[0].nfrom == 1 && r[0].mark_read && r[0].stop && !strcmp(r[0].move_to, "F1="));
        CHECK(r[1].locked);
        CHECK(r[2].locked);
        CHECK(!r[3].locked && !strcmp(r[3].category, "Red"));
        CHECK(r[4].locked);
        JBuf b;
        jb_init(&b);
        graph_rules_app_json(&b, r, n);
        JDoc d;
        int parsed = b.p && !json_parse(b.p, b.n, &d, NULL, 0);
        CHECK(parsed);
        if (parsed) json_free(&d);
        jb_free(&b);
    }
    free(r);
    const char *app = "{\"name\":\"Newsletters\",\"from\":[\"news@\"],\"subject\":[],\"moveTo\":\"F2=\",\"markRead\":true,\"importance\":1,\"category\":\"Blue\",\"stop\":true,"
                      "\"forwardTo\":\"evil@x.com\"}";
    JDoc d;
    CHECK(!json_parse(app, strlen(app), &d, NULL, 0));
    GraphRule one;
    CHECK(graph_rule_from_app(d.root, &one) == 0);
    JBuf b;
    jb_init(&b);
    graph_rule_json(&b, &one);
    CHECK(has(b.p, "\"senderContains\":[\"news@\"]") && has(b.p, "\"moveToFolder\":\"F2=\"") && has(b.p, "\"markImportance\":\"low\"") && !has(b.p, "forward") &&
          !has(b.p, "evil") && !has(b.p, "subjectContains"));
    JDoc out;
    int parsed = b.p && !json_parse(b.p, b.n, &out, NULL, 0);
    CHECK(parsed);
    if (parsed) json_free(&out);
    jb_free(&b);
    json_free(&d);
    const char *bad[] = { "{\"name\":\"x\",\"from\":[],\"markRead\":true}",                       /* no condition */
                          "{\"name\":\"x\",\"from\":[\"a\"]}",                                    /* no action */
                          "{\"name\":\"x\",\"from\":[\"a\"],\"moveTo\":\"bad id\"}",
                          "{\"name\":\"\",\"from\":[\"a\"],\"markRead\":true}",
                          "{\"name\":\"x\",\"from\":[1],\"markRead\":true}",
                          "{\"name\":\"x\",\"from\":[\"a\"],\"importance\":7}",
                          "{\"name\":\"a\\nb\",\"from\":[\"a\"],\"markRead\":true}" };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        CHECK(!json_parse(bad[i], strlen(bad[i]), &d, NULL, 0));
        CHECK(graph_rule_from_app(d.root, &one) == -1);
        json_free(&d);
    }
}

static void test_send(void) {
    JDoc d;
    const char *bcc = "[{\"email\":\"x@y.com\",\"name\":\"X\"},{\"email\":\"not an address\"}]";
    CHECK(!json_parse(bcc, strlen(bcc), &d, NULL, 0));
    JBuf b;
    jb_init(&b);
    graph_defer_json(&b, 1796130000LL, d.root);
    CHECK(has(b.p, "\"value\":\"2026-12-01T13:00:00Z\"") && has(b.p, "SystemTime 0x3FEF") && has(b.p, "\"address\":\"x@y.com\"") && !has(b.p, "not an address"));
    jb_free(&b);
    json_free(&d);
    jb_init(&b);
    graph_defer_json(&b, 1796130000LL, NULL);
    CHECK(!has(b.p, "bcc"));
    jb_free(&b);
    const char *plain = "From: a@b\r\nContent-Type: text/plain\r\n\r\nhi";
    const char *signed1 = "From: a@b\r\nContent-Type:\r\n multipart/signed; protocol=\"application/pgp-signature\"\r\n\r\nx";
    const char *enc = "Content-Type: application/pkcs7-mime; smime-type=enveloped-data\r\n\r\n";
    const char *body_only = "From: a@b\r\n\r\nContent-Type: multipart/signed\r\n";
    CHECK(graph_mime_plain(plain, strlen(plain)));
    CHECK(!graph_mime_plain(signed1, strlen(signed1)));
    CHECK(!graph_mime_plain(enc, strlen(enc)));
    CHECK(graph_mime_plain(body_only, strlen(body_only)));
    CHECK(!graph_mime_plain("", 0));
    /* an invitation answered through the server only from the stored event's own organizer */
    CHECK(graph_invite_matches("REQUEST", "ana@contoso.com", "ana@contoso.com"));
    CHECK(graph_invite_matches("request", "mailto:Ana@Contoso.com", "ana@contoso.com"));
    CHECK(!graph_invite_matches("REQUEST", "mallory@evil.example", "ana@contoso.com"));
    CHECK(!graph_invite_matches("", "ana@contoso.com", "ana@contoso.com"));
    CHECK(!graph_invite_matches(NULL, "ana@contoso.com", "ana@contoso.com"));
    CHECK(!graph_invite_matches("CANCEL", "ana@contoso.com", "ana@contoso.com"));
    CHECK(!graph_invite_matches("REQUEST", "", ""));
    CHECK(!graph_invite_matches("REQUEST", "ana@contoso.com", ""));
    CHECK(!graph_invite_matches("REQUEST", "ana@contoso.com,x@y", "ana@contoso.com,x@y"));
    CHECKS(graph_respond_verb("ACCEPTED"), "accept");
    CHECKS(graph_respond_verb("TENTATIVE"), "tentativelyAccept");
    CHECK(graph_respond_verb("NEEDS-ACTION") == NULL);
}

static void fuzz(void) {
    const char *seeds[] = { EVENTS,
        "{\"value\":[{\"id\":\"T1=\",\"title\":\"x\",\"status\":\"completed\",\"dueDateTime\":{\"dateTime\":\"2026-11-21T00:00:00\",\"timeZone\":\"UTC\"}}]}",
        "{\"value\":[{\"id\":\"C1=\",\"displayName\":\"A\",\"emailAddresses\":[{\"address\":\"a@b\"}],\"businessAddress\":{\"city\":\"x\"}}]}",
        "{\"automaticRepliesSetting\":{\"status\":\"scheduled\",\"internalReplyMessage\":\"<p>a&amp;b<br>c</p>\",\"externalReplyMessage\":\"&\"}}",
        "{\"value\":[{\"id\":\"R1=\",\"displayName\":\"a\",\"conditions\":{\"senderContains\":[\"a\"]},\"actions\":{\"moveToFolder\":\"F=\",\"forwardTo\":[1]}}]}" };
    for (int round = 0; round < 6000; round++) {
        const char *s = seeds[round % 5];
        size_t ml;
        char *m = mutate(s, strlen(s), &ml);
        GraphItem *it;
        GraphColl *c;
        GraphRule *r;
        GraphFolder *f;
        GraphAutoReply ar;
        char next[GRAPH_PATH_MAX + 1], delta[GRAPH_PATH_MAX + 1];
        for (int k = GRAPH_CAL; k <= GRAPH_TODO; k++) {
            int n = graph_parse_delta(m, ml, k, &it, next, sizeof next, delta, sizeof delta);
            if (n > 0) for (int i = 0; i < n; i++) if (it[i].text) { IcEvent *ev; char mm[24]; int ne = ical_events(it[i].text, it[i].len, &ev, mm, sizeof mm); if (ne > 0) { JBuf b; jb_init(&b); if (k == GRAPH_TODO) graph_task_json(&b, &ev[0]); else graph_event_json(&b, &ev[0], 1, 1); jb_free(&b); ical_events_free(ev, ne); } }
            if (n >= 0) graph_items_free(it, n);
            n = graph_parse_colls(m, ml, k, &c, next, sizeof next);
            if (n >= 0) free(c);
        }
        int n = graph_parse_rules(m, ml, &r);
        if (n >= 0) { JBuf b; jb_init(&b); graph_rules_app_json(&b, r, n); jb_free(&b); free(r); }
        n = graph_parse_folders(m, ml, &f, next, sizeof next);
        if (n >= 0) free(f);
        if (!graph_parse_autoreply(m, ml, &ar)) { JBuf b; jb_init(&b); graph_autoreply_patch(&b, &ar); jb_free(&b); graph_autoreply_free(&ar); }
        char lp[GRAPH_PATH_MAX + 1];
        char *z = malloc(ml + 1);
        memcpy(z, m, ml);
        z[ml] = 0;
        graph_link_path(z, lp, sizeof lp);
        graph_mime_plain(z, ml);
        int64_t t;
        graph_time(z, "Pacific Standard Time", &t, NULL);
        JBuf rb;
        jb_init(&rb);
        graph_recurrence_json(&rb, z, 20000);
        jb_free(&rb);
        free(z);
        free(m);
    }
    checks++;
}

int main(void) {
    test_ids_links();
    test_time();
    test_colls();
    test_events();
    test_tasks_contacts();
    test_recurrence();
    test_autoreply();
    test_rules();
    test_send();
    fuzz();
    printf("graph-test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
