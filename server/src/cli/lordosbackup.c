/* lordosbackup.c — the `lordos-backup` command: LordOS Backups from the terminal (docs/SYSTEM.md "Backups from the
 * terminal"; approved by the maintainer 2026-11-29; AGENTS.md "The lordos-backup command's session channel").
 * Installed as /usr/lib/lordos/bin/lordos-backup, /usr/bin/lordos-backup a link to it.
 *
 *   lordos-backup status [--json]                    lordos-backup list [--json]
 *   lordos-backup ls BACKUP [PATH] [--json]          lordos-backup now [--wait]
 *   lordos-backup stop | pause | resume | lock
 *   lordos-backup restore BACKUP PATH... [--to DIR] [--replace] [--wait]
 *   lordos-backup delete BACKUP [--yes]
 *   lordos-backup dest PATH | dest --clear           lordos-backup interval hourly|daily|weekly|manual
 *   lordos-backup exclude add|remove PATH | exclude list [--json]
 *   lordos-backup battery on|off                     lordos-backup unlock [--create] [--passphrase-stdin] [--recovery]
 *   lordos-backup jobs [--json]                      lordos-backup now --all [--wait]
 *   --job NAME and --dest NAME                       with list, ls, now, stop, pause, resume, lock, unlock, restore and delete: which job's destination
 *
 * Everything goes to the person's running LordOS session (backup/bkcli.h: $XDG_RUNTIME_DIR/lordos-backup.sock, same
 * uid only, a closed set of requests), where lord-server's one backup thread does it with the Backups app's own
 * checks: the command never copies, restores or deletes anything itself, so no second engine ever works on a
 * destination. Without a session, status, list, ls and exclude list read the destination named in
 * ~/.config/lordos/backup.json, read-only (opendir, lstat), and every other command says there is no session.
 *
 * BACKUP is a backup's name (2026-11-29-101500), "latest", or the unique start of a name. PATH is a file or folder of
 * the home folder: relative to it, "~/…", or an absolute path inside it. A passphrase is read from the terminal with
 * no echo, or one line of standard input with --passphrase-stdin; never from the command line or the environment.
 *
 * Without --job and --dest it is all about the first job and its first destination, as before there were several. Encrypted backups that open with a
 * password, a security key, both or a recovery key (docs/BACKUP-KEYS.md) are opened by `unlock` too, to look at and restore them: what is typed comes only from
 * a terminal, and the key is touched. This command makes, changes and removes no job and no way of opening them, and shows no recovery key
 * (BACKUP-JOBS.md J9, approved by the maintainer 2026-12-28).
 *
 * Messages come from assets/locales/<lang>/backupcli.json (and backup.json, errors.json for the app's own words), by
 * LC_ALL, LC_MESSAGES or LANG, English for anything missing. Exit status: bkcli.h BKCLI_*. --json is stable: keys are
 * only ever added. */
#include "mcli.h"
#include "../backup/bkcli.h"
#include "../sec/json.h"
#include "../web/weblangid.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <pwd.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#define MAX_SNAPS 4096
#define WAIT_POLL_MS 400
#define ASK_TIMEOUT_S 60            /* an answer (ls of a large folder on a slow disk) */

/* ---- texts ---- */

static JDoc cli_lang, cli_en, bk_lang, bk_en, er_lang, er_en;
static char self_dir[PATH_MAX];
static int json_out;

static int load_json(const char *path, JDoc *d) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0 || st.st_size > (4 << 20)) { close(fd); return -1; }
    char *b = malloc((size_t)st.st_size);
    ssize_t r = b ? read(fd, b, (size_t)st.st_size) : -1;
    close(fd);
    int bad = r != st.st_size || json_parse(b, (size_t)r, d, NULL, 0) || !d->root || d->root->type != J_OBJ;
    free(b);
    if (bad) { json_free(d); memset(d, 0, sizeof *d); return -1; }
    return 0;
}

static void load_catalog(const char *lang, const char *ns, JDoc *d) {
    /* installed: /usr/lib/lordos/bin → /usr/lib/lordos/assets; built: server/build → assets */
    const char *tries[] = { "%s/../assets/locales/%s/%s.json", "%s/../../assets/locales/%s/%s.json" };
    for (size_t i = 0; i < sizeof tries / sizeof tries[0]; i++) {
        char p[PATH_MAX + 96];
        snprintf(p, sizeof p, tries[i], self_dir, lang, ns);
        if (!load_json(p, d)) return;
    }
}

static void texts_init(void) {
    const char *l = getenv("LC_ALL");
    if (!l || !*l) l = getenv("LC_MESSAGES");
    if (!l || !*l) l = getenv("LANG");
    char lang[WEBLANG_ID_MAX];
    weblang_id(l, lang);
    load_catalog("en", "backupcli", &cli_en);
    load_catalog("en", "backup", &bk_en);
    load_catalog("en", "errors", &er_en);
    if (strcmp(lang, "en")) {
        load_catalog(lang, "backupcli", &cli_lang);
        load_catalog(lang, "backup", &bk_lang);
        load_catalog(lang, "errors", &er_lang);
    }
}

static const char *lookup(const JDoc *a, const JDoc *b, const char *key) {
    const char *s = a->root ? json_str(a->root, key) : NULL;
    if (!s || !s[0]) s = b->root ? json_str(b->root, key) : NULL;
    return s && s[0] ? s : NULL;
}
static const char *T(const char *key) { const char *s = lookup(&cli_lang, &cli_en, key); return s ? s : key; }
static const char *TB(const char *key) { const char *s = lookup(&bk_lang, &bk_en, key); return s ? s : key; }

/* key's text with placeholders ("name", value, ..., NULL) */
static const char *say_in(const char *(*text)(const char *), const char *key, va_list ap) {
    static char out[4][2048];
    static int slot;
    const char *kv[17];
    int n = 0;
    while (n < 16) {
        const char *k = va_arg(ap, const char *);
        if (!k) break;
        kv[n++] = k;
        kv[n++] = va_arg(ap, const char *);
    }
    kv[n] = NULL;
    char *o = out[slot++ & 3];
    mcli_fill(text(key), kv, o, sizeof out[0]);
    return o;
}
static const char *say(const char *key, ...) { va_list ap; va_start(ap, key); const char *s = say_in(T, key, ap); va_end(ap); return s; }
static const char *say_app(const char *key, ...) { va_list ap; va_start(ap, key); const char *s = say_in(TB, key, ap); va_end(ap); return s; }

/* text for a terminal: control characters (a file named with an escape sequence) become '?' */
static void tputs_clean(const char *s, FILE *f) {
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) fputc(*p < 0x20 || *p == 0x7f ? '?' : *p, f);
}

/* an error code line (errcode.h: "code key=value…", values %XX-escaped) in the person's words (errors.json) */
static void unesc(const char *s, size_t n, char *out, size_t on) {
    size_t o = 0;
    for (size_t i = 0; i < n && o + 1 < on; i++) {
        if (s[i] == '%' && i + 2 < n) {
            char h[3] = { s[i + 1], s[i + 2], 0 };
            char *e;
            long v = strtol(h, &e, 16);
            if (!*e) { out[o++] = (char)v; i += 2; continue; }
        }
        out[o++] = s[i];
    }
    out[o] = 0;
}

static const char *err_text_depth(const char *line, int depth) {
    static char res[2][1024];
    char *out = res[depth & 1];
    if (!line || !line[0]) { snprintf(out, sizeof res[0], "%s", T("err.unknown")); return out; }
    size_t cl = strcspn(line, " ");
    char code[128];
    snprintf(code, sizeof code, "%.*s", (int)(cl < sizeof code ? cl : sizeof code - 1), line);
    const char *tmpl = lookup(&er_lang, &er_en, code);
    if (!tmpl) { snprintf(out, sizeof res[0], "%s", line); return out; }
    char vals[8][512], keys[8][32];
    const char *kv[17];
    int nk = 0;
    for (const char *p = line + cl; *p == ' ' && nk < 8;) {
        p++;
        const char *eq = strchr(p, '='), *sp = strchr(p, ' ');
        if (!eq || (sp && sp < eq)) break;
        const char *ve = sp ? sp : p + strlen(p);
        snprintf(keys[nk], sizeof keys[0], "%.*s", (int)((size_t)(eq - p) < sizeof keys[0] ? (size_t)(eq - p) : sizeof keys[0] - 1), p);
        unesc(eq + 1, (size_t)(ve - eq - 1), vals[nk], sizeof vals[0]);
        if (!strcmp(keys[nk], "errno")) {
            char k[64];
            snprintf(k, sizeof k, "errno.%.48s", vals[nk]);
            const char *t = lookup(&er_lang, &er_en, k);
            if (t) snprintf(vals[nk], sizeof vals[0], "%.500s", t);
        } else if (!strcmp(keys[nk], "reason") && depth == 0) {
            char inner[512];
            snprintf(inner, sizeof inner, "%.500s", vals[nk]);
            snprintf(vals[nk], sizeof vals[0], "%.500s", err_text_depth(inner, 1));
        }
        kv[2 * nk] = keys[nk];
        kv[2 * nk + 1] = vals[nk];
        nk++;
        p = ve;
    }
    kv[2 * nk] = NULL;
    mcli_fill(tmpl, kv, out, sizeof res[0]);
    return out;
}
/* what a question about keys answers (backup/bkopen.h) has the window's words */
static const char *err_text(const char *line) {
    char k[64];
    if (line && !strncmp(line, "backup.keys.", 12)) {
        snprintf(k, sizeof k, "keys.err.%.40s", line + 12);
        return TB(lookup(&bk_lang, &bk_en, k) ? k : "keys.err.failed");
    }
    return err_text_depth(line, 0);
}

static int exit_for(const char *errline) {
    if (errline && (!strncmp(errline, "backup.locked", 13) || !strncmp(errline, "backup.openFirst", 16))) return BKCLI_LOCKED;
    if (errline && !strncmp(errline, "backup.interrupted", 18)) return BKCLI_INTERRUPTED;
    return BKCLI_FAILED;
}

/* a failure: the message (stderr), or {"ok":false,…} with --json */
static int fail_line(const char *errline, int rc) {
    if (json_out) {
        fputs("{\"ok\":false,\"code\":", stdout);
        mcli_json_str(stdout, errline ? errline : "");
        fputs(",\"error\":", stdout);
        mcli_json_str(stdout, err_text(errline));
        fputs("}\n", stdout);
    } else {
        fputs("lordos-backup: ", stderr);
        tputs_clean(err_text(errline), stderr);
        fputc('\n', stderr);
        if (errline && !strncmp(errline, "backup.openFirst", 16)) fprintf(stderr, "%s\n", T("openHint"));
    }
    return rc;
}
static int fail_msg(int rc, const char *msg) {
    if (json_out) {
        fputs("{\"ok\":false,\"error\":", stdout);
        mcli_json_str(stdout, msg);
        fputs("}\n", stdout);
    } else fprintf(stderr, "lordos-backup: %s\n", msg);
    return rc;
}
static int usage_err(const char *msg) {
    fprintf(stderr, "lordos-backup: %s\n", msg);
    fprintf(stderr, "%s\n", T("help.more"));
    return BKCLI_USAGE;
}
static int ok_done(const char *msg) {
    if (json_out) puts("{\"ok\":true}");
    else if (msg) puts(msg);
    return BKCLI_OK;
}

/* ---- numbers and times ---- */

static const char *bytes_text(double b, char *out, size_t n) {
    if (b < 0) snprintf(out, n, "?");
    else if (b < 1000) snprintf(out, n, "%.0f B", b);
    else if (b < 1e6) snprintf(out, n, "%.1f KB", b / 1e3);
    else if (b < 1e9) snprintf(out, n, "%.1f MB", b / 1e6);
    else if (b < 1e12) snprintf(out, n, "%.1f GB", b / 1e9);
    else snprintf(out, n, "%.1f TB", b / 1e12);
    return out;
}

static const char *time_text(double t, char *out, size_t n) {
    time_t tt = (time_t)t;
    struct tm tm;
    if (t <= 0 || !localtime_r(&tt, &tm) || !strftime(out, n, "%Y-%m-%d %H:%M", &tm)) snprintf(out, n, "-");
    return out;
}

static const char *num_text(double v, char *out, size_t n) { snprintf(out, n, "%.0f", v); return out; }

