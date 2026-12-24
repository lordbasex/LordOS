# Folder sharing on the local network (GitHub #528, docs/FOLDER-SHARING.md). Samba is a separate program run by our own
# unit without root and linked by nothing here:
#  - the helper's closed fileshare-* actions (src/share/fileshare_admin.c) and lord.fileshare (src/ui/js_fileshare.c);
#  - lord-sharemount (src/share/sharemount.c): root, libc only, started only by lordos-fileshare.service.
SHARE_PURE := src/share/shconf.c src/share/shfile.c src/share/shfolder.c
SHARE_HDR := $(wildcard src/share/*.h) src/fsprotect.h src/sec/json.h src/disk/safedm.h
SHARE_SRV_OBJ := $(SHARE_PURE:src/%.c=build/obj/%.o) build/obj/share/shnet.o build/obj/share/shserved.o build/obj/share/fileshare_admin.o build/obj/ui/js_fileshare.o
build/lord-server: $(SHARE_SRV_OBJ)
$(SHARE_SRV_OBJ): $(SHARE_HDR) src/admin.h src/errcode.h src/users/users_admin.h src/ui/js_fileshare.h
build/obj/ui/js.o: src/ui/js_fileshare.h
build/obj/ui/js_vm.o build/obj/termconf.o build/obj/backup/engine.o build/obj/sql/sqlc.o: src/share/shserved.h
build/obj/admin.o build/obj/users/users_admin.o: src/share/fileshare_admin.h
build/obj/fsops.o: src/fsprotect.h

all: build/lord-sharemount
SHAREMOUNT_SRC := src/share/sharemount.c $(SHARE_PURE) src/sec/json.c
build/lord-sharemount: $(SHAREMOUNT_SRC) $(SHARE_HDR)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 $(LDFLAGS) -o $@ $(SHAREMOUNT_SRC)
	chmod g-w $@

# lord-sharenet (src/share/sharenet.c): no privilege, libc only, started only by lordos-fileshare-net.service
all: build/lord-sharenet
SHARENET_SRC := src/share/shnet.c src/net/nl.c src/pkg/crypto.c
build/lord-sharenet: src/share/sharenet.c $(SHARENET_SRC) src/share/shnet.h src/net/netpriv.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 $(LDFLAGS) -o $@ src/share/sharenet.c $(SHARENET_SRC)
	chmod g-w $@
test: build/sharenet-test
build/sharenet-test: tests/sharenet_test.c $(SHARENET_SRC) src/share/shnet.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/sharenet_test.c $(SHARENET_SRC)
	./$@ || { rm -f $@; exit 1; }
build/sharenet-test-asan: tests/sharenet_test.c $(SHARENET_SRC) src/share/shnet.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined $(WARN) -std=c11 -o $@ tests/sharenet_test.c $(SHARENET_SRC)
	./$@ 200000

# what the root side accepts, the shares file, smb.conf and the folder's checks; fuzzed (tests/fileshare_test.c)
test: build/fileshare-test
FILESHARE_TEST_SRC := tests/fileshare_test.c src/share/shserved.c $(SHARE_PURE) src/sec/json.c
build/fileshare-test: $(FILESHARE_TEST_SRC) $(SHARE_HDR)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ $(FILESHARE_TEST_SRC)
	./$@ || { rm -f $@; exit 1; }
build/fileshare-test-asan: $(FILESHARE_TEST_SRC) $(SHARE_HDR)
	@mkdir -p build
	$(CC) $(CPPFLAGS) -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined $(WARN) -std=c11 -o $@ $(FILESHARE_TEST_SRC)
	./$@ 200000

# the actions on a test machine (tests/fileshare_vm.sh): as root, with a real systemd and a real Samba. Not in make test
build/fileshare-cli: tests/fileshare_cli.c src/share/shserved.c src/share/fileshare_admin.c $(SHARENET_SRC) $(SHARE_PURE) src/sec/json.c src/users/users_admin.c src/users/verify_limit.c src/users/admin_rescue.c src/users/admingroups.c src/users/homedirs.c $(SHARE_HDR)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ $(filter %.c,$^) -lcrypt

# every step of every action failing in turn, and the helper killed before each (tests/fileshare_admin_test.c): over a
# made-up systemctl and pdbedit, in a scratch folder
test: build/fileshare-admin-test
FILESHARE_ADMIN_TEST_SRC := tests/fileshare_admin_test.c src/share/fileshare_admin.c $(SHARENET_SRC) src/share/shconf.c src/share/shfile.c src/sec/json.c
build/fileshare-admin-test: $(FILESHARE_ADMIN_TEST_SRC) $(SHARE_HDR)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -DFILESHARE_TEST '-DSH_PREFIX="/tmp/lord-fileshare-admin-$(shell id -u)"' -o $@ $(FILESHARE_ADMIN_TEST_SRC)
	./$@ || { rm -f $@; exit 1; }
