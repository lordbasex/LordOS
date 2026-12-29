/* vcloud_two_e2e.c — two computers and a phone over one file of an account (docs/PASSWORDS-VAULTS.md 8, stage 5): each computer is a process with a home
 * of its own, lord-server's client (vclient.c, vplace.c, vcloud.c) and the real lord-vault; the phone is keepassxc-cli. They add, change and
 * delete items, lock, open and lose the network and uploads halfway, all at once. At the end the three files have to be the same one, with everything that was saved, and
 * then nobody sends anything any more. Made-up vaults in temporary folders; the account is a folder, and the service one that this program is too.
 *   vcloud_two_e2e [seconds, 60] [seed] [rclone's program [webdav]]: with it that service only cuts, delays and counts, and the real one does the rest, over
 * the folder or over a WebDAV server of its own at 127.0.0.1 (run it with a network of its own: bwrap --unshare-net) */
#include "test_home.h"
#include "../src/cloud/cloud_int.h"
#include "../src/fsops.h"
#include "../src/pkg/crypto.h"
#include "../src/sec/json.h"
#include "../src/vault/vclient.h"
#include "../src/vault/vcloud.h"
#include "../src/vault/vlist.h"
#include "../src/vault/vplace.h"
#include "../src/vault/vwire.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define OBJ "Passwords/Work.kdbx"
#define PW "una clave larga y rara"
#define ACC "c0000000a"
#define ITEMS 4000
static int fails, total;
#define ok(c, ...) do { total++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define PACE_ 25                                             /* so many times faster than it is */
#define LONGEST (3600.0 / PACE_)                             /* vc_wait's longest: after three rounds that failed in a row */
static char top[200], adir[260];      /* short, as a socket's path has to be */
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
static void nap(double s) { nanosleep(&(struct timespec){ (time_t)s, (long)((s - (double)(time_t)s) * 1e9) }, NULL); }
static unsigned rnd(unsigned *s) { *s ^= *s << 13; *s ^= *s >> 17; *s ^= *s << 5; return *s; }
static char *slurp(const char *p, size_t *n) {
    int f = open(p, O_RDONLY | O_CLOEXEC);
    struct stat st;
    char *b = f >= 0 && !fstat(f, &st) ? malloc((size_t)st.st_size + 1) : NULL;
    ssize_t r = b ? read(f, b, (size_t)st.st_size) : -1;
    if (f >= 0) close(f);
    if (r < 0) { free(b); return NULL; }
    b[r] = 0;
    *n = (size_t)r;
    return b;
}
static int spit(const char *p, const char *b, size_t n) { char t[PATH_MAX + 8]; snprintf(t, sizeof t, "%s.w", p); int f = open(t, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600), r = f < 0 || write(f, b, n) != (ssize_t)n; if (f >= 0) close(f); return r || rename(t, p); }
static void sum_of(const char *p, char hex[65]) { size_t n = 0; char *b = slurp(p, &n); uint8_t h[32]; snprintf(hex, 65, "-"); if (b) { sha256(b, n, h); hex_encode(h, 32, hex); } free(b); }

