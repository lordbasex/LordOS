# Safes (docs/ENCRYPTED-DISKS.md part A): the two root actions, lord-vault's requests, lord-server's side.
# safe-open and safe-close over a pretend kernel: the order, every step failing, killed at every step, refusals
SAFE_ROOT_SRC := src/disk/safe_admin.c src/disk/safe_end.c src/disk/safe_room.c src/disk/safe_grow.c
build/safe-admin-test: tests/safe_admin_test.c $(SAFE_ROOT_SRC) src/disk/safe_admin.h src/disk/safe_end.h src/disk/saferoom.h src/disk/safedm.h src/disk/fstool.h src/adminjs.h src/admin.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -DSAFE_TEST -DSAFE_KEY_MS=300 -DSAFE_LOCK_MS=300 -DSAFE_LOCK_DIR='"/tmp"' -o $@ tests/safe_admin_test.c $(SAFE_ROOT_SRC)
	./$@ || { rm -f $@; exit 1; }
test: build/safe-admin-test
# a safe's requests against the real lord-vault, with the software security key at the other end of a socket
SAFE_VE_SRC := tests/safe_vault_e2e.c tests/softfido_pair.c src/vault/vclient.c src/vault/vplace.c src/vault/vlist.c src/vault/vwire.c src/vault/fidodev.c src/fsops.c src/sec/json.c src/pkg/crypto.c \
               src/vault/luks2.c src/vault/vjson.c src/vault/smem.c src/vault/vcrypto.c src/vault/p256.c src/vault/cbor.c
