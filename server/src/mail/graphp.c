/* graphp.c — see graphp.h. Pure: no network, no cache. */
#include "graphp.h"
#include "vcard.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define LINK_PREFIX "https://" "graph.microsoft.com" "/v1.0/"
#define TEXT_MAX (64 * 1024)          /* an event's or a task's notes */

static void scopy(char *d, size_t cap, const char *s) {
    if (!cap) return;
    size_t n = s ? strlen(s) : 0;
    if (n >= cap) {
        n = cap - 1;
        while (n && ((unsigned char)s[n] & 0xc0) == 0x80) n--;        /* never cut a UTF-8 sequence */
    }
    if (n) memcpy(d, s, n);
    d[n] = 0;
}

static const char *js(const JVal *o, const char *k) { const char *s = json_str(o, k); return s ? s : ""; }
static const JVal *jo(const JVal *o, const char *k) { const JVal *v = json_get(o, k); return v && v->type == J_OBJ ? v : NULL; }
static const JVal *ja(const JVal *o, const char *k) { const JVal *v = json_get(o, k); return v && v->type == J_ARR ? v : NULL; }
static int jbool(const JVal *o, const char *k) { const JVal *v = json_get(o, k); return v && v->type == J_BOOL && v->num != 0; }

/* ---- ids, paths, links ---- */

int graph_id_ok(const char *id) {
    if (!id) return 0;
    size_t n = strlen(id);
    if (!n || n > GRAPH_ID_MAX) return 0;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)id[i];
        if (!isalnum(c) && c != '+' && c != '/' && c != '=' && c != '_' && c != '-') return 0;
    }
    return 1;
}

void graph_path_id(JBuf *b, const char *id) {
    static const char hex[] = "0123456789ABCDEF";
    for (const unsigned char *p = (const unsigned char *)(id ? id : ""); *p; p++) {
        if (isalnum(*p) || *p == '-' || *p == '_' || *p == '.' || *p == '~') { char c[2] = { (char)*p, 0 }; jb_raw(b, c); }
        else { char e[4] = { '%', hex[*p >> 4], hex[*p & 15], 0 }; jb_raw(b, e); }
    }
}

int graph_link_path(const char *url, char *path, size_t cap) {
    size_t pl = sizeof LINK_PREFIX - 1;
    if (!url || strncmp(url, LINK_PREFIX, pl)) return -1;
    const char *rest = url + pl - 6;                 /* "/v1.0/…" */
    size_t n = strlen(rest);
    if (n + 1 > cap || n > GRAPH_PATH_MAX) return -1;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)rest[i];
        if (c <= 0x20 || c >= 0x7f || c == '\\' || c == '#') return -1;
    }
    /* no dot segments (the host is fixed anyway; the path stays under /v1.0/) */
    if (strstr(rest, "/../") || strstr(rest, "/./") || strstr(rest, "%2e") || strstr(rest, "%2E")) return -1;
    memcpy(path, rest, n + 1);
    return 0;
}

/* ---- time ---- */

static int digits(const char *s, int n, int *out) {
    int v = 0;
    for (int i = 0; i < n; i++) { if (!isdigit((unsigned char)s[i])) return 0; v = v * 10 + (s[i] - '0'); }
    *out = v;
    return 1;
}

static int is_utc(const char *tz) {
    return !tz || !*tz || !strcasecmp(tz, "UTC") || !strcasecmp(tz, "Etc/UTC") || !strcasecmp(tz, "Coordinated Universal Time") ||
           !strcasecmp(tz, "tzone://Microsoft/Utc");
}

int graph_time(const char *dt, const char *tz, int64_t *t, int *days) {
    int y, mo, d, h = 0, mi = 0, s = 0;
    if (!dt || strlen(dt) < 10 || !digits(dt, 4, &y) || dt[4] != '-' || !digits(dt + 5, 2, &mo) || dt[7] != '-' || !digits(dt + 8, 2, &d)) return -1;
    if (y < 1601 || y > 9999 || mo < 1 || mo > 12 || d < 1 || d > 31) return -1;
    const char *p = dt + 10;
    if (*p == 'T') {
        if (!digits(p + 1, 2, &h) || p[3] != ':' || !digits(p + 4, 2, &mi)) return -1;
        p += 6;
        if (*p == ':') { if (!digits(p + 1, 2, &s)) return -1; p += 3; }
        if (*p == '.') { p++; while (isdigit((unsigned char)*p)) p++; }
        if (*p == 'Z') p++;
        if (*p) return -1;
        if (h > 23 || mi > 59 || s > 60) return -1;
    } else if (*p) return -1;
    int64_t dn = ic_days_from_civil(y, mo, d);
    if (days) *days = (int)dn;
    if (t) {
        int64_t wall = dn * 86400 + h * 3600 + mi * 60 + s;
        *t = is_utc(tz) || (dt[strlen(dt) - 1] == 'Z') ? wall : ic_wall_to_utc(wall, tz);
    }
    return 0;
}

void graph_fmt_utc(int64_t t, char *out, size_t cap) {
    int64_t dn = t >= 0 ? t / 86400 : (t - 86399) / 86400, sec = t - dn * 86400;
    int y, m, d;
    ic_civil_from_days(dn, &y, &m, &d);
    snprintf(out, cap, "%04d-%02d-%02dT%02d:%02d:%02d", y, m, d, (int)(sec / 3600), (int)(sec / 60 % 60), (int)(sec % 60));
}

static void fmt_day(int days, char *out, size_t cap) {
    int y, m, d;
    ic_civil_from_days(days, &y, &m, &d);
    snprintf(out, cap, "%04d-%02d-%02d", y, m, d);
}

/* a {"dateTime","timeZone"} object */
static int dtz(const JVal *o, int64_t *t, int *days) {
    if (!o || o->type != J_OBJ) return -1;
    return graph_time(json_str(o, "dateTime"), json_str(o, "timeZone"), t, days);
}

/* ---- text: Graph's HTML-ish fields (automatic replies) ---- */

static char *html_to_text(const char *in) {
    size_t n = in ? strlen(in) : 0;
    if (n > GRAPH_AR_TEXT_MAX * 4) n = GRAPH_AR_TEXT_MAX * 4;
    char *o = malloc(n + 1);
    if (!o) return NULL;
    size_t k = 0;
    int nl = 0;
    for (size_t i = 0; i < n; ) {
        if (in[i] == '<') {
            const char *e = memchr(in + i, '>', n - i);
            if (!e) break;
            size_t tl = (size_t)(e - (in + i));
            const char *tag = in + i + 1;
            if (*tag == '/') tag++;
            if ((!strncasecmp(tag, "br", 2) || !strncasecmp(tag, "p", 1) || !strncasecmp(tag, "div", 3)) && k && !nl) { o[k++] = '\n'; nl = 1; }
            i += tl + 1;
            continue;
        }
        if (in[i] == '&') {
            static const struct { const char *e; char c; } ent[] = { { "&amp;", '&' }, { "&lt;", '<' }, { "&gt;", '>' }, { "&quot;", '"' }, { "&#39;", '\'' }, { "&nbsp;", ' ' } };
            int hit = 0;
            for (size_t q = 0; q < sizeof ent / sizeof ent[0]; q++) {
                size_t el = strlen(ent[q].e);
                if (n - i >= el && !strncasecmp(in + i, ent[q].e, el)) { o[k++] = ent[q].c; i += el; hit = 1; nl = 0; break; }
            }
            if (hit) continue;
        }
        if (in[i] == '\r') { i++; continue; }
        if (in[i] == '\n') { if (k && !nl) { o[k++] = '\n'; nl = 1; } i++; continue; }
        o[k++] = in[i++];
        nl = 0;
    }
    while (k && (o[k - 1] == '\n' || o[k - 1] == ' ')) k--;
    size_t s = 0;
    while (s < k && (o[s] == '\n' || o[s] == ' ')) s++;
    memmove(o, o + s, k - s);
    o[k - s] = 0;
    return o;
}

