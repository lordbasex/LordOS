# New encrypted backups (docs/BACKUP-KEYS.md). Files in the age format (src/backup/age.c): its published vectors, a program made from the
# specification and, when it is installed, age itself (tests/age_vectors.py, run by tests/run_suites.sh); and hostile ones
BKAGE_CC = $(CC) $(CPPFLAGS) -isystem ../third_party/monocypher $(CFLAGS) $(WARN) -std=c11
BKAGE_SAN := -g -fsanitize=address,undefined -fno-sanitize-recover=undefined
build/age-tool: tests/age_tool.c src/backup/age.c src/backup/age.h src/pkg/crypto.c build/obj/vault/monocypher.o
	@mkdir -p build
	$(BKAGE_CC) $(BKAGE_SAN) -o $@ tests/age_tool.c src/backup/age.c src/pkg/crypto.c build/obj/vault/monocypher.o
# 5 s here; by hand, build/age-fuzz SECONDS [SEED]
build/age-fuzz: tests/age_fuzz.c tests/covfuzz.h src/backup/age.c src/backup/age.h src/pkg/crypto.c build/obj/vault/monocypher.o
	@mkdir -p build
	$(BKAGE_CC) $(BKAGE_SAN) -fsanitize-coverage=trace-pc -o $@ tests/age_fuzz.c src/pkg/crypto.c build/obj/vault/monocypher.o
	./$@ 5 || { rm -f $@; exit 1; }
test: build/age-tool build/age-fuzz
# The new kind of encrypted backup (src/backup/store.c): with small pieces and segments, so that a small home has all of them
BKSTORE_SRC := src/backup/engine.c src/share/shserved.c src/backup/crypt.c src/backup/store.c src/backup/age.c src/pkg/crypto.c src/fsops.c
build/backup-store-test: tests/backup_store_test.c $(BKSTORE_SRC) src/backup/engine.h src/backup/store.h src/backup/age.h src/fsops.h build/obj/vault/monocypher.o
	@mkdir -p build
	$(BKAGE_CC) $(BKAGE_SAN) -DBST_TEST -DBST_OWN=300000 -DBST_PACK=1000000 -DBST_PART=8000000 '-DHOLE=(1<<20)' -DSEG_LEAST=4 -DSEG_EACH=8 -DUSE_EVERY_MS=0 \
		-o $@ tests/backup_store_test.c $(BKSTORE_SRC) build/obj/vault/monocypher.o -lpthread
	./$@ || { rm -f $@; exit 1; }
test: build/backup-store-test
# The power goes at each moment, on real file systems: tests/backup_powerlog.sh runs it in a virtual machine of its own (minutes, so not in `test`)
build/backup-powerlog-test: tests/backup_powerlog_test.c tests/backup_store_test.c $(BKSTORE_SRC) src/backup/bkfiles.c src/backup/bkfiles.h src/backup/engine.h src/backup/store.h src/backup/age.h build/obj/vault/monocypher.o
	@mkdir -p build
	$(BKAGE_CC) -g -DBST_TEST -DBST_OWN=300000 -DBST_PACK=1000000 -DBST_PART=8000000 '-DHOLE=(1<<20)' -DSEG_LEAST=4 -DSEG_EACH=8 -DUSE_EVERY_MS=0 \
		-Wno-unused-function -o $@ tests/backup_powerlog_test.c $(BKSTORE_SRC) src/backup/bkfiles.c src/sec/json.c build/obj/vault/monocypher.o -lpthread
# What somebody can write in its folder. 5 s here; by hand, build/backup-store-fuzz SECONDS [SEED]
build/backup-store-fuzz: tests/backup_store_fuzz.c tests/covfuzz.h $(BKSTORE_SRC) src/backup/engine.h src/backup/store.h src/backup/age.h build/obj/vault/monocypher.o
	@mkdir -p build
	$(BKAGE_CC) $(BKAGE_SAN) -fsanitize-coverage=trace-pc -o $@ tests/backup_store_fuzz.c $(filter-out src/backup/store.c,$(BKSTORE_SRC)) build/obj/vault/monocypher.o -lpthread
	./$@ 5 || { rm -f $@; exit 1; }
test: build/backup-store-fuzz
