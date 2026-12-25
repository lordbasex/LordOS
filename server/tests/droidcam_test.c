/* droidcam_test.c — the computer's camera for Android apps, the logic (src/media/droidcamhub.c; docs/ANDROID-CAMERA.md):
 * whose a loopback is, when the writer runs, when the real camera may be open, the package's file, and the two parsers
 * of what a camera or a file says, fuzzed. Built with the sanitizers; needs no device. */
#include "../src/droid/droidagent.h"
#include "../src/media/droidcamhub.h"
#include "../src/sound/sndroid.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks, fails;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)

static void cards(void) {
    CHECK(droidcam_card("LordOS Android 1000", 1000) == DROIDCAM_OWN, "own");
    CHECK(droidcam_card("LordOS Android", 1000) == DROIDCAM_SHARED, "one-person computer's");
    /* another person's, or anything that only looks like ours: never written */
    static const char *const other[] = { "LordOS Android 1001", "LordOS Android 10000", "LordOS Android 100", "LordOS Android 01000", "LordOS Android 1000 ",
        "LordOS Android  1000", "LordOS Android1000", "LordOS Android 1000\n", "LordOS Android +1000", "LordOS Android 1000x", "LordOS Android ", NULL };
    for (int i = 0; other[i]; i++) CHECK(droidcam_card(other[i], 1000) == DROIDCAM_OTHER, "'%s' is someone else's", other[i]);
    static const char *const no[] = { "", "LordOS Studio", "OBS Virtual Camera", "lordos android 1000", " LordOS Android 1000", "Logitech Webcam C930e", NULL };
    for (int i = 0; no[i]; i++) CHECK(droidcam_card(no[i], 1000) == DROIDCAM_NOT && !droidcam_card_is_android(no[i]), "'%s' isn't Android's", no[i]);
    CHECK(droidcam_card(NULL, 1000) == DROIDCAM_NOT, "no card");
    CHECK(droidcam_card_is_android("LordOS Android 1001") && droidcam_card_is_android("LordOS Android"), "every Android device is left out of the lists");
}

/* every combination of facts: the camera is never open without all of what the person was promised */
static void states(void) {
    int n = 0;
    for (int m = 0; m < 1 << 11; m++) {
        DroidCamIn in = { .gate = m & 1, .allowed = m >> 1 & 1, .restricted = m >> 2 & 1, .device = m >> 3 & 1, .running = m >> 4 & 1, .frozen = m >> 5 & 1,
            .lent = m >> 6 & 1, .readers = m >> 7 & 1, .others = m >> 8 & 1, .agent = m >> 9 & 1, .failed = m >> 10 & 1 };
        int show = droidcam_show(&in), writer = droidcam_writer(&in), lend = droidcam_lend(&in), all = in.allowed && in.device && in.running && in.lent && in.readers &&
            !in.gate && !in.restricted && !in.frozen && !in.others && !in.agent && !in.failed;
        if ((show == DROIDCAM_SHOW_CAMERA) != all) CHECK(0, "facts %x: show %d", m, show);
        if (show == DROIDCAM_SHOW_CAMERA && (!writer || !lend)) CHECK(0, "facts %x: a camera without a writer", m);
        if (lend && (!in.allowed || in.gate || in.restricted || !writer)) CHECK(0, "facts %x: lent without the switch or the writer", m);
        if (in.gate && (writer || lend)) CHECK(0, "facts %x: a QA desktop has no writer", m);
        if (!in.allowed && !in.lent && writer) CHECK(0, "facts %x: off, and something runs", m);
        if (in.allowed && !in.gate && !in.restricted && in.device && in.running && !in.failed && (!strcmp(droidcam_why(&in), "reading")) != all) CHECK(0, "facts %x: says %s", m, droidcam_why(&in));
        n += all;
    }
    CHECK(n == 1, "one combination opens the camera (%d)", n);
    DroidCamIn off = { .device = 1, .running = 1, .lent = 1, .readers = 1 };
    CHECK(droidcam_writer(&off) && droidcam_show(&off) == DROIDCAM_SHOW_OFF && !strcmp(droidcam_why(&off), "off"), "just switched off: the card until the return, no camera");
}