static void text_to_html(JBuf *b, const char *s) {
    JBuf h;
    jb_init(&h);
    for (; s && *s; s++) {
        if (*s == '&') jb_raw(&h, "&amp;");
        else if (*s == '<') jb_raw(&h, "&lt;");
        else if (*s == '>') jb_raw(&h, "&gt;");
        else if (*s == '"') jb_raw(&h, "&quot;");
        else if (*s == '\n') jb_raw(&h, "<br>");
        else if (*s != '\r') jb_rawn(&h, s, 1);
    }
    if (h.oom) jb_str(b, "");
    else jb_strn(b, h.p ? h.p : "", h.n);
    jb_free(&h);
}

/* ---- collections ---- */

static int links(const JVal *root, char *next, size_t ncap, char *delta, size_t dcap) {
    if (next && ncap) next[0] = 0;
    if (delta && dcap) delta[0] = 0;
    const char *nl = json_str(root, "@odata.nextLink"), *dl = json_str(root, "@odata.deltaLink");
    if (nl && (!next || graph_link_path(nl, next, ncap))) return -1;
    if (dl && (!delta || graph_link_path(dl, delta, dcap))) return -1;
    return 0;
}

static int valid_color(const char *c) {
    if (!c || strlen(c) != 7 || c[0] != '#') return 0;
    for (int i = 1; i < 7; i++) if (!isxdigit((unsigned char)c[i])) return 0;
    return 1;
}

int graph_parse_colls(const char *json, size_t len, int kind, GraphColl **out, char *next, size_t ncap) {
    *out = NULL;
    if (!json || len > GRAPH_BODY_MAX) return -1;
    JDoc d;
    if (json_parse(json, len, &d, NULL, 0)) return -1;
    const JVal *v = ja(d.root, "value");
    if (d.root->type != J_OBJ || !v || links(d.root, next, ncap, NULL, 0)) { json_free(&d); return -1; }
    GraphColl *c = calloc(v->len ? (v->len < GRAPH_PAGE_MAX ? v->len : GRAPH_PAGE_MAX) : 1, sizeof *c);
    if (!c) { json_free(&d); return -1; }
    int n = 0;
    for (const JVal *x = v->kid; x && n < GRAPH_PAGE_MAX; x = x->next) {
        if (x->type != J_OBJ || !graph_id_ok(json_str(x, "id"))) continue;
        GraphColl *g = &c[n];
        memset(g, 0, sizeof *g);
        scopy(g->id, sizeof g->id, json_str(x, "id"));
        scopy(g->name, sizeof g->name, kind == GRAPH_CAL ? js(x, "name") : js(x, "displayName"));
        for (char *p = g->name; *p; p++) if ((unsigned char)*p < 0x20) *p = ' ';
        if (kind == GRAPH_CAL) {
            const char *hc = json_str(x, "hexColor");
            if (valid_color(hc)) scopy(g->color, sizeof g->color, hc);
            g->can_edit = jbool(x, "canEdit");
            g->is_default = jbool(x, "isDefaultCalendar");
        } else if (kind == GRAPH_TODO) {
            g->can_edit = 1;
            g->is_default = !strcmp(js(x, "wellknownListName"), "defaultList");
        } else g->can_edit = 1;
        n++;
    }
    json_free(&d);
    *out = c;
    return n;
}

/* ---- Graph → our text ---- */

static const char *partstat_of(const char *r) {
    if (!strcmp(r, "accepted") || !strcmp(r, "organizer")) return "ACCEPTED";
    if (!strcmp(r, "declined")) return "DECLINED";
    if (!strcmp(r, "tentativelyAccepted")) return "TENTATIVE";
    return "NEEDS-ACTION";
}

static void uid_from(char *uid, size_t ucap, const char *ical_uid, const char *id) {
    int ok = ical_uid && *ical_uid && strlen(ical_uid) < 240;
    for (const char *p = ical_uid; ok && *p; p++) if ((unsigned char)*p < 0x21 || *p == 0x7f) ok = 0;
    scopy(uid, ucap, ok ? ical_uid : id);
}

static void join_cats(const JVal *arr, char *out, size_t cap) {
    out[0] = 0;
    size_t k = 0;
    for (const JVal *x = arr ? arr->kid : NULL; x; x = x->next) {
        if (x->type != J_STR || !x->len || strchr(x->str, ',')) continue;
        if (k + x->len + 2 >= cap) break;
        if (k) out[k++] = ',';
        memcpy(out + k, x->str, x->len);
        k += x->len;
        out[k] = 0;
    }
}

static char *capped_text(const char *s) {
    size_t n = s ? strlen(s) : 0;
    if (n > TEXT_MAX) { n = TEXT_MAX; while (n && ((unsigned char)s[n] & 0xc0) == 0x80) n--; }
    char *o = malloc(n + 1);
    if (!o) return NULL;
    if (n) memcpy(o, s, n);
    o[n] = 0;
    for (char *p = o; *p; p++) if (*p == '\r') *p = ' ';
    return o;
}

char *graph_event_ics(const JVal *ev, size_t *olen, char *uid, size_t ucap) {
    if (!ev || ev->type != J_OBJ || !graph_id_ok(json_str(ev, "id"))) return NULL;
    const char *type = js(ev, "type");
    if (!strcmp(type, "seriesMaster")) return NULL;          /* its occurrences come one by one (calendarView) */
    IcBuild b = { 0 };
    char u[256];
    uid_from(u, sizeof u, json_str(ev, "iCalUId"), json_str(ev, "id"));
    b.uid = u;
    char summary[512], location[512], cats[256], org[256], orgn[160];
    scopy(summary, sizeof summary, js(ev, "subject"));
    scopy(location, sizeof location, js(jo(ev, "location"), "displayName"));
    b.summary = summary;
    b.location = location;
    const JVal *body = jo(ev, "body");
    char *desc = capped_text(body && !strcmp(js(body, "contentType"), "text") ? js(body, "content") : js(ev, "bodyPreview"));
    b.description = desc;
    int allday = jbool(ev, "isAllDay");
    int64_t s = 0, e = 0;
    int sd = 0, ed = 0;
    if (dtz(jo(ev, "start"), &s, &sd) || dtz(jo(ev, "end"), &e, &ed)) { free(desc); return NULL; }
    if (allday) {
        if (ed <= sd) ed = sd + 1;
        b.start = ic_wall_to_utc((int64_t)sd * 86400, NULL);
        b.end = ic_wall_to_utc((int64_t)ed * 86400, NULL);
        b.allday = 1;
    } else {
        b.start = s;
        b.end = e > s ? e : s + 3600;
    }
    b.status = jbool(ev, "isCancelled") ? "CANCELLED" : !strcmp(js(ev, "showAs"), "tentative") ? "TENTATIVE" : "CONFIRMED";
    join_cats(ja(ev, "categories"), cats, sizeof cats);
    b.categories = cats[0] ? cats : NULL;
    int al[1];
    if (jbool(ev, "isReminderOn")) {
        double m = json_num(ev, "reminderMinutesBeforeStart", 15);
        if (m >= 0 && m < 1000000) { al[0] = (int)m; b.alarms = al; b.nalarms = 1; }
    }
    const JVal *oe = jo(jo(ev, "organizer"), "emailAddress");
    scopy(org, sizeof org, js(oe, "address"));
    scopy(orgn, sizeof orgn, js(oe, "name"));
    IcAttendee *att = NULL;
    int natt = 0;
    const JVal *al2 = ja(ev, "attendees");
    if (al2 && al2->len) {
        att = calloc(IC_MAX_ATT, sizeof *att);
        for (const JVal *x = al2->kid; att && x && natt < IC_MAX_ATT; x = x->next) {
            const JVal *em = jo(x, "emailAddress");
            const char *addr = js(em, "address");
            if (!strchr(addr, '@') || strlen(addr) > 250) continue;
            IcAttendee *a = &att[natt++];
            scopy(a->email, sizeof a->email, addr);
            scopy(a->name, sizeof a->name, js(em, "name"));
            scopy(a->partstat, sizeof a->partstat, partstat_of(js(jo(x, "status"), "response")));
            scopy(a->role, sizeof a->role, !strcmp(js(x, "type"), "optional") ? "OPT-PARTICIPANT" : !strcmp(js(x, "type"), "resource") ? "NON-PARTICIPANT" : "REQ-PARTICIPANT");
            a->rsvp = 1;
        }
    }
    if (natt || org[0]) { b.organizer = org[0] ? org : NULL; b.organizer_name = orgn; b.att = att; b.natt = natt; }
    char *text = ical_build(&b, olen);
    free(att);
    free(desc);
    if (text && uid) scopy(uid, ucap, u);
    return text;
}

