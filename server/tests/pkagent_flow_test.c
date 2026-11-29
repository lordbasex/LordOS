/* pkagent_flow_test.c — the session's polkit agent (hw/pkagent.c) end to end on a private bus, against a stand-in
 * for polkitd (tests/pkagent_mock_polkit.py, started by tests/pkagent_flow_test.sh): registering through the agent's
 * socket the way lord-pkexec and the launcher's child do (hw/pkclient.c), what is refused, the prompt a request
 * draws (the action, the program, the account), that only polkitd's own connection may ask, that only a registered
 * process gets an answer, Esc and Cancel, and that a process gone is unregistered. polkit's real setuid helper is
 * never started: no password is checked here. Built with -DPKAGENT_TEST (pkagent_test_in_session). */
#include "../src/hw/pkagent.h"
#include "../src/hw/pkclient.h"
#include "../src/hw/sysbus.h"
#include "../src/keyboard.h"

#include <linux/input-event-codes.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int pass, fail;
#define CK(c) do { if (c) pass++; else { fail++; printf("FAILED line %d: %s\n", __LINE__, #c); } } while (0)

/* ---- stand-ins: no keymap, no LordOS session here ---- */
static unsigned refused_pid;
int pkagent_test_in_session(unsigned pid) { return pid != refused_pid; }
void kb_key(int code, int value, KeyInfo *k) {
    (void)value;
    memset(k, 0, sizeof *k);
    if (code == KEY_A) strcpy(k->chr, "a");
    if (code == KEY_B) strcpy(k->chr, "b");
}

static char last[4096];
static int emits;
static void on_emit(const char *kind, const char *json) {
    if (strcmp(kind, "polkit")) return;
    snprintf(last, sizeof last, "%s", json);
    emits++;
}

static long long ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static void spin(int for_ms) {
    long long end = ms() + for_ms;
    while (ms() < end) {
        struct pollfd p[16];
        int n = 0;
        p[n++] = (struct pollfd){ sysbus_fd(), (short)(POLLIN | (sysbus_wants_write() ? POLLOUT : 0)), 0 };
        n += pkagent_pollfds(p + n, 16 - n);
        if (poll(p, (nfds_t)n, 20) > 0) {
            if (p[0].revents) sysbus_dispatch();
            pkagent_dispatch(p + 1, n - 1);
        }
        pkagent_tick();
        if (sysbus_wants_write()) dbus_flush(sysbus_conn());
    }
}

/* ---- the mock's control interface ---- */
#define MOCK "org.freedesktop.PolicyKit1"
#define MOCK_PATH "/org/freedesktop/PolicyKit1/Authority"
#define MOCK_IF "org.lordos.Test.MockPolkit"

static char got[512];
static int replied;
static void on_reply(const DMsg *m, void *ctx) {
    (void)ctx;
    got[0] = 0;
    if (m && m->type == DBUS_RETURN && m->sig && !strcmp(m->sig, "s")) {
        DRd d;
        dr_init(&d, m);
        const char *s = dr_str(&d, NULL);
        if (s) snprintf(got, sizeof got, "%s", s);
    } else if (m && m->type == DBUS_ERROR) snprintf(got, sizeof got, "error");
    replied = 1;
}

static const char *mock(const char *member, const char *sig, DBuf *b) {
    replied = 0;
    got[0] = 0;
    sysbus_call(MOCK, MOCK_PATH, MOCK_IF, member, sig, b, on_reply, NULL);
    for (int i = 0; i < 200 && !replied; i++) spin(10);
    return got;
}
static const char *agents(void) { return mock("Agents", NULL, NULL); }
static const char *mlog(void) { return mock("Log", NULL, NULL); }
static const char *result(const char *cookie) {
    DBuf b; dw_init(&b); dw_str(&b, cookie);
    const char *r = mock("Result", "s", &b);
    dw_free(&b);
    return r;
}
static void begin(unsigned pid, const char *action, int stranger, const char *cookie) {
    DBuf b; dw_init(&b);
    dw_u32(&b, pid); dw_str(&b, action); dw_u32(&b, (uint32_t)getuid()); dw_bool(&b, stranger); dw_str(&b, cookie);
    mock("Begin", "usubs", &b);
    dw_free(&b);
}
static int has_pid(const char *list, unsigned pid) {
    char w[16];
    snprintf(w, sizeof w, "%u", pid);
    for (const char *p = list; (p = strstr(p, w)); p++)
        if ((p == list || p[-1] == ' ') && (p[strlen(w)] == 0 || p[strlen(w)] == ' ')) return 1;
    return 0;
}

