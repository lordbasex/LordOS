/* mic_source_test.c — which microphone a recording opens (snd_mic_source, sound/snd.c) and the level meter's stream, on the
 * real sound client and the real recording client (media/maudio.c) against a pretend sound server (pulse_fake.h) in a
 * folder of its own: the computer's sound server is never spoken to.
 *
 *   ./mic_source_test */
#include "../src/sec/capgate.h"
#include "../src/sound/snd.h"
#include "../src/media/media_int.h"
#include "pulse_fake.h"

#include <signal.h>
#include <sys/wait.h>
#include <time.h>

static int fails, checks, own_mic;
#define CHECK(c, what) do { checks++; if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, what); fails++; } } while (0)

/* what the two clients ask of the rest of lord-server */
void pwguard_own_mic(int on) { own_mic = on; }
static char sock_path[96];
int media_pulse_fd(void) {
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    snprintf(a.sun_path, sizeof a.sun_path, "%s", sock_path);
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd >= 0 && connect(fd, (struct sockaddr *)&a, sizeof a)) { close(fd); fd = -1; }
    return fd;
}

static double peak;
static int peak_source;
static void on_event(const char *type, const char *json) {
    const char *s = strstr(json, "\"source\":"), *l = strstr(json, "\"level\":");
    if (!strcmp(type, "peak") && s && l) { peak_source = atoi(s + 9); peak = atof(l + 8); }
}

static int to_fake, from_fake;
static char seen[16384];
static MAudio *rec;
/* both clients served for ms; what the server says is kept in seen */
static void turn(int ms) {
    struct timespec a, b;
    clock_gettime(CLOCK_MONOTONIC, &a);
    do {
        struct pollfd p[3] = { { snd_fd(), POLLIN, 0 }, { from_fake, POLLIN, 0 }, { -1, 0, 0 } };
        if (rec) p[2].fd = maudio_pollfd(rec, &p[2].events);
        poll(p, 3, 10);
        if (p[0].revents) snd_dispatch();
        snd_events(on_event);
        if (rec) maudio_service(rec);
        if (p[1].revents) {
            size_t n = strlen(seen);
            ssize_t r = read(from_fake, seen + n, sizeof seen - 1 - n);
            if (r > 0) seen[n + (size_t)r] = 0;
        }
        clock_gettime(CLOCK_MONOTONIC, &b);
    } while ((b.tv_sec - a.tv_sec) * 1000 + (b.tv_nsec - a.tv_nsec) / 1000000 < ms);
}
static void order(const char *l) { if (write(to_fake, l, strlen(l)) < 0) perror("order"); turn(80); }
static int count(const char *w) { int n = 0; for (const char *p = seen; (p = strstr(p, w)); p++) n++; return n; }

/* a recording as lord.media makes it: the source checked, then the stream; what the server was asked for */
static const char *records(const char *source) {
    static char what[128];
    int ring;
    seen[0] = 0;
    rec = maudio_open(1, "Test", "Camera video", snd_mic_source(source), &ring);
    turn(150);
    maudio_close(rec);
    rec = NULL;
    turn(60);
    const char *l = strstr(seen, "record ");
    what[0] = 0;
    if (l) sscanf(l, "record %*u %127s", what);
    CHECK(count("record ") == 1, "one stream for a recording");
    return what;
}