/* ================= a computer ================= */
static char home[PATH_MAX], last[1 << 18];
static FILE *said;                                           /* what was saved, for the one who counts */
typedef struct { unsigned no, tag; int fd; uint32_t id; } Ch;
static const char *ask(Ch *c, const char *json) {
    static const VwAlloc al = { malloc, realloc, free };
    VMsg m;
    snprintf(last, sizeof last, "{\"error\":\"send\"}");
    int r = c->fd < 0 || vw_send(c->fd, VW_REQ, ++c->id, json, strlen(json), NULL, 0);
    while (!r) {
        if ((r = vw_recv(c->fd, &m, &al))) { snprintf(last, sizeof last, "{\"error\":\"gone\"}"); break; }
        int mine = m.kind == VW_REP && m.id == c->id;
        if (mine) snprintf(last, sizeof last, "%.*s", (int)m.len, m.json ? m.json : "");
        vw_msg_free(&m, &al);
        if (mine) break;
    }
    return last;
}
static int good(const char *r) { return !strncmp(r, "{\"ok\":true", 10); }
static int attach(Ch *c, unsigned no) { uint32_t id = c->id; memset(c, 0, sizeof *c); c->no = no; c->id = id; c->fd = vc_attach_app_of(no, &c->tag); return c->fd < 0; }
static void leave(Ch *c) { if (c->fd >= 0) close(c->fd); c->fd = -1; vc_app_left(c->no, c->tag); }
static int unlock(Ch *c) { char j[200]; snprintf(j, sizeof j, "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"%s\"}", PW); return good(ask(c, j)); }
static const char *how(unsigned no) {                        /* "ok", "wait network"… */
    static char o[60];
    char k[24], *j = vc_vaults_json(), *s, *e;
    snprintf(k, sizeof k, "\"no\":%u,", no);
    snprintf(o, sizeof o, "-");
    if (j && (s = strstr(j, k)) && (s = strstr(s, "\"cloud\":")) && (s = strstr(s, "\"state\":\"")) && (e = strstr(s, "\"why\":\""))) snprintf(o, sizeof o, "%.*s %.*s", (int)strcspn(s + 9, "\""), s + 9, (int)strcspn(e + 7, "\""), e + 7);
    free(j);
    return o;
}
static const char *whichof(unsigned no) { static char w[70]; char k[24], *j = vc_vaults_json(), *s; snprintf(k, sizeof k, "\"no\":%u,", no); w[0] = 0; if (j && (s = strstr(j, k)) && (s = strstr(s, "\"which\":\""))) snprintf(w, sizeof w, "%.*s", (int)strcspn(s + 9, "\""), s + 9); free(j); return w; }
static char came[4000];
static _Atomic int came_n;
static void on_came(void *u, const char *j) { (void)u; snprintf(came, sizeof came, "%s", j); came_n++; }
static void kill_its(void) {                                 /* the lord-vaults of this computer, as a power cut would */
    DIR *d = opendir("/proc");
    for (struct dirent *e; d && (e = readdir(d));) {
        char p[300], b[300] = "";
        int pp = 0;
        if (e->d_name[0] < '1' || e->d_name[0] > '9') continue;
        snprintf(p, sizeof p, "/proc/%.20s/stat", e->d_name);
        FILE *f = fopen(p, "r");
        if (f) { if (!fgets(b, sizeof b, f)) b[0] = 0; fclose(f); }
        char *q = strrchr(b, ')');
        if (q && strstr(b, "(lord-vault)") && sscanf(q + 1, " %*c %d", &pp) == 1 && pp == getpid()) kill(atoi(e->d_name), SIGKILL);
    }
    if (d) closedir(d);
}
static int computer(char who, unsigned seed, int in, int outp) {
    static struct { char id[40]; int v, gone; } mine[ITEMS];
    int nm = 0, bad = 0, locked = 0, went = 0;
    char p[PATH_MAX + 60], j[9400], t[9000];
    const char *why = NULL;
    Ch c = { .fd = -1 };
    static const CloudKind kind = { .kind = "drive", .type = "drive", .label = "Google Drive", .group = "oauth" };
    setvbuf(stdout, NULL, _IOLBF, 0);
    snprintf(home, sizeof home, "%s/%c", top, who);
    mkdir(home, 0700);
    setenv("HOME", home, 1);
    setenv("XDG_RUNTIME_DIR", "/nonexistent", 1);
    unsetenv("DBUS_SESSION_BUS_ADDRESS");
    snprintf(p, sizeof p, "%s/%c.said", top, who); said = fopen(p, "w");
    snprintf(p, sizeof p, "%s/%c.log", top, who); int lg = open(p, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600); dup2(lg, 2);
    fsops_init(home, "tester");
    snprintf(cl_rc.sock, sizeof cl_rc.sock, "%.80s/%c.s", top, who);
    snprintf(cl_rc.auth, sizeof cl_rc.auth, "eDp5");
    cl_running = 1;
    Acc *a = &cl_acc[0];
    a->used = a->configured = a->mounted = 1;
    snprintf(a->id, sizeof a->id, ACC);
    snprintf(a->name, sizeof a->name, "Drive");
    a->k = &kind;
    vplace_test_fs = "ext4";
    vcloud_test_pace = PACE_;
    unsigned no = 0;
    if (attach(&c, 0) || vcloud_init(home, vc_vaults_tell)) { printf("FAIL %c: start\n", who); return 1; }
    unsigned to = vplace_suggested("Passwords", who == 'A' ? "Work.kdbx" : "Mine.kdbx", &why, t, sizeof t);
    snprintf(j, sizeof j, "{\"op\":\"prepare\",\"what\":\"create\",\"to\":%u,\"title\":\"One\"}", to);
    snprintf(t, sizeof t, "{\"op\":\"create\",\"method\":\"password\",\"password\":\"%s\"}", PW);
    if (!good(ask(&c, j)) || !good(ask(&c, t))) { printf("FAIL %c: made: %.200s\n", who, last); return 1; }
    if (who == 'A') {
        if ((why = vcloud_on(0, ACC, OBJ))) { printf("FAIL A: on: %s\n", why); return 1; }
        for (int i = 0; i < 600 && strcmp(how(0), "ok "); i++) nap(0.05);
        if (strcmp(how(0), "ok ")) { printf("FAIL A: sent: %s\n", how(0)); return 1; }
    } else {                                                 /* the second one: brought from the account, and added */
        char go;
        if (read(in, &go, 1) != 1) return 1;
        vcloud_fetch(ACC, OBJ, "Passwords", on_came, NULL);
        for (int i = 0; i < 600 && !came_n; i++) nap(0.05);
        char *tk = strstr(came, "\"token\":");
        int n = vplace_new("Work", vlist_color_for(1), "briefcase");
        leave(&c);
        if (!tk || n < 0 || attach(&c, (unsigned)n)) { printf("FAIL B: came: %s\n", came); return 1; }
        no = (unsigned)n;
        snprintf(j, sizeof j, "{\"op\":\"prepare\",\"what\":\"open\",\"to\":%d,\"leave\":true}", atoi(tk + 8));
        if (!good(ask(&c, j)) || !unlock(&c)) { printf("FAIL B: opened: %.200s\n", last); return 1; }
        if ((why = vcloud_on(no, ACC, OBJ))) { printf("FAIL B: on: %s\n", why); return 1; }
    }
    if (write(outp, "r", 1) != 1) return 1;                  /* ready */
    fcntl(in, F_SETFL, O_NONBLOCK);
    char cmd = 0;
    while (read(in, &cmd, 1) != 1 || cmd != 'f') {
        unsigned r = rnd(&seed) % 100;
        if (locked) { if (r < 40) { if (unlock(&c)) locked = 0; else { leave(&c); nap(0.3); attach(&c, no); } } nap(0.3); continue; }
        if (r < 45 && nm < ITEMS) {
            snprintf(j, sizeof j, "{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"%c-%d\",\"f\":[{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"v0\"}]}}", who, nm);
            char *i = good(ask(&c, j)) ? strstr(last, "\"id\":\"") : NULL;
            if (i) { snprintf(mine[nm].id, 40, "%.*s", (int)strcspn(i + 6, "\""), i + 6); fprintf(said, "%c-%d v0\n", who, nm++); fflush(said); } else { bad++; fprintf(stderr, "add: %.200s\n", last); }
        } else if (r < 75 && nm) {
            int k = (int)(rnd(&seed) % (unsigned)nm);
            if (mine[k].gone) continue;
            snprintf(j, sizeof j, "{\"op\":\"save\",\"entry\":{\"id\":\"%s\",\"cat\":\"internet\",\"title\":\"%c-%d\",\"f\":[{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"v%d\"}]}}", mine[k].id, who, k, mine[k].v + 1);
            if (good(ask(&c, j))) { fprintf(said, "%c-%d v%d\n", who, k, ++mine[k].v); fflush(said); } else { bad++; fprintf(stderr, "set: %.200s\n", last); }
        } else if (r < 82 && nm) {
            int k = (int)(rnd(&seed) % (unsigned)nm);
            if (mine[k].gone) continue;
            snprintf(j, sizeof j, "{\"op\":\"trash\",\"id\":\"%s\"}", mine[k].id);
            if (good(ask(&c, j))) { mine[k].gone = 1; fprintf(said, "%c-%d -\n", who, k); fflush(said); } else { bad++; fprintf(stderr, "trash: %.200s\n", last); }
        } else if (r < 88) { locked = good(ask(&c, "{\"op\":\"lock\"}"));
        } else if (r < 92) { vcloud_do(no, "now", NULL);
        } else if (r < 95) { kill_its(); leave(&c); nap(0.2); locked = 1; went++; for (int i = 0; i < 100 && attach(&c, no); i++) nap(0.1); }
        nap(0.05 + (double)(rnd(&seed) % 100) / 100.0);
        const char *h = how(no);                             /* what it asks for in these minutes has one answer: the file here, which has everything */
        if (!strncmp(h, "need ", 5)) {
            fprintf(stderr, "%s\n", h);
            fprintf(said, "# %s\n", h); fflush(said);
            if (!strcmp(h, "need gone")) vcloud_do(no, "again", NULL); else if (!strcmp(h, "need damaged") || !strcmp(h, "need again")) vcloud_do(no, "send", whichof(no)); else if (!strcmp(h, "need older")) vcloud_do(no, "send", whichof(no));
        }
    }
    for (int i = 0; locked && i < 50; i++) { if (unlock(&c)) locked = 0; else { leave(&c); nap(0.3); attach(&c, no); } }
    if (locked) printf("FAIL %c: it doesn't open any more: %.200s\n", who, last);
    fcntl(in, F_SETFL, 0);
    for (;;) {                                               /* quiet: how it is, each time it is asked; until the end */
        const char *h;
        ask(&c, "{\"op\":\"status\"}");
        if (read(in, &cmd, 1) != 1 || cmd == 'e') break;
        h = how(no);
        if (!strcmp(h, "need damaged") || !strcmp(h, "need again") || !strcmp(h, "need older")) vcloud_do(no, "send", whichof(no)); else if (!strcmp(h, "need gone")) vcloud_do(no, "again", NULL);
        if (write(outp, h, 40) != 40) break;
    }
    printf("%c: %d items, %d refused, killed %d times\n", who, nm, bad, went);
    return locked || nm < 3;
}

