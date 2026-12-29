# A destination that isn't as the engine left it (tests/backup_odd_test.c; src/backup/engine.c): links in the place of its own folders, a
# folder changed while it copies, names that aren't dates, a disk that fails at the end, two LordOS at once
BKODD_SRC := src/backup/engine.c src/share/shserved.c src/backup/crypt.c src/backup/store.c src/backup/age.c src/pkg/crypto.c src/fsops.c src/sec/json.c
test: build/backup-odd-test
build/backup-odd-test: tests/backup_odd_test.c $(BKODD_SRC) src/backup/engine.h src/backup/vmmeta.h src/backup/crypt.h src/fsops.h src/sec/json.h build/obj/vault/monocypher.o
	@mkdir -p build
	$(CC) $(CPPFLAGS) -isystem ../third_party/monocypher $(CFLAGS) -fsanitize=address,undefined -fno-sanitize-recover=undefined $(WARN) -std=c11 -DUSE_EVERY_MS=0 \
		-Wl,--wrap=syncfs,--wrap=fsync -o $@ tests/backup_odd_test.c $(BKODD_SRC) build/obj/vault/monocypher.o -lpthread
	./$@ || { rm -f $@; exit 1; }
