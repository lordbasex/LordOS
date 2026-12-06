/* guard.c — when the cube may show and keep pictures of desktops (guard.h). */
#include "guard.h"
#include "snap.h"
#include "../sec/json.h"

#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static CubeGuardHost H;
static int host_set;
static void (*closer)(int why);
static int (*opened)(void);
static int away;                        /* the session left the monitor (lock, vt, switch, logout) */
static int killed = -1;                 /* -1: not read yet */

void cube_guard_host(const CubeGuardHost *h) {
    if (h) { H = *h; host_set = 1; }
    else { memset(&H, 0, sizeof H); host_set = 0; }
}

void cube_guard_closer(void (*close)(int why), int (*is_open)(void)) {
    closer = close;
    opened = is_open;
}

int cube_guard_kill_parse(const char *env, const char *cmdline) {
    if (env && !strcmp(env, "0")) return 1;
    for (const char *p = cmdline; p && (p = strstr(p, "lordos.cube=0")); p++) {
        char after = p[13];
        if ((p == cmdline || p[-1] == ' ' || p[-1] == '\t' || p[-1] == '\n') &&
            (after == 0 || after == ' ' || after == '\n' || after == '\t'))
            return 1;
    }
    return 0;
}

int cube_guard_killed(void) {
    if (killed < 0) {
        char cmd[4096] = "";
        int fd = open("/proc/cmdline", O_RDONLY | O_CLOEXEC);
        if (fd >= 0) {
            ssize_t n = read(fd, cmd, sizeof cmd - 1);
            cmd[n > 0 ? n : 0] = 0;
            close(fd);
        }
        killed = cube_guard_kill_parse(getenv("LORD_CUBE"), cmd);
    }
    return killed;
}

void cube_guard_reset_kill(void) { killed = -1; }

/* a host answer; a missing one is the unsafe answer */
static int ask(int (*f)(void), int unsafe) { return host_set && f ? f() != 0 : unsafe; }

void cube_guard_env(CubeEnv *e) {
    e->killed = cube_guard_killed();
    e->gpu = ask(H.gpu, 0);
    e->software = ask(H.software, 1);
    e->capture = ask(H.capture, 1);
    e->prompt = ask(H.prompt, 1);
    e->locked = away || ask(H.greeter, 1);
    e->agent = ask(H.agent, 1);
    e->display_ok = ask(H.display_ok, 0);
}

int cube_guard_snap_ok(void) {
    CubeEnv e;
    cube_guard_env(&e);
    return !e.killed && e.gpu && !e.software && !e.capture && !e.prompt && !e.locked && !e.agent;
}

static int is_open(void) { return opened && opened(); }
static void close_cube(int why) { if (closer && is_open()) closer(why); }

int cube_guard_input(int origin) {
    if (origin == CUBE_IN_PERSON) return 0;
    if (!is_open()) return 0;               /* closed: the event goes its usual way (and its usual checks) */
    close_cube(CUBE_GUARD_AGENT);
    return 1;
}

void cube_guard_session(const char *json) {
    /* leaving the monitor: lock, a text console, a user switch, logout, or the seat lost (NULL). Other messages (the
     * login screen's main display or scale, power) keep the session where it is. The message's "a" field is read
     * exactly (sec/json.c); a message that isn't JSON, or has no text "a", counts as leaving (fail closed: the cube
     * closes and its snapshots are freed, which is always safe). */
    static const char *const words[] = { "lock", "vt", "switch", "logout" };
    int leaves = 1;
    JDoc d;
    if (json && !json_parse(json, strlen(json), &d, NULL, 0)) {
        const char *a = json_str(d.root, "a");
        if (a) {
            leaves = 0;
            for (size_t i = 0; i < sizeof words / sizeof *words; i++) leaves |= !strcmp(a, words[i]);
        }
        json_free(&d);
    }
    if (!leaves) return;
    away = 1;
    close_cube(CUBE_GUARD_LOCK);
    cube_snap_free_all();
}

void cube_guard_session_back(void) { away = 0; }
int cube_guard_away(void) { return away; }

static double press_at = -1e18, last_take = -1e18;
static int takes_left;

void cube_guard_person_press(double now) {
    press_at = now;
    takes_left = CUBE_TAKES_PER_PRESS;
}

int cube_guard_take_allowed(double now) {
    if (!(now - press_at >= 0) || now - press_at > CUBE_PRESS_MS) return 0;    /* no press of the person's, or too old */
    if (takes_left <= 0 || now - last_take < CUBE_TAKE_GAP_MS) return 0;
    takes_left--;
    last_take = now;
    return 1;
}

int cube_guard_tick(void) {
    if (!is_open()) return 0;
    CubeEnv e;
    cube_guard_env(&e);
    int why = -1;
    if (e.killed || !e.gpu || e.software || !e.display_ok) why = CUBE_GUARD_GPU;
    else if (e.locked) why = CUBE_GUARD_LOCK;
    else if (e.capture) why = CUBE_GUARD_CAPTURE;
    else if (e.prompt) why = CUBE_GUARD_PROMPT;
    else if (e.agent) why = CUBE_GUARD_AGENT;
    if (why < 0) return 0;
    close_cube(why);
    return 1;
}
