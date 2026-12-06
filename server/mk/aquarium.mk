# The Cube aquarium (src/cube/aquarium*.c, aquasim.c, aquagen.c, aquaspecies.c; docs/CUBE.md "Aquarium"): the reef
# tank drawn inside the prism. Its .c files are linked into lord-server by mk/cube.mk (every src/cube/*.c); the GL
# code compiles only with GPU=1. The fish models are read through codesig_load from themes/cube/assets/aquarium/*.glb, which
# ship with the theme's asset package (not this repository); without them the scene draws procedural stand-ins.
AQUA_PURE := src/cube/aquasim.c src/cube/aquagen.c src/cube/aquaspecies.c
AQUA_HDR  := src/cube/aquasim.h src/cube/aquagen.h src/cube/aquaspecies.h src/cube/aquarium.h

# the fish physics (containment for every prism, schools, separation, banking, feeding, determinism, cost) and the
# procedural geometry (bounded, finite, inside the glass for every face count and quality), under ASan and UBSan
test: build/aquarium-test
build/aquarium-test: tests/aquasim_test.c $(AQUA_PURE) $(AQUA_HDR)
	@mkdir -p build
	$(CC) $(CPPFLAGS) -O1 -g $(WARN) -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer \
	    -o $@ tests/aquasim_test.c $(AQUA_PURE) -lm
	./$@ || { rm -f $@; exit 1; }

# The scene drawn headless on Mesa's llvmpipe (EGL surfaceless; a hardware renderer is refused): the hook's GL state
# contract, no GL error for every face count and quality, a picture with content, frame times per quality, context
# loss and rebuild. With AQUA_MODELS=<folder of the converted .glb> it also checks that every fish shown came from
# the pack. Prints "skipped" without EGL surfaceless. Correctness only: llvmpipe's times say nothing about a GPU.
# (needs the engine's src/cube/scene.h and the glTF reader's src/cube/gltf.c, from feat/cube-engine and feat/cube-gltf)
ifeq ($(GPU)$(if $(wildcard src/cube/scene.h),y)$(if $(wildcard src/cube/gltf.c),y),1yy)
AQUA_MODELS ?=
test: build/aquarium-render
build/aquarium-render: tests/aquarium_render.c src/cube/aquarium.c $(AQUA_PURE) src/cube/gltf.c src/sec/json.c src/ui/stb.c \
                       $(AQUA_HDR) src/cube/gltf.h src/cube/scene.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) -DAQUA_NO_CODESIG $(CFLAGS) $(WARN) -std=gnu11 -o $@ tests/aquarium_render.c src/cube/aquarium.c \
	    $(AQUA_PURE) src/cube/gltf.c src/sec/json.c src/ui/stb.c $(shell pkg-config --libs egl glesv2) -lm
	./$@ --frames 10 $(if $(AQUA_MODELS),--models $(AQUA_MODELS)) || { rm -f $@; exit 1; }
endif