/* display columns of UTF-8 text (one per character) */
static int cols(const char *s) {
    int w = 0;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) if ((*p & 0xc0) != 0x80) w++;
    return w;
}

static void label(const char *key, int w) {
    const char *l = T(key);
    fputs(l, stdout);
    fputc(':', stdout);
    for (int i = cols(l) + 1; i < w + 2; i++) fputc(' ', stdout);
}

/* ---- the session ---- */

static int sock_path(char *out, size_t n) {
    const char *rt = getenv("XDG_RUNTIME_DIR");
    char def[64];
    if (!rt || rt[0] != '/') { snprintf(def, sizeof def, "/run/user/%u", (unsigned)getuid()); rt = def; }
    return snprintf(out, n, "%s/%s", rt, BKCLI_SOCK) >= (int)n ? -1 : 0;
}

static char *answer_buf;            /* the last answer (its payload points into it) */

static char at_job[BKCLI_AT_ID], at_dest[BKCLI_AT_ID];      /* --job and --dest, as ids: everything that is asked is about that one */

/* one request to the person's lord-server: its answer's code, *payload in answer_buf; -1 when there's no session */
static int ask(const BkCliReq *q0, const char **payload) {
    static char line[BKCLI_LINE_MAX];
    BkCliReq to = *q0, *q = &to;
    if (at_job[0] && bkcli_verb_at(q->verb)) { memcpy(q->job, at_job, sizeof at_job); memcpy(q->dest, at_dest, sizeof at_dest); }
    mlock(line, sizeof line);
    size_t ln = bkcli_req_format(q, line, sizeof line);
    if (!ln) return -2;
    char path[sizeof ((struct sockaddr_un *)0)->sun_path];
    struct stat st;
    int s = -1;
    if (sock_path(path, sizeof path) || lstat(path, &st) || !S_ISSOCK(st.st_mode) || st.st_uid != getuid() ||
        (s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0)) < 0) { explicit_bzero(line, ln); return -1; }
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    memcpy(a.sun_path, path, strlen(path) + 1);
    struct ucred cr;
    socklen_t cl = sizeof cr;
    if (connect(s, (struct sockaddr *)&a, sizeof a) || getsockopt(s, SOL_SOCKET, SO_PEERCRED, &cr, &cl) || cr.uid != getuid()) {
        close(s);
        explicit_bzero(line, ln);
        return -1;
    }
    size_t off = 0;
    while (off < ln) {
        ssize_t w = send(s, line + off, ln - off, MSG_NOSIGNAL);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) break;
        off += (size_t)w;
    }
    explicit_bzero(line, ln);       /* it may hold a passphrase */
    if (off < ln) { close(s); return -1; }
    size_t cap = 1 << 16, got = 0;
    free(answer_buf);
    answer_buf = malloc(cap);
    long long end = (long long)time(NULL) + ASK_TIMEOUT_S;
    while (answer_buf) {
        struct pollfd pf = { s, POLLIN, 0 };
        long long left = end - (long long)time(NULL);
        if (left <= 0) break;
        int pr = poll(&pf, 1, (int)(left * 1000));
        if (pr < 0 && errno == EINTR) continue;
        if (pr <= 0) break;
        if (got + 1 >= cap) {
            if (cap >= BKCLI_ANSWER_MAX) break;
            char *nb = realloc(answer_buf, cap * 2);
            if (!nb) break;
            answer_buf = nb;
            cap *= 2;
        }
        ssize_t k = recv(s, answer_buf + got, cap - 1 - got, 0);
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) break;
        got += (size_t)k;
        if (answer_buf[got - 1] == '\n') break;
    }
    close(s);
    int code;
    if (!answer_buf || !got || bkcli_answer_parse(answer_buf, got, &code, payload)) return -1;
    return code;
}

static int ask_verb(int verb, const char **payload) {
    BkCliReq q;
    memset(&q, 0, sizeof q);
    q.verb = verb;
    return ask(&q, payload);
}

/* a JSON answer of the session (status, config, list, ls) parsed into d; 0, -1 no session, else the failure's exit */
static int ask_json(BkCliReq *q, JDoc *d, const char **err) {
    const char *pl = NULL;
    int c = ask(q, &pl);
    if (c < 0) return -1;
    if (c != BKCLI_OK) { if (err) *err = pl; return c == BKCLI_USAGE ? BKCLI_USAGE : exit_for(pl); }
    if (json_parse(pl, strlen(pl), d, NULL, 0) || !d->root) { if (err) *err = "sys.unknown"; return BKCLI_FAILED; }
    return 0;
}

static int no_session(void) { return fail_msg(BKCLI_NO_SESSION, T("noSession")); }

/* ---- without a session: the destination, read-only ---- */

static char home[PATH_MAX];

typedef struct { char dest[PATH_MAX], machine[PATH_MAX + 192]; int have, enc; char excl[64][256]; int nexcl; char interval[16]; int battery; } Offline;

