# Passwords and the system keyring (src/vault, docs/PASSWORDS.md). Monocypher 4.0.2 vendored
# (CC0) in ../third_party/monocypher. Each part adds its tests in mk/vault-*.mk.
MC_DIR := ../third_party/monocypher
VAULT_CPP := -isystem $(MC_DIR)
build/obj/vault/monocypher.o: $(MC_DIR)/monocypher.c $(MC_DIR)/monocypher.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -w -c -o $@ $<
# Monocypher's official vectors (tests/test.c + tests/vectors.h from the release tarball)
build/monocypher-test: $(MC_DIR)/tests/test.c $(MC_DIR)/tests/utils.c $(MC_DIR)/tests/utils.h $(MC_DIR)/tests/vectors.h $(MC_DIR)/monocypher.c $(MC_DIR)/monocypher-ed25519.c
	@mkdir -p build
	$(CC) $(CFLAGS) -w -std=c11 -I$(MC_DIR) -I$(MC_DIR)/tests -o $@ $(MC_DIR)/tests/test.c $(MC_DIR)/tests/utils.c $(MC_DIR)/monocypher.c $(MC_DIR)/monocypher-ed25519.c
	./$@ > build/monocypher-test.log || { cat build/monocypher-test.log; rm -f $@; exit 1; }
	@tail -n 3 build/monocypher-test.log
test: build/monocypher-test
# Common vault primitives (AES, SHA-1, HMAC, HKDF, secrets arena, stb on the arena)
VAULT_BASE := src/vault/smem.c src/vault/vcrypto.c src/pkg/crypto.c
build/obj/vault/vstb.o: src/vault/vstb.c src/vault/vstb.h src/vault/smem.h
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -c -o $@ $<
build/vcrypto-test: tests/vcrypto_test.c $(VAULT_BASE) src/vault/vcrypto.h src/vault/smem.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/vcrypto_test.c $(VAULT_BASE) -lpthread
	./$@ || { rm -f $@; exit 1; }
test: build/vcrypto-test
# Lists embedded in lord-vault (EFF words, common passwords): ../third_party/wordlists
build/obj/vault/lists.o: ../third_party/wordlists/eff_large_wordlist.txt ../third_party/wordlists/10k-most-common.txt
	@mkdir -p build/gen/vault build/obj/vault
	cp ../third_party/wordlists/eff_large_wordlist.txt build/gen/vault/words.txt
	cp ../third_party/wordlists/10k-most-common.txt build/gen/vault/common.txt
	cd build/gen/vault && $(LD) -r -b binary -z noexecstack -o ../../obj/vault/lists.o words.txt common.txt
VAULT_CORE := src/vault/smem.c src/vault/vcrypto.c src/vault/vjson.c src/vault/vfile.c src/vault/vmodel.c src/vault/vgen.c \
              src/vault/totp.c src/vault/vwire.c src/pkg/crypto.c
