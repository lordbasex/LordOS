# The cube's snapshots and guards (src/cube/snap.c, src/cube/guard.c; docs/CUBE.md; AGENTS.md "The cube"): pictures of
# desktops kept on the GPU with every protected box filled before they are kept, never readable; when the cube may
# show. libc only (the GL part is gpu.c's gpu_snap_compose). Inert until an official theme that supports the cube asks.
CUBE_SNAP_SRC := src/cube/snap.c src/cube/guard.c
CUBE_SNAP_OBJ := $(CUBE_SNAP_SRC:src/%.c=build/obj/%.o)
CUBE_SNAP_HDR := src/cube/snap.h src/cube/guard.h
# linked into lord-server by mk/cube.mk (every src/cube/*.c)
$(CUBE_SNAP_OBJ): $(CUBE_SNAP_HDR) src/ui/ui.h src/canvas.h
build/obj/main.o build/obj-testhooks/main.o build/obj/remote/mirror.o build/obj/gpu/gpu.o: $(CUBE_SNAP_HDR)

# the budget, what is filled and its mapping (a property test), the rules for taking one, the guards and the kill
# switch, against a fake lord-server, under ASan and UBSan
test: build/cube-snap-test
build/cube-snap-test: tests/cube_snap_test.c $(CUBE_SNAP_SRC) $(CUBE_SNAP_HDR) src/ui/ui.h src/cube/input.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) -O1 -g $(WARN) -std=gnu11 -fsanitize=address,undefined -fno-sanitize-recover=all -o $@ tests/cube_snap_test.c $(CUBE_SNAP_SRC) src/sec/json.c -lm
	./$@ || { rm -f $@; exit 1; }

ifeq ($(GPU),1)
# The GPU side on a surfaceless context of a render node (never a display): a source with a "secret" colour in its
# protected boxes drawn into a snapshot, which must hold none of it, must be refused by every read back, and keeps
# the rest of the picture. Run by tests/run_suites.sh (Mesa's software renderer unless CUBE_SNAP_REAL_GPU=1).
build/cube-snap-gpu-test: tests/cube_snap_gpu_test.c src/gpu/gpu.c src/gpu/gscissor.c src/kms.c src/canvas.c src/par.c src/media/nv12.c src/gpu/gpu.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) -DLORD_GPU_SNAP_TEST $(CFLAGS) $(WARN) -std=gnu11 -o $@ tests/cube_snap_gpu_test.c src/gpu/gpu.c src/gpu/gscissor.c \
	    src/kms.c src/canvas.c src/par.c src/media/nv12.c $(LDLIBS)
test: build/cube-snap-gpu-test
endif
