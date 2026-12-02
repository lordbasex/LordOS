/* logind.c — a standalone session's card and input through systemd-logind (see logind.h).
 *
 * Without lord-sessiond (startlordos --standalone, a developer's lord-server, an SDDM/GDM session entry), lord-server
 * used to open /dev/dri/card* and /dev/input/event* itself: that needs root, or the person in the `input` group,
 * where any program of theirs can read every key typed, in any session. It asks logind instead, as KWin, Mutter and
 * wlroots do (org.freedesktop.login1.Session):
 *
 *   GetSessionByPID(our pid) → TakeControl(false) → TakeDevice(major, minor) for the card and each event node,
 *   each answered with an fd (logind opened it as root; the card already DRM master).
 *   PauseDevice(major, minor, type): another console is coming (or a device went away). The card's "pause" leaves
 *   the screen (detach) and answers PauseDeviceComplete; logind revokes the input (EVIOCREVOKE) and drops DRM master.
 *   ResumeDevice(major, minor, fd): back on our console, with fresh fds; once the card's is there the session
 *   shows again (attach), and inputs resumed after it are added.
 *   Ctrl+Alt+Fn: Seat.SwitchTo(n) on our seat; logind keeps the console in graphics mode and switches it.
 *
 * Everything is asynchronous on the system bus connection (hw/sysbus.c): nothing here waits in the main loop. fds
 * come only in replies to our own calls and in ResumeDevice from logind's own unique name on our session's path
 * (sysbus_signal_fds); every other signal's fds are dropped. */
#include "logind.h"
#include "sysbus.h"

#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

#define LOGIN1      "org.freedesktop.login1"
#define LOGIN1_PATH "/org/freedesktop/login1"
#define LOGIN1_MGR  "org.freedesktop.login1.Manager"
#define LOGIN1_SESS "org.freedesktop.login1.Session"
#define LOGIN1_SEAT "org.freedesktop.login1.Seat"
#define MAX_INPUT   64                  /* /dev/input/event0..63, as input_open looks at */

typedef struct { dev_t dev; int fd; int asked; } Dev;

static struct {
    const LogindHost *host;
    int started, failed, controlling, shown;
    char owner[128];                    /* logind's unique name */
    char session[256];                  /* our session's object path */
    char card_path[64];
    Dev card;
    Dev in[MAX_INPUT];
    int nin, asking;                    /* TakeDevice calls on their way */
} L = { .card = { .fd = -1 } };

int logind_active(void) { return L.started && !L.failed; }

static void fail(const char *why) {
    if (L.failed) return;
    L.failed = 1;
    fprintf(stderr, "logind: %s\n", why);
    if (L.host && L.host->failed) L.host->failed(why);
}

static Dev *dev_of(uint32_t major_, uint32_t minor_) {
    dev_t d = makedev(major_, minor_);
    if (L.card.dev == d) return &L.card;
    for (int i = 0; i < L.nin; i++) if (L.in[i].dev == d) return &L.in[i];
    return NULL;
}

static uint32_t session_call(const char *member, const char *sig, const DBuf *b, SbReply cb, void *ctx) {
    return sysbus_call(L.owner[0] ? L.owner : LOGIN1, L.session, LOGIN1_SESS, member, sig, b, cb, ctx);
}

/* The card's fd is there and the session is on the screen: show it, with every input fd we hold now. */
static void try_attach(void) {
    if (L.shown || L.card.fd < 0 || L.asking) return;
    int fds[1 + MAX_INPUT], n = 0;
    fds[n++] = L.card.fd;
    L.card.fd = -1;                     /* the host owns it now */
    for (int i = 0; i < L.nin; i++)
        if (L.in[i].fd >= 0) { fds[n++] = L.in[i].fd; L.in[i].fd = -1; }
    L.shown = 1;
    fprintf(stderr, "logind: on the screen (the card and %d input device(s) from logind)\n", n - 1);
    L.host->attach(fds, n);
}

