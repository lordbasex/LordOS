/* portal_away_test.c — the session's lock, console and monitor code (src/remote/mirror.c) with the real portal and the real
 * sharing API (src/remote/share.c): when may a program ask for the screen again? lord-sessiond is played over the session's own socket, as root's (the only part made
 * up: who is at the other end). The harness is portal_cast_test.c's. */
#define PORTAL_REAL_ID          /* its main and its stand-ins for the identity aren't built */
#include "portal_cast_test.c"
#include "../src/remote/mirror.h"
#include "../src/remote/proto.h"
#include "../src/remote/share.h"
#include <sys/stat.h>

/* every program is an app LordOS can tell, already allowed */
int castperm_tell(int pid, int pidfd, const char *scope, char *out, size_t n) { (void)pid; (void)pidfd; snprintf(out, n, "%s", scope); return 1; }
int castperm_get(const char *who) { (void)who; return CASTPERM_ALLOW; }
int castperm_set(const char *who, int state) { (void)who; (void)state; return 0; }
int castperm_any_no(void) { return 0; }
int castperm_ready(void) { return 1; }
int castperm_whole(const char *who) { (void)who; return 0; }
int castperm_sweep(void) { return 0; }
int castperm_denied(const char *who, int sure, int pid, char *out, size_t n) { (void)who; (void)sure; (void)pid; if (n) out[0] = 0; return 0; }

static int ended;
void cast_end_all(void) { ended++; portal_cast_tokens_drop(); }     /* cast.c's says each share is lost too */
int __real_getsockopt(int fd, int level, int name, void *v, socklen_t *n);
int __wrap_getsockopt(int fd, int level, int name, void *v, socklen_t *n) {
    int r = __real_getsockopt(fd, level, name, v, n);
    if (!r && level == SOL_SOCKET && name == SO_PEERCRED) ((struct ucred *)v)->uid = 0;
    return r;
}

static int seat = -1;
static void settle(void) {
    struct pollfd p[16];
    for (int i = 0; i < 6; i++) {
        int n = mirror_pollfds(p, 16);
        if (poll(p, (nfds_t)n, 20) > 0) mirror_dispatch(p, n);
    }
}
static void say(int type, int fd) {             /* lord-sessiond's message, with an fd (the card) or without */
    unsigned char m[6] = { fd >= 0 ? 2 : 1, 0, 0, 0, (unsigned char)type, 1 };
    struct iovec v = { m, fd >= 0 ? 6 : 5 };
    union { char b[CMSG_SPACE(sizeof(int))]; struct cmsghdr a; } c = { 0 };
    struct msghdr h = { .msg_iov = &v, .msg_iovlen = 1 };
    if (fd >= 0) {
        h.msg_control = c.b;
        h.msg_controllen = sizeof c.b;
        struct cmsghdr *k = CMSG_FIRSTHDR(&h);
        k->cmsg_level = SOL_SOCKET;
        k->cmsg_type = SCM_RIGHTS;
        k->cmsg_len = CMSG_LEN(sizeof(int));
        memcpy(CMSG_DATA(k), &fd, sizeof fd);
    }
    CHECK(sendmsg(seat, &h, 0) == (ssize_t)v.iov_len);
    settle();
}
/* the sharing API, as a package's own program talks to it: what a start would be answered now (0, it wouldn't be refused),
 * and the last word it was told */
static int api = -1, api_end;
static int person(void) { return 1; }
static void api_event(const char *json) { (void)json; }
static int api_say(int type, const void *d, size_t n) {
    unsigned char m[32] = { (unsigned char)(1 + n), 0, 0, 0, (unsigned char)type }, in[256];
    memcpy(m + 5, d, n);
    if (type && write(api, m, 5 + n) != (ssize_t)(5 + n)) return -1;
    int state = -1;
    for (int k = 0; k < 4; k++) {
        struct pollfd p[16];
        int c = share_pollfds(p, 16);
        if (poll(p, (nfds_t)c, 10) > 0) share_dispatch(p, c);
        ssize_t r = recv(api, in, sizeof in, MSG_DONTWAIT);
        for (ssize_t at = 0; r > 0 && at + 6 <= r; at += 4 + in[at] + (in[at + 1] << 8)) {
            if (in[at + 4] == SHARE_STATE) state = in[at + 5];
            if (in[at + 4] == SHARE_END || in[at + 4] == SHARE_REFUSED) api_end = in[at + 5];
        }
    }
    return state;
}
static int api_now(void) { return api_say(SHARE_QUERY, "", 0); }

static int shown, hidden;
static void on_display(const int *fds, int n, int flags) { (void)flags; shown++; for (int i = 0; i < n; i++) close(fds[i]); }
static void on_undisplay(void) { hidden++; }

/* 1 the chooser, 0 refused at once */
static int asks(const char *tok, const char *restore) {
    char s[400];
    emits_cast = 0;
    cast_start(tok, restore, s);
    Got *g = last_response();
    int up = emits_cast == 1 && !g;
    CHECK(up || (emits_cast == 0 && g && g->code == 2));
    session_close(s);
    emits_shot = 0;
    shot_call("Screenshot");
    CHECK((emits_shot == 1) == up);             /* a screenshot goes the same way */
    if (up) portal_shot_chosen(json_id(), NULL, NULL, NULL);
    portal_cast_chosen(0, NULL, 0);
    return up;
}

