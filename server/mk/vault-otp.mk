# the challenge-response of a YubiKey's OTP application (src/vault/otpkey.c; docs/PASSWORDS-COMPAT.md 3), against one in software (tests/otpsoft.h)
build/otpkey-test: tests/otpkey_test.c tests/otpsoft.h src/vault/otpkey.c src/vault/otpkey.h src/vault/vcrypto.c src/pkg/crypto.c tests/import_smem_shim.c
	@mkdir -p build
	$(KDBXW_CC) $(KDBXW_SAN) -o $@ tests/otpkey_test.c src/vault/otpkey.c src/vault/vcrypto.c src/pkg/crypto.c tests/import_smem_shim.c
	./$@ || { rm -f $@; exit 1; }
test: build/otpkey-test
# its filter: of every ioctl, only the two that read and write that report
build/otpkey-box-test: tests/otpkey_box_test.c src/sec/sandbox.c src/sec/cgroup.c src/sec/sandbox.h src/sec/cgroup.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -D_GNU_SOURCE -o $@ tests/otpkey_box_test.c src/sec/sandbox.c src/sec/cgroup.c -lpthread
	./$@ || { rm -f $@; exit 1; }
test: build/otpkey-box-test
