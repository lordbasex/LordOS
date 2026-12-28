/* pulse_fake.c — pulse_fake.h's pretend sound server as a program: pulse-fake SOCKET, its orders on standard input and what
 * it was asked for on standard output (tests/mic_source_headless.sh). */
#include "pulse_fake.h"

int main(int argc, char **argv) {
    if (argc != 2) { fprintf(stderr, "usage: pulse-fake SOCKET\n"); return 2; }
    return fake_run(argv[1], 0, stdout);
}