int main(void) {
    privbus_start("portal-away-test");
    char dir[] = "/tmp/portal-away-XXXXXX", p[128], s[400], t[64];
    if (!mkdtemp(dir)) return 2;
    setenv("HOME", dir, 1);
    setenv("XDG_RUNTIME_DIR", dir, 1);
    CHECK(portal_start() == 0);
    int fd = dbus_connect_session();
    CHECK(fd >= 0 && dbus_open(&app, fd, 2000) == 0);
    add_match();
    MirrorInput in = { .display = on_display, .undisplay = on_undisplay };
    CHECK(mirror_start(64, 64, &in) == 0);
    ShareHost host = { .person = person, .event = api_event };
    CHECK(share_start(&host) == 0 && (api = share_companion("org.example.api", 0)) >= 0);
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    snprintf(a.sun_path, sizeof a.sun_path, "%s/lordos/remote.sock", dir);
    seat = socket(AF_UNIX, SOCK_STREAM, 0);
    CHECK(connect(seat, (struct sockaddr *)&a, sizeof a) == 0);
    settle();
    say(RP_SEAT, -1);
    CHECK(mirror_has_seat());
    int card = open("/dev/null", O_RDONLY);
    say(RP_DISPLAY, card);
    CHECK(shown == 1 && asks("a1", NULL) && api_now() == 0);

    /* Ctrl+Alt+F1 is this desktop's own console, and another one may not come: only asked for, the monitor stays */
    fake_app = "flatpak:org.example.Vt";
    shared("a2", s, t);
    CHECK(strlen(t) == 32);
    session_close(s);
    ended = 0;
    static const unsigned char start[8] = { SW_F_VIDEO, 1, 60, 0, 0xd0, 7, 0, 0 };
    api_end = 0;
    api_say(SHARE_START, start, sizeof start);                  /* its question is up */
    CHECK(share_holder() && !api_end);
    mirror_session("{\"a\":\"vt\",\"n\":1}");
    settle();
    CHECK(ended == 1 && !portal_session_away() && !hidden);     /* what was shared ended, and its token with it */
    CHECK(asks("a3", t));
    CHECK(api_now() == 0 && api_end == SW_LOCKED && !share_holder());          /* so did the API's, and it may ask again */
    /* with a chooser on screen: one that doesn't come leaves it there to be answered, one that comes refuses it */
    const CastSource mon = { .kind = CAST_SRC_MONITOR, .display = 51 };
    for (int comes = 0; comes < 2; comes++) for (int shot = 0; shot < 2; shot++) {
        s[0] = 0;
        emits_cast = emits_shot = 0;
        if (shot) shot_call("Screenshot"); else cast_start("a9", NULL, s);
        CHECK(emits_cast + emits_shot == 1);
        int id = json_id(), was = begun, had = captured;
        ngot = 0;
        mirror_session("{\"a\":\"vt\",\"n\":2}");
        pump(100);
        CHECK(!last_response());                                /* only asked for */
        if (comes) {
            say(RP_UNDISPLAY, -1);
            pump(100);
            Got *g = last_response();
            CHECK(g && g->code == 2);
        }
        if (shot) portal_shot_chosen(id, &mon, NULL, "/home/x/a.png"); else portal_cast_chosen(id, &mon, 1);
        CHECK(shot ? captured == had + !comes : begun == was + !comes);
        if (shot && !comes) portal_shot_saved(id, 0, NULL);
        if (comes) say(RP_DISPLAY, card);
        if (s[0]) session_close(s);
        pump(100);
    }
    hidden = 0;
    /* it does come: the monitor goes, and comes back with the person */
    mirror_session("{\"a\":\"vt\",\"n\":2}");
    say(RP_UNDISPLAY, -1);
    CHECK(hidden == 1 && portal_session_away() && !asks("a4", NULL) && api_now() == SW_AWAY);
    say(RP_DISPLAY, card);
    CHECK(!portal_session_away() && asks("a5", NULL) && api_now() == 0);

    /* a lock and a user switch: from the very moment they are asked for */
    static const char *const words[] = { "{\"a\":\"lock\",\"dark\":true}", "{\"a\":\"switch\"}" };
    for (int i = 0; i < 2; i++) {
        fake_app = i ? "flatpak:org.example.Switch" : "flatpak:org.example.Lock";
        mirror_session(words[i]);
        CHECK(portal_session_away() && !asks("a6", NULL) && api_now() == (i ? SW_AWAY : SW_LOCKED));
        say(RP_UNDISPLAY, -1);
        CHECK(!asks("a7", NULL) && api_now() == (i ? SW_AWAY : SW_LOCKED));
        say(RP_DISPLAY, card);
        CHECK(asks("a8", NULL) && api_now() == 0);
    }
    mirror_session("{\"a\":\"power\",\"p\":\"reboot\"}");       /* another request of the session's */
    CHECK(!portal_session_away());

    /* lord-sessiond goes: nobody says who is at the screen */
    close(seat);
    settle();
    CHECK(!mirror_has_seat() && portal_session_away() && api_now() == SW_AWAY);
    close(api);
    share_stop();
    mirror_stop();
    snprintf(p, sizeof p, "%s/lordos", dir);
    rmdir(p);
    rmdir(dir);
    printf("portal-away-test: %s (%d checks)\n", fails ? "FAILED" : "ok", passes + fails);
    return fails != 0;
}
