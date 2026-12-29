#!/usr/bin/env python3
"""src/backup/age.c (build/age-tool) against the published vectors of the format (tests/age_vectors), against a reader and a writer made here from the
specification with `cryptography` (OpenSSL), and against the age program when it is installed (or AGE=its path). From server/."""
import base64, hashlib, hmac, os, shutil, struct, subprocess, sys, tempfile, zlib

TOOL = os.path.abspath("build/age-tool")
fails = total = 0


def ok(c, what):
    global fails, total
    total += 1
    if not c:
        fails += 1
        print("FAIL", what)


def tool(verb, *a, data=b""):
    r = subprocess.run([TOOL, verb, *a], input=data, stdout=subprocess.PIPE)
    return r.returncode, r.stdout


SET = "QPZRY9X8GF2TVDW0S3JN54KHCE6MUA7L"


def identity(t):
    acc = 0
    for c in t.split("1", 1)[1][:-6]:
        acc = acc << 5 | SET.index(c)
    return (acc >> 4).to_bytes(32, "big")


# ---- the published ones
kinds = {}
less = 0
for name in sorted(os.listdir("tests/age_vectors")):
    if name.endswith(".md"):
        continue
    head, body = open("tests/age_vectors/" + name, "rb").read().split(b"\n\n", 1)
    h = [l.split(": ", 1) for l in head.decode().split("\n")]
    d = dict(h)
    keys = [identity(v).hex() for k, v in h if k == "identity"]
    if d.get("compressed") == "zlib":
        body = zlib.decompress(body)
    code, out = tool("open", *(keys or ["11" * 32]), data=body)
    want = {"success": 0, "no match": 2, "HMAC failure": 1, "header failure": 1, "payload failure": 1}[d["expect"]]
    kinds[d["expect"]] = kinds.get(d["expect"], 0) + 1
    ok(code == want, f"{name}: {d['expect']}, and it ended with {code}")
    if d["expect"] == "payload failure":    # whole chunks of the text, and fewer than the reference when it is the end that is wrong: ours isn't given
        same = hashlib.sha256(out).hexdigest() == d["payload"]
        less += not same
        ok(same or len(out) % 65536 == 0 and name.startswith(("stream_no_final", "stream_trailing", "stream_two_final")), f"{name}: what it gave")
    elif "payload" in d:
        ok(hashlib.sha256(out).hexdigest() == d["payload"], f"{name}: what it gave")
    elif want:
        ok(not out, f"{name}: it gave something")
print("published vectors:", kinds, f"({less} gave less before failing than the reference program)")

# ---- a program made from the specification
try:
    from cryptography.hazmat.primitives.asymmetric.x25519 import X25519PrivateKey, X25519PublicKey
    from cryptography.hazmat.primitives.ciphers.aead import ChaCha20Poly1305
    from cryptography.hazmat.primitives.serialization import Encoding, PublicFormat
except ImportError:
    X25519PrivateKey = None
    print("the other direction, skipped: needs python3-cryptography")
b64 = lambda b: base64.b64encode(b).rstrip(b"=")
un64 = lambda s: base64.b64decode(s + b"=" * (-len(s) % 4), validate=True)


def hkdf(salt, key, info):
    prk = hmac.digest(salt or bytes(32), key, "sha256")
    return hmac.digest(prk, info + b"\1", "sha256")


def pub(k):
    return X25519PrivateKey.from_private_bytes(k).public_key().public_bytes(Encoding.Raw, PublicFormat.Raw)


def spec_open(k, f):
    lines = f.split(b"\n", 4)
    assert lines[0] == b"age-encryption.org/v1" and lines[1].startswith(b"-> X25519 ") and lines[3].startswith(b"--- ")
    eph = un64(lines[1][10:])
    s = X25519PrivateKey.from_private_bytes(k).exchange(X25519PublicKey.from_public_bytes(eph))
    fk = ChaCha20Poly1305(hkdf(eph + pub(k), s, b"age-encryption.org/v1/X25519")).decrypt(bytes(12), un64(lines[2]), None)
    head = b"\n".join(lines[:3]) + b"\n---"
    assert hmac.digest(hkdf(b"", fk, b"header"), head, "sha256") == un64(lines[3][4:])
    rest = lines[4]
    c, rest, out = ChaCha20Poly1305(hkdf(rest[:16], fk, b"payload")), rest[16:], []
    parts = [rest[i:i + 65552] for i in range(0, len(rest), 65552)]
    for i, p in enumerate(parts):
        out.append(c.decrypt(i.to_bytes(11, "big") + bytes([i == len(parts) - 1]), p, None))
    return b"".join(out)