/* how many destinations the person's backups have, in any job (backup-jobs.json): this file reads only the first one's */
static int offline_dests(void) {
    char p[PATH_MAX + 64];
    snprintf(p, sizeof p, "%s/.config/lordos/backup-jobs.json", home);
    int fd = open(p, O_RDONLY | O_NOFOLLOW | O_CLOEXEC), n = 0;
    struct stat st;
    if (fd < 0) return 0;
    char *buf = !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size > 0 && st.st_size < (4 << 20) ? malloc((size_t)st.st_size) : NULL;
    ssize_t k = buf ? read(fd, buf, (size_t)st.st_size) : -1;
    close(fd);
    JDoc d;
    if (k > 0 && !json_parse(buf, (size_t)k, &d, NULL, 0)) {
        const JVal *js = json_get(d.root, "jobs");
        for (const JVal *j = js && js->type == J_ARR ? js->kid : NULL; j; j = j->next) {
            const JVal *ds = json_get(j, "dests");
            for (const JVal *e = ds && ds->type == J_ARR ? ds->kid : NULL; e; e = e->next) n++;
        }
        json_free(&d);
    }
    free(buf);
    return n;
}
static int offline_read(Offline *o) {
    memset(o, 0, sizeof *o);
    snprintf(o->interval, sizeof o->interval, "hourly");
    o->battery = 1;
    char p[PATH_MAX + 64];
    snprintf(p, sizeof p, "%s/.config/lordos/backup.json", home);
    int fd = open(p, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return 0;
    char buf[65536];
    ssize_t n = read(fd, buf, sizeof buf - 1);
    close(fd);
    JDoc d;
    if (n <= 0 || json_parse(buf, (size_t)n, &d, NULL, 0) || !d.root || d.root->type != J_OBJ) return 0;
    const char *dest = json_str(d.root, "dest"), *iv = json_str(d.root, "interval");
    if (dest && dest[0] == '/' && strlen(dest) < sizeof o->dest) snprintf(o->dest, sizeof o->dest, "%s", dest);
    if (iv && strlen(iv) < sizeof o->interval) snprintf(o->interval, sizeof o->interval, "%s", iv);
    o->battery = json_bool(d.root, "pauseOnBattery", 1);
    const JVal *ex = json_get(d.root, "exclude");
    for (const JVal *e = ex && ex->type == J_ARR ? ex->kid : NULL; e && o->nexcl < 64; e = e->next)
        if (e->type == J_STR && e->len < 256) snprintf(o->excl[o->nexcl++], sizeof o->excl[0], "%s", e->str);
    json_free(&d);
    if (!o->dest[0]) return 0;
    /* <dest>/LordOS-Backups/<host>-<user>, named as backup.c names it */
    char hn[64] = "lordos", hp[64], up[64];
    gethostname(hn, sizeof hn - 1);
    hn[sizeof hn - 1] = 0;
    struct passwd *pw = getpwuid(getuid());
    bkcli_host_part(hn, hp, sizeof hp);
    bkcli_user_part(pw ? pw->pw_name : "", up, sizeof up);
    snprintf(o->machine, sizeof o->machine, "%s/LordOS-Backups/%s-%s", o->dest, hp, up);
    struct stat st;
    o->have = !stat(o->machine, &st) && S_ISDIR(st.st_mode);
    char ej[sizeof o->machine + 32];
    snprintf(ej, sizeof ej, "%s/encryption.json", o->machine);
    o->enc = !lstat(ej, &st);
    return 1;
}

static int cmp_id(const void *a, const void *b) { return strcmp(a, b); }

static int offline_list(const Offline *o, char (*ids)[BKCLI_ID_LEN], int max) {
    DIR *d = o->have ? opendir(o->machine) : NULL;
    if (!d) return 0;
    int n = 0;
    struct dirent *e;
    while ((e = readdir(d)) && n < max) {
        if (!bkcli_id_valid(e->d_name)) continue;
        char p[sizeof o->machine + 300];
        struct stat st;
        snprintf(p, sizeof p, "%s/%s", o->machine, e->d_name);
        if (lstat(p, &st) || !S_ISDIR(st.st_mode)) continue;
        memcpy(ids[n++], e->d_name, BKCLI_ID_LEN);
    }
    closedir(d);
    qsort(ids, (size_t)n, BKCLI_ID_LEN, cmp_id);
    return n;
}

static double id_time(const char *id) {
    struct tm tm = { 0 };
    if (!bkcli_id_valid(id) || sscanf(id, "%4d-%2d-%2d-%2d%2d%2d", &tm.tm_year, &tm.tm_mon, &tm.tm_mday, &tm.tm_hour, &tm.tm_min, &tm.tm_sec) != 6) return -1;
    tm.tm_year -= 1900;
    tm.tm_mon -= 1;
    tm.tm_isdst = -1;
    return (double)mktime(&tm);
}

/* ---- snapshots by name ---- */

static char ids[MAX_SNAPS][BKCLI_ID_LEN];
static int nids;

/* the backups (session, else the destination read-only); -1 when neither can be read */
static int load_ids(int *session) {
    JDoc d;
    BkCliReq q = { .verb = BKCLI_LIST };
    const char *err = NULL;
    int r = ask_json(&q, &d, &err);
    nids = 0;
    if (r == 0) {
        for (const JVal *e = d.root->type == J_ARR ? d.root->kid : NULL; e && nids < MAX_SNAPS; e = e->next) {
            const char *id = json_str(e, "id");
            if (id && bkcli_id_valid(id)) memcpy(ids[nids++], id, BKCLI_ID_LEN);
        }
        json_free(&d);
        if (session) *session = 1;
        return 0;
    }
    if (r > 0) { fail_line(err, r); return -2; }
    if (session) *session = 0;
    if (at_job[0]) { no_session(); return -2; }        /* which destination that is only the session knows */
    Offline o;
    if (!offline_read(&o)) return -1;
    nids = offline_list(&o, ids, MAX_SNAPS);
    return 0;
}

static const JVal *dest_now(const JDoc *st, const char *job, const char *dest);
/* There are no backups to name because their place can't be used (its folder is a link, or it is open to other computers): that is said, not
 * that there are none. 1 when it was */
static int said_why_none(int session) {
    if (nids || !session) return 0;
    JDoc d;
    BkCliReq q = { .verb = BKCLI_STATUS };
    if (ask_json(&q, &d, NULL)) return 0;
    const JVal *e = dest_now(&d, at_job, at_dest);
    const char *why = e ? json_str(e, "why") : NULL;
    int yes = why && strchr(why, '.') != NULL;          /* (a code; "battery" and the like say why it waits) */
    if (yes) fail_line(why, BKCLI_FAILED);
    json_free(&d);
    return yes;
}

/* BACKUP → its name (out, BKCLI_ID_LEN): exact, "latest", or a unique start. 0, else said why */
static int resolve(const char *q, char *out, int *session) {
    int r = load_ids(session);
    if (r == -1) { fail_msg(BKCLI_FAILED, T("noDest")); return -1; }
    if (r < 0 || said_why_none(*session)) return -1;
    if (!strcmp(q, "latest") || !strcmp(q, "last")) {
        if (!nids) { fail_msg(BKCLI_FAILED, T("noBackups")); return -1; }
        memcpy(out, ids[nids - 1], BKCLI_ID_LEN);
        return 0;
    }
    int hit = -1, many = 0;
    size_t ql = strlen(q);
    for (int i = 0; i < nids; i++) {
        if (!strcmp(ids[i], q)) { memcpy(out, ids[i], BKCLI_ID_LEN); return 0; }
        if (ql && !strncmp(ids[i], q, ql)) { if (hit >= 0) many = 1; hit = i; }
    }
    if (hit >= 0 && !many) { memcpy(out, ids[hit], BKCLI_ID_LEN); return 0; }
    fail_msg(BKCLI_FAILED, say(many ? "ambiguous" : "noSuchBackup", "name", q, NULL));
    return -1;
}

static int home_rel(const char *arg, char *out, size_t n) {
    if (bkcli_user_rel(arg, home, out, n) == 0) return 0;
    /* an absolute path through a link to the home folder (/home → /mnt/…): its real path */
    char real[PATH_MAX];
    if (arg[0] == '/' && realpath(arg, real) && bkcli_user_rel(real, home, out, n) == 0) return 0;
    return -1;
}

/* ---- status ---- */

static const char *state_text(const char *s) {
    static char k[48];
    if (s && !strcmp(s, "nosource")) return TB("state.nosource");       /* the app's words */
    snprintf(k, sizeof k, "state.%s", s ? s : "idle");
    return T(k);
}

static const JVal *dest_now(const JDoc *st, const char *job, const char *dest);

/* what a backup does besides copying, in the app's words: it looks at the disk, counts, cleans, waits for the disk, or stops. NULL: it copies.
 * e: the status, or a destination in it */
static const char *phase_text(const JVal *e) {
    const JVal *pr = json_get(e, "progress");
    if (json_bool(e, "stopping", 0) || (pr && pr->type == J_OBJ && json_bool(pr, "stopping", 0))) return TB("card.stopping");
    const char *p = pr && pr->type == J_OBJ ? json_str(pr, "phase") : NULL;
    if (!p) return NULL;
    return !strcmp(p, "start") ? TB("checking") : !strcmp(p, "count") ? TB("card.counting") : !strcmp(p, "clean") ? TB("card.cleaning") : !strcmp(p, "save") ? TB("card.saving") : NULL;
}
/* the person stopped the last one, and there has been no good one since */
static int was_stopped(const JVal *e) {
    const JVal *l = json_get(e, "last");
    return l && json_num(l, "ok", 0) < 0 && json_num(l, "when", 0) > json_num(e, "lastOk", 0);
}

static int cmd_status(void) {
    JDoc st, cf;
    BkCliReq q = { .verb = BKCLI_STATUS };
    const char *err = NULL;
    int r = ask_json(&q, &st, &err);
    if (r > 0) return fail_line(err, r);
    static const char *const L[] = { "label.dest", "label.state", "label.schedule", "label.encryption", "label.last",
                                     "label.next", "label.progress", "label.restore", "label.lastError", "label.backups", NULL };
    int w = 0;
    for (int i = 0; L[i]; i++) if (cols(T(L[i])) + 1 > w) w = cols(T(L[i])) + 1;
    char a[64], b[64], c[64], d[64];
    if (r < 0) {
        /* no session: what the destination says, read-only */
        Offline o;
        int have = offline_read(&o);
        int n = have ? offline_list(&o, ids, MAX_SNAPS) : 0;
        double last = n ? id_time(ids[n - 1]) : 0;
        struct stat dst;
        int avail = have && !stat(o.dest, &dst) && S_ISDIR(dst.st_mode);
        if (json_out) {
            fputs("{\"session\":false,\"dest\":", stdout);
            mcli_json_str(stdout, have ? o.dest : "");
            printf(",\"destAvailable\":%s,\"interval\":", avail ? "true" : "false");
            mcli_json_str(stdout, o.interval);
            printf(",\"pauseOnBattery\":%s,\"destEncrypted\":%s,\"backups\":%d,\"lastOk\":%.0f,\"destinations\":%d}\n", o.battery ? "true" : "false",
                   o.enc ? "true" : "false", n, last > 0 ? last : 0, offline_dests());
            return 0;
        }
        puts(T("noSessionStatus"));
        label("label.dest", w);
        if (!have) puts(T("none"));
        else { tputs_clean(o.dest, stdout); if (!avail) printf("  (%s)", TB("destMissing")); putchar('\n'); }
        label("label.schedule", w);
        printf("%s\n", TB(o.interval));
        label("label.encryption", w);
        puts(T(o.enc ? "enc.on" : "enc.off"));
        label("label.backups", w);
        printf("%d\n", n);
        label("label.last", w);
        puts(n ? time_text(last, a, sizeof a) : TB("never"));
        if (offline_dests() > (have ? 1 : 0)) puts(T("offlineMore"));
        return 0;
    }
    char *raw = strdup(answer_buf ? answer_buf + 2 : "{}");     /* the status's JSON, before the next request */
    BkCliReq qc = { .verb = BKCLI_CONFIG };
    int have_cf = ask_json(&qc, &cf, NULL) == 0;
    const JVal *s = st.root;
    if (json_out) {
        /* the session's status as lord.backup.status() gives it, with "session" and the settings */
        printf("{\"session\":true,");
        if (have_cf) {
            fputs("\"interval\":", stdout);
            mcli_json_str(stdout, json_str(cf.root, "interval") ? json_str(cf.root, "interval") : "");
            printf(",\"pauseOnBattery\":%s,\"exclude\":[", json_bool(cf.root, "pauseOnBattery", 1) ? "true" : "false");
            const JVal *ex = json_get(cf.root, "exclude");
            int k = 0;
            for (const JVal *e = ex && ex->type == J_ARR ? ex->kid : NULL; e; e = e->next)
                if (e->type == J_STR) { if (k++) putchar(','); mcli_json_str(stdout, e->str); }
            printf("],");
        }
        puts(raw && raw[0] == '{' ? raw + 1 : "\"state\":\"unknown\"}");
        free(raw);
        json_free(&st);
        if (have_cf) json_free(&cf);
        return 0;
    }
    free(raw);
    const char *state = json_str(s, "state");
    const char *dest = json_str(s, "dest");
    label("label.dest", w);
    if (!dest || !dest[0]) puts(T("none"));
    else {
        tputs_clean(dest, stdout);
        const JVal *av = json_get(s, "destAvailable");
        if (av && av->type == J_NULL) printf("  (%s)", TB("checking"));       /* the disk hasn't answered yet */
        else if (json_bool(s, "destAvailable", 0)) printf("  (%s)", say("free", "free", bytes_text(json_num(s, "destFree", -1), a, sizeof a),
                                                                    "total", bytes_text(json_num(s, "destTotal", -1), b, sizeof b), NULL));
        else printf("  (%s)", TB("destMissing"));
        putchar('\n');
    }
    label("label.state", w);
    if (state && !strcmp(state, "paused") && json_bool(s, "battery", 0)) puts(TB("pausedBattery"));
    else if (state && !strcmp(state, "idle") && was_stopped(s)) puts(TB("state.stopped"));
    else puts(state_text(state));
    if (have_cf) {
        label("label.schedule", w);
        const char *iv = json_str(cf.root, "interval");
        printf("%s · %s\n", TB(iv ? iv : "hourly"), T(json_bool(cf.root, "pauseOnBattery", 1) ? "battery.on" : "battery.off"));
    }
    label("label.encryption", w);
    const JVal *fd = dest_now(&st, "", "");
    const char *fk = fd ? json_str(fd, "keys") : NULL;
    int kopen = 0;
    const JVal *ks = fk ? json_get(s, "keySets") : NULL;
    for (const JVal *e = ks && ks->type == J_ARR ? ks->kid : NULL; e; e = e->next) if (json_str(e, "id") && !strcmp(json_str(e, "id"), fk)) kopen = json_num(e, "open", 0) > 0;
    if (fk) puts(T(kopen ? "enc.keysOpen" : "enc.keysClosed"));
    else if (!json_bool(s, "encrypted", 0) && json_bool(s, "checking", 0)) puts(TB("checking"));
    else puts(T(!json_bool(s, "encrypted", 0) ? "enc.off" : json_bool(s, "locked", 0) ? "enc.locked" : "enc.unlocked"));
    const JVal *last = json_get(s, "last");
    double lastok = json_num(s, "lastOk", 0);
    label("label.last", w);
    if (lastok <= 0) puts(TB(json_bool(s, "checking", 0) ? "checking" : "never"));
    else {
        printf("%s", time_text(lastok, a, sizeof a));
        if (last && json_num(last, "ok", 0) == 1 && json_num(last, "when", 0) > 0)
            printf("  (%s)", say("lastDetail", "files", num_text(json_num(last, "files", 0), b, sizeof b),
                                 "copied", num_text(json_num(last, "copied", 0), c, sizeof c),
                                 "size", bytes_text(json_num(last, "bytes", 0), d, sizeof d), NULL));
        putchar('\n');
    }
    /* the safes that backup didn't copy because they were open, in the app's words */
    const JVal *safes = last && json_num(last, "ok", 0) != 0 ? json_get(last, "safesOpen") : NULL;
    for (const JVal *e = safes && safes->type == J_ARR ? safes->kid : NULL; e; e = e->next) {
        const char *name = json_str(e, "name");
        double at = json_num(e, "copied", 0);
        if (!name) continue;
        printf("%*s", w + 2, "");
        tputs_clean(at > 0 ? say_app("safeOpen", "name", name, "when", time_text(at, a, sizeof a), NULL) : say_app("safeOpenNever", "name", name, NULL), stdout);
        putchar('\n');
    }
    label("label.next", w);
    double next = json_num(s, "next", 0);
    puts(next > 0 ? time_text(next, a, sizeof a) : T("next.none"));
    const JVal *pr = json_get(s, "progress");
    if (state && (!strcmp(state, "running") || !strcmp(state, "paused")) && pr) {
        double tf = json_num(pr, "totalFiles", 0), f = json_num(pr, "files", 0);
        const char *phase = phase_text(s);
        label("label.progress", w);
        char pc[16];
        snprintf(pc, sizeof pc, "%.0f%%", tf > 0 ? 100.0 * f / tf : 0.0);
        if (phase) fputs(phase, stdout);
        else fputs(say("progress", "percent", pc, "files", num_text(f, a, sizeof a), "total", num_text(tf, b, sizeof b), NULL), stdout);
        const char *file = phase ? NULL : json_str(pr, "file");
        if (file && file[0]) { fputs(" · ", stdout); tputs_clean(file, stdout); }
        putchar('\n');
    }
    const JVal *rs = json_get(s, "restore");
    if (state && !strcmp(state, "restoring") && rs) {
        label("label.restore", w);
        char ix[16], ct[16];
        snprintf(ix, sizeof ix, "%.0f", json_num(rs, "index", 0));
        snprintf(ct, sizeof ct, "%.0f", json_num(rs, "count", 0));
        fputs(say("restoring", "index", ix, "count", ct, NULL), stdout);
        const char *cur = json_str(rs, "current");
        if (cur && cur[0]) { fputs(" · ", stdout); tputs_clean(cur, stdout); }
        putchar('\n');
    }
    if (last && json_num(last, "ok", 1) == 0 && json_num(last, "when", 0) > 0) {
        const char *e = json_str(last, "error");
        label("label.lastError", w);
        tputs_clean(err_text(e), stdout);
        putchar('\n');
    }
    json_free(&st);
    if (have_cf) json_free(&cf);
    return 0;
}

/* ---- list ---- */

static int cmd_list(void) {
    int session = 0;
    int r = load_ids(&session);
    if (r == -2) return BKCLI_FAILED;
    /* the last backup's numbers (only the session knows them) */
    JDoc st;
    BkCliReq q = { .verb = BKCLI_STATUS };
    int have_st = session && ask_json(&q, &st, NULL) == 0;
    const JVal *last = have_st ? json_get(st.root, "last") : NULL;
    const char *lid = last ? json_str(last, "id") : NULL;
    if (json_out) {
        putchar('[');
        for (int i = 0; i < nids; i++) {
            printf("%s{\"id\":\"%s\",\"time\":%.0f", i ? "," : "", ids[i], id_time(ids[i]));
            if (lid && !strcmp(lid, ids[i]) && json_num(last, "ok", 0) == 1)
                printf(",\"files\":%.0f,\"copied\":%.0f,\"linked\":%.0f,\"bytes\":%.0f", json_num(last, "files", 0), json_num(last, "copied", 0),
                       json_num(last, "linked", 0), json_num(last, "bytes", 0));
            putchar('}');
        }
        puts("]");
    } else if (r == -1 || !nids) {
        puts(r == -1 ? T("noDest") : T("noBackups"));
        if (!session && offline_dests() > (r == -1 ? 0 : 1)) puts(T("offlineMore"));
    } else {
        const char *h1 = T("col.backup"), *h2 = T("col.date"), *h3 = T("col.detail");
        int w1 = cols(h1) > 17 ? cols(h1) : 17, w2 = cols(h2) > 16 ? cols(h2) : 16;
        printf("%s%*s  %s%*s  %s\n", h1, w1 - cols(h1), "", h2, w2 - cols(h2), "", h3);
        for (int i = 0; i < nids; i++) {
            char a[64], b[64], c[64], d[64];
            printf("%s%*s  %s%*s", ids[i], w1 - 17, "", time_text(id_time(ids[i]), a, sizeof a), w2 - 16, "");
            if (lid && !strcmp(lid, ids[i]) && json_num(last, "ok", 0) == 1)
                printf("  %s", say("lastDetail", "files", num_text(json_num(last, "files", 0), b, sizeof b),
                                   "copied", num_text(json_num(last, "copied", 0), c, sizeof c),
                                   "size", bytes_text(json_num(last, "bytes", 0), d, sizeof d), NULL));
            putchar('\n');
        }
        char n[16];
        snprintf(n, sizeof n, "%d", nids);
        puts(say("count", "count", n, NULL));
        if (!session) puts(T("noSessionStatus"));
        if (!session && offline_dests() > 1) puts(T("offlineMore"));
    }
    if (have_st) json_free(&st);
    return 0;
}

/* ---- ls ---- */

typedef struct { char *name; int dir, link; double size, mtime; } Ent;
static int ent_cmp(const void *a, const void *b) {
    const Ent *x = a, *y = b;
    if (x->dir != y->dir) return y->dir - x->dir;
    return strcmp(x->name, y->name);
}

static void print_ents(Ent *v, int n) {
    if (json_out) {
        putchar('[');
        for (int i = 0; i < n; i++) {
            printf("%s{\"name\":", i ? "," : "");
            mcli_json_str(stdout, v[i].name);
            printf(",\"dir\":%s,\"link\":%s,\"size\":%.0f,\"mtime\":%.0f}", v[i].dir ? "true" : "false", v[i].link ? "true" : "false", v[i].size, v[i].mtime);
        }
        puts("]");
        return;
    }
    if (!n) { puts(TB("emptyFolder")); return; }
    for (int i = 0; i < n; i++) {
        char a[64], b[64];
        printf("%10s  %s  ", v[i].dir ? "-" : bytes_text(v[i].size, a, sizeof a), time_text(v[i].mtime, b, sizeof b));
        tputs_clean(v[i].name, stdout);
        fputs(v[i].dir ? "/" : v[i].link ? "@" : "", stdout);
        putchar('\n');
    }
}

static int offline_ls(const char *id, const char *rel) {
    Offline o;
    if (!offline_read(&o)) return fail_msg(BKCLI_FAILED, T("noDest"));
    char snap[sizeof o.machine + 32], dir[PATH_MAX * 2], sreal[PATH_MAX], real[PATH_MAX];
    snprintf(snap, sizeof snap, "%s/%s", o.machine, id);
    if (!realpath(snap, sreal)) return fail_line("backup.noSuchBackup", BKCLI_FAILED);
    snprintf(dir, sizeof dir, "%s%s%s", sreal, rel[0] ? "/" : "", rel);
    size_t sl = strlen(sreal);
    /* never outside the snapshot (a link inside it) */
    if (!realpath(dir, real) || strncmp(real, sreal, sl) || (real[sl] && real[sl] != '/')) return fail_line("backup.badPath", BKCLI_FAILED);
    DIR *d = opendir(real);
    if (!d) return fail_line("backup.readFailed", BKCLI_FAILED);
    Ent *v = NULL;
    int n = 0, cap = 0;
    struct dirent *e;
    while ((e = readdir(d)) && n < 20000) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        struct stat st;
        if (fstatat(dirfd(d), e->d_name, &st, AT_SYMLINK_NOFOLLOW)) continue;
        if (n == cap) { int nc = cap ? cap * 2 : 128; Ent *nv = realloc(v, (size_t)nc * sizeof *nv); if (!nv) break; v = nv; cap = nc; }
        /* an encrypted destination's files are larger than what they hold: their size is known only to the session */
        v[n] = (Ent){ strdup(e->d_name), S_ISDIR(st.st_mode), S_ISLNK(st.st_mode), o.enc && S_ISREG(st.st_mode) ? -1 : (double)st.st_size,
                      (double)st.st_mtim.tv_sec };
        if (v[n].name) n++;
    }
    closedir(d);
    if (n) qsort(v, (size_t)n, sizeof *v, ent_cmp);
    print_ents(v, n);
    for (int i = 0; i < n; i++) free(v[i].name);
    free(v);
    return 0;
}

