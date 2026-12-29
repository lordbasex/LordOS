# What of the home a backup job copies (tests/backup_include_test.c; src/backup/engine.c, docs/BACKUP-JOBS.md 16.5). Twice: all of it
# under ASan and UBSan, and two backups at once under ThreadSanitizer, which can't share a program with the first
BKINC_SRC := src/backup/engine.c src/share/shserved.c src/backup/crypt.c src/backup/store.c src/backup/age.c src/pkg/crypto.c src/fsops.c src/sec/json.c
BKINC_DEP := tests/backup_include_test.c $(BKINC_SRC) src/backup/engine.h src/backup/vmmeta.h src/backup/crypt.h src/fsops.h src/sec/json.h build/obj/vault/monocypher.o
test: build/backup-include-test build/backup-include-tsan
build/backup-include-test: $(BKINC_DEP)
	@mkdir -p build
	$(CC) $(CPPFLAGS) -isystem ../third_party/monocypher $(CFLAGS) -fsanitize=address,undefined -fno-sanitize-recover=undefined $(WARN) -std=c11 -DUSE_EVERY_MS=0 \
		-o $@ tests/backup_include_test.c $(BKINC_SRC) build/obj/vault/monocypher.o -lpthread
	./$@ || { rm -f $@; exit 1; }
build/backup-include-tsan: $(BKINC_DEP)
	@mkdir -p build
	$(CC) $(CPPFLAGS) -isystem ../third_party/monocypher $(CFLAGS) -fsanitize=thread $(WARN) -std=c11 -DUSE_EVERY_MS=0 \
		-o $@ tests/backup_include_test.c $(BKINC_SRC) build/obj/vault/monocypher.o -lpthread
	./$@ threads || { rm -f $@; exit 1; }
