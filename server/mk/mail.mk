# Mail, Calendar, Contacts and Reminders (docs/MAIL.md). lord-maild is the sandboxed helper that
# speaks IMAP, SMTP, CalDAV and CardDAV; with lord-sessiond it is the only binary linking OpenSSL.
MAIL_PARSE := src/mail/folderrole.c src/mail/xml.c src/mail/mime.c src/mail/html.c src/mail/imapp.c src/mail/ical.c src/mail/vcard.c src/mail/davutil.c src/mail/focus.c src/mail/compose.c src/mail/outbox.c \
              src/mail/scam.c src/mail/urlclean.c src/mail/rdap.c src/mail/sigdetect.c \
              src/mail/rules.c src/mail/autoreply.c src/mail/unsub.c src/mail/jobq.c src/mail/keydir.c
MAIL_HDR := $(wildcard src/mail/*.h) src/doc/wire.h src/sec/json.h src/ui/tzif.h
# parsers: IMAP, MIME, HTML sanitizer, iCalendar, vCard and XML, composing, outbox and follow-up entries, with a small fuzzer (tests/mail_test.c)
test: build/mail-test
# (Microsoft sign-in) XOAUTH2, the token JSON, PKCE: src/mail/oauth.c, oauthpkce.c (SHA-256 from pkg/crypto.c)
MAIL_OAUTH_T := src/mail/oauth.c src/mail/oauthpkce.c src/pkg/crypto.c
build/mail-test: tests/mail_test.c $(MAIL_PARSE) $(MAIL_OAUTH_T) $(MAIL_HDR) src/doc/wire.c src/sec/json.c src/ui/tzif.c src/pkg/crypto.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/mail_test.c $(MAIL_PARSE) $(MAIL_OAUTH_T) src/doc/wire.c src/sec/json.c src/ui/tzif.c -lm
	./$@ || { rm -f $@; exit 1; }
# the same under AddressSanitizer + UBSan (not part of `test`: slower)
build/mail-test-asan: tests/mail_test.c $(MAIL_PARSE) $(MAIL_OAUTH_T) $(MAIL_HDR) src/doc/wire.c src/sec/json.c src/ui/tzif.c
	@mkdir -p build
	$(CC) $(CPPFLAGS) -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer $(WARN) -std=c11 -o $@ tests/mail_test.c $(MAIL_PARSE) $(MAIL_OAUTH_T) src/doc/wire.c src/sec/json.c src/ui/tzif.c -lm
	./$@
.PHONY: mail-asan
mail-asan: build/mail-test-asan
# lord-server's side: start lord-maild, its channel, the connector (allowed servers only) and lord.mail
MAILC_OBJ := build/obj/mail/mailc.o build/obj/ui/js_mail.o build/obj/mail/mailoauth.o build/obj/mail/oauthpkce.o build/obj/mail/oauth.o build/obj/mail/rdap.o \
             build/obj/mail/mailsigc.o build/obj/mail/mailsigp.o build/obj/mail/mailimpc.o build/obj/mail/mailimpp.o build/obj/mail/mailcache.o \
             build/obj/mail/mailkeys.o build/obj/mail/mailgate.o build/obj/mail/mailprivc.o build/obj/mail/mailprivp.o \
             build/obj/mail/unsubgate.o build/obj/mail/unsub.o build/obj/mail/mailx.o build/obj/mail/mailxjobs.o
build/lord-server: $(MAILC_OBJ)
$(MAILC_OBJ): $(wildcard src/mail/*.h) src/ui/js_mail.h
# the connector's policy: allowed endpoints and the public-address check for remote images
test: build/mailc-test
build/mailc-test: tests/mailc_test.c src/mail/mailc.c src/mail/mailc.h src/mail/oauth.c src/mail/oauth.h src/mail/rdap.c src/mail/rdap.h src/mail/mailsigc.c src/mail/mailsigp.c src/mail/unsubgate.c src/mail/unsub.c src/doc/wire.c src/sec/json.c src/mail/mailimpc.c src/mail/mailimpp.c $(NETCONN_SRC)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/mailc_test.c src/mail/mailc.c src/mail/oauth.c src/mail/rdap.c src/mail/mailsigc.c src/mail/mailsigp.c src/mail/unsubgate.c src/mail/unsub.c src/doc/wire.c src/sec/json.c src/mail/mailimpc.c src/mail/mailimpp.c $(NETCONN_SRC) -lpthread -lm
	./$@ || { rm -f $@; exit 1; }
# hostile servers: HTTP chunk sizes / Content-Length / header limits and IMAP literal sizes,
# over a socketpair (no network). Needs the OpenSSL headers (net.c), like lord-maild.
MAILNET ?= $(shell pkg-config --exists openssl 2>/dev/null && echo 1 || echo 0)
ifeq ($(MAILNET),1)
test: build/mailnet-test
endif
MAILNET_SRC := tests/mailnet_test.c src/mail/http.c src/mail/net.c src/mail/imapio.c src/mail/oauthnet.c src/mail/oauth.c src/sec/json.c
build/mailnet-test: $(MAILNET_SRC) src/mail/http.h src/mail/net.h src/mail/imapio.h src/mail/oauthnet.h src/mail/oauth.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ $(MAILNET_SRC) $(shell pkg-config --libs openssl)
	./$@ || { rm -f $@; exit 1; }
build/mailnet-test-asan: $(MAILNET_SRC) src/mail/http.h src/mail/net.h src/mail/imapio.h src/mail/oauthnet.h src/mail/oauth.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined $(WARN) -std=c11 -o $@ $(MAILNET_SRC) $(shell pkg-config --libs openssl)
	./$@
mail-asan: build/mailnet-test-asan
# lord-maild: the sandboxed helper (IMAP, SMTP, CalDAV, CardDAV). With lord-sessiond, the only
# binary that links OpenSSL; built when its headers are there (MAILNET).
LMD_SRC := src/mail/maild.c src/mail/store.c src/mail/search.c src/mail/imap.c src/mail/imapio.c src/mail/smtp.c \
           src/mail/msgview.c src/mail/rdapd.c src/mail/rulesd.c src/mail/autoreplyd.c src/mail/unsubd.c src/mail/diskuse.c src/mail/mailsigd.c src/mail/mailsigp.c src/mail/cryptod.c src/mail/outboxd.c src/mail/http.c src/mail/dav.c src/mail/pim.c src/mail/net.c src/mail/snpf.c src/mail/mailimpd.c src/mail/attlist.c src/mail/toolsd.c src/mail/toolsp.c src/mail/mailimpp.c src/mail/cachecrypt.c $(MAIL_PARSE) \
           src/mail/oauth.c src/mail/oauthm.c src/mail/oauthnet.c \
           src/doc/wire.c src/sec/json.c src/sec/sandbox.c src/sec/cgroup.c src/ui/tzif.c
ifeq ($(MAILNET),1)
all: build/lord-maild
endif
build/obj/mail/mimg.o: src/mail/mimg.c
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) -w -c -o $@ $<
build/lord-maild: $(LMD_SRC) build/obj/mail/mimg.o $(MAIL_HDR) src/sec/sandbox.h src/sec/cgroup.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ $(LMD_SRC) build/obj/mail/mimg.o $(shell pkg-config --libs openssl) -lpthread -lm
	chmod g-w $@
# driver for lord-maild, a test tool (never installed): build/maild-cli '{"op":"status"}' --wait 5. `make test` builds it
# where lord-maild is built, for the scenarios that ask the real lord-maild (tests/mail_fixture/*_scenario.py)
ifeq ($(MAILNET),1)
test: build/lord-maild build/maild-cli
endif
build/maild-cli: tests/maild_cli.c src/mail/mailc.c src/mail/oauth.c src/mail/rdap.c src/mail/mailsigc.c src/mail/mailsigp.c src/mail/unsubgate.c src/mail/unsub.c src/doc/wire.c src/sec/json.c src/mail/mailc.h src/mail/mailimpc.c src/mail/mailimpp.c $(NETCONN_SRC)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/maild_cli.c src/mail/mailc.c src/mail/oauth.c src/mail/rdap.c src/mail/mailsigc.c src/mail/mailsigp.c src/mail/unsubgate.c src/mail/unsub.c src/doc/wire.c src/sec/json.c src/mail/mailimpc.c src/mail/mailimpp.c $(NETCONN_SRC) -lpthread -lm

# lord-oauthcb (Microsoft sign-in, docs/MAIL.md "OAuth"; approved by the maintainer on 2026-11-29): the loopback
# redirect listener lord-server starts for one sign-in. One TCP socket on 127.0.0.1, its own seccomp allowlist
# (read, write, close, poll, accept, exit) and Landlock with no file access; no OpenSSL, no other library.
build/lord-oauthcb: src/mail/oauthcb.c src/mail/oauthcbp.c src/mail/oauthcbp.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ src/mail/oauthcb.c src/mail/oauthcbp.c
	chmod g-w $@
all: build/lord-oauthcb
# its parser (unit cases and a fuzz loop) and the real binary end to end over loopback; run by tests/run_suites.sh
test: build/oauthcb-test build/lord-oauthcb
build/oauthcb-test: tests/oauthcb_test.c src/mail/oauthcbp.c src/mail/oauthcbp.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/oauthcb_test.c src/mail/oauthcbp.c
