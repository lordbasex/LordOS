/* vfill_test.c — the items of every open vault, put together (src/vault/vfill.c), with stand-ins for the vaults: the order, the limits, one that
 * doesn't answer, one that locks while it is asked, and what one that has open a file made to do harm may say. With real lord-vaults:
 * tests/vfill_e2e.c. */
#include "vault/vfill.h"
#include "vault/vclient.h"
#include "vault/vlist.h"
#include "vault/vplace.h"
#include "sec/json.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, total;
static const char *seen = "";
static void check_(int ok, const char *w, int line) { total++; if (!ok) { fails++; printf("FAIL line %d: %s (%.600s)\n", line, w, seen); } }
#define check(c, w) check_(!!(c), w, __LINE__)

/* the list and the vaults */
static struct { unsigned no, open; char name[VLIST_NAME]; } v[VLIST_MAX];
static int nv, sends = 1, nasked, nforgot, npeople;
static unsigned save_in;
static struct { unsigned no; uint32_t id; char json[80]; } asked[64];
int vplace_names(unsigned no[], char name[][VLIST_NAME], int max, unsigned *save) { int n = 0; for (; n < nv && n < max; n++) { no[n] = v[n].no; memcpy(name[n], v[n].name, VLIST_NAME); } *save = save_in; return n; }
unsigned vc_vault_open(unsigned no) { for (int i = 0; i < nv; i++) if (v[i].no == no) return v[i].open; return 0; }
int vc_request_private_of(unsigned no, const char *json, size_t len, size_t max, int save) {
    static int id;
    if (!sends || !vc_vault_open(no) || save || max != VFILL_BYTES) return -1;
    asked[nasked].no = no;
    asked[nasked].id = (uint32_t)++id;
    snprintf(asked[nasked].json, sizeof asked[0].json, "%.*s", (int)len, json);
    return (int)asked[nasked++].id;
}
void vc_forget(uint32_t id) { (void)id; nforgot++; }
static int here(void) { return !npeople; }

static void vaults(int n, int open) {
    nv = n;
    for (int i = 0; i < n; i++) { v[i].no = (unsigned)i; v[i].open = i < open ? (unsigned)(10 + i) : 0; snprintf(v[i].name, sizeof v[i].name, "V%d", i); }
    nasked = nforgot = 0;
}
static uint32_t id_of(unsigned no) { for (int i = nasked - 1; i >= 0; i--) if (asked[i].no == no) return asked[i].id; return 0; }
static int say(unsigned no, const char *s) { return vfill_reply(id_of(no), s, strlen(s)); }
static char *got;
static uint32_t got_id;
static const char *take(double now) { size_t n = 0; free(got); got = vfill_take(now, &got_id, &n); seen = got ? got : "(nothing)"; if (got && strlen(got) != n) return "bad length"; return seen; }
static uint32_t start(double now) { int bad = 0; uint32_t id = vfill_start(now, &bad); return bad ? 1 : id; }
#define ONE(id, t) "{\"ok\":true,\"entries\":[{\"id\":\"" id "\",\"cat\":\"ssh\",\"title\":\"" t "\"}]}"
#define NONE "{\"ok\":true,\"entries\":[]}"
static int entries(const char *j) { JDoc d; if (json_parse(j, strlen(j), &d, NULL, 0)) return -1; const JVal *l = json_get(d.root, "entries"); int n = 0; for (const JVal *e = l ? l->kid : NULL; e; e = e->next) n++; json_free(&d); return n; }

