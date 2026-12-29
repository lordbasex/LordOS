# Backups: a job's folders of other disks, from the settings to a backup and back (src/backup/runsrc.c; docs/BACKUP-JOBS.md 17). The disks are made up in the test
BKRUNSRC_SRC := src/backup/runsrc.c $(BKJOBS_SRC)
test: build/backup-runsrc-test
build/backup-runsrc-test: tests/backup_runsrc_test.c $(BKRUNSRC_SRC) src/backup/runsrc.h src/backup/place.h src/backup/jobs.h src/backup/engine.h src/errcode.h $(BKT_OBJ)
	@mkdir -p build
	$(CC) $(CPPFLAGS) -isystem ../third_party/monocypher $(CFLAGS) -fsanitize=address,undefined -fno-sanitize-recover=undefined $(WARN) -std=gnu11 -Wl,--wrap=fsops_allowed \
		-o $@ tests/backup_runsrc_test.c $(BKRUNSRC_SRC) $(BKT_OBJ) -lpthread
	./$@ || { rm -f $@; exit 1; }
