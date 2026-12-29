/* vault_roundtrip_test.c — nothing an item holds is lost when its vault is written: every field type, mark, date, attachment,
 * version and kind of system item, compared piece by piece (never through the function that writes them) after a save, after
 * locking and opening, in the exported copy, in the .bak, after changing the password, a way to open added and taken off, and
 * a new recovery key. lord-vault's own code. */
#define main vault_main_
#include "../src/vault/vault.c"
#undef main
#include <sys/mman.h>

static int fails, total;
static void check_(int ok, const char *what, const char *where) { total++; if (!ok) { fails++; printf("FAIL: %s: %s\n", where, what); } }
#define ok(c, w, at) check_(!!(c), w, at)

int fido_hmac_secret(int fd, const char *rp, const char *pin, const uint8_t *cred, size_t cl, const uint8_t salt[32], uint8_t out[32], int ms, FidoStatusCb cb, void *ud) { (void)fd; (void)rp; (void)pin; (void)cred; (void)cl; (void)salt; (void)out; (void)ms; (void)cb; (void)ud; return FIDO_ERR_IO; }
int fido_make_credential(int fd, const char *rp, const char *pin, uint8_t *cred, size_t *cl, int ms, FidoStatusCb cb, void *ud) { (void)fd; (void)rp; (void)pin; (void)cred; (void)cl; (void)ms; (void)cb; (void)ud; return FIDO_ERR_IO; }
int fido_get_info(int fd, FidoInfo *info) { (void)fd; (void)info; return FIDO_ERR_IO; }      /* (these two: only safevault.c) */
int fido_has_credential(int fd, const char *rp, const uint8_t *cred, size_t cl) { (void)fd; (void)rp; (void)cred; (void)cl; return FIDO_ERR_IO; }      /* (only bkways.c) */
void fido_cancel(int fd) { (void)fd; }
const char *fido_strerror(int e) { (void)e; return "error"; }

static int peer;
static char last[1 << 20];
static const char *ask(const char *json, int fd) {
    VMsg m = { .kind = VW_REQ, .id = 1, .json = (char *)json, .len = strlen(json), .nfds = fd >= 0 };
    m.fds[0] = fd;
    handle_request(&chans[0], &m, 0);
    last[0] = 0;
    for (struct pollfd p = { peer, POLLIN, 0 }; poll(&p, 1, 0) > 0;) { VMsg r; if (vw_recv(peer, &r, &vw_malloc)) break; if (r.kind == VW_REP) snprintf(last, sizeof last, "%s", r.json); vw_msg_free(&r, &vw_malloc); }
    return last;
}
static int good(const char *r) { return strstr(r, "\"ok\":true") != NULL; }

/* every type a field can have (vmodel.c valid_ftype), with text that is hard to write */
static const char *const TYPES[] = { "text", "hidden", "url", "date", "number", "file", "totp", "email", "multiline", "pin", "bool" };
static const char HARD[] = "a\\\"b\\\\c\\n\\t\\r\\u0001 <&> ñ \\u4f60\\ud83d\\ude00 } ] ,";

