/* luks2_sandbox_test.c — the LUKS2 library under lord-vault's own sandbox (the configuration of
 * lockdown() in src/vault/vault.c): it makes, opens and changes a safe through a descriptor that was
 * opened before, with no system call lord-vault doesn't have already. */
#include "sec/sandbox.h"
#include "vault/luks2.h"
#include "vault/smem.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

static int step(const char *what, int r) { if (r) fprintf(stderr, "luks2-sandbox-test: %s: %s\n", what, luks2_strerror(r)); return r != 0; }

/* can: what the disk has can be asked there without the sandbox, so it must be with it */
static int confined(int fd, int can) {
    static const int sys[] = { SYS_mlock, SYS_munlock,
#ifdef SYS_mlock2
                               SYS_mlock2,
#endif
                               SYS_fsync, SYS_fdatasync, -1 };
    static const char *ro[] = { NULL };
    /* no name: the scope would be asked of the person's own session; the memory limit is then RLIMIT_DATA */
    SandboxHelperCfg cfg = { .name = NULL, .ro_paths = ro, .extra_syscalls = sys, .mem_max_mb = 1024 };
    sm_harden_process();
    int mask = sandbox_apply_helper(&cfg);
    if (!(mask & SB_SECCOMP)) return 77;
    errno = 0;
    if (open("/etc/hostname", O_RDONLY) >= 0) { fprintf(stderr, "luks2-sandbox-test: the sandbox is not on\n"); return 1; }

    L2Io io;
    L2 *l = NULL;
    uint8_t vk[L2_VK_LEN], got[L2_VK_LEN], secret[32] = { 5 };
    char rk[48];
    L2Fido f = { .cred = { 1 }, .cred_len = 16, .salt_len = 32, .rp = L2_FIDO_RP, .up = 1 };
    L2Key pw = { L2K_PASSWORD, "a password", 10, NULL }, rec = { L2K_RECOVERY, rk, 47, NULL }, key = { L2K_FIDO2, secret, 32, &f };
    L2Kdf kdf = { 256 * 1024, 3, 1 };              /* what vf_calibrate gives at most */
    int bad = step("fd", luks2_io_fd(&io, fd)) || step("create", luks2_create(&io, 4096, &pw, &kdf, vk, &l)) || step("recovery", luks2_recovery_new(rk)) ||
              step("add recovery", luks2_add(l, vk, &rec, NULL, NULL)) || step("add key", luks2_add(l, vk, &key, NULL, NULL)) ||
              step("open", luks2_open(l, &pw, -1, got, NULL)) || memcmp(vk, got, sizeof vk) || step("remove", luks2_remove(l, 0)) ||
              step("open recovery", luks2_open(l, &rec, -1, got, NULL)) || memcmp(vk, got, sizeof vk) || luks2_open(l, &pw, -1, got, NULL) != LUKS2_EBADKEY;
    luks2_free(l);
    static uint8_t block[4096];
    if (can && (bad |= io.disk(io.ctx, 0, block, sizeof block) || memcmp(block, "LUKS\xba\xbe", 6))) fprintf(stderr, "luks2-sandbox-test: what the disk has can't be asked in the sandbox\n");
    printf("luks2-sandbox-test: what the disk has %s\n", can ? "was read" : "can't be asked on this file system");
    fflush(stdout);
    return bad;
}

int main(void) {
    char path[] = "build/luks2-sandbox-XXXXXX";
    int fd = mkstemp(path), st = 0;
    if (fd < 0 || unlink(path) || ftruncate(fd, 64 << 20)) { perror(path); return 1; }
    static uint8_t block[4096];
    L2Io io;
    const int can = !luks2_io_fd(&io, fd) && !io.disk(io.ctx, 0, block, sizeof block);
    pid_t p = fork();
    if (!p) _exit(confined(fd, can));
    if (p < 0 || waitpid(p, &st, 0) != p) return 1;
    if (WIFEXITED(st) && WEXITSTATUS(st) == 77) { printf("luks2-sandbox-test: skipped: needs seccomp\n"); return 77; }
    int ok = WIFEXITED(st) && !WEXITSTATUS(st);
    printf("luks2-sandbox-test: %s\n", ok ? "ok" : "FAILED");
    return !ok;
}
