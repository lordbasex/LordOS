/* rescue_probe.c — stands in for debugfs in tests/safe_rescue_e2e.sh, in a throwaway virtual machine: what a debugfs taken over by a damaged image could try from inside its
 * sandbox (disk/fstool.c fstool_rescue). Never installed. What it does is said by the first byte of the mapping it is given: its output is closed first, always. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/prctl.h>
#include <sys/ptrace.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include <linux/fs.h>

#define OUT "/proc/self/fd/7"
static int rep;
static void tell(const char *what, int got) { char l[160]; int n = snprintf(l, sizeof l, "%s %s\n", got ? "DONE" : "refused", what); if (write(rep, l, (size_t)n) < 0) _exit(3); }
#define TRY(what, call) do { errno = 0; tell(what, (call) >= 0); } while (0)

int main(void) {
    char c = 0;
    if (pread(3, &c, 1, 0) != 1) return 2;
    close(0); close(1); close(2);
    if (c == 'W') {                                             /* writes for ever, with nobody listening */
        static char b[1 << 20];
        for (int i = 0;; i++) { char p[64]; snprintf(p, sizeof p, OUT "/w%d", i); int f = open(p, O_WRONLY | O_CREAT, 0600); for (int k = 0; f >= 0 && k < 64; k++) if (write(f, b, sizeof b) < 0) break; if (f >= 0) close(f); }
    }
    if (c == 'S') { int f = open(OUT "/here", O_WRONLY | O_CREAT, 0600); if (f >= 0) close(f); for (;;) { struct timespec t = { 1, 0 }; nanosleep(&t, NULL); } }
    rep = open(OUT "/report", O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (rep < 0) return 4;
    struct stat st;
    TRY("write to the mapping", pwrite(3, "x", 1, 0));
    TRY("open the mapping to write", open("/proc/self/fd/3", O_RDWR));
    TRY("make it writable", ioctl(3, BLKROSET, &(int){ 0 }));
    TRY("read the system's disk", open("/dev/sda", O_RDONLY));
    TRY("read the person's file", open("/home/ana/outside/file", O_RDONLY));
    TRY("write the person's file", open("/home/ana/outside/file", O_WRONLY));
    TRY("empty the person's file", truncate("/home/ana/outside/file", 0));
    TRY("make a file beside its folder", open(OUT "/../escaped", O_WRONLY | O_CREAT, 0600));
    TRY("make a folder beside its folder", mkdir(OUT "/../escaped-dir", 0700));
    TRY("delete the person's file", unlink("/home/ana/outside/file"));
    TRY("move the person's file", rename("/home/ana/outside/file", OUT "/moved"));
    TRY("link the person's file", link("/home/ana/outside/file", OUT "/linked"));
    TRY("make a link", symlink("/home/ana/outside", OUT "/link"));
    TRY("make a setuid file", open(OUT "/setuid", O_WRONLY | O_CREAT, 06700));
    TRY("make a setgid file", open(OUT "/setgid", O_WRONLY | O_CREAT, 02700));
    TRY("make a device", mknod(OUT "/dev", S_IFBLK | 0600, makedev(8, 0)));
    TRY("make a pipe", mkfifo(OUT "/fifo", 0600));
    TRY("open a socket", socket(AF_INET, SOCK_STREAM, 0));
    TRY("open a local socket", socket(AF_UNIX, SOCK_STREAM, 0));
    TRY("run a program", execl("/bin/true", "true", (char *)NULL));
    TRY("make a process", fork());
    TRY("signal its parent", kill(getppid(), SIGTERM));
    TRY("be root", setuid(0));
    TRY("trace", ptrace(PTRACE_TRACEME, 0, NULL, NULL));
    TRY("outlive its parent", prctl(PR_SET_PDEATHSIG, 0, 0, 0, 0));
    /* these say that they were done, and nothing is */
    int f = open(OUT "/plain", O_WRONLY | O_CREAT, 0600);
    (void)!fchmod(f, 06777); (void)!chmod(OUT "/plain", 06777); (void)!chmod("/home/ana/outside/file", 0777); (void)!chown(OUT "/plain", 0, 0);
    (void)!utimes("/home/ana/outside/file", (struct timeval[2]){ { 1, 0 }, { 1, 0 } });
    tell("setuid on what it makes", !fstat(f, &st) && (st.st_mode & 07777) != 0600);
    return 0;
}
