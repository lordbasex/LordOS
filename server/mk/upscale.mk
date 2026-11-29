# Image upscaling (docs/AI.md "Image"; AGENTS.md "lord-upscale", approved by the maintainer on 2026-11-28): lord-upscale,
# lord-doc's helper loop (src/doc/helper.c) built with -DLORD_HELPER_UPSCALE and only src/doc/h_upscale.c, the only
# binary that links ncnn (BSD-3-Clause). ncnn is the release tools/upscale/fetch-ncnn.sh pins (third_party/ncnn, ignored
# by git), built here as a static library: Vulkan compute with its own Vulkan header and glslang (both in the release's
# full source; libvulkan.so.1 is dlopen'd when it runs, so nothing Vulkan is needed to build), ncnn's own small OpenMP
# runtime (no libgomp), the CPU kernels of every x86-64 generation picked at run time. Without the source or cmake,
# make skips lord-upscale (UPSCALEHELPER=0). src/upscale/upsproto.c (the request's checks and the tiling plan) is plain
# C that lord-server and the helper share, and its test runs without ncnn.
NCNN_DIR := ../third_party/ncnn
UPSCALEHELPER ?= $(shell [ -f $(NCNN_DIR)/src/c_api.h ] && command -v cmake >/dev/null 2>&1 && command -v $(CXX) >/dev/null 2>&1 && echo 1 || echo 0)
ifeq ($(UPSCALEHELPER),1)
ALL += build/lord-upscale
all: build/lord-upscale
# tests/upscale_test.sh (run by tests/run_suites.sh) needs both
test: build/lord-upscale build/upscale-run
endif

NCNN_FLAGS := -DCMAKE_BUILD_TYPE=Release -DNCNN_VULKAN=ON -DNCNN_SIMPLEVK=ON -DNCNN_SYSTEM_GLSLANG=OFF \
              -DNCNN_OPENMP=ON -DNCNN_SIMPLEOMP=ON -DNCNN_SHARED_LIB=OFF -DNCNN_C_API=ON -DNCNN_STDIO=ON -DNCNN_STRING=ON \
              -DNCNN_BUILD_TOOLS=OFF -DNCNN_BUILD_EXAMPLES=OFF -DNCNN_BUILD_BENCHMARK=OFF -DNCNN_BUILD_TESTS=OFF \
              -DNCNN_PYTHON=OFF -DNCNN_INSTALL_SDK=ON -DNCNN_PLATFORM_API=OFF -DNCNN_PIXEL_DRAWING=OFF \
              -DNCNN_RUNTIME_CPU=ON -DCMAKE_POSITION_INDEPENDENT_CODE=ON -DCMAKE_INSTALL_PREFIX=$(CURDIR)/build/ncnn-sdk
build/ncnn-sdk/lib/libncnn.a: $(NCNN_DIR)/src/c_api.h $(NCNN_DIR)/.lordos-ncnn
	@mkdir -p build/ncnn
	cmake -S $(NCNN_DIR) -B build/ncnn $(NCNN_FLAGS) > build/ncnn.log 2>&1 || { tail -20 build/ncnn.log; exit 1; }
	cmake --build build/ncnn --parallel $(shell nproc) >> build/ncnn.log 2>&1 || { tail -30 build/ncnn.log; exit 1; }
	cmake --install build/ncnn >> build/ncnn.log 2>&1 || { tail -10 build/ncnn.log; exit 1; }
	touch $@

NCNN_LIBS := build/ncnn-sdk/lib/libncnn.a build/ncnn-sdk/lib/libglslang.a build/ncnn-sdk/lib/libglslang-default-resource-limits.a
UPS_HDR := src/upscale/upsproto.h $(wildcard src/doc/*.h) src/sec/sandbox.h src/sec/cgroup.h src/sec/json.h
# every C file built again with -DLORD_HELPER_UPSCALE into its own folder (helper.c's lockdown depends on it); the
# link is C++'s (ncnn), with libstdc++ as a shared library
LU_C := src/doc/helper.c src/doc/h_upscale.c src/upscale/upsproto.c src/doc/wire.c src/sec/json.c src/sec/sandbox.c src/sec/cgroup.c
LU_OBJ := $(LU_C:src/%.c=build/obj/lu/%.o) build/obj/lu/upscale/upsgpu.o
build/obj/lu/%.o: src/%.c $(UPS_HDR) build/ncnn-sdk/lib/libncnn.a
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) -DLORD_HELPER_UPSCALE $(CFLAGS) $(WARN) -std=gnu11 -isystem build/ncnn-sdk/include/ncnn -c -o $@ $<
build/obj/lu/upscale/upsgpu.o: src/upscale/upsgpu.cpp build/ncnn-sdk/lib/libncnn.a
	@mkdir -p $(dir $@)
	$(CXX) -O2 -g $(WARN) -std=c++11 -fno-exceptions -fno-rtti -isystem build/ncnn-sdk/include/ncnn -c -o $@ $<
# glslang's archives come out of the same ncnn install as libncnn.a: they wait for it (a parallel make otherwise
# looked for a rule to make them and stopped)
build/ncnn-sdk/lib/libglslang.a build/ncnn-sdk/lib/libglslang-default-resource-limits.a: build/ncnn-sdk/lib/libncnn.a
	@test -f $@ || { echo "$@: not installed by the ncnn build"; exit 1; }; touch $@
build/lord-upscale: $(LU_OBJ) $(NCNN_LIBS)
	$(CXX) $(CFLAGS) -o $@ $(LU_OBJ) $(NCNN_LIBS) -lpthread -ldl -lm
	chmod g-w $@

# lord-upscale without lord-server: the end-to-end test's client and the wallpapers' tool (tests/upscale_run.c)
build/upscale-run: tests/upscale_run.c src/upscale/upsproto.c src/doc/wire.c src/sec/json.c src/upscale/upsproto.h $(wildcard src/doc/*.h)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=gnu11 -o $@ tests/upscale_run.c src/upscale/upsproto.c src/doc/wire.c src/sec/json.c -lm

# lord-server's side: the request's checks and sizes (src/ui/js_media.c, lord.media.upscale*); no ncnn
UPS_SRV_OBJ := build/obj/upscale/upsproto.o
$(UPS_SRV_OBJ): src/upscale/upsproto.h src/sec/json.h
build/lord-server: $(UPS_SRV_OBJ)
build/obj/ui/js_media.o: src/upscale/upsproto.h

# the request's parser and limits fuzzed (ASan, UBSan), the sizes, the tiles, the area filter and lord-server's check
# of the answer; no ncnn, no model (tests/upscale_proto_test.c)
test: build/upscale-proto-test
build/upscale-proto-test: tests/upscale_proto_test.c src/upscale/upsproto.c src/sec/json.c src/upscale/upsproto.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=gnu11 -fsanitize=address,undefined -fno-sanitize-recover=undefined -o $@ tests/upscale_proto_test.c src/upscale/upsproto.c src/sec/json.c -lm
	./$@ || { rm -f $@; exit 1; }
