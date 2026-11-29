/* thrstack_test.c — src/thrstack.c: a worker thread started through pthread_create (linked with
 * -Wl,--wrap=pthread_create, as lord-server is) that overflows its stack still runs an SA_ONSTACK SIGSEGV handler,
 * as wdog.c's crash report needs. Without the wrapper the kernel can't build the handler's frame and the process
 * dies silently from the default SIGSEGV (the 2026-11-29 backup crash). Each case runs in a child process. */
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)

static void on_segv(int sig) { (void)sig; _exit(42); }

static volatile char sink;
static int deep(int n) {
    volatile char pad[4096];
    pad[0] = (char)n;
    pad[sizeof pad - 1] = (char)n;
    sink = pad[0];
    return n > 0 ? deep(n - 1) + pad[sizeof pad - 1] : 0;
}
static void *overflow(void *arg) { (void)arg; return (void *)(long)deep(1 << 20); }
static void *plain(void *arg) { return arg; }

static int child_status(void *(*fn)(void *)) {
    pid_t p = fork();
    if (p < 0) return -1;
    if (p == 0) {
        struct sigaction sa = { .sa_handler = on_segv, .sa_flags = SA_ONSTACK };
        sigemptyset(&sa.sa_mask);
        sigaction(SIGSEGV, &sa, NULL);
        pthread_t t;
        pthread_attr_t a;
        pthread_attr_init(&a);
        pthread_attr_setstacksize(&a, 128 << 10);
        if (pthread_create(&t, &a, fn, (void *)7L)) _exit(3);
        void *r = NULL;
        pthread_join(t, &r);
        _exit(r == (void *)7L ? 0 : 4);
    }
    int st = 0;
    while (waitpid(p, &st, 0) < 0) {}
    return st;
}

int main(void) {
    int st = child_status(overflow);
    CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 42, "an overflowing worker thread reached the handler (status %#x)", st);
    st = child_status(plain);
    CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0, "an ordinary thread starts, returns its value and is joined (status %#x)", st);
    /* pthread_exit and many short threads: the alternate stacks are taken down (no leak of mappings) */
    pid_t p = fork();
    if (p == 0) {
        for (int i = 0; i < 2000; i++) {
            pthread_t t;
            if (pthread_create(&t, NULL, plain, NULL)) _exit(5);
            pthread_join(t, NULL);
        }
        FILE *f = fopen("/proc/self/maps", "r");
        int lines = 0;
        char l[512];
        while (f && fgets(l, sizeof l, f)) lines++;
        if (f) fclose(f);
        _exit(lines < 1000 ? 0 : 6);
    }
    st = 0;
    while (waitpid(p, &st, 0) < 0) {}
    CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0, "2000 threads leave no mappings behind (status %#x)", st);
    printf("thrstack-test: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