def spec_seal(p, text):
    e, fk, nonce = os.urandom(32), os.urandom(16), os.urandom(16)
    s = X25519PrivateKey.from_private_bytes(e).exchange(X25519PublicKey.from_public_bytes(p))
    w = ChaCha20Poly1305(hkdf(pub(e) + p, s, b"age-encryption.org/v1/X25519")).encrypt(bytes(12), fk, None)
    head = b"age-encryption.org/v1\n-> X25519 " + b64(pub(e)) + b"\n" + b64(w) + b"\n---"
    c = ChaCha20Poly1305(hkdf(nonce, fk, b"payload"))
    parts = [text[i:i + 65536] for i in range(0, len(text), 65536)] or [b""]
    return head + b" " + b64(hmac.digest(hkdf(b"", fk, b"header"), head, "sha256")) + b"\n" + nonce + b"".join(
        c.encrypt(i.to_bytes(11, "big") + bytes([i == len(parts) - 1]), q, None) for i, q in enumerate(parts))


SIZES = [0, 1, 15, 65535, 65536, 65537, 131071, 131072, 131073, 1_000_003]
key = hashlib.sha256(b"LordOS age test").digest()
public = tool("public", key.hex())[1].decode().strip()
if X25519PrivateKey:
    ok(pub(key).hex() == public, "the public half")
    for n in SIZES:
        t = os.urandom(n)
        code, f = tool("seal", public, data=t)
        ok(code == 0 and spec_open(key, f) == t and len(f) == 200 + n + 16 * max(0, (n + 65535) // 65536 - 1), f"ours, opened by theirs, {n}")
        ok(tool("open", key.hex(), data=spec_seal(bytes.fromhex(public), t)) == (0, t), f"theirs, opened by ours, {n}")
        ok(tool("open", "11" * 32, "22" * 32, key.hex(), data=f) == (0, t), f"with several keys, {n}")
        ok(tool("open", "11" * 32, data=f) == (2, b""), f"another key, {n}")
        if n < 70000:                       # cut at places, and changed
            for cut in {0, 1, 21, 100, 167, 168, 183, 184, 199, len(f) - 1, len(f) - 16, len(f) - 17, 65752} - {len(f)}:
                if 0 <= cut < len(f):
                    c, o = tool("open", key.hex(), data=f[:cut])
                    ok(c == 1 and t.startswith(o) and len(o) % 65536 == 0, f"cut at {cut} of {len(f)}")
            for at in {0, 25, 60, 110, 130, 167, 170, 190, len(f) - 1}:
                g = bytearray(f); g[at] ^= 1
                c, o = tool("open", key.hex(), data=bytes(g))
                ok(c in (1, 2) and t.startswith(o) and o != t or n == 0 and c in (1, 2), f"changed at {at} of {len(f)}")

# ---- the program itself
age = os.environ.get("AGE") or shutil.which("age")
if age:
    with tempfile.TemporaryDirectory() as d:
        text = tool("text", key.hex())[1]
        open(d + "/k", "wb").write(text)
        bech = subprocess.run([age + "-keygen", "-y", d + "/k"], stdout=subprocess.PIPE).stdout.decode().strip()
        for n in SIZES:
            t = os.urandom(n)
            open(d + "/f", "wb").write(tool("seal", public, data=t)[1])
            ok(subprocess.run([age, "-d", "-i", d + "/k", d + "/f"], stdout=subprocess.PIPE).stdout == t, f"ours, opened by age, {n}")
            f = subprocess.run([age, "-r", bech], input=t, stdout=subprocess.PIPE).stdout
            ok(tool("open", key.hex(), data=f) == (0, t), f"age's, opened by ours, {n}")
    print("with", age, subprocess.run([age, "--version"], stdout=subprocess.PIPE).stdout.decode().strip())
else:
    print("the age program, skipped: needs age")
print(f"age: {total} checks, {fails} failed")
sys.exit(fails != 0)
