#!/usr/bin/env python3
"""A block of version 2 (a password and a security key, src/vault/kways.h) made without any code of LordOS: BLAKE2b from Python's hashlib, X25519 and
ChaCha20-Poly1305 from `cryptography` (OpenSSL), Argon2id from the openssl program, and HChaCha20 written here from its draft. From the rule in kways.h and
both.h, not from the C.

    python3 -I tests/kways_vectors.py > tests/kways_vectors.h            # writes it
    python3 -I tests/kways_vectors.py --check tests/kways_vectors.h      # says whether the file is what this gives

Every input comes from a counter, so it is always the same."""
import base64, hashlib, struct, subprocess, sys
from cryptography.hazmat.primitives.asymmetric.x25519 import X25519PrivateKey, X25519PublicKey
from cryptography.hazmat.primitives.ciphers.aead import ChaCha20Poly1305
from cryptography.hazmat.primitives.serialization import Encoding, PublicFormat

PASSWORD = "Contraseña de prueba 1"
KIB, PASSES, LANES, CHANGE = 256, 3, 1, 7


def of(name, n):
    return hashlib.shake_256(("LordOS kways vectors: " + name).encode()).digest(n)


def b2(data, size=32, key=b""):
    return hashlib.blake2b(data, digest_size=size, key=key).digest()


def public(sk):
    return X25519PrivateKey.from_private_bytes(sk).public_key().public_bytes(Encoding.Raw, PublicFormat.Raw)


def argon2id(password, salt):
    out = subprocess.run(["openssl", "kdf", "-keylen", "32", "-kdfopt", "hexpass:" + password.encode().hex(), "-kdfopt", "hexsalt:" + salt.hex(), "-kdfopt", f"memcost:{KIB}",
                          "-kdfopt", f"iter:{PASSES}", "-kdfopt", f"lanes:{LANES}", "ARGON2ID"], capture_output=True, check=True, text=True).stdout
    return bytes.fromhex(out.strip().replace(":", ""))


def hchacha20(key, nonce16):
    def rotl(x, n):
        return ((x << n) | (x >> (32 - n))) & 0xffffffff
    x = list(struct.unpack("<4I", b"expand 32-byte k") + struct.unpack("<8I", key) + struct.unpack("<4I", nonce16))

    def quarter(a, b, c, d):
        for p, q, r, n in ((a, b, d, 16), (c, d, b, 12), (a, b, d, 8), (c, d, b, 7)):
            x[p] = (x[p] + x[q]) & 0xffffffff
            x[r] = rotl(x[r] ^ x[p], n)
    for _ in range(10):
        for q in ((0, 4, 8, 12), (1, 5, 9, 13), (2, 6, 10, 14), (3, 7, 11, 15), (0, 5, 10, 15), (1, 6, 11, 12), (2, 7, 8, 13), (3, 4, 9, 14)):
            quarter(*q)
    return struct.pack("<8I", *x[:4], *x[12:])


def seal(key, nonce, ad, text):                                  # XChaCha20-Poly1305 → (cipher, mac)
    c = ChaCha20Poly1305(hchacha20(key, nonce[:16])).encrypt(b"\0" * 4 + nonce[16:], text, ad)
    return c[:-16], c[-16:]


def block():
    ident, ring, comp, pwsalt = of("id", 16), of("ring key", 32), of("file key", 32), of("password's salt", 32)
    pwkey = argon2id(PASSWORD, pwsalt)
    cost = struct.pack(">IBB", KIB, PASSES, LANES) + pwsalt
    n = of("nonce", 24)
    ct, mac = seal(ring, n, b"LordOS file key1" + ident, comp)
    out = bytes([2]) + ident + n + ct + mac + struct.pack(">Q", CHANGE) + cost + bytes([2])
    vk = b2(b"LordOS vault both 2 check\0", 64, ring)
    for i, (pin, clen) in enumerate(((1, 64), (0, 200))):
        hs, e, salt, cred, wn = (of(f"{what} {i}", size) for what, size in (("answer", 32), ("e", 32), ("salt", 32), ("credential", clen), ("way's nonce", 24)))
        pk, eph, auth = public(b2(b"LordOS safe both 2 x25519\0", 32, hs)), public(e), b2(b"LordOS safe both 2 auth\0", 32, hs)
        s = X25519PrivateKey.from_private_bytes(e).exchange(X25519PublicKey.from_public_bytes(pk))
        k = b2(b"LordOS safe both 2\0" + eph + pk, 32, s + auth)
        head = bytes([2, pin]) + struct.pack(">Q", CHANGE)
        check = b2(b"kdbx" + ident.hex().encode() + b"\0" + pwsalt + head + pk + eph + salt + auth + cred, 32, b2(b"LordOS safe both 2 check\0", 32, vk))
        keep = bytes(m ^ n for m, n in zip(auth, b2(check, 32, b2(b"LordOS safe both 2 keep\0", 32, vk))))
        token = head + pk + eph + check + salt + keep + cred
        secret = b2(b"LordOS way both 1\0" + base64.b64encode(k) + pwkey)
        kek = b2(b"LordOS way both\0" + salt, 32, secret)
        c, m = seal(kek, wn, b"LordOS ring key2" + ident + cost + token, ring)
        out += struct.pack(">H", len(token)) + token + wn + c + m
    return out, ring, comp, [of(f"answer {i}", 32) for i in range(2)]


def text():
    b, ring, comp, hs = block()

    def arr(name, v):
        rows = "".join("    " + "".join(f"0x{x:02x}," for x in v[i:i + 24]) + "\n" for i in range(0, len(v), 24))
        return f"static const uint8_t {name}[{len(v)}] = {{\n{rows}}};\n"
    return ("/* made by tests/kways_vectors.py, without any code of LordOS. Not edited by hand */\n" + f'#define KV_PASSWORD "{PASSWORD}"\n' + arr("kv_block", b) + arr("kv_ring", ring)
            + arr("kv_comp", comp) + arr("kv_hs0", hs[0]) + arr("kv_hs1", hs[1]))


if len(sys.argv) == 3 and sys.argv[1] == "--check":
    same = open(sys.argv[2], encoding="utf-8").read() == text()
    print("kways-vectors: the same" if same else "kways-vectors: DIFFERENT")
    sys.exit(0 if same else 1)
sys.stdout.write(text())
