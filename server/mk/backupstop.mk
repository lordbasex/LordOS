# Backups: Stop in every phase, and going on from there (docs/SYSTEM.md "Backups"): tests/backup_stop_test.c
BKSTOP_SRC = src/backup/engine.c src/share/shserved.c src/backup/crypt.c src/backup/store.c src/backup/age.c src/pkg/crypto.c src/fsops.c src/sec/json.c
test: build/backup-stop-test
build/backup-stop-test: tests/backup_stop_test.c $(BKSTOP_SRC) src/backup/engine.h src/backup/bkgate.h src/fsops.h build/obj/vault/monocypher.o
	@mkdir -p build
	$(CC) $(CPPFLAGS) -DBK_GATE_TEST -isystem ../third_party/monocypher $(CFLAGS) $(WARN) -std=c11 -o $@ tests/backup_stop_test.c $(BKSTOP_SRC) build/obj/vault/monocypher.o -lpthread
	./$@ || { rm -f $@; exit 1; }
