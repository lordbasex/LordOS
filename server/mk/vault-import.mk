# Importing/exporting passwords (src/vault/vimport.c, csvp.c, kdbx.c, xmlmini.c; docs/PASSWORDS.md).
# The test uses smem over malloc (tests/import_smem_shim.c) so ASan/LSan see every block.
IMPORT_SRC := src/vault/vimport.c src/vault/csvp.c src/vault/kdbx.c src/vault/twofish.c src/vault/xmlmini.c
IMPORT_HDR := src/vault/vimport.h src/vault/csvp.h src/vault/kdbx.h src/vault/twofish.h src/vault/xmlmini.h src/vault/vjson.h src/vault/smem.h src/vault/vstb.h src/vault/vcrypto.h
IMPORT_SAN := $(shell echo 'int main(void){return 0;}' | $(CC) -fsanitize=address,undefined -x c - -o /dev/null 2>/dev/null && echo -fsanitize=address,undefined -fno-omit-frame-pointer)
build/import-test: tests/import_test.c tests/import_smem_shim.c $(IMPORT_SRC) $(IMPORT_HDR) src/vault/vjson.c src/vault/vcrypto.c src/pkg/crypto.c build/obj/vault/vstb.o build/obj/vault/monocypher.o
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(VAULT_CPP) $(CFLAGS) $(WARN) $(IMPORT_SAN) -std=c11 -o $@ tests/import_test.c tests/import_smem_shim.c $(IMPORT_SRC) \
	    src/vault/vjson.c src/vault/vcrypto.c src/pkg/crypto.c build/obj/vault/vstb.o build/obj/vault/monocypher.o -lm
	./$@ || { rm -f $@; exit 1; }
test: build/import-test
# The KDBX 4.1 writer (src/vault/kdbxw.c; docs/PASSWORDS-KDBX.md). Not in lord-vault yet: Passwords still keeps its .lvault.
KDBXW_DEP := src/vault/kdbx.c src/vault/twofish.c src/vault/xmlmini.c src/vault/vimport.c src/vault/csvp.c src/vault/vjson.c src/vault/vcrypto.c src/pkg/crypto.c \
             build/obj/vault/vstb.o build/obj/vault/monocypher.o
KDBXW_HDR := src/vault/kdbxw.c src/vault/kdbxw.h tests/kdbxw_v3.h tests/covfuzz.h $(IMPORT_HDR)
KDBXW_SAN = $(if $(IMPORT_SAN),$(IMPORT_SAN) -fno-sanitize-recover=undefined)
KDBXW_CC = $(CC) $(CPPFLAGS) $(VAULT_CPP) $(CFLAGS) $(WARN) -std=c11
build/kdbxw-test: tests/kdbxw_test.c tests/import_smem_shim.c $(KDBXW_DEP) $(KDBXW_HDR)
	@mkdir -p build
	$(KDBXW_CC) $(KDBXW_SAN) -o $@ tests/kdbxw_test.c tests/import_smem_shim.c $(KDBXW_DEP) -lm
	./$@ || { rm -f $@; exit 1; }
# the same over the real secrets arena, counting the calls to the libc heap
build/kdbxw-arena-test: tests/kdbxw_test.c src/vault/smem.c $(KDBXW_DEP) $(KDBXW_HDR)
	@mkdir -p build
	$(KDBXW_CC) -DKDBXW_ARENA -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc -o $@ tests/kdbxw_test.c src/vault/smem.c $(KDBXW_DEP) -lm -lpthread
	./$@ || { rm -f $@; exit 1; }
# AES-256-CBC with the processor's instructions and with the tables: published vectors, and one against the other
build/aescbc-test: tests/aescbc_test.c src/vault/vcrypto.c src/vault/vcrypto.h src/pkg/crypto.c
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) $(KDBXW_SAN) -std=c11 -o $@ tests/aescbc_test.c src/vault/vcrypto.c src/pkg/crypto.c
	./$@ || { rm -f $@; exit 1; }
test: build/aescbc-test
# Twofish against its authors' answers, with the processor's vectors and without; all their turns: build/twofish-test all
build/twofish-test: tests/twofish_test.c src/vault/twofish.c src/vault/twofish.h src/pkg/crypto.c
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) $(KDBXW_SAN) -std=c11 -o $@ tests/twofish_test.c src/vault/twofish.c src/pkg/crypto.c tests/import_smem_shim.c
	./$@ || { rm -f $@; exit 1; }
