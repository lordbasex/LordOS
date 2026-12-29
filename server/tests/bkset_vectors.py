#!/usr/bin/env python3
"""The test vectors of the key set of encrypted backups (src/vault/bkset.h), made without any code of LordOS: BLAKE2b from Python's hashlib,
X25519 and ChaCha20-Poly1305 from `cryptography` (OpenSSL), Argon2id from the `openssl` command (3.2 or later), and HChaCha20 written here from its
draft (its own published vector is checked first).

    python3 tests/bkset_vectors.py > tests/bkset_vectors.json       # writes them
    python3 tests/bkset_vectors.py --check tests/bkset_vectors.json # says whether the file is what this gives
    python3 tests/bkset_vectors.py --open FILE password|recovery TEXT   # opens a file made by LordOS, and says what is inside

Every input comes from a counter, so the file is always the same. Written from the rule in bkset.h, not from bkset.c.
"""
import base64, hashlib, json, struct, subprocess, sys
from cryptography.hazmat.primitives.asymmetric.x25519 import X25519PrivateKey, X25519PublicKey
from cryptography.hazmat.primitives.ciphers.aead import ChaCha20Poly1305
from cryptography.hazmat.primitives.serialization import Encoding, PublicFormat

CROCK = "0123456789ABCDEFGHJKMNPQRSTVWXYZ"
KIND = {"password": 1, "key": 2, "both": 3, "recovery": 4}
b64 = lambda b: base64.b64encode(b).decode()
un64 = lambda s: base64.b64decode(s, validate=True)
b2 = lambda data, key=b"": hashlib.blake2b(data, digest_size=32, key=key).digest()


def bytes_of(name, n):
    return hashlib.shake_256(("LordOS bkset vectors: " + name).encode()).digest(n)


def public(sk):
    return X25519PrivateKey.from_private_bytes(sk).public_key().public_bytes(Encoding.Raw, PublicFormat.Raw)


def shared(sk, pk):
    return X25519PrivateKey.from_private_bytes(sk).exchange(X25519PublicKey.from_public_bytes(pk))


def hchacha20(key, nonce):
    s = list(struct.unpack("<4I", b"expand 32-byte k")) + list(struct.unpack("<8I", key)) + list(struct.unpack("<4I", nonce))
    rot = lambda v, n: (v << n | v >> (32 - n)) & 0xffffffff

    def quarter(a, b, c, d):
        s[a] = (s[a] + s[b]) & 0xffffffff; s[d] = rot(s[d] ^ s[a], 16)
        s[c] = (s[c] + s[d]) & 0xffffffff; s[b] = rot(s[b] ^ s[c], 12)
        s[a] = (s[a] + s[b]) & 0xffffffff; s[d] = rot(s[d] ^ s[a], 8)
        s[c] = (s[c] + s[d]) & 0xffffffff; s[b] = rot(s[b] ^ s[c], 7)
    for _ in range(10):
        quarter(0, 4, 8, 12); quarter(1, 5, 9, 13); quarter(2, 6, 10, 14); quarter(3, 7, 11, 15)
        quarter(0, 5, 10, 15); quarter(1, 6, 11, 12); quarter(2, 7, 8, 13); quarter(3, 4, 9, 14)
    return struct.pack("<8I", *(s[0:4] + s[12:16]))


def seal(key, nonce, text, ad=b""):
    """mac || text"""
    c = ChaCha20Poly1305(hchacha20(key, nonce[:16])).encrypt(b"\0\0\0\0" + nonce[16:], text, ad)
    return c[-16:] + c[:-16]


def unseal(key, nonce, box, ad=b""):
    return ChaCha20Poly1305(hchacha20(key, nonce[:16])).decrypt(b"\0\0\0\0" + nonce[16:], box[16:] + box[:16], ad)


def argon2id(password, salt, kib, passes):
    a = ["openssl", "kdf", "-keylen", "32", "-binary", "-kdfopt", "hexpass:" + password.hex(), "-kdfopt", "hexsalt:" + salt.hex(), "-kdfopt", f"memcost:{kib}",
         "-kdfopt", f"iter:{passes}", "-kdfopt", "lanes:1", "ARGON2ID"]
    return subprocess.run(a, check=True, stdout=subprocess.PIPE).stdout


def recovery_text(raw):
    n = int.from_bytes(raw, "big")
    t = "".join(CROCK[n >> 5 * (39 - i) & 31] for i in range(40))
    return "-".join(t[i:i + 5] for i in range(0, 40, 5))


