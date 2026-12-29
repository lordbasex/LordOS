# The settings of Backups' jobs (tests/backup_jobs_test.c; src/backup/jobs.c, samedisk.c, docs/BACKUP-JOBS.md 16.2).
# engine.c, with what it needs, for bk_rel_valid. stat is wrapped: the made-up disks of the same-disk test
BKJOBS_SRC := src/backup/jobs.c src/backup/samedisk.c src/backup/bkfiles.c src/sec/json.c src/backup/engine.c src/share/shserved.c src/backup/crypt.c src/backup/store.c src/backup/age.c src/pkg/crypto.c src/fsops.c
test: build/backup-jobs-test
build/backup-jobs-test: tests/backup_jobs_test.c $(BKJOBS_SRC) src/backup/jobs.h src/backup/engine.h src/backup/crypt.h src/sec/json.h src/fsops.h src/fsprotect.h \
		tests/fixtures/backup-status-jobs.json build/obj/vault/monocypher.o
	@mkdir -p build
	$(CC) $(CPPFLAGS) -isystem ../third_party/monocypher $(CFLAGS) -fsanitize=address,undefined -fno-sanitize-recover=undefined $(WARN) -std=c11 -Wl,--wrap=stat \
		-o $@ tests/backup_jobs_test.c $(BKJOBS_SRC) build/obj/vault/monocypher.o -lpthread
	./$@ || { rm -f $@; exit 1; }
