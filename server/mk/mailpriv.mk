# Mail's private keys (docs/MAIL-SIGN-ENCRYPT.md; approved by the maintainer on 2026-11-30): lord-mailpriv, the sandboxed
# helper that signs, encrypts, decrypts, makes keys and reads key files, one job per run. OpenSSL libcrypto (only this
# helper and lord-mailsig link it among Mail's programs) and LordOS's own OpenPGP packets (mail/pgpw.c, pkg/pgp.c).
MAILPRIV_OK ?= $(shell pkg-config --exists libcrypto 2>/dev/null && echo 1 || echo 0)
LORD_MAILPRIV_SRC := src/mail/mailpriv.c src/mail/mailprivp.c src/mail/mailsigp.c src/mail/pgpw.c src/themec/stbzlib.c src/pkg/pgp.c \
                     src/pkg/crypto.c src/sec/sandbox.c src/sec/cgroup.c src/sec/json.c
ifeq ($(MAILPRIV_OK),1)
build/lord-mailpriv: $(LORD_MAILPRIV_SRC) src/mail/mailprivp.h src/mail/pgpw.h src/mail/mailsigp.h src/pkg/pgp.h src/pkg/crypto.h src/sec/sandbox.h src/sec/cgroup.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=gnu11 -I../third_party/stb -o $@ $(LORD_MAILPRIV_SRC) $(shell pkg-config --libs libcrypto) -lpthread
	chmod g-w $@
all: build/lord-mailpriv
test: build/mailpriv-test
endif
# lord-server's side (mailprivc.c, mailprivp.c) is linked into lord-server (MAILC_OBJ, mk/mail.mk). The test: the answer
# line read strictly (with a fuzz pass), then lord-mailpriv itself against gpg and openssl in a temporary folder: keys made
# here and read by gpg, keys made by gpg and read here, signatures and messages both ways, S/MIME with openssl
# (each part "skipped: needs gpg / openssl" when the tool is missing), and hostile input under ASan
MAILPRIV_TEST_SRC := tests/mailpriv_test.c src/mail/mailprivc.c src/mail/mailprivp.c src/mail/mailsigp.c src/mail/pgpw.c src/themec/stbzlib.c src/pkg/pgp.c src/pkg/crypto.c
build/mailpriv-test: $(MAILPRIV_TEST_SRC) src/mail/mailprivc.h src/mail/mailprivp.h src/mail/pgpw.h build/lord-mailpriv
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -fsanitize=address,undefined -fno-sanitize-recover=undefined $(WARN) -std=gnu11 -I../third_party/stb -o $@ $(MAILPRIV_TEST_SRC) $(shell pkg-config --libs libcrypto)
	./$@ build/lord-mailpriv || { rm -f $@; exit 1; }
# lord-maild's MIME for signed and encrypted mail (mail/cryptod.c) end to end with lord-mailpriv, checked with gpg
ifeq ($(MAILPRIV_OK),1)
test: build/cryptod-test
endif
build/cryptod-test: tests/cryptod_test.c src/mail/cryptod.c src/mail/mailprivc.c src/mail/mailprivp.c src/mail/mailsigp.c $(MAIL_PARSE) $(MAIL_HDR) src/doc/wire.c src/sec/json.c src/ui/tzif.c build/lord-mailpriv
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=gnu11 -o $@ tests/cryptod_test.c src/mail/cryptod.c src/mail/mailprivc.c src/mail/mailprivp.c src/mail/mailsigp.c $(MAIL_PARSE) $(MAIL_OAUTH_T) src/doc/wire.c src/sec/json.c src/ui/tzif.c -lm -lpthread
	./$@ build/lord-mailpriv || { rm -f $@; exit 1; }
# a Mail key that lost its private part, and importing it again: the real lord-vault and lord-mailpriv, with gpg and openssl
MKL_SRC := tests/mailkey_lost_e2e.c src/vault/vclient.c src/vault/vplace.c src/vault/vlist.c src/fsops.c src/vault/vwire.c src/vault/fidodev.c src/vault/vjson.c src/vault/smem.c src/vault/vfile.c src/vault/vmodel.c \
  src/vault/vcrypto.c src/pkg/crypto.c src/sec/json.c src/mail/mailprivc.c src/mail/mailprivp.c src/mail/mailsigp.c
build/mailkey-lost-e2e: $(MKL_SRC) src/mail/mailkeys.c src/mail/mailkeys.h src/vault/vmodel.h build/obj/vault/monocypher.o build/lord-mailpriv build/lord-vault
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(VAULT_CPP) $(CFLAGS) $(WARN) -std=gnu11 -o $@ $(MKL_SRC) build/obj/vault/monocypher.o -lpthread -lm
	./$@ || { rm -f $@; exit 1; }
ifeq ($(MAILPRIV_OK),1)
test: build/mailkey-lost-e2e
endif