def recovery_secret(text):
    n = 0
    for c in text.upper().replace("-", "").replace(" ", "").replace("O", "0").replace("I", "1").replace("L", "1"):
        n = n << 5 | CROCK.index(c)
    v = b2(b"lordos-vault:recovery-kdbx", n.to_bytes(25, "big"))
    return b2(b"LordOS backup keys 1 recovery\0", v)


check = lambda hs: b2(b"LordOS backup keys 1 check\0", hs)
half = lambda hs: b2(b"LordOS safe both 2 x25519\0", hs)
auth = lambda hs: b2(b"LordOS safe both 2 auth\0", hs)


def mix(s, a, eph, pk, x):
    k = b2(b"LordOS safe both 2\0" + eph + pk, s + a)
    return b2(b"LordOS backup keys 1 mix\0" + base64.b64encode(k) + x)


def way_bytes(w):
    c = w.get("cred", b"")
    z = bytes(32)
    return bytes([KIND[w["kind"]], w.get("pin", 0)]) + w.get("check", z) + w.get("eph", z) + w.get("salt", z) + struct.pack(">H", len(c)) + c


def kek(material, ident, n, kdf, w):
    k = struct.pack(">IIB", kdf[0], kdf[1], 1) + kdf[2] if kdf else bytes(25)
    return b2(b"LordOS backup keys 1 wrap\0" + ident + struct.pack(">I", n) + k + way_bytes(w), material)


sealed_ad = lambda ident, n, pub: b"LordOS backup keys 1 sealed\0" + ident + struct.pack(">I", n) + pub
dumps = lambda o: json.dumps(o, ensure_ascii=False, separators=(",", ":"))


def case(i, mode, n, password, kib, passes, keys, earlier, fresh, now, signers=1):
    """keys: [(name, length of the credential, pin, added)]; earlier: [(kind, made)]"""
    stream, took = bytearray(), 0

    def rnd(k):
        nonlocal took
        r = bytes_of(f"random {i} {took}", k); took += 1
        stream.extend(r)
        return r
    ident = bytes_of(f"set {i}", 16)
    sk = rnd(32)
    pairs = [{"kind": k, "key": b64(bytes_of(f"earlier {i} {a}", 32)), "made": made} for a, (k, made) in enumerate(earlier)]
    if fresh or not any(p["kind"] == "x25519" for p in pairs):
        pairs.append({"kind": "x25519", "key": b64(rnd(32)), "made": now})
    pub = public(un64([p for p in pairs if p["kind"] == "x25519"][-1]["key"]))
    kdf = pwk = None
    ways, insides, answers = [], [], []
    if password:
        salt = rnd(16)
        kdf = (kib, passes, salt)
        pwk = argon2id(password, salt, kib, passes)
        if mode == "password":
            ways.append({"kind": "password"}); insides.append(("", now)); answers.append(None)
    for a, (name, length, pin, added) in enumerate(keys):
        hs = bytes_of(f"hs {i} {a}", 32)
        ways.append({"kind": mode, "pin": pin, "cred": bytes_of(f"cred {i} {a}", length), "salt": bytes_of(f"salt {i} {a}", 32), "pk": public(half(hs)), "a": auth(hs), "check": check(hs)})
        insides.append((name, added)); answers.append(hs)
    text = recovery_text(bytes_of(f"recovery {i}", 25))
    rec = recovery_secret(text)
    ways.append({"kind": "recovery", "pk": public(half(rec)), "a": auth(rec), "check": check(rec)}); insides.append(("", now - 1)); answers.append(rec)
    for w in ways:
        if w["kind"] == "password":
            m = pwk
        else:
            e = rnd(32)
            w["eph"] = public(e)
            m = mix(shared(e, w["pk"]), w["a"], w["eph"], w["pk"], pwk if w["kind"] == "both" else bytes(32))
        w["wrap"] = seal(kek(m, ident, n, kdf, w), bytes(24), sk)
    inside = {"v": 1, "mode": mode, "made": now,
              "ways": [{"hash": b64(b2(b"LordOS backup keys 1 way\0" + way_bytes(w) + w["wrap"])), "half": b64(w.get("pk", bytes(32)) + w.get("a", bytes(32))), "name": name, "added": added} for w, (name, added) in zip(ways, insides)],
              "pairs": pairs,
              "signers": [{"key": b64(bytes_of(f"signer {i} {a}", 32)), "name": f"Computadora {a}", "added": a} for a in range(signers)]}
    nonce = rnd(24)
    f = {"lordosBackupKeys": 1, "set": ident.hex(), "n": n, "public": b64(pub)}
    if kdf:
        f["argon2id"] = {"kib": kib, "passes": passes, "salt": b64(kdf[2])}
    f["ways"] = []
    for w in ways:
        o = {"kind": w["kind"]}
        if "cred" in w:
            o |= {"pin": bool(w["pin"]), "credential": b64(w["cred"]), "salt": b64(w["salt"])}
        if "pk" in w:
            o |= {"check": b64(w["check"]), "eph": b64(w["eph"])}
        f["ways"].append(o | {"wrap": b64(w["wrap"])})
    f["sealed"] = b64(nonce + seal(sk, nonce, dumps(inside).encode(), sealed_ad(ident, n, pub)))
    return {"mode": mode, "n": n, "set": ident.hex(), "now": now, "fresh": fresh, "password": password.hex(), "kib": kib, "passes": passes, "pwk": (pwk or b"").hex(),
            "recovery": text, "rec": rec.hex(), "sk": sk.hex(), "random": bytes(stream).hex(), "earlier": pairs[:len(earlier)], "signers": inside["signers"],
            "keys": [{"name": k[0], "pin": k[2], "added": k[3], "hs": answers[j + (mode == "password")].hex(), "credential": w["cred"].hex(), "salt": w["salt"].hex()}
                     for j, (k, w) in enumerate(zip(keys, [w for w in ways if "cred" in w]))],
            "inside": dumps(inside), "file": dumps(f) + "\n"}


