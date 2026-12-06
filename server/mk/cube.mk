# The desktops cube (src/cube, docs/CUBE.md; AGENTS.md "The cube"): the prism, its physics and input (agent E), the
# snapshots and guards (S: snap.c, guard.c), the glTF reader (G) and the aquarium (A). Off by default: lord.cube opens
# only for an official theme that supports "cube", never while a capture, a prompt, the lock or an agent's input holds.
# sstub.c holds weak, fail-closed stand-ins for S's functions until snap.c and guard.c are linked.
CUBE_HDR := $(wildcard src/cube/*.h) src/gpu/gpuext.h src/gpu/swrender.h src/ui/js_cube.h
# (lordmodel.c is the sandboxed helper lord-model's main, mk/lordmodel.mk: never linked into lord-server)
CUBE_SRC := src/cube/prism.c src/cube/physics.c src/cube/input.c src/cube/view.c src/cube/sstub.c src/cube/gate.c src/ui/js_cube.c \
            $(filter-out src/cube/prism.c src/cube/physics.c src/cube/input.c src/cube/view.c src/cube/sstub.c src/cube/gate.c \
                         src/cube/lordmodel.c,$(wildcard src/cube/*.c))
CUBE_OBJ := $(CUBE_SRC:src/%.c=build/obj/%.o)
$(CUBE_OBJ): $(CUBE_HDR)
build/obj/ui/js.o build/obj/main.o build/obj-testhooks/main.o build/obj/gpu/gpu.o build/obj/ui/js_sys.o: $(CUBE_HDR)
build/lord-server: $(CUBE_OBJ)

# the math, prism, physics, state machine, guards' effect and input (no GL)
test: build/cube-test
CUBE_PURE := src/cube/prism.c src/cube/physics.c src/cube/input.c src/cube/gate.c src/cube/bgpace.c
build/cube-test: tests/cube_test.c $(CUBE_PURE) $(CUBE_HDR)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -D_GNU_SOURCE -o $@ tests/cube_test.c $(CUBE_PURE) -lm
	./$@ || { rm -f $@; exit 1; }

# The GL pass on a surfaceless EGL context of a render node (Mesa's llvmpipe is enough for correctness; a real GPU is
# not proven by it): the prism drawn, faces where they should be, no read back of a face, GL errors turn it off.
# Not run by `make test` (it needs /dev/dri/renderD*): tests/run_suites.sh runs it and reports "skipped" without one.
ifeq ($(GPU),1)
build/cube-render-test: tests/cube_render_test.c src/gpu/gpu.c src/gpu/gscissor.c src/kms.c src/canvas.c src/par.c src/media/nv12.c \
                        $(CUBE_PURE) src/cube/view.c src/cube/sstub.c $(CUBE_HDR) src/gpu/gpu.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=gnu11 -o $@ tests/cube_render_test.c src/gpu/gpu.c src/gpu/gscissor.c src/kms.c \
	    src/canvas.c src/par.c src/media/nv12.c $(CUBE_PURE) src/cube/view.c src/cube/sstub.c $(shell pkg-config --libs gbm egl glesv2) -lm -lpthread
all: build/cube-render-test
endif