static int cmd_ls(const char *snap, const char *path) {
    char id[BKCLI_ID_LEN], rel[BKCLI_REL_MAX];
    int session = 0;
    if (resolve(snap, id, &session)) return BKCLI_FAILED;
    if (home_rel(path ? path : "", rel, sizeof rel)) return fail_line("backup.badPath", BKCLI_USAGE);
    if (!session) return offline_ls(id, rel);
    BkCliReq q = { .verb = BKCLI_LS, .nrels = 1 };
    memcpy(q.id, id, sizeof id);
    q.rels[0] = rel;
    JDoc d;
    const char *err = NULL;
    int r = ask_json(&q, &d, &err);
    if (r < 0) return offline_ls(id, rel);     /* the session ended in between */
    if (r) return fail_line(err, r);
    int n = 0;
    Ent *v = calloc(d.root->len + 1, sizeof *v);
    for (const JVal *e = d.root->type == J_ARR ? d.root->kid : NULL; v && e; e = e->next) {
        const char *nm = json_str(e, "name");
        if (!nm) continue;
        v[n++] = (Ent){ (char *)nm, json_bool(e, "dir", 0), json_bool(e, "link", 0), json_num(e, "size", 0), json_num(e, "mtime", 0) };
    }
    print_ents(v, n);
    free(v);
    json_free(&d);
    return 0;
}

/* ---- waiting for the thread ---- */

static int tty_out;

static void progress_line(const char *text) {
    if (!tty_out || json_out) return;
    fputs("\r\033[K", stdout);
    tputs_clean(text, stdout);
    fflush(stdout);
}
static void progress_end(void) { if (tty_out && !json_out) { fputs("\r\033[K", stdout); fflush(stdout); } }

static void nap(int ms) { struct timespec ts = { ms / 1000, (long)(ms % 1000) * 1000000L }; nanosleep(&ts, NULL); }

/* the status now, or -1 (no session any more) */
static int status_now(JDoc *d) {
    BkCliReq q = { .verb = BKCLI_STATUS };
    return ask_json(&q, d, NULL) == 0 ? 0 : -1;
}

static void print_status_json(void) {
    const char *sp = NULL;
    BkCliReq q = { .verb = BKCLI_STATUS };
    if (ask(&q, &sp) == BKCLI_OK && sp) puts(sp);
}

/* folders of other disks that aren't in the one just made (e: its destination in the status): each is said by its name, on stderr. The rest of it is a good backup */
static void places_left(const JVal *e, const char *job) {
    const JVal *pl = e ? json_get(e, "places") : NULL;
    BkCliReq q = { .verb = BKCLI_JOBS };
    JDoc cf = { 0 };
    int have = 0;
    for (const JVal *p = pl && pl->type == J_ARR ? pl->kid : NULL; p; p = p->next) {
        const char *why = json_str(p, "why"), *path = NULL;
        if (!why || !why[0]) continue;
        if (!have) have = ask_json(&q, &cf, NULL) ? -1 : 1;
        const JVal *js = have > 0 ? json_get(cf.root, "jobs") : NULL;
        for (const JVal *j = js && js->type == J_ARR ? js->kid : NULL; j; j = j->next) {
            const JVal *ss = !job[0] || !strcmp(json_str(j, "id") ? json_str(j, "id") : "", job) ? json_get(j, "sources") : NULL;
            for (const JVal *s = ss && ss->type == J_ARR ? ss->kid : NULL; s && !path; s = s->next) if (s->type == J_OBJ && json_num(s, "n", 0) == json_num(p, "n", -1)) path = json_str(s, "path");
        }
        const char *name = path && strrchr(path, '/') ? strrchr(path, '/') + 1 : "?", *error = json_str(p, "error");
        char key[32];
        snprintf(key, sizeof key, "place.%.16s", !strcmp(why, "empty") ? "emptied" : why);
        fputs("lordos-backup: ", stderr);
        tputs_clean(say_app(key, "name", name, "error", error && error[0] ? err_text(error) : "", NULL), stderr);
        fputc('\n', stderr);
    }
    if (have > 0) json_free(&cf);
}

static int wait_backup(double when0) {
    int seen_run = 0;
    for (int i = 0;; i++) {
        JDoc d;
        if (status_now(&d)) { progress_end(); return fail_msg(BKCLI_FAILED, T("sessionGone")); }
        const char *state = json_str(d.root, "state");
        const JVal *last = json_get(d.root, "last");
        double when = last ? json_num(last, "when", 0) : 0;
        int busy = state && (!strcmp(state, "running") || !strcmp(state, "paused"));
        if (busy) seen_run = 1;
        if (state && !strcmp(state, "locked")) { progress_end(); json_free(&d); return fail_line("backup.locked", BKCLI_LOCKED); }
        if (state && !strcmp(state, "nodest") && (seen_run || i > 2)) { progress_end(); json_free(&d); return fail_msg(BKCLI_FAILED, TB("destMissing")); }
        if (state && !strcmp(state, "nosource")) { progress_end(); json_free(&d); return fail_msg(BKCLI_FAILED, TB("card.nosource")); }
        if (when != when0 && !busy) {
            progress_end();
            int ok = (int)json_num(last, "ok", 0);
            int rc = ok == 1 ? BKCLI_OK : ok < 0 ? BKCLI_INTERRUPTED : BKCLI_FAILED;
            if (json_out) { json_free(&d); print_status_json(); return rc; }
            char a[32], b[32], c[64], e[32];
            if (ok == 1)
                puts(say("backupDone", "id", json_str(last, "id") ? json_str(last, "id") : "", "files", num_text(json_num(last, "files", 0), a, sizeof a),
                         "copied", num_text(json_num(last, "copied", 0), b, sizeof b), "size", bytes_text(json_num(last, "bytes", 0), c, sizeof c),
                         "errors", num_text(json_num(last, "errors", 0), e, sizeof e), NULL));
            else { fputs("lordos-backup: ", stderr); tputs_clean(err_text(json_str(last, "error")), stderr); fputc('\n', stderr); }
            if (ok == 1) places_left(dest_now(&d, "", ""), "");
            json_free(&d);
            return rc;
        }
        const JVal *pr = json_get(d.root, "progress");
        if (busy && pr) {
            char a[32], b[32], pc[16], line[2400];
            double tf = json_num(pr, "totalFiles", 0), f = json_num(pr, "files", 0);
            snprintf(pc, sizeof pc, "%.0f%%", tf > 0 ? 100.0 * f / tf : 0.0);
            const char *phase = phase_text(d.root);
            if (!strcmp(state, "paused")) snprintf(line, sizeof line, "%s", json_bool(d.root, "battery", 0) ? TB("pausedBattery") : state_text("paused"));
            else if (phase) snprintf(line, sizeof line, "%s", phase);
            else {
                const char *file = json_str(pr, "file");
                snprintf(line, sizeof line, "%s%s%.200s", say("progress", "percent", pc, "files", num_text(f, a, sizeof a), "total", num_text(tf, b, sizeof b), NULL),
                         file && file[0] ? " · " : "", file ? file : "");
            }
            progress_line(line);
        }
        json_free(&d);
        nap(WAIT_POLL_MS);
    }
}

#define MAX_AT 256
typedef struct { char job[BKCLI_AT_ID], dest[BKCLI_AT_ID], name[320]; double when0; int done, idle; } At;
static At ats[MAX_AT];
static int nats;