char *graph_task_ics(const JVal *task, size_t *olen, char *uid, size_t ucap) {
    if (!task || task->type != J_OBJ || !graph_id_ok(json_str(task, "id"))) return NULL;
    IcBuild b = { 0 };
    char u[256], summary[512], cats[256];
    scopy(u, sizeof u, json_str(task, "id"));
    b.is_todo = 1;
    b.uid = u;
    scopy(summary, sizeof summary, js(task, "title"));
    b.summary = summary;
    const JVal *body = jo(task, "body");
    char *desc = capped_text(js(body, "content"));
    b.description = desc && *desc ? desc : NULL;
    int days;
    int64_t t;
    if (!dtz(jo(task, "dueDateTime"), &t, &days)) { b.due = ic_wall_to_utc((int64_t)days * 86400, NULL); b.due_allday = 1; }
    const char *imp = js(task, "importance");
    b.priority = !strcmp(imp, "high") ? 1 : !strcmp(imp, "low") ? 9 : 0;
    if (!strcmp(js(task, "status"), "completed")) {
        int64_t c;
        b.completed = !dtz(jo(task, "completedDateTime"), &c, NULL) && c > 1 ? c : 2;
    }
    join_cats(ja(task, "categories"), cats, sizeof cats);
    b.categories = cats[0] ? cats : NULL;
    char *text = ical_build(&b, olen);
    free(desc);
    if (text && uid) scopy(uid, ucap, u);
    return text;
}

static void typed(JBuf *b, int *first, const char *type, const char *value) {
    if (!value || !*value || strlen(value) > 500) return;
    jb_raw(b, *first ? "{\"type\":" : ",{\"type\":");
    *first = 0;
    jb_str(b, type);
    jb_raw(b, ",\"value\":");
    jb_str(b, value);
    jb_raw(b, "}");
}

static void addr(JBuf *b, int *first, const char *type, const JVal *a) {
    if (!a || a->type != J_OBJ) return;
    if (!*js(a, "street") && !*js(a, "city") && !*js(a, "state") && !*js(a, "postalCode") && !*js(a, "countryOrRegion")) return;
    jb_raw(b, *first ? "{\"type\":" : ",{\"type\":");
    *first = 0;
    jb_str(b, type);
    jb_raw(b, ",\"street\":"); jb_str(b, js(a, "street"));
    jb_raw(b, ",\"city\":"); jb_str(b, js(a, "city"));
    jb_raw(b, ",\"region\":"); jb_str(b, js(a, "state"));
    jb_raw(b, ",\"code\":"); jb_str(b, js(a, "postalCode"));
    jb_raw(b, ",\"country\":"); jb_str(b, js(a, "countryOrRegion"));
    jb_raw(b, "}");
}

char *graph_contact_vcf(const JVal *c, size_t *olen, char *uid, size_t ucap) {
    if (!c || c->type != J_OBJ || !graph_id_ok(json_str(c, "id"))) return NULL;
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"uid\":"); jb_str(&b, json_str(c, "id"));
    jb_raw(&b, ",\"fn\":"); jb_str(&b, js(c, "displayName"));
    jb_raw(&b, ",\"n\":{\"family\":"); jb_str(&b, js(c, "surname"));
    jb_raw(&b, ",\"given\":"); jb_str(&b, js(c, "givenName"));
    jb_raw(&b, ",\"middle\":"); jb_str(&b, js(c, "middleName"));
    jb_raw(&b, ",\"prefix\":"); jb_str(&b, js(c, "title"));
    jb_raw(&b, ",\"suffix\":"); jb_str(&b, js(c, "generation"));
    jb_raw(&b, "},\"nick\":"); jb_str(&b, js(c, "nickName"));
    jb_raw(&b, ",\"org\":"); jb_str(&b, js(c, "companyName"));
    jb_raw(&b, ",\"dept\":"); jb_str(&b, js(c, "department"));
    jb_raw(&b, ",\"title\":"); jb_str(&b, js(c, "jobTitle"));
    jb_raw(&b, ",\"emails\":[");
    int first = 1, k = 0;
    const JVal *arr = ja(c, "emailAddresses");
    for (const JVal *x = arr ? arr->kid : NULL; x && k < 16; x = x->next, k++) typed(&b, &first, "internet", js(x, "address"));
    jb_raw(&b, "],\"phones\":[");
    first = 1;
    typed(&b, &first, "cell", js(c, "mobilePhone"));
    arr = ja(c, "businessPhones");
    k = 0;
    for (const JVal *x = arr ? arr->kid : NULL; x && k < 8; x = x->next, k++) if (x->type == J_STR) typed(&b, &first, "work", x->str);
    arr = ja(c, "homePhones");
    k = 0;
    for (const JVal *x = arr ? arr->kid : NULL; x && k < 8; x = x->next, k++) if (x->type == J_STR) typed(&b, &first, "home", x->str);
    jb_raw(&b, "],\"urls\":[");
    first = 1;
    typed(&b, &first, "work", js(c, "businessHomePage"));
    jb_raw(&b, "],\"addrs\":[");
    first = 1;
    addr(&b, &first, "work", jo(c, "businessAddress"));
    addr(&b, &first, "home", jo(c, "homeAddress"));
    addr(&b, &first, "other", jo(c, "otherAddress"));
    jb_raw(&b, "]");
    const char *bd = js(c, "birthday");
    if (strlen(bd) >= 10 && bd[4] == '-' && bd[7] == '-') { char d[11]; memcpy(d, bd, 10); d[10] = 0; jb_raw(&b, ",\"bday\":"); jb_str(&b, d); }
    char *notes = capped_text(js(c, "personalNotes"));
    jb_raw(&b, ",\"notes\":"); jb_str(&b, notes ? notes : "");
    free(notes);
    jb_raw(&b, ",\"cats\":[");
    arr = ja(c, "categories");
    first = 1;
    k = 0;
    for (const JVal *x = arr ? arr->kid : NULL; x && k < 32; x = x->next, k++) if (x->type == J_STR && x->len < 200) { if (!first) jb_raw(&b, ","); first = 0; jb_str(&b, x->str); }
    jb_raw(&b, "]}");
    if (b.oom) { jb_free(&b); return NULL; }
    JDoc d;
    char *v = NULL;
    if (!json_parse(b.p, b.n, &d, NULL, 0)) { v = vcard_build(d.root, NULL, 0, NULL, olen); json_free(&d); }
    jb_free(&b);
    if (v && uid) scopy(uid, ucap, json_str(c, "id"));
    return v;
}

/* ---- a delta page ---- */

void graph_items_free(GraphItem *it, int n) {
    for (int i = 0; it && i < n; i++) free(it[i].text);
    free(it);
}