static void items(VjB *b) {
    char t[2000];
    vb_raw(b, "{\"v\":1,\"meta\":{\"autolock\":120,\"clip\":45,\"nested\":{\"a\":[1,2,{\"b\":null}]}},"
              "\"cats\":[{\"id\":\"u1\",\"name\":\"Mía\",\"icon\":\"folder\",\"color\":\"#0a84ff\",\"template\":\"internet\",\"parent\":\"finance\",\"fields\":[{\"k\":\"c1\",\"t\":\"text\",\"l\":\"Nro\"}]}],"
              "\"tags\":[{\"name\":\"t1\",\"color\":\"#ff0000\"}],\"entries\":[");
    /* what each kind of item is told apart by */
    static const struct { const char *cat, *x; } K[] = {
        { "general", NULL }, { "u1", "{\"any\":\"thing\",\"n\":[1,2]}" }, { "notes", "{\"passkey\":true}" },
        { "keyring", "{\"kr\":{\"owner\":\"lpk:app\",\"service\":\"s\",\"account\":\"a\",\"share\":[\"lpk:b\"]}}" },
        { "keyring", "{\"kr\":{\"owner\":\"mail-oauth\",\"service\":\"s\",\"account\":\"a\"}}" },
        { "keyring", "{\"kr\":{\"owner\":\"mail-cache\",\"service\":\"s\",\"account\":\"a\"}}" },
        { "secrets", "{\"ss\":{\"attrs\":{\"xdg:schema\":\"x\"},\"ctype\":\"text/plain\"}}" },
        { "mailkeys", "{\"mk\":{\"kind\":\"pgp\",\"id\":\"00\",\"email\":\"a@b.test\",\"created\":1,\"expires\":2,\"revoked\":false}}" },
        { "mailkeys", "{\"mk\":{\"kind\":\"smime\",\"id\":\"11\",\"email\":\"a@b.test\",\"created\":1,\"expires\":2,\"revoked\":true}}" },
    };
    for (size_t i = 0; i < sizeof K / sizeof *K; i++) {
        snprintf(t, sizeof t, "%s{\"id\":\"%032zx\",\"cat\":\"%s\",\"title\":\"%s %zu\",%s\"fav\":%s,\"arch\":%s,\"trash\":%d,\"created\":%zu,\"modified\":%zu,\"pwch\":%zu,\"rotate\":%zu,\"tags\":[\"t1\",\"%s\"],\"f\":[",
                 i ? "," : "", i + 1, K[i].cat, HARD, i, i % 2 ? "\"notes\":\"line\\nline\"," : "", i % 2 ? "true" : "false", i % 3 ? "false" : "true", i == 2 ? 1700000009 : 0, 1700000001 + i, 1700000002 + i, 1700000003 + i, 30 * i, HARD);
        vb_raw(b, t);
        for (size_t f = 0; f < sizeof TYPES / sizeof *TYPES; f++) {
            snprintf(t, sizeof t, "%s{\"k\":\"k%zu\",\"t\":\"%s\",%s\"v\":\"%s%zu\"}", f ? "," : "", f, TYPES[f], f % 2 ? "\"l\":\"La\\\"bel\"," : "", HARD, f);
            vb_raw(b, t);
        }
        /* the names the code treats in a way of their own, a repeated one and an empty one */
        vb_raw(b, ",{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"pw\"},{\"k\":\"private_key\",\"t\":\"hidden\",\"v\":\"PRIVATE\"},{\"k\":\"public_key\",\"t\":\"multiline\",\"v\":\"PUBLIC\"},"
                  "{\"k\":\"url\",\"t\":\"url\",\"v\":\"one\"},{\"k\":\"url\",\"t\":\"url\",\"v\":\"two\"},{\"k\":\"empty\",\"t\":\"text\",\"v\":\"\"}],\"att\":[],");
        vb_raw(b, "\"hist\":[{\"t\":5,\"title\":\"before\",\"f\":[{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"old\"},{\"k\":\"private_key\",\"t\":\"hidden\",\"v\":\"OLDPRIV\"}]}]");
        if (K[i].x) { vb_raw(b, ",\"x\":"); vb_raw(b, K[i].x); }
        vb_raw(b, "}");
    }
    vb_raw(b, "]}");
}

