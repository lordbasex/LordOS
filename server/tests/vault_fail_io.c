/* vault_fail_io.c — a disk that fails, for lord-vault: the test build of it (build/failing/lord-vault, mk/safe.mk) is linked with these in
 * the place of pwrite and fsync (--wrap). Nothing of this is in the real one. What fails is said in the last block of the safe's own file,
 * because lord-vault can open nothing else, by tests/safe_vault_fail.c:
 *   writes and syncs are counted together from the start of each turn; from..to fail: all (kind 0), the syncs (1) or the writes (2).
 * From FAIL_DISK on, the file has what the disk has of its start: a block goes there with the sync that ends well. After one that fails
 * the block is clean and the disk as it was, and the next sync says that all is well, as Linux does.
 * What is read past the page cache (O_DIRECT) is what the disk has. */
#include "vault_fail_io.h"
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

ssize_t __real_pwrite(int fd, const void *b, size_t n, off_t at);
int __real_fsync(int fd);
ssize_t __real_pread(int fd, void *b, size_t n, off_t at);
ssize_t __wrap_pwrite(int fd, const void *b, size_t n, off_t at);
int __wrap_fsync(int fd);
ssize_t __wrap_pread(int fd, void *b, size_t n, off_t at);

/* tools/iso/mkdeb.sh looks for this one, whole, and refuses the program that has it (what is compared below may be cut in pieces) */
__attribute__((used)) static const char mark[] = "lordos-tests-failing-disk";

#define PG 4096
static unsigned char dirty[FAIL_START / PG];
static unsigned turn;

/* 0 it goes on; 1 it fails; -1 not one of the test's files */
static int next(int fd, int sync) {
    FailPlan p;
    struct stat st;
    if (fstat(fd, &st) || st.st_size != FAIL_SIZE || __real_pread(fd, &p, sizeof p, FAIL_PLAN) != sizeof p || memcmp(p.magic, FAIL_MAGIC, sizeof p.magic)) return -1;
    if (p.turn != turn) { turn = p.turn; p.n = 0; memset(dirty, 0, sizeof dirty); }
    p.n++;
    if (__real_pwrite(fd, &p, sizeof p, FAIL_PLAN) != sizeof p) { if (errno == EBADF) return -1; _exit(3); }     /* one that can only be read: its writes fail by themselves */
    return p.n >= p.from && p.n <= p.to && p.kind != (sync ? 2 : 1);
}
ssize_t __wrap_pwrite(int fd, const void *b, size_t n, off_t at) {
    int f = next(fd, 0);
    if (f > 0) { errno = EIO; return -1; }
    ssize_t r = __real_pwrite(fd, b, n, at);
    if (!f && r > 0) for (off_t p = at / PG; p <= (at + r - 1) / PG && p < FAIL_START / PG; p++) dirty[p] = 1;
    return r;
}
int __wrap_fsync(int fd) {
    static char b[PG];
    int f = next(fd, 1);
    if (f < 0) return __real_fsync(fd);
    for (int p = 0; p < FAIL_START / PG; p++) {
        if (dirty[p] && !f && (__real_pread(fd, b, PG, (off_t)p * PG) != PG || __real_pwrite(fd, b, PG, FAIL_DISK + (off_t)p * PG) != PG)) _exit(3);
        dirty[p] = 0;
    }
    if (f) errno = EIO;
    return f ? -1 : 0;
}
ssize_t __wrap_pread(int fd, void *b, size_t n, off_t at) {
    struct stat st;
    const int fl = fcntl(fd, F_GETFL);
    if (fl >= 0 && fl & O_DIRECT && at >= 0 && at + (off_t)n <= FAIL_START && !fstat(fd, &st) && st.st_size == FAIL_SIZE) at += FAIL_DISK;
    return __real_pread(fd, b, n, at);
}
