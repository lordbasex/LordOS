# The Store's Android section (decided by the maintainer on 2026-12-08; LordOS-bridge docs/proto/store-lordos-needs.md §4,
# docs/proto/store-install-design.md option A with hardenings (i) and (ii); hooks X7, X10, X11, X12):
#  - lord-fdroid (src/droidstore/fdmain.c): the sandboxed reader of an F-Droid-format repository and of an APK's identity,
#    a copy of LordOS-bridge store/fdroid (jar, inflate, json, fdindex; RSA through LordOS's own pkg/crypto.c); only the
#    C library. Installed at /usr/lib/lordos/bin/lord-fdroid.
#  - lord-server's side: the trusted line check (src/droidstore/fdline.c), the store's state, refresh, assets, installs
#    and removals (src/droidstore/astore.c, src/ui/js_androidstore.c: lord.android.store.*), FQ_FDROID requests through
#    lord-fetch (src/fetch/fdget.c, mk/fetch.mk) on the connector lordos-net-android-store.scope.
#  - the admin helper's android-app-install / android-app-remove (src/droid/droid_admin.c, mk/android.mk).
# lord-fdroid's --apk mode reads the APK's identity with LordOS-bridge store/fdroid/apk.c (copied as src/droidstore/apk.c)
FDROID_SRC := src/droidstore/fdmain.c src/droidstore/fdindex.c src/droidstore/fdline.c src/droidstore/fdjson.c src/droidstore/jar.c \
              src/droidstore/inflate.c src/droidstore/apk.c src/pkg/crypto.c src/sec/sandbox.c src/sec/cgroup.c
build/lord-fdroid: $(FDROID_SRC) $(wildcard src/droidstore/*.h) src/pkg/crypto.h src/sec/sandbox.h src/sec/cgroup.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -D_GNU_SOURCE -o $@ $(FDROID_SRC) -lpthread
	chmod g-w $@
all: build/lord-fdroid

# the reader on the bridge's recorded fixtures (tests/fixtures/fdroid; ASan + UBSan): the real F-Droid and IzzyOnDroid
# entry.jar files against their pinned keys, the refused jars, every byte flipped and every length cut, JSON edge
# cases, the index to lines, the trusted line check, a deterministic mutation run. No network.
FDROID_LIB := src/droidstore/apk.c src/droidstore/fdindex.c src/droidstore/fdline.c src/droidstore/fdjson.c src/droidstore/jar.c src/droidstore/inflate.c src/pkg/crypto.c
test: build/fdroid-test
build/fdroid-test: tests/fdroid_test.c $(FDROID_LIB) $(wildcard src/droidstore/*.h)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -D_GNU_SOURCE -fsanitize=address,undefined -fno-sanitize-recover=all -o $@ tests/fdroid_test.c $(FDROID_LIB)
	./$@ || (rm -f $@; exit 1)

# lord-server's side: the trusted line check, the store's folder, the jobs and lord.android.store
ASTORE_SRV_SRC := src/droidstore/fdline.c src/droidstore/astore.c src/droidstore/asjobs.c src/droidstore/acomm.c src/droidstore/acrule.c \
                  src/fetch/fdget.c src/fetch/acget.c src/ui/js_androidstore.c
ASTORE_SRV_OBJ := $(ASTORE_SRV_SRC:src/%.c=build/obj/%.o)
$(ASTORE_SRV_OBJ): $(wildcard src/droidstore/*.h) src/fetch/fdget.h src/fetch/acget.h src/fetch/fetchproto.h src/fetch/fetchspawn.h src/ui/js_androidstore.h src/ui/js_pkg.h src/droid/droid_admin.h
build/lord-server: $(ASTORE_SRV_OBJ)
build/obj/ui/js.o: src/ui/js_androidstore.h
build/obj/main.o: src/ui/js_androidstore.h

# lord-server's side on the test repository (tests/fixtures/fdroid/testrepo; lord-fetch faked, the real build/lord-fdroid):
# the folder, the refresh and its refusals (replay, another key, a changed index), the line cache per language, assets
# by hash, the install gates and the download's checks, the removal through a faked admin helper (ASan + UBSan)
ASTORE_TEST_SRC := src/droidstore/asjobs.c src/droidstore/astore.c src/droidstore/fdline.c src/fetch/fdget.c src/fetch/fetchspawn.c \
                   src/droidstore/acomm.c src/droidstore/acrule.c src/fetch/acget.c \
                   src/doc/wire.c src/sec/json.c src/pkg/crypto.c
test: build/astore-test
build/astore-test: tests/astore_test.c $(ASTORE_TEST_SRC) $(wildcard src/droidstore/*.h) src/fetch/fdget.h src/adminjs.h build/lord-fdroid
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -D_GNU_SOURCE -fsanitize=address,undefined -fno-sanitize-recover=all -o $@ tests/astore_test.c $(ASTORE_TEST_SRC) -lpthread
	./$@ || (rm -f $@; exit 1)

# the "Comerciales" origin (official vendor APKs, approved 2026-12-08, C1–C8): the signed list's checks and fuzz, the rule
# dialect and matcher (budget, NUL bytes, {{1}}), paths, hosts, the github redirect policy, --apk-verify's answer and the
# install decision, and the jobs over a stand-in lord-fetch and a scripted lord-fdroid (ASan + UBSan)
test: build/acomm-test
build/acomm-test: tests/acomm_test.c $(ASTORE_TEST_SRC) $(wildcard src/droidstore/*.h) src/fetch/acget.h build/lord-fdroid
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -D_GNU_SOURCE -fsanitize=address,undefined -fno-sanitize-recover=all -o $@ tests/acomm_test.c $(ASTORE_TEST_SRC) -lpthread
	./$@ || (rm -f $@; exit 1)