int graph_parse_delta(const char *json, size_t len, int kind, GraphItem **out, char *next, size_t ncap, char *delta, size_t dcap) {
    *out = NULL;
    if (!json || len > GRAPH_BODY_MAX) return -1;
    JDoc d;
    if (json_parse(json, len, &d, NULL, 0)) return -1;
    const JVal *v = ja(d.root, "value");
    if (d.root->type != J_OBJ || !v || links(d.root, next, ncap, delta, dcap)) { json_free(&d); return -1; }
    size_t cap = v->len ? (v->len < GRAPH_PAGE_MAX ? v->len : GRAPH_PAGE_MAX) : 1;
    GraphItem *it = calloc(cap, sizeof *it);
    if (!it) { json_free(&d); return -1; }
    int n = 0;
    for (const JVal *x = v->kid; x && n < GRAPH_PAGE_MAX; x = x->next) {
        if (x->type != J_OBJ || !graph_id_ok(json_str(x, "id"))) continue;
        GraphItem *g = &it[n];
        memset(g, 0, sizeof *g);
        scopy(g->id, sizeof g->id, json_str(x, "id"));
        if (json_get(x, "@removed")) { g->removed = 1; n++; continue; }
        const char *ck = kind == GRAPH_TODO ? json_str(x, "@odata.etag") : json_str(x, "changeKey");
        if (ck && strlen(ck) < sizeof g->etag) scopy(g->etag, sizeof g->etag, ck);
        if (kind == GRAPH_CAL) {
            const char *ty = js(x, "type");
            g->occurrence = !strcmp(ty, "occurrence") || !strcmp(ty, "exception");
            g->organizer = jbool(x, "isOrganizer");
            g->text = graph_event_ics(x, &g->len, g->uid, sizeof g->uid);
            if (!g->text && !strcmp(ty, "seriesMaster")) continue;        /* nothing to keep, nothing removed */
        } else if (kind == GRAPH_TODO) g->text = graph_task_ics(x, &g->len, g->uid, sizeof g->uid);
        else g->text = graph_contact_vcf(x, &g->len, g->uid, sizeof g->uid);
        if (!g->text) continue;                                           /* unreadable: skipped */
        n++;
    }
    json_free(&d);
    *out = it;
    return n;
}

/* ---- our objects → Graph ---- */

static const char *const WD[] = { "sunday", "monday", "tuesday", "wednesday", "thursday", "friday", "saturday" };
static const char *const WD2[] = { "SU", "MO", "TU", "WE", "TH", "FR", "SA" };

static int wday_of(const char *s) {
    for (int i = 0; i < 7; i++) if (!strncasecmp(s, WD2[i], 2)) return i;
    return -1;
}

static int weekday_of_days(int days) { int w = (days + 4) % 7; return w < 0 ? w + 7 : w; }    /* 1970-01-01 was a Thursday */

int graph_recurrence_json(JBuf *b, const char *rrule, int start_days) {
    if (!rrule || !*rrule || strlen(rrule) > 400) return -1;
    char r[420];
    scopy(r, sizeof r, rrule);
    char freq[16] = "", byday[128] = "", until[32] = "";
    int interval = 1, count = 0, bymonthday = 0, bymonth = 0, setpos = 0, wkst = 0, other = 0;
    for (char *save = NULL, *tok = strtok_r(r, ";", &save); tok; tok = strtok_r(NULL, ";", &save)) {
        char *eq = strchr(tok, '=');
        if (!eq) return -1;
        *eq = 0;
        const char *k = tok, *val = eq + 1;
        if (!strcasecmp(k, "FREQ")) scopy(freq, sizeof freq, val);
        else if (!strcasecmp(k, "INTERVAL")) { interval = atoi(val); if (interval < 1 || interval > 999) return -1; }
        else if (!strcasecmp(k, "COUNT")) { count = atoi(val); if (count < 1 || count > 999) return -1; }
        else if (!strcasecmp(k, "UNTIL")) scopy(until, sizeof until, val);
        else if (!strcasecmp(k, "BYDAY")) scopy(byday, sizeof byday, val);
        else if (!strcasecmp(k, "BYMONTHDAY")) { if (strchr(val, ',')) return -1; bymonthday = atoi(val); if (bymonthday < 1 || bymonthday > 31) return -1; }
        else if (!strcasecmp(k, "BYMONTH")) { if (strchr(val, ',')) return -1; bymonth = atoi(val); if (bymonth < 1 || bymonth > 12) return -1; }
        else if (!strcasecmp(k, "BYSETPOS")) { setpos = atoi(val); if (!setpos || setpos < -1 || setpos > 4) return -1; }
        else if (!strcasecmp(k, "WKST")) { wkst = wday_of(val); if (wkst < 0) return -1; }
        else other = 1;
    }
    if (other) return -1;
    /* BYDAY: plain days (weekly) or one day with an ordinal ("2TU", "-1FR") */
    int days[7], nd = 0, ord = 0;
    if (byday[0]) {
        char t[128];
        scopy(t, sizeof t, byday);
        for (char *save = NULL, *tok = strtok_r(t, ",", &save); tok; tok = strtok_r(NULL, ",", &save)) {
            char *p = tok;
            int o = 0, sign = 1;
            if (*p == '+' || *p == '-') { if (*p == '-') sign = -1; p++; }
            while (isdigit((unsigned char)*p)) o = o * 10 + (*p++ - '0');
            int w = wday_of(p);
            if (w < 0 || strlen(p) != 2 || nd >= 7) return -1;
            if (o) { if (nd || o > 4 || (sign < 0 && o != 1)) return -1; ord = sign * o; }
            else if (ord) return -1;
            days[nd++] = w;
        }
    }
    if (setpos) { if (ord || nd != 1) return -1; ord = setpos; }
    int sy, sm, sdd;
    ic_civil_from_days(start_days, &sy, &sm, &sdd);
    char type[24];
    jb_raw(b, "{\"pattern\":{\"type\":");
    if (!strcasecmp(freq, "DAILY")) {
        if (nd || bymonthday || bymonth) { if (!nd || ord) return -1; snprintf(type, sizeof type, "weekly"); }
        else snprintf(type, sizeof type, "daily");
    } else if (!strcasecmp(freq, "WEEKLY")) {
        if (ord || bymonthday || bymonth) return -1;
        if (!nd) days[nd++] = weekday_of_days(start_days);
        snprintf(type, sizeof type, "weekly");
    } else if (!strcasecmp(freq, "MONTHLY")) {
        if (bymonth) return -1;
        if (ord) { if (bymonthday) return -1; snprintf(type, sizeof type, "relativeMonthly"); }
        else if (nd) return -1;
        else { snprintf(type, sizeof type, "absoluteMonthly"); if (!bymonthday) bymonthday = sdd; }
    } else if (!strcasecmp(freq, "YEARLY")) {
        if (!bymonth) bymonth = sm;
        if (ord) { if (bymonthday) return -1; snprintf(type, sizeof type, "relativeYearly"); }
        else if (nd) return -1;
        else { snprintf(type, sizeof type, "absoluteYearly"); if (!bymonthday) bymonthday = sdd; }
    } else return -1;
    jb_str(b, type);
    jb_printf(b, ",\"interval\":%d", interval);
    if (!strcmp(type, "absoluteMonthly") || !strcmp(type, "absoluteYearly")) jb_printf(b, ",\"dayOfMonth\":%d", bymonthday);
    if (!strcmp(type, "absoluteYearly") || !strcmp(type, "relativeYearly")) jb_printf(b, ",\"month\":%d", bymonth);
    if (nd) {
        jb_raw(b, ",\"daysOfWeek\":[");
        for (int i = 0; i < nd; i++) { if (i) jb_raw(b, ","); jb_str(b, WD[days[i]]); }
        jb_raw(b, "]");
    }
    if (ord) {
        static const char *const IX[] = { "first", "second", "third", "fourth" };
        jb_raw(b, ",\"index\":");
        jb_str(b, ord < 0 ? "last" : IX[ord - 1]);
    }
    jb_raw(b, ",\"firstDayOfWeek\":");
    jb_str(b, WD[wkst]);
    char sd[16];
    fmt_day(start_days, sd, sizeof sd);
    jb_raw(b, "},\"range\":{\"type\":");
    if (count) { jb_raw(b, "\"numbered\",\"numberOfOccurrences\":"); jb_printf(b, "%d", count); }
    else if (until[0]) {
        int y, m, d;
        if (strlen(until) < 8 || !digits(until, 4, &y) || !digits(until + 4, 2, &m) || !digits(until + 6, 2, &d) || m < 1 || m > 12 || d < 1 || d > 31) return -1;
        char ud[16];
        snprintf(ud, sizeof ud, "%04d-%02d-%02d", y, m, d);
        jb_raw(b, "\"endDate\",\"endDate\":"); jb_str(b, ud);
    } else jb_raw(b, "\"noEnd\"");
    jb_raw(b, ",\"startDate\":"); jb_str(b, sd);
    jb_raw(b, ",\"recurrenceTimeZone\":\"UTC\"}}");
    return 0;
}

