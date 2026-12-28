/* vault_fail_io.h — the plan of a disk that fails (vault_fail_io.c), in the last block of the safe's file */
#ifndef VAULT_FAIL_IO_H
#define VAULT_FAIL_IO_H
#define FAIL_SIZE (64 << 20)
#define FAIL_PLAN (FAIL_SIZE - 4096)
#define FAIL_DISK (32 << 20)
#define FAIL_START (2 << 20)                /* the header and the first key slots: the test's safes have no more */
#define FAIL_MAGIC "FAILDISK"
typedef struct { char magic[8]; unsigned turn, from, to, kind, n; } FailPlan;
#endif
