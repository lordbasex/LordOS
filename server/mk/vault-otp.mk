# the challenge-response of a YubiKey's OTP application (src/vault/otpkey.c; docs/PASSWORDS-COMPAT.md 3), against one in software (tests/otpsoft.h)
build/otpkey-test: tests/otpkey_test.c tests/otpsoft.h src/vault/otpkey.c src/vault/otpkey.h src/vault/vcrypto.c src/pkg/crypto.c tests/import_smem_shim.c
	@mkdir -p build
	$(KDBXW_CC) $(KDBXW_SAN) -o $@ tests/otpkey_test.c src/vault/otpkey.c src/vault/vcrypto.c src/pkg/crypto.c tests/import_smem_shim.c
	./$@ || { rm -f $@; exit 1; }
test: build/otpkey-test
