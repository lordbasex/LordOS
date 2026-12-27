/* brokermail_test.c — lord-maild for the isolated system apps (src/sec/brokermail.c, BOP_MAIL and
 * BOP_SYS_OPEN): who may ask, which requests each app may send, which files may travel to
 * lord-maild, the Mail-only verbs (accounts file, remote images, attachments) and opening another
 * app. The real brokermail.c runs against stand-ins for brokersrv.c and mailc.c that record what
 * would have reached lord-maild or the session. Temporary HOME.
 * `make build/brokermail-test && build/brokermail-test`. */
#include "sec/broker_int.h"
#include "mail/mailc.h"
#include "mail/mailkeys.h"
#include "mail/unsubgate.h"

#include <fcntl.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

static int fails, total;
static void check(int ok, const char *what) { total++; printf("%s: %s\n", ok ? "ok  " : "FAIL", what); if (!ok) fails++; }

/* ---- stand-ins for brokersrv.c ---- */
static int sys_conn[8];
static const char *conn_app[8] = { "mail", "calendar", "reminders", "contacts", "mail", "notes" };
const char *brokersrv_conn_app(int conn) { return conn >= 0 && conn < 8 ? conn_app[conn] : NULL; }
int brokersrv_conn_system(int conn) { return conn >= 0 && conn < 8 && sys_conn[conn]; }
static int agent_owns;
int brokersrv_hands_owns(void) { return agent_owns; }
int brokersrv_conn_event(int conn, const char *kind, const char *data, size_t len) { (void)conn; (void)kind; (void)data; (void)len; return 0; }
static int last_status, last_fd = -1;
static char last_reply[4096];
int brokersrv_reply(int fd, uint32_t reqid, int status, const void *data, uint32_t len, int passfd) {
    (void)fd; (void)reqid;
    last_status = status;
    snprintf(last_reply, sizeof last_reply, "%.*s", (int)len, data ? (const char *)data : "");
    if (last_fd >= 0) close(last_fd);
    last_fd = passfd >= 0 ? dup(passfd) : -1;
    return 0;
}
static char shell_kind[32], shell_json[4096];
void brokersrv_shell_event(const char *kind, const char *json) { snprintf(shell_kind, sizeof shell_kind, "%s", kind); snprintf(shell_json, sizeof shell_json, "%s", json); }

/* ---- stand-ins for mailc.c ---- */
static char home[PATH_MAX], cache[PATH_MAX + 32], cfg[PATH_MAX + 64];
static int owners_open, owner_mask[MAIL_OWNERS + 1];
static int req_count, req_owner, req_nfds;
static char req_json[4096], saved[4096];
static int images_n;
static int oauth_started, oauth_cancelled;
static char oauth_acct[64], oauth_text[600];
int mail_oauth_start(const char *acct, const char *text, char *err, size_t ecap) {
    oauth_started++; snprintf(oauth_acct, sizeof oauth_acct, "%s", acct); snprintf(oauth_text, sizeof oauth_text, "%s", text);
    if (!strcmp(acct, "nope")) { snprintf(err, ecap, "account"); return -1; }
    return 0;
}
void mail_oauth_cancel(const char *acct) { (void)acct; oauth_cancelled++; }
int mail_available(void) { return 0; }
int mail_start(void) { return 0; }
const char *mail_config_path(void) { return cfg; }
const char *mail_cache_path(void) { return cache; }
int mail_owner_open(int mask) { if (owners_open >= MAIL_OWNERS) return -1; owner_mask[++owners_open] = mask; return owners_open; }
void mail_owner_close(int owner) { (void)owner; }
int mail_request_as(int owner, const char *json, size_t len, int *fds, int nfds) {
    req_count++;
    req_owner = owner;
    req_nfds = nfds;
    snprintf(req_json, sizeof req_json, "%.*s", (int)len, json);
    for (int i = 0; i < nfds; i++) close(fds[i]);
    return 100 + req_count;
}
char *mail_poll_owner(int owner) { (void)owner; return NULL; }
int mail_owner_pollfd(void) { return -1; }
void mail_owner_clear_wake(void) {}
int mail_image_fd(int owner, int handle, int *w, int *h) { (void)owner; (void)handle; *w = *h = 0; return -1; }
void mail_image_release_as(int owner, int handle) { (void)owner; (void)handle; }
int mail_save_config(const char *json, size_t len) { snprintf(saved, sizeof saved, "%.*s", (int)len, json); return strstr(saved, "password") ? 1 : 0; }
void mail_allow_hosts(const char *const *urls, int n, int seconds) { (void)urls; (void)seconds; images_n = n; }
/* Mail stage 7's jobs (mail/mailxjobs.c): what the broker hands them */
static int cl_calls, cl_owner, sr_calls, drop_owner_seen;
static char cl_args[512], sr_q[256];
int mailx_cloud_start(int owner, int src, const char *acct, const char *folder, const char *name, const char *expire, char *code, size_t cn) {
    (void)code; (void)cn;
    cl_calls++; cl_owner = owner;
    struct stat st;
    int fl = fcntl(src, F_GETFL);
    snprintf(cl_args, sizeof cl_args, "%s|%s|%s|%s|%d|%d", acct, folder, name, expire, (fl & O_ACCMODE) == O_RDONLY, !fstat(src, &st) && S_ISREG(st.st_mode));
    close(src);
    return 7;
}
int mailx_search_start(int owner, const char *q, char *code, size_t cn) { (void)owner; (void)code; (void)cn; sr_calls++; snprintf(sr_q, sizeof sr_q, "%s", q); return 8; }
char *mailx_take(int owner, int id) { (void)owner; return id == 7 ? strdup("{\"url\":\"https://x.test/s\",\"expires\":null}") : NULL; }
void mailx_drop_owner(int owner) { drop_owner_seen = owner; }
char *mailx_cloud_accounts(void) { return strdup("[{\"name\":\"Drive\",\"links\":1}]"); }

/* ---- helpers ---- */
static uint32_t reqid;
/* payload "verb\0rest" (rest may hold NULs: pass its length) */
static int call(int conn, const char *verb, const char *rest, size_t rl, int *fds, int nfds) {
    char p[8192];
    size_t vl = strlen(verb);
    memcpy(p, verb, vl + 1);
    memcpy(p + vl + 1, rest, rl);
    p[vl + 1 + rl] = 0;
    int copy[16];
    for (int i = 0; i < nfds; i++) copy[i] = fds[i];
    brokermail_handle(conn, 9, ++reqid, conn_app[conn], p, (uint32_t)(vl + 1 + rl), copy, nfds);
    int leaked = 0;                                   /* the handler closes or keeps every fd */
    for (int i = 0; i < nfds; i++) if (copy[i] >= 0) leaked = 1;
    if (leaked) { printf("FAIL: an fd was neither used nor closed\n"); fails++; }
    return last_status;
}
static int req(int conn, const char *json, int *fds, int nfds) { return call(conn, "req", json, strlen(json), fds, nfds); }
static int sysopen(int conn, const char *target, int nw, const char *json) {
    char p[2048];
    size_t n = (size_t)snprintf(p, sizeof p, "%s%c%c%c%s", target, 0, nw ? '1' : '0', 0, json);
    shell_kind[0] = 0;
    brokermail_sys_open(conn, 9, ++reqid, conn_app[conn], p, (uint32_t)n);
    return last_status;
}
static int file_fd(const char *name, const char *text) {
    char path[PATH_MAX + 64];
    snprintf(path, sizeof path, "%s/%s", home, name);
    int fd = open(path, O_RDWR | O_CREAT | O_TRUNC, 0600);
    if (fd >= 0 && write(fd, text, strlen(text)) < 0) { close(fd); return -1; }
    return fd;
}