static int s_eq(const char *a, const char *b) { return a && b ? !strcmp(a, b) : a == b; }
/* plain: how to read an attachment of each side */
static void same(const VModel *a, const VModel *b, const char *at) {
    char w[200];
    ok(a->n == b->n, "the number of items", at);
    ok(s_eq(a->meta, b->meta) && s_eq(a->cats, b->cats) && s_eq(a->tags, b->tags), "settings, categories and tags", at);
    for (int i = 0; i < a->n && i < b->n; i++) {
        const VEntry *x = a->e[i], *y = vm_find(b, x->id);
#define T(c, what) do { snprintf(w, sizeof w, "item %d (%s%s): %s", i, x->cat, x->sealed ? ", sealed" : x->mailkey ? ", mail key" : "", what); ok(c, w, at); } while (0)
        if (!y) { T(0, "is there"); continue; }
        T(s_eq(x->cat, y->cat) && s_eq(x->title, y->title) && s_eq(x->notes, y->notes), "category, title, notes");
        T(x->fav == y->fav && x->arch == y->arch && x->rotate == y->rotate && x->trash == y->trash, "favorite, archived, reminder, trash");
        T(x->created == y->created && x->modified == y->modified && x->pwch == y->pwch, "dates");
        T(s_eq(x->hist, y->hist), "past versions");
        T(s_eq(x->x, y->x), "extra data");
        T(x->sealed == y->sealed && x->mailkey == y->mailkey && !memcmp(x->pwhash, y->pwhash, 16), "marks");
        T(x->ntags == y->ntags && x->nf == y->nf && x->natt == y->natt, "how many tags, fields, attachments");
        for (int k = 0; k < x->ntags && k < y->ntags; k++) T(s_eq(x->tags[k], y->tags[k]), "a tag");
        for (int k = 0; k < x->nf && k < y->nf; k++) {
            snprintf(w, sizeof w, "item %d (%s): field %s of type %s", i, x->cat, x->f[k].k, x->f[k].t);
            ok(s_eq(x->f[k].k, y->f[k].k) && s_eq(x->f[k].t, y->f[k].t) && s_eq(x->f[k].l, y->f[k].l) && s_eq(x->f[k].v, y->f[k].v), w, at);
        }
        for (int k = 0; k < x->natt && k < y->natt; k++) T(!memcmp(x->att[k].id, y->att[k].id, 16) && s_eq(x->att[k].name, y->att[k].name) && s_eq(x->att[k].mime, y->att[k].mime) && x->att[k].size == y->att[k].size, "an attachment");
#undef T
    }
}

/* an .lvault read with a password, apart from the open vault; its attachments decrypted */
static int read_file(int fd, const char *pw, VModel *m, char att[64]) {
    size_t n = 0, pn = 0;
    uint8_t *d = read_fd_all(fd, 1u << 30, &n, 0), vk[32], *p = NULL;
    VHeader h;
    VFactors f = { .password = pw };
    att[0] = 0;
    if (!d || vf_parse(d, n, &h) != VF_OK || vf_open_slot(&h, VS_PASSWORD, &f, vk, NULL) != VF_OK || vf_read_body(d, n, &h, vk, &p, &pn) != VF_OK || vm_load(m, (const char *)p, pn)) { free(d); return -1; }
    for (int i = 0; i < m->n; i++) for (int k = 0; k < m->e[i]->natt; k++) for (int q = 0; q < h.natts; q++)
        if (!memcmp(h.atts[q].id, m->e[i]->att[k].id, 16)) vf_att_open(vk, h.vault_id, m->e[i]->att[k].id, d + h.atts[q].off, h.atts[q].len, m->e[i]->att[k].nonce, m->e[i]->att[k].mac, (uint8_t *)att);
    sm_free(p);
    free(d);
    vf_header_free(&h);
    return 0;
}