static void dt_json(JBuf *b, const char *key, int64_t t, int allday, int days) {
    char v[40];
    if (allday) { fmt_day(days, v, sizeof v); strncat(v, "T00:00:00", sizeof v - strlen(v) - 1); }
    else graph_fmt_utc(t, v, sizeof v);
    jb_raw(b, ",\"");
    jb_raw(b, key);
    jb_raw(b, "\":{\"dateTime\":");
    jb_str(b, v);
    jb_raw(b, ",\"timeZone\":\"UTC\"}");
}

static void cats_json(JBuf *b, const char *cats) {
    jb_raw(b, ",\"categories\":[");
    char t[256];
    scopy(t, sizeof t, cats ? cats : "");
    int first = 1;
    for (char *save = NULL, *tok = strtok_r(t, ",", &save); tok; tok = strtok_r(NULL, ",", &save)) {
        while (*tok == ' ') tok++;
        if (!*tok) continue;
        if (!first) jb_raw(b, ",");
        first = 0;
        jb_str(b, tok);
    }
    jb_raw(b, "]");
}

int graph_event_json(JBuf *b, const IcEvent *e, int attendees, int recurrence) {
    jb_raw(b, "{\"subject\":");
    jb_str(b, e->summary);
    jb_raw(b, ",\"body\":{\"contentType\":\"text\",\"content\":");
    jb_str(b, e->description ? e->description : "");
    jb_raw(b, "}");
    jb_printf(b, ",\"isAllDay\":%s", e->allday ? "true" : "false");
    dt_json(b, "start", e->start, e->allday, e->sdate);
    dt_json(b, "end", e->end > e->start ? e->end : e->start + (e->allday ? 86400 : 3600), e->allday, e->edate > e->sdate ? e->edate : e->sdate + 1);
    jb_raw(b, ",\"location\":{\"displayName\":");
    jb_str(b, e->location);
    jb_raw(b, "}");
    jb_raw(b, ",\"showAs\":");
    jb_str(b, !strcmp(e->status, "TENTATIVE") ? "tentative" : "busy");
    if (e->nalarms > 0 && e->alarms[0] >= 0) jb_printf(b, ",\"isReminderOn\":true,\"reminderMinutesBeforeStart\":%d", e->alarms[0]);
    else jb_raw(b, ",\"isReminderOn\":false");
    cats_json(b, e->categories);
    if (attendees) {
        jb_raw(b, ",\"attendees\":[");
        int first = 1;
        for (int i = 0; i < e->natt; i++) {
            const IcAttendee *a = &e->att[i];
            if (!strchr(a->email, '@') || (e->organizer[0] && !strcasecmp(a->email, e->organizer))) continue;
            if (!first) jb_raw(b, ",");
            first = 0;
            jb_raw(b, "{\"emailAddress\":{\"address\":"); jb_str(b, a->email);
            jb_raw(b, ",\"name\":"); jb_str(b, a->name);
            jb_raw(b, "},\"type\":");
            jb_str(b, !strcmp(a->role, "OPT-PARTICIPANT") ? "optional" : !strcmp(a->role, "NON-PARTICIPANT") ? "resource" : "required");
            jb_raw(b, "}");
        }
        jb_raw(b, "]");
    }
    int r = 0;
    if (recurrence && e->rrule[0]) {
        JBuf rec;
        jb_init(&rec);
        int sday = e->allday ? e->sdate : (int)((e->start >= 0 ? e->start : e->start - 86399) / 86400);
        if (!graph_recurrence_json(&rec, e->rrule, sday) && !rec.oom) { jb_raw(b, ",\"recurrence\":"); jb_rawn(b, rec.p, rec.n); }
        else r = -1;
        jb_free(&rec);
    }
    jb_raw(b, "}");
    return b->oom ? -1 : r;
}

int graph_task_json(JBuf *b, const IcEvent *t) {
    jb_raw(b, "{\"title\":");
    jb_str(b, t->summary);
    jb_raw(b, ",\"body\":{\"contentType\":\"text\",\"content\":");
    jb_str(b, t->description ? t->description : "");
    jb_raw(b, "},\"status\":");
    jb_str(b, t->completed ? "completed" : "notStarted");
    jb_raw(b, ",\"importance\":");
    jb_str(b, t->priority >= 1 && t->priority <= 4 ? "high" : t->priority >= 6 ? "low" : "normal");
    if (t->due) {
        int64_t w = t->due + (t->due_allday ? ic_zone_offset(NULL, t->due) : 0);
        int days = (int)((w >= 0 ? w : w - 86399) / 86400);
        char v[40];
        fmt_day(days, v, sizeof v);
        strncat(v, "T00:00:00", sizeof v - strlen(v) - 1);
        jb_raw(b, ",\"dueDateTime\":{\"dateTime\":"); jb_str(b, v); jb_raw(b, ",\"timeZone\":\"UTC\"}");
    } else jb_raw(b, ",\"dueDateTime\":null");
    cats_json(b, t->categories);
    jb_raw(b, "}");
    return b->oom ? -1 : 0;
}

static void str_list(JBuf *b, const JVal *arr, const char *type, int max) {
    int first = 1, k = 0;
    for (const JVal *x = arr && arr->type == J_ARR ? arr->kid : NULL; x && k < max; x = x->next) {
        if (x->type != J_OBJ) continue;
        if (type && strcasecmp(js(x, "type"), type)) continue;
        const char *v = js(x, "value");
        if (!*v || strlen(v) > 250) continue;
        if (!first) jb_raw(b, ",");
        first = 0;
        jb_str(b, v);
        k++;
    }
}

static const JVal *addr_of(const JVal *arr, const char *type) {
    for (const JVal *x = arr && arr->type == J_ARR ? arr->kid : NULL; x; x = x->next) if (x->type == J_OBJ && !strcasecmp(js(x, "type"), type)) return x;
    return NULL;
}

static void addr_json(JBuf *b, const char *key, const JVal *a) {
    if (!a) return;
    jb_raw(b, ",\""); jb_raw(b, key); jb_raw(b, "\":{\"street\":"); jb_str(b, js(a, "street"));
    jb_raw(b, ",\"city\":"); jb_str(b, js(a, "city"));
    jb_raw(b, ",\"state\":"); jb_str(b, js(a, "region"));
    jb_raw(b, ",\"postalCode\":"); jb_str(b, js(a, "code"));
    jb_raw(b, ",\"countryOrRegion\":"); jb_str(b, js(a, "country"));
    jb_raw(b, "}");
}

