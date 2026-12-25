/* speaksave_test.c — saving speech as a sound file (tts/speak.c speak_save): lord-say writes to a hidden file made beforehand, and it gets
 * its name on fsasync.c's worker when lord-say ends well. lord-say is a script here, beside a copy of this program (speak.c looks for it
 * where the program is). */
#include "fsasync.h"
#include "fsops.h"
#include "tts/speak.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static char dir[100], p[400];
static const char *in(const char *n) { snprintf(p, sizeof p, "%s/%s", dir, n); return p; }
static int put(const char *n, const char *t, int mode) {
    FILE *f = fopen(in(n), "w");
    if (!f) return -1;
    fputs(t, f);
    return fclose(f) || chmod(p, (mode_t)mode);
}
static int holds(const char *n, const char *t) {
    char b[100] = "";
    FILE *f = fopen(in(n), "r");
    if (!f) return 0;
    b[fread(b, 1, sizeof b - 1, f)] = 0;
    fclose(f);
    return !strcmp(b, t);
}
static FsaMade got;
static void made(void *ud, FsaResult *r) { (void)ud; if (r->made) { got = *r->made; *r->made = (FsaMade){ .fd = -1, .dirfd = -1 }; } }
static void none(void *ud, int req, const char *json) { (void)ud; (void)req; (void)json; }
static void make(const char *n) {
    char err[200];
    got = (FsaMade){ .fd = -1, .dirfd = -1 };
    CHECK(fsasync_submit_make(in(n), FSO_PART_OVER, 0, made, NULL, err, sizeof err) > 0);
    for (int i = 0; i < 500 && got.fd < 0; i++) { struct pollfd q = { fsasync_fd(), POLLIN, 0 }; poll(&q, 1, 10); fsasync_dispatch(none, NULL); }
}
static int hidden(void) { char cmd[300]; snprintf(cmd, sizeof cmd, "ls -A '%s' | grep -q '^\\.lordos-'", dir); return !system(cmd); }
/* until it ends: how, and whether the file had its name by then */
static int ended(void) { int x = -1; for (int i = 0; i < 1000 && speak_state(&x); i++) { usleep(5000); fsasync_dispatch(none, NULL); } return x; }

int main(int argc, char **argv) {
    if (argc < 2) {
        snprintf(dir, sizeof dir, "/tmp/speaksave-%d", (int)getpid());
        char cmd[1200];
        snprintf(cmd, sizeof cmd, "mkdir -p '%s' && cp /proc/%d/exe '%s/t' && '%s/t' '%s'; r=$?; rm -rf '%s'; exit $r", dir, (int)getpid(), dir, dir, dir, dir);
        int r = system(cmd);
        return r ? 1 : 0;
    }
    snprintf(dir, sizeof dir, "%s", argv[1]);
    fsops_init(dir, "nobody");
    CHECK(!put("lord-tts", "#!/bin/sh\n", 0755) && !put("lord-say", "#!/bin/sh\nread -r t\ncase $t in bad*) exit 3;; slow*) sleep 5;; esac\nprintf 'wav %s' \"$t\"\n", 0755));

    make("a.wav");
    CHECK(got.fd > 0 && !speak_save("hello", 5, "en", &got) && got.fd == -1 && speak_saving());
    CHECK(ended() == 0 && holds("a.wav", "wav hello") && !hidden() && !speak_saving());
    make("a.wav");                                              /* over the one there, as the dialog asked */
    CHECK(!speak_save("again", 5, "en", &got) && ended() == 0 && holds("a.wav", "wav again"));
    make("b.wav");                                              /* lord-say failed: nothing stays */
    CHECK(!speak_save("bad", 3, "en", &got) && ended() == 3);
    fsasync_finish(3000);
    CHECK(access(in("b.wav"), F_OK) && !hidden());
    make("a.wav");                                              /* stopped halfway: what was there stays */
    CHECK(!speak_save("slow", 4, "en", &got));
    speak_stop();
    fsasync_finish(3000);
    CHECK(holds("a.wav", "wav again") && !hidden() && !speak_state(NULL));
    make("a.wav");                                              /* a name that can't be taken: said as a failure */
    CHECK(!speak_save("late", 4, "en", &got) && !unlink(in("a.wav")) && !mkdir(in("a.wav"), 0700));
    CHECK(ended() == 1);
    fsasync_finish(3000);
    CHECK(!hidden());
    printf("speaksave-test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
