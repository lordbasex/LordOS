# Speech to text (docs/VOICE.md "Dictation"; approved by the maintainer on 2026-11-30): lord-stt, the sandboxed helper
# that turns a dictation into text with a Whisper model (src/stt/lordstt.c). It is the only binary that links
# whisper.cpp (MIT) and its ggml: whisper.cpp at the commit tools/stt/fetch-whispercpp.sh pins, in
# third_party/whispercpp (ignored by git), built here as shared libraries, CPU only, with ggml's CPU kernels of every
# x86-64 generation as backend modules (GGML_BACKEND_DL, GGML_CPU_ALL_VARIANTS) that lord-stt loads from
# build/lib/stt (installed in /usr/lib/lordos/lib/stt) before its sandbox. Without the source or cmake, make skips
# lord-stt (STTHELPER=0). src/stt/sttproto.c (the request and answer lines, the resampling, the text's cleaning) is
# plain C that lord-server and the helper share; its test runs without whisper.cpp.
WHISPERCPP_DIR := ../third_party/whispercpp
STTHELPER ?= $(shell [ -f $(WHISPERCPP_DIR)/include/whisper.h ] && command -v cmake >/dev/null 2>&1 && command -v $(CXX) >/dev/null 2>&1 && echo 1 || echo 0)
ifeq ($(STTHELPER),1)
ALL += build/lord-stt
all: build/lord-stt
endif

WHISPERCPP_FLAGS := -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=ON -DGGML_NATIVE=OFF -DGGML_BACKEND_DL=ON \
                    -DGGML_CPU_ALL_VARIANTS=ON -DGGML_OPENMP=OFF -DGGML_CCACHE=OFF \
                    -DWHISPER_BUILD_TESTS=OFF -DWHISPER_BUILD_EXAMPLES=OFF -DWHISPER_BUILD_SERVER=OFF \
                    -DWHISPER_SDL2=OFF -DWHISPER_CURL=OFF -DWHISPER_FFMPEG=OFF
build/lib/stt/libwhisper.so.1: $(WHISPERCPP_DIR)/include/whisper.h
	@mkdir -p build/whispercpp build/lib/stt
	cmake -S $(WHISPERCPP_DIR) -B build/whispercpp $(WHISPERCPP_FLAGS) > build/whispercpp.log 2>&1 || { tail -20 build/whispercpp.log; exit 1; }
	cmake --build build/whispercpp --parallel $(shell nproc) >> build/whispercpp.log 2>&1 || { tail -30 build/whispercpp.log; exit 1; }
	rm -f build/lib/stt/*.so*
	cp -P $$(find build/whispercpp -name 'libwhisper.so*' -o -name 'libggml*.so*' -o -name 'libggml-cpu-*.so') build/lib/stt/
	test -f $@

STT_HDR := src/stt/sttproto.h src/sec/sandbox.h src/sec/cgroup.h
build/lord-stt: src/stt/lordstt.c src/stt/sttproto.c src/sec/sandbox.c src/sec/cgroup.c src/sec/json.c $(STT_HDR) build/lib/stt/libwhisper.so.1
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=gnu11 -isystem $(WHISPERCPP_DIR)/include -isystem $(WHISPERCPP_DIR)/ggml/include -o $@ \
		src/stt/lordstt.c src/stt/sttproto.c src/sec/sandbox.c src/sec/cgroup.c src/sec/json.c \
		-Lbuild/lib/stt -l:libwhisper.so.1 -lggml -lggml-base -Wl,-rpath,'$$ORIGIN/../lib/stt:$$ORIGIN/lib/stt' -lm
	chmod g-w $@

# lord-server's side: the request and answer lines, the resampling (src/stt/sttproto.c) and dictation (src/stt/dictate.c,
# src/stt/sttrun.c); no whisper.cpp
STT_SRV_OBJ := build/obj/stt/sttproto.o build/obj/stt/sttrun.o build/obj/stt/sttseg.o build/obj/stt/dictate.o
$(STT_SRV_OBJ): src/stt/sttproto.h src/stt/sttrun.h src/stt/sttseg.h src/stt/dictate.h
build/lord-server: $(STT_SRV_OBJ)

# the lines' parsers fuzzed (ASan, UBSan), the resampling, the text's cleaning, the models' table (tests/stt_proto_test.c)
test: build/stt-proto-test
build/stt-proto-test: tests/stt_proto_test.c src/stt/sttproto.c src/stt/sttproto.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=gnu11 -fsanitize=address,undefined -fno-sanitize-recover=undefined -o $@ tests/stt_proto_test.c src/stt/sttproto.c -lm
	./$@ || { rm -f $@; exit 1; }

# a dictation cut into pieces at the pauses (src/stt/sttseg.c): made-up speech and silence, the room's noise, the longest
# piece, the order, the lines Whisper writes for no words (tests/stt_seg_test.c; ASan, UBSan)
test: build/stt-seg-test
build/stt-seg-test: tests/stt_seg_test.c src/stt/sttseg.c src/stt/sttproto.c src/stt/sttseg.h src/stt/sttproto.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=gnu11 -fsanitize=address,undefined -fno-sanitize-recover=undefined -o $@ tests/stt_seg_test.c src/stt/sttseg.c src/stt/sttproto.c -lm
	./$@ || { rm -f $@; exit 1; }

# dictation piece by piece (src/stt/dictate.c) with a made-up microphone ring and a made-up lord-stt: the pieces' order,
# what is taken and when, Stop, Cancel, the limits, a failing helper, a restriction, the owner (tests/dictate_test.c)
test: build/dictate-test
build/dictate-test: tests/dictate_test.c src/stt/dictate.c src/stt/sttseg.c src/stt/sttproto.c src/stt/dictate.h src/stt/sttseg.h src/stt/sttproto.h src/stt/sttrun.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=gnu11 -fsanitize=address,undefined -fno-sanitize-recover=undefined -o $@ tests/dictate_test.c src/stt/dictate.c src/stt/sttseg.c src/stt/sttproto.c -lpthread -lm
	./$@ || { rm -f $@; exit 1; }

# lord-stt end to end (tests/stt_test.sh, run by tests/run_suites.sh): a real model and whisper.cpp's sample, the
# sandbox, and every bad request or descriptor refused
ifeq ($(STTHELPER),1)
test: build/lord-stt build/stt-run
endif
build/stt-run: tests/stt_run.c src/stt/sttrun.c src/stt/sttproto.c src/stt/sttseg.c src/stt/sttrun.h src/stt/sttproto.h src/stt/sttseg.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=gnu11 -o $@ tests/stt_run.c src/stt/sttrun.c src/stt/sttproto.c src/stt/sttseg.c -lpthread -lm