/* X23, the camera and the microphone are the person's at every level: an opening an AI agent set off is never missed */
static void agents(void) {
    /* who set it off: the agent's last input anywhere, recent, or the last one Android got */
    CHECK(!droidagent_rule(0, -1, 0) && !droidagent_rule(0, 60, 0), "no agent, or long ago and the person used Android since");
    CHECK(droidagent_rule(1, 60, 0), "nobody pressed since the agent");
    CHECK(droidagent_rule(0, 3, 0), "the app opens the camera 3 s after the agent's click, the person pressed something between");
    CHECK(droidagent_rule(0, 600, 1), "the person pressed since, but nothing of Android's");
    /* the helper: v4l2loopback's queue holds one event, and its count is 0 or 1 */
    DroidCamUse u = { 0 };
    CHECK(!droidcam_use_event(&u, 0, 1) && !u.arrived, "nobody yet");
    CHECK(droidcam_use_event(&u, 1, 2) && u.arrived && u.readers == 1, "the first reader");
    u.arrived = 0;
    CHECK(!droidcam_use_event(&u, 1, 3) && !u.arrived, "the same said again");
    /* closed (4) and opened (5) before the helper looked: one event is left, count 1 as before */
    CHECK(droidcam_use_event(&u, 1, 5) && u.arrived, "a quick close and open is an opening");
    u.arrived = 0;
    CHECK(droidcam_use_event(&u, 0, 6) && !u.arrived && droidcam_use_event(&u, 1, 7) && u.arrived && u.readers == 1, "both seen in one go: still an opening");
    u.arrived = 0;
    CHECK(droidcam_use_event(&u, 2, 8) && u.arrived, "a second reader");
    u = (DroidCamUse){ .have = 1, .readers = 1, .seq = 0xffffffffu };
    CHECK(!droidcam_use_event(&u, 1, 0) && !u.arrived, "the sequence number wraps");
    u = (DroidCamUse){ 0 };
    CHECK(droidcam_use_event(&u, 1, 9) && u.arrived, "a new writer finds a reader: decided again");
    /* lord-server: the person had the camera on, the agent's click closes and opens it (the count never moves) */
    CHECK(droidcam_agent(0, 1, 1, 1, 1), "1, 0, 1 in one message: the agent's");
    CHECK(droidcam_agent(0, 1, 2, 0, 1), "a second reader: the agent's");
    CHECK(droidcam_agent(0, 0, 1, 1, 1) && !droidcam_agent(0, 0, 1, 1, 0), "a first reader: whose it is");
    CHECK(droidcam_agent(1, 1, 1, 0, 0) && droidcam_agent(1, 1, 1, 1, 0) && droidcam_agent(1, 0, 1, 1, 0), "once the agent's, until nobody reads: the person's press or a new writer doesn't change it");
    CHECK(!droidcam_agent(1, 1, 0, 0, 1) && !droidcam_agent(0, 1, 1, 0, 1), "nobody reads: over; a stream the person opened isn't the agent's later");
}

static int says_agent(void) { return 1; }
static int says_person(void) { return 0; }
/* Android's microphone, the same rule */
static void recordings(void) {
    int g = 0;
    CHECK(sndroid_step(0, 0, 0, 0, &g, 0, says_agent) == SNDROID_MUTE && g, "a recording the agent set off is muted");
    CHECK(sndroid_step(1, 0, 0, 1, &g, 1, says_person) == SNDROID_NOTHING && g, "and stays so while it lasts, whoever presses");
    CHECK(sndroid_step(1, 0, 0, 0, &g, 1, says_person) == SNDROID_MUTE && g, "unmuted by something else: muted again");
    CHECK(sndroid_step(1, 0, 1, 1, &g, 1, says_agent) == SNDROID_NOTHING && sndroid_step(1, 1, 0, 1, &g, 1, says_person) == SNDROID_UNMUTE && !g, "paused, then the person goes on: heard");
    CHECK(sndroid_step(0, 0, 0, 1, &g, 1, says_person) == SNDROID_UNMUTE && !g, "the next one is the person's: our mute doesn't stay");
    CHECK(sndroid_step(0, 0, 0, 0, &g, 1, says_person) == SNDROID_NOTHING && sndroid_step(1, 0, 0, 1, &g, 1, says_person) == SNDROID_UNMUTE && !g,
          "the sound server puts our mute back a moment after the recording began: undone then");
    CHECK(sndroid_step(1, 0, 1, 1, &g, 1, says_person) == SNDROID_NOTHING, "not while it is paused: who goes on with it isn't known yet");
    CHECK(sndroid_step(0, 0, 0, 1, &g, 0, says_person) == SNDROID_NOTHING && !g, "a mute of the person's own is never undone");
    CHECK(sndroid_step(0, 0, 1, 0, &g, 0, says_agent) == SNDROID_NOTHING && sndroid_step(1, 1, 0, 0, &g, 0, says_agent) == SNDROID_MUTE, "opened paused: asked when it begins");
}

static void conf(void) {
#define L "options v4l2loopback devices=6 video_nr=50,49,51 card_label=\"LordOS Studio,OBS Virtual Camera,LordOS Android 1000,LordOS Android 1001\" max_buffers=4\n"
#define C(t, uid) droidcam_conf(t, strlen(t), uid)
    CHECK(C("# a comment\n" L, 1000) == 1 && C(L, 1001) == 1, "in the file: a restart brings it");
    CHECK(C(L, 1002) == 2 && C(L, 100) == 2, "Android's devices, none for this account");
    CHECK(C("options v4l2loopback devices=2 card_label=\"LordOS Studio,OBS Virtual Camera\"\n", 1000) == 0, "an older file");
    CHECK(C("# " L, 1000) == 0 && C("options snd card_label=\"LordOS Android 1000\"\n", 1000) == 0, "a comment, another module");
    CHECK(C("", 1000) == 0 && droidcam_conf(NULL, 0, 1000) == 0 && C("options v4l2loopback card_label=\"LordOS Android 1000", 1000) == 1, "empty, no text, no end");
    CHECK(C("options v4l2loopback card_label=\"LordOS Android\"\n", 1002) == 1, "the one-person device");
}