test: build/twofish-test
# makes, rewrites and lists files for tests/kdbxw_cli.sh, which asks keepassxc-cli about them (run by tests/run_suites.sh)
build/kdbxw-tool: tests/kdbxw_tool.c src/vault/kdbxmap.c src/vault/kdbxmap.h src/vault/kdbxw.c src/vault/vmodel.c src/vault/vmodel.h src/vault/smem.c src/vault/totp.c $(KDBXW_DEP) $(KDBXW_HDR) src/vault/totp.h
	@mkdir -p build
	$(KDBXW_CC) -o $@ tests/kdbxw_tool.c src/vault/kdbxmap.c src/vault/kdbxw.c src/vault/vmodel.c src/vault/smem.c src/vault/totp.c $(KDBXW_DEP) -lm -lpthread
# fuzzing: 5 s here; by hand, build/kdbxw-fuzz SECONDS [SEED]
build/kdbxw-fuzz: tests/kdbxw_fuzz.c tests/import_smem_shim.c $(KDBXW_DEP) $(KDBXW_HDR)
	@mkdir -p build
	$(KDBXW_CC) $(KDBXW_SAN) -fsanitize-coverage=trace-pc -o $@ tests/kdbxw_fuzz.c tests/import_smem_shim.c $(KDBXW_DEP) -lm
	./$@ 5 || { rm -f $@; exit 1; }
test: build/kdbxw-test build/kdbxw-arena-test build/kdbxw-tool build/kdbxw-fuzz
# Passwords' items in a .kdbx and back, and merging (src/vault/kdbxmap.c)
build/kdbxmap-test: tests/kdbxmap_test.c tests/import_smem_shim.c src/vault/kdbxmap.c src/vault/kdbxmap.h src/vault/kdbxw.c src/vault/vmodel.c src/vault/vmodel.h src/vault/totp.c $(KDBXW_DEP) $(KDBXW_HDR)
	@mkdir -p build
	$(KDBXW_CC) $(KDBXW_SAN) -o $@ tests/kdbxmap_test.c tests/import_smem_shim.c src/vault/kdbxmap.c src/vault/kdbxw.c src/vault/vmodel.c src/vault/totp.c $(KDBXW_DEP) -lm
	./$@ || { rm -f $@; exit 1; }
test: build/kdbxmap-test
# nothing typed disappears when two versions of a file are joined: the cases of the review of 2026-12-26, and stories at random (always
# the same) with two computers, another program and clocks that are wrong. About a minute here; 6,000 stories in test-full;
# by hand, build/kdbxmerge-test STORIES [FIRST]
KDBXMERGE_SRC := tests/kdbxmerge_test.c tests/import_smem_shim.c src/vault/kdbxmap.c src/vault/kdbxw.c src/vault/vmodel.c src/vault/totp.c
build/kdbxmerge-test: $(KDBXMERGE_SRC) src/vault/kdbxmap.h src/vault/vmodel.h $(KDBXW_DEP) $(KDBXW_HDR)
	@mkdir -p build
	$(KDBXW_CC) $(KDBXW_SAN) -Wl,--wrap=vc_random -o $@ $(KDBXMERGE_SRC) $(KDBXW_DEP) -lm
	./$@ 250 || { rm -f $@; exit 1; }
build/kdbxmerge-long: $(KDBXMERGE_SRC) src/vault/kdbxmap.h src/vault/vmodel.h $(KDBXW_DEP) $(KDBXW_HDR)
	@mkdir -p build
	$(KDBXW_CC) -Wl,--wrap=vc_random -o $@ $(KDBXMERGE_SRC) $(KDBXW_DEP) -lm
	for i in 1000 2500 4000 5500; do ./$@ 1500 $$i & p="$$p $$!"; done; for x in $$p; do wait $$x || r=1; done; [ -z "$$r" ] || { rm -f $@; exit 1; }