int main(void) {
    char d[] = "build/vault-round-XXXXXX", id[64] = "", rec[64] = "", j[400], a[64];
    int s[2];
    if (!mkdtemp(d) || socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, s) || pipe2(fpipe, O_CLOEXEC)) return 1;
    int big = 4 << 20;
    setsockopt(s[0], SOL_SOCKET, SO_SNDBUF, &big, sizeof big);
    vault_no_place = 1;
    vault_dirfd = open(d, O_RDONLY | O_DIRECTORY);
    chans[0].fd = s[0]; chans[0].role = ROLE_APP; nchans = 1; peer = s[1];
    Vault *v = &vaults[V_MAIN];
    VjB b;
    VModel want, got;
    vb_init(&b);
    items(&b);
    ok(!vm_load(&want, b.p, b.n) && want.n == 9, "every kind of item", "setup");
    ok(vm_field(want.e[7], "private_key") && !strcmp(vm_field(want.e[7], "private_key"), "PRIVATE") && want.e[4]->sealed && want.e[5]->sealed && want.e[7]->mailkey, "with their marks", "setup");
    ok(good(ask("{\"op\":\"create\",\"method\":\"password\",\"password\":\"one\",\"targetMs\":100}", -1)), "created", "setup");
    const char *r = strstr(last, "\"recovery\":\"");
    if (r) snprintf(rec, sizeof rec, "%.47s", r + 12);
    vm_free(&v->m);
    ok(!vm_load(&v->m, b.p, b.n), "in the vault", "setup");
    vb_free(&b);
    /* an attachment, by the app's own request */
    snprintf(id, sizeof id, "%s", want.e[0]->id);
    int fd = memfd_create("a", 0);
    ok(write(fd, "contents", 8) == 8 && lseek(fd, 0, SEEK_SET) == 0, "a file", "setup");
    snprintf(j, sizeof j, "{\"op\":\"att-add\",\"id\":\"%s\",\"name\":\"f \\\"ñ\\\".txt\",\"mime\":\"text/x\"}", id);
    ok(good(ask(j, fd)), "attached", "setup");
    /* what there is now, taken from the open vault before it is read again: the copy to compare with */
    vm_free(&want);
    memset(&want, 0, sizeof want);
    VjB c;
    vb_init(&c);
    items(&c);
    vm_load(&want, c.p, c.n);
    vb_free(&c);
    VEntry *e0 = vm_find(&v->m, id), *w0 = vm_find(&want, id);
    w0->modified = e0->modified;
    w0->att = sm_realloc(w0->att, sizeof(VAtt));
    w0->att[0] = e0->att[0];
    w0->att[0].name = sm_strdup(e0->att[0].name);
    w0->att[0].mime = sm_strdup(e0->att[0].mime);
    w0->natt = 1;
    same(&want, &v->m, "in memory, before");

    static const struct { const char *what, *req, *pw; } step[] = {
        { "saved, locked and opened", NULL, "one" }, { "again", NULL, "one" },
        { "after changing the password", "{\"op\":\"password-change\",\"old\":\"one\",\"password\":\"two\"}", "two" },
        { "after a new recovery key", "{\"op\":\"recovery-new\"}", "two" },
        { "after changing settings", "{\"op\":\"set-meta\",\"meta\":{\"autolock\":120,\"clip\":45,\"nested\":{\"a\":[1,2,{\"b\":null}]}}}", "two" },
    };
    for (size_t i = 0; i < sizeof step / sizeof *step; i++) {
        if (step[i].req) ok(good(ask(step[i].req, -1)), "done", step[i].what);
        ok(vault_save(v) == VF_OK, "saved", step[i].what);
        vault_lock(v);
        snprintf(j, sizeof j, "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"%s\"}", step[i].pw);
        ok(good(ask(j, -1)), "opened", step[i].what);
        same(&want, &v->m, step[i].what);
        /* read apart from the open vault: the file, its .bak and the copy the person exports */
        fd = memfd_create("e", 0);
        ok(good(ask("{\"op\":\"export-vault\"}", dup(fd))) && !read_file(fd, step[i].pw, &got, a), "exported", step[i].what);
        same(&want, &got, "the exported copy");
        ok(!memcmp(a, "contents", 8), "its attachment's contents", "the exported copy");
        vm_free(&got);
        close(fd);
        vault_save(v);
        fd = openat(vault_dirfd, "contrasenas.lvault.bak", O_RDONLY);
        ok(fd >= 0 && !read_file(fd, step[i].pw, &got, a), "is there", "the .bak");
        same(&want, &got, "the .bak");
        ok(!memcmp(a, "contents", 8), "its attachment's contents", "the .bak");
        vm_free(&got);
        close(fd);
    }
    /* changing one item through the app doesn't take anything from it nor from the others */
    ok(good(ask("{\"op\":\"fav\",\"id\":\"00000000000000000000000000000002\",\"on\":true}", -1)), "favorite", "one changed");
    vault_lock(v);
    ask("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"two\"}", -1);
    vm_find(&want, "00000000000000000000000000000002")->fav = 1;
    same(&want, &v->m, "one changed");
    vault_lock(v);
    vm_free(&want);
    unlinkat(vault_dirfd, "contrasenas.lvault", 0);
    unlinkat(vault_dirfd, "contrasenas.lvault.bak", 0);
    rmdir(d);
    (void)rec;
    printf("vault-roundtrip-test: %d/%d\n", total - fails, total);
    return fails ? 1 : 0;
}
