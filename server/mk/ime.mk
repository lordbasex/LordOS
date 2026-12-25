# Input methods (src/ime.c, docs/LANGUAGES.md); build/ime-test itself is in the Makefile.
# the person's own dictionary: a large one whole, and what can't be used said (GitHub #646)
build/ime-dict-test: tests/ime_dict_test.c src/ime.c src/ime.h src/keyboard.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=undefined -o $@ tests/ime_dict_test.c src/ime.c
	./$@ 2>/dev/null || { rm -f $@; exit 1; }
test: build/ime-dict-test