build/safe-vault-e2e: $(SAFE_VE_SRC) ../tests/fido-soft/softfido.c src/vault/luks2.h src/vault/vclient.h build/obj/vault/monocypher.o build/lord-vault
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(VAULT_CPP) $(CFLAGS) $(WARN) -std=c11 -o $@ $(SAFE_VE_SRC) build/obj/vault/monocypher.o -lpthread -lm
test: build/safe-vault-e2e
# the open safes as /sys and /proc say them, what is kept of each, and what the log hides
build/safe-list-test: tests/safe_list_test.c src/safe/safelist.c src/safe/safeconf.c src/sec/json.c $(wildcard src/safe/*.h) src/disk/safedm.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=undefined -o $@ tests/safe_list_test.c src/safe/safelist.c src/safe/safeconf.c src/sec/json.c -lpthread
	./$@ || { rm -f $@; exit 1; }
test: build/safe-list-test
# the same while the disk fails: a lord-vault of the tests, in a folder of its own, whose writes and syncs fail where they are told
# (tests/run_suites.sh runs it)
build/failing/lord-vault: $(LV_SRC) tests/vault_fail_io.c tests/vault_fail_io.h build/lord-vault
	@mkdir -p build/failing
	$(CC) $(CPPFLAGS) $(VAULT_CPP) $(CFLAGS) $(WARN) -std=c11 -Wl,--wrap=pwrite -Wl,--wrap=fsync -Wl,--wrap=pread -o $@ $(LV_SRC) tests/vault_fail_io.c build/obj/vault/monocypher.o build/obj/vault/vstb.o build/obj/vault/lists.o -lpthread -lm
	chmod g-w $@
build/failing/safe-vault-fail: tests/safe_vault_fail.c $(SAFE_VE_SRC) tests/vault_fail_io.h ../tests/fido-soft/softfido.c src/vault/luks2.h src/vault/vclient.h build/failing/lord-vault
	$(CC) $(CPPFLAGS) $(VAULT_CPP) $(CFLAGS) $(WARN) -std=c11 -Itests -o $@ tests/safe_vault_fail.c $(filter-out tests/safe_vault_e2e.c,$(SAFE_VE_SRC)) build/obj/vault/monocypher.o -lpthread -lm
test: build/failing/safe-vault-fail
# lord-server's side with a pretend lord-vault and root: hostile answers, and the lock, sleep and sign-out in the middle
SAFE_SRV_SRC := tests/safe_srv_test.c tests/fsfar_here.c src/safe/safe.c src/safe/safewait.c src/safe/safegrow.c src/safe/safecopy.c src/safe/saferescue.c src/safe/safeconf.c src/sec/json.c
build/safe-srv-test: $(SAFE_SRV_SRC) $(wildcard src/safe/*.h) src/disk/safedm.h src/vault/vclient.h src/admin.h src/disk/saferoom.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -DSAFE_TEST -DSAFE_GROWS_TEST -DSAFE_FILE_MS=300 -fsanitize=address,undefined -fno-sanitize-recover=undefined -o $@ $(SAFE_SRV_SRC) -lpthread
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
build/obj/safe-e2e/%.o: src/disk/%.c $(HDR)
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -DSAFE_TEST -c -o $@ $<
build/obj/safe-e2e/main.o: build/obj/main.o
	@mkdir -p $(dir $@)
	objcopy --redefine-sym main=lord_server_main $< $@
# with safes that grow, whatever lord-server is built with (safe.h SAFE_GROWS): SAFE_GROWS=0 in its environment makes them as without it
build/obj/safe-e2e/safe.o: src/safe/safe.c $(HDR)
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -DSAFE_GROWS_TEST -c -o $@ $<
build/safe-e2e: tests/safe_e2e.c build/lord-server build/lord-vault build/softfido build/luks2-test build/obj/safe-e2e/main.o build/obj/safe-e2e/safe_admin.o build/obj/safe-e2e/safe_end.o build/obj/safe-e2e/safe_room.o build/obj/safe-e2e/safe_grow.o build/obj/safe-e2e/safe.o src/safe/safe.h
	$(CC) $(CPPFLAGS) -DSAFE_TEST $(CFLAGS) $(WARN) -std=c11 $(LDFLAGS) -Wl,--wrap=pthread_create -Wl,--wrap=fileshare_act_status -o $@ tests/safe_e2e.c build/obj/safe-e2e/main.o build/obj/safe-e2e/safe_admin.o build/obj/safe-e2e/safe_end.o build/obj/safe-e2e/safe_room.o build/obj/safe-e2e/safe_grow.o build/obj/safe-e2e/safe.o \
	    $$(tr ' ' '\n' < build/lord-server.objs | grep -vx -e build/obj/main.o -e build/obj/disk/safe_admin.o -e build/obj/disk/safe_end.o -e build/obj/disk/safe_room.o -e build/obj/disk/safe_grow.o -e build/obj/safe/safe.o) $(LDLIBS)
# stands in for debugfs in tests/safe_rescue_e2e.sh: what one that was taken over could do (never installed)
build/rescue-probe: tests/rescue_probe.c
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/rescue_probe.c
# when lord-sessiond closes a person's safes, with a clock and sessions of the test's own
build/safesup-test: tests/safesup_test.c src/remote/safesup.c src/remote/safesup.h src/remote/sessiond.h src/disk/safe_end.h src/disk/safedm.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -DSD_SAFES_DIR='"/tmp"' -o $@ tests/safesup_test.c src/remote/safesup.c
	./$@ || { rm -f $@; exit 1; }
test: build/safesup-test
# lord-server's side of a safe whose file grows: how much, when, a full disk, impossible answers, closing in the middle
build/safe-grow-test: tests/safe_grow_test.c src/safe/safegrow.c $(wildcard src/safe/*.h) src/disk/safedm.h src/disk/saferoom.h src/admin.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -DSAFE_TEST -fsanitize=address,undefined -fno-sanitize-recover=undefined -o $@ tests/safe_grow_test.c src/safe/safegrow.c -lpthread
	./$@ || { rm -f $@; exit 1; }
test: build/safe-grow-test
# "Make it smaller": what is copied, and every difference found
build/safe-copy-test: tests/safe_copy_test.c src/safe/safecopy.c src/safe/saferescue.c src/sec/json.c src/safe/safecopy.h src/safe/safelist.h src/disk/safedm.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -DSAFE_TEST -fsanitize=address,undefined -fno-sanitize-recover=undefined -o $@ tests/safe_copy_test.c src/safe/safecopy.c src/safe/saferescue.c src/sec/json.c -lpthread
	./$@ || { rm -f $@; exit 1; }
test: build/safe-copy-test
# every moment (a lock, a sleep, both, Cancel, eject, idle, a sign-out, lord-server killed) at every step of every request, with every ending
build/safe-moments-test: tests/safe_moments_test.c tests/fsfar_here.c src/safe/safe.c src/safe/safewait.c src/safe/safegrow.c src/safe/safecopy.c src/safe/saferescue.c src/safe/safeconf.c src/sec/json.c $(wildcard src/safe/*.h) src/disk/safedm.h src/vault/vclient.h src/admin.h src/disk/saferoom.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -DSAFE_TEST -DSAFE_GROWS_TEST -DRETRY_MS=8 -o $@ tests/safe_moments_test.c tests/fsfar_here.c src/safe/safe.c src/safe/safewait.c src/safe/safegrow.c src/safe/safecopy.c src/safe/saferescue.c src/safe/safeconf.c src/sec/json.c -lpthread
	./$@ || { rm -f $@; exit 1; }
test: build/safe-moments-test
