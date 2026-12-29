# The lordos-backup command (src/cli/lordosbackup.c, docs/SYSTEM.md "Backups from the terminal"; approved by the
# maintainer 2026-11-29): Backups from the terminal through the session's lord-server (backup/bkclisrv.c, the
# channel's requests and answers in backup/bkcli.c). libc only. Installed as /usr/lib/lordos/bin/lordos-backup with
# /usr/bin/lordos-backup a link to it (tools/iso/mkdeb.sh).
BKCLI_SRC := src/cli/lordosbackup.c src/backup/bkcli.c src/cli/mcli.c src/sec/json.c
all: build/lordos-backup
build/lordos-backup: $(BKCLI_SRC) src/backup/bkcli.h src/cli/mcli.h src/sec/json.h src/web/weblangid.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=gnu11 -o $@ $(BKCLI_SRC)

# the channel's requests and answers (every verb and field rule, the formatter against the parser, a fuzz pass), the
# rules against the engine's own (bk_id_valid, bk_rel_valid), the snapshots folder's name parts and the home folder's
# paths, under ASan and UBSan
test: build/bkcli-test
build/bkcli-test: tests/bkcli_test.c src/backup/bkcli.c src/backup/bkcli.h src/backup/engine.c src/share/shserved.c src/backup/crypt.c src/backup/store.c src/backup/age.c src/pkg/crypto.c src/fsops.c src/sec/json.c build/obj/vault/monocypher.o
	@mkdir -p build
	$(CC) $(CPPFLAGS) -isystem ../third_party/monocypher $(CFLAGS) -fsanitize=address,undefined -fno-sanitize-recover=undefined $(WARN) -std=gnu11 \
		-o $@ tests/bkcli_test.c src/backup/bkcli.c src/backup/engine.c src/share/shserved.c src/backup/crypt.c src/backup/store.c src/backup/age.c src/pkg/crypto.c src/fsops.c src/sec/json.c build/obj/vault/monocypher.o -lpthread
	./$@ || { rm -f $@; exit 1; }

# end to end (tests/backup_cli_e2e.py): a headless lord-server-test in its own user and mount namespaces (an empty
# folder over the real home, a tmpfs over the runtime folder, a tmpfs disk as the destination), driven only by the
# command: status, now --wait, list, ls, restore of two paths --wait, restore --replace, delete. And tests/backup_notice_e2e.py: what the command
# opens stays open only when the desktop showed the notice (it needs the default theme's bundle: npm run build)
.PHONY: e2e-backup-cli
e2e-backup-cli: build/lord-server-test build/lordos-backup build/backup-keys-test
	python3 tests/backup_cli_e2e.py
	python3 tests/backup_notice_e2e.py || [ $$? = 77 ]
