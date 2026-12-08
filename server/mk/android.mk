# Android, stage A1 (LordOS-bridge docs/ANDROID.md, docs/PHASES.md A1; AGENTS.md "Android (stage A1)"): the admin
# helper's closed android-* actions (src/droid/droid_admin.c: binder, images, start/stop/freeze, remove) and
# lord.android's read-only state (src/ui/js_droidsys.c). lord-droid itself comes from the lordos-bridge-android package.
DROID_SRV_SRC := src/droid/droid_admin.c src/ui/js_droidsys.c
DROID_SRV_OBJ := $(DROID_SRV_SRC:src/%.c=build/obj/%.o)
$(DROID_SRV_OBJ): $(wildcard src/droid/*.h) src/admin.h src/errcode.h src/imager/imgverify.h src/pkg/crypto.h src/sec/codesig.h src/ui/js_droidsys.h
build/lord-server: $(DROID_SRV_OBJ)
build/obj/admin.o: src/droid/droid_admin.h
build/obj/ui/js.o: src/ui/js_droidsys.h

# every refusal runs nothing; binder, images (signed list, size, hash, links), start/stop/freeze, remove, with fake
# programs and throwaway folders under build/droida (no root, no module, no real lord-droid)
test: build/droid-admin-test
build/droid-admin-test: tests/droid_admin_test.c src/droid/droid_admin.c src/droid/droid_admin.h src/imager/imgverify.c src/pkg/crypto.c src/media/droidiconchk.c
	@mkdir -p build
	$(CC) $(CPPFLAGS) -DDROIDA_TEST $(CFLAGS) $(WARN) -std=c11 -o $@ tests/droid_admin_test.c src/droid/droid_admin.c src/imager/imgverify.c src/pkg/crypto.c src/media/droidiconchk.c
	./$@ || { rm -f $@; exit 1; }
