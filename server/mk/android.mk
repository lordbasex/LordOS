# Android, stage A1 (LordOS-bridge docs/ANDROID.md, docs/PHASES.md A1; AGENTS.md "Android (stage A1)"): the admin
# helper's closed android-* actions (src/droid/droid_admin.c: binder, start/stop/freeze, remove) and
# lord.android's read-only state (src/ui/js_droidsys.c). lord-droid itself comes from the lordos-bridge-android package.
DROID_SRV_SRC := src/droid/droid_admin.c src/droid/droid_gpu.c src/ui/js_droidsys.c
DROID_SRV_OBJ := $(DROID_SRV_SRC:src/%.c=build/obj/%.o)
$(DROID_SRV_OBJ): $(wildcard src/droid/*.h) src/admin.h src/errcode.h src/pkg/crypto.h src/sec/codesig.h src/ui/js_droidsys.h src/gpu/gpu.h src/gpu/swrender.h
build/lord-server: $(DROID_SRV_OBJ)
build/obj/admin.o: src/droid/droid_admin.h
build/obj/ui/js.o: src/ui/js_droidsys.h

# every refusal runs nothing; binder, images (signed list, size, hash, links), start/stop/freeze, remove, with fake
# programs and throwaway folders under build/droida (no root, no module, no real lord-droid)
test: build/droid-admin-test
build/droid-admin-test: tests/droid_admin_test.c src/droid/droid_admin.c src/droid/droid_admin.h src/droid/droid_gpu.c src/droid/droid_gpu.h src/pkg/crypto.c src/media/droidiconchk.c
	@mkdir -p build
	$(CC) $(CPPFLAGS) -DDROIDA_TEST $(CFLAGS) $(WARN) -std=c11 -o $@ tests/droid_admin_test.c src/droid/droid_admin.c src/droid/droid_gpu.c src/pkg/crypto.c src/media/droidiconchk.c
	./$@ || { rm -f $@; exit 1; }

# which graphics card Android is offered (src/droid/droid_gpu.c, docs/ANDROID-GPU.md): two cards, no GPU path, software
# renderers, cards the image has no driver for, nodes the person can't open; a fake /sys and /dev under build/droidgpu
test: build/droid-gpu-test
build/droid-gpu-test: tests/droid_gpu_test.c src/droid/droid_gpu.c src/droid/droid_gpu.h src/droid/droid_admin.h src/gpu/swrender.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/droid_gpu_test.c src/droid/droid_gpu.c
	./$@ || { rm -f $@; exit 1; }
