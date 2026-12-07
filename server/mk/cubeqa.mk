# The desktop cube's QA (docs/CUBE.md "Tests and measurements"): security invariants under random input, the
# official-only gating, a community theme against the real policy, and the GPU harness (frame times per quality
# level, scripted scenes with screenshots, the snapshot's protected fill) on a surfaceless context: Mesa llvmpipe by
# default (correctness only), a real GPU only with --hw (tools/cube/bench-real-gpu.sh).
CUBE_CORE_SRC := $(wildcard src/cube/input.c src/cube/physics.c src/cube/prism.c src/cube/guard.c src/cube/gate.c)
ifeq ($(words $(CUBE_CORE_SRC)),5)
test: build/cube-qa-test
build/cube-qa-test: tests/cube_qa_test.c $(CUBE_CORE_SRC) $(wildcard src/cube/*.h)
	@mkdir -p build
	$(CC) $(CPPFLAGS) -O1 -g $(WARN) -std=gnu11 -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer \
	    -o $@ tests/cube_qa_test.c $(CUBE_CORE_SRC) src/sec/json.c -lm
	CUBE_QA_FINITE=1 ./$@ || { rm -f $@; exit 1; }
	CUBE_QA_SEED=7 ./$@ || { rm -f $@; exit 1; }
endif
test: cube-gating
cube-gating:
	node tests/cube_gating_test.mjs
.PHONY: cube-gating
# a community theme against the real policy (a headless session, slow): test-full
test-full: cube-community-headless
cube-community-headless: build/lord-server
	tests/cube_community_headless.sh; r=$$?; [ $$r -eq 0 ] || [ $$r -eq 77 ]
.PHONY: cube-community-headless
# The GPU harness (tests/cube_bench.c): perf | scene SCRIPT OUTDIR | secure. Built when the prism pass exists and the
# GPU path is on (the aquarium without codesig: its procedural stand-in fish, as when the asset package is absent);
# `make cube-bench-check` runs `secure` and a short scripted scene on llvmpipe (77: no render node).
CUBE_GL_SRC := $(filter-out src/cube/sstub.c,$(wildcard src/cube/*.c)) src/media/nv12.c
CUBE_GL_OBJ := $(if $(wildcard src/cube/gltf.c),build/obj/ui/stb.o)
ifneq ($(wildcard src/cube/view.c),)
ifeq ($(GPU),1)
build/cube-bench: tests/cube_bench.c $(CUBE_GL_SRC) src/gpu/gpu.c src/gpu/gscissor.c src/kms.c src/canvas.c src/par.c src/sec/json.c $(wildcard src/cube/*.h) src/gpu/gpuext.h $(CUBE_GL_OBJ)
	@mkdir -p build
	$(CC) $(CPPFLAGS) -DAQUA_NO_CODESIG $(CFLAGS) $(WARN) -std=gnu11 -o $@ tests/cube_bench.c $(CUBE_GL_SRC) src/gpu/gpu.c src/gpu/gscissor.c src/kms.c \
	    src/canvas.c src/par.c src/sec/json.c $(CUBE_GL_OBJ) $(LDLIBS)
test-full: cube-bench-check
cube-bench-check: build/cube-bench
	./build/cube-bench secure; r=$$?; [ $$r -eq 0 ] || [ $$r -eq 77 ]
	./build/cube-bench scene tests/cube_scenes/smoke.txt build/cube-shots; r=$$?; [ $$r -eq 0 ] || [ $$r -eq 77 ]
.PHONY: cube-bench-check
endif
endif
# S's open question (api.md §7): snapshots of scanout buffers with vendor modifiers, offscreen (tests/cube_modifier_probe.c)
ifeq ($(GPU),1)
build/cube-modifier-probe: tests/cube_modifier_probe.c src/gpu/gpu.c src/gpu/gscissor.c src/kms.c src/canvas.c src/par.c src/media/nv12.c src/gpu/gpu.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) -DLORD_GPU_SNAP_TEST $(CFLAGS) $(WARN) -std=gnu11 -o $@ tests/cube_modifier_probe.c src/gpu/gpu.c src/gpu/gscissor.c \
	    src/kms.c src/canvas.c src/par.c src/media/nv12.c $(LDLIBS)
endif
