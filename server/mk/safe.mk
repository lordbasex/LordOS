# Safes (docs/ENCRYPTED-DISKS.md part A): the two root actions, lord-vault's requests, lord-server's side.
# safe-open and safe-close over a pretend kernel: the order, every step failing, killed at every step, refusals
build/safe-admin-test: tests/safe_admin_test.c src/disk/safe_admin.c src/disk/safe_admin.h src/disk/safedm.h src/disk/fstool.h src/admin.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -DSAFE_TEST -o $@ tests/safe_admin_test.c src/disk/safe_admin.c
	./$@ || { rm -f $@; exit 1; }
test: build/safe-admin-test
