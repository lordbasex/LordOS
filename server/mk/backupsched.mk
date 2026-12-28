# Backups with several jobs and destinations (tests/backup_sched_test.c; src/backup/backup.c, docs/BACKUP-JOBS.md 16.4, 16.5).
# BKDISK_SRC: mk/backupdisk.mk
test: build/backup-sched-test
build/backup-sched-test: tests/backup_sched_test.c src/backup/backup.c $(BKDISK_SRC) src/backup/backup.h src/backup/engine.h src/backup/crypt.h src/fsops.h \
		tests/fixtures/backup-status-jobs.json build/obj/vault/monocypher.o
	@mkdir -p build
	$(CC) $(CPPFLAGS) -isystem ../third_party/monocypher $(CFLAGS) $(WARN) -std=gnu11 -o $@ tests/backup_sched_test.c $(BKDISK_SRC) build/obj/vault/monocypher.o -lpthread
	./$@ || { rm -f $@; exit 1; }