int graph_contact_json(JBuf *b, const JVal *c) {
    if (!c || c->type != J_OBJ) return -1;
    const JVal *n = jo(c, "n");
    jb_raw(b, "{\"displayName\":"); jb_str(b, js(c, "fn"));
    jb_raw(b, ",\"givenName\":"); jb_str(b, js(n, "given"));
    jb_raw(b, ",\"surname\":"); jb_str(b, js(n, "family"));
    jb_raw(b, ",\"middleName\":"); jb_str(b, js(n, "middle"));
    jb_raw(b, ",\"title\":"); jb_str(b, js(n, "prefix"));
    jb_raw(b, ",\"generation\":"); jb_str(b, js(n, "suffix"));
    jb_raw(b, ",\"nickName\":"); jb_str(b, js(c, "nick"));
    jb_raw(b, ",\"companyName\":"); jb_str(b, js(c, "org"));
    jb_raw(b, ",\"department\":"); jb_str(b, js(c, "dept"));
    jb_raw(b, ",\"jobTitle\":"); jb_str(b, js(c, "title"));
    jb_raw(b, ",\"emailAddresses\":[");
    const JVal *em = ja(c, "emails");
    int first = 1, k = 0;
    for (const JVal *x = em ? em->kid : NULL; x && k < 3; x = x->next) {
        const char *v = js(x, "value");
        if (!strchr(v, '@') || strlen(v) > 250) continue;
        if (!first) jb_raw(b, ",");
        first = 0;
        jb_raw(b, "{\"address\":"); jb_str(b, v); jb_raw(b, ",\"name\":"); jb_str(b, js(c, "fn")); jb_raw(b, "}");
        k++;
    }
    jb_raw(b, "]");
    const JVal *ph = ja(c, "phones");
    const char *mobile = NULL;
    for (const JVal *x = ph ? ph->kid : NULL; x && !mobile; x = x->next)
        if (!strcasecmp(js(x, "type"), "cell") || !strcasecmp(js(x, "type"), "mobile")) mobile = js(x, "value");
    jb_raw(b, ",\"mobilePhone\":"); jb_str(b, mobile && strlen(mobile) < 250 ? mobile : "");
    jb_raw(b, ",\"businessPhones\":["); str_list(b, ph, "work", 2); jb_raw(b, "]");
    jb_raw(b, ",\"homePhones\":["); str_list(b, ph, "home", 2); jb_raw(b, "]");
    const JVal *ad = ja(c, "addrs");
    addr_json(b, "businessAddress", addr_of(ad, "work"));
    addr_json(b, "homeAddress", addr_of(ad, "home"));
    const JVal *urls = ja(c, "urls");
    jb_raw(b, ",\"businessHomePage\":");
    jb_str(b, urls && urls->kid && strlen(js(urls->kid, "value")) < 500 ? js(urls->kid, "value") : "");
    const char *bd = js(c, "bday");
    if (strlen(bd) == 10 && bd[4] == '-' && bd[7] == '-' && isdigit((unsigned char)bd[0])) { jb_raw(b, ",\"birthday\":\""); jb_rawn(b, bd, 10); jb_raw(b, "T11:59:00Z\""); }
    jb_raw(b, ",\"personalNotes\":"); jb_str(b, js(c, "notes"));
    jb_raw(b, ",\"categories\":[");
    const JVal *cats = ja(c, "cats");
    first = 1;
    k = 0;
    for (const JVal *x = cats ? cats->kid : NULL; x && k < 32; x = x->next) if (x->type == J_STR && x->len && x->len < 200) { if (!first) jb_raw(b, ","); first = 0; jb_str(b, x->str); k++; }
    jb_raw(b, "]}");
    return b->oom ? -1 : 0;
}

/* ---- automatic replies ---- */

void graph_autoreply_free(GraphAutoReply *r) {
    free(r->internal);
    free(r->external);
    memset(r, 0, sizeof *r);
}

int graph_parse_autoreply(const char *json, size_t len, GraphAutoReply *r) {
    memset(r, 0, sizeof *r);
    if (!json || len > GRAPH_BODY_MAX) return -1;
    JDoc d;
    if (json_parse(json, len, &d, NULL, 0)) return -1;
    const JVal *a = jo(d.root, "automaticRepliesSetting");
    if (!a) { json_free(&d); return -1; }
    const char *st = js(a, "status"), *au = js(a, "externalAudience");
    r->status = !strcmp(st, "alwaysEnabled") ? GRAPH_AR_ON : !strcmp(st, "scheduled") ? GRAPH_AR_SCHEDULED : GRAPH_AR_OFF;
    r->audience = !strcmp(au, "contactsOnly") ? GRAPH_AUD_CONTACTS : !strcmp(au, "all") ? GRAPH_AUD_ALL : GRAPH_AUD_NONE;
    if (dtz(jo(a, "scheduledStartDateTime"), &r->start, NULL)) r->start = 0;
    if (dtz(jo(a, "scheduledEndDateTime"), &r->end, NULL)) r->end = 0;
    r->internal = html_to_text(js(a, "internalReplyMessage"));
    r->external = html_to_text(js(a, "externalReplyMessage"));
    json_free(&d);
    if (!r->internal || !r->external) { graph_autoreply_free(r); return -1; }
    return 0;
}

int graph_autoreply_from_app(const JVal *o, GraphAutoReply *r) {
    memset(r, 0, sizeof *r);
    if (!o || o->type != J_OBJ) return -1;
    const char *st = json_str(o, "status"), *au = json_str(o, "audience");
    if (!st || !au) return -1;
    if (!strcmp(st, "off")) r->status = GRAPH_AR_OFF;
    else if (!strcmp(st, "on")) r->status = GRAPH_AR_ON;
    else if (!strcmp(st, "scheduled")) r->status = GRAPH_AR_SCHEDULED;
    else return -1;
    if (!strcmp(au, "none")) r->audience = GRAPH_AUD_NONE;
    else if (!strcmp(au, "contacts")) r->audience = GRAPH_AUD_CONTACTS;
    else if (!strcmp(au, "all")) r->audience = GRAPH_AUD_ALL;
    else return -1;
    const char *in = json_str(o, "internal"), *ex = json_str(o, "external");
    if (!in || !ex || strlen(in) > GRAPH_AR_TEXT_MAX || strlen(ex) > GRAPH_AR_TEXT_MAX) return -1;
    r->internal = (char *)in;
    r->external = (char *)ex;
    if (r->status == GRAPH_AR_SCHEDULED) {
        double s = json_num(o, "start", 0), e = json_num(o, "end", 0);
        if (!(s > 0 && e > s && e < 253402300799000.0)) return -1;
        r->start = (int64_t)(s / 1000);
        r->end = (int64_t)(e / 1000);
    }
    return 0;
}

int graph_autoreply_patch(JBuf *b, const GraphAutoReply *r) {
    static const char *const ST[] = { "disabled", "alwaysEnabled", "scheduled" }, *const AU[] = { "none", "contactsOnly", "all" };
    jb_raw(b, "{\"automaticRepliesSetting\":{\"status\":");
    jb_str(b, ST[r->status]);
    jb_raw(b, ",\"externalAudience\":");
    jb_str(b, AU[r->audience]);
    jb_raw(b, ",\"internalReplyMessage\":");
    text_to_html(b, r->internal);
    jb_raw(b, ",\"externalReplyMessage\":");
    text_to_html(b, r->external);
    if (r->status == GRAPH_AR_SCHEDULED) {
        char s[40], e[40];
        graph_fmt_utc(r->start, s, sizeof s);
        graph_fmt_utc(r->end, e, sizeof e);
        jb_raw(b, ",\"scheduledStartDateTime\":{\"dateTime\":"); jb_str(b, s); jb_raw(b, ",\"timeZone\":\"UTC\"}");
        jb_raw(b, ",\"scheduledEndDateTime\":{\"dateTime\":"); jb_str(b, e); jb_raw(b, ",\"timeZone\":\"UTC\"}");
    }
    jb_raw(b, "}}");
    return b->oom ? -1 : 0;
}

