# Android, stage A1 (LordOS-bridge docs/ANDROID.md, docs/PHASES.md A1; AGENTS.md "Android (stage A1)"): the admin
# helper's closed android-* actions (src/droid/droid_admin.c: binder, start/stop/freeze, remove) and
# lord.android's read-only state (src/ui/js_droidsys.c). lord-droid itself comes from the lordos-bridge-android package.
DROID_SRV_SRC := src/droid/droid_admin.c src/droid/droid_gpu.c src/ui/js_droidsys.c src/ui/js_droidcam.c
DROID_SRV_OBJ := $(DROID_SRV_SRC:src/%.c=build/obj/%.o)
$(DROID_SRV_OBJ): $(wildcard src/droid/*.h) src/admin.h src/errcode.h src/pkg/crypto.h src/sec/codesig.h src/ui/js_droidsys.h src/gpu/gpu.h src/gpu/swrender.h src/wl/wl.h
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

# the computer's camera for Android apps (src/media/droidcamhub.c, docs/ANDROID-CAMERA.md): whose a loopback is, the one
# combination of facts that opens the camera, the package's file, and its parsers fuzzed
test: build/droidcam-test
build/droidcam-test: tests/droidcam_test.c src/media/droidcamhub.c src/media/droidcamhub.h src/droid/droidagent.c src/droid/droidagent.h src/sound/sndroid.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=all -o $@ tests/droidcam_test.c src/media/droidcamhub.c src/droid/droidagent.c
	./$@ || { rm -f $@; exit 1; }

# which graphics card Android is offered (src/droid/droid_gpu.c, docs/ANDROID-GPU.md): two cards, no GPU path, software
# renderers, cards the image has no driver for, nodes the person can't open; a fake /sys and /dev under build/droidgpu
test: build/droid-gpu-test
build/droid-gpu-test: tests/droid_gpu_test.c src/droid/droid_gpu.c src/droid/droid_gpu.h src/droid/droid_admin.h src/gpu/swrender.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/droid_gpu_test.c src/droid/droid_gpu.c
	./$@ || { rm -f $@; exit 1; }

# the planes of the buffers Android's composer sends in one piece on the graphics card (src/wl/droidbuf.h)
build/obj/wl/wl.o: src/wl/droidbuf.h
test: build/droidbuf-test
build/droidbuf-test: tests/droidbuf_test.c src/wl/droidbuf.h src/gpu/gpu.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=all -o $@ tests/droidbuf_test.c
	./$@ || { rm -f $@; exit 1; }

# an Android layer that can't be shown never ends the composer's connection (tests/droidbuf_headless.sh)
test: build/droidbuf-client build/lord-server-test
build/droidbuf-client: tests/droidbuf_client.c $(CLIENT_GEN)
	$(CC) $(CFLAGS) -D_GNU_SOURCE -Ibuild/gen $(WARN) -std=c11 -o $@ tests/droidbuf_client.c $(filter %.c,$(CLIENT_GEN)) -lwayland-client

# the clipboard rule for Android (wl.c, hook X29; tests/droidclip_headless.sh): a selection offered by a client in the
# lordos.android security context is taken only while one of its windows has the keyboard, an ordinary client unchanged
test: build/droidclip-client build/lord-server-test
build/droidclip-client: tests/droidclip_client.c $(CLIENT_GEN)
	$(CC) $(CFLAGS) -D_GNU_SOURCE -Ibuild/gen $(WARN) -std=c11 -o $@ tests/droidclip_client.c $(filter %.c,$(CLIENT_GEN)) -lwayland-client
# an X11 (Xwayland) clipboard owner for the same suite: with "secret" it advertises x-kde-passwordManagerHint, so
# lord-server must mark the clipboard secret and never offer it to Android (built only where libxcb's headers are)
ifneq ($(wildcard /usr/include/xcb/xcb.h),)
test: build/droidclip-x11own
build/droidclip-x11own: tests/droidclip_x11own.c
	$(CC) $(CFLAGS) -D_GNU_SOURCE $(WARN) -std=c11 -o $@ tests/droidclip_x11own.c -lxcb
endif

# game controllers for Android games (docs/ANDROID-CONTROLLERS.md): the messages (every refusal and random bytes), and
# lord-server's side against an imitation of Android's input reader
test: build/padproto-test build/pads-test
build/padproto-test: tests/padproto_test.c src/droid/padproto.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=all -o $@ tests/padproto_test.c
	./$@ || { rm -f $@; exit 1; }
build/pads-test: tests/pads_test.c src/droid/pads.c src/droid/pads.h src/droid/padproto.h src/inputkind.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) -DPADS_TEST $(CFLAGS) $(WARN) -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=all -o $@ tests/pads_test.c src/droid/pads.c
	./$@ || { rm -f $@; exit 1; }
build/obj/droid/pads.o build/obj/main.o build/obj/ui/js_android.o: src/droid/pads.h src/droid/padproto.h
# both real ends of that line together: pads.c and the class the image's EventHub has (src/droid/android/LordPads.h)
test: build/lordpads-test
build/lordpads-test: tests/lordpads_test.cpp src/droid/android/LordPads.h src/droid/pads.c src/droid/pads.h src/droid/padproto.h src/inputkind.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) -DPADS_TEST $(CFLAGS) $(WARN) -std=c11 -fsanitize=address,undefined -c -o build/lordpads-test.o src/droid/pads.c
	$(CXX) $(CPPFLAGS) -DPADS_TEST -Isrc/droid -O2 -g -Wall -Wextra -std=c++20 -fsanitize=address,undefined -fno-sanitize-recover=all -o $@ tests/lordpads_test.cpp build/lordpads-test.o
	./$@ 2>/dev/null || { rm -f $@; exit 1; }

# which app drew each layer of an Android window (src/wl/droidlayers.c), with a libwayland client as Android's composer
DLAY_GEN := build/gen/lordos-layer-source-v1-protocol.h build/gen/lordos-layer-source-v1-protocol.c build/gen/client/lordos-layer-source-v1-client-protocol.h
# the same end to end, with a stand-in for Android's composer (tests/droidlayers_headless.sh, run by tests/run_suites.sh)
DLAY_CLIENT := $(foreach p,xdg-shell security-context-v1,build/gen/client/$(p)-client-protocol.h build/gen/client/$(p)-protocol.c)
build/droidlayers-client: tests/droidlayers_client.c $(DLAY_GEN) $(DLAY_CLIENT)
	$(CC) $(CFLAGS) -D_GNU_SOURCE -Ibuild/gen $(WARN) -std=c11 -o $@ tests/droidlayers_client.c build/gen/lordos-layer-source-v1-protocol.c $(filter %.c,$(DLAY_CLIENT)) -lwayland-client
test: build/droidlayers-client
test: build/droidlayers-test
build/droidlayers-test: tests/droidlayers_test.c src/wl/droidlayers.c src/wl/droidlayers.h $(DLAY_GEN)
	@mkdir -p build
	$(CC) -D_GNU_SOURCE $(CFLAGS) -Ibuild/gen $(WARN) -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=all -o $@ tests/droidlayers_test.c src/wl/droidlayers.c build/gen/lordos-layer-source-v1-protocol.c -lwayland-server -lwayland-client
	ASAN_OPTIONS=detect_leaks=0 ./$@ || { rm -f $@; exit 1; }