/* the backups that were asked for, each to its end. One whose disk isn't there, or that can't be made, is said and isn't waited for */
static int wait_many(void) {
    int rc = BKCLI_OK, left = nats;
    while (left) {
        JDoc d;
        if (status_now(&d)) { progress_end(); return fail_msg(BKCLI_FAILED, T("sessionGone")); }
        for (int i = 0; i < nats; i++) {
            At *a = &ats[i];
            if (a->done) continue;
            const JVal *e = dest_now(&d, a->job, a->dest), *pr = e ? json_get(e, "progress") : NULL, *last = e ? json_get(e, "last") : NULL;
            const char *s = e ? json_str(e, "state") : NULL, *why = e ? json_str(e, "why") : NULL, *text = NULL;
            int going = pr && pr->type == J_OBJ, one = BKCLI_OK;
            int busy = s && (!strcmp(s, "running") || !strcmp(s, "waiting") || (!strcmp(s, "paused") && going));
            char f[32], c[32], b[64], er[32];
            if (!e) { text = err_text("backup.noSuchJob"); one = BKCLI_FAILED; }
            else if (!busy && last && json_num(last, "when", 0) != a->when0) {
                int ok = (int)json_num(last, "ok", 0);
                one = ok == 1 ? BKCLI_OK : ok < 0 ? BKCLI_INTERRUPTED : BKCLI_FAILED;
                text = ok == 1 ? say("backupDone", "id", json_str(last, "id") ? json_str(last, "id") : "", "files", num_text(json_num(last, "files", 0), f, sizeof f),
                                     "copied", num_text(json_num(last, "copied", 0), c, sizeof c), "size", bytes_text(json_num(last, "bytes", 0), b, sizeof b),
                                     "errors", num_text(json_num(last, "errors", 0), er, sizeof er), NULL)
                               : err_text(json_str(last, "error"));
            } else if (busy) {
                a->idle = 0;
                if (!strcmp(s, "running") && going) {
                    char pc[16], line[2400];
                    double tf = json_num(pr, "totalFiles", 0), fi = json_num(pr, "files", 0);
                    snprintf(pc, sizeof pc, "%.0f%%", tf > 0 ? 100.0 * fi / tf : 0.0);
                    const char *phase = phase_text(e);
                    snprintf(line, sizeof line, "%s: %s", a->name, phase ? phase : say("progress", "percent", pc, "files", num_text(fi, f, sizeof f), "total", num_text(tf, c, sizeof c), NULL));
                    progress_line(line);
                }
            } else if (s && !strcmp(s, "nosource")) {
                text = TB("card.nosource");
                one = BKCLI_FAILED;
            } else if (s && ++a->idle > 5 && (!strcmp(s, "nodest") || !strcmp(s, "refused") || !strcmp(s, "locked"))) {
                text = !strcmp(s, "nodest") ? TB("destMissing") : err_text(!strcmp(s, "locked") ? "backup.locked" : why && why[0] ? why : "sys.unknown");
                one = !strcmp(s, "locked") ? BKCLI_LOCKED : BKCLI_FAILED;
            }
            if (!text) continue;
            a->done = 1;
            left--;
            if (one && (rc == BKCLI_OK || one == BKCLI_FAILED)) rc = one;
            progress_end();
            if (!json_out) {
                FILE *to = one ? stderr : stdout;
                if (one) fputs("lordos-backup: ", to);
                tputs_clean(a->name, to);
                fputs(": ", to);
                tputs_clean(text, to);
                fputc('\n', to);
                fflush(to);
                if (!one) places_left(e, a->job);
            }
        }
        json_free(&d);
        if (left) nap(WAIT_POLL_MS);
    }
    if (json_out) print_status_json();
    return rc;
}

static int cmd_now_many(int all, int wait) {
    const char *pl = NULL;
    int c = ask_verb(all ? BKCLI_NOW_ALL : BKCLI_NOW, &pl);
    if (c < 0) return no_session();
    if (c) return fail_line(pl, exit_for(pl));
    return wait ? wait_many() : ok_done(T("started"));
}

static int cmd_now(int wait) {
    JDoc d;
    double when0 = 0;
    if (status_now(&d)) return no_session();
    const JVal *last = json_get(d.root, "last");
    when0 = last ? json_num(last, "when", 0) : 0;
    json_free(&d);
    const char *pl = NULL;
    int c = ask_verb(BKCLI_NOW, &pl);
    if (c < 0) return no_session();
    if (c) return fail_line(pl, exit_for(pl));
    if (!wait) return ok_done(T("started"));
    return wait_backup(when0);
}

/* Stop: it answers at once, and says it when what was going on hasn't ended in a moment, and why */
#define STOP_WAIT_MS 1500
static int stopping_now(const JDoc *d, int *saves) {
    const JVal *js = json_get(d->root, "jobs"), *pr = json_get(d->root, "progress");
    int yes = pr && pr->type == J_OBJ && json_bool(pr, "stopping", 0);
    const char *p = yes ? json_str(pr, "phase") : NULL;
    *saves = p && !strcmp(p, "save");
    for (const JVal *j = js && js->type == J_ARR ? js->kid : NULL; j; j = j->next) {
        const JVal *ds = json_get(j, "dests");
        for (const JVal *e = ds && ds->type == J_ARR ? ds->kid : NULL; e; e = e->next) {
            if (!json_bool(e, "stopping", 0)) continue;
            yes = 1;
            pr = json_get(e, "progress");
            p = pr && pr->type == J_OBJ ? json_str(pr, "phase") : NULL;
            if (p && !strcmp(p, "save")) *saves = 1;
        }
    }
    return yes;
}
static int cmd_stop(void) {
    const char *pl = NULL;
    int c = ask_verb(BKCLI_STOP, &pl);
    if (c < 0) return no_session();
    if (c) return fail_line(pl, exit_for(pl));
    for (int ms = 0;; ms += 100) {
        JDoc d;
        int saves = 0;
        if (status_now(&d)) break;
        int yes = stopping_now(&d, &saves);
        json_free(&d);
        if (!yes) break;
        if (ms >= STOP_WAIT_MS) {
            if (json_out) { puts("{\"ok\":true,\"stopping\":true}"); return BKCLI_OK; }
            printf("%s %s\n", TB("card.stopping"), TB(saves ? "card.stoppingSave" : "card.stoppingDisk"));
            return BKCLI_OK;
        }
        nap(100);
    }
    return ok_done(T("stopped"));
}

static int cmd_simple(int verb, const char *done) {
    const char *pl = NULL;
    int c = ask_verb(verb, &pl);
    if (c < 0) return no_session();
    if (c) return fail_line(pl, exit_for(pl));
    return ok_done(done);
}

/* ---- restore and delete ---- */

static int wait_restore(const char *id) {
    for (;;) {
        JDoc d;
        if (status_now(&d)) { progress_end(); return fail_msg(BKCLI_FAILED, T("sessionGone")); }
        const JVal *rs = json_get(d.root, "restore");
        const char *rid = rs ? json_str(rs, "id") : NULL;
        const char *rj = rs ? json_str(rs, "job") : NULL, *rd = rs ? json_str(rs, "dest") : NULL;
        int ours = !at_job[0] || !rj || (!strcmp(rj, at_job) && (!at_dest[0] || !rd || !strcmp(rd, at_dest)));
        if (rs && json_bool(rs, "done", 0) && rid && !strcmp(rid, id) && ours) {
            progress_end();
            int ok = json_bool(rs, "ok", 0);
            const char *e = json_str(rs, "error");
            int rc = ok ? BKCLI_OK : e && !strncmp(e, "backup.interrupted", 18) ? BKCLI_INTERRUPTED : BKCLI_FAILED;
            if (json_out) { json_free(&d); print_status_json(); return rc; }
            char a[32], b[32], c[32], x[32];
            puts(say("restored", "files", num_text(json_num(rs, "files", 0), a, sizeof a), "both", num_text(json_num(rs, "keptBoth", 0), b, sizeof b),
                     "replaced", num_text(json_num(rs, "replaced", 0), c, sizeof c), "errors", num_text(json_num(rs, "errors", 0), x, sizeof x), NULL));
            const char *folder = json_str(rs, "folder");
            if (json_bool(rs, "recover", 0) && folder && folder[0])
                puts(say_app("recovered", "count", num_text(json_num(rs, "files", 0), a, sizeof a), "folder", folder, NULL));
            double un = json_num(rs, "emptyKey", 0), ln = json_num(rs, "links", 0);
            if (un > 0) {
                fprintf(stderr, "lordos-backup: %s\n", say_app("unprotected", "count", num_text(un, a, sizeof a), NULL));
                const JVal *ul = json_get(rs, "unprotected");
                int shown = 0;
                for (const JVal *u = ul && ul->type == J_ARR ? ul->kid : NULL; u; u = u->next)
                    if (u->type == J_STR) { fputs("  ", stderr); tputs_clean(u->str, stderr); fputc('\n', stderr); shown++; }
                if (un > shown) fputs("  …\n", stderr);
                fprintf(stderr, "%s\n%s\n", TB("recoverBody"), T("recoverHint"));
            }
            const char *lf = json_str(rs, "linksFile");
            if (ln > 0) fprintf(stderr, "lordos-backup: %s\n", say_app("linksLeft", "count", num_text(ln, a, sizeof a), "file", lf && lf[0] ? lf : "-", NULL));
            const JVal *fl = json_get(rs, "failed");
            for (const JVal *f = fl && fl->type == J_ARR ? fl->kid : NULL; f; f = f->next) {
                fputs("lordos-backup: ", stderr);
                tputs_clean(json_str(f, "rel") ? json_str(f, "rel") : "", stderr);
                fputs(": ", stderr);
                tputs_clean(err_text(json_str(f, "error")), stderr);
                fputc('\n', stderr);
            }
            if (!ok && e && e[0]) { fputs("lordos-backup: ", stderr); tputs_clean(err_text(e), stderr); fputc('\n', stderr); }
            json_free(&d);
            return rc;
        }
        const char *state = json_str(d.root, "state");
        if (rs && state && !strcmp(state, "restoring")) {
            char ix[16], ct[16], line[2400];
            snprintf(ix, sizeof ix, "%.0f", json_num(rs, "index", 0));
            snprintf(ct, sizeof ct, "%.0f", json_num(rs, "count", 0));
            const char *cur = json_str(rs, "current");
            snprintf(line, sizeof line, "%s%s%.200s", say("restoring", "index", ix, "count", ct, NULL), cur && cur[0] ? " · " : "", cur ? cur : "");
            progress_line(line);
        }
        json_free(&d);
        nap(WAIT_POLL_MS);
    }
}

static int cmd_restore(int argc, char **argv) {
    const char *snap = NULL, *to = NULL;
    const char *paths[BKCLI_RELS + 1];
    int np = 0, replace = 0, recover = 0, wait = 0, dashdash = 0;
    for (int i = 0; i < argc; i++) {
        const char *a = argv[i];
        if (!dashdash && !strcmp(a, "--")) { dashdash = 1; continue; }
        if (!dashdash && !strcmp(a, "--replace")) { replace = 1; continue; }
        if (!dashdash && !strcmp(a, "--recover")) { recover = 1; continue; }
        if (!dashdash && !strcmp(a, "--wait")) { wait = 1; continue; }
        if (!dashdash && !strcmp(a, "--to")) { if (++i >= argc) return usage_err(say("missing", "what", "DIR", NULL)); to = argv[i]; continue; }
        if (!dashdash && a[0] == '-' && a[1]) return usage_err(say("unknown", "arg", a, NULL));
        if (!snap) { snap = a; continue; }
        if (np >= BKCLI_RELS) return usage_err(say("tooMany", "max", "64", NULL));
        paths[np++] = a;
    }
    if (!snap) return usage_err(say("missing", "what", "BACKUP", NULL));
    if (!np) return usage_err(say("missing", "what", "PATH", NULL));
    if (recover && (replace || to)) return usage_err(say("unknown", "arg", replace ? "--replace" : "--to", NULL));      /* it has its own folder */
    char id[BKCLI_ID_LEN];
    int session = 0;
    if (resolve(snap, id, &session)) return BKCLI_FAILED;
    if (!session) return no_session();
    static char rels[BKCLI_RELS][BKCLI_REL_MAX];
    BkCliReq q = { .verb = BKCLI_RESTORE, .flag = recover ? 2 : replace, .nrels = np };
    memcpy(q.id, id, sizeof id);
    for (int i = 0; i < np; i++) {
        if (home_rel(paths[i], rels[i], sizeof rels[i])) return fail_msg(BKCLI_USAGE, say("outsideHome", "path", paths[i], NULL));
        if (!rels[i][0] && np > 1) return usage_err(T("allAlone"));
        q.rels[i] = rels[i];
    }
    const char *suffix = TB("restoredSuffix");
    if (!bkcli_suffix_valid(suffix)) suffix = " (restored)";
    snprintf(q.suffix, sizeof q.suffix, "%s", suffix);
    if (to) {
        char real[PATH_MAX];
        if (!realpath(to, real)) return fail_line("backup.destNotAllowed", BKCLI_FAILED);
        snprintf(q.path, sizeof q.path, "%s", real);
    }
    JDoc sd;
    if (!json_out && !recover && !status_now(&sd)) {        /* said before, not only after */
        const JVal *e = dest_now(&sd, at_job, at_dest);
        if (e ? json_bool(e, "encrypted", 0) && !json_str(e, "keys") : json_bool(sd.root, "destEncrypted", 0)) fprintf(stderr, "%s\n", TB("linksNever"));
        json_free(&sd);
    }
    const char *pl = NULL;
    int c = ask(&q, &pl);
    if (c == -2) return fail_line("backup.badPath", BKCLI_USAGE);
    if (c < 0) return no_session();
    if (c) return fail_line(pl, exit_for(pl));
    if (!wait) return ok_done(T("restoreStarted"));
    return wait_restore(id);
}

