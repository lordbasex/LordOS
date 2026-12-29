# Input methods (src/ime.c, docs/LANGUAGES.md); build/ime-test itself is in the Makefile.
# the person's own dictionary: a large one whole, and what can't be used said (GitHub #646)
IME_SRC := src/ime.c src/imelearn.c src/bgsave.c
IME_HDR := src/ime.h src/imelearn.h src/bgsave.h src/keyboard.h
build/ime-dict-test: tests/ime_dict_test.c $(IME_SRC) $(IME_HDR)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=undefined -o $@ tests/ime_dict_test.c $(IME_SRC) -lpthread
	./$@ 2>/dev/null || { rm -f $@; exit 1; }
test: build/ime-dict-test
# the words chosen before come first, and what must not be remembered isn't (GitHub #537)
build/ime-learn-test: tests/ime_learn_test.c $(IME_SRC) $(IME_HDR)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=undefined -o $@ tests/ime_learn_test.c $(IME_SRC) -lpthread
	./$@ || { rm -f $@; exit 1; }
test: build/ime-learn-test
# how a phrase is split into words: loanwords, endings, and the phrases of tests/ime-ja.txt (GitHub #537, #697)
build/ime-phrase-test: tests/ime_phrase_test.c tests/ime-ja.txt tests/ime-ja-sets.txt $(IME_SRC) $(IME_HDR)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=undefined -o $@ tests/ime_phrase_test.c $(IME_SRC) -lpthread
	./$@ || { rm -f $@; exit 1; }
test: build/ime-phrase-test
test: ime-model-test
ime-model-test:
	@if command -v node >/dev/null 2>&1; then node tests/ime_model_test.mjs && if [ -d ../node_modules/esbuild ]; then node tests/focus_scene_test.mjs ime_field_scene.mjs; else echo "ime_field_scene: skipped: needs npm install"; fi; else echo "ime_model_test: skipped: needs node"; fi
.PHONY: ime-model-test