def open_file(path, how, text):
    f = json.load(open(path))
    ident, n, pub, kdf = bytes.fromhex(f["set"]), f["n"], un64(f["public"]), None
    if "argon2id" in f:
        kdf = (f["argon2id"]["kib"], f["argon2id"]["passes"], un64(f["argon2id"]["salt"]))
    for w in f["ways"]:
        w = {("cred" if k == "credential" else k): (un64(v) if k not in ("kind", "pin") else v) for k, v in w.items()}
        if w["kind"] != how:
            continue
        if how == "password":
            m = argon2id(text.encode(), kdf[2], kdf[0], kdf[1])
        else:
            rec = recovery_secret(text)
            m = mix(shared(half(rec), w["eph"]), auth(rec), w["eph"], public(half(rec)), bytes(32))
        sk = unseal(kek(m, ident, n, kdf, w), bytes(24), w["wrap"])
        s = un64(f["sealed"])
        inside = json.loads(unseal(sk, s[:24], s[24:], sealed_ad(ident, n, pub)))
        today = [p for p in inside["pairs"] if p["kind"] == "x25519"][-1]
        print(json.dumps({"n": n, "mode": inside["mode"], "ways": len(inside["ways"]), "pairs": len(inside["pairs"]), "public": public(un64(today["key"])) == pub}))
        return 0
    print("no such way")
    return 1


def main():
    # draft-irtf-cfrg-xchacha, 2.2.1
    assert hchacha20(bytes(range(32)), bytes.fromhex("000000090000004a0000000031415927")).hex() == "82413b4227b27bfed30e42508a877d73a0f9e4d58a74a853c12ec41326d3ecdc"
    if len(sys.argv) == 5 and sys.argv[1] == "--open":
        return open_file(*sys.argv[2:])
    day = 1_798_000_000_000
    sets = [
        case(0, "password", 1, b"correct horse battery staple", 19456, 2, [], [], 1, day),
        case(1, "key", 1, b"", 0, 0, [("Llavero", 64, 1, day)], [], 1, day),
        case(2, "both", 7, "contraseña ñandú 密码 🔑".encode(), 65536, 3, [("Mi llave", 48, 1, day - 5), ("La del cajón \"azul\"", 255, 0, day - 9)], [("lbk1", 5), ("x25519", 6)], 1, day),
        case(3, "both", 2**31 - 1, b"x", 8192, 1, [(f"Key {a}", 1024 if a == 7 else 1 + a, a & 1, a) for a in range(8)], [("x25519", 0)], 0, 2**53 - 1, 16),
        case(4, "password", 2, bytes_of("password 4", 1024), 8192, 24, [], [("x25519", a) for a in range(255)], 1, day, 0),
    ]
    out = json.dumps({"rule": "LordOS backup keys 1", "sets": sets}, indent=1, ensure_ascii=False) + "\n"
    if len(sys.argv) == 3 and sys.argv[1] == "--check":
        same = open(sys.argv[2]).read() == out
        print("bkset_vectors:", "%d sets, the file is what the reference programs give" % len(sets) if same else "DIFFERENT")
        return not same
    sys.stdout.write(out)
    return 0


sys.exit(main())
