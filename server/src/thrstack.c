/* thrstack.c — every thread lord-server starts gets an alternate signal stack of its own, so the crash report
 * (wdog.h, wdog_crash_hooks) is written whatever thread crashes, a stack overflow included.
 *
 * sigaltstack is per thread. Until 0.8.9.6.3 only the main thread had one: a worker thread that overflowed its stack
 * (the backup walk, 2026-11-29) left the kernel no room to run the SA_ONSTACK handler, so it forced the default
 * SIGSEGV and the whole session ended without a line in any log (and without the kernel's "segfault at" line, which
 * it prints only when no handler is installed).
 *
 * lord-server is linked with -Wl,--wrap=pthread_create (Makefile): every pthread_create in our own objects comes here
 * and starts the thread through a trampoline that maps a stack of THRSTACK_ALT bytes (untouched pages cost nothing),
 * installs it, and takes it down when the thread ends (a return, pthread_exit or a cancellation: a thread-specific key's
 * destructor). Threads that
 * libraries start themselves (Mesa's) are not ours and keep the default. If anything fails the thread still starts,
 * as before, without one. */
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/mman.h>

#define THRSTACK_ALT (64 * 1024)        /* as the main thread's (wdog.c): SIGSTKSZ is too small for the unwinder */

int __real_pthread_create(pthread_t *t, const pthread_attr_t *a, void *(*fn)(void *), void *arg);
int __wrap_pthread_create(pthread_t *t, const pthread_attr_t *a, void *(*fn)(void *), void *arg);

typedef struct { void *(*fn)(void *); void *arg; } Start;

/* the thread's alternate stack, taken down by the key's destructor when the thread ends (however it ends) */
static pthread_key_t alt_key;
static pthread_once_t alt_once = PTHREAD_ONCE_INIT;
static int alt_key_ok;

static void alt_release(void *p) {
    stack_t off = { .ss_flags = SS_DISABLE };
    sigaltstack(&off, NULL);
    munmap(p, THRSTACK_ALT);
}

static void alt_key_make(void) { alt_key_ok = !pthread_key_create(&alt_key, alt_release); }

static void alt_install(void) {
    pthread_once(&alt_once, alt_key_make);
    if (!alt_key_ok) return;
    void *alt = mmap(NULL, THRSTACK_ALT, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_STACK, -1, 0);
    if (alt == MAP_FAILED) return;
    stack_t st = { .ss_sp = alt, .ss_size = THRSTACK_ALT };
    if (sigaltstack(&st, NULL) || pthread_setspecific(alt_key, alt)) {
        stack_t off = { .ss_flags = SS_DISABLE };
        sigaltstack(&off, NULL);
        munmap(alt, THRSTACK_ALT);
    }
}

static void *trampoline(void *p) {
    Start s = *(Start *)p;
    free(p);
    alt_install();
    return s.fn(s.arg);
}

int __wrap_pthread_create(pthread_t *t, const pthread_attr_t *a, void *(*fn)(void *), void *arg) {
    Start *s = malloc(sizeof *s);
    if (!s) return __real_pthread_create(t, a, fn, arg);
    s->fn = fn;
    s->arg = arg;
    int r = __real_pthread_create(t, a, trampoline, s);
    if (r) free(s);
    return r;
}
