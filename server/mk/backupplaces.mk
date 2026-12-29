# Backups: folders and files outside the home, in the three formats (tests/backup_places_test.c; src/backup/engine.c, store.c; docs/BACKUP-JOBS.md 17).
# Under ASan and UBSan, and three backups at once under ThreadSanitizer
BKPLACES_SRC := src/backup/engine.c src/share/shserved.c src/backup/crypt.c src/backup/store.c src/backup/age.c src/pkg/crypto.c src/fsops.c src/sec/json.c
BKPLACES_DEP := tests/backup_places_test.c $(BKPLACES_SRC) src/backup/engine.h src/backup/store.h src/backup/bkgate.h src/backup/vmmeta.h src/backup/crypt.h src/fsops.h build/obj/vault/monocypher.o
BKPLACES_CC = $(CC) $(CPPFLAGS) -isystem ../third_party/monocypher $(CFLAGS) $(WARN) -std=gnu11 -DBK_GATE_TEST -DUSE_EVERY_MS=0 -DSEG_LEAST=4 -DSEG_EACH=8 \
	-Wl,--wrap=link -Wl,--wrap=linkat -Wl,--wrap=readdir -Wl,--wrap=statvfs -Wl,--wrap=fstatvfs
test: build/backup-places-test build/backup-places-tsan
build/backup-places-test: $(BKPLACES_DEP)
	@mkdir -p build
	$(BKPLACES_CC) -fsanitize=address,undefined -fno-sanitize-recover=undefined -o $@ tests/backup_places_test.c $(BKPLACES_SRC) build/obj/vault/monocypher.o -lpthread
	./$@ || { rm -f $@; exit 1; }
build/backup-places-tsan: $(BKPLACES_DEP)
	@mkdir -p build
	$(BKPLACES_CC) -fsanitize=thread -o $@ tests/backup_places_test.c $(BKPLACES_SRC) build/obj/vault/monocypher.o -lpthread
	./$@ threads || { rm -f $@; exit 1; }
