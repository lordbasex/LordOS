# Mail's signature checks (docs/MAIL.md "Signatures"; approved by the maintainer on 2026-11-30, Mail roadmap stage 3):
# lord-mailsig, the sandboxed checker of received OpenPGP (LordOS's own pkg/pgp.c) and S/MIME (OpenSSL's CMS) signatures.
# No network, no files: sealed memfds from lord-server, which reads its one answer line strictly (mailsigp.c).
MAILSIG_OK ?= $(shell pkg-config --exists libcrypto 2>/dev/null && echo 1 || echo 0)
LORD_MAILSIG_SRC := src/mail/mailsig.c src/mail/mailsigp.c src/pkg/pgp.c src/pkg/crypto.c src/sec/sandbox.c src/sec/cgroup.c src/sec/json.c
ifeq ($(MAILSIG_OK),1)
build/lord-mailsig: $(LORD_MAILSIG_SRC) src/mail/mailsigp.h src/pkg/pgp.h src/pkg/crypto.h src/sec/sandbox.h src/sec/cgroup.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=gnu11 -o $@ $(LORD_MAILSIG_SRC) $(shell pkg-config --libs libcrypto) -lpthread
	chmod g-w $@
all: build/lord-mailsig
test: build/mailsig-test
endif
# lord-server's side (mailsigc.c, mailsigp.c) is linked into lord-server (MAILC_OBJ, mk/mail.mk)
# the answer line read strictly (with a fuzz pass), then lord-mailsig itself on OpenPGP and S/MIME messages the test
# signs with gpg and openssl in a temporary folder (each part "skipped: needs gpg / openssl" when the tool is missing)
build/mailsig-test: tests/mailsig_test.c src/mail/mailsigc.c src/mail/mailsigp.c src/mail/mailsigc.h src/mail/mailsigp.h build/lord-mailsig
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -fsanitize=address,undefined -fno-sanitize-recover=undefined $(WARN) -std=gnu11 -o $@ tests/mailsig_test.c src/mail/mailsigc.c src/mail/mailsigp.c
	./$@ build/lord-mailsig || { rm -f $@; exit 1; }
