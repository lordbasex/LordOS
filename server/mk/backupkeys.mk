# The key set of encrypted backups (src/vault/bkset.c, in lord-vault; docs/BACKUP-KEYS.md section 4), against vectors that another program made
# (tests/bkset_vectors.py), and hostile sets
BKSET_SRC := src/vault/both.c src/vault/vfile.c src/vault/vjson.c src/vault/vcrypto.c src/pkg/crypto.c
BKSET_CC = $(CC) $(CPPFLAGS) $(VAULT_CPP) $(CFLAGS) $(WARN) -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=undefined
build/bkset-test: tests/bkset_test.c tests/bkset_vectors.json tests/import_smem_shim.c src/vault/bkset.c src/vault/bkset.h src/vault/both.h $(BKSET_SRC) build/obj/vault/monocypher.o
	@mkdir -p build
	$(BKSET_CC) -o $@ tests/bkset_test.c tests/import_smem_shim.c src/vault/bkset.c $(BKSET_SRC) build/obj/vault/monocypher.o -lm -lpthread
	./$@ || { rm -f $@; exit 1; }
# 5 s here; by hand, build/bkset-fuzz SECONDS [SEED]
build/bkset-fuzz: tests/bkset_fuzz.c tests/covfuzz.h tests/import_smem_shim.c src/vault/bkset.c src/vault/bkset.h src/vault/both.h $(BKSET_SRC) build/obj/vault/monocypher.o
	@mkdir -p build
	$(BKSET_CC) -DBKS_LOOSE -fsanitize-coverage=trace-pc -o $@ tests/bkset_fuzz.c tests/import_smem_shim.c $(BKSET_SRC) build/obj/vault/monocypher.o -lm -lpthread
	./$@ 5 || { rm -f $@; exit 1; }
test: build/bkset-test build/bkset-fuzz
# the same through the real lord-vault, with the software security key at the other end of a socket (tests/run_suites.sh runs it)
BKW_E2E_SRC := tests/bkways_e2e.c tests/softfido_pair.c src/vault/vclient.c src/vault/vplace.c src/vault/vwire.c src/vault/fidodev.c src/fsops.c src/sec/json.c src/pkg/crypto.c src/vault/smem.c src/vault/vcrypto.c src/vault/p256.c src/vault/cbor.c
build/bkways-e2e: $(BKW_E2E_SRC) ../tests/fido-soft/softfido.c src/vault/vclient.h build/obj/vault/monocypher.o build/lord-vault
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(VAULT_CPP) $(CFLAGS) $(WARN) -std=c11 -o $@ $(BKW_E2E_SRC) build/obj/vault/monocypher.o -lpthread -lm
# and with KEEP_ABSENT, which isn't in what is installed: a lord-vault of its own, beside a copy of the test
build/absent/bkways-e2e: build/bkways-e2e $(LV_SRC) build/obj/vault/vstb.o build/obj/vault/lists.o $(VAULT_HDR)
	@mkdir -p build/absent
	$(CC) $(CPPFLAGS) $(VAULT_CPP) $(CFLAGS) $(WARN) -std=c11 -DBKW_ABSENT -o build/absent/lord-vault $(LV_SRC) build/obj/vault/monocypher.o build/obj/vault/vstb.o build/obj/vault/lists.o -lpthread -lm
	chmod g-w build/absent/lord-vault
	cp build/bkways-e2e $@
test: build/bkways-e2e build/absent/bkways-e2e
# the key set's files, on this computer and on the disks: every step fails
build/bkfiles-test: tests/bkfiles_test.c src/backup/bkfiles.c src/backup/bkfiles.h src/sec/json.c src/pkg/crypto.c
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -DBKF_TEST -fsanitize=address,undefined -fno-sanitize-recover=undefined -o $@ tests/bkfiles_test.c src/backup/bkfiles.c src/sec/json.c src/pkg/crypto.c
	./$@ || { rm -f $@; exit 1; }
test: build/bkfiles-test
# the key sets in lord-server, with the real lord-vault. The list of the security keys is the test's: vault/fidodev.c isn't linked (tests/run_suites.sh runs it)
BKO_SRC = tests/bkopen_test.c tests/softfido_pair.c src/backup/bkopen.c src/backup/bkfiles.c src/backup/age.c src/backup/engine.c src/backup/store.c src/backup/crypt.c \
          src/share/shserved.c \
          $(filter-out src/vault/fidodev.c,$(VC_SRC)) src/vault/smem.c src/vault/vcrypto.c src/vault/p256.c src/vault/cbor.c \
          $(filter-out $(VC_SRC) src/vault/smem.c src/vault/vcrypto.c src/pkg/crypto.c,src/vault/bkset.c $(BKSET_SRC))