void graph_autoreply_app_json(JBuf *b, const GraphAutoReply *r) {
    static const char *const ST[] = { "off", "on", "scheduled" }, *const AU[] = { "none", "contacts", "all" };
    jb_raw(b, "{\"status\":"); jb_str(b, ST[r->status]);
    jb_raw(b, ",\"audience\":"); jb_str(b, AU[r->audience]);
    jb_printf(b, ",\"start\":%lld,\"end\":%lld", (long long)r->start * 1000, (long long)r->end * 1000);
    jb_raw(b, ",\"internal\":"); jb_str(b, r->internal ? r->internal : "");
    jb_raw(b, ",\"external\":"); jb_str(b, r->external ? r->external : "");
    jb_raw(b, "}");
}

/* ---- server rules ---- */

static int nonempty(const JVal *v) {
    if (!v) return 0;
    switch (v->type) {
    case J_NULL: return 0;
    case J_BOOL: return v->num != 0;
    case J_NUM: return 1;
    case J_STR: return v->len > 0;
    case J_ARR: case J_OBJ: return v->len > 0;
    }
    return 1;
}

static int words(const JVal *arr, char (*out)[256], int *n) {
    *n = 0;
    if (!arr || arr->type == J_NULL) return 0;
    if (arr->type != J_ARR) return -1;
    for (const JVal *x = arr->kid; x; x = x->next) {
        if (x->type != J_STR || !x->len || x->len > 255 || *n >= GRAPH_RULE_WORDS) return -1;
        for (size_t i = 0; i < x->len; i++) if ((unsigned char)x->str[i] < 0x20) return -1;
        scopy(out[(*n)++], 256, x->str);
    }
    return 0;
}

int graph_parse_rules(const char *json, size_t len, GraphRule **out) {
    *out = NULL;
    if (!json || len > GRAPH_BODY_MAX) return -1;
    JDoc d;
    if (json_parse(json, len, &d, NULL, 0)) return -1;
    const JVal *v = ja(d.root, "value");
    if (!v) { json_free(&d); return -1; }
    GraphRule *rs = calloc(v->len ? (v->len < GRAPH_RULES_MAX ? v->len : GRAPH_RULES_MAX) : 1, sizeof *rs);
    if (!rs) { json_free(&d); return -1; }
    int n = 0;
    for (const JVal *x = v->kid; x && n < GRAPH_RULES_MAX; x = x->next) {
        if (x->type != J_OBJ || !graph_id_ok(json_str(x, "id"))) continue;
        GraphRule *r = &rs[n];
        memset(r, 0, sizeof *r);
        scopy(r->id, sizeof r->id, json_str(x, "id"));
        scopy(r->name, sizeof r->name, js(x, "displayName"));
        for (char *p = r->name; *p; p++) if ((unsigned char)*p < 0x20) *p = ' ';
        r->sequence = (int)json_num(x, "sequence", 0);
        r->enabled = jbool(x, "isEnabled");
        r->locked = jbool(x, "isReadOnly") || nonempty(json_get(x, "exceptions"));
        const JVal *c = jo(x, "conditions"), *a = jo(x, "actions");
        for (const JVal *k = c ? c->kid : NULL; k; k = k->next) {
            if (!strcmp(k->key, "senderContains")) { if (words(k, r->from, &r->nfrom)) r->locked = 1; }
            else if (!strcmp(k->key, "subjectContains")) { if (words(k, r->subject, &r->nsubject)) r->locked = 1; }
            else if (!strcmp(k->key, "bodyContains")) { if (words(k, r->body, &r->nbody)) r->locked = 1; }
            else if (nonempty(k)) r->locked = 1;
        }
        for (const JVal *k = a ? a->kid : NULL; k; k = k->next) {
            if (!strcmp(k->key, "moveToFolder")) { if (k->type == J_STR && graph_id_ok(k->str)) scopy(r->move_to, sizeof r->move_to, k->str); else if (nonempty(k)) r->locked = 1; }
            else if (!strcmp(k->key, "markAsRead")) r->mark_read = k->type == J_BOOL && k->num != 0;
            else if (!strcmp(k->key, "markImportance")) {
                const char *s = k->type == J_STR ? k->str : "";
                r->importance = !strcmp(s, "low") ? 1 : !strcmp(s, "normal") ? 2 : !strcmp(s, "high") ? 3 : 0;
            } else if (!strcmp(k->key, "assignCategories")) {
                if (k->type == J_ARR && k->len == 1 && k->kid->type == J_STR && k->kid->len < 128) scopy(r->category, sizeof r->category, k->kid->str);
                else if (nonempty(k)) r->locked = 1;
            } else if (!strcmp(k->key, "delete")) r->delete_it = k->type == J_BOOL && k->num != 0;
            else if (!strcmp(k->key, "stopProcessingRules")) r->stop = k->type == J_BOOL && k->num != 0;
            /* forwardTo, redirectTo, forwardAsAttachmentTo, permanentDelete, copyToFolder…: never written by Mail */
            else if (nonempty(k)) r->locked = 1;
        }
        n++;
    }
    json_free(&d);
    *out = rs;
    return n;
}

int graph_rule_from_app(const JVal *o, GraphRule *r) {
    memset(r, 0, sizeof *r);
    if (!o || o->type != J_OBJ) return -1;
    const char *name = json_str(o, "name");
    if (!name || !*name || strlen(name) > 255) return -1;
    for (const char *p = name; *p; p++) if ((unsigned char)*p < 0x20) return -1;
    scopy(r->name, sizeof r->name, name);
    r->enabled = json_bool(o, "enabled", 1);
    if (words(json_get(o, "from"), r->from, &r->nfrom) || words(json_get(o, "subject"), r->subject, &r->nsubject) || words(json_get(o, "body"), r->body, &r->nbody)) return -1;
    if (!r->nfrom && !r->nsubject && !r->nbody) return -1;
    const char *mv = json_str(o, "moveTo");
    if (mv && *mv) { if (!graph_id_ok(mv)) return -1; scopy(r->move_to, sizeof r->move_to, mv); }
    r->mark_read = json_bool(o, "markRead", 0);
    double imp = json_num(o, "importance", 0);
    if (imp < 0 || imp > 3 || imp != (int)imp) return -1;
    r->importance = (int)imp;
    const char *cat = json_str(o, "category");
    if (cat && *cat) { if (strlen(cat) > 127) return -1; scopy(r->category, sizeof r->category, cat); }
    r->delete_it = json_bool(o, "delete", 0);
    r->stop = json_bool(o, "stop", 0);
    double seq = json_num(o, "sequence", 1);
    r->sequence = seq >= 1 && seq <= 100000 ? (int)seq : 1;
    if (!r->move_to[0] && !r->mark_read && !r->importance && !r->category[0] && !r->delete_it) return -1;
    return 0;
}

static void word_arr(JBuf *b, int *first, const char *key, const char (*w)[256], int n) {
    if (!n) return;
    if (!*first) jb_raw(b, ",");
    *first = 0;
    jb_raw(b, "\"");
    jb_raw(b, key);
    jb_raw(b, "\":[");
    for (int i = 0; i < n; i++) { if (i) jb_raw(b, ","); jb_str(b, w[i]); }
    jb_raw(b, "]");
}