static void got_device(const DMsg *m, void *ctx) {
    Dev *d = ctx;
    L.asking--;
    int ok = m && m->type == DBUS_RETURN && m->sig && !strcmp(m->sig, "hb") && m->n_fds == 1;
    int inactive = 0;
    if (ok) {
        DRd r;
        dr_init(&r, m);
        uint32_t idx = dr_u32(&r);
        inactive = dr_bool(&r);
        ok = !r.err && idx == 0;
    }
    if (!ok) {
        if (d == &L.card) { fail(m && m->error ? m->error : "no card from logind"); return; }
        d->asked = 0;                   /* a node that isn't a device for us (or gone): left out */
    } else {
        int fd = fcntl(m->fds[0], F_DUPFD_CLOEXEC, 3);     /* the message's own is closed after this */
        if (fd >= 0) fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
        if (d->fd >= 0) close(d->fd);
        d->fd = inactive ? (close(fd), -1) : fd;           /* inactive: ResumeDevice brings it */
        if (d != &L.card && L.shown && d->fd >= 0) {        /* a device taken after we were shown */
            int f = d->fd;
            d->fd = -1;
            L.host->add_inputs(&f, 1);
        }
    }
    if (!L.asking) try_attach();
}

static void take(Dev *d) {
    DBuf b;
    dw_init(&b);
    dw_u32(&b, major(d->dev));
    dw_u32(&b, minor(d->dev));
    if (session_call("TakeDevice", "uu", &b, got_device, d)) { d->asked = 1; L.asking++; }
    dw_free(&b);
}

/* Every event node we haven't taken yet (at start, and after coming back: keyboards plugged in meanwhile). */
static void take_inputs(void) {
    for (int i = 0; i < MAX_INPUT; i++) {
        char p[32];
        snprintf(p, sizeof p, "/dev/input/event%d", i);
        struct stat st;
        if (stat(p, &st) || !S_ISCHR(st.st_mode)) continue;
        Dev *d = dev_of(major(st.st_rdev), minor(st.st_rdev));
        if (!d) {
            if (L.nin == MAX_INPUT) break;
            d = &L.in[L.nin++];
            memset(d, 0, sizeof *d);
            d->dev = st.st_rdev;
            d->fd = -1;
        }
        if (!d->asked) take(d);
    }
}

static void got_control(const DMsg *m, void *ctx) {
    (void)ctx;
    if (!m || m->type != DBUS_RETURN) { fail(m && m->error ? m->error : "TakeControl failed (another compositor controls this session?)"); return; }
    L.controlling = 1;
    take(&L.card);
    if (!L.card.asked) { fail("could not ask for the card"); return; }
    take_inputs();
}

static void got_session(const DMsg *m, void *ctx) {
    (void)ctx;
    const char *p = NULL;
    if (m && m->type == DBUS_RETURN && m->sig && !strcmp(m->sig, "o")) {
        DRd r;
        dr_init(&r, m);
        p = dr_str(&r, NULL);
        if (r.err) p = NULL;
    }
    if (!p || strlen(p) >= sizeof L.session) { fail(m && m->error ? m->error : "this process is in no logind session"); return; }
    snprintf(L.session, sizeof L.session, "%s", p);
    fprintf(stderr, "logind: session %s\n", L.session);
    char rule[512];
    snprintf(rule, sizeof rule, "type='signal',sender='" LOGIN1 "',interface='" LOGIN1_SESS "',path='%s'", L.session);
    sysbus_add_match(rule);
    sysbus_signal_fds(L.owner, L.session, "ResumeDevice");
    DBuf b;
    dw_init(&b);
    dw_bool(&b, 0);                     /* not forced: never take a session another compositor controls */
    if (!session_call("TakeControl", "b", &b, got_control, NULL)) fail("could not ask for control");
    dw_free(&b);
}

static void pause_complete(uint32_t ma, uint32_t mi) {
    DBuf b;
    dw_init(&b);
    dw_u32(&b, ma);
    dw_u32(&b, mi);
    session_call("PauseDeviceComplete", "uu", &b, NULL, NULL);
    dw_free(&b);
    dbus_flush(sysbus_conn());
}

