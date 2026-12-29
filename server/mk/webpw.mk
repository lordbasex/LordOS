# The browser connector of Passwords (docs/PASSWORDS-BROWSER.md): lord-pwproxy, which a browser starts, lord-server's side of
# it (src/webpw, in the Makefile's SRC) and lord-vault's (src/vault/webmatch.c, webfill.c, in mk/vault.mk's LV_SRC)
WEBPW_SAN := -fsanitize=address,undefined -fno-sanitize-recover=undefined
WEBPW_HDR := $(wildcard src/webpw/*.h)

all: build/lord-pwproxy
build/lord-pwproxy: src/webpw/pwproxy.c src/webpw/wpwire.h
	@mkdir -p build
	$(CC) -D_GNU_SOURCE $(CFLAGS) $(WARN) -std=gnu11 -static -o $@ src/webpw/pwproxy.c
	chmod g-w $@

# lord-vault's matching rules
test: build/webmatch-test
build/webmatch-test: tests/webmatch_test.c src/vault/webmatch.c src/vault/webmatch.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WEBPW_SAN) $(WARN) -std=gnu11 -o $@ tests/webmatch_test.c src/vault/webmatch.c
	./$@ || { rm -f $@; exit 1; }

# what a browser may write, how often, and what is read of its process
test: build/webpw-test
build/webpw-test: tests/webpw_test.c src/webpw/wpwire.c src/webpw/wpgate.c src/webpw/wplinks.c src/webpw/wpone.c src/webpw/wppeer.c src/webpw/wpext.c src/pkg/crypto.c src/wl/dndgate.c src/wl/kbinhibit.c src/wl/keygrab.c src/sec/appid.c src/fw/rules.c src/fw/fwmap.c src/sec/json.c $(WEBPW_HDR)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WEBPW_SAN) $(WARN) -std=gnu11 -o $@ tests/webpw_test.c $(filter %.c,$(filter-out tests/%,$^))
	./$@ || { rm -f $@; exit 1; }

# from the socket to a real lord-vault, with a made-up vault (run by tests/run_suites.sh)
test: build/webpw-e2e build/lord-server-test build/lordos-mcp
build/webpw-e2e: tests/webpw_e2e.c src/webpw/webpw.c src/webpw/wpwire.c src/webpw/wpgate.c src/webpw/wplinks.c src/webpw/wpone.c src/vault/webmatch.c src/sec/json.c $(VC_SRC) $(WEBPW_HDR) $(VAULT_HDR) build/lord-vault
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=gnu11 -Wl,--wrap=clock_gettime,--wrap=open,--wrap=fstat -o $@ $(filter %.c,$^) -lpthread

# the same with several vaults, and with one whose lord-vault does harm (tests/webpw_evil.c; the first vault's is the real one)
test: build/webpw-vaults-e2e build/webpw-evil/webpw-vaults-e2e
build/webpw-vaults-e2e: tests/webpw_vaults_e2e.c tests/webpw_e2e.c src/webpw/webpw.c src/webpw/wpwire.c src/webpw/wpgate.c src/webpw/wplinks.c src/webpw/wpone.c src/vault/webmatch.c src/sec/json.c $(VC_SRC) $(WEBPW_HDR) $(VAULT_HDR) build/lord-vault
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=gnu11 -Wl,--wrap=clock_gettime,--wrap=open,--wrap=fstat -o $@ $(filter-out tests/webpw_e2e.c,$(filter %.c,$^)) -lpthread
build/webpw-evil/webpw-vaults-e2e: build/webpw-vaults-e2e build/lord-vault tests/webpw_evil.c src/vault/vwire.c src/vault/vwire.h
	@mkdir -p build/webpw-evil
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=gnu11 -o build/webpw-evil/lord-vault tests/webpw_evil.c src/vault/vwire.c
	cp build/lord-vault build/webpw-evil/lord-vault-real
	cp build/webpw-vaults-e2e $@

# programs of the same account at the socket, and one that stands in for it (run by tests/run_suites.sh)
test: build/webpw-t/webpw-who
WEBPW_WHO := src/webpw/wppeer.c src/pkg/crypto.c src/wl/dndgate.c src/wl/kbinhibit.c src/wl/keygrab.c src/sec/appid.c src/fw/rules.c src/fw/fwmap.c src/sec/json.c
build/webpw-t/lord-pwproxy: src/webpw/pwproxy.c src/webpw/wpwire.h
	@mkdir -p build/webpw-t
	$(CC) -D_GNU_SOURCE -DWEBPW_TEST_BUILD $(CFLAGS) $(WARN) -std=gnu11 -static -o $@ src/webpw/pwproxy.c
build/webpw-t/webpw-who: tests/webpw_who.c $(WEBPW_WHO) $(WEBPW_HDR) build/lord-pwproxy build/webpw-t/lord-pwproxy
	$(CC) $(CPPFLAGS) -DWEBPW_TEST_BUILD $(CFLAGS) $(WARN) -std=gnu11 -o $@ $(filter %.c,$^)

# LordOS's extension put in the browsers and taken away (src/webpw/wpext.c)
test: build/wpext-test
build/wpext-test: tests/wpext_test.c src/webpw/wpext.c src/webpw/wpext.h src/adminjs.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WEBPW_SAN) $(WARN) -std=gnu11 -o $@ tests/wpext_test.c src/webpw/wpext.c
	./$@ || { rm -f $@; exit 1; }

# lord-vault, confined as it is, and the folder that says which vault each browser uses
build/vault-reach-test: tests/vault_reach_test.c $(LV_SRC) src/fsprotect.h build/obj/vault/monocypher.o build/obj/vault/vstb.o build/obj/vault/lists.o $(VAULT_HDR)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(VAULT_CPP) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/vault_reach_test.c $(filter-out src/vault/vault.c,$(LV_SRC)) build/obj/vault/monocypher.o build/obj/vault/vstb.o build/obj/vault/lists.o -lpthread -lm
	./$@ || { rm -f $@; exit 1; }
test: build/vault-reach-test