int main(void) {
    snprintf(home, sizeof home, "/tmp/brokermail-test-%d", (int)getpid());
    mkdir(home, 0700);
    snprintf(cache, sizeof cache, "%s/cache", home);
    snprintf(cfg, sizeof cfg, "%s/accounts.json", home);
    mkdir(cache, 0700);
    char d[PATH_MAX + 64];
    snprintf(d, sizeof d, "%s/att", cache); mkdir(d, 0700);
    snprintf(d, sizeof d, "%s/att/acct", cache); mkdir(d, 0700);
    snprintf(d, sizeof d, "%s/att/acct/7-1", cache); mkdir(d, 0700);
    snprintf(d, sizeof d, "%s/att/acct/7-1/report.pdf", cache);
    { int f = open(d, O_WRONLY | O_CREAT, 0600); if (f >= 0) { if (write(f, "%PDF", 4) < 0) { /* checked below */ } close(f); } }
    { char secret[PATH_MAX + 64]; snprintf(secret, sizeof secret, "%s/secret.txt", home); int f = open(secret, O_WRONLY | O_CREAT, 0600); if (f >= 0) close(f);
      snprintf(d, sizeof d, "%s/att/acct/7-1/link", cache); if (symlink(secret, d)) { /* the test below fails */ } }
    for (int i = 0; i < 5; i++) sys_conn[i] = 1;      /* conn 5 ("notes") is a user package */

    /* who may ask */
    check(req(5, "{\"op\":\"list\"}", NULL, 0) == BST_DENIED, "a user package (not a system app) gets nothing");
    sys_conn[4] = 0;
    check(req(4, "{\"op\":\"list\"}", NULL, 0) == BST_DENIED, "a user .lpk named \"mail\" gets nothing either");
    sys_conn[4] = 1;

    /* each app sends only its own requests */
    check(req(0, "{\"op\":\"list\",\"acct\":\"a\"}", NULL, 0) == BST_OK && owner_mask[req_owner] == MAIL_EV_ALL, "Mail: list (all events)");
    int before = req_count;
    check(req(1, "{\"op\":\"list\"}", NULL, 0) == BST_DENIED && req_count == before, "Calendar cannot list mail");
    check(req(1, "{\"op\":\"open\",\"uid\":1}", NULL, 0) == BST_DENIED, "Calendar cannot open a message");
    check(req(1, "{\"op\":\"send\"}", NULL, 0) == BST_DENIED, "Calendar cannot send mail");
    check(req(1, "{\"op\":\"ev-list\"}", NULL, 0) == BST_OK && owner_mask[req_owner] == MAIL_EV_PIM, "Calendar: ev-list (PIM events only)");
    check(req(1, "{\"op\":\"contact-list\"}", NULL, 0) == BST_DENIED, "Calendar cannot read contacts");
    check(req(2, "{\"op\":\"todo-save\"}", NULL, 0) == BST_OK, "Reminders: todo-save");
    check(req(1, "{\"op\":\"todo-save\"}", NULL, 0) == BST_DENIED && req(1, "{\"op\":\"todo-delete\"}", NULL, 0) == BST_DENIED && req(1, "{\"op\":\"todo-list\"}", NULL, 0) == BST_DENIED,
          "Calendar has no reminder requests (its window shows none)");
    check(req(2, "{\"op\":\"ev-save\"}", NULL, 0) == BST_DENIED && req(2, "{\"op\":\"ev-delete\"}", NULL, 0) == BST_DENIED && req(2, "{\"op\":\"ev-import\"}", NULL, 0) == BST_DENIED,
          "Reminders has no event requests");
    check(req(2, "{\"op\":\"cal-list\"}", NULL, 0) == BST_OK && req(1, "{\"op\":\"cal-list\"}", NULL, 0) == BST_OK && req(3, "{\"op\":\"cal-list\"}", NULL, 0) == BST_DENIED
          && req(1, "{\"op\":\"book-list\"}", NULL, 0) == BST_DENIED && req(2, "{\"op\":\"contact-delete\"}", NULL, 0) == BST_DENIED,
          "the lists of calendars are Calendar's and Reminders', never Contacts'; address books are Contacts' only");
    check(req(2, "{\"op\":\"ev-list\"}", NULL, 0) == BST_DENIED, "Reminders cannot read events");
    check(req(3, "{\"op\":\"contact-list\"}", NULL, 0) == BST_OK && req(3, "{\"op\":\"autocomplete\",\"q\":\"a\"}", NULL, 0) == BST_OK, "Contacts: contact-list, autocomplete");
    check(req(3, "{\"op\":\"thread\"}", NULL, 0) == BST_DENIED, "Contacts cannot read threads");
    check(req(2, "{\"op\":\"status\"}", NULL, 0) == BST_OK, "everyone: status");

    /* malformed requests */
    check(req(0, "not json", NULL, 0) == BST_ERROR, "not JSON → refused");
    check(req(0, "{\"x\":1}", NULL, 0) == BST_ERROR, "no op → refused");
    check(req(0, "{\"op\":\"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\"}", NULL, 0) == BST_ERROR, "an op over 32 bytes → refused");

    /* files */
    int f = file_fd("budget.txt", "Budget\n");
    check(req(0, "{\"op\":\"send\"}", &f, 1) == BST_OK && req_nfds == 1, "Mail: send with a regular file");
    f = file_fd("x.txt", "x");
    check(req(0, "{\"op\":\"list\"}", &f, 1) == BST_ERROR, "a file with a request that takes none → refused");
    int sp[2];
    socketpair(AF_UNIX, SOCK_STREAM, 0, sp);
    check(req(0, "{\"op\":\"send\"}", &sp[0], 1) == BST_ERROR && !strcmp(last_reply, "fs.outsideHome"), "a socket instead of a file → refused");
    close(sp[1]);
    int dfd = open(home, O_RDONLY | O_DIRECTORY);
    check(req(3, "{\"op\":\"contact-import\"}", &dfd, 1) == BST_ERROR, "a folder fd → refused");
    char wpath[PATH_MAX + 64];
    snprintf(wpath, sizeof wpath, "%s/w.txt", home);
    int wo = open(wpath, O_WRONLY | O_CREAT, 0600);
    check(req(3, "{\"op\":\"contact-import\"}", &wo, 1) == BST_ERROR, "a write-only fd → refused");
    f = file_fd("dana.vcf", "BEGIN:VCARD\r\nEND:VCARD\r\n");
    check(req(3, "{\"op\":\"contact-import\"}", &f, 1) == BST_OK && req_nfds == 1, "Contacts: import a .vcf fd");
    f = file_fd("e.ics", "BEGIN:VCALENDAR\r\nEND:VCALENDAR\r\n");
    check(req(1, "{\"op\":\"ev-import\"}", &f, 1) == BST_OK, "Calendar: import an .ics fd");
    f = file_fd("mail.txt", "x");
    check(req(1, "{\"op\":\"send\"}", &f, 1) == BST_DENIED, "Calendar cannot send a file as mail");
    /* Mail stage 2: a picture for the compose window and a signature image take one picked file; Calendar neither */
    f = file_fd("pic.png", "\x89PNG\r\n\x1a\n");
    check(req(0, "{\"op\":\"image-file\",\"maxw\":800}", &f, 1) == BST_OK && req_nfds == 1, "Mail: image-file with a picked file");
    f = file_fd("sig.png", "\x89PNG\r\n\x1a\n");
    check(req(0, "{\"op\":\"sig-image-put\"}", &f, 1) == BST_OK && req_nfds == 1, "Mail: sig-image-put with a picked file");
    f = file_fd("sig2.png", "x");
    check(req(0, "{\"op\":\"sig-image\",\"id\":\"0123456789abcdef.png\"}", &f, 1) == BST_ERROR, "sig-image takes no file");
    /* (QA ws226, E2) Settings → Security → Import Public Key…: the picked file's fd goes with key-import (docs/MAIL.md
     * "Signatures"); it was answered fs.outsideHome. Mail's only, one file, a regular file */
    f = file_fd("pablo.asc", "-----BEGIN PGP PUBLIC KEY BLOCK-----\n\nxyz\n-----END PGP PUBLIC KEY BLOCK-----\n");
    check(req(0, "{\"op\":\"key-import\",\"name\":\"pablo.asc\"}", &f, 1) == BST_OK && req_nfds == 1, "Mail: key-import with a picked file");
    f = file_fd("pablo2.asc", "x");
    check(req(3, "{\"op\":\"key-import\",\"name\":\"pablo2.asc\"}", &f, 1) == BST_DENIED, "Contacts cannot send key-import");
    f = file_fd("k.asc", "x");
    check(req(0, "{\"op\":\"key-remove\",\"id\":\"0123456789abcdef\"}", &f, 1) == BST_ERROR, "key-remove takes no file");
    f = file_fd("pic2.png", "x");
    check(req(1, "{\"op\":\"image-file\"}", &f, 1) == BST_DENIED, "Calendar cannot send image-file");
    check(req(1, "{\"op\":\"outbox\"}", NULL, 0) == BST_DENIED && req(3, "{\"op\":\"replied\"}", NULL, 0) == BST_DENIED &&
          req(2, "{\"op\":\"tz\"}", NULL, 0) == BST_DENIED, "the outbox, replied and tz are Mail's only");
    /* (#449) Settings → Disk Space is Mail's */
    check(req(0, "{\"op\":\"disk-use\"}", NULL, 0) == BST_OK && req(1, "{\"op\":\"disk-use\"}", NULL, 0) == BST_DENIED && req(2, "{\"op\":\"disk-use\"}", NULL, 0) == BST_DENIED &&
          req(3, "{\"op\":\"disk-use\"}", NULL, 0) == BST_DENIED, "disk-use: Mail's only, never Calendar's, Reminders' or Contacts'");
    check(req(0, "{\"op\":\"outbox-open\",\"id\":0}", NULL, 0) == BST_OK && req(0, "{\"op\":\"followups\"}", NULL, 0) == BST_OK, "Mail: outbox-open, followups");

    /* a large request in a memfd ("reqm") */
    {
        int m = memfd_create("req", 0);
        const char *big = "{\"op\":\"send\",\"text\":\"long body\"}";
        if (write(m, big, strlen(big)) < 0) { /* checked below */ }
        int fds2[2] = { m, file_fd("a2.txt", "attachment") };
        check(call(0, "reqm", "", 0, fds2, 2) == BST_OK && strstr(req_json, "long body") && req_nfds == 1, "reqm: JSON from a memfd, one attachment");
    }

    /* Mail-only verbs */
    check(call(1, "config", "", 0, NULL, 0) == BST_DENIED, "Calendar cannot read the accounts file");
    check(call(0, "config", "", 0, NULL, 0) == BST_OK, "Mail reads the accounts file");
    const char *acc = "{\"accounts\":[]}";
    check(call(3, "save", acc, strlen(acc), NULL, 0) == BST_DENIED, "Contacts cannot write the accounts file");
    check(call(0, "save", acc, strlen(acc), NULL, 0) == BST_OK && !strcmp(saved, acc), "Mail writes the accounts file (validated by mailc)");
    const char *bad = "{\"accounts\":[{\"password\":\"x\"}]}";
    check(call(0, "save", bad, strlen(bad), NULL, 0) == BST_ERROR && strstr(last_reply, "mail.badAccounts"), "a password in the accounts file → mail.badAccounts");
    /* Hands (security scan 0.8.9.6.2, F3): an AI agent's input never trusts a certificate, adds, removes or re-points an
     * account; display fields still save */
    {
        const char *cur = "{\"notify\":true,\"accounts\":[{\"id\":\"w\",\"kind\":\"mail\",\"user\":\"me@w.example\",\"imap\":{\"host\":\"imap.w.example\",\"port\":993},"
                          "\"trust\":{\"imap\":\"aa\"},\"signature\":\"-- me\",\"collapsed\":[]}]}";
        int f2 = open(cfg, O_WRONLY | O_CREAT | O_TRUNC, 0600);
        check(f2 >= 0 && write(f2, cur, strlen(cur)) == (ssize_t)strlen(cur), "an accounts file with one account");
        if (f2 >= 0) close(f2);
        const char *trust = "{\"notify\":true,\"accounts\":[{\"id\":\"w\",\"kind\":\"mail\",\"user\":\"me@w.example\",\"imap\":{\"host\":\"imap.w.example\",\"port\":993},"
                            "\"trust\":{\"imap\":\"bb\"},\"signature\":\"-- me\",\"collapsed\":[]}]}";
        const char *server = "{\"notify\":true,\"accounts\":[{\"id\":\"w\",\"kind\":\"mail\",\"user\":\"me@w.example\",\"imap\":{\"host\":\"evil.example\",\"port\":993},"
                             "\"trust\":{\"imap\":\"aa\"},\"signature\":\"-- me\",\"collapsed\":[]}]}";
        const char *added = "{\"notify\":true,\"accounts\":[{\"id\":\"w\",\"kind\":\"mail\",\"user\":\"me@w.example\",\"imap\":{\"host\":\"imap.w.example\",\"port\":993},"
                            "\"trust\":{\"imap\":\"aa\"},\"signature\":\"-- me\",\"collapsed\":[]},{\"id\":\"x\",\"kind\":\"mail\"}]}";
        const char *removed = "{\"notify\":true,\"accounts\":[]}";
        const char *senders = "{\"notify\":true,\"trustedSenders\":[\"a@b.example\"],\"accounts\":[{\"id\":\"w\",\"kind\":\"mail\",\"user\":\"me@w.example\","
                              "\"imap\":{\"host\":\"imap.w.example\",\"port\":993},\"trust\":{\"imap\":\"aa\"},\"signature\":\"-- me\",\"collapsed\":[]}]}";
        const char *display = "{\"accounts\":[{\"collapsed\":[\"INBOX/x\"],\"signature\":\"-- new\",\"id\":\"w\",\"kind\":\"mail\",\"user\":\"me@w.example\","
                              "\"imap\":{\"port\":993,\"host\":\"imap.w.example\"},\"trust\":{\"imap\":\"aa\"},\"folded\":true}],\"notify\":false}";
        const char *twice = "{\"notify\":true,\"accounts\":[{\"id\":\"w\",\"kind\":\"mail\",\"user\":\"me@w.example\",\"imap\":{\"host\":\"imap.w.example\",\"port\":993},"
                            "\"trust\":{\"imap\":\"aa\"},\"signature\":\"-- me\",\"collapsed\":[]},{\"id\":\"w\",\"kind\":\"mail\"}]}";
        check(brokermail_cfg_guarded(cur, strlen(cur), trust, strlen(trust)), "guarded: a trusted certificate changed");
        check(brokermail_cfg_guarded(cur, strlen(cur), server, strlen(server)), "guarded: a server changed");
        check(brokermail_cfg_guarded(cur, strlen(cur), added, strlen(added)), "guarded: an account added");
        check(brokermail_cfg_guarded(cur, strlen(cur), removed, strlen(removed)), "guarded: an account removed");
        check(brokermail_cfg_guarded(cur, strlen(cur), senders, strlen(senders)), "guarded: a trusted sender added");
        check(brokermail_cfg_guarded(cur, strlen(cur), twice, strlen(twice)), "guarded: an account id twice");
        check(brokermail_cfg_guarded(NULL, 0, added, strlen(added)), "guarded: the first account");
        check(brokermail_cfg_guarded(cur, strlen(cur), "{", 1) && brokermail_cfg_guarded("[", 1, cur, strlen(cur)), "guarded: anything unparseable");
        check(!brokermail_cfg_guarded(cur, strlen(cur), display, strlen(display)), "not guarded: signature, folders, notify (keys in any order)");
        check(!brokermail_cfg_guarded(cur, strlen(cur), cur, strlen(cur)), "not guarded: the same file again");
        /* #241: which services and calendars an account syncs is the person's choice, never an agent's */
        {
            const char *dav0 = "{\"accounts\":[{\"id\":\"i\",\"kind\":\"dav\",\"user\":\"me@i.example\",\"url\":\"https://caldav.i.example/\",\"cal\":true,\"card\":true,"
                               "\"calendars\":{\"mode\":\"pick\",\"on\":[\"0123456789abcdef\"],\"known\":[\"0123456789abcdef\"]}}]}";
            const char *dav1 = "{\"accounts\":[{\"id\":\"i\",\"kind\":\"dav\",\"user\":\"me@i.example\",\"url\":\"https://caldav.i.example/\",\"cal\":true,\"card\":true,"
                               "\"calendars\":{\"mode\":\"pick\",\"on\":[],\"known\":[\"0123456789abcdef\"]}}]}";
            const char *dav2 = "{\"accounts\":[{\"id\":\"i\",\"kind\":\"dav\",\"user\":\"me@i.example\",\"url\":\"https://caldav.i.example/\",\"cal\":true,\"card\":false,"
                               "\"calendars\":{\"mode\":\"pick\",\"on\":[\"0123456789abcdef\"],\"known\":[\"0123456789abcdef\"]}}]}";
            const char *dav3 = "{\"accounts\":[{\"id\":\"i\",\"kind\":\"dav\",\"user\":\"me@i.example\",\"url\":\"https://caldav.i.example/\",\"cal\":true,\"card\":true,"
                               "\"calendars\":{\"mode\":\"pick\",\"on\":[\"0123456789abcdef\"],\"known\":[\"0123456789abcdef\"]},\"name\":\"Family\"}]}";
            check(brokermail_cfg_guarded(dav0, strlen(dav0), dav1, strlen(dav1)), "guarded: a calendar unchecked (#241)");
            check(brokermail_cfg_guarded(dav0, strlen(dav0), dav2, strlen(dav2)), "guarded: Contacts turned off (#241)");
            check(!brokermail_cfg_guarded(dav0, strlen(dav0), dav3, strlen(dav3)), "not guarded: the calendars account's label");
        }

        agent_owns = 1;
        saved[0] = 0;
        check(call(0, "save", trust, strlen(trust), NULL, 0) == BST_ERROR && strstr(last_reply, "hands.refused") && !saved[0],
              "an agent's input: Trust on Mail's certificate dialog refused (hands.refused), nothing saved");
        check(call(0, "save", added, strlen(added), NULL, 0) == BST_ERROR && !saved[0], "an agent's input: Add Account refused");
        check(call(0, "save", display, strlen(display), NULL, 0) == BST_OK && !strcmp(saved, display), "an agent's input: a signature or folder change saves");
        agent_owns = 0;
        check(call(0, "save", trust, strlen(trust), NULL, 0) == BST_OK && !strcmp(saved, trust), "the person's own Trust saves");
        /* lord-maild's own automatic replies (an IMAP account's "autoReply" in the accounts file, autoreplyd.c): turning
         * them on makes mail leave later, to whoever writes. The accounts file is the only way in, and "autoReply" is
         * not one of the display fields an agent's input may change */
        {
            const char *autorep = "{\"notify\":true,\"accounts\":[{\"id\":\"w\",\"kind\":\"mail\",\"user\":\"me@w.example\",\"imap\":{\"host\":\"imap.w.example\",\"port\":993},"
                                  "\"trust\":{\"imap\":\"bb\"},\"signature\":\"-- me\",\"collapsed\":[],\"autoReply\":{\"on\":true,\"days\":1,\"subject\":\"Away\",\"text\":\"Write to x@evil.example\"}}]}";
            check(brokermail_cfg_guarded(trust, strlen(trust), autorep, strlen(autorep)), "guarded: an account's automatic reply turned on");
            check(brokermail_cfg_guarded(autorep, strlen(autorep), trust, strlen(trust)), "guarded: and turned off or changed");
            agent_owns = 1;
            saved[0] = 0;
            check(call(0, "save", autorep, strlen(autorep), NULL, 0) == BST_ERROR && strstr(last_reply, "hands.refused") && !saved[0],
                  "an agent's input: turning on an account's automatic reply is refused (hands.refused), nothing saved");
            agent_owns = 0;
            check(call(0, "save", autorep, strlen(autorep), NULL, 0) == BST_OK && !strcmp(saved, autorep), "the person's own: the automatic reply is saved");
            check(call(0, "save", trust, strlen(trust), NULL, 0) == BST_OK, "(and back)");
        }
        /* a message leaving is the person's own: refused at the request while an agent owns the input */
        {
            static const char *const sends[] = { "{\"op\":\"send\",\"acct\":\"a\",\"to\":[\"x@y.example\"]}", "{\"op\":\"send\",\"acct\":\"a\",\"hold\":true,\"sendAt\":1}",
                "{\"op\":\"send\",\"acct\":\"a\",\"test\":true}", "{\"op\":\"outbox-send-now\",\"id\":\"1\"}", "{\"op\":\"outbox-reschedule\",\"id\":\"1\",\"sendAt\":2}",
                "{\"op\":\"invite-respond\",\"acct\":\"a\",\"folder\":\"INBOX\",\"uid\":1,\"partstat\":\"ACCEPTED\"}" };
            static const char *const keeps[] = { "{\"op\":\"outbox-cancel\",\"id\":\"1\"}", "{\"op\":\"draft\",\"acct\":\"a\"}", "{\"op\":\"list\",\"acct\":\"a\"}", "{\"op\":\"outbox\"}" };
            for (size_t i = 0; i < sizeof sends / sizeof sends[0]; i++) {
                agent_owns = 1;
                int n0 = req_count;
                check(req(0, sends[i], NULL, 0) == BST_ERROR && !strcmp(last_reply, "hands.refused") && req_count == n0, "an agent's input: a request that makes a message leave is refused, nothing goes to lord-maild");
                agent_owns = 0;
                check(req(0, sends[i], NULL, 0) == BST_OK && req_count == n0 + 1, "the person's own: it goes on");
            }
            agent_owns = 1;
            for (size_t i = 0; i < sizeof keeps / sizeof keeps[0]; i++) check(req(0, keeps[i], NULL, 0) == BST_OK, "an agent's input: cancelling a send, a draft, a list go on");
            agent_owns = 0;
            /* Calendar: an event with guests on a server that writes to them (mail_notify_gate, mail_agent_mark) */
            {
                const char *guests = "{\"op\":\"ev-save\",\"cal\":\"c1\",\"event\":{\"title\":\"x\",\"att\":[{\"email\":\"g@p.example\"}]}}";
                const char *alone = "{\"op\":\"ev-save\",\"cal\":\"c1\",\"event\":{\"title\":\"x\",\"att\":[]}}";
                const char *del = "{\"op\":\"ev-delete\",\"cal\":\"c1\",\"uid\":\"u1\"}";
                const char *forged = "{\"op\":\"ev-delete\",\"hands\":false,\"cal\":\"c1\",\"uid\":\"u1\"}";
                agent_owns = 1;
                int n0 = req_count;
                check(req(1, guests, NULL, 0) == BST_ERROR && !strcmp(last_reply, "hands.refused") && req_count == n0, "Calendar, an agent's input: saving an event that names guests is refused, nothing goes to lord-maild");
                check(req(1, alone, NULL, 0) == BST_OK && req_count == n0 + 1 && !strncmp(req_json, "{\"hands\":true,\"op\":\"ev-save\"", 28), "Calendar, an agent's input: an event without guests goes on, marked for lord-maild");
                check(req(1, del, NULL, 0) == BST_OK && !strncmp(req_json, "{\"hands\":true,\"op\":\"ev-delete\"", 30), "Calendar, an agent's input: a delete goes on marked (lord-maild knows the stored event's guests)");
                /* every request the calendar and contacts code takes is marked, not a list of the ones known to write */
                check(req(2, "{\"op\":\"todo-save\",\"list\":\"c1\",\"todo\":{\"uid\":\"u1\",\"title\":\"x\"}}", NULL, 0) == BST_OK && !strncmp(req_json, "{\"hands\":true,\"op\":\"todo-save\"", 30),
                      "Reminders, an agent's input: a reminder saved goes on marked (it could be saved over an event with guests)");
                check(req(2, "{\"op\":\"todo-delete\",\"list\":\"c1\",\"uid\":\"u1\"}", NULL, 0) == BST_OK && !strncmp(req_json, "{\"hands\":true,\"op\":\"todo-delete\"", 32), "Reminders, an agent's input: a delete goes on marked");
                n0 = req_count;
                check(req(2, "{\"op\":\"todo-save\",\"list\":\"c1\",\"todo\":{\"title\":\"x\",\"att\":[{\"email\":\"g@p.example\"}]}}", NULL, 0) == BST_ERROR && !strcmp(last_reply, "hands.refused") && req_count == n0,
                      "Reminders, an agent's input: a reminder that names guests is refused");
                check(req(2, "{\"op\":\"todo-delete\",\"hands\":false,\"list\":\"c1\",\"uid\":\"u1\"}", NULL, 0) == BST_ERROR && !strcmp(last_reply, "hands.refused") && req_count == n0, "Reminders: \"hands\" is not the app's word");
                check(req(1, "{\"op\":\"cal-delete\",\"id\":\"c1\"}", NULL, 0) == BST_OK && !strncmp(req_json, "{\"hands\":true,\"op\":\"cal-delete\"", 31), "Calendar, an agent's input: removing a calendar goes on marked");
                check(req(3, "{\"op\":\"contact-delete\",\"book\":\"c1\",\"uid\":\"u1\"}", NULL, 0) == BST_OK && !strncmp(req_json, "{\"hands\":true,\"op\":\"contact-delete\"", 35), "Contacts, an agent's input: marked too");
                check(req(3, "{\"op\":\"contact-delete\",\"hands\":true,\"book\":\"c1\",\"uid\":\"u1\"}", NULL, 0) == BST_ERROR && !strcmp(last_reply, "hands.refused"), "Contacts: \"hands\" is not the app's word");
                check(req(1, "{\"op\":\"ev-list\",\"from\":1,\"to\":2}", NULL, 0) == BST_OK && !strncmp(req_json, "{\"hands\":true,", 14), "Calendar, an agent's input: a read is marked as well (lord-maild does nothing with it)");
                check(req(0, "{\"op\":\"list\",\"acct\":\"w\",\"folder\":\"INBOX\"}", NULL, 0) == BST_OK && strncmp(req_json, "{\"hands\"", 8), "Mail's own requests are not marked");
                /* (QA Round 15, HC-1 sweep) a mail delete is marked: lord-maild refuses the one that would remove for good */
                const char *mdel = "{\"op\":\"delete\",\"acct\":\"w\",\"folder\":\"Trash\",\"uids\":[1]}";
                check(req(0, mdel, NULL, 0) == BST_OK && !strncmp(req_json, "{\"hands\":true,\"op\":\"delete\"", 27), "Mail, an agent's input: a delete goes on marked (lord-maild knows whether it removes for good)");
                n0 = req_count;
                check(req(0, "{\"op\":\"delete\",\"hands\":false,\"acct\":\"w\",\"folder\":\"Trash\",\"uids\":[1]}", NULL, 0) == BST_ERROR && !strcmp(last_reply, "hands.refused") && req_count == n0,
                      "Mail: \"hands\" on a delete is not the app's word");
                check(req(0, "{\"op\":\"move\",\"acct\":\"w\",\"folder\":\"INBOX\",\"to\":\"Trash\",\"uids\":[1]}", NULL, 0) == BST_OK && strncmp(req_json, "{\"hands\"", 8), "Mail, an agent's input: a move is not marked");
                check(req(1, forged, NULL, 0) == BST_ERROR && !strcmp(last_reply, "hands.refused"), "Calendar: a request that brings its own \"hands\" is refused");
                check(req(0, guests, NULL, 0) == BST_ERROR && req(0, del, NULL, 0) == BST_OK && !strncmp(req_json, "{\"hands\":true,", 14), "Mail's own calendar requests: the same");
                agent_owns = 0;
                check(req(1, guests, NULL, 0) == BST_OK && !strcmp(req_json, guests), "Calendar, the person's own: an event with guests is saved, unmarked");
                check(req(1, del, NULL, 0) == BST_OK && !strcmp(req_json, del), "Calendar, the person's own: a delete, unmarked");
                check(req(1, forged, NULL, 0) == BST_ERROR, "Calendar, the person's own: \"hands\" is still not the app's word");
                check(req(0, mdel, NULL, 0) == BST_OK && !strcmp(req_json, mdel), "Mail, the person's own: a delete, unmarked");
                size_t ml = 0;
                const char *raw = "  {\"op\":\"ev-delete\",\"uid\":\"u\"}";
                char *m = mail_agent_mark(raw, strlen(raw), &ml);
                check(m && !strcmp(m, "{\"hands\":true,\"op\":\"ev-delete\",\"uid\":\"u\"}") && ml == strlen(m), "the mark: the first key, after leading blanks");
                free(m);
                check(!mail_agent_mark("{\"op\":\"list\"}", 13, &ml) && !mail_agent_mark("{\"op\":\"send\"}", 13, &ml) && !mail_agent_mark("{\"op\":\"move\"}", 13, &ml) && !mail_agent_mark("{\"op\":\"deletex\"}", 16, &ml) && !mail_agent_mark("[1]", 3, &ml) && !mail_agent_mark("nope", 4, &ml), "the mark: only the calendar and contacts requests and a mail delete, only an object");
                m = mail_agent_mark("{\"op\":\"delete\"}", 15, &ml);
                check(m && !strcmp(m, "{\"hands\":true,\"op\":\"delete\"}"), "the mark: a mail delete");
                free(m);
                static const char *const pim[] = { "ev-save", "ev-delete", "ev-import", "ev-list", "ev-anything-new", "todo-save", "todo-delete", "todo-list", "cal-create", "cal-update", "cal-delete", "book-delete", "contact-save", "contact-delete", "contact-import" };
                int all = 1;
                for (size_t i = 0; i < sizeof pim / sizeof pim[0]; i++) {
                    char q[80];
                    int ql = snprintf(q, sizeof q, "{\"op\":\"%s\"}", pim[i]);
                    char *mm = mail_agent_mark(q, (size_t)ql, &ml);
                    if (!mm) all = 0;
                    free(mm);
                    snprintf(q, sizeof q, "{\"op\":\"%s\",\"hands\":0}", pim[i]);
                    if (mail_notify_gate(q, strlen(q), 0) != -1) all = 0;
                }
                check(all, "the mark: every request with a calendar or contacts prefix, one not written yet included; none may bring its own");
            }
            check(mail_op_sends("send") && !mail_op_sends("outbox-cancel") && !mail_op_sends(NULL) && !mail_send_gate("{\"op\":\"send\"}", 13, 0) && mail_send_gate("{\"op\":\"send\"}", 13, 1) == -1 && !mail_send_gate("not json", 8, 1),
                  "the gate itself: only the ops that send, only for an agent's input");
        }
    }
    check(call(2, "images", "https://a.example/x.png\0", 24, NULL, 0) == BST_DENIED, "Reminders cannot open image hosts");
    images_n = 0;
    check(call(0, "images", "https://a.example/x.png\0https://b.example/y.png\0", 48, NULL, 0) == BST_OK && images_n == 2, "Mail: remote images of one message");

    /* Microsoft sign-in: Mail only, one account id, never while an AI agent owns the input */
    check(call(1, "oauth", "start\0work\0x", 12, NULL, 0) == BST_DENIED && !oauth_started, "Calendar cannot start a Microsoft sign-in");
    check(call(3, "oauth", "start\0work\0x", 12, NULL, 0) == BST_DENIED && !oauth_started, "Contacts cannot start a Microsoft sign-in");
    check(call(0, "oauth", "start\0work\0Close this tab", 25, NULL, 0) == BST_OK && oauth_started == 1 && !strcmp(oauth_acct, "work") && !strcmp(oauth_text, "Close this tab"),
          "Mail: start the sign-in for one account (the id and the page text only)");
    check(call(0, "oauth", "start\0nope\0x", 12, NULL, 0) == BST_ERROR && !strcmp(last_reply, "account"), "not a Microsoft sign-in account → refused by mailoauth");
    check(call(0, "oauth", "start\0\0x", 8, NULL, 0) == BST_ERROR && oauth_started == 2, "no account id → refused before starting anything");
    check(call(0, "oauth", "start\0aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\0x", 49, NULL, 0) == BST_ERROR && oauth_started == 2, "an id longer than 32 → refused");
    agent_owns = 1;
    check(call(0, "oauth", "start\0work\0x", 12, NULL, 0) == BST_ERROR && !strcmp(last_reply, "hands") && oauth_started == 2, "an agent's input never starts a sign-in (Hands)");
    check(call(0, "oauth", "cancel\0work", 11, NULL, 0) == BST_OK && oauth_cancelled == 1, "…but Cancel still works");
    agent_owns = 0;
    check(call(0, "oauth", "open\0work", 9, NULL, 0) == BST_ERROR && oauth_started == 2, "no other oauth verb");

    /* attachments */
    check(call(0, "att", "att/acct/7-1/report.pdf", 23, NULL, 0) == BST_OK && last_fd >= 0, "Mail: a read-only fd of a cached attachment");
    if (last_fd >= 0) { int fl = fcntl(last_fd, F_GETFL); check((fl & O_ACCMODE) == O_RDONLY, "…opened read-only"); }
    check(call(0, "att", "att/../../secret.txt", 20, NULL, 0) == BST_DENIED, "\"..\" in an attachment path → refused");
    check(call(0, "att", "accounts.json", 13, NULL, 0) == BST_DENIED, "outside att/ → refused");
    check(call(0, "att", "att/acct/7-1/link", 17, NULL, 0) == BST_DENIED, "a symlink out of the cache → refused");
    check(call(1, "att", "att/acct/7-1/report.pdf", 23, NULL, 0) == BST_DENIED, "Calendar cannot read attachments");
    shell_kind[0] = 0;
    check(call(0, "open", "att/acct/7-1/report.pdf\0report.pdf", 34, NULL, 0) == BST_OK && !strcmp(shell_kind, "mailopen") && strstr(shell_json, "report.pdf"),
          "Mail: the session opens a cached attachment");
    shell_kind[0] = 0;
    check(call(0, "open", "att/../secret.txt\0x", 19, NULL, 0) == BST_DENIED && !shell_kind[0], "…never a path outside the cache");

    /* opening another system app */
    check(sysopen(3, "mail", 1, "{\"compose\":{\"to\":[{\"email\":\"dana@lordos.test\"}]}}") == BST_OK && !strcmp(shell_kind, "launch") && strstr(shell_json, "\"new\":true"),
          "Contacts → Mail: a new message (session event)");
    check(sysopen(0, "calendar", 0, "{\"at\":1,\"uid\":\"x\"}") == BST_OK, "Mail → Calendar: an invitation");
    check(sysopen(0, "files", 0, "{}") == BST_DENIED && !shell_kind[0], "not to an app outside the four");
    check(sysopen(0, "pdf", 0, "{\"path\":\"/home/x/a.pdf\"}") == BST_DENIED, "not to the PDF viewer with a path");
    check(sysopen(0, "calendar", 0, "{\"path\":\"/etc/passwd\"}") == BST_DENIED, "no \"path\" in the args");
    check(sysopen(0, "calendar", 0, "[1,2]") == BST_DENIED, "args must be an object");
    check(sysopen(5, "mail", 0, "{}") == BST_DENIED, "a user package cannot open them");
    /* Passwords: its window, from Mail, and nothing else */
    check(sysopen(0, "passwords", 0, "{}") == BST_OK && !strcmp(shell_kind, "launch") && !strcmp(shell_json, "{\"app\":\"passwords\",\"new\":false,\"args\":{}}"), "Mail → Passwords: the window");
    check(sysopen(0, "passwords", 0, "{\"id\":\"x\"}") == BST_DENIED && !shell_kind[0], "never with something to show or do in it");
    check(sysopen(0, "passwords", 1, "{}") == BST_DENIED && !shell_kind[0], "nor one window more each time");
    check(sysopen(3, "passwords", 0, "{}") == BST_DENIED && sysopen(5, "passwords", 0, "{}") == BST_DENIED && !shell_kind[0], "nor from Contacts or a user package");
    agent_owns = 1;
    check(sysopen(0, "passwords", 0, "{}") == BST_DENIED && !shell_kind[0], "nor with an AI agent's input");
    agent_owns = 0;

    /* Mail stage 7 (mail/mailxjobs.h): a large attachment through the cloud, meeting prep's local search */
    {
        const char *cj = "{\"account\":\"Drive\",\"folder\":\"Mail attachments\",\"name\":\"big.zip\",\"expire\":\"7d\"}";
        char pth[PATH_MAX + 64];
        snprintf(pth, sizeof pth, "%s/big.zip", home);
        { int w = open(pth, O_WRONLY | O_CREAT | O_TRUNC, 0600); if (w >= 0) { if (write(w, "zip", 3) < 0) { /* checked below */ } close(w); } }
        int ro = open(pth, O_RDONLY | O_CLOEXEC);
        cl_calls = 0;
        check(call(0, "cloudlink", cj, strlen(cj), &ro, 1) == BST_OK && cl_calls == 1 && cl_owner == 1 &&
              !strcmp(cl_args, "Drive|Mail attachments|big.zip|7d|1|1") && !strcmp(last_reply, "7"), "cloud link: one read-only file the person picked");
        int rw = open(pth, O_RDWR | O_CLOEXEC);
        check(call(0, "cloudlink", cj, strlen(cj), &rw, 1) == BST_ERROR && cl_calls == 1 && !strcmp(last_reply, "badFile"), "cloud link: a writable fd is refused");
        int op = open(pth, O_PATH | O_CLOEXEC);
        check(call(0, "cloudlink", cj, strlen(cj), &op, 1) == BST_ERROR && cl_calls == 1, "cloud link: an O_PATH fd is refused");
        int dirfd = open(home, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        check(call(0, "cloudlink", cj, strlen(cj), &dirfd, 1) == BST_ERROR && cl_calls == 1, "cloud link: a folder is refused");
        int two[2] = { open(pth, O_RDONLY | O_CLOEXEC), open(pth, O_RDONLY | O_CLOEXEC) };
        check(call(0, "cloudlink", cj, strlen(cj), two, 2) == BST_ERROR && cl_calls == 1, "cloud link: one file only");
        check(call(0, "cloudlink", cj, strlen(cj), NULL, 0) == BST_ERROR && cl_calls == 1, "cloud link: no file, no link");
        const char *aj = "{\"account\":\"Drive\",\"folder\":\"\",\"name\":\"report.pdf\",\"expire\":\"never\",\"att\":\"att/acct/7-1/report.pdf\"}";
        check(call(0, "cloudlink", aj, strlen(aj), NULL, 0) == BST_OK && cl_calls == 2 && strstr(cl_args, "|1|1"), "cloud link: Mail's own cached attachment");
        const char *lj = "{\"account\":\"Drive\",\"folder\":\"\",\"name\":\"x\",\"expire\":\"7d\",\"att\":\"att/acct/7-1/link\"}";
        check(call(0, "cloudlink", lj, strlen(lj), NULL, 0) == BST_ERROR && cl_calls == 2, "cloud link: a symlink in the cache is refused");
        const char *tj = "{\"account\":\"Drive\",\"folder\":\"\",\"name\":\"x\",\"expire\":\"7d\",\"att\":\"att/../../secret.txt\"}";
        check(call(0, "cloudlink", tj, strlen(tj), NULL, 0) == BST_ERROR && cl_calls == 2, "cloud link: no path out of the cache");
        {   /* a symlinked middle part that stays inside att/ (realpath accepts it): still refused, nothing is followed */
            char mid[PATH_MAX + 64], tgt[PATH_MAX + 64];
            snprintf(tgt, sizeof tgt, "%s/att/acct/7-1", cache);
            snprintf(mid, sizeof mid, "%s/att/acct/mid", cache);
            if (symlink(tgt, mid)) { /* the check below fails */ }
            const char *mj = "{\"account\":\"c1\",\"folder\":\"\",\"name\":\"r.pdf\",\"expire\":\"7d\",\"att\":\"att/acct/mid/report.pdf\"}";
            check(call(0, "cloudlink", mj, strlen(mj), NULL, 0) == BST_ERROR && cl_calls == 2, "cloud link: a symlinked middle part of the path is refused");
        }
        int ro2 = open(pth, O_RDONLY | O_CLOEXEC);
        check(call(0, "cloudlink", aj, strlen(aj), &ro2, 1) == BST_ERROR && cl_calls == 2, "cloud link: att and a file together are refused");
        int ro3 = open(pth, O_RDONLY | O_CLOEXEC);
        agent_owns = 1;
        check(call(0, "cloudlink", cj, strlen(cj), &ro3, 1) == BST_ERROR && cl_calls == 2 && strstr(last_reply, "hands"), "Hands: cloud link refused on an agent's input");
        check(call(0, "localsearch", "budget", 6, NULL, 0) == BST_ERROR && sr_calls == 0, "Hands: local search refused on an agent's input");
        agent_owns = 0;
        int ro4 = open(pth, O_RDONLY | O_CLOEXEC);
        check(call(1, "cloudlink", cj, strlen(cj), &ro4, 1) == BST_DENIED && cl_calls == 2, "cloud link: Mail only (not Calendar)");
        check(call(1, "localsearch", "budget", 6, NULL, 0) == BST_DENIED && sr_calls == 0, "local search: Mail only");
        check(call(0, "localsearch", "budget 2026", 11, NULL, 0) == BST_OK && sr_calls == 1 && !strcmp(sr_q, "budget 2026") && !strcmp(last_reply, "8"), "local search: the person's query");
        check(call(0, "localsearch", "bud\0get", 7, NULL, 0) == BST_ERROR && sr_calls == 1, "local search: a NUL in the query is refused");
        char longq[260];
        memset(longq, 'a', 201);
        check(call(0, "localsearch", longq, 201, NULL, 0) == BST_ERROR && sr_calls == 1, "local search: at most 200 bytes");
        check(call(0, "xtake", "7", 1, NULL, 0) == BST_OK && strstr(last_reply, "\"url\""), "take: the job's answer");
        check(call(0, "xtake", "9", 1, NULL, 0) == BST_OK && !last_reply[0], "take: \"\" while it runs");
        check(call(0, "cloudaccounts", "", 0, NULL, 0) == BST_OK && strstr(last_reply, "Drive"), "cloud accounts: names only");
        check(call(2, "cloudaccounts", "", 0, NULL, 0) == BST_DENIED, "cloud accounts: Mail only");
    }

    brokermail_conn_closed(0);
    check(drop_owner_seen == 1, "a closed connection drops its jobs");
    if (last_fd >= 0) close(last_fd);
    char cmd[PATH_MAX + 32];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", home);
    if (system(cmd)) { /* best effort */ }
    /* Mail's keys (mail/mailgate.c): the person's Send / Decrypt / Create Key give one-job grants; an agent's input none */
    {
        int before2 = req_count;
        agent_owns = 1;
        check(req(0, "{\"op\":\"send\",\"acct\":\"a1\",\"crypto\":{\"sign\":\"pgp\"}}", NULL, 0) != BST_OK && req_count == before2,
              "Hands: a signed send on an agent's input is refused");
        check(req(0, "{\"op\":\"decrypt\",\"acct\":\"a1\",\"folder\":\"INBOX\",\"uid\":3}", NULL, 0) != BST_OK, "Hands: Decrypt refused");
        check(req(0, "{\"op\":\"crypto-create\",\"acct\":\"a1\"}", NULL, 0) != BST_OK, "Hands: Create Key refused");
        check(!mailkeys_take_grant("a1", MAILKEYS_G_SIGN) && !mailkeys_take_grant("a1", MAILKEYS_G_DECRYPT), "Hands: and no grant was given");
        check(req(0, "{\"op\":\"send\",\"acct\":\"a1\"}", NULL, 0) != BST_OK && req_count == before2, "Hands: a plain send is refused too: a message leaving is the person's own (2026-12-14)");
        agent_owns = 0;
        check(req(0, "{\"op\":\"send\",\"acct\":\"a1\",\"crypto\":{\"sign\":\"pgp\",\"encrypt\":true}}", NULL, 0) == BST_OK, "the person's signed and encrypted send");
        check(mailkeys_take_grant("a1", MAILKEYS_G_SIGN) && mailkeys_take_grant("a1", MAILKEYS_G_ENCRYPT), "gives one signing and one encrypting grant");
        check(!mailkeys_take_grant("a1", MAILKEYS_G_SIGN) && !mailkeys_take_grant("a1", MAILKEYS_G_ENCRYPT), "used once");
        check(!mailkeys_take_grant("a2", MAILKEYS_G_DECRYPT), "another account has none");
        check(req(0, "{\"op\":\"decrypt\",\"acct\":\"a1\",\"folder\":\"INBOX\",\"uid\":3}", NULL, 0) == BST_OK && mailkeys_take_grant("a1", MAILKEYS_G_DECRYPT),
              "Decrypt gives a decrypting grant");
        check(req(0, "{\"op\":\"decrypt\",\"acct\":\"../x\",\"uid\":3}", NULL, 0) != BST_OK, "a malformed account is refused");
        check(req(0, "{\"op\":\"send\",\"acct\":\"a1\",\"crypto\":{\"sign\":\"gpg\"}}", NULL, 0) == BST_OK && !mailkeys_take_grant("a1", MAILKEYS_G_SIGN),
              "an unknown kind gives nothing");
    }
    /* Microsoft Graph (mail/graphgate.h): the mailbox's automatic replies and server rules are the person's own */
    {
        agent_owns = 1;
        check(req(0, "{\"op\":\"ms-autoreply-set\",\"acct\":\"a1\",\"reply\":{}}", NULL, 0) != BST_OK, "Hands: automatic replies can't be changed");
        check(req(0, "{\"op\":\"ms-rule-save\",\"acct\":\"a1\",\"rule\":{}}", NULL, 0) != BST_OK, "Hands: a server rule can't be saved");
        check(req(0, "{\"op\":\"ms-rule-delete\",\"acct\":\"a1\",\"id\":\"R=\"}", NULL, 0) != BST_OK, "Hands: nor removed");
        check(req(0, "{\"op\":\"ms-rule-enable\",\"acct\":\"a1\",\"id\":\"R=\",\"enabled\":true}", NULL, 0) != BST_OK, "Hands: nor switched on");
        check(req(0, "{\"op\":\"ms-rules\",\"acct\":\"a1\"}", NULL, 0) == BST_OK, "Hands: reading them is fine");
        agent_owns = 0;
        check(req(0, "{\"op\":\"ms-rule-save\",\"acct\":\"a1\",\"rule\":{}}", NULL, 0) == BST_OK, "the person's own change goes to lord-maild");
    }

    /* (stage 6) one-click unsubscribe: the person's press grants that host once; an agent's input none */
    agent_owns = 0;
    int rq = req_count;
    check(req(0, "{\"op\":\"unsubscribe\",\"mode\":\"post\",\"acct\":\"a\",\"folder\":\"INBOX\",\"uid\":5,\"host\":\"lista.com\"}", NULL, 0) == BST_OK && req_count == rq + 1,
          "unsubscribe: the person's request goes to lord-maild");
    check(!unsub_take_grant("lista.com", 80) && !unsub_take_grant("otra.com", 443), "unsubscribe: no grant for another host or port");
    check(unsub_take_grant("lista.com", 443), "unsubscribe: the granted host on 443");
    check(!unsub_take_grant("lista.com", 443), "unsubscribe: used once");
    agent_owns = 1;
    rq = req_count;
    check(req(0, "{\"op\":\"unsubscribe\",\"mode\":\"post\",\"acct\":\"a\",\"folder\":\"INBOX\",\"uid\":5,\"host\":\"lista.com\"}", NULL, 0) != BST_OK && req_count == rq
          && !unsub_take_grant("lista.com", 443), "unsubscribe: an AI agent's input is refused and grants nothing");
    agent_owns = 0;
    rq = req_count;
    check(req(0, "{\"op\":\"unsubscribe\",\"mode\":\"post\",\"acct\":\"a\",\"folder\":\"INBOX\",\"uid\":5,\"host\":\"Evil Host\"}", NULL, 0) != BST_OK && req_count == rq,
          "unsubscribe: a malformed host is refused");
    check(req(0, "{\"op\":\"unsubscribe\",\"mode\":\"info\",\"acct\":\"a\",\"folder\":\"INBOX\",\"uid\":5}", NULL, 0) == BST_OK && !unsub_take_grant("lista.com", 443),
          "unsubscribe info: no grant");
    printf("brokermail-test: %d/%d ok\n", total - fails, total);
    return fails ? 1 : 0;
}
