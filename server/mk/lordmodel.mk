# The desktop cube for community themes (docs/CUBE.md "Community themes", "Community models"; approved by the
# maintainer on 2026-12-06, AGENTS.md "lord-model"):
#   lord-model     the sandboxed helper that parses a community theme's .glb with LordOS's own reader (src/cube/gltf.c) and
#                  answers a compact blob (src/cube/modelblob.c) over a pipe; libc and stb_image only, no network, no files
#   modelblob.c    the blob, written by lord-model and re-validated by lord-server (modelblob_decode)
#   modelhost.c    lord-server's side: starts it, reads the answer, kills it at LORDMODEL_TIMEOUT_MS
#   gate.c         user activation and rate limits for lord.cube.open / lord.cube.snapshot
# mk/cube.mk links src/cube/*.c into lord-server; lordmodel.c is empty there (it is only built with -DLORD_MODEL_HELPER).
LORD_MODEL_SRC := src/cube/lordmodel.c src/cube/modelblob.c src/cube/gltf.c src/sec/json.c src/sec/sandbox.c src/sec/cgroup.c
LORD_MODEL_HDR := src/cube/gltf.h src/cube/modelblob.h src/sec/json.h src/sec/sandbox.h src/sec/cgroup.h
build/lord-model: $(LORD_MODEL_SRC) $(LORD_MODEL_HDR) build/obj/ui/stb.o
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=gnu11 -DLORD_MODEL_HELPER -o $@ $(LORD_MODEL_SRC) build/obj/ui/stb.o -lm -lpthread
	chmod g-w $@
all: build/lord-model

test: build/cube-gate-test build/modelblob-test build/modelblob-fuzz build/lordmodel-test
# gate.c: activation window, one press one open, foreign input, rate limits, clock going backwards
build/cube-gate-test: tests/cube_gate_test.c src/cube/gate.c src/cube/gate.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/cube_gate_test.c src/cube/gate.c -lm
	./$@ || { rm -f $@; exit 1; }
# the blob: gltf → blob → GltfModel round trips of the hand-made models, images scaled to 512, every refusal
build/modelblob-test: tests/modelblob_test.c src/cube/modelblob.c src/cube/gltf.c src/sec/json.c $(LORD_MODEL_HDR) tests/gltf_build.h build/obj/ui/stb.o
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/modelblob_test.c src/cube/modelblob.c src/cube/gltf.c src/sec/json.c build/obj/ui/stb.o -lm
	./$@ || { rm -f $@; exit 1; }
# lord-server's decoder under ASan+UBSan with mutated blobs (bit flips, counts, lengths, cuts, splices)
build/modelblob-fuzz: tests/modelblob_fuzz.c src/cube/modelblob.c src/cube/gltf.c src/sec/json.c $(LORD_MODEL_HDR) tests/gltf_build.h src/ui/stb.c
	@mkdir -p build
	$(CC) $(CPPFLAGS) -O1 -g $(WARN) -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer \
	    -o $@ tests/modelblob_fuzz.c src/cube/modelblob.c src/cube/gltf.c src/sec/json.c src/ui/stb.c -lm
	./$@ 30000 || { rm -f $@; exit 1; }
# the helper's sandbox probed from inside (no file, no socket, no process, no program, rlimits), then lord-model itself
# through modelhost.c: models equal to the in-process parse, refusals, a hung, a flooding and a crashing stand-in killed
build/lordmodel-test: tests/lordmodel_test.c src/cube/lordmodel.c src/cube/modelhost.c src/cube/modelhost.h $(LORD_MODEL_SRC) $(LORD_MODEL_HDR) tests/gltf_build.h build/obj/ui/stb.o build/lord-model
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=gnu11 -DLORD_MODEL_HELPER -DLORD_MODEL_NO_MAIN -o $@ tests/lordmodel_test.c src/cube/modelhost.c \
	    $(LORD_MODEL_SRC) build/obj/ui/stb.o -lm -lpthread
	./$@ build/lord-model || { rm -f $@; exit 1; }
