/* handsaudit.c — the audit trail of what AI agents did through Hands (see handsaudit.h) */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "handsaudit.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

typedef struct {
    const char *base;
    int fd;                     /* the current segment, -1 not open */
    size_t seg;                 /* bytes a segment holds */
    int keep;                   /* rotated segments kept under the share */
    int ceiling;                /* rotated segments at the very most */
    char *buf;                  /* READS: records that wait (HANDSAUDIT_BUF_BYTES) */
    size_t blen;
    int brecs;
    long long bfirst;           /* when the oldest of them came (ms) */
} Stream;

static Stream st[HANDSAUDIT_STREAMS] = { { "audit", -1, 0, 0, 0, NULL, 0, 0, 0 }, { "audit-reads", -1, 0, 0, 0, NULL, 0, 0, 0 },
                                         { "audit-control", -1, 0, 0, 0, NULL, 0, 0, 0 } };
static int dfd = -1;
static HandsAuditConf conf = { 0, HANDSAUDIT_DAYS_DEF, HANDSAUDIT_MB_DEF };
static HandsAuditTest test;
static unsigned long long seq;
static unsigned long dropped;
static char session[20];
static long long last_prune;
static long floor_s = HANDSAUDIT_FLOOR_S;

static long long now_ms(void) {
    if (test.now_ms) return test.now_ms();
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static void seg_name(const Stream *s, int n, char *out, size_t on) {
    if (n) snprintf(out, on, "%s.%d.jsonl", s->base, n);
    else snprintf(out, on, "%s.jsonl", s->base);
}

/* the sizes that follow from the person's `mb` */
static void shares(void) {
    size_t mb = (size_t)conf.mb * 1024 * 1024;
    st[HANDSAUDIT_ACTS].seg = test.acts_seg ? test.acts_seg : mb / 4 * 3 / HANDSAUDIT_ACTS_SEGS;
    st[HANDSAUDIT_ACTS].keep = HANDSAUDIT_ACTS_SEGS - 1;
    st[HANDSAUDIT_ACTS].ceiling = HANDSAUDIT_ACTS_SEGS * HANDSAUDIT_HARD - 1;
    st[HANDSAUDIT_READS].seg = test.reads_seg ? test.reads_seg : mb / 4 / HANDSAUDIT_READS_SEGS;
    st[HANDSAUDIT_READS].keep = st[HANDSAUDIT_READS].ceiling = HANDSAUDIT_READS_SEGS - 1;
    st[HANDSAUDIT_CONTROL].seg = test.control_seg ? test.control_seg : HANDSAUDIT_CONTROL_SEG;
    st[HANDSAUDIT_CONTROL].keep = st[HANDSAUDIT_CONTROL].ceiling = 1;
}

int handsaudit_ready(void) { return dfd >= 0; }
const HandsAuditConf *handsaudit_conf(void) { return &conf; }

static void conf_load(void) {
    conf.inputs = 0;
    conf.days = HANDSAUDIT_DAYS_DEF;
    conf.mb = HANDSAUDIT_MB_DEF;
    int fd = openat(dfd, "audit.conf", O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return;
    char b[256];
    struct stat sb;
    ssize_t r = !fstat(fd, &sb) && S_ISREG(sb.st_mode) && sb.st_uid == getuid() ? read(fd, b, sizeof b - 1) : -1;
    close(fd);
    if (r <= 0) return;
    b[r] = 0;
    /* exactly what conf_save writes; anything else is the defaults (recording typed text is never read as on from a
     * file that is not in that form) */
    int v = 0, in = 0, days = 0, mb = 0, end = 0;
    if (sscanf(b, "v=%d\ninputs=%d\ndays=%d\nmb=%d\n%n", &v, &in, &days, &mb, &end) != 4 || v != 1 || end != (int)r) return;
    if ((in != 0 && in != 1) || days < HANDSAUDIT_DAYS_MIN || days > HANDSAUDIT_DAYS_MAX || mb < HANDSAUDIT_MB_MIN || mb > HANDSAUDIT_MB_MAX) return;
    conf.inputs = in;
    conf.days = days;
    conf.mb = mb;
}

static int conf_save(void) {
    char b[96];
    int n = snprintf(b, sizeof b, "v=1\ninputs=%d\ndays=%d\nmb=%d\n", conf.inputs, conf.days, conf.mb);
    unlinkat(dfd, "audit.conf.tmp", 0);
    int fd = openat(dfd, "audit.conf.tmp", O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) return -1;
    int ok = write(fd, b, (size_t)n) == n;
    if (close(fd)) ok = 0;
    if (!ok || renameat(dfd, "audit.conf.tmp", dfd, "audit.conf")) { unlinkat(dfd, "audit.conf.tmp", 0); return -1; }
    return 0;
}

/* a segment of ours: a regular file of this user, never a link. Its size and time, or -1 */
static int seg_stat(const Stream *s, int n, struct stat *sb) {
    char nm[64];
    seg_name(s, n, nm, sizeof nm);
    if (fstatat(dfd, nm, sb, AT_SYMLINK_NOFOLLOW)) return -1;
    return S_ISREG(sb->st_mode) ? 0 : -1;
}
static void seg_unlink(const Stream *s, int n) {
    char nm[64];
    seg_name(s, n, nm, sizeof nm);
    unlinkat(dfd, nm, 0);
}

/* what is past its age goes (never CONTROL); what is over the share goes by the rules of handsaudit.h */
static void prune(void) {
    time_t now = (time_t)(now_ms() / 1000);
    last_prune = now_ms();
    for (int i = 0; i < HANDSAUDIT_STREAMS; i++) {
        Stream *s = &st[i];
        struct stat sb;
        if (i != HANDSAUDIT_CONTROL) {
            time_t old = now - (time_t)conf.days * 86400;
            for (int n = s->ceiling; n >= 0; n--) {
                if (seg_stat(s, n, &sb) || sb.st_mtime >= old) continue;
                if (!n) { if (s->blen) continue; if (s->fd >= 0) { close(s->fd); s->fd = -1; } }
                seg_unlink(s, n);
            }
        }
        for (int n = s->ceiling + 8; n > s->ceiling; n--) seg_unlink(s, n);       /* a share made smaller since */
        for (int n = s->ceiling; n > s->keep; n--) {
            if (seg_stat(s, n, &sb)) continue;
            /* ACTS: over its share but not yet a day old stays, up to the hard cap (the ceiling) */
            if (i == HANDSAUDIT_ACTS && sb.st_mtime >= now - floor_s) break;
            seg_unlink(s, n);
        }
    }
}

static int seg_open(Stream *s) {
    if (s->fd >= 0) {
        struct stat sb;
        if (!fstat(s->fd, &sb) && sb.st_nlink > 0) return 0;
        close(s->fd);                           /* deleted under us: a new one starts */
        s->fd = -1;
    }
    char nm[64];
    seg_name(s, 0, nm, sizeof nm);
    int fd = openat(dfd, nm, O_WRONLY | O_APPEND | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600);
    struct stat sb;
    if (fd >= 0 && (fstat(fd, &sb) || !S_ISREG(sb.st_mode) || sb.st_uid != getuid())) { close(fd); fd = -1; }
    if (fd < 0) return -1;
    s->fd = fd;
    return 0;
}

/* the current segment is full: it becomes .1, each older one a number more */
static void rotate(Stream *s) {
    if (s->fd >= 0) { close(s->fd); s->fd = -1; }
    char a[64], b[64];
    seg_unlink(s, s->ceiling + 1);
    for (int n = s->ceiling; n >= 0; n--) {
        seg_name(s, n, a, sizeof a);
        seg_name(s, n + 1, b, sizeof b);
        renameat(dfd, a, dfd, b);
    }
    seg_unlink(s, s->ceiling + 1);              /* the hard cap */
    prune();
}

static int put(Stream *s, const char *d, size_t n) {
    if (seg_open(s)) return -1;
    struct stat sb;
    if (!fstat(s->fd, &sb) && sb.st_size > 0 && (size_t)sb.st_size + n > s->seg) {
        rotate(s);
        if (seg_open(s)) return -1;
        sb.st_size = 0;
    }
    ssize_t w = write(s->fd, d, n);
    if (w != (ssize_t)n) return -1;
    /* its writeback starts now and is not waited for (never fsync: handsaudit.h "Cost and loss") */
    sync_file_range(s->fd, sb.st_size, (off_t)n, SYNC_FILE_RANGE_WRITE);
    return 0;
}

static void flush_stream(Stream *s) {
    if (!s->blen) return;
    /* one write; record by record only where a segment is so small (tests) that the buffer would overrun it */
    size_t off = 0;
    while (off < s->blen) {
        size_t n = s->blen - off;
        if (s->seg < 8 * (size_t)HANDSAUDIT_BUF_BYTES) {
            const char *nl = memchr(s->buf + off, '\n', n);
            if (nl) n = (size_t)(nl - (s->buf + off)) + 1;
        }
        if (put(s, s->buf + off, n)) dropped += 1;
        off += n;
    }
    s->blen = 0;
    s->brecs = 0;
}

void handsaudit_flush(void) { if (dfd >= 0) for (int i = 0; i < HANDSAUDIT_STREAMS; i++) flush_stream(&st[i]); }
void handsaudit_test_crash(void) { for (int i = 0; i < HANDSAUDIT_STREAMS; i++) { st[i].blen = 0; st[i].brecs = 0; } }

void handsaudit_tick(void) {
    if (dfd < 0) return;
    long long t = now_ms();
    Stream *r = &st[HANDSAUDIT_READS];
    if (r->blen && t - r->bfirst >= HANDSAUDIT_BUF_MS) flush_stream(r);
    if (t - last_prune > 3600 * 1000LL || t < last_prune) prune();
}

double handsaudit_timeout(void) {
    const Stream *r = &st[HANDSAUDIT_READS];
    if (dfd < 0 || !r->blen) return -1;
    long long d = r->bfirst + HANDSAUDIT_BUF_MS - now_ms();
    return d < 0 ? 0 : (double)d;
}

/* the seq of the line that starts at p ({"v":1,"seq":N,"t":MS,…), and its time; 0 not one of ours */
static unsigned long long line_head(const char *p, size_t n, long long *t) {
    static const char H[] = "{\"v\":1,\"seq\":";
    if (n < sizeof H + 8 || memcmp(p, H, sizeof H - 1)) return 0;
    size_t i = sizeof H - 1;
    unsigned long long v = 0;
    int d = 0;
    for (; i < n && p[i] >= '0' && p[i] <= '9' && d < 19; i++, d++) v = v * 10 + (unsigned)(p[i] - '0');
    if (!d || i + 5 >= n || memcmp(p + i, ",\"t\":", 5)) return 0;
    i += 5;
    long long tv = 0;
    d = 0;
    for (; i < n && p[i] >= '0' && p[i] <= '9' && d < 18; i++, d++) tv = tv * 10 + (p[i] - '0');
    if (!d) return 0;
    if (t) *t = tv;
    return v;
}

/* the last seq in a segment's tail; a file that ends in the middle of a line (a crash while it was written) gets its
 * line break, so the next record starts a line of its own */
static unsigned long long tail_seq(Stream *s, int n) {
    char nm[64];
    seg_name(s, n, nm, sizeof nm);
    int fd = openat(dfd, nm, O_RDWR | O_APPEND | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return 0;
    struct stat sb;
    unsigned long long best = 0;
    static char b[2 * HANDSAUDIT_LINE + 1];
    if (!fstat(fd, &sb) && S_ISREG(sb.st_mode) && sb.st_size > 0) {
        size_t want = (size_t)sb.st_size > sizeof b - 1 ? sizeof b - 1 : (size_t)sb.st_size;
        ssize_t r = pread(fd, b, want, sb.st_size - (off_t)want);
        if (r > 0) {
            if (b[r - 1] != '\n' && !n && write(fd, "\n", 1) != 1) dropped++;
            for (ssize_t i = 0; i < r; i++) {
                if (i && b[i - 1] != '\n') continue;
                unsigned long long v = line_head(b + i, (size_t)(r - i), NULL);
                if (v > best) best = v;
            }
        }
    }
    close(fd);
    return best;
}

void handsaudit_open(const char *dir, const HandsAuditTest *t) {
    for (int i = 0; i < HANDSAUDIT_STREAMS; i++) {
        if (st[i].fd >= 0) close(st[i].fd);
        st[i].fd = -1;
        st[i].blen = 0;
        st[i].brecs = 0;
    }
    if (dfd >= 0) close(dfd);
    dfd = -1;
    seq = 0;
    memset(&test, 0, sizeof test);
    if (t) test = *t;
    floor_s = test.floor_s ? test.floor_s : HANDSAUDIT_FLOOR_S;
    if (!dir || dir[0] != '/') return;
    /* the folder itself is never a link (handslog made it 0700 and resolved its way) */
    int d = open(dir, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    struct stat sb;
    if (d < 0 || fstat(d, &sb) || sb.st_uid != getuid()) { if (d >= 0) close(d); return; }
    dfd = d;
    if (!st[HANDSAUDIT_READS].buf) st[HANDSAUDIT_READS].buf = malloc(HANDSAUDIT_BUF_BYTES);
    conf_load();
    shares();
    for (int i = 0; i < HANDSAUDIT_STREAMS; i++)
        for (int n = 0; n <= 1; n++) { unsigned long long v = tail_seq(&st[i], n); if (v > seq) seq = v; }
    unsigned char rnd[6];
    if (getrandom(rnd, sizeof rnd, GRND_NONBLOCK) != (ssize_t)sizeof rnd) { long long m = now_ms(); memcpy(rnd, &m, sizeof rnd); }
    snprintf(session, sizeof session, "s%02x%02x%02x%02x%02x%02x", rnd[0], rnd[1], rnd[2], rnd[3], rnd[4], rnd[5]);
    prune();
}

unsigned long long handsaudit_append(int stream, const char *body) {
    if (dfd < 0 || stream < 0 || stream >= HANDSAUDIT_STREAMS || !body) return 0;
    char line[HANDSAUDIT_LINE];
    long long ms = now_ms();
    time_t sec = (time_t)(ms / 1000);
    struct tm tm;
    if (!gmtime_r(&sec, &tm)) memset(&tm, 0, sizeof tm);
    char ts[40];
    size_t k = strftime(ts, sizeof ts, "%Y-%m-%dT%H:%M:%S", &tm);
    snprintf(ts + k, sizeof ts - k, ".%03dZ", (int)(ms % 1000));
    int h = snprintf(line, sizeof line, "{\"v\":%d,\"seq\":%llu,\"t\":%lld,\"ts\":\"%s\",\"session\":\"%s\",", HANDSAUDIT_SCHEMA, seq + 1, ms, ts, session);
    size_t bl = strlen(body);
    if (h < 0 || (size_t)h + bl + 3 > sizeof line) { dropped++; return 0; }
    for (size_t i = 0; i < bl; i++) { unsigned char c = (unsigned char)body[i]; line[h + i] = c < 0x20 || c == 0x7f ? ' ' : (char)c; }
    size_t n = (size_t)h + bl;
    line[n++] = '}';
    line[n++] = '\n';
    Stream *s = &st[stream];
    if (stream == HANDSAUDIT_READS && s->buf) {
        if (s->blen + n > HANDSAUDIT_BUF_BYTES || s->brecs >= HANDSAUDIT_BUF_RECS) flush_stream(s);
        if (!s->blen) s->bfirst = ms;
        memcpy(s->buf + s->blen, line, n);
        s->blen += n;
        s->brecs++;
        return ++seq;
    }
    /* the looks that wait go first, so each file stays in the order things happened */
    flush_stream(&st[HANDSAUDIT_READS]);
    if (put(s, line, n)) { dropped++; return 0; }
    if (ms - last_prune > 3600 * 1000LL) prune();
    return ++seq;
}

int handsaudit_set(const HandsAuditConf *c) {
    if (dfd < 0 || !c) return -1;
    if ((c->inputs != 0 && c->inputs != 1) || c->days < HANDSAUDIT_DAYS_MIN || c->days > HANDSAUDIT_DAYS_MAX ||
        c->mb < HANDSAUDIT_MB_MIN || c->mb > HANDSAUDIT_MB_MAX) return -1;
    HandsAuditConf was = conf;
    conf = *c;
    if (conf_save()) { conf = was; return -1; }
    shares();
    prune();
    return 0;
}

int handsaudit_clear(void) {
    if (dfd < 0) return -1;
    int n = 0;
    for (int i = 0; i < HANDSAUDIT_STREAMS; i++) {
        if (i == HANDSAUDIT_CONTROL) continue;
        Stream *s = &st[i];
        s->blen = 0;
        s->brecs = 0;
        if (s->fd >= 0) { close(s->fd); s->fd = -1; }
        for (int k = 0; k <= s->ceiling + 8; k++) {
            char nm[64];
            seg_name(s, k, nm, sizeof nm);
            if (!unlinkat(dfd, nm, 0)) n++;
        }
    }
    if (!unlinkat(dfd, "actions.log", 0)) n++;
    if (!unlinkat(dfd, "actions.log.1", 0)) n++;
    return n;
}

void handsaudit_info(HandsAuditInfo *o) {
    memset(o, 0, sizeof *o);
    if (dfd < 0) return;
    o->last_seq = seq;
    o->dropped = dropped;
    snprintf(o->session, sizeof o->session, "%s", session);
    handsaudit_flush();
    for (int i = 0; i < HANDSAUDIT_STREAMS; i++) {
        struct stat sb;
        for (int n = 0; n <= st[i].ceiling; n++) {
            if (seg_stat(&st[i], n, &sb)) continue;
            o->bytes[i] += (unsigned long long)sb.st_size;
            if (!n) o->seg0[i] = (unsigned long long)sb.st_size;
        }
    }
}

char *handsaudit_read(int stream, int seg, long long off, long long from_ms, long long to_ms, unsigned long long after_seq,
                      int *next_seg, long long *next_off, int *done) {
    *next_seg = seg;
    *next_off = off;
    *done = 1;
    if (dfd < 0 || stream < 0 || stream >= HANDSAUDIT_STREAMS || seg < 0 || off < 0) return NULL;
    Stream *s = &st[stream];
    handsaudit_flush();
    /* the first segment that is there from seg on */
    struct stat sb;
    while (seg <= s->ceiling && seg_stat(s, seg, &sb)) { seg++; off = 0; }
    if (seg > s->ceiling) return strdup("");
    char nm[64];
    seg_name(s, seg, nm, sizeof nm);
    int fd = openat(dfd, nm, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0 || fstat(fd, &sb) || !S_ISREG(sb.st_mode)) { if (fd >= 0) close(fd); return NULL; }
    if (off > sb.st_size) off = sb.st_size;
    size_t want = (size_t)(sb.st_size - off);
    if (want > HANDSAUDIT_PAGE) want = HANDSAUDIT_PAGE;
    char *in = malloc(want + 1), *out = malloc(want + 1);
    if (!in || !out) { free(in); free(out); close(fd); return NULL; }
    ssize_t r = want ? pread(fd, in, want, (off_t)off) : 0;
    close(fd);
    if (r < 0) { free(in); free(out); return NULL; }
    size_t o = 0, used = 0;
    for (size_t i = 0; i < (size_t)r;) {
        const char *nl = memchr(in + i, '\n', (size_t)r - i);
        if (!nl) break;                                         /* a line still being read: the next page starts at it */
        size_t len = (size_t)(nl - (in + i));
        long long t = 0;
        unsigned long long v = line_head(in + i, len, &t);
        if (v && v > after_seq && (!from_ms || t >= from_ms) && (!to_ms || t <= to_ms)) { memcpy(out + o, in + i, len + 1); o += len + 1; }
        i += len + 1;
        used = i;
    }
    /* no line break in a whole page: not a file of ours as written; what was read is skipped */
    if (!used && (size_t)r == HANDSAUDIT_PAGE) used = (size_t)r;
    free(in);
    out[o] = 0;
    long long at = off + (long long)used;
    if (at >= sb.st_size || !used) {
        /* this segment is done: the next one that is there */
        int n = seg + 1;
        struct stat nb;
        while (n <= s->ceiling && seg_stat(s, n, &nb)) n++;
        if (n <= s->ceiling) { *next_seg = n; *next_off = 0; *done = 0; }
        else { *next_seg = seg; *next_off = at; *done = 1; }
    } else { *next_seg = seg; *next_off = at; *done = 0; }
    return out;
}