static int confirm(const char *question) {
    if (!isatty(STDIN_FILENO)) return -1;
    fprintf(stderr, "%s [y/N] ", question);
    char b[16];
    if (!fgets(b, sizeof b, stdin)) return 0;
    return b[0] == 'y' || b[0] == 'Y' || b[0] == 's' || b[0] == 'S';
}

static int cmd_delete(int argc, char **argv) {
    const char *snap = NULL;
    int yes = 0;
    for (int i = 0; i < argc; i++) {
        if (!strcmp(argv[i], "--yes") || !strcmp(argv[i], "-y")) yes = 1;
        else if (argv[i][0] == '-' && argv[i][1]) return usage_err(say("unknown", "arg", argv[i], NULL));
        else if (!snap) snap = argv[i];
        else return usage_err(say("unknown", "arg", argv[i], NULL));
    }
    if (!snap) return usage_err(say("missing", "what", "BACKUP", NULL));
    char id[BKCLI_ID_LEN];
    int session = 0;
    if (resolve(snap, id, &session)) return BKCLI_FAILED;
    if (!session) return no_session();
    if (!yes) {
        char w[64];
        int c = confirm(say("deleteAsk", "id", id, "when", time_text(id_time(id), w, sizeof w), NULL));
        if (c < 0) return usage_err(T("needYes"));
        if (!c) return BKCLI_FAILED;
    }
    BkCliReq q = { .verb = BKCLI_DELETE };
    memcpy(q.id, id, sizeof id);
    const char *pl = NULL;
    int c = ask(&q, &pl);
    if (c < 0) return no_session();
    if (c) return fail_line(pl, exit_for(pl));
    /* the thread deletes it: wait until it is gone from the list */
    for (int i = 0; i < 36000; i++) {
        nap(i < 10 ? 100 : WAIT_POLL_MS);
        if (load_ids(&session) || !session) break;
        int still = 0;
        for (int k = 0; k < nids; k++) if (!strcmp(ids[k], id)) still = 1;
        if (!still) return ok_done(say("deleted", "id", id, NULL));
    }
    return fail_msg(BKCLI_FAILED, say("notDeleted", "id", id, NULL));
}

/* ---- settings ---- */

static int cmd_dest(int argc, char **argv) {
    if (argc != 1) return usage_err(argc ? say("unknown", "arg", argv[1], NULL) : say("missing", "what", "PATH", NULL));
    BkCliReq q = { .verb = BKCLI_DEST };
    if (strcmp(argv[0], "--clear")) {
        char real[PATH_MAX];
        if (realpath(argv[0], real)) snprintf(q.path, sizeof q.path, "%s", real);
        else if (argv[0][0] == '/') snprintf(q.path, sizeof q.path, "%s", argv[0]);
        else return fail_line("backup.destMissing", BKCLI_FAILED);
        if (!bkcli_abs_valid(q.path)) return fail_line("backup.badDest", BKCLI_FAILED);
    }
    const char *pl = NULL;
    int c = ask(&q, &pl);
    if (c < 0) return no_session();
    if (c) return fail_line(pl, exit_for(pl));
    return ok_done(q.path[0] ? say("destSet", "path", q.path, NULL) : T("destCleared"));
}

static int cmd_interval(int argc, char **argv) {
    if (argc != 1) return usage_err(argc ? say("unknown", "arg", argv[1], NULL) : say("missing", "what", "hourly|daily|weekly|manual", NULL));
    BkCliReq q = { .verb = BKCLI_INTERVAL };
    snprintf(q.path, sizeof q.path, "%s", argv[0]);
    if (strcmp(argv[0], "hourly") && strcmp(argv[0], "daily") && strcmp(argv[0], "weekly") && strcmp(argv[0], "manual"))
        return usage_err(say("unknown", "arg", argv[0], NULL));
    const char *pl = NULL;
    int c = ask(&q, &pl);
    if (c < 0) return no_session();
    if (c) return fail_line(pl, exit_for(pl));
    return ok_done(say("intervalSet", "interval", TB(argv[0]), NULL));
}

static int cmd_battery(int argc, char **argv) {
    if (argc != 1 || (strcmp(argv[0], "on") && strcmp(argv[0], "off"))) return usage_err(argc ? say("unknown", "arg", argv[0], NULL) : say("missing", "what", "on|off", NULL));
    BkCliReq q = { .verb = BKCLI_BATTERY, .flag = !strcmp(argv[0], "on") };
    const char *pl = NULL;
    int c = ask(&q, &pl);
    if (c < 0) return no_session();
    if (c) return fail_line(pl, exit_for(pl));
    return ok_done(T(q.flag ? "batteryOn" : "batteryOff"));
}

static int cmd_exclude(int argc, char **argv) {
    if (argc < 1) return usage_err(say("missing", "what", "add|remove|list", NULL));
    if (!strcmp(argv[0], "list")) {
        if (argc > 1) return usage_err(say("unknown", "arg", argv[1], NULL));
        JDoc d;
        BkCliReq q = { .verb = BKCLI_CONFIG };
        const char *err = NULL;
        int r = ask_json(&q, &d, &err);
        if (r > 0) return fail_line(err, r);
        Offline o;
        int n = 0;
        const char *list[64];
        if (r == 0) {
            const JVal *ex = json_get(d.root, "exclude");
            for (const JVal *e = ex && ex->type == J_ARR ? ex->kid : NULL; e && n < 64; e = e->next) if (e->type == J_STR) list[n++] = e->str;
        } else {
            offline_read(&o);
            for (int i = 0; i < o.nexcl; i++) list[n++] = o.excl[i];
        }
        if (json_out) {
            putchar('[');
            for (int i = 0; i < n; i++) { if (i) putchar(','); mcli_json_str(stdout, list[i]); }
            puts("]");
        } else {
            puts(T("excludeAlways"));
            for (int i = 0; i < n; i++) { fputs("  ", stdout); tputs_clean(list[i], stdout); putchar('\n'); }
        }
        if (r == 0) json_free(&d);
        return 0;
    }
    int add = !strcmp(argv[0], "add");
    if (!add && strcmp(argv[0], "remove")) return usage_err(say("unknown", "arg", argv[0], NULL));
    if (argc != 2) return usage_err(argc > 2 ? say("unknown", "arg", argv[2], NULL) : say("missing", "what", "PATH", NULL));
    char rel[BKCLI_REL_MAX];
    if (home_rel(argv[1], rel, sizeof rel)) return fail_msg(BKCLI_FAILED, TB("excludeOutside"));
    if (!rel[0]) return fail_msg(BKCLI_FAILED, TB("excludeHome"));
    if (strlen(rel) > BKCLI_EXCL_MAX) return fail_line("backup.badExclusion", BKCLI_FAILED);
    BkCliReq q = { .verb = add ? BKCLI_EXCL_ADD : BKCLI_EXCL_REMOVE, .nrels = 1 };
    q.rels[0] = rel;
    if (!add) {
        /* say so when it isn't there (the session only takes it out) */
        JDoc d;
        BkCliReq qc = { .verb = BKCLI_CONFIG };
        int r = ask_json(&qc, &d, NULL);
        if (r < 0) return no_session();
        int found = 0;
        const JVal *ex = r == 0 ? json_get(d.root, "exclude") : NULL;
        for (const JVal *e = ex && ex->type == J_ARR ? ex->kid : NULL; e; e = e->next) if (e->type == J_STR && !strcmp(e->str, rel)) found = 1;
        if (r == 0) json_free(&d);
        if (!found) return fail_msg(BKCLI_FAILED, say("notExcluded", "path", rel, NULL));
    }
    const char *pl = NULL;
    int c = ask(&q, &pl);
    if (c < 0) return no_session();
    if (c) return fail_line(pl, exit_for(pl));
    return ok_done(say(add ? "excluded" : "included", "path", rel, NULL));
}

/* ---- the passphrase ---- */

static struct termios saved_tio;
static int tio_fd = -1;

static void restore_tty(void) { if (tio_fd >= 0) { tcsetattr(tio_fd, TCSAFLUSH, &saved_tio); tio_fd = -1; } }
static void on_signal(int sig) {
    if (tio_fd >= 0) tcsetattr(tio_fd, TCSAFLUSH, &saved_tio);
    signal(sig, SIG_DFL);
    raise(sig);
}

/* one line into out (n bytes), without its newline: from the terminal with no echo, or stdin. Its length, or -1 */
static int read_pass(const char *prompt, int from_stdin, char *out, size_t n) {
    int fd = from_stdin ? STDIN_FILENO : open("/dev/tty", O_RDWR | O_CLOEXEC | O_NOCTTY);
    if (fd < 0) return -1;
    if (!from_stdin) {
        if (tcgetattr(fd, &saved_tio)) { close(fd); return -1; }
        struct termios t = saved_tio;
        t.c_lflag &= ~(tcflag_t)(ECHO | ECHONL);
        t.c_lflag |= ICANON;
        tio_fd = fd;
        signal(SIGINT, on_signal);
        signal(SIGTERM, on_signal);
        signal(SIGHUP, on_signal);
        signal(SIGQUIT, on_signal);
        if (tcsetattr(fd, TCSAFLUSH, &t)) { restore_tty(); close(fd); return -1; }
        if (write(fd, prompt, strlen(prompt)) < 0) { /* no prompt: still read */ }
    }
    size_t k = 0;
    int over = 0, got_nl = 0;
    for (;;) {
        char ch;
        ssize_t r = read(fd, &ch, 1);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) break;
        if (ch == '\n') { got_nl = 1; break; }
        if (k + 1 < n) out[k++] = ch; else over = 1;
    }
    (void)got_nl;
    if (!from_stdin) {
        restore_tty();
        if (write(fd, "\n", 1) < 0) { /* nothing */ }
        close(fd);
        signal(SIGINT, SIG_DFL);
        signal(SIGTERM, SIG_DFL);
        signal(SIGHUP, SIG_DFL);
        signal(SIGQUIT, SIG_DFL);
    }
    if (k && out[k - 1] == '\r') k--;
    out[k] = 0;
    if (over) { explicit_bzero(out, n); return -1; }
    return (int)k;
}

static int open_keys(const JDoc *st, const JVal *e, int recovery);
static int aim(const char *job, const char *dest, int all, int one);