static void on_signal(const DMsg *m) {
    if (!L.session[0] || !m->path || strcmp(m->path, L.session) || !m->iface || strcmp(m->iface, LOGIN1_SESS)) return;
    if (!m->sender || !L.owner[0] || strcmp(m->sender, L.owner)) return;     /* only logind itself */
    if (!strcmp(m->member, "PauseDevice") && m->sig && !strcmp(m->sig, "uus")) {
        DRd r;
        dr_init(&r, m);
        uint32_t ma = dr_u32(&r), mi = dr_u32(&r);
        const char *type = dr_str(&r, NULL);
        if (r.err) return;
        Dev *d = dev_of(ma, mi);
        if (d == &L.card && L.shown) {
            fprintf(stderr, "logind: the card is paused (%s): leaving the screen\n", type);
            L.shown = 0;
            L.host->detach();           /* closes the card's and the inputs' fds */
        } else if (d && d != &L.card && !strcmp(type, "gone")) {
            d->asked = 0;               /* unplugged: taken again if it comes back */
        }
        if (d && d->fd >= 0) { close(d->fd); d->fd = -1; }
        if (!strcmp(type, "pause")) pause_complete(ma, mi);
        return;
    }
    if (!strcmp(m->member, "ResumeDevice") && m->sig && !strcmp(m->sig, "uuh")) {
        DRd r;
        dr_init(&r, m);
        uint32_t ma = dr_u32(&r), mi = dr_u32(&r), idx = dr_u32(&r);
        if (r.err || idx != 0 || m->n_fds != 1) return;
        Dev *d = dev_of(ma, mi);
        if (!d) return;
        int fd = fcntl(m->fds[0], F_DUPFD_CLOEXEC, 3);
        if (fd < 0) return;
        fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
        if (d->fd >= 0) close(d->fd);
        if (d != &L.card && L.shown) { L.host->add_inputs(&fd, 1); return; }   /* resumed after the card */
        d->fd = fd;
        if (d == &L.card) {
            fprintf(stderr, "logind: the card is back\n");
            take_inputs();              /* keyboards plugged in while away */
            try_attach();
        }
        return;
    }
}

static void on_owner(const char *name, const char *owner) {
    (void)name;
    snprintf(L.owner, sizeof L.owner, "%s", owner ? owner : "");
    if (L.session[0]) sysbus_signal_fds(L.owner, L.session, "ResumeDevice");
    if (!L.owner[0] && L.started && !L.session[0]) fail("logind is not running");
    if (L.owner[0] && L.started && !L.session[0] && !L.failed) {
        DBuf b;
        dw_init(&b);
        dw_u32(&b, (uint32_t)getpid());
        if (!sysbus_call(L.owner, LOGIN1_PATH, LOGIN1_MGR, "GetSessionByPID", "u", &b, got_session, NULL)) fail("could not ask for the session");
        dw_free(&b);
    }
}

int logind_start(const char *card, const LogindHost *host) {
    if (!sysbus_up() || !card || !host) return -1;
    struct stat st;
    if (stat(card, &st) || !S_ISCHR(st.st_mode)) { fprintf(stderr, "logind: %s is not a device\n", card); return -1; }
    L.host = host;
    snprintf(L.card_path, sizeof L.card_path, "%s", card);
    L.card.dev = st.st_rdev;
    L.card.fd = -1;
    L.started = 1;
    sysbus_on_signal(on_signal);
    sysbus_watch_name(LOGIN1, on_owner);   /* GetSessionByPID goes once logind's unique name is known */
    return 0;
}

void logind_switch_to(int vt) {
    if (!logind_active() || !L.owner[0] || vt < 1 || vt > 63) return;
    DBuf b;
    dw_init(&b);
    dw_u32(&b, (uint32_t)vt);
    /* "self": the seat of the calling session (systemd 243 and later) */
    sysbus_call(L.owner, LOGIN1_PATH "/seat/self", LOGIN1_SEAT, "SwitchTo", "u", &b, NULL, NULL);
    dw_free(&b);
    dbus_flush(sysbus_conn());
}
