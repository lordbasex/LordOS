/* backup_js_test.c — lord.backup's calls about how encrypted backups open (ui/js_backup.c), and who may make them: the person at this computer, somebody who
 * watches from afar (or a locked session), an agent whose input it is. backup.c is a stub here: what matters is what gets to it and what comes back. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/backup/backup.h"
#include "../src/secret/secfield.h"
#include "../src/ui/js_backup.h"

static int fails, checks, who, owns, delivering, asked, noted, looked, open_fields = 3, restored, saved, saved_by = -1;
static char into_[64], to_[64];
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)
#define REC "ABCD-EFGH-JKLM-NPQR"
static int whose(void) { return who; }
int hands_agent_owns_input(void) { return owns; }
int hands_delivering(void) { return delivering; }
int backup_keys_ask(const BackupKeysAsk *q, char *err, size_t n) { (void)q; (void)err; (void)n; asked++; return 7; }
int backup_keys_noted(int id) { noted++; return id == 7 ? 0 : -1; }
void backup_keys_cancel(int id) { (void)id; }
int backup_keys_look(const char *const *p, int n, char *err, size_t en) { (void)p; (void)n; (void)err; (void)en; looked++; return 0; }
char *backup_keys_op(void) { return strdup("{\"id\":7,\"st\":\"recovery\",\"left\":0,\"code\":\"\",\"recovery\":\"" REC "\",\"set\":\"00112233\"}"); }
void backup_away(void) { }
int secfield_close(int h) { (void)h; open_fields--; return 0; }
size_t secfield_chars(int h) { (void)h; return 5; }
int secfield_same(int a, int b) { (void)a; (void)b; return 1; }
int secfield_take(int h, void (*use)(const char *, size_t, void *), void *ctx) { (void)h; use("abcde", 5, ctx); return 0; }
int secfield_take_all(const int *h, int n, void (*use)(const char *const *, const size_t *, void *), void *ctx) {
    const char *t[8];
    size_t b[8];
    (void)h;
    for (int i = 0; i < n; i++) { t[i] = "abcde"; b[i] = 5; }
    use(t, b, ctx);
    return 0;
}
/* the rest of lord.backup, which isn't asked here */
char *backup_status_json(void) { return strdup("{}"); }
char *backup_config_json(void) { return strdup("{}"); }
char *backup_settings_json(void) { return strdup("{}"); }
int backup_configure(const char *j, char *e, size_t n) { (void)j; (void)e; (void)n; return 0; }
int backup_settings_set_by(int w, const char *j, char *e, size_t n) { (void)j; (void)e; (void)n; saved++; saved_by = w; return 0; }
int backup_run_now_at(const BkAt *a, char *e, size_t n) { (void)a; (void)e; (void)n; return 0; }
int backup_pause_at(const BkAt *a, int on, char *e, size_t n) { (void)a; (void)on; (void)e; (void)n; return 0; }
int backup_cancel_at(const BkAt *a, char *e, size_t n) { (void)a; (void)e; (void)n; return 0; }
int backup_lock_at(const BkAt *a, char *e, size_t n) { (void)a; (void)e; (void)n; return 0; }
char *backup_list_json_at(const BkAt *a, char *e, size_t n) { (void)a; (void)e; (void)n; return strdup("[]"); }
char *backup_ls_json_at(const BkAt *a, const char *i, const char *r, char *e, size_t n) { (void)a; (void)i; (void)r; (void)e; (void)n; return strdup("[]"); }
int backup_restore_places_at(const BkAt *a, const char *i, const char *const *r, int k, int x, const char *s, const char *t, const char *to, char *e, size_t n) { (void)a; (void)i; (void)r; (void)k; (void)x; (void)s; (void)e; (void)n; restored++; snprintf(into_, sizeof into_, "%s", to ? to : "-"); snprintf(to_, sizeof to_, "%s", t ? t : "-"); return 0; }
int backup_delete_at(const BkAt *a, const char *i, char *e, size_t n) { (void)a; (void)i; (void)e; (void)n; return 0; }
int backup_unlock_at(const BkAt *a, const char *p, int c, char *e, size_t n) { (void)a; (void)p; (void)c; (void)e; (void)n; return 0; }
int backup_snapshot_path_at(const BkAt *a, const char *i, char *o, size_t n, char *e, size_t en) { (void)a; (void)i; (void)o; (void)n; (void)e; (void)en; return -1; }