int main(void) {
    vfill_set_alone(here);
    vaults(1, 1);
    check(start(0) == 0 && nasked == 0 && !vfill_several(), "one vault: nothing is asked here");
    vaults(3, 3);
    npeople = 1;
    int watched = 0;
    check(vfill_start(0, &watched) == 0 && watched == VFILL_WATCHED && nasked == 0 && vfill_can(1) == VFILL_WATCHED && vfill_can(0) == VFILL_MAY, "somebody else sees the screen: nothing is asked, and it is said why");
    vaults(1, 1);
    check(vfill_start(0, &watched) == 0 && !watched, "nothing to say about it with one vault");
    vaults(3, 3);
    npeople = 0;
    check(vfill_several() && vfill_can(0) == VFILL_MAY && vfill_can(2) == VFILL_MAY && vfill_can(3) == VFILL_SHUT, "which may be asked");

    /* the order is the list's, whoever answers first */
    save_in = 2;
    uint32_t id = start(0);
    check(id >= 0x80000000u && nasked == 3 && vfill_pending() && !strcmp(asked[0].json, "{\"op\":\"list\",\"look\":true}"), "the three are asked, without renewing their clocks");
    check(!strcmp(take(10), "(nothing)"), "not yet");
    check(say(2, ONE("c2", "dos")) && say(0, ONE("c0", "cero")) && !strcmp(take(20), "(nothing)"), "nor with two");
    check(say(1, ONE("c1", "uno")) && !vfill_pending(), "the last one");
    check(!strcmp(take(30), "{\"ok\":true,\"save\":2,\"vaults\":[{\"no\":0,\"name\":\"V0\",\"open\":10},{\"no\":1,\"name\":\"V1\",\"open\":11},{\"no\":2,\"name\":\"V2\",\"open\":12}],\"entries\":["
                            "{\"vault\":0,\"id\":\"c0\",\"cat\":\"ssh\",\"title\":\"cero\"},{\"vault\":1,\"id\":\"c1\",\"cat\":\"ssh\",\"title\":\"uno\"},{\"vault\":2,\"id\":\"c2\",\"cat\":\"ssh\",\"title\":\"dos\"}],\"late\":[]}") && got_id == id, "the answer");
    check(!strcmp(take(40), "(nothing)") && !say(1, ONE("c1", "uno")), "once");

    /* locked ones: not asked, not named */
    vaults(3, 1);
    start(0);
    check(nasked == 1 && say(0, NONE) && !strstr(take(1), "V1") && !strstr(seen, "V2") && !strstr(seen, "\"no\":1"), "a locked one is neither asked nor named");
    vaults(3, 0);
    check(start(0) >= 0x80000000u && nasked == 0 && !strcmp(take(0), "{\"ok\":true,\"save\":2,\"vaults\":[],\"entries\":[],\"late\":[]}"), "none open");
    vaults(3, 3);
    v[0].open = 0;
    start(0);
    check(nasked == 2 && say(1, NONE) && say(2, ONE("c2", "dos")) && strstr(take(1), "\"vaults\":[{\"no\":1"), "the first one locked, others open");

    /* locks while it is asked */
    vaults(3, 3);
    start(0);
    say(0, NONE); say(2, ONE("c2", "dos"));
    check(say(1, "{\"error\":\"locked\"}") && !strstr(take(1), "V1") && strstr(seen, "\"late\":[]"), "it says it is locked: out, unnamed");
    start(0);
    say(0, NONE); say(1, ONE("c1", "uno")); say(2, ONE("c2", "dos"));
    v[1].open = 0;
    check(!strstr(take(1), "uno") && !strstr(seen, "V1") && strstr(seen, "dos"), "it locks after it answered: what it said isn't used");
    vaults(3, 3);
    start(0);
    say(0, NONE); say(1, ONE("c1", "uno")); say(2, NONE);
    v[1].open = 99;
    check(!strstr(take(1), "uno"), "nor if it was opened again meanwhile");
    vaults(3, 3);
    start(0);
    say(0, ONE("c0", "cero")); say(1, ONE("c1", "uno")); say(2, NONE);
    npeople = 1;
    check(!strstr(take(1), "uno") && strstr(seen, "cero") && !strstr(seen, "V1"), "somebody came to look: only the principal's");
    npeople = 0;

    /* one that doesn't answer */
    vaults(3, 3);
    start(100);
    say(0, ONE("c0", "cero")); say(2, ONE("c2", "dos"));
    check(!strcmp(take(100 + VFILL_MS - 1), "(nothing)"), "waited for");
    check(strstr(take(100 + VFILL_MS), "\"late\":[1]") && strstr(seen, "cero") && strstr(seen, "dos") && strstr(seen, "V1") && nforgot == 1, "then without it: named, and its answer forgotten");
    check(!say(1, ONE("c1", "uno")), "it comes too late");
    sends = 0;
    start(0);
    check(strstr(take(0), "\"late\":[0,1,2]"), "none can be asked: at once");
    sends = 1;

    /* what one may say */
    static const char *const bad[] = { "", "x", "[]", "{}", "null", "{\"ok\":true}", "{\"ok\":true,\"entries\":{}}", "{\"ok\":false,\"entries\":[]}", "{\"ok\":true,\"entries\":[{\"id\":\"a\"}", "{\"error\":\"failed\"}",
                                       "{\"ok\":true,\"entries\":[]} {\"ok\":true}", "{\"error\":\"it was \\\"locked\\\" by somebody, with a long tale about it that goes on\"}" };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        vaults(2, 2);
        start(0);
        check(say(0, NONE) && say(1, bad[i]) && strstr(take(1), "\"late\":[1]") && entries(seen) == 0, bad[i]);
    }
    vaults(2, 2);
    start(0);
    say(0, NONE);
    say(1, "{\"ok\":true,\"save\":1,\"vaults\":[{\"no\":0,\"name\":\"otra\"}],\"entries\":[{\"vault\":0,\"id\":\"c1\",\"cat\":\"ssh\",\"title\":\"a\\\"b\\\\c\\u202egnp\\u0007\\n d\",\"sub\":7,\"password\":\"secreto\",\"f\":[{\"k\":\"password\",\"v\":\"secreto\"}],\"notes\":\"secreto\"},"
           "{\"id\":\"../x\",\"title\":\"no\"},{\"id\":\"\",\"title\":\"no\"},{\"title\":\"no\"},7,null,{\"id\":\"c2\",\"trash\":5,\"title\":\"tirada\"},{\"id\":\"c3\",\"trash\":\"x\",\"title\":\"tirada\"},{\"id\":\"c4\",\"trash\":0,\"title\":\"\\u2066\"}],\"late\":[0]}");
    take(1);
    check(entries(seen) == 2 && !strstr(seen, "secreto") && !strstr(seen, "otra") && !strstr(seen, "tirada") && strstr(seen, "\"late\":[]"), "only what is needed of each, and of its own vault");
    check(strstr(seen, "{\"vault\":1,\"id\":\"c1\",\"cat\":\"ssh\",\"title\":\"a\\\"b\\\\cgnp  d\"},{\"vault\":1,\"id\":\"c4\"}"), "cleaned; the vault's number is put here");
    /* sizes */
    size_t cap = 40u << 20, n = 0;
    char *big = malloc(cap);
    char lon[2001];
    memset(lon, 0, sizeof lon);
    for (int i = 0; i < 2000; i += 2) memcpy(lon + i, "ñ", 2);
    n += (size_t)snprintf(big, cap, "{\"ok\":true,\"entries\":[{\"id\":\"aa\",\"title\":\"%s\",\"sub\":\"%s\",\"url\":\"%s\",\"host\":\"%s\",\"cat\":\"%s\"}]}", lon, lon, lon, lon, lon);
    start(0);
    say(0, NONE);
    check(vfill_reply(id_of(1), big, n) && entries(take(1)) == 1 && strlen(seen) < 1700, "long texts are cut, at a whole letter");
    n = (size_t)snprintf(big, cap, "{\"ok\":true,\"entries\":[");
    for (int i = 0; i < VFILL_ITEMS + 500; i++) n += (size_t)snprintf(big + n, cap - n, "%s{\"id\":\"%x\",\"title\":\"t%d\"}", i ? "," : "", i, i);
    n += (size_t)snprintf(big + n, cap - n, "]}");
    start(0);
    say(0, ONE("c0", "cero"));
    check(vfill_reply(id_of(1), big, n) && entries(take(1)) == VFILL_ITEMS + 1, "no more items than the limit, and the others' are whole");
    memset(big, ' ', cap);
    memcpy(big, NONE, sizeof NONE - 1);
    start(0);
    say(0, ONE("c0", "cero"));
    check(vfill_reply(id_of(1), big, VFILL_BYTES + 1) && strstr(take(1), "\"late\":[1]") && entries(seen) == 1, "nor more bytes");
    free(big);

    /* several looks at once, and looks that nobody took */
    vaults(2, 2);
    for (int i = 0; i < 4; i++) check(start(1000) > 1, "four at once");
    int e = 0;
    check(vfill_start(1500, &e) == 0 && e, "a fifth is refused");
    check(vfill_start(1000 + 2 * VFILL_MS + 1, &e) && !e, "a forgotten one gives its place");
    for (int i = 0; i < 6; i++) take(1e6);
    check(!strcmp(take(1e6), "(nothing)") && !vfill_pending(), "all told");
    vaults(VLIST_MAX, VLIST_MAX);
    start(0);
    check(nasked == VC_OPEN_MAX, "never more than can be open");
    take(1e6);
    free(got);
    printf("vfill-test: %d/%d\n", total - fails, total);
    return fails ? 1 : 0;
}
