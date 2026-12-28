/* camuse_test.c — who is using the camera is looked up without stopping the loop (src/hw/camuse.c). The scan of every
 * process's open files is replaced here by one that waits until it is let go: a loop that ran it itself would never get to
 * let it go, and the alarm ends the test. No time is measured. Needs no camera.
 *   build/camuse-test      (exit 0, or 1 on a failed check) */
#include "../src/hw/camuse.h"
#include "../src/media/mstudiohub.h"
#include "../src/sec/appid.h"

#include <poll.h>
#include <pthread.h>
#include <semaphore.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static pthread_t loop;
static sem_t started, go;
static int scans, holders, in_loop, events, event_elsewhere, fails;
static char said[256];

int camera_scan_holders(const char *proc, unsigned maj, dev_t skip, pid_t self, uid_t uid, pid_t *out, int max) {
    (void)proc; (void)maj; (void)skip; (void)self; (void)uid; (void)max;
    if (pthread_equal(pthread_self(), loop)) in_loop++;
    sem_post(&started);
    sem_wait(&go);
    scans++;
    if (holders) out[0] = 42;
    return holders;
}
int appid_of_pid(unsigned pid, char *out, size_t n) { snprintf(out, n, "app-%u", pid); return 0; }
int camera_use_format(const char *apps, size_t stride, int n, char *out, size_t cap) {
    (void)stride;
    snprintf(out, cap, n ? "{\"apps\":[\"%s\"]}" : "{\"apps\":[]}", apps);
    return 0;
}

static void emit(const char *kind, const char *json) {
    events++;
    if (!pthread_equal(pthread_self(), loop)) event_elsewhere++;
    snprintf(said, sizeof said, "%s %s", kind, json);
}
static void check(int ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) fails++; }
static void too_long(int s) {
    (void)s;
    static const char m[] = "FAIL the loop waits for the scan\n";
    if (write(1, m, sizeof m - 1) < 0) _exit(2);
    _exit(1);
}
/* the scan let go, and the loop woken by its end */
static void finish(void) {
    sem_post(&go);
    struct pollfd p = { camuse_fd(), POLLIN, 0 };
    if (poll(&p, 1, -1) == 1) camuse_dispatch();
}

int main(void) {
    signal(SIGALRM, too_long);
    alarm(30);
    setvbuf(stdout, NULL, _IONBF, 0);
    loop = pthread_self();
    sem_init(&started, 0, 0);
    sem_init(&go, 0, 0);
    camuse_start(emit);
    if (camuse_fd() < 0) { printf("FAIL no fd\n"); return 1; }
    check(camuse_timeout(1e15) < 0, "nothing is due before a camera is opened");
    holders = 1;
    camuse_rewatch();                               /* due now */
    check(camuse_timeout(1e15) == 0, "a scan is due");
    camuse_tick(1e15);
    sem_wait(&started);
    check(!scans && !in_loop, "the loop goes on while every process is looked at");
    check(camuse_timeout(1e15) < 0, "and isn't woken for it again meanwhile");
    camuse_rewatch();                               /* a camera came or went during the scan */
    camuse_tick(1e15);
    check(sem_trywait(&started) != 0, "one scan at a time");
    finish();
    check(events == 1 && !strcmp(said, "camera-use {\"apps\":[\"app-42\"]}"), "who holds it is said");
    camuse_tick(1e15);
    sem_wait(&started);
    check(scans == 1, "what happened during the scan is looked at after it");
    finish();
    check(scans == 2 && events == 1, "the same answer isn't said twice");
    check(camuse_timeout(0) > 0, "while somebody holds it, another look is due later");
    holders = 0;
    camuse_tick(1e15);
    sem_wait(&started);
    finish();
    check(events == 2 && !strcmp(said, "camera-use {\"apps\":[]}"), "let go: said");
    check(camuse_timeout(0) < 0, "and nobody is looked for any more");
    check(!in_loop && !event_elsewhere, "every scan off the loop, every event on it");
    printf("camuse-test: %d failed\n", fails);
    return fails != 0;
}