/* a child that asks as the launcher's child would (keep: itself) or as lord-pkexec (its parent), says how it went
 * through a pipe and stays alive until killed */
static pid_t asker(int keep, int for_parent, int *answer) {
    int p[2];
    if (pipe(p)) return -1;
    pid_t c = fork();
    if (c == 0) {
        close(p[0]);
        char r = (char)('0' + pkclient_ask(for_parent ? getppid() : getpid(), keep, 3000));
        if (write(p[1], &r, 1) != 1) _exit(1);
        close(p[1]);
        for (;;) pause();
    }
    close(p[1]);
    char r = 0;
    for (int i = 0; i < 300; i++) {
        spin(10);
        struct pollfd pf = { p[0], POLLIN, 0 };
        if (poll(&pf, 1, 0) > 0) { if (read(p[0], &r, 1) != 1) r = 0; break; }
    }
    close(p[0]);
    *answer = r == '1';
    return c;
}

static void stop(pid_t c) { if (c > 0) { kill(c, SIGKILL); waitpid(c, NULL, 0); } }

static void wait_result(const char *cookie, char *out, size_t n) {
    for (int i = 0; i < 100; i++) {
        snprintf(out, n, "%s", result(cookie));
        if (strcmp(out, "pending") && strcmp(out, "none")) return;
        spin(20);
    }
}

