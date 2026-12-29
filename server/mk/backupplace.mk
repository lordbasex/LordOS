# Backups: the folders outside the home and the disks to write on (src/backup/place.c), and what goes next with several workers
# (src/backup/workers.c); docs/BACKUP-JOBS.md 17.3 and 17.6. workers.c isn't in lord-server yet (BACKUP_SRC): nothing calls it until
# each destination has its thread. tests/run_suites.sh runs both: backup-place-test makes a user and a mount namespace, and says so when it can't.
BKPLACE_WRAP := fopen fstat fstatfs syscall statx realpath readlink mkdirat openat faccessat
BKPLACE_SRC := src/backup/place.c src/backup/workers.c src/backup/engine.c src/backup/crypt.c src/backup/store.c src/backup/age.c src/pkg/crypto.c src/sec/json.c src/share/shserved.c src/safe/safelist.c src/fsops.c
BKPLACE_HDR := src/backup/place.h src/backup/workers.h src/backup/engine.h src/errcode.h src/safe/safelist.h
bkplace_comma := ,
test: build/backup-place-test build/backup-workers-test
build/backup-place-test: tests/backup_place_test.c $(BKPLACE_SRC) $(BKPLACE_HDR) $(BKT_OBJ)
	@mkdir -p build
	$(CC) $(CPPFLAGS) -isystem ../third_party/monocypher $(CFLAGS) -fsanitize=address,undefined -fno-sanitize-recover=undefined $(WARN) -std=gnu11 \
		$(patsubst %,-Wl$(bkplace_comma)--wrap=%,$(BKPLACE_WRAP)) -o $@ tests/backup_place_test.c $(BKPLACE_SRC) $(BKT_OBJ) -lpthread
build/backup-workers-test: tests/backup_workers_test.c src/backup/workers.c src/backup/workers.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -fsanitize=address,undefined -fno-sanitize-recover=undefined $(WARN) -std=c11 -o $@ tests/backup_workers_test.c src/backup/workers.c
