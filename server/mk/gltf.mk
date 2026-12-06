# The Cube aquarium's glTF reader (src/cube/gltf.c; docs/CUBE.md, "Aquarium"): LordOS's own minimal GLB parser for
# the signed fish models. gltf-test: hand-made valid and broken files (plus the converted fish when they are there);
# gltf-fuzz: the same reader under ASan+UBSan with mutated JSON, BIN and container bytes. The renderer (aquarium)
# links src/cube/gltf.c into lord-server; stb_image is the object lord-server already has (src/ui/stb.c).
GLTF_SRC := src/cube/gltf.c src/sec/json.c
GLTF_HDR := src/cube/gltf.h src/sec/json.h tests/gltf_build.h

test: build/gltf-test build/gltf-fuzz
build/gltf-test: tests/gltf_test.c $(GLTF_SRC) $(GLTF_HDR) build/obj/ui/stb.o
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/gltf_test.c $(GLTF_SRC) build/obj/ui/stb.o -lm
	./$@ || { rm -f $@; exit 1; }
# stb.c is compiled into the fuzz binary with the sanitizers too, so a bad PNG inside a GLB is checked as well
build/gltf-fuzz: tests/gltf_fuzz.c $(GLTF_SRC) $(GLTF_HDR) src/ui/stb.c
	@mkdir -p build
	$(CC) $(CPPFLAGS) -O1 -g $(WARN) -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer \
	    -o $@ tests/gltf_fuzz.c $(GLTF_SRC) src/ui/stb.c -lm
	./$@ 20000 || { rm -f $@; exit 1; }
# the unit test under ASan+UBSan (not part of `make test`: gltf-fuzz already covers the reader with sanitizers)
build/gltf-test-asan: tests/gltf_test.c $(GLTF_SRC) $(GLTF_HDR) src/ui/stb.c
	@mkdir -p build
	$(CC) $(CPPFLAGS) -O1 -g $(WARN) -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer \
	    -o $@ tests/gltf_test.c $(GLTF_SRC) src/ui/stb.c -lm
	./$@
