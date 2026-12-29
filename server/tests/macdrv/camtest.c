/*
 * camtest.c — what a program can do with /dev/video0, well and badly, for camera-guest.sh (the test of lordos-mac-camera
 * in a virtual machine). Needs nothing but libc. Each command prints one line and ends with 0 when it went as it should.
 */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include <linux/videodev2.h>

#define CAP V4L2_BUF_TYPE_VIDEO_CAPTURE
static struct { void *p; size_t n; } buf[8];
static int fd, nbuf, W, H;

static const char *dev(void) { const char *d = getenv("CAM"); return d ? d : "/dev/video0"; }
static int die(const char *what) { printf("%s: %s\n", what, strerror(errno)); exit(1); }
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
static int io(unsigned long r, void *a) { int e; do e = ioctl(fd, r, a); while (e < 0 && errno == EINTR); return e; }

static int fmt(int w, int h) {
    struct v4l2_format f = { .type = CAP };
    f.fmt.pix.width = w; f.fmt.pix.height = h; f.fmt.pix.pixelformat = V4L2_PIX_FMT_YUYV;
    if (io(VIDIOC_S_FMT, &f) < 0) return -1;
    W = f.fmt.pix.width; H = f.fmt.pix.height;
    if (f.fmt.pix.pixelformat != V4L2_PIX_FMT_YUYV || f.fmt.pix.bytesperline != (unsigned)W * 2 || f.fmt.pix.sizeimage < (unsigned)W * H * 2) { errno = ERANGE; return -1; }
    return 0;
}
static int reqbufs(int n) {
    struct v4l2_requestbuffers r = { .count = n, .type = CAP, .memory = V4L2_MEMORY_MMAP };
    if (io(VIDIOC_REQBUFS, &r) < 0) return -1;
    nbuf = r.count > 8 ? 8 : r.count;
    for (int i = 0; i < nbuf; i++) {
        struct v4l2_buffer b = { .index = i, .type = CAP, .memory = V4L2_MEMORY_MMAP };
        if (io(VIDIOC_QUERYBUF, &b) < 0) return -1;
        buf[i].n = b.length;
        if ((buf[i].p = mmap(NULL, b.length, PROT_READ, MAP_SHARED, fd, b.m.offset)) == MAP_FAILED) return -1;
    }
    return 0;
}
static int queue(int i) { struct v4l2_buffer b = { .index = i, .type = CAP, .memory = V4L2_MEMORY_MMAP }; return io(VIDIOC_QBUF, &b); }
static int on(unsigned long r) { int t = CAP; return io(r, &t); }

/* the picture the made-up chip writes: grey steps from left to right, and it moves */
static int good(const uint8_t *p) {
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x += 61) {
        size_t at = ((size_t)y * W + x) * 2;
        if (p[at + 1] != 128 || p[at] != (uint8_t)(p[0] + x)) return 0;
    }
    return 1;
}
static int frames(int n, int check) {
    double t = now(), first = 0;
    int bad = 0;
    for (int k = 0; k < n; k++) {
        struct v4l2_buffer b = { .type = CAP, .memory = V4L2_MEMORY_MMAP };
        struct pollfd p = { .fd = fd, .events = POLLIN };
        if (poll(&p, 1, 5000) == 0) { errno = ETIMEDOUT; return -1; }
        if (io(VIDIOC_DQBUF, &b) < 0) return -1;
        if (!k) first = now();
        if (b.bytesused != (unsigned)W * H * 2 || (check && !good(buf[b.index].p))) bad++;
        if (queue(b.index) < 0) return -1;
    }
    printf("%d frames of %dx%d, %d wrong, first after %.0f ms, then %.1f fps\n", n, W, H, bad, (first - t) * 1e3, (n - 1) / (now() - first));
    return bad ? (errno = EBADMSG, -1) : 0;
}
static void begin(int w, int h) {
    if ((fd = open(dev(), O_RDWR)) < 0) die("open");
    if (fmt(w, h) < 0) die("S_FMT");
    if (reqbufs(4) < 0) die("REQBUFS");
}
static void nothing(int s) { (void)s; }