build/bkopen-test: $(BKO_SRC) ../tests/fido-soft/softfido.c src/backup/bkopen.h src/backup/bkfiles.h src/backup/store.h build/obj/vault/monocypher.o build/lord-vault
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(VAULT_CPP) $(CFLAGS) $(WARN) -std=c11 -DBKO_OPEN_S=3.0 -o $@ $(BKO_SRC) build/obj/vault/monocypher.o -lpthread -lm
test: build/bkopen-test
# all of it, from Backups' settings to the files that come back, on three computers that share a disk (tests/backup_keys_test.c; tests/run_suites.sh runs it)
BKKEYS_SRC = tests/backup_keys_test.c tests/softfido_pair.c src/backup/bkclisrv.c src/backup/bkopen.c src/backup/age.c src/backup/engine.c src/backup/store.c src/backup/crypt.c \
             $(filter-out tests/bkopen_stub.c src/backup/engine.c src/backup/store.c src/backup/age.c src/backup/crypt.c,$(BKDISK_SRC)) \
             $(filter-out src/vault/fidodev.c $(BKDISK_SRC),$(VC_SRC)) src/vault/smem.c src/vault/vcrypto.c src/vault/p256.c src/vault/cbor.c
build/backup-keys-test: $(BKKEYS_SRC) ../tests/fido-soft/softfido.c src/backup/backup.c $(wildcard src/backup/*.h) build/obj/vault/monocypher.o build/lord-vault build/lordos-backup
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(VAULT_CPP) $(CFLAGS) $(WARN) -std=gnu11 $(BKKEYS_DEF) -Wl,--wrap=fsops_allowed -o $@ $(BKKEYS_SRC) build/obj/vault/monocypher.o -lpthread -lm
test: build/backup-keys-test
BKKEYS_DEF = -DBKO_TEST -DBKO_TOLD_S=4.0 -DBC_OPEN_MS=1500
# a destination that only restores, or is removed, from the middle of a job: its folder doesn't change any more; and everything at once
# (tests/backup_gate_test.c; tests/run_suites.sh runs it)
BKGATE_DEPS = $(BKKEYS_SRC) tests/backup_gate_test.c ../tests/fido-soft/softfido.c src/backup/backup.c $(wildcard src/backup/*.h) build/obj/vault/monocypher.o build/lord-vault
BKGATE_CC = $(CC) $(CPPFLAGS) $(VAULT_CPP) $(CFLAGS) $(WARN) -std=gnu11 $(BKKEYS_DEF) -DBK_GATE_TEST -Wl,--wrap=fsops_allowed
BKGATE_IN = tests/backup_gate_test.c $(filter-out tests/backup_keys_test.c,$(BKKEYS_SRC)) build/obj/vault/monocypher.o -lpthread -lm
build/backup-gate-test: $(BKGATE_DEPS)
	@mkdir -p build
	$(BKGATE_CC) -o $@ $(BKGATE_IN)
test: build/backup-gate-test
# the same under ThreadSanitizer, and under the address and undefined behaviour ones (minutes, so not in `test`)
.PHONY: backup-gate-san
backup-gate-san: build/backup-gate-tsan build/backup-gate-asan
	./build/backup-gate-tsan race 60
	./build/backup-gate-asan race 60
	./build/backup-gate-asan
build/backup-gate-tsan: $(BKGATE_DEPS)
	@mkdir -p build
	$(BKGATE_CC) -fsanitize=thread -o $@ $(BKGATE_IN)
build/backup-gate-asan: $(BKGATE_DEPS)
	@mkdir -p build
	$(BKGATE_CC) -fsanitize=address,undefined -fno-sanitize-recover=undefined -o $@ $(BKGATE_IN)
# who may ask how encrypted backups open, in lord.backup itself: not an agent, and not somebody who watches from afar
build/backup-js-test: tests/backup_js_test.c src/ui/js_backup.c src/ui/js_backup.h src/backup/backup.h src/sec/json.c $(QJS_OBJ)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/backup_js_test.c src/ui/js_backup.c $(QJS_OBJ) -lm -lpthread
	./$@ || { rm -f $@; exit 1; }
test: build/backup-js-test