test: build/kdbxmerge-test
test-full: build/kdbxmerge-long
# hostile files read as items, and two of them merged: 5 s here; by hand, build/kdbxmap-fuzz SECONDS [SEED]
build/kdbxmap-fuzz: tests/kdbxmap_fuzz.c tests/covfuzz.h tests/import_smem_shim.c src/vault/kdbxmap.c src/vault/kdbxmap.h src/vault/kdbxw.c src/vault/vmodel.c src/vault/vmodel.h src/vault/totp.c $(KDBXW_DEP) $(KDBXW_HDR)
	@mkdir -p build
	$(KDBXW_CC) $(KDBXW_SAN) -fsanitize-coverage=trace-pc -o $@ tests/kdbxmap_fuzz.c tests/import_smem_shim.c src/vault/kdbxmap.c src/vault/kdbxw.c src/vault/vmodel.c src/vault/totp.c $(KDBXW_DEP) -lm
	./$@ 5 || { rm -f $@; exit 1; }
test: build/kdbxmap-fuzz
# the security key's and the recovery key's ways into a .kdbx (src/vault/kways.c). KW_LOW: a password's cost that thousands of tries can pay, only in the tests
KW_LOW := -DKW_KIB_MIN=8 -DKW_WORK_MIN=16
build/kways-test: tests/kways_test.c tests/kways_vectors.h tests/import_smem_shim.c src/vault/kways.c src/vault/both.c src/vault/both.h src/vault/kways.h src/vault/kdbxw.c $(KDBXW_DEP) $(KDBXW_HDR)
	@mkdir -p build
	$(KDBXW_CC) $(KDBXW_SAN) $(KW_LOW) -DKWAYS_TEST -o $@ tests/kways_test.c tests/import_smem_shim.c src/vault/kways.c src/vault/both.c src/vault/kdbxw.c $(KDBXW_DEP) -lm
	./$@ || { rm -f $@; exit 1; }
test: build/kways-test
# the one gate of every key derivation: the turn, the memory, the work (src/vault/kdfgate.c)
build/kdfgate-test: tests/kdfgate_test.c src/vault/kdfgate.c src/vault/kdfgate.h src/vault/smem.c src/vault/kdbx.c $(KDBXW_DEP) $(KDBXW_HDR)
	@mkdir -p build
	$(KDBXW_CC) -o $@ tests/kdfgate_test.c src/vault/kdfgate.c src/vault/smem.c $(KDBXW_DEP) -lpthread -lm
	./$@ || { rm -f $@; exit 1; }
test: build/kdfgate-test
# changing how a .kdbx vault opens, with a failure at every step (src/vault/vkdbx.c change_keys, with vplace.c)
VKT_SRC := tests/vkdbx_test.c tests/import_smem_shim.c src/vault/vault.c src/vault/keyring.c src/vault/kdfgate.c src/vault/mailkeys.c src/vault/safevault.c src/vault/luks2.c src/vault/vimport.c src/vault/csvp.c src/vault/kdbx.c src/vault/twofish.c \
  src/vault/xmlmini.c src/vault/vmove.c src/vault/kdbxmap.c src/vault/kdbxw.c src/vault/kways.c src/vault/both.c src/vault/qr.c src/vault/secretsvc.c src/vault/dbus.c src/vault/vcrypto.c \
  src/vault/vjson.c src/vault/vfile.c src/vault/vmodel.c src/vault/vgen.c src/vault/totp.c src/vault/vwire.c src/vault/vplace.c src/vault/vlist.c src/fsops.c src/sec/json.c \
  src/sec/sandbox.c src/sec/cgroup.c src/pkg/crypto.c
build/vkdbx-test: $(VKT_SRC) src/vault/vkdbx.c build/obj/vault/monocypher.o build/obj/vault/vstb.o build/obj/vault/lists.o $(wildcard src/vault/*.h) src/fsops.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(VAULT_CPP) $(CFLAGS) $(WARN) -std=c11 -DVKDBX_TEST -DVPLACE_TEST $(KW_LOW) -Dmain=vault_test_main_ -c -o build/vkt_vault.o src/vault/vault.c
	$(CC) $(CPPFLAGS) $(VAULT_CPP) $(CFLAGS) $(WARN) -std=c11 $(KDBXW_SAN) -DVKDBX_TEST -DVPLACE_TEST $(KW_LOW) $(foreach f,fsync unlink unlinkat rename renameat syscall,-Wl$(comma)--wrap=$(f)) -o $@ $(filter-out src/vault/vault.c,$(VKT_SRC)) build/vkt_vault.o build/obj/vault/monocypher.o build/obj/vault/vstb.o build/obj/vault/lists.o -lpthread -lm
	./$@ || { rm -f $@; exit 1; }
test: build/vkdbx-test
