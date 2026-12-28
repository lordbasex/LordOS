# The settings of Backups' jobs (tests/backup_jobs_test.c; src/backup/jobs.c, samedisk.c, docs/BACKUP-JOBS.md 16.2)
BKJOBS_SRC := src/backup/jobs.c src/backup/samedisk.c src/sec/json.c
test: build/backup-jobs-test
build/backup-jobs-test: tests/backup_jobs_test.c $(BKJOBS_SRC) src/backup/jobs.h src/backup/engine.h src/sec/json.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -fsanitize=address,undefined -fno-sanitize-recover=undefined $(WARN) -std=c11 -o $@ tests/backup_jobs_test.c $(BKJOBS_SRC)
	./$@ || { rm -f $@; exit 1; }
