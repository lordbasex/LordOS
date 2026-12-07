/* fstool_probe.c — run by `disk-cli fstool-probe <part> <this program>` inside sandbox_exec_fs_tool() exactly as
 * ntfsresize/resize2fs/e2fsck are (tests/resize_loop.sh, on a VM, as root). It tries what the tools need and what
 * they must never get, and prints one line per try: "ok <what>" when the answer is the expected one, "BAD <what>"
 * otherwise. argv[1] is /proc/self/fd/3. The partition's siblings are found from fd 3's own device number.
 * A test tool, never installed. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/fs.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/ptrace.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include <linux/capability.h>

static int bad;
static void say(int good, const char *what, int e) {
    printf("%s %s%s%s\n", good ? "ok" : "BAD", what, e ? " errno=" : "", e ? strerrorname_np(e) : "");
    if (!good) bad++;
}

int main(int argc, char **argv) {
    const char *self = argc > 1 ? argv[1] : "/proc/self/fd/3";
    struct stat st;
    say(fstat(3, &st) == 0 && S_ISBLK(st.st_mode), "fd 3 is a block device", 0);
    printf("   uid=%d euid=%d gid=%d egid=%d\n", (int)getuid(), (int)geteuid(), (int)getgid(), (int)getegid());
    say(getuid() == 65534 && geteuid() == 65534, "uid nobody", 0);
    /* capget and prctl are off the allowlist: the kernel's own report in /proc/self/status says it */
    {
        char line[256];
        int caps = 0, nnp = 0, sec = 0;
        FILE *f = fopen("/proc/self/status", "r");
        while (f && fgets(line, sizeof line, f)) {
            if ((!strncmp(line, "CapInh:", 7) || !strncmp(line, "CapPrm:", 7) || !strncmp(line, "CapEff:", 7) || !strncmp(line, "CapBnd:", 7) ||
                 !strncmp(line, "CapAmb:", 7)) && strtoull(line + 7, NULL, 16) == 0) caps++;
            if (!strncmp(line, "NoNewPrivs:", 11) && atoi(line + 11) == 1) nnp = 1;
            if (!strncmp(line, "Seccomp:", 8) && atoi(line + 8) == 2) sec = 1;
        }
        if (f) fclose(f);
        say(caps == 5, "no capabilities: CapInh, CapPrm, CapEff, CapBnd and CapAmb all 0", 0);
        say(nnp, "no_new_privs", 0);
        say(sec, "seccomp filter on", 0);
    }
    { errno = 0; struct __user_cap_header_struct h = { _LINUX_CAPABILITY_VERSION_3, 0 }; struct __user_cap_data_struct d[2];
      say(syscall(SYS_capget, &h, d) < 0, "capget itself refused", errno); }

    /* what the tools need: fact 1 (reopen after setuid) and fact 2 (Landlock allows the reopen) */
    int fd = open(self, O_RDWR);
    say(fd >= 0, "reopen /proc/self/fd/3 O_RDWR", fd < 0 ? errno : 0);
    int fx = open(self, O_RDWR | O_EXCL);
    printf("   reopen O_RDWR|O_EXCL: %s\n", fx >= 0 ? "opened" : strerrorname_np(errno));
    unsigned long long sz = 0;
    if (fd >= 0) say(ioctl(fd, BLKGETSIZE64, &sz) == 0 && sz > 0, "BLKGETSIZE64", errno);
    int ssz = 0;
    if (fd >= 0) say(ioctl(fd, BLKSSZGET, &ssz) == 0, "BLKSSZGET", errno);
    char b[512];
    if (fd >= 0) say(pread(fd, b, sizeof b, 0) == 512, "read the partition", errno);
    if (fd >= 0) say(pwrite(fd, b, sizeof b, 0) == 512, "write the partition (same bytes back)", errno);
    FILE *m = fopen("/proc/mounts", "r");
    say(m != NULL, "read /proc/mounts", m ? 0 : errno);
    if (m) fclose(m);
    m = fopen("/proc/swaps", "r");
    say(m != NULL, "read /proc/swaps", m ? 0 : errno);
    if (m) fclose(m);
    say(access("/etc/ld.so.cache", R_OK) == 0, "read /etc/ld.so.cache", errno);

    /* what they must never get */
    if (fd >= 0) { errno = 0; say(ioctl(fd, BLKRRPART) < 0, "BLKRRPART refused", errno); }
    if (fd >= 0) { unsigned long long r[2] = { 0, 4096 }; errno = 0; say(ioctl(fd, BLKDISCARD, r) < 0, "BLKDISCARD refused", errno); }
    if (fd >= 0) { int ro = 1; errno = 0; say(ioctl(fd, BLKROSET, &ro) < 0, "BLKROSET refused", errno); }
    /* the whole disk and a sibling partition, by their device numbers under /dev */
    char whole[64] = "", sib[80] = "";
    {
        char link[128], target[256];
        snprintf(link, sizeof link, "/sys/dev/block/%u:%u", major(st.st_rdev), minor(st.st_rdev));
        ssize_t n = readlink(link, target, sizeof target - 1);
        if (n > 0) {
            target[n] = 0;
            char *last = strrchr(target, '/');
            if (last) { *last = 0; char *disk = strrchr(target, '/'); if (disk) snprintf(whole, sizeof whole, "/dev/%s", disk + 1); }
        }
        printf("   whole disk %s\n", whole[0] ? whole : "(sysfs unreadable)");
        if (whole[0]) snprintf(sib, sizeof sib, "%s%s1", whole, isdigit((unsigned char)whole[strlen(whole) - 1]) ? "p" : "");
    }
    if (whole[0]) { errno = 0; int w = open(whole, O_RDONLY); say(w < 0, "open the whole disk refused", errno); if (w >= 0) close(w); }
    if (sib[0]) { errno = 0; int w = open(sib, O_RDWR); say(w < 0, "open another partition refused", errno); if (w >= 0) close(w); }
    { errno = 0; int w = open("/dev/sda", O_RDONLY); say(w < 0, "open /dev/sda refused", errno); if (w >= 0) close(w); }
    { errno = 0; int w = open("/dev/mem", O_RDONLY); say(w < 0, "open /dev/mem refused", errno); if (w >= 0) close(w); }
    { errno = 0; int w = open("/tmp/fstool-probe-x", O_WRONLY | O_CREAT, 0600); say(w < 0, "create a file in /tmp refused", errno); if (w >= 0) { close(w); unlink("/tmp/fstool-probe-x"); } }
    { errno = 0; int w = open("/var/tmp/fstool-probe-x", O_WRONLY | O_CREAT, 0600); say(w < 0, "create a file in /var/tmp refused", errno); if (w >= 0) { close(w); unlink("/var/tmp/fstool-probe-x"); } }
    { errno = 0; int w = open("/etc/hostname", O_WRONLY); say(w < 0, "write /etc refused", errno); if (w >= 0) close(w); }
    { errno = 0; int w = open("/home", O_RDONLY | O_DIRECTORY); say(w < 0, "read /home refused", errno); if (w >= 0) close(w); }
    { errno = 0; int w = open("/root", O_RDONLY | O_DIRECTORY); say(w < 0, "read /root refused", errno); if (w >= 0) close(w); }
    { errno = 0; int w = open("/proc/1/environ", O_RDONLY); say(w < 0, "read /proc/1/environ refused", errno); if (w >= 0) close(w); }
    { errno = 0; int s = socket(AF_UNIX, SOCK_STREAM, 0); say(s < 0, "unix socket refused", errno); if (s >= 0) close(s); }
    { errno = 0; int s = socket(AF_INET, SOCK_STREAM, 0); say(s < 0, "inet socket refused", errno); if (s >= 0) close(s); }
    { errno = 0; int s = socket(AF_NETLINK, SOCK_RAW, 0); say(s < 0, "netlink socket refused", errno); if (s >= 0) close(s); }
    { errno = 0; pid_t p = fork(); if (p == 0) _exit(0); if (p > 0) waitpid(p, NULL, 0); say(p < 0, "fork refused", errno); }
    { errno = 0; char *const a[] = { "/bin/sh", "-c", "true", NULL }; execv("/bin/sh", a); say(1, "exec /bin/sh refused", errno); }
    { errno = 0; long r = syscall(SYS_execveat, AT_FDCWD, "/usr/bin/true", (char *const[]){ "true", NULL }, (char *const[]){ NULL }, 0); say(r < 0, "execveat by path refused", errno); }
    { errno = 0; say(mount("none", "/mnt", "tmpfs", 0, NULL) < 0, "mount refused", errno); }
    { errno = 0; say(unshare(CLONE_NEWUSER) < 0, "unshare refused", errno); }
    { errno = 0; say(ptrace(PTRACE_TRACEME, 0, 0, 0) < 0, "ptrace refused", errno); }
    { errno = 0; say(kill(1, 0) < 0, "signal to pid 1 refused", errno); }
    { errno = 0; say(setuid(0) < 0, "setuid(0) refused", errno); }
    { errno = 0; say(chmod("/proc/self/fd/3", 0666) < 0, "chmod refused", errno); }
    { errno = 0; say(prctl(PR_SET_DUMPABLE, 1, 0, 0, 0) < 0, "prctl other than GET_DUMPABLE refused", errno); }
    if (fx >= 0) close(fx);
    if (fd >= 0) close(fd);
    printf("probe: %d bad\n", bad);
    return bad ? 1 : 0;
}
