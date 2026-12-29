# A password and a security key together (src/vault/both.c), with vectors that another program made (tests/both_vectors.py)
BOTH_SRC := src/vault/both.c src/vault/vjson.c src/vault/smem.c src/vault/vcrypto.c src/pkg/crypto.c
build/both-test: tests/both_test.c tests/both_vectors.json $(BOTH_SRC) src/vault/both.h src/vault/vjson.h src/vault/vcrypto.h src/vault/smem.h src/pkg/crypto.h build/obj/vault/monocypher.o
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(VAULT_CPP) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/both_test.c $(BOTH_SRC) build/obj/vault/monocypher.o -lpthread -lm
	./$@ || { rm -f $@; exit 1; }
test: build/both-test
