# Safes (docs/ENCRYPTED-DISKS.md part A): the two root actions, lord-vault's requests, lord-server's side.
# safe-open and safe-close over a pretend kernel: the order, every step failing, killed at every step, refusals
build/safe-admin-test: tests/safe_admin_test.c src/disk/safe_admin.c src/disk/safe_admin.h src/disk/safedm.h src/disk/fstool.h src/admin.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -DSAFE_TEST -DSAFE_KEY_MS=300 -DSAFE_LOCK_MS=300 -DSAFE_LOCK_DIR='"/tmp"' -o $@ tests/safe_admin_test.c src/disk/safe_admin.c
	./$@ || { rm -f $@; exit 1; }
test: build/safe-admin-test
# a safe's requests against the real lord-vault, with the software security key at the other end of a socket
SAFE_VE_SRC := tests/safe_vault_e2e.c tests/softfido_pair.c src/vault/vclient.c src/vault/vwire.c src/vault/fidodev.c src/sec/json.c \
               src/vault/luks2.c src/vault/vjson.c src/vault/smem.c src/vault/vcrypto.c src/vault/p256.c src/vault/cbor.c src/pkg/crypto.c
build/safe-vault-e2e: $(SAFE_VE_SRC) ../tests/fido-soft/softfido.c src/vault/luks2.h src/vault/vclient.h build/obj/vault/monocypher.o build/lord-vault
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(VAULT_CPP) $(CFLAGS) $(WARN) -std=c11 -o $@ $(SAFE_VE_SRC) build/obj/vault/monocypher.o -lpthread -lm
test: build/safe-vault-e2e
# the open safes as /sys and /proc say them, what is kept of each, and what the log hides
build/safe-list-test: tests/safe_list_test.c src/safe/safelist.c src/safe/safeconf.c src/sec/json.c $(wildcard src/safe/*.h) src/disk/safedm.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/safe_list_test.c src/safe/safelist.c src/safe/safeconf.c src/sec/json.c -lpthread
	./$@ || { rm -f $@; exit 1; }
test: build/safe-list-test
# lord-server's side with a pretend lord-vault and root: hostile answers, and the lock, sleep and sign-out in the middle
SAFE_SRV_SRC := tests/safe_srv_test.c src/safe/safe.c src/safe/safeconf.c src/sec/json.c
build/safe-srv-test: $(SAFE_SRV_SRC) $(wildcard src/safe/*.h) src/disk/safedm.h src/vault/vclient.h src/admin.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -DSAFE_TEST -fsanitize=address,undefined -fno-sanitize-recover=undefined -o $@ $(SAFE_SRV_SRC) -lpthread
	./$@ || { rm -f $@; exit 1; }
test: build/safe-srv-test
# the two things the isolated Passwords app may do about safes
build/brokersafe-test: tests/brokersafe_test.c src/sec/brokersafe.c src/sec/brokersafe.h src/sec/json.c src/sec/broker.h src/sec/broker_int.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=undefined -o $@ tests/brokersafe_test.c src/sec/brokersafe.c src/sec/json.c
	./$@ || { rm -f $@; exit 1; }
test: build/brokersafe-test
# the whole of it with a real kernel, as root in a throwaway virtual machine (tests/safe_e2e.sh): every object of lord-server,
# its main renamed, and the root actions with their test hook. Never run by `make test`, never installed
build/obj/safe-e2e/safe_admin.o: src/disk/safe_admin.c $(HDR)
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -DSAFE_TEST -c -o $@ $<
build/obj/safe-e2e/main.o: build/obj/main.o
	@mkdir -p $(dir $@)
	objcopy --redefine-sym main=lord_server_main $< $@
build/safe-e2e: tests/safe_e2e.c build/lord-server build/lord-vault build/softfido build/luks2-test build/obj/safe-e2e/main.o build/obj/safe-e2e/safe_admin.o src/safe/safe.h
	$(CC) $(CPPFLAGS) -DSAFE_TEST $(CFLAGS) $(WARN) -std=c11 $(LDFLAGS) -Wl,--wrap=pthread_create -o $@ tests/safe_e2e.c build/obj/safe-e2e/main.o build/obj/safe-e2e/safe_admin.o \
	    $$(tr ' ' '\n' < build/lord-server.objs | grep -vx -e build/obj/main.o -e build/obj/disk/safe_admin.o) $(LDLIBS)