static void names(void) {
    CHECK(droidcam_name_ok("Logitech Webcam C930e") && droidcam_name_ok("Cámara") && droidcam_name_ok("1234567890123456789012345678901"), "names");
    CHECK(!droidcam_name_ok("") && !droidcam_name_ok(NULL) && !droidcam_name_ok("12345678901234567890123456789012") && !droidcam_name_ok("a\nb") && !droidcam_name_ok("a\"b") &&
          !droidcam_name_ok("a\\b") && !droidcam_name_ok("a\x7f"), "not names");
}

static void fit(void) {
    int x, y, w, h;
    CHECK(!droidcam_fit(1280, 720, 1280, 720, &x, &y, &w, &h) && !x && !y && w == 1280 && h == 720, "same size");
    CHECK(!droidcam_fit(640, 480, 1280, 720, &x, &y, &w, &h) && w == 960 && h == 720 && x == 160 && !y, "4:3: bars at the sides, never stretched");
    CHECK(!droidcam_fit(720, 1280, 1280, 720, &x, &y, &w, &h) && h == 720 && w == 404 && x == 438, "portrait: %d %d %d", w, h, x);
    CHECK(droidcam_fit(0, 720, 1280, 720, &x, &y, &w, &h) && droidcam_fit(1280, -1, 1280, 720, &x, &y, &w, &h) && droidcam_fit(99999, 2, 1280, 720, &x, &y, &w, &h), "no such size");
    srand(7);
    for (int i = 0; i < 200000; i++) {
        int sw = rand() % 8300 - 50, sh = rand() % 8300 - 50;
        if (droidcam_fit(sw, sh, DROIDCAM_W, DROIDCAM_H, &x, &y, &w, &h)) continue;
        if (x < 0 || y < 0 || w < 2 || h < 2 || x + w > DROIDCAM_W || y + h > DROIDCAM_H || (w | h | x | y) & 1) { CHECK(0, "%dx%d: %d,%d %dx%d", sw, sh, x, y, w, h); break; }
    }
}

static void jpeg(void) {
    unsigned char j[64] = { 0xff, 0xd8, 0xff, 0xe0, 1, 2, 0xff, 0xd9 };
    CHECK(droidcam_jpeg(j, 8, 64) == 8 && droidcam_jpeg(j, 40, 64) == 8, "a JPEG, with zeros after it too");
    CHECK(!droidcam_jpeg(j, 7, 64) && !droidcam_jpeg(j, 3, 64) && !droidcam_jpeg(j, 0, 64) && !droidcam_jpeg(NULL, 8, 64) && !droidcam_jpeg(j, 8, 7), "cut, short, none, too long");
    j[1] = 0xd9;
    CHECK(!droidcam_jpeg(j, 8, 64), "not a start");
}

/* what a camera, a module or a file could say: nothing read past the end (exact-size buffers under ASan), sane answers */
static void fuzz(void) {
    srand(1);
    static const char *const bits[] = { "options v4l2loopback ", "card_label=\"", "LordOS Android", " 1000", ",", "\"", "\n", "#", "\xff\xd8\xff", "\xff\xd9", "\0\0\0" };
    for (int i = 0; i < 300000; i++) {
        size_t n = 0, cap = (size_t)(rand() % 200);
        unsigned char *b = malloc(cap ? cap : 1);
        while (n < cap) {
            if (rand() & 3) {
                const char *s = bits[rand() % 11];
                size_t l = strlen(s) ? strlen(s) : 3;
                if (l > cap - n) l = cap - n;
                memcpy(b + n, s, l);
                n += l;
            } else b[n++] = (unsigned char)rand();
        }
        int r = droidcam_conf((const char *)b, cap, 1000);
        size_t j = droidcam_jpeg(b, cap, 150);
        if (r < 0 || r > 2 || j > cap || j > 150 || (j && (b[0] != 0xff || b[j - 1] != 0xd9))) CHECK(0, "fuzz %d: conf %d jpeg %zu of %zu", i, r, j, cap);
        char *z = malloc(cap + 1);
        memcpy(z, b, cap);
        z[cap] = 0;
        int k = droidcam_card(z, 1000);
        if (k < DROIDCAM_NOT || k > DROIDCAM_OWN || (k == DROIDCAM_OWN && strcmp(z, "LordOS Android 1000"))) CHECK(0, "fuzz %d: card", i);
        if (droidcam_name_ok(z) && (strlen(z) > 31 || strpbrk(z, "\"\\\n"))) CHECK(0, "fuzz %d: name", i);
        free(z);
        free(b);
    }
}

int main(void) {
    cards();
    states();
    agents();
    recordings();
    conf();
    names();
    fit();
    jpeg();
    fuzz();
    printf("droidcam-test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