int main(int argc, char **argv) {
    const char *c = argc > 1 ? argv[1] : "";
    int a = argc > 2 ? atoi(argv[2]) : 0, b = argc > 3 ? atoi(argv[3]) : 0, n = argc > 4 ? atoi(argv[4]) : 0;
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (!strcmp(c, "stream")) {                 /* stream <w> <h> <frames> */
        begin(a, b);
        for (int i = 0; i < nbuf; i++) if (queue(i) < 0) die("QBUF");
        if (on(VIDIOC_STREAMON) < 0) die("STREAMON");
        if (frames(n, 1) < 0) die("frames");
        double t = now();
        if (on(VIDIOC_STREAMOFF) < 0) die("STREAMOFF");
        if (now() - t > 1) { printf("STREAMOFF took %.1f s\n", now() - t); return 1; }
        return 0;
    }
    if (!strcmp(c, "late")) {                   /* STREAMON with nothing queued */
        begin(1280, 720);
        if (on(VIDIOC_STREAMON) < 0) die("STREAMON");
        for (int i = 0; i < nbuf; i++) if (queue(i) < 0) die("QBUF");
        if (frames(20, 1) < 0) die("frames");
        return 0;
    }
    if (!strcmp(c, "grow")) {                   /* small buffers, then a larger picture */
        begin(320, 240);
        if (fmt(1280, 720) == 0) {
            puts("S_FMT took a larger picture with the small buffers there");
            for (int i = 0; i < nbuf; i++) if (queue(i) < 0) die("QBUF");
            if (on(VIDIOC_STREAMON) < 0) die("STREAMON");
            usleep(500000);
            return 1;
        }
        printf("S_FMT with buffers: %s\n", strerror(errno));
        return errno != EBUSY;
    }
    if (!strcmp(c, "signals")) {                /* a timer that never stops interrupting, as many programs have */
        struct itimerval t = { { 0, 700 }, { 0, 700 } };
        struct sigaction s = { .sa_handler = nothing };
        sigaction(SIGALRM, &s, NULL);
        setitimer(ITIMER_REAL, &t, NULL);
        for (int k = 0; k < 10; k++) {
            begin(1280, 720);
            for (int i = 0; i < nbuf; i++) if (queue(i) < 0) die("QBUF");
            if (on(VIDIOC_STREAMON) < 0) die("STREAMON");
            for (int i = 0; i < 5; i++) {
                struct v4l2_buffer q = { .type = CAP, .memory = V4L2_MEMORY_MMAP };
                if (io(VIDIOC_DQBUF, &q) < 0) die("DQBUF");
                if (queue(q.index) < 0) die("QBUF");
            }
            if (on(VIDIOC_STREAMOFF) < 0) die("STREAMOFF");
            for (int i = 0; i < nbuf; i++) munmap(buf[i].p, buf[i].n);
            close(fd);
        }
        puts("10 streams with 1400 signals a second");
        return 0;
    }
    if (!strcmp(c, "hold")) {                   /* streams until the camera goes away; says how it ended */
        begin(1280, 720);
        for (int i = 0; i < nbuf; i++) if (queue(i) < 0) die("QBUF");
        if (on(VIDIOC_STREAMON) < 0) die("STREAMON");
        for (long k = 0;; k++) {
            struct v4l2_buffer q = { .type = CAP, .memory = V4L2_MEMORY_MMAP };
            struct v4l2_format f = { .type = CAP };
            if (io(VIDIOC_DQBUF, &q) == 0 && queue(q.index) == 0) { if (k == 3) puts("streaming"); continue; }
            printf("the stream ended: %s\n", strerror(errno));
            struct pollfd p = { .fd = fd, .events = POLLIN };
            char x[64];
            int e = io(VIDIOC_G_FMT, &f) < 0 ? errno : 0;
            int r = read(fd, x, sizeof x) < 0 ? errno : 0;
            poll(&p, 1, 1000);
            printf("after: G_FMT %s, read %s, poll %#x\n", strerror(e), strerror(r), p.revents);
            sleep(a);
            return 0;
        }
    }
    if (!strcmp(c, "pound")) {                  /* read() and poll(), over and over, whatever happens to the camera */
        double end = now() + a;
        long opens = 0, reads = 0, gone = 0, busy = 0, back = 0, other = 0;
        while (now() < end) {
            char d[] = "/dev/video0";           /* one that is still open keeps its number: the next is another */
            for (fd = -1; fd < 0 && d[10] < '8'; d[10]++) fd = open(d, O_RDWR | (opens & 1 ? O_NONBLOCK : 0));
            if (fd < 0) { usleep(200); continue; }
            opens++;
            static char x[1 << 20];
            for (int left = 40; now() < end;) {
                struct pollfd p = { .fd = fd, .events = POLLIN };
                poll(&p, 1, left < 40 ? 0 : 200);
                if (read(fd, x, sizeof x) >= 0) { reads++; if (left < 40) back++; continue; }
                if (errno == EBUSY) { busy++; break; }              /* the other program is reading */
                if (errno == EAGAIN || errno == EINTR) continue;
                if (errno != ENODEV) { other++; break; }
                /* gone: it must stay gone, however many times it is asked for again while the driver is being taken off */
                if (left == 40) gone++;
                if (!(p.revents & (POLLHUP | POLLERR)) && left < 38) other++;
                if (!left--) break;
                usleep(100);
            }
            close(fd);
        }
        printf("%ld opens, %ld reads, %ld times it was gone, %ld busy, %ld came back, %ld other errors\n", opens, reads, gone, busy, back, other);
        return back || other || !gone;
    }
    if (!strcmp(c, "dqwait")) {                 /* after a fault: does a waiting program get an answer? */
        begin(1280, 720);
        for (int i = 0; i < nbuf; i++) if (queue(i) < 0) die("QBUF");
        if (on(VIDIOC_STREAMON) < 0) die("STREAMON");
        int r = frames(a, 0);
        printf("%s\n", r ? strerror(errno) : "all frames");
        double t = now();
        on(VIDIOC_STREAMOFF);
        t = now() - t;
        printf("STREAMOFF after %.1f s\n", t);
        return t > 3;                           /* it can't be interrupted, and nobody else can use the camera */
    }
    fprintf(stderr, "usage: camtest stream <w> <h> <n> | late | grow | signals | hold <s> | pound <s> | dqwait <n>\n");
    return 2;
}
