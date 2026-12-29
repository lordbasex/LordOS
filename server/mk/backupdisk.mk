# Backups and a disk that doesn't answer (tests/backup_disk_test.c; docs/MAIN-THREAD.md "Backups and a slow disk"): the real
# backup.c with its threads; the calls that read a disk are wrapped, wait while the test's disk is silent, and fail the
# suite if the interface's thread makes one or any thread does with `mu` held.
BKDISK_WRAP := stat lstat statvfs access realpath opendir mkdir rename unlink fopen open openat mkdirat fsops_allowed
BKDISK_SRC := src/backup/engine.c src/backup/crypt.c src/backup/store.c src/backup/age.c src/pkg/crypto.c src/backup/jobs.c src/backup/samedisk.c src/backup/bkcli.c src/share/shserved.c src/fsops.c src/bgsave.c src/safe/safelist.c src/sec/json.c src/backup/bkfiles.c tests/bkopen_stub.c
bkdisk_comma := ,
test: build/backup-disk-test
build/backup-disk-test: tests/backup_disk_test.c tests/fd_path.h src/backup/backup.c $(BKDISK_SRC) src/backup/backup.h src/backup/engine.h src/backup/jobs.h src/backup/crypt.h src/fsops.h build/obj/vault/monocypher.o
	@mkdir -p build
	$(CC) $(CPPFLAGS) -isystem ../third_party/monocypher $(CFLAGS) $(WARN) -std=gnu11 $(patsubst %,-Wl$(bkdisk_comma)--wrap=%,$(BKDISK_WRAP)) \
		-o $@ tests/backup_disk_test.c $(BKDISK_SRC) build/obj/vault/monocypher.o -lpthread
	./$@ || { rm -f $@; exit 1; }

# What was once encrypted is never written in the clear (tests/backup_enc_test.c): Lock, other settings, another
# destination, the disk unplugged or encryption.json unreadable at every point where backup.c lets go of its mutex
test: build/backup-enc-test
build/backup-enc-test: tests/backup_enc_test.c tests/fd_path.h src/backup/backup.c $(BKDISK_SRC) src/backup/backup.h src/backup/engine.h src/backup/jobs.h src/backup/crypt.h src/fsops.h build/obj/vault/monocypher.o
	@mkdir -p build
	$(CC) $(CPPFLAGS) -isystem ../third_party/monocypher $(CFLAGS) $(WARN) -std=gnu11 $(patsubst %,-Wl$(bkdisk_comma)--wrap=%,open stat opendir fsops_allowed) \
		-o $@ tests/backup_enc_test.c $(BKDISK_SRC) build/obj/vault/monocypher.o -lpthread
	./$@ || { rm -f $@; exit 1; }

# Encrypted backups made wrong before 0.8.10.5 (tests/backup_check_test.c): found, got back, and right in the next backup
test: build/backup-check-test
build/backup-check-test: tests/backup_check_test.c src/backup/backup.c $(BKDISK_SRC) src/backup/backup.h src/backup/engine.h src/backup/jobs.h src/backup/crypt.h src/fsops.h build/obj/vault/monocypher.o
	@mkdir -p build
	$(CC) $(CPPFLAGS) -isystem ../third_party/monocypher $(CFLAGS) $(WARN) -std=gnu11 -Wl,--wrap=fsops_allowed \
		-o $@ tests/backup_check_test.c $(BKDISK_SRC) build/obj/vault/monocypher.o -lpthread
	./$@ || { rm -f $@; exit 1; }

# Files that somebody else put in an encrypted backup (tests/backup_forged_test.c): a restore refuses them, a recovery puts them apart
test: build/backup-forged-test
build/backup-forged-test: tests/backup_forged_test.c src/backup/backup.c $(BKDISK_SRC) src/backup/backup.h src/backup/engine.h src/backup/jobs.h src/backup/crypt.h src/fsops.h build/obj/vault/monocypher.o
	@mkdir -p build
	$(CC) $(CPPFLAGS) -isystem ../third_party/monocypher $(CFLAGS) $(WARN) -std=gnu11 -Wl,--wrap=fsops_allowed \
		-o $@ tests/backup_forged_test.c $(BKDISK_SRC) build/obj/vault/monocypher.o -lpthread
	./$@ || { rm -f $@; exit 1; }