int main(void) {
    if (!getenv("DBUS_SYSTEM_BUS_ADDRESS") || !getenv("XDG_RUNTIME_DIR")) { printf("pkagent-flow-test: run by tests/pkagent_flow_test.sh\n"); return 2; }
    CK(sysbus_start() == 0);
    pkagent_start(on_emit);
    spin(300);                                      /* the name watch: polkitd's owner */
    char r[512];

    /* the launcher's child, for itself */
    int ok = 0;
    pid_t app = asker(1, 0, &ok);
    CK(ok);
    CK(has_pid(agents(), (unsigned)app));

    /* "keep" for another process (its parent) is refused; so is a process of no LordOS session */
    pid_t bad = asker(1, 1, &ok);
    CK(!ok && !has_pid(agents(), (unsigned)getpid()));
    stop(bad);
    refused_pid = 0;
    {
        /* the session rule: the next child is refused by the stand-in for in_session */
        int p[2];
        CK(pipe(p) == 0);
        pid_t c = fork();
        if (c == 0) { close(p[1]); char x; if (read(p[0], &x, 1) != 1) _exit(1); _exit(pkclient_ask(getpid(), 1, 3000) ? 1 : 0); }
        close(p[0]);
        refused_pid = (unsigned)c;
        CK(write(p[1], "x", 1) == 1);
        close(p[1]);
        int st = -1;
        for (int i = 0; i < 300 && waitpid(c, &st, WNOHANG) == 0; i++) spin(10);
        CK(WIFEXITED(st) && WEXITSTATUS(st) == 0);
        CK(!has_pid(agents(), (unsigned)c));
        refused_pid = 0;
    }
    /* garbage on the socket */
    {
        struct sockaddr_un a = { .sun_family = AF_UNIX };
        snprintf(a.sun_path, sizeof a.sun_path, "%s/lordos-pkagent.sock", getenv("XDG_RUNTIME_DIR"));
        int s = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
        CK(s >= 0 && connect(s, (struct sockaddr *)&a, sizeof a) == 0);
        CK(send(s, "keep -5", 7, MSG_NOSIGNAL) == 7);
        char b[8] = { 0 };
        for (int i = 0; i < 20; i++) spin(10);
        CK(recv(s, b, sizeof b - 1, MSG_DONTWAIT) == 2 && !strcmp(b, "no"));
        close(s);
    }

    /* a request for the registered app: the prompt names the action, the program and the account */
    emits = 0;
    begin((unsigned)app, "org.freedesktop.udisks2.filesystem-mount-system", 0, "c1");
    for (int i = 0; i < 50 && !strstr(last, "\"id\""); i++) spin(10);
    CK(strstr(last, "\"action\":\"org.freedesktop.udisks2.filesystem-mount-system\"") != NULL);
    CK(strstr(last, "\"comm\":\"pkagent-flow-te") != NULL);
    CK(strstr(last, "\"state\":\"ask\"") != NULL);
    CK(strstr(last, "\"message\":\"Authentication is needed") != NULL);
    char acct[96];
    snprintf(acct, sizeof acct, "\"account\":\"%s\"", getenv("USER") ? getenv("USER") : "");
    CK(!getenv("USER") || strstr(last, acct) != NULL);
    CK(pkagent_blocks_injected(1) == 1);             /* while it is up: no injected key, no Hands */
    /* this computer's keys: counted, never shown; Esc cancels */
    pkagent_set_local(1);
    CK(pkagent_key(KEY_A, 1) == 1 && pkagent_key(KEY_A, 0) == 1 && pkagent_key(KEY_B, 1) == 1 && pkagent_key(KEY_B, 0) == 1);
    CK(strstr(last, "\"count\":2") != NULL && !strstr(last, "ab"));
    CK(pkagent_key(KEY_ESC, 1) == 1);
    pkagent_key(KEY_ESC, 0);
    wait_result("c1", r, sizeof r);
    CK(!strcmp(r, "error:org.freedesktop.PolicyKit1.Error.Cancelled"));
    CK(!strcmp(last, "null") && pkagent_blocks_injected(1) == 0);

    /* a process nobody registered: refused, nothing drawn */
    emits = 0;
    begin((unsigned)getpid(), "org.freedesktop.udisks2.filesystem-mount", 0, "c2");
    wait_result("c2", r, sizeof r);
    CK(!strcmp(r, "error:org.freedesktop.PolicyKit1.Error.Cancelled") && emits == 0);

    /* anyone on the bus but polkitd's own connection: refused, nothing drawn */
    begin((unsigned)app, "org.freedesktop.udisks2.filesystem-mount", 1, "c3");
    wait_result("c3", r, sizeof r);
    CK(!strcmp(r, "error:org.freedesktop.DBus.Error.AccessDenied") && emits == 0);

    /* no action id: refused */
    begin((unsigned)app, "", 0, "c4");
    wait_result("c4", r, sizeof r);
    CK(!strncmp(r, "error:", 6) && emits == 0);

    /* lord-pkexec, for its caller (this process): registered, and the prompt's Cancel answers polkitd */
    pid_t px = asker(0, 1, &ok);
    CK(ok && has_pid(agents(), (unsigned)getpid()));
    stop(px);
    begin((unsigned)getpid(), "org.freedesktop.policykit.exec", 0, "c5");
    for (int i = 0; i < 50 && !strstr(last, "policykit.exec"); i++) spin(10);
    CK(strstr(last, "\"action\":\"org.freedesktop.policykit.exec\"") != NULL);
    int id = 0;
    const char *ip = strstr(last, "\"id\":");
    if (ip) id = atoi(ip + 5);
    pkagent_cancel(id);
    wait_result("c5", r, sizeof r);
    CK(!strcmp(r, "error:org.freedesktop.PolicyKit1.Error.Cancelled"));

    /* the app is gone: unregistered at the next sweep (every 2 s at most); lord-pkexec's ends 5 s after its request */
    stop(app);
    spin(2600);
    CK(!has_pid(agents(), (unsigned)app));
    CK(strstr(mlog(), "unreg") != NULL);
    spin(5000);
    CK(!has_pid(agents(), (unsigned)getpid()));

    printf("pkagent-flow-test: %d ok, %d failed\n", pass, fail);
    return fail != 0;
}
