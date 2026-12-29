# Backups with several jobs and destinations (tests/backup_sched_test.c; src/backup/backup.c, docs/BACKUP-JOBS.md 16.4, 16.5).
# BKDISK_SRC: mk/backupdisk.mk. The clock, the calls that read or write a disk and the engine's entry are wrapped.
BKSCHED_WRAP := time clock_gettime stat lstat statvfs access realpath opendir mkdir rename unlink fopen open openat mkdirat write fsync link unlinkat syncfs copy_file_range fsops_allowed bk_snapshot bkj_source_check
BKSCHED_DEPS := tests/backup_sched_test.c tests/fd_path.h src/backup/backup.c $(BKDISK_SRC) src/backup/backup.h src/backup/engine.h src/backup/jobs.h src/backup/crypt.h src/fsops.h \
	tests/fixtures/backup-status-jobs.json $(BKT_OBJ)
BKSCHED_CC = $(CC) $(CPPFLAGS) -isystem ../third_party/monocypher $(CFLAGS) $(WARN) -std=gnu11 $(patsubst %,-Wl$(bkdisk_comma)--wrap=%,$(BKSCHED_WRAP))
BKSCHED_IN = tests/backup_sched_test.c $(BKDISK_SRC) $(BKT_OBJ) -lpthread
test: build/backup-sched-test
build/backup-sched-test: $(BKSCHED_DEPS)
	@mkdir -p build
	$(BKSCHED_CC) -o $@ $(BKSCHED_IN)
	./$@ || { rm -f $@; exit 1; }

# the same under ThreadSanitizer, and under the address and undefined behaviour ones (minutes, so not in `test`)
.PHONY: backup-sched-san
backup-sched-san: build/backup-sched-tsan build/backup-sched-asan
	LORD_TEST_STRIDE=6 ./build/backup-sched-tsan
	LORD_TEST_STRIDE=3 ./build/backup-sched-asan
build/backup-sched-tsan: $(BKSCHED_DEPS)
	@mkdir -p build
	$(BKSCHED_CC) -fsanitize=thread -o $@ $(BKSCHED_IN)
build/backup-sched-asan: $(BKSCHED_DEPS)
	@mkdir -p build
	$(BKSCHED_CC) -fsanitize=address,undefined -fno-sanitize-recover=undefined -o $@ $(BKSCHED_IN)

# the real lord.backup in a headless lord-server-test, in user and mount namespaces of its own
.PHONY: e2e-backup-jobs
e2e-backup-jobs: build/lord-server-test
	python3 tests/backup_jobs_e2e.py

# back to an older LordOS and here again, with that one's own lord-server: OLD=<its server folder, built> (the script says how)
.PHONY: e2e-backup-downgrade
e2e-backup-downgrade: build/lord-server-test
	python3 tests/backup_downgrade_e2e.py

# a job's folders of other disks, and a destination on a disk that the system opens (docs/BACKUP-JOBS.md 17): the same harness with cases of its own, tests/backup_outside_cases.h. place.c's
# functions are made up there
BKOUTSIDE_SRC := $(filter-out src/backup/place.c,$(BKDISK_SRC))
BKOUTSIDE_DEPS = $(BKSCHED_DEPS) tests/backup_outside_cases.h src/backup/runsrc.h src/backup/place.h
BKOUTSIDE_CC = $(BKSCHED_CC) -DBK_OTHER_CASES='"backup_outside_cases.h"'
test: build/backup-outside-test
build/backup-outside-test: $(BKOUTSIDE_DEPS)
	@mkdir -p build
	$(BKOUTSIDE_CC) -o $@ tests/backup_sched_test.c $(BKOUTSIDE_SRC) $(BKT_OBJ) -lpthread
	./$@ || { rm -f $@; exit 1; }
.PHONY: backup-outside-san
backup-outside-san: $(BKOUTSIDE_DEPS)
	$(BKOUTSIDE_CC) -fsanitize=address,undefined -fno-sanitize-recover=undefined -o build/backup-outside-asan tests/backup_sched_test.c $(BKOUTSIDE_SRC) $(BKT_OBJ) -lpthread
	./build/backup-outside-asan
	$(BKOUTSIDE_CC) -fsanitize=thread -o build/backup-outside-tsan tests/backup_sched_test.c $(BKOUTSIDE_SRC) $(BKT_OBJ) -lpthread
	./build/backup-outside-tsan
