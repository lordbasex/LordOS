#!/usr/bin/env python3
"""The test vectors of a safe's way that needs the password and the security key (src/vault/both.h), made without any code of LordOS:
BLAKE2b from Python's hashlib (the reference code), X25519 from `cryptography` (OpenSSL), Argon2id from `argon2-cffi` (the reference code).

    python3 tests/both_vectors.py > tests/both_vectors.json       # writes them
    python3 tests/both_vectors.py --check tests/both_vectors.json # says whether the file is what this gives

Every input comes from a counter, so the file is always the same. Written from the rule in both.h, not from both.c.
"""
import base64, hashlib, json, sys
from argon2.low_level import Type, hash_secret_raw
from cryptography.hazmat.primitives.asymmetric.x25519 import X25519PrivateKey, X25519PublicKey
from cryptography.hazmat.primitives.serialization import Encoding, PublicFormat


def b2(key, data):
    return hashlib.blake2b(data, digest_size=32, key=key).digest()


def public(sk):
    return X25519PrivateKey.from_private_bytes(sk).public_key().public_bytes(Encoding.Raw, PublicFormat.Raw)


def bytes_of(name, n):
    return hashlib.shake_256(("LordOS both vectors: " + name).encode()).digest(n)


def way(i, password, pin, cred_len, slot, change, kib, passes, lanes):
    hs, e, vk = bytes_of(f"hs {i}", 32), bytes_of(f"e {i}", 32), bytes_of(f"vk {i}", 64)
    salt, cred, slot_salt = bytes_of(f"salt {i}", 32), bytes_of(f"cred {i}", cred_len), bytes_of(f"slot salt {i}", 32)
    number = change.to_bytes(8, "big")
    h = bytes_of(f"id {i}", 16).hex()
    safe = f"{h[:8]}-{h[8:12]}-{h[12:16]}-{h[16:20]}-{h[20:]}"
    sk = b2(hs, b"LordOS safe both 2 x25519\0")
    auth = b2(hs, b"LordOS safe both 2 auth\0")
    pk, eph = public(sk), public(e)
    shared = X25519PrivateKey.from_private_bytes(e).exchange(X25519PublicKey.from_public_bytes(pk))
    assert shared == X25519PrivateKey.from_private_bytes(sk).exchange(X25519PublicKey.from_public_bytes(eph))
    k = b2(shared + auth, b"LordOS safe both 2\0" + eph + pk)
    locked = base64.b64encode(k) + password
    head = bytes([2, pin]) + number
    check = b2(b2(vk, b"LordOS safe both 2 check\0"), safe.encode() + bytes([slot]) + slot_salt + head + pk + eph + salt + auth + cred)
    keep = bytes(m ^ n for m, n in zip(auth, b2(b2(vk, b"LordOS safe both 2 keep\0"), check)))
    area_key = hash_secret_raw(locked, slot_salt, passes, kib, lanes, 64, Type.ID)
    x = lambda b: b.hex()
    return {
        "hs": x(hs), "e": x(e), "vk": x(vk), "id": safe, "slot": slot, "pin": pin, "change": x(number), "salt": x(salt), "cred": x(cred), "password": x(password),
        "sk": x(sk), "a": x(auth), "pk": x(pk), "eph": x(eph), "shared": x(shared), "k": x(k), "locked": x(locked), "check": x(check), "keep": x(keep),
        "token": base64.b64encode(head + pk + eph + check + salt + keep + cred).decode(),
        "argon2id": {"salt": x(slot_salt), "kib": kib, "passes": passes, "lanes": lanes, "key": x(area_key)},
    }


def main():
    ways = [
        way(0, b"correct horse battery staple", 1, 64, 0, 0, 19456, 2, 1),
        way(1, "contraseña ñandú 密码 🔑".encode(), 0, 48, 7, 4, 65536, 3, 4),
        way(2, b"x", 0, 1, 31, 2**64 - 1, 19456, 2, 1),
        way(3, bytes_of("password 3", 980), 1, 255, 12, 0x0102030405060708, 19456, 3, 2),      # the longest password; not text
        way(4, b" spaces stay ", 1, 1024, 1, 300, 19456, 2, 1),
    ]
    out = json.dumps({"rule": "LordOS safe both 2", "ways": ways}, indent=1) + "\n"
    if len(sys.argv) == 3 and sys.argv[1] == "--check":
        same = open(sys.argv[2]).read() == out
        print("both_vectors:", "%d ways, the file is what the reference programs give" % len(ways) if same else "DIFFERENT")
        return not same
    sys.stdout.write(out)
    return 0


sys.exit(main())
