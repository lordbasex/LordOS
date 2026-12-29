# New encrypted backups (docs/BACKUP-KEYS.md). Files in the age format (src/backup/age.c): its published vectors, a program made from the
# specification and, when it is installed, age itself (tests/age_vectors.py, run by tests/run_suites.sh); and hostile ones
BKAGE_CC = $(CC) $(CPPFLAGS) -isystem ../third_party/monocypher $(CFLAGS) $(WARN) -std=c11
BKAGE_SAN := -g -fsanitize=address,undefined -fno-sanitize-recover=undefined
build/age-tool: tests/age_tool.c src/backup/age.c src/backup/age.h src/pkg/crypto.c build/obj/vault/monocypher.o
	@mkdir -p build
	$(BKAGE_CC) $(BKAGE_SAN) -o $@ tests/age_tool.c src/backup/age.c src/pkg/crypto.c build/obj/vault/monocypher.o
# 5 s here; by hand, build/age-fuzz SECONDS [SEED]
build/age-fuzz: tests/age_fuzz.c tests/covfuzz.h src/backup/age.c src/backup/age.h src/pkg/crypto.c build/obj/vault/monocypher.o
	@mkdir -p build
	$(BKAGE_CC) $(BKAGE_SAN) -fsanitize-coverage=trace-pc -o $@ tests/age_fuzz.c src/pkg/crypto.c build/obj/vault/monocypher.o
	./$@ 5 || { rm -f $@; exit 1; }
test: build/age-tool build/age-fuzz