static int cmd_unlock(int argc, char **argv) {
    int create = 0, from_stdin = 0, recovery = 0;
    for (int i = 0; i < argc; i++) {
        if (!strcmp(argv[i], "--recovery")) { recovery = 1; continue; }
        if (!strcmp(argv[i], "--create")) create = 1;
        else if (!strcmp(argv[i], "--passphrase-stdin")) from_stdin = 1;
        else return usage_err(say("unknown", "arg", argv[i], NULL));
    }
    JDoc d;
    if (status_now(&d)) return no_session();
    if (create && at_job[0]) { json_free(&d); return usage_err(say("unknown", "arg", "--create", NULL)); }      /* how a job's backups open is Backups' to say */
    const JVal *e = dest_now(&d, at_job, at_dest);
    if (e && json_str(e, "keys")) {
        /* (the first one, when nobody said which: the line says whose they are) */
        int r = create || from_stdin ? usage_err(T("keysTerminal")) : !at_job[0] ? aim(NULL, NULL, 0, 1) : 0;
        if (!r && !create && !from_stdin) r = open_keys(&d, e, recovery);
        json_free(&d);
        return r;
    }
    if (recovery) { json_free(&d); return fail_line("backup.keys.other-way", BKCLI_FAILED); }
    int one = e && at_job[0];
    int enc = one ? json_bool(e, "encrypted", 0) : json_bool(d.root, "destEncrypted", 0), locked = one ? json_bool(e, "locked", 0) : json_bool(d.root, "locked", 0);
    json_free(&d);
    if (one && !enc) return fail_line("backup.notEncrypted", BKCLI_FAILED);
    if (!create && enc && !locked) return ok_done(T("alreadyUnlocked"));
    static char pass[BKCLI_PASS_MAX + 2], again[BKCLI_PASS_MAX + 2];
    mlock(pass, sizeof pass);
    mlock(again, sizeof again);
    int n = read_pass(say("passPrompt", NULL), from_stdin, pass, sizeof pass);
    int rc;
    if (n <= 0) { rc = fail_line("backup.badPassphrase", BKCLI_FAILED); goto out; }
    if (create) {
        if (n < 8) { rc = fail_msg(BKCLI_FAILED, TB("encShort")); goto out; }
        if (!from_stdin) {
            int m = read_pass(say("passAgain", NULL), 0, again, sizeof again);
            if (m != n || memcmp(pass, again, (size_t)n)) { rc = fail_msg(BKCLI_FAILED, TB("encMismatch")); goto out; }
        }
    }
    BkCliReq q = { .verb = BKCLI_UNLOCK, .flag = create, .pass = pass };
    const char *pl = NULL;
    int c = ask(&q, &pl);
    explicit_bzero(&q, sizeof q);
    if (c == -2) { rc = fail_line("backup.badPassphrase", BKCLI_FAILED); goto out; }
    if (c < 0) { rc = no_session(); goto out; }
    if (c) { rc = fail_line(pl, exit_for(pl)); goto out; }
    explicit_bzero(pass, sizeof pass);
    explicit_bzero(again, sizeof again);
    /* Argon2id runs in the backup thread: its answer comes in the status */
    progress_line(T("checking"));
    for (;;) {
        nap(WAIT_POLL_MS);
        if (status_now(&d)) { progress_end(); rc = fail_msg(BKCLI_FAILED, T("sessionGone")); goto out; }
        const JVal *ue = at_job[0] ? dest_now(&d, at_job, at_dest) : d.root, *u = ue ? json_get(ue, "unlock") : NULL;
        if (u && json_bool(u, "done", 0)) {
            progress_end();
            if (json_bool(u, "ok", 0)) rc = ok_done(T(create ? "encryptionOn" : "unlocked"));
            else rc = fail_line(json_str(u, "error"), BKCLI_FAILED);
            json_free(&d);
            break;
        }
        json_free(&d);
    }
out:
    explicit_bzero(pass, sizeof pass);
    explicit_bzero(again, sizeof again);
    return rc;
}

/* ---- encrypted backups with keys ---- */

static int says(const JVal *o, const char *k, const char *v) { const char *s = o ? json_str(o, k) : NULL; return s && !strcmp(s, v); }

/* opens them, to look and restore, with what is typed on the terminal: the password, or a recovery key. st: the status; e: the destination in it */
static int open_keys(const JDoc *st, const JVal *e, int recovery) {
    const char *id = json_str(e, "keys");
    const JVal *sets = json_get(st->root, "keySets"), *set = json_get(e, "later");
    if (set && set->type != J_OBJ) set = NULL;
    for (const JVal *s = sets && sets->type == J_ARR ? sets->kid : NULL; s; s = s->next)
        if (says(s, "id", id)) {
            if (json_num(s, "open", 0) > 0) return ok_done(T("keysOpenAlready"));
            if (!set) set = s;
        }
    if (!set) return fail_msg(BKCLI_FAILED, json_bool(e, "available", 0) ? TB("keys.err.not-set") : TB("destMissing"));
    const char *proof = recovery ? "recovery" : json_str(set, "mode");
    if (!proof || (strcmp(proof, "password") && strcmp(proof, "key") && strcmp(proof, "both") && strcmp(proof, "recovery"))) return fail_line("backup.keys.newer", BKCLI_FAILED);
    /* a security key's touch is asked for by the window, which says on the screen what it is for */
    if (!strcmp(proof, "key") || !strcmp(proof, "both")) return fail_msg(BKCLI_FAILED, T("keysWindow"));
    /* the person has to be at a terminal */
    int tty = open("/dev/tty", O_RDWR | O_CLOEXEC | O_NOCTTY);
    if (tty < 0) return fail_msg(BKCLI_USAGE, T("keysTerminal"));
    close(tty);
    static char secret[BKCLI_SECRET_MAX + 2];
    mlock(secret, sizeof secret);
    if (read_pass(T(recovery ? "recoveryPrompt" : "passwordPrompt"), 0, secret, sizeof secret) <= 0) { explicit_bzero(secret, sizeof secret); return fail_line("backup.keys.wrong", BKCLI_FAILED); }
    BkCliReq q = { .verb = BKCLI_OPEN, .pass = secret };
    snprintf(q.path, sizeof q.path, "%s", proof);
    const char *pl = NULL;
    int c = ask(&q, &pl);
    explicit_bzero(secret, sizeof secret);
    if (c == -2) return fail_line("backup.keys.wrong", BKCLI_FAILED);
    if (c < 0) return no_session();
    if (c) return fail_line(pl, exit_for(pl));
    JDoc d;
    BkCliReq qs = { .verb = BKCLI_OPEN_STATE };
    if (json_parse(pl, strlen(pl), &d, NULL, 0)) return fail_line("sys.unknown", BKCLI_FAILED);
    qs.op = (int)json_num(d.root, "id", 0);
    json_free(&d);
    for (;;) {
        const char *err = NULL;
        int r = ask_json(&qs, &d, &err);
        if (r) return r < 0 ? fail_msg(BKCLI_FAILED, T("sessionGone")) : fail_line(err, r);
        int done = says(d.root, "st", "done"), bad = says(d.root, "st", "error");
        char line[64];
        const char *code = json_str(d.root, "code");
        snprintf(line, sizeof line, "backup.keys.%.38s", code && code[0] ? code : "failed");
        json_free(&d);
        if (done) return ok_done(T("keysOpen"));
        if (bad) return fail_line(!strcmp(line, "backup.keys.agent") ? "hands.refused" : line, BKCLI_FAILED);
        nap(WAIT_POLL_MS);
    }
}

/* ---- jobs ---- */

/* the status's line of a destination; job "": the first job's first. NULL: there isn't */
static const JVal *dest_now(const JDoc *st, const char *job, const char *dest) {
    const JVal *js = json_get(st->root, "jobs");
    for (const JVal *j = js && js->type == J_ARR ? js->kid : NULL; j; j = j->next) {
        if (job[0] && !says(j, "id", job)) continue;
        const JVal *ds = json_get(j, "dests");
        for (const JVal *e = ds && ds->type == J_ARR ? ds->kid : NULL; e; e = e->next) if (!dest[0] || says(e, "id", dest)) return e;
        return NULL;
    }
    return NULL;
}

/* the first job may have no name: the window's word for it */
static const char *job_name(const JVal *j) { const char *n = json_str(j, "name"); return n && n[0] ? n : TB("job.personal"); }

static int jobs_read(JDoc *cf, JDoc *st) {
    BkCliReq q = { .verb = BKCLI_JOBS }, qs = { .verb = BKCLI_STATUS };
    const char *err = NULL;
    int r = ask_json(&q, cf, &err);
    if (r) return r < 0 ? no_session() : fail_line(err, r);
    r = ask_json(&qs, st, &err);
    if (!r) return 0;
    json_free(cf);
    return r < 0 ? no_session() : fail_line(err, r);
}

static int cmd_jobs(void) {
    JDoc cf, st;
    int r = jobs_read(&cf, &st), n = 0;
    if (r) return r;
    const JVal *js = json_get(cf.root, "jobs");
    char a[64], b[64];
    if (json_out) putchar('[');
    for (const JVal *j = js && js->type == J_ARR ? js->kid : NULL; j; j = j->next, n++) {
        const char *jid = json_str(j, "id") ? json_str(j, "id") : "";
        if (json_out) {
            printf("%s{\"id\":", n ? "," : "");
            mcli_json_str(stdout, jid);
            fputs(",\"name\":", stdout);
            mcli_json_str(stdout, job_name(j));
            fputs(",\"dests\":[", stdout);
        } else {
            if (n) putchar('\n');
            tputs_clean(job_name(j), stdout);
            putchar('\n');
        }
        const JVal *ds = json_get(j, "dests");
        int k = 0;
        for (const JVal *c = ds && ds->type == J_ARR ? ds->kid : NULL; c; c = c->next, k++) {
            const char *id = json_str(c, "id") ? json_str(c, "id") : "", *path = json_str(c, "path") ? json_str(c, "path") : "", *iv = json_str(c, "interval");
            const JVal *e = id[0] ? dest_now(&st, jid, id) : NULL;
            const char *state = e ? json_str(e, "state") : NULL;
            double ok = e ? json_num(e, "lastOk", 0) : 0, next = e ? json_num(e, "next", 0) : 0;
            int only = json_bool(c, "restoreOnly", 0), keys = json_str(c, "keys") != NULL;
            if (json_out) {
                printf("%s{\"id\":", k ? "," : "");
                mcli_json_str(stdout, id);
                fputs(",\"path\":", stdout);
                mcli_json_str(stdout, path);
                fputs(",\"interval\":", stdout);
                mcli_json_str(stdout, iv ? iv : "");
                fputs(",\"state\":", stdout);
                mcli_json_str(stdout, state ? state : "");
                printf(",\"backups\":%.0f,\"lastOk\":%.0f,\"next\":%.0f,\"encrypted\":%s,\"keys\":%s,\"restoreOnly\":%s}", e ? json_num(e, "count", 0) : 0, ok, next,
                       json_bool(c, "encrypt", 0) || (e && json_bool(e, "encrypted", 0)) ? "true" : "false", keys ? "true" : "false", only ? "true" : "false");
                continue;
            }
            fputs("  ", stdout);
            tputs_clean(path, stdout);
            printf("\n      %s: %s · %s: %s\n", T("label.last"), ok > 0 ? time_text(ok, a, sizeof a) : TB("never"), T("label.next"), only ? T("job.only") : next > 0 ? time_text(next, b, sizeof b) : T("next.none"));
            char key[48];
            snprintf(key, sizeof key, "job.state.%.32s", state ? state : "idle");
            if (state && strcmp(state, "idle")) printf("      %s: %s\n", T("label.state"), !strcmp(state, "nosource") ? TB("state.nosource") : T(key));
        }
        if (json_out) fputs("]}", stdout);
        else if (!k) printf("  %s\n", T("none"));
    }
    if (json_out) puts("]");
    json_free(&cf);
    json_free(&st);
    return 0;
}

/* a name of the command line against a thing's: 3 its id or all of it, 2 the last part of a path, 1 its beginning, 0 */
static int named(const char *arg, const char *id, const char *name, int path) {
    if (!strcmp(arg, id) || !strcmp(arg, name)) return 3;
    const char *s = path ? strrchr(name, '/') : NULL;
    if (s && !strcmp(arg, s + 1)) return 2;
    if (s) name = s + 1;
    return arg[0] && !strncmp(arg, name, strlen(arg)) ? 1 : 0;
}