int main(void) {
    char dir[64];
    snprintf(dir, sizeof dir, "/tmp/lord-mic.XXXXXX");
    if (!mkdtemp(dir)) return 1;
    snprintf(sock_path, sizeof sock_path, "%s/native", dir);
    /* the only sound server this process can find is the pretend one */
    char env[128];
    snprintf(env, sizeof env, "unix:%s", sock_path);
    setenv("PULSE_SERVER", env, 1);
    setenv("XDG_RUNTIME_DIR", dir, 1);
    setenv("HOME", dir, 1);

    CHECK(!strcmp(snd_mic_source("alsa_input.usb"), "") && !strcmp(snd_mic_source(NULL), "") && !strcmp(snd_mic_source(""), ""), "not connected: the default");

    int in[2], out[2];
    if (pipe(in) || pipe(out)) return 1;
    pid_t pid = fork();
    if (!pid) { close(in[1]); close(out[0]); FILE *f = fdopen(out[1], "w"); _exit(f ? fake_run(sock_path, in[0], f) : 1); }
    close(in[0]); close(out[1]);
    to_fake = in[1]; from_fake = out[0];
    while (!strstr(seen, "ready")) { ssize_t r = read(from_fake, seen, sizeof seen - 1); if (r <= 0) return 1; seen[r] = 0; }
    CHECK(snd_start() == 0, "connected to the pretend server");
    turn(300);

    /* the rule */
    CHECK(!strcmp(snd_mic_source("alsa_input.usb"), "alsa_input.usb"), "a microphone that is there");
    CHECK(!strcmp(snd_mic_source("alsa_output.speakers.monitor"), ""), "a monitor: the default");
    CHECK(!strcmp(snd_mic_source("alsa_output.speakers"), "") && !strcmp(snd_mic_source("@DEFAULT_MONITOR@"), "") && !strcmp(snd_mic_source("@DEFAULT_SOURCE@"), ""),
          "an output, or a name the server itself would understand: the default");
    CHECK(!strcmp(snd_mic_source("alsa_input.usb "), "") && !strcmp(snd_mic_source("alsa_input"), "") && !strcmp(snd_mic_source("12"), ""), "nothing like a name");
    CHECK(snd_index_is_input(12) && !snd_index_is_input(13) && !snd_index_is_input(99) && !snd_index_is_input(0xffffffffu), "the same by index");

    /* and what reaches the server */
    CHECK(!strcmp(records("alsa_input.usb"), "alsa_input.usb"), "the chosen microphone is the one opened");
    CHECK(!strcmp(records(""), "default"), "none chosen: the system's");
    CHECK(!strcmp(records("alsa_output.speakers.monitor"), "default"), "never what the computer plays");
    order("unplug alsa_input.usb\n");
    CHECK(!strcmp(records("alsa_input.usb"), "default"), "unplugged: the system's");
    order("plug alsa_input.usb\n");
    CHECK(!strcmp(records("alsa_input.usb"), "alsa_input.usb"), "plugged back in: the chosen one again");

    /* the level meter: one stream, closed, and the capture indicator with it */
    seen[0] = 0;
    CHECK(snd_meter(12) == 0, "the meter");
    turn(100);
    CHECK(strstr(seen, " #12") && own_mic == 1, "it listens to that microphone and the indicator says so");
    order("level 0.5\n");
    CHECK(peak_source == 12 && peak > 0.49 && peak < 0.51, "its level");
    snd_meter(11);
    turn(100);
    CHECK(count("record ") == 2 && count("close ") == 1 && own_mic == 1, "another one: the first is closed");
    snd_meter(0xffffffffu);
    turn(100);
    CHECK(count("close ") == 2 && own_mic == 0, "off: nothing listens");
    /* off and on again before a slow server answers: one stream stays, and off closes it */
    order("hold\n");
    seen[0] = 0;
    snd_meter(12); snd_meter(0xffffffffu); snd_meter(12);
    turn(80);
    order("release\n");
    turn(100);
    CHECK(count("record ") == 2 && count("close ") == 1, "asked for twice: only one stream is kept");
    snd_meter(0xffffffffu);
    turn(100);
    CHECK(count("close ") == 2 && own_mic == 0, "and it is closed");
    CHECK(snd_meter(99) != 0, "a microphone that isn't there");

    /* a QA desktop hears nothing (sec/capgate.h) */
    capgate_close();
    seen[0] = 0;
    int ring;
    CHECK(snd_meter(12) != 0 && !maudio_open(1, "Test", "x", snd_mic_source("alsa_input.usb"), &ring), "the gate closed: refused");
    turn(80);
    CHECK(count("record ") == 0, "and nothing was asked for");

    snd_stop();
    close(to_fake);
    waitpid(pid, NULL, 0);
    unlink(sock_path);
    rmdir(dir);
    if (fails) { printf("mic-source-test: %d of %d failed\n", fails, checks); return 1; }
    printf("mic-source-test: OK (%d checks)\n", checks);
    return 0;
}