static char out[2000];
static const char *js(JSContext *c, const char *code) {
    char s[2000];
    snprintf(s, sizeof s, "(() => { try { return JSON.stringify(%s) } catch (e) { return 'threw ' + (e.code || e.message) } })()", code);
    JSValue r = JS_Eval(c, s, strlen(s), "<test>", JS_EVAL_TYPE_GLOBAL);
    const char *t = JS_ToCString(c, r);
    snprintf(out, sizeof out, "%s", t ? t : "(none)");
    JS_FreeCString(c, t);
    JS_FreeValue(c, r);
    return out;
}
#define ASK "lord.backup.keysAsk({ what: 'open', job: 'j', dest: 'd', proof: 'password' }, { proofPassword: 3 })"
#define BACK "lord.backup.restore('2027-01-01-000000', '.lordos-places/12345678', { job: 'j', dest: 'd', into: '/home/ana/Back' })"
#define SAVE "lord.backup.configure({ jobs: [{ id: 'j', sources: ['', { n: 1, path: '/srv/x' }] }] })"
int main(void) {
    JSRuntime *rt = JS_NewRuntime();
    JSContext *c = JS_NewContext(rt);
    JSValue g = JS_GetGlobalObject(c), lord = JS_NewObject(c);
    js_backup_register(c, lord);
    JS_SetPropertyStr(c, g, "lord", lord);
    JS_FreeValue(c, g);
    js_backup_set_who(whose);
    /* the person at this computer */
    CHECK(!strcmp(js(c, ASK), "7") && asked == 1, "asked: %s", out);
    CHECK(strstr(js(c, "lord.backup.keysOp()"), REC) && !strstr(out, "hidden"), "the new recovery key: %s", out);
    CHECK(!strcmp(js(c, "lord.backup.keysNoted(7)"), "true") && noted == 1, "noted: %s", out);
    CHECK(!strcmp(js(c, "lord.backup.keysLook(['/media/x'])"), "true") && looked == 1, "looked: %s", out);
    CHECK(!strcmp(js(c, "lord.backup.keysAsk({ what: 'open' }, { proofPassword: 'a text' })"), "threw sys.badArgument") && asked == 1, "a password is never a text: %s", out);
    CHECK(!strstr(js(c, BACK), "threw") && restored == 1 && !strcmp(into_, "/home/ana/Back") && !strcmp(to_, "-"), "what was on another disk, where the person says: %s, %s", out, into_);
    CHECK(!strstr(js(c, "lord.backup.restore('2027-01-01-000000', '', { job: 'j', dest: 'd' })"), "threw") && restored == 2 && !strcmp(into_, "-"), "and without saying: %s, %s", out, into_);
    CHECK(!strstr(js(c, SAVE), "threw") && saved == 1 && saved_by == 0, "the settings, by the person: %s, %d", out, saved_by);
    /* anybody else */
    static const struct { const char *name; int who, owns, delivering; const char *code; } O[] = {
        { "a viewer, or locked", 1, 0, 0, "threw backup.keys.afar" }, { "an agent, says lord-server", 2, 0, 0, "threw hands.refused" },
        { "an agent's was the last input", 0, 1, 0, "threw hands.refused" }, { "an agent's call", 0, 0, 1, "threw hands.refused" }, { "both", 1, 1, 0, "threw hands.refused" } };
    for (size_t i = 0; i < sizeof O / sizeof *O; i++) {
        who = O[i].who; owns = O[i].owns; delivering = O[i].delivering; open_fields = 1;
        CHECK(!strcmp(js(c, ASK), O[i].code) && asked == 1, "%s: asking: %s", O[i].name, out);
        CHECK(!strcmp(js(c, BACK), O[i].code) && restored == 2, "%s: restoring where it says: %s, %d", O[i].name, out, restored);
        js(c, SAVE);                    /* backup.c is told who, and refuses a folder of another disk that is new (tests/backup_outside_cases.h, "who") */
        CHECK(saved == 2 + (int)i && saved_by == (strstr(O[i].code, "hands") ? 2 : 1), "%s: the settings say whose they are: %d", O[i].name, saved_by);
        CHECK(!open_fields, "%s: and what was typed is wiped", O[i].name);
        CHECK(!strcmp(js(c, "lord.backup.keysNoted(7)"), O[i].code) && noted == 1, "%s: noted: %s", O[i].name, out);
        CHECK(!strcmp(js(c, "lord.backup.keysLook(['/media/x'])"), O[i].code) && looked == 1, "%s: looking: %s", O[i].name, out);
        CHECK(!strstr(js(c, "lord.backup.keysOp()"), "ABCD") && strstr(out, "\"recovery\":\"\"") && strstr(out, "\"hidden\":true") && strstr(out, "\"st\":\"recovery\""), "%s: the recovery key isn't told, and that is: %s", O[i].name, out);
    }
    who = owns = delivering = 0;
    CHECK(strstr(js(c, "lord.backup.keysOp()"), REC), "and the person has it again");
    JS_FreeContext(c);
    JS_FreeRuntime(rt);
    printf("backup-js-test: %d checks, %d failed\n", checks, fails);
    return !!fails;
}