/* ================= the service, and the phone ================= */
static pthread_mutex_t am = PTHREAD_MUTEX_INITIALIZER;
static _Atomic int sent, calm, over_phone, over_other;
static struct { char sum[65]; int upto; } ph[ITEMS];         /* each version the phone left there, and its last item */
static int nph, phone_n, sure = -1;                          /* items of the phone: 0..sure were seen by a computer */
static char phone_state[ITEMS];                              /* 'x': replaced in the moment nobody can close */
static char tell[2][65];                                     /* what each computer was told that is there, and when */
static double told_at[2];
typedef struct { int l, k; unsigned seed; const char *raw; size_t nraw; } Srv;
static char real[260];                                       /* the real rclone's socket, or nothing */
static void path_of(char *o, size_t n, const JVal *j, const char *fs, const char *rem) { const char *f = json_str(j, fs); if (!strcmp(f, ACC ":")) snprintf(o, n, "%s/%s", adir, json_str(j, rem)); else snprintf(o, n, "%s/%s", f, json_str(j, rem)); }
/* the same request, given to the real one; its answer's body in o. Its status, or -1 */
static int forward(const Srv *s, char *o, size_t n) {
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    int f = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0), st = -1;
    size_t k = 0;
    ssize_t r;
    snprintf(a.sun_path, sizeof a.sun_path, "%.100s", real);
    char *b = malloc(70000);
    if (f >= 0 && b && !connect(f, (struct sockaddr *)&a, sizeof a) && write(f, s->raw, s->nraw) == (ssize_t)s->nraw) {
        char *body = NULL, *cl;
        while (k < 69999 && (r = read(f, b + k, 69999 - k)) > 0) { k += (size_t)r; b[k] = 0; if ((body = strstr(b, "\r\n\r\n")) && (cl = strcasestr(b, "Content-Length:")) && cl < body && k >= (size_t)(body + 4 - b) + (size_t)atol(cl + 15)) break; }
        if (body && sscanf(b, "HTTP/1.%*c %d", &st) == 1) snprintf(o, n, "%s", body + 4); else st = -1;
    }
    free(b);
    if (f >= 0) close(f);
    return st;
}
static int serve(Srv *s, const char *path, const JVal *j, char *o, size_t n) {
    char p[PATH_MAX], q[PATH_MAX], h[65];
    struct stat st;
    unsigned r = calm ? 99 : rnd(&s->seed) % 100;
    if (r < 3) return -1;                                    /* the network went */
    if (r < 5) { snprintf(o, n, "{\"error\":\"googleapi: Error 503: backend\"}"); return 500; }
    if (!strcmp(path, "/operations/stat")) {
        path_of(p, sizeof p, j, "fs", "remote");
        sum_of(p, h);
        snprintf(tell[s->k], 65, "%s", h);
        told_at[s->k] = now();
        if (real[0]) return forward(s, o, n);
        if (lstat(p, &st)) snprintf(o, n, "{\"item\":null}");
        else snprintf(o, n, "{\"item\":{\"Path\":\"x\",\"Size\":%lld,\"ModTime\":\"%lld\",\"IsDir\":%s,\"Hashes\":{\"sha256\":\"%s\"}}}", (long long)st.st_size, (long long)st.st_mtime, S_ISDIR(st.st_mode) ? "true" : "false", h);
        return 200;
    }
    if (!strcmp(path, "/operations/list")) {
        if (real[0]) return forward(s, o, n);
        path_of(p, sizeof p, j, "fs", "remote");
        DIR *d = opendir(p);
        if (!d) { snprintf(o, n, "{\"error\":\"directory not found\",\"status\":404}"); return 404; }
        size_t k = (size_t)snprintf(o, n, "{\"list\":[");
        int c = 0;
        for (struct dirent *e; (e = readdir(d));) if (e->d_name[0] != '.') k += (size_t)snprintf(o + k, n - k, "%s{\"Name\":\"%s\",\"IsDir\":false}", c++ ? "," : "", e->d_name);
        closedir(d);
        snprintf(o + k, n - k, "]}");
        return 200;
    }
    if (!strcmp(path, "/operations/copyfile")) {
        path_of(p, sizeof p, j, "srcFs", "srcRemote");
        path_of(q, sizeof q, j, "dstFs", "dstRemote");
        int up = !strcmp(json_str(j, "dstFs"), ACC ":");
        size_t len = 0;
        char *b = slurp(p, &len);
        if (!b) { snprintf(o, n, "{\"error\":\"object not found\"}"); return 404; }
        if (up) {
            char *d = strrchr(q, '/'); *d = 0; mkdir(q, 0700); *d = '/';
            sum_of(q, h);
            if (h[0] != '-' && strcmp(h, tell[s->k]) && now() - told_at[s->k] < 1) {      /* somebody wrote there right after it looked: the moment that no service closes */
                int i = nph - 1;
                while (i >= 0 && strcmp(ph[i].sum, h)) i--;
                if (i >= 0) { over_phone++; for (int x = sure + 1; x <= ph[i].upto; x++) phone_state[x] = 'x'; } else over_other++;
            }
            sent++;
            if (r < 9) { spit(q, b, len / 2); free(b); return -1; }      /* cut halfway */
        } else { sum_of(p, h); for (int i = 0; i < nph; i++) if (!strcmp(ph[i].sum, h) && ph[i].upto > sure) sure = ph[i].upto; }
        if (real[0]) {
            free(b);
            int st = forward(s, o, n);
            if (up && st == 200) { char g[65]; sum_of(p, h); sum_of(q, g); if (strcmp(g, h)) { printf("the real one said that it was sent, and there is another\n"); fails++; } }
            return st;
        }
        int bad = spit(q, b, len);
        free(b);
        snprintf(o, n, bad ? "{\"error\":\"x\"}" : "{}");
        return bad ? 500 : 200;
    }
    snprintf(o, n, "{\"error\":\"no such method\"}");
    return 404;
}
static void *service(void *arg) {
    Srv *me = arg;
    char *b = malloc(70000), *o = malloc(70000);
    for (;;) {
        int s = accept(me->l, NULL, NULL);
        if (s < 0) return NULL;
        size_t n = 0;
        ssize_t r;
        char *body = NULL, *cl;
        while (n < 69999 && (r = read(s, b + n, 69999 - n)) > 0) { n += (size_t)r; b[n] = 0; if ((body = strstr(b, "\r\n\r\n")) && (cl = strstr(b, "Content-Length:")) && n >= (size_t)(body + 4 - b) + (size_t)atol(cl + 15)) break; }
        char path[80] = "";
        JDoc d;
        if (body && sscanf(b, "POST %79s", path) == 1 && !json_parse(body + 4, strlen(body + 4), &d, NULL, 0)) {
            nap((double)(rnd(&me->seed) % 60) / 1000.0);
            pthread_mutex_lock(&am);
            me->raw = b; me->nraw = n;
            int st = serve(me, path, d.root, o, 70000);
            pthread_mutex_unlock(&am);
            char h[200];
            int k = snprintf(h, sizeof h, "HTTP/1.0 %d X\r\nContent-Length: %zu\r\n\r\n", st, strlen(o));
            if (st > 0 && (write(s, h, (size_t)k) < 0 || write(s, o, strlen(o)) < 0)) { /* it went */ }
            json_free(&d);
        }
        close(s);
    }
}
static int cli(const char *verb, const char *file, const char *more, const char *out) {
    char c[3 * PATH_MAX];
    snprintf(c, sizeof c, "printf '%%s\\n%%s\\n' '%s' 'v0' | QT_QPA_PLATFORM=offscreen HOME='%s' keepassxc-cli %s -q %s '%s' %s >'%s' 2>/dev/null", PW, top, verb, !strcmp(verb, "add") ? "-p" : "", file, more, out);
    return system(c);
}
/* a careful phone program: it takes the file, adds an item, and puts it back if nobody wrote there meanwhile */
static void phone(void) {
    char a[PATH_MAX + 40], l[PATH_MAX + 40], m[40], h[65], g[65];
    size_t n = 0;
    snprintf(a, sizeof a, "%s/" OBJ, adir);
    snprintf(l, sizeof l, "%s/phone.kdbx", top);
    pthread_mutex_lock(&am);
    char *b = slurp(a, &n);
    sum_of(a, h);
    pthread_mutex_unlock(&am);
    if (!b) return;
    snprintf(m, sizeof m, "P-%d", phone_n);
    int r = spit(l, b, n) || cli("add", l, m, "/dev/null");      /* a file that is cut doesn't open: it is left alone */
    free(b);
    if (r || !(b = slurp(l, &n))) return;
    pthread_mutex_lock(&am);
    sum_of(a, g);
    if (!strcmp(g, h) && !spit(a, b, n)) { sum_of(a, ph[nph].sum); ph[nph++].upto = phone_n++; }
    pthread_mutex_unlock(&am);
    free(b);
}
static int listen_on(const char *p) { struct sockaddr_un a = { .sun_family = AF_UNIX }; int l = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0); snprintf(a.sun_path, sizeof a.sun_path, "%.100s", p); return bind(l, (struct sockaddr *)&a, sizeof a) || listen(l, 16) ? -1 : l; }

