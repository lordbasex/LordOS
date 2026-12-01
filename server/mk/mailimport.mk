# Mail's import (docs/MAIL.md "Import and export"; approved by the maintainer on 2026-11-30, Mail roadmap stage 7):
# lord-mailimport, the sandboxed reader of mbox, .eml and Outlook .pst files. No network, no files: lord-server gives it
# the person's file read-only and an empty memfd, and reads its one answer line strictly (mailimpc.c).
LORD_MAILIMPORT_SRC := src/mail/mailimport.c src/mail/mailimpp.c src/sec/sandbox.c src/sec/cgroup.c src/sec/json.c
build/lord-mailimport: $(LORD_MAILIMPORT_SRC) src/mail/mailimpp.h src/mail/pst_permute.h src/sec/sandbox.h src/sec/cgroup.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=gnu11 -o $@ $(LORD_MAILIMPORT_SRC) -lpthread
	chmod g-w $@
all: build/lord-mailimport
test: build/mailimport-test
# the parsers under ASan/UBSan (mbox, .eml, synthetic .pst files, the request/answer lines and the frames), a fuzz pass
# of every one, then lord-mailimport itself through mailimpc.c
build/mailimport-test: tests/mailimport_test.c src/mail/mailimpp.c src/mail/mailimpc.c src/mail/mailimpp.h src/mail/mailimpc.h build/lord-mailimport
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -fsanitize=address,undefined -fno-sanitize-recover=undefined $(WARN) -std=gnu11 -o $@ tests/mailimport_test.c src/mail/mailimpp.c src/mail/mailimpc.c
	./$@ build/lord-mailimport || { rm -f $@; exit 1; }

# Mail's cache at rest (cachecrypt.c, Mail stage 7): AES-256-GCM with the path bound in, under ASan/UBSan
build/cachecrypt-test: tests/cachecrypt_test.c src/mail/cachecrypt.c src/mail/maild.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -fsanitize=address,undefined -fno-sanitize-recover=undefined $(WARN) -std=gnu11 -o $@ tests/cachecrypt_test.c src/mail/cachecrypt.c $(shell pkg-config --libs openssl) -lpthread
	./$@ || { rm -f $@; exit 1; }
ifeq ($(MAILNET),1)
test: build/cachecrypt-test
endif
# the attachments browser's list (Mail stage 7, src/mail/attlist.c), pure over stubbed folders
build/attlist-test: tests/attlist_test.c src/mail/attlist.c src/mail/maild.h src/doc/wire.c src/sec/json.c
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -fsanitize=address,undefined -fno-sanitize-recover=undefined $(WARN) -std=gnu11 -o $@ tests/attlist_test.c src/mail/attlist.c src/doc/wire.c src/sec/json.c -lpthread -lm
	./$@ || { rm -f $@; exit 1; }
test: build/attlist-test
# Mail stage 7's cloud link and local search, their pure core (src/mail/mailx.c): rules, the copy, the walk
build/mailx-test: tests/mailx_test.c src/mail/mailx.c src/mail/mailx.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -fsanitize=address,undefined -fno-sanitize-recover=undefined $(WARN) -std=gnu11 -o $@ tests/mailx_test.c src/mail/mailx.c
	./$@ || { rm -f $@; exit 1; }
test: build/mailx-test
# Mail stage 7's arrival rules in C (src/mail/toolsp.c), the twin of apps/mail/toolsmodel.js
build/toolsp-test: tests/toolsp_test.c src/mail/toolsp.c src/mail/toolsp.h src/mail/focus.c src/mail/focus.h src/mail/mime.c
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -fsanitize=address,undefined -fno-sanitize-recover=undefined $(WARN) -std=gnu11 -o $@ tests/toolsp_test.c src/mail/toolsp.c src/mail/focus.c src/mail/mime.c -lm
	./$@ || { rm -f $@; exit 1; }
test: build/toolsp-test
# Mail stage 7's local search: the hits stay in lord-server until the person ticks them in the session's own sheet
build/mailxjobs-test: tests/mailxjobs_test.c src/mail/mailxjobs.c src/mail/mailx.c src/mail/mailxjobs.h src/mail/mailx.h src/cloud/cloud_pure.c src/doc/wire.c src/sec/json.c
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=gnu11 -o $@ tests/mailxjobs_test.c src/mail/mailxjobs.c src/mail/mailx.c src/cloud/cloud_pure.c src/doc/wire.c src/sec/json.c -lpthread -lm
	./$@ || { rm -f $@; exit 1; }
test: build/mailxjobs-test