/* --job and --dest → at_job and at_dest, and what `now` waits for. all: every destination that makes backups. one: a verb about one destination. 0, or the exit */
static int aim(const char *job, const char *dest, int all, int one) {
    JDoc cf, st;
    int r = jobs_read(&cf, &st);
    if (r) return r;
    const JVal *js = json_get(cf.root, "jobs"), *bj = NULL, *bd = NULL;
    int best = 0, many = 0, bestj = 0, manyj = 0;
    for (const JVal *j = !all && js && js->type == J_ARR ? js->kid : NULL; j; j = j->next) {
        const char *jid = json_str(j, "id");
        if (!jid || !bkcli_at_valid(jid)) continue;
        int mj = job ? named(job, jid, job_name(j), 0) : 1;
        if (job && mj && mj >= bestj) { manyj = mj == bestj; bestj = mj; if (!dest) bj = j; }
        if (!job && !dest && !bj) bj = j;           /* nobody said: the first */
        const JVal *ds = json_get(j, "dests");
        for (const JVal *c = mj && dest && ds && ds->type == J_ARR ? ds->kid : NULL; c; c = c->next) {
            const char *id = json_str(c, "id"), *path = json_str(c, "path");
            int m = id && path && bkcli_at_valid(id) ? named(dest, id, path, 1) : 0;
            if (!m || mj * 4 + m < best) continue;      /* the better name of the job goes first, then of the destination */
            many = mj * 4 + m == best;
            best = mj * 4 + m;
            bj = j;
            bd = c;
        }
    }
    if (!all) {
        const char *lost = job && !bestj ? job : dest && !bd ? dest : NULL;
        if (lost || (dest ? many : manyj)) {
            r = fail_msg(BKCLI_FAILED, lost ? say(lost == job ? "noSuchJobNamed" : "noSuchDest", "name", lost, NULL) : say("ambiguousAt", "name", dest ? dest : job, NULL));
            goto out;
        }
        const JVal *ds = json_get(bj, "dests");
        if (!bd && one && ds && ds->type == J_ARR) bd = ds->kid;
        if (!bd && one) { r = fail_line("backup.noDestination", BKCLI_FAILED); goto out; }
        snprintf(at_job, sizeof at_job, "%.8s", json_str(bj, "id"));
        if (bd) snprintf(at_dest, sizeof at_dest, "%.8s", json_str(bd, "id") ? json_str(bd, "id") : "");
    }
    for (const JVal *j = js && js->type == J_ARR ? js->kid : NULL; j; j = j->next) {
        const char *jid = json_str(j, "id");
        const JVal *ds = json_get(j, "dests");
        if (!jid || (!all && strcmp(jid, at_job))) continue;
        for (const JVal *c = ds && ds->type == J_ARR ? ds->kid : NULL; c && nats < MAX_AT; c = c->next) {
            const char *id = json_str(c, "id"), *path = json_str(c, "path");
            if (!id || !path || json_bool(c, "restoreOnly", 0) || (!all && at_dest[0] && strcmp(id, at_dest))) continue;
            const JVal *e = dest_now(&st, jid, id), *last = e ? json_get(e, "last") : NULL;
            At *t = &ats[nats++];
            snprintf(t->job, sizeof t->job, "%.8s", jid);
            snprintf(t->dest, sizeof t->dest, "%.8s", id);
            snprintf(t->name, sizeof t->name, "%.120s, %.180s", job_name(j), path);
            t->when0 = last ? json_num(last, "when", 0) : 0;
        }
    }
out:
    json_free(&cf);
    json_free(&st);
    return r;
}

/* ---- check ---- */

/* what lord-server's check of the encrypted backups found (the status's "check"): it runs by itself after an unlock */
static int cmd_check(void) {
    for (int told = 0;;) {
        JDoc d;
        if (status_now(&d)) { progress_end(); return no_session(); }
        const JVal *k = json_get(d.root, "check");
        const char *st = k ? json_str(k, "state") : NULL;
        int enc = json_bool(d.root, "destEncrypted", 0), locked = json_bool(d.root, "locked", 0), wait = json_bool(d.root, "checking", 0);
        if (!wait && !enc) { json_free(&d); return fail_line("backup.notEncrypted", BKCLI_FAILED); }
        if (!wait && locked) { json_free(&d); return fail_line("backup.locked", BKCLI_LOCKED); }
        char a[32];
        if (st && !strcmp(st, "done")) {
            progress_end();
            int n = (int)json_num(k, "count", 0), errors = json_num(k, "errors", 0) > 0, exposed = json_num(k, "clear", 0) + json_num(k, "empty", 0) > 0;
            if (json_out) {
                printf("{\"ok\":%s", n || errors ? "false" : "true");
                static const char *const N[] = { "files", "clear", "empty", "unknown", "errors", "count", NULL };
                for (int i = 0; N[i]; i++) printf(",\"%s\":%.0f", N[i], json_num(k, N[i], 0));
                fputs(",\"backups\":[", stdout);
            } else if (!n && !errors) puts(say_app("check.ok", "count", num_text(json_num(k, "files", 0), a, sizeof a), NULL));
            else if (!n) { json_free(&d); return fail_line("backup.readFailed", BKCLI_FAILED); }
            else {
                puts(exposed ? TB("check.title") : err_text("backup.verifyFailed"));
                static const char *const N[][2] = { { "clear", "check.clear" }, { "empty", "check.empty" }, { "unknown", "check.broken" } };
                for (int i = 0; i < 3; i++)
                    if (json_num(k, N[i][0], 0) > 0) printf("  %s\n", say_app(N[i][1], "count", num_text(json_num(k, N[i][0], 0), a, sizeof a), NULL));
            }
            const JVal *l = json_get(k, "backups");
            int i = 0;
            for (const JVal *e = l && l->type == J_ARR ? l->kid : NULL; e; e = e->next, i++) {
                const char *id = json_str(e, "id");
                if (!id || !bkcli_id_valid(id)) continue;
                if (json_out) printf("%s{\"id\":\"%s\",\"clear\":%.0f,\"empty\":%.0f,\"unknown\":%.0f}", i ? "," : "", id, json_num(e, "clear", 0), json_num(e, "empty", 0), json_num(e, "unknown", 0));
                else printf("  %s  %.0f + %.0f + %.0f\n", id, json_num(e, "clear", 0), json_num(e, "empty", 0), json_num(e, "unknown", 0));
            }
            if (json_out) puts("]}");
            else if (exposed) puts(TB("check.what"));
            json_free(&d);
            return n || errors ? BKCLI_FAILED : BKCLI_OK;
        }
        if (st && !strcmp(st, "running")) progress_line(say_app("check.running", "count", num_text(json_num(k, "files", 0), a, sizeof a), NULL));
        /* unlocked and nothing to look at: no backup yet */
        if (st && !strcmp(st, "none") && !wait && ++told > 10) { json_free(&d); return fail_msg(BKCLI_FAILED, T("noBackups")); }
        json_free(&d);
        nap(WAIT_POLL_MS);
    }
}

/* ---- help ---- */

static int cmd_help(void) {
    puts(T("help.usage"));
    putchar('\n');
    static const char *const C[][2] = {
        { "status [--json]", "help.status" }, { "list [--json]", "help.list" }, { "ls BACKUP [PATH] [--json]", "help.ls" },
        { "now [--wait]", "help.now" }, { "stop", "help.stop" }, { "pause | resume", "help.pause" },
        { "restore BACKUP PATH... [--to DIR] [--replace] [--wait]", "help.restore" },
        { "restore BACKUP PATH... --recover [--wait]", "help.recover" }, { "delete BACKUP [--yes]", "help.delete" },
        { "dest PATH | dest --clear", "help.dest" }, { "interval hourly|daily|weekly|manual", "help.interval" },
        { "exclude add|remove PATH | exclude list", "help.exclude" }, { "battery on|off", "help.battery" },
        { "unlock [--create] [--passphrase-stdin]", "help.unlock" }, { "unlock [--recovery]", "help.open" }, { "lock", "help.lock" },
        { "check [--json]", "help.check" }, { "jobs [--json]", "help.jobs" }, { "now --all [--wait]", "help.nowAll" },
        { "… --job NAME, --dest NAME", "help.at" },
    };
    for (size_t i = 0; i < sizeof C / sizeof C[0]; i++) printf("  lordos-backup %s\n      %s\n", C[i][0], T(C[i][1]));
    putchar('\n');
    puts(T("help.backup"));
    puts(T("help.path"));
    puts(T("help.session"));
    puts(T("help.json"));
    puts(T("help.exit"));
    return 0;
}

int main(int argc, char **argv) {
    signal(SIGPIPE, SIG_IGN);
    char exe[PATH_MAX];
    if (realpath("/proc/self/exe", exe)) { char *s = strrchr(exe, '/'); if (s) { *s = 0; snprintf(self_dir, sizeof self_dir, "%s", exe); } }
    texts_init();
    tty_out = isatty(STDOUT_FILENO);
    const char *h = getenv("HOME");
    struct passwd *pw = getpwuid(getuid());
    if (!h || h[0] != '/') h = pw ? pw->pw_dir : "/";
    if (!realpath(h, home)) snprintf(home, sizeof home, "%s", h);
    if (argc < 2 || !strcmp(argv[1], "help") || !strcmp(argv[1], "--help") || !strcmp(argv[1], "-h")) return cmd_help();
    /* --json anywhere after the command */
    char *args[256];
    int na = 0;
    const char *job = NULL, *dest = NULL;
    int rest = 0;               /* after "--" everything is a path */
    for (int i = 2; i < argc && na < 255; i++) {
        const char **to = rest ? NULL : !strcmp(argv[i], "--job") ? &job : !strcmp(argv[i], "--dest") ? &dest : NULL;
        if (to) { if (++i >= argc || !argv[i][0]) return usage_err(say("missing", "what", "NAME", NULL)); *to = argv[i]; continue; }
        if (!strcmp(argv[i], "--")) rest = 1;
        if (!rest && !strcmp(argv[i], "--json")) json_out = 1; else args[na++] = argv[i];
    }
    args[na] = NULL;
    if (json_out) tty_out = 0;
    const char *cmd = argv[1];
    if (job || dest) {
        static const char *const one[] = { "list", "ls", "restore", "delete", "unlock", NULL }, *const any[] = { "now", "stop", "pause", "resume", "lock", NULL };
        int k = 0;
        for (int i = 0; one[i]; i++) if (!strcmp(cmd, one[i])) k = 1;
        for (int i = 0; any[i]; i++) if (!strcmp(cmd, any[i])) k = 2;
        for (int i = 0; k == 2 && i < na; i++) if (!strcmp(args[i], "--all")) k = 0;
        if (!k) return usage_err(say("unknown", "arg", job ? "--job" : "--dest", NULL));
        int r = aim(job, dest, 0, k == 1);
        if (r) return r;
    }
    if (!strcmp(cmd, "jobs")) return na ? usage_err(say("unknown", "arg", args[0], NULL)) : cmd_jobs();
    if (!strcmp(cmd, "status")) return na ? usage_err(say("unknown", "arg", args[0], NULL)) : cmd_status();
    if (!strcmp(cmd, "list")) return na ? usage_err(say("unknown", "arg", args[0], NULL)) : cmd_list();
    if (!strcmp(cmd, "ls")) {
        if (!na) return usage_err(say("missing", "what", "BACKUP", NULL));
        if (na > 2) return usage_err(say("unknown", "arg", args[2], NULL));
        return cmd_ls(args[0], na > 1 ? args[1] : "");
    }
    if (!strcmp(cmd, "now")) {
        int wait = 0, all = 0;
        for (int i = 0; i < na; i++) { if (!strcmp(args[i], "--wait")) wait = 1; else if (!strcmp(args[i], "--all")) all = 1; else return usage_err(say("unknown", "arg", args[i], NULL)); }
        if (all) { int r = aim(NULL, NULL, 1, 0); if (r) return r; }
        return all || at_job[0] ? cmd_now_many(all, wait) : cmd_now(wait);
    }
    if (!strcmp(cmd, "check")) return na ? usage_err(say("unknown", "arg", args[0], NULL)) : cmd_check();
    if (!strcmp(cmd, "stop") || !strcmp(cmd, "pause") || !strcmp(cmd, "resume") || !strcmp(cmd, "lock")) {
        if (na) return usage_err(say("unknown", "arg", args[0], NULL));
        if (!strcmp(cmd, "stop")) return cmd_stop();
        int v = !strcmp(cmd, "pause") ? BKCLI_PAUSE : !strcmp(cmd, "resume") ? BKCLI_RESUME : BKCLI_LOCK;
        const char *done = v == BKCLI_PAUSE ? "paused" : v == BKCLI_RESUME ? "resumed" : "locked";
        return cmd_simple(v, T(done));
    }
    if (!strcmp(cmd, "restore")) return cmd_restore(na, args);
    if (!strcmp(cmd, "delete")) return cmd_delete(na, args);
    if (!strcmp(cmd, "dest")) return cmd_dest(na, args);
    if (!strcmp(cmd, "interval")) return cmd_interval(na, args);
    if (!strcmp(cmd, "exclude")) return cmd_exclude(na, args);
    if (!strcmp(cmd, "battery")) return cmd_battery(na, args);
    if (!strcmp(cmd, "unlock")) return cmd_unlock(na, args);
    return usage_err(say("unknown", "arg", cmd, NULL));
}
