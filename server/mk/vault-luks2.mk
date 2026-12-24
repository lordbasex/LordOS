# Safes: LordOS's LUKS2 headers (src/vault/luks2.c, docs/ENCRYPTED-DISKS.md). A library with its tests; no
# program links it yet.
LUKS2_SRC := src/vault/luks2.c src/vault/vjson.c src/vault/smem.c src/vault/vcrypto.c src/pkg/crypto.c
LUKS2_HDR := src/vault/luks2.h src/vault/vjson.h src/vault/vcrypto.h src/vault/smem.h src/pkg/crypto.h
# vectors, slots, damaged and hostile headers, cuts at every write (tests/luks2_test.c)
build/luks2-test: tests/luks2_test.c tests/luks2_fixture/cryptsetup-2.7.5-head.bin $(LUKS2_SRC) $(LUKS2_HDR) build/obj/vault/monocypher.o
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(VAULT_CPP) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/luks2_test.c $(LUKS2_SRC) build/obj/vault/monocypher.o -lpthread -lm
	./$@ || { rm -f $@; exit 1; }
test: build/luks2-test
# the same library under lord-vault's sandbox (tests/run_suites.sh runs it)
build/luks2-sandbox-test: tests/luks2_sandbox_test.c $(LUKS2_SRC) $(LUKS2_HDR) src/sec/sandbox.c src/sec/cgroup.c src/sec/sandbox.h build/obj/vault/monocypher.o
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(VAULT_CPP) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/luks2_sandbox_test.c $(LUKS2_SRC) src/sec/sandbox.c src/sec/cgroup.c build/obj/vault/monocypher.o -lpthread -lm
test: build/luks2-sandbox-test
# hostile headers under ASan and UBSan, with small costs; its own mutator, or libFuzzer (clang with its runtime)
LUKS2_SAN := -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined
LUKS2_LOW := -DL2_STRIPES=8u -DL2_ARGON_KIB_MAX=64u -DL2_ARGON_WORK_MAX=256ull -DL2_ARGON_WORK_OPEN=1024ull -DL2_PBKDF2_MAX=2000u -DL2_PBKDF2_OPEN=20000ull -DL2_NEW_KIB_MIN=8u -DL2_STRONG_ITERS=2u
# (the arena is malloc here, so that ASan sees the end of every block; the hashes come from their own object, because
# under the sanitizers they are nine tenths of the time)
build/obj/luks2-fuzz-crypto.o: src/pkg/crypto.c src/pkg/crypto.h
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) -O2 -g $(WARN) -std=c11 -c -o $@ src/pkg/crypto.c
build/obj/luks2-fuzz-monocypher.o: ../third_party/monocypher/monocypher.c ../third_party/monocypher/monocypher.h
	@mkdir -p $(dir $@)
	$(CC) $(LUKS2_SAN) -w -c -o $@ $<
LUKS2_FUZZ := tests/luks2_fuzz.c src/vault/luks2.c src/vault/vjson.c src/vault/vcrypto.c tests/import_smem_shim.c build/obj/luks2-fuzz-crypto.o build/obj/luks2-fuzz-monocypher.o
build/luks2-fuzz: $(LUKS2_FUZZ) $(LUKS2_HDR) $(wildcard tests/luks2_corpus/*)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(VAULT_CPP) $(LUKS2_SAN) $(LUKS2_LOW) $(WARN) -std=c11 -o $@ $(LUKS2_FUZZ) -lpthread -lm
	./$@ || { rm -f $@; exit 1; }
test: build/luks2-fuzz
build/luks2-fuzz-cov: $(LUKS2_FUZZ) $(LUKS2_HDR)
	@mkdir -p build
	clang $(CPPFLAGS) $(VAULT_CPP) $(LUKS2_SAN) -fsanitize=fuzzer $(LUKS2_LOW) -DLIBFUZZER $(WARN) -std=c11 -o $@ $(LUKS2_FUZZ) -lpthread -lm
