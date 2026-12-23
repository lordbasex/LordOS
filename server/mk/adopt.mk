# which processes lord-sessiond takes for sessions when it starts, over a /proc of the test's own
build/adopt-test: tests/adopt_test.c src/remote/adopt.c src/remote/adopt.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -fsanitize=address,undefined -fno-sanitize-recover=undefined $(WARN) -std=c11 -o $@ tests/adopt_test.c src/remote/adopt.c
	./$@ || { rm -f $@; exit 1; }
test: build/adopt-test