/* the plain XML: is that item there with that password, outside the Trash */
static int in_xml(const char *x, const char *title, const char *v) {
    char k[80];
    snprintf(k, sizeof k, "<Key>Title</Key><Value>%s</Value>", title);
    const char *bin = strstr(x, "<Name>Recycle Bin</Name>");
    for (const char *s = x; (s = strstr(s, k)); s++) {
        /* its entry, and not one of its history: the text up to its end, or to its history */
        const char *b = s, *e, *hi = NULL;
        while (b > x && strncmp(b, "<Entry>", 7)) b--;
        for (const char *y = x; (y = strstr(y, "<History>")) && y < s; y += 9) hi = y;
        if (hi) { const char *z = strstr(hi, "</History>"); if (z && z > s) continue; }
        if (!(e = strstr(s, "</Entry>"))) return 0;
        const char *h2 = strstr(s, "<History>");
        if (h2 && h2 < e) e = h2;
        snprintf(k, sizeof k, "<Key>Password</Key><Value ProtectInMemory=\"True\">%s</Value>", v);
        const char *pw = strstr(b, k);
        (void)bin;
        return pw && pw < e ? 1 : -1;                        /* -1: with another */
    }
    return 0;
}

int main(int argc, char **argv) {
    double secs = argc > 1 ? atof(argv[1]) : 60;
    unsigned seed = argc > 2 ? (unsigned)strtoul(argv[2], NULL, 10) : (unsigned)time(NULL);
    setvbuf(stdout, NULL, _IOLBF, 0);
    signal(SIGPIPE, SIG_IGN);
    if (system("command -v keepassxc-cli >/dev/null 2>&1")) { printf("skipped: needs keepassxc-cli\n"); return 77; }
    if (!vc_available()) { printf("skipped: needs lord-vault beside this program\n"); return 77; }
    const char *h = test_home("vt");
    char rp[PATH_MAX];
    if (!h || !realpath(h, rp) || strlen(rp) >= 80) return 1;
    snprintf(top, sizeof top, "%.199s", rp);
    snprintf(adir, sizeof adir, "%s/account", top);
    mkdir(adir, 0700);
    printf("%.0f s, seed %u\n", secs, seed);
    static Srv sv[2];
    int in[2][2], out[2][2];
    pid_t pid[2];
    for (int i = 0; i < 2; i++) {
        char p[PATH_MAX];
        snprintf(p, sizeof p, "%.80s/%c.s", top, 'A' + i);
        sv[i] = (Srv){ .l = listen_on(p), .k = i, .seed = seed * 7 + 11 + (unsigned)i };
        if (sv[i].l < 0 || pipe2(in[i], O_CLOEXEC) || pipe2(out[i], O_CLOEXEC)) { printf("no socket: %s\n", strerror(errno)); return 1; }
    }
    for (int i = 0; i < 2; i++) if (!(pid[i] = fork())) { for (int k = 0; k < 2; k++) { close(in[k][1]); close(out[k][0]); close(sv[k].l); } _exit(computer((char)('A' + i), seed * 31 + 5 + (unsigned)i, in[i][0], out[i][1])); }
    pid_t rcl[2] = { 0, 0 };
    if (argc > 3) {
        int dav = argc > 4;
        snprintf(real, sizeof real, "%.80s/rc", top);
        setenv("RCLONE_CONFIG", "/dev/null", 1);
        setenv("HOME", top, 1);
        if (dav && !(rcl[1] = fork())) { execl(argv[3], "rclone", "serve", "webdav", adir, "--addr", "127.0.0.1:18089", "--dir-cache-time", "0s", "--log-level", "ERROR", (char *)NULL); _exit(127); }
        if (!(rcl[0] = fork())) {
            char ad[300];
            setenv("RCLONE_CONFIG_C0000000A_TYPE", dav ? "webdav" : "alias", 1);
            setenv(dav ? "RCLONE_CONFIG_C0000000A_URL" : "RCLONE_CONFIG_C0000000A_REMOTE", dav ? "http://127.0.0.1:18089" : adir, 1);
            if (dav) setenv("RCLONE_CONFIG_C0000000A_VENDOR", "other", 1);      /* no hashes and no dates of its own: the bytes are all there is */
            snprintf(ad, sizeof ad, "unix://%s", real);
            execl(argv[3], "rclone", "rcd", "--rc-addr", ad, "--rc-user", "x", "--rc-pass", "y", "--log-level", "ERROR", (char *)NULL);
            _exit(127);
        }
        for (int i = 0; i < 400 && access(real, F_OK); i++) nap(0.025);
        nap(1);
        printf("the real rclone, over %s\n", dav ? "WebDAV" : "a folder");
    }
    calm = 1;                                                /* until both have it */
    for (int i = 0; i < 2; i++) { close(in[i][0]); close(out[i][1]); pthread_t t; pthread_create(&t, NULL, service, &sv[i]); }
    char c;
    int up = read(out[0][0], &c, 1) == 1 && write(in[1][1], "g", 1) == 1 && read(out[1][0], &c, 1) == 1;
    ok(up, "both computers with the vault");
    calm = 0;
    for (double t = now(); up && now() - t < secs;) { phone(); nap(1.5 + (double)(rnd(&seed) % 300) / 100.0); }
    calm = 1;
    char st[2][40] = { "", "" }, sum[3][65], p[3][PATH_MAX + 40];
    snprintf(p[0], sizeof p[0], "%s/A/Passwords/Work.kdbx", top);
    snprintf(p[1], sizeof p[1], "%s/B/Passwords/Work.kdbx", top);
    snprintf(p[2], sizeof p[2], "%s/" OBJ, adir);
    for (int i = 0; up && i < 2; i++) if (write(in[i][1], "f", 1) != 1) up = 0;
    int same = 0, before = 0;
    char was[2][40] = { "", "" };
    double t0 = now();
    for (int calmed = 0; up && now() - t0 < 2 * LONGEST + 60;) {          /* quiet when the three are one and it stays so for more than it takes to look twice */
        for (int i = 0; i < 2; i++) if (write(in[i][1], "?", 1) != 1 || read(out[i][0], st[i], 40) != 40) up = 0;
        for (int i = 0; i < 2; i++) if (strcmp(was[i], st[i])) { printf("  %.1f s, %c: %s\n", now() - t0, 'A' + i, st[i]); memcpy(was[i], st[i], 40); }
        for (int i = 0; i < 3; i++) sum_of(p[i], sum[i]);
        same = up && !strcmp(st[0], "ok ") && !strcmp(st[1], "ok ") && sum[0][0] != '-' && !strcmp(sum[0], sum[1]) && !strcmp(sum[1], sum[2]);
        if (!same) { calmed = 0; before = sent; } else if (++calmed == 1) { printf("the three are one after %.1f s (%.0f min at its own pace)\n", now() - t0, (now() - t0) * PACE_ / 60); before = sent; }
        if (calmed > 60) break;
        nap(0.5);
    }
    ok(same, "the three files are the same one (A: %s, B: %s)", st[0], st[1]);
    ok(sent == before, "with nobody changing anything nothing is sent (%d)", (int)sent - before);
    for (int i = 0; i < 2; i++) { if (write(in[i][1], "e", 1) != 1) { /* it ended */ } }
    for (int i = 0; i < 2; i++) { int w = 0; waitpid(pid[i], &w, 0); ok(WIFEXITED(w) && !WEXITSTATUS(w), "%c ended well (%x)", 'A' + i, w); }
    for (int i = 0; i < 2; i++) if (rcl[i] > 0) { kill(rcl[i], SIGTERM); waitpid(rcl[i], NULL, 0); }
    char x[PATH_MAX + 40];
    size_t n = 0;
    snprintf(x, sizeof x, "%s/all.xml", top);
    ok(!cli("export", p[2], "", x), "the phone opens it");
    char *xml = slurp(x, &n);
    int kept = 0, other = 0, lost = 0, back = 0, excused = 0;
    /* the entries in one line, as in_xml looks for them */
    if (xml) { char *w = xml; for (char *r = xml; *r; r++) if (*r != '\n' && *r != '\t') *w++ = *r; *w = 0; }
    char *trash = xml ? strstr(xml, "<RecycleBinUUID>") : NULL, bin[40] = "";
    if (trash) snprintf(bin, sizeof bin, "%.*s", (int)strcspn(trash + 16, "<"), trash + 16);
    for (int i = 0; xml && i < 2; i++) {
        static struct { int v, gone; } want[ITEMS];
        char l[200], w;
        int k, v, top_ = 0;
        memset(want, 0, sizeof want);
        snprintf(x, sizeof x, "%s/%c.said", top, 'A' + i);
        FILE *f = fopen(x, "r");
        while (f && fgets(l, sizeof l, f)) { if (sscanf(l, "%c-%d v%d", &w, &k, &v) == 3) { want[k].v = v; if (k >= top_) top_ = k + 1; } else if (sscanf(l, "%c-%d -", &w, &k) == 2 && l[0] != '#') want[k].gone = 1; else if (l[0] == '#') printf("%c %s", 'A' + i, l); }
        if (f) fclose(f);
        for (k = 0; k < top_; k++) {
            char ti[40], vs[20];
            snprintf(ti, sizeof ti, "%c-%d", 'A' + i, k);
            snprintf(vs, sizeof vs, "v%d", want[k].v);
            int is = in_xml(xml, ti, vs);
            if (is == 1) kept++; else if (is < 0) { other++; printf("  %s isn't %s\n", ti, vs); } else { lost++; printf("  %s isn't there\n", ti); }
            if (want[k].gone && is) {                        /* in the Trash's group: it is after its UUID and before that group ends */
                char g[80], q[80];
                snprintf(g, sizeof g, "<Group><UUID>%s</UUID>", bin); snprintf(q, sizeof q, "<Value>%s</Value>", ti);
                char *a = strstr(xml, g), *e = a ? strstr(a, "</Group>") : NULL, *b = a ? strstr(a, q) : NULL;
                if (!b || !e || b > e) { back++; printf("  %s came back from the Trash\n", ti); }
            }
        }
    }
    for (int k = 0; xml && k < phone_n; k++) { char ti[40]; snprintf(ti, sizeof ti, "P-%d", k); int is = in_xml(xml, ti, "v0"); if (is == 1) kept++; else if (phone_state[k] == 'x') excused++; else { lost++; printf("  %s isn't there\n", ti); } }
    ok(xml && !lost, "nothing that was saved is lost (%d)", lost);
    ok(!other, "each with what it had last (%d not)", other);
    ok(!back, "what was deleted stays deleted (%d not)", back);
    printf("%d items as they were left, %d of the phone; %d uploads; replaced within a second of having looked, which nobody can avoid: %d of the phone (%d items), %d of the other computer\n", kept, phone_n, (int)sent, (int)over_phone, excused, (int)over_other);
    free(xml);
    if (fails) printf("left in %s\n", top); else { char cmd[PATH_MAX + 40]; snprintf(cmd, sizeof cmd, "find '%s' -delete", top); if (system(cmd)) { /* */ } }
    printf("vcloud-two-e2e: %d/%d\n", total - fails, total);
    return fails != 0;
}
