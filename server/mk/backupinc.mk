# What of the home a backup job copies (tests/backup_include_test.c; src/backup/engine.c, docs/BACKUP-JOBS.md 16.5)
test: build/backup-include-test
build/backup-include-test: tests/backup_include_test.c src/backup/engine.c src/share/shserved.c src/backup/crypt.c src/fsops.c src/backup/engine.h src/backup/crypt.h src/fsops.h \
		build/obj/vault/monocypher.o
	@mkdir -p build
	$(CC) $(CPPFLAGS) -isystem ../third_party/monocypher $(CFLAGS) -fsanitize=address,undefined -fno-sanitize-recover=undefined $(WARN) -std=c11 \
		-o $@ tests/backup_include_test.c src/backup/engine.c src/share/shserved.c src/backup/crypt.c src/fsops.c build/obj/vault/monocypher.o -lpthread
	./$@ || { rm -f $@; exit 1; }