VAULT_HDR := $(wildcard src/vault/*.h) src/sec/sandbox.h
# format, model, TOTP, generator, JSON and protocol (tests/vault_test.c)
build/vault-test: tests/vault_test.c $(VAULT_CORE) build/obj/vault/monocypher.o build/obj/vault/lists.o $(VAULT_HDR)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(VAULT_CPP) $(CFLAGS) $(WARN) -std=c11 -Wl,--wrap=getrandom -o $@ tests/vault_test.c $(VAULT_CORE) build/obj/vault/monocypher.o build/obj/vault/lists.o -lpthread -lm
	./$@ || { rm -f $@; exit 1; }
test: build/vault-test
# lord-vault: the confined Passwords and keyring helper (src/vault/vault.c)
LV_SRC := $(VAULT_CORE) src/vault/vault.c src/vault/keyring.c src/vault/mailkeys.c src/vault/safevault.c src/vault/luks2.c src/vault/vimport.c src/vault/csvp.c src/vault/kdbx.c src/vault/twofish.c src/vault/xmlmini.c \
          src/vault/vkdbx.c src/vault/vmove.c src/vault/vlist.c src/vault/kdbxmap.c src/vault/kdbxw.c src/vault/kways.c src/vault/both.c \
          src/vault/qr.c src/vault/ctap2.c src/vault/p256.c src/vault/cbor.c src/vault/secretsvc.c src/vault/dbus.c \
          src/sec/sandbox.c src/sec/cgroup.c
build/lord-vault: $(LV_SRC) build/obj/vault/monocypher.o build/obj/vault/vstb.o build/obj/vault/lists.o $(VAULT_HDR)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(VAULT_CPP) $(CFLAGS) $(WARN) -std=c11 -o $@ $(LV_SRC) build/obj/vault/monocypher.o build/obj/vault/vstb.o build/obj/vault/lists.o -lpthread -lm
	chmod g-w $@
# (only when all its parts are there, so the tree always builds)
LV_READY := $(and $(wildcard src/vault/secretsvc.c),$(wildcard src/vault/dbus.c),$(wildcard src/vault/vimport.c),$(wildcard src/vault/kdbx.c src/vault/twofish.c),$(wildcard src/vault/csvp.c),$(wildcard src/vault/xmlmini.c))
ifneq ($(LV_READY),)
all: build/lord-vault
endif
# lord-server side: launching lord-vault, its channel and lord.vault (src/vault/vclient.c, src/ui/js_vault.c).
# They are added to build/lord-server as prerequisites ($^ includes them in the link).
VC_OBJ := build/obj/vault/vclient.o build/obj/vault/vplace.o build/obj/vault/vlist.o build/obj/vault/vwire.o build/obj/vault/fidodev.o build/obj/ui/js_vault.o build/obj/ui/vaultch.o
build/lord-server: $(VC_OBJ)
$(VC_OBJ): $(wildcard src/vault/vclient.h src/vault/vplace.h src/vault/vlist.h src/fsops.h src/vault/vwire.h src/vault/fidodev.h src/ui/js_vault.h src/ui/vaultch.h)
# lord-server's side of lord-vault, for the programs below
VC_SRC := src/vault/vclient.c src/vault/vplace.c src/vault/vlist.c src/vault/vwire.c src/vault/fidodev.c src/fsops.c src/sec/json.c src/pkg/crypto.c
# lord-vault end to end with lord-server's client (needs build/lord-vault; does not run by itself)
build/vault-e2e: tests/vault_e2e.c $(VC_SRC) src/vault/vjson.c src/vault/smem.c src/secret/secuse_app.c src/secret/secuse_app.h src/secret/secvault.c src/secret/secvault.h src/secret/secuse.c $(VAULT_HDR) build/lord-vault
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -Wl,--wrap=socketpair -o $@ tests/vault_e2e.c $(VC_SRC) src/vault/vjson.c src/vault/smem.c src/secret/secuse_app.c src/secret/secvault.c src/secret/secuse.c -lpthread
# the keyring op of isolated .lpk apps (src/sec/brokerkr.c) against lord-vault (needs build/lord-vault)
build/brokerkr-e2e: tests/brokerkr_e2e.c src/sec/brokerkr.c $(VC_SRC) src/sec/broker_int.h src/sec/broker.h $(VAULT_HDR) build/lord-vault
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/brokerkr_e2e.c src/sec/brokerkr.c $(VC_SRC) -lpthread
# demo vault for the screenshots (not a test)
build/vault-demo: tests/vault_demo.c $(VC_SRC) src/vault/vjson.c src/vault/smem.c $(VAULT_HDR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/vault_demo.c $(VC_SRC) src/vault/vjson.c src/vault/smem.c -lpthread
# the list of vaults: its text, any bytes at all, and what the start does with it (src/vault/vlist.c)
build/vlist-test: tests/vlist_test.c src/vault/vlist.c src/vault/vlist.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=undefined -o $@ tests/vlist_test.c src/vault/vlist.c
	./$@ || { rm -f $@; exit 1; }
test: build/vlist-test
# where the vault is and saving it there, lord-server's side (src/vault/vplace.c), with a kill at every step
VPLACE_SRC := src/vault/vplace.c src/vault/vlist.c src/vault/vwire.c src/fsops.c src/sec/json.c src/pkg/crypto.c
build/vplace-test: tests/vplace_test.c $(VPLACE_SRC) src/vault/vplace.h src/vault/vwire.h src/fsops.h src/sec/json.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -DVPLACE_TEST -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=undefined -o $@ tests/vplace_test.c $(VPLACE_SRC) -lpthread
	./$@ || { rm -f $@; exit 1; }
test: build/vplace-test
# several vaults: the list, each one's folder, the way back from an earlier version, with a kill at every step
build/vplaces-test: tests/vplaces_test.c tests/test_home.h $(VPLACE_SRC) src/vault/vplace.h src/vault/vlist.h src/vault/vwire.h src/fsops.h src/sec/json.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -DVPLACE_TEST -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=undefined -o $@ tests/vplaces_test.c $(VPLACE_SRC) -lpthread
	./$@ || { rm -f $@; exit 1; }
test: build/vplaces-test
# what comes from each vault's lord-vault as JavaScript has it, with stand-ins that lie
VCH_SRC := tests/vaultch_test.c src/ui/vaultch.c src/vault/vwire.c
build/vaultch-test: $(VCH_SRC) src/ui/vaultch.h src/vault/vclient.h src/vault/vwire.h $(QJS_OBJ)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=undefined -o $@ $(VCH_SRC) $(QJS_OBJ) -lm -lpthread
	./$@ || { rm -f $@; exit 1; }
test: build/vaultch-test
# several vaults at once with the real lord-vault (tests/run_suites.sh runs both), and what another vault's process can reach: a
# lord-vault with one request more, in a folder of its own
VES_SRC := tests/vaults_e2e.c $(VC_SRC) src/vault/vjson.c src/vault/smem.c
build/vaults-e2e: $(VES_SRC) tests/test_home.h $(VAULT_HDR) build/lord-vault
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ $(VES_SRC) -lpthread
test: build/vaults-e2e build/probe/vaults-e2e
NOSYNC := tests/nosync.c -Wl,--wrap=fsync,--wrap=fdatasync
build/probe/lord-vault: $(LV_SRC) tests/nosync.c build/obj/vault/monocypher.o build/obj/vault/vstb.o build/obj/vault/lists.o $(VAULT_HDR)
	@mkdir -p build/probe
	$(CC) $(CPPFLAGS) $(VAULT_CPP) $(CFLAGS) $(WARN) -DVAULT_PROBE -std=c11 -o $@ $(LV_SRC) $(NOSYNC) build/obj/vault/monocypher.o build/obj/vault/vstb.o build/obj/vault/lists.o -lpthread -lm
build/probe/vaults-e2e: $(VES_SRC) tests/test_home.h $(VAULT_HDR) build/probe/lord-vault
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -Wno-unused-function -DPROBE -std=c11 -o $@ $(VES_SRC) -lpthread
# an item from one vault to another, with either process killed at each step (vmove.c); `build/probe/vmove-e2e 1000` for a thousand
build/probe/vmove-e2e: tests/vmove_e2e.c tests/nosync.c $(VES_SRC) tests/test_home.h $(VAULT_HDR) build/probe/lord-vault
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -Wno-unused-function -DVMOVE -std=c11 -o $@ tests/vmove_e2e.c $(NOSYNC) $(filter-out tests/vaults_e2e.c,$(VES_SRC)) -lpthread
test: build/probe/vmove-e2e
# a vault made with a security key (simulated), and a touch that comes late
VFT_SRC := $(filter-out src/vault/vault.c src/vault/ctap2.c src/vault/p256.c src/vault/cbor.c,$(LV_SRC))
build/vault-fido-test: tests/vault_fido_test.c $(LV_SRC) build/obj/vault/monocypher.o build/obj/vault/vstb.o build/obj/vault/lists.o $(VAULT_HDR)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(VAULT_CPP) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/vault_fido_test.c $(VFT_SRC) build/obj/vault/monocypher.o build/obj/vault/vstb.o build/obj/vault/lists.o -lpthread -lm
	./$@ || { rm -f $@; exit 1; }
test: build/vault-fido-test
# nothing an item holds is lost when its vault is written, exported or its password changed
VRT_SRC := $(filter-out src/vault/vault.c src/vault/ctap2.c src/vault/p256.c src/vault/cbor.c,$(LV_SRC))
build/vault-roundtrip-test: tests/vault_roundtrip_test.c $(LV_SRC) build/obj/vault/monocypher.o build/obj/vault/vstb.o build/obj/vault/lists.o $(VAULT_HDR)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(VAULT_CPP) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/vault_roundtrip_test.c $(VRT_SRC) build/obj/vault/monocypher.o build/obj/vault/vstb.o build/obj/vault/lists.o -lpthread -lm
	./$@ || { rm -f $@; exit 1; }
test: build/vault-roundtrip-test
# a vault in step with one object of an account: what comes next, with several computers and a phone over one account (docs/PASSWORDS-VAULTS.md 8)
test: build/vcloud-test
VCLOUDP_SRC := src/vault/vcloudp.c src/cloud/cloud_object.c src/pkg/crypto.c
build/vcloud-test: tests/vcloud_test.c $(VCLOUDP_SRC) $(CLOUD_CORE_SRC) src/vault/vcloudp.h $(wildcard src/cloud/*.h)
	@mkdir -p build
	$(CC) $(CPPFLAGS) -DCLOUD_TEST $(CFLAGS) -fsanitize=address,undefined -fno-sanitize-recover=undefined $(WARN) -std=c11 -o $@ tests/vcloud_test.c $(VCLOUDP_SRC) $(CLOUD_CORE_SRC) -lpthread -lcrypt -lm
	./$@ || { rm -f $@; exit 1; }

# …and the rest of it: its threads, its record and the files on their way, against a pretend rclone service. With a real one (its accounts are folders):
# ./build/vcloud-e2e --rclone <program>
test: build/vcloud-e2e
VCLOUD_OBJ := build/obj/vault/vcloud.o build/obj/vault/vcloudp.o build/obj/cloud/cloud_object.o
$(VCLOUD_OBJ): $(wildcard src/vault/vcloud.h src/vault/vcloudp.h src/vault/vplace.h src/cloud/*.h)
build/lord-server: $(VCLOUD_OBJ)
VCLOUD_SRC := src/vault/vcloud.c $(filter-out src/pkg/crypto.c,$(VCLOUDP_SRC)) $(filter-out $(CLOUD_CORE_SRC),$(VPLACE_SRC)) $(CLOUD_CORE_SRC)
build/vcloud-e2e: tests/vcloud_e2e.c tests/test_home.h $(VCLOUD_SRC) src/vault/vcloudp.h src/vault/vcloud.h src/vault/vplace.h $(wildcard src/cloud/*.h)
	@mkdir -p build
	$(CC) $(CPPFLAGS) -DCLOUD_TEST -DVPLACE_TEST $(CFLAGS) -fsanitize=address,undefined -fno-sanitize-recover=undefined $(WARN) -std=c11 -o $@ tests/vcloud_e2e.c $(VCLOUD_SRC) -lpthread -lcrypt -lm
	ASAN_OPTIONS=detect_leaks=0 ./$@ || { rm -f $@; exit 1; }
# two computers with the real lord-vault, and keepassxc-cli as the phone, at one file of an account at once: build/vcloud-two-e2e [seconds] [seed] [rclone [webdav]]
VCLOUD2_SRC := $(sort $(VCLOUD_SRC) $(VC_SRC))
build/vcloud-two-e2e: tests/vcloud_two_e2e.c tests/test_home.h $(VCLOUD2_SRC) $(VAULT_HDR) $(wildcard src/cloud/*.h) build/lord-vault
	$(CC) $(CPPFLAGS) -DCLOUD_TEST -DVPLACE_TEST $(CFLAGS) $(WARN) -std=c11 -o $@ tests/vcloud_two_e2e.c $(VCLOUD2_SRC) -lpthread -lcrypt -lm