int graph_rule_json(JBuf *b, const GraphRule *r) {
    jb_raw(b, "{\"displayName\":"); jb_str(b, r->name);
    jb_printf(b, ",\"sequence\":%d,\"isEnabled\":%s,\"conditions\":{", r->sequence, r->enabled ? "true" : "false");
    int f = 1;
    word_arr(b, &f, "senderContains", r->from, r->nfrom);
    word_arr(b, &f, "subjectContains", r->subject, r->nsubject);
    word_arr(b, &f, "bodyContains", r->body, r->nbody);
    jb_raw(b, "},\"actions\":{");
    f = 1;
#define SEP() do { if (!f) jb_raw(b, ","); f = 0; } while (0)
    if (r->move_to[0]) { SEP(); jb_raw(b, "\"moveToFolder\":"); jb_str(b, r->move_to); }
    if (r->mark_read) { SEP(); jb_raw(b, "\"markAsRead\":true"); }
    if (r->importance) { static const char *const IM[] = { "", "low", "normal", "high" }; SEP(); jb_raw(b, "\"markImportance\":"); jb_str(b, IM[r->importance]); }
    if (r->category[0]) { SEP(); jb_raw(b, "\"assignCategories\":["); jb_str(b, r->category); jb_raw(b, "]"); }
    if (r->delete_it) { SEP(); jb_raw(b, "\"delete\":true"); }
    if (r->stop) { SEP(); jb_raw(b, "\"stopProcessingRules\":true"); }
#undef SEP
    jb_raw(b, "}}");
    return b->oom ? -1 : 0;
}

static void app_words(JBuf *b, const char *key, const char (*w)[256], int n) {
    jb_raw(b, ",\""); jb_raw(b, key); jb_raw(b, "\":[");
    for (int i = 0; i < n; i++) { if (i) jb_raw(b, ","); jb_str(b, w[i]); }
    jb_raw(b, "]");
}

void graph_rules_app_json(JBuf *b, const GraphRule *r, int n) {
    jb_raw(b, "[");
    for (int i = 0; i < n; i++) {
        const GraphRule *x = &r[i];
        if (i) jb_raw(b, ",");
        jb_raw(b, "{\"id\":"); jb_str(b, x->id);
        jb_raw(b, ",\"name\":"); jb_str(b, x->name);
        jb_printf(b, ",\"sequence\":%d,\"enabled\":%s,\"locked\":%s", x->sequence, x->enabled ? "true" : "false", x->locked ? "true" : "false");
        app_words(b, "from", x->from, x->nfrom);
        app_words(b, "subject", x->subject, x->nsubject);
        app_words(b, "body", x->body, x->nbody);
        jb_raw(b, ",\"moveTo\":"); jb_str(b, x->move_to);
        jb_printf(b, ",\"markRead\":%s,\"importance\":%d", x->mark_read ? "true" : "false", x->importance);
        jb_raw(b, ",\"category\":"); jb_str(b, x->category);
        jb_printf(b, ",\"delete\":%s,\"stop\":%s}", x->delete_it ? "true" : "false", x->stop ? "true" : "false");
    }
    jb_raw(b, "]");
}

int graph_parse_folders(const char *json, size_t len, GraphFolder **out, char *next, size_t ncap) {
    *out = NULL;
    if (!json || len > GRAPH_BODY_MAX) return -1;
    JDoc d;
    if (json_parse(json, len, &d, NULL, 0)) return -1;
    const JVal *v = ja(d.root, "value");
    if (!v || links(d.root, next, ncap, NULL, 0)) { json_free(&d); return -1; }
    GraphFolder *f = calloc(v->len ? (v->len < GRAPH_PAGE_MAX ? v->len : GRAPH_PAGE_MAX) : 1, sizeof *f);
    if (!f) { json_free(&d); return -1; }
    int n = 0;
    for (const JVal *x = v->kid; x && n < GRAPH_PAGE_MAX; x = x->next) {
        if (x->type != J_OBJ || !graph_id_ok(json_str(x, "id"))) continue;
        scopy(f[n].id, sizeof f[n].id, json_str(x, "id"));
        scopy(f[n].name, sizeof f[n].name, js(x, "displayName"));
        for (char *p = f[n].name; *p; p++) if ((unsigned char)*p < 0x20) *p = ' ';
        n++;
    }
    json_free(&d);
    *out = f;
    return n;
}

/* ---- scheduled send ---- */

int graph_defer_json(JBuf *b, int64_t when, const JVal *bcc) {
    char t[40];
    graph_fmt_utc(when, t, sizeof t);
    jb_raw(b, "{\"singleValueExtendedProperties\":[{\"id\":\"SystemTime 0x3FEF\",\"value\":\"");
    jb_raw(b, t);
    jb_raw(b, "Z\"}]");
    int first = 1, k = 0;
    for (const JVal *x = bcc && bcc->type == J_ARR ? bcc->kid : NULL; x && k < 500; x = x->next) {
        const char *e = json_str(x, "email");
        if (!e || !strchr(e, '@') || strlen(e) > 250) continue;
        jb_raw(b, first ? ",\"bccRecipients\":[" : ",");
        first = 0;
        jb_raw(b, "{\"emailAddress\":{\"address\":"); jb_str(b, e);
        jb_raw(b, ",\"name\":"); jb_str(b, js(x, "name"));
        jb_raw(b, "}}");
        k++;
    }
    if (!first) jb_raw(b, "]");
    jb_raw(b, "}");
    return b->oom ? -1 : 0;
}

int graph_mime_plain(const char *raw, size_t n) {
    if (!raw || !n) return 0;
    /* the header ends at the first empty line */
    size_t end = n;
    for (size_t i = 0; i + 1 < n; i++) {
        if (raw[i] == '\n' && (raw[i + 1] == '\n' || (raw[i + 1] == '\r' && i + 2 < n && raw[i + 2] == '\n'))) { end = i + 1; break; }
    }
    for (size_t i = 0; i < end; ) {
        size_t ls = i;
        while (i < end && raw[i] != '\n') i++;
        i++;
        if (ls + 13 <= end && !strncasecmp(raw + ls, "Content-Type:", 13)) {
            /* the value with its continuation lines */
            char v[256];
            size_t k = 0;
            for (size_t p = ls + 13; p < end && k + 1 < sizeof v; p++) {
                if (raw[p] == '\n') { if (p + 1 < end && (raw[p + 1] == ' ' || raw[p + 1] == '\t')) continue; break; }
                if (raw[p] != '\r') v[k++] = raw[p];
            }
            v[k] = 0;
            const char *s = v;
            while (*s == ' ' || *s == '\t') s++;
            return strncasecmp(s, "multipart/signed", 16) && strncasecmp(s, "multipart/encrypted", 19) && strncasecmp(s, "application/pkcs7-mime", 22) &&
                   strncasecmp(s, "application/x-pkcs7-mime", 24);
        }
    }
    return 1;
}

const char *graph_respond_verb(const char *ps) {
    if (!ps) return NULL;
    if (!strcmp(ps, "ACCEPTED")) return "accept";
    if (!strcmp(ps, "DECLINED")) return "decline";
    if (!strcmp(ps, "TENTATIVE")) return "tentativelyAccept";
    return NULL;
}

static const char *addr_only(const char *a) {
    while (a && (*a == ' ' || *a == '\t')) a++;
    if (a && !strncasecmp(a, "mailto:", 7)) a += 7;
    return a ? a : "";
}

int graph_invite_matches(const char *method, const char *invite_organizer, const char *stored_organizer) {
    if (!method || strcasecmp(method, "REQUEST")) return 0;
    const char *a = addr_only(invite_organizer), *b = addr_only(stored_organizer);
    if (!*a || !*b || !strchr(a, '@') || strlen(a) > 254) return 0;
    for (const char *p = a; *p; p++) if ((unsigned char)*p <= 0x20 || *p == '<' || *p == '>' || *p == '"' || *p == ',') return 0;
    return !strcasecmp(a, b);
}
