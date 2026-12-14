# make-vapks.py <out dir> <work dir> — APKs for --apk-verify (store/fdroid/apk.c apk_verify), signed for real: each
# signer's signed data names the true content digest (chunked SHA-256 / SHA-512 over the three APK sections, as APK
# Signature Scheme v2 defines it) and is signed with openssl; proof-of-rotation links too. <work> holds a..e.der / .key /
# .spki (a, d RSA-2048, b RSA-4096, c EC P-256, e RSA-1024) and a.p7 (a v1 PKCS#7 block). Writes <out>/*.apk,
# <out>/expected.txt (one line per APK: "<file>\tok\t<the exact --apk-verify output, its newlines written as |>" or
# "<file>\trefuse\t<a part of the reason>") and <out>/digests.txt (content digest vectors: "<l1> <gap> <l2> <comment>
# <sha256> <sha512>" over the bytes digest_buffer() below describes).
import hashlib, os, struct, subprocess, sys, zlib

out, work = sys.argv[1], sys.argv[2]
K = "abcde"
der = {k: open(os.path.join(work, k + ".der"), "rb").read() for k in K}
spki = {k: open(os.path.join(work, k + ".spki"), "rb").read() for k in K}
p7a = open(os.path.join(work, "a.p7"), "rb").read()
sha = {k: hashlib.sha256(v).hexdigest() for k, v in der.items()}

ANDROID_NS = "http://schemas.android.com/apk/res/android"
IDS = {"versionCode": 0x0101021b, "minSdkVersion": 0x0101020c, "versionName": 0x0101021c}
NONE = 0xffffffff

# ---- a minimal binary AndroidManifest.xml (UTF-8 pool, resource map, <manifest> + <uses-sdk>) ----

def axml(pkg, vc, minsdk):
    names = ["versionCode", "versionName", "minSdkVersion", "android", ANDROID_NS, "manifest", "package", pkg, "1.0", "uses-sdk"]
    def pool():
        data, offs = b"", []
        for s in names:
            offs.append(len(data))
            e = s.encode()
            data += bytes([len(s), len(e)]) + e + b"\0"
        while len(data) % 4:
            data += b"\0"
        body = b"".join(struct.pack("<I", o) for o in offs) + data
        return struct.pack("<HHIIIIII", 1, 28, 28 + len(body), len(names), 0, 0x100, 28 + 4 * len(names), 0) + body
    ix = names.index
    rmap = struct.pack("<HHI", 0x180, 8, 8 + 12) + struct.pack("<III", IDS["versionCode"], IDS["versionName"], IDS["minSdkVersion"])
    ns = ix(ANDROID_NS)
    def start(name, attrs):
        a = b""
        for nsi, an, typ, raw, data in attrs:
            a += struct.pack("<IIIHBBI", nsi, an, raw, 8, 0, typ, data)
        ext = struct.pack("<IIHHHHHH", NONE, ix(name), 20, 20, len(attrs), 0, 0, 0)
        return struct.pack("<HHIII", 0x102, 16, 16 + len(ext) + len(a), 1, NONE) + ext + a
    def end(name):
        return struct.pack("<HHIIIII", 0x103, 16, 24, 1, NONE, NONE, ix(name))
    chunks = struct.pack("<HHIIIII", 0x100, 16, 24, 1, NONE, ix("android"), ns)
    chunks += start("manifest", [(ns, ix("versionCode"), 0x10, NONE, vc), (ns, ix("versionName"), 0x03, ix("1.0"), ix("1.0")),
                                 (NONE, ix("package"), 0x03, ix(pkg), ix(pkg))])
    chunks += start("uses-sdk", [(ns, ix("minSdkVersion"), 0x10, NONE, minsdk)]) + end("uses-sdk") + end("manifest")
    chunks += struct.pack("<HHIIIII", 0x101, 16, 24, 1, NONE, ix("android"), ns)
    body = pool() + rmap + chunks
    return struct.pack("<HHI", 3, 8, 8 + len(body)) + body

# ---- ZIP pieces ----

def zip_parts(entries, comment=b""):
    """entries: (name, data, method 0|8) → (local part, central directory, end record template with offset 0)"""
    loc, cd = b"", b""
    for name, data, method in entries:
        n = name.encode()
        crc = zlib.crc32(data) & 0xffffffff
        comp = data if method == 0 else zlib.compress(data, 9)[2:-4]
        off = len(loc)
        loc += struct.pack("<IHHHHHIIIHH", 0x04034b50, 20, 0, method, 0, 0x21, crc, len(comp), len(data), len(n), 0) + n + comp
        cd += struct.pack("<IHHHHHHIIIHHHHHII", 0x02014b50, 20, 20, 0, method, 0, 0x21, crc, len(comp), len(data), len(n),
                          0, 0, 0, 0, 0, off) + n
    eocd = struct.pack("<IHHHHIIH", 0x06054b50, 0, 0, len(entries), len(entries), len(cd), 0, len(comment)) + comment
    return loc, cd, eocd

def set_off(eocd, off):
    return eocd[:16] + struct.pack("<I", off) + eocd[20:]

def chunked(sections, h):
    tops = []
    for s in sections:
        for i in range(0, len(s), 1 << 20):
            c = s[i:i + (1 << 20)]
            tops.append(hashlib.new(h, b"\xa5" + struct.pack("<I", len(c)) + c).digest())
    return hashlib.new(h, b"\x5a" + struct.pack("<I", len(tops)) + b"".join(tops)).digest()

# ---- signing ----

def lp(b):
    return struct.pack("<I", len(b)) + b

def seq(items):
    return lp(b"".join(lp(i) for i in items))

HASH = {0x0101: "sha256", 0x0102: "sha512", 0x0103: "sha256", 0x0104: "sha512", 0x0201: "sha256", 0x0202: "sha512",
        0x0421: "sha256"}

def sign(key, data, alg):
    args = ["openssl", "dgst", "-" + HASH[alg], "-sign", os.path.join(work, key + ".key")]
    if alg in (0x0101, 0x0102):
        args += ["-sigopt", "rsa_padding_mode:pss", "-sigopt", "rsa_pss_saltlen:%d" % (32 if alg == 0x0101 else 64)]
    return subprocess.run(args, input=data, capture_output=True, check=True).stdout

LINEAGE, ROTMIN = 0x3ba06f8c, 0x559f8b02
V2, V3, V31, V32 = 0x7109871a, 0xf05368c0, 0x1b93ad61, 0x70e1c89f

def lineage(nodes):
    """nodes: (key, the algorithm it signs the next node with), oldest first"""
    o, prev = b"", None
    for k, alg in nodes:
        sd = lp(der[k]) + struct.pack("<I", prev[1] if prev else 0)
        sig = sign(prev[0], sd, prev[1]) if prev else b""
        o += lp(lp(sd) + struct.pack("<II", 0x17, alg) + lp(sig))
        prev = (k, alg)
    return struct.pack("<I", 1) + o

class S:
    """one signer: key, algorithms (signature records, in order), v3 SDK range or None for v2, attributes, and knobs
    that break one thing for the refusal cases"""
    def __init__(self, key, algs=(0x0103,), sdk=None, attrs=(), digest_algs=None, digest_len=None, pub=None,
                 break_sig=False):
        self.key, self.algs, self.sdk, self.attrs = key, list(algs), sdk, list(attrs)
        self.digest_algs = list(algs) if digest_algs is None else list(digest_algs)
        self.digest_len, self.pub, self.break_sig = digest_len, pub, break_sig

    def bytes(self, digests):
        dg = []
        for a in self.digest_algs:
            d = digests[HASH[a]] if a in HASH and a != 0x0421 else b"\x44" * 32
            if self.digest_len is not None:
                d = d[:self.digest_len]
            dg.append(struct.pack("<I", a) + lp(d))
        sd = seq(dg) + seq([der[self.key]])
        if self.sdk:
            sd += struct.pack("<II", *self.sdk)
        sd += seq([struct.pack("<I", i) + v for i, v in self.attrs])
        if not self.sdk:
            sd += b"\0\0\0\0"                    # apksigner's 4 zero bytes after a v2 signer's attributes
        sigs = []
        for a in self.algs:
            sg = sign(self.key, sd, a) if a in HASH else b"\x55" * 256
            if self.break_sig:
                sg = sg[:-1] + bytes([sg[-1] ^ 1])
            sigs.append(struct.pack("<I", a) + lp(sg))
        b = lp(sd)
        if self.sdk:
            b += struct.pack("<II", *self.sdk)
        return b + seq(sigs) + lp(spki[self.pub or self.key])

def apk(schemes, entries, comment=b"", tamper=None, unpatched=False):
    """schemes: [(scheme ID, [S, ...])]; tamper(bytearray of the local part) after signing; unpatched: digest the end
    record with its real central directory offset (wrong: Android puts the signing block's offset there)"""
    loc, cd, eocd = zip_parts(entries, comment)
    b0 = len(loc)
    pairs = []
    def block_for(dig):
        body = b""
        for sid, signers in schemes:
            v = seq([s.bytes(dig) for s in signers])
            body += struct.pack("<QI", len(v) + 4, sid) + v
        body += struct.pack("<QI", 4 + 64, 0x42726577) + b"\0" * 64      # apksigner's padding pair
        size = len(body) + 8 + 16
        return struct.pack("<Q", size) + body + struct.pack("<Q", size) + b"APK Sig Block 42"
    if schemes:
        if unpatched:
            # the block's length doesn't depend on the digest: build once to learn where the CD lands
            tmp = block_for({"sha256": b"\0" * 32, "sha512": b"\0" * 64})
            secs = [loc, cd, set_off(eocd, b0 + len(tmp))]
        else:
            secs = [loc, cd, set_off(eocd, b0)]
        dig = {"sha256": chunked(secs, "sha256"), "sha512": chunked(secs, "sha512")}
        blk = block_for(dig)
    else:
        blk = b""
    loc = bytearray(loc)
    if tamper:
        tamper(loc)
    return bytes(loc) + blk + cd + set_off(eocd, b0 + len(blk))

# ---- the fixtures ----

expected = []
PKG, VC, MIN = "org.example.verified", 21, 23

def files(*extra, pkg=PKG, vc=VC, minsdk=MIN):
    return [("AndroidManifest.xml", axml(pkg, vc, minsdk), 8), ("classes.dex", b"dex\n035\0" + bytes(range(256)) * 4, 8)] + list(extra)

LIBS = [("lib/x86_64/libhello.so", b"\x7fELF" + b"\x02" * 60, 8), ("lib/arm64-v8a/libhello.so", b"\x7fELF" + b"\x03" * 60, 8)]

def ok(name, data, scheme, alg, signer, older=(), flags=(), abis="", minsdk=MIN, pkg=PKG, vc=VC):
    lin = ",".join(sha[k] for k, f in zip(older, flags) if f)
    lines = ["P\t%s\t%d\t%s\t%d\t%s" % (pkg, vc, sha[signer], minsdk, lin)]
    lines += ["L\t%d\t%s\t%d" % (i, sha[k], f) for i, (k, f) in enumerate(zip(older, flags))]
    lines += ["A\t" + abis, "E\tverified\t%d\t%04x" % (scheme, alg)]
    open(os.path.join(out, name), "wb").write(data)
    expected.append("%s\tok\t%s|" % (name, "|".join(lines)))

def refuse(name, data, why):
    open(os.path.join(out, name), "wb").write(data)
    expected.append("%s\trefuse\t%s" % (name, why))

ok("v2-sha256.apk", apk([(V2, [S("a")])], files(*LIBS)), 2, 0x0103, "a", abis="arm64-v8a,x86_64")
ok("v2-sha512.apk", apk([(V2, [S("a", [0x0104])])], files()), 2, 0x0104, "a")
ok("v2-both.apk", apk([(V2, [S("a", [0x0103, 0x0104])])], files()), 2, 0x0104, "a")
# PSS SHA-256 ranks with PKCS#1 SHA-256, below SHA-512: the PKCS#1 SHA-512 record is the one Android checks
ok("v2-pss256-pkcs512.apk", apk([(V2, [S("a", [0x0101, 0x0104])])], files()), 2, 0x0104, "a")
ok("v3.apk", apk([(V2, [S("a")]), (V3, [S("a", sdk=(24, 0x7fffffff))])], files()), 3, 0x0103, "a")
# Signal / AnyDesk: v2 and v3 (24-32, rotation-min-SDK 33) by the original a, v3.1 (33+) by b, a → b verified
rot = lineage([("a", 0x0103), ("b", 0)])
signal_like = [(V2, [S("a")]), (V3, [S("a", sdk=(24, 32), attrs=[(ROTMIN, struct.pack("<I", 33))])]),
               (V31, [S("b", [0x0104], sdk=(33, 0x7fffffff), attrs=[(LINEAGE, rot)])])]
ok("v31-rotated.apk", apk(signal_like, files(*LIBS)), 31, 0x0104, "b", "a", (1,), abis="arm64-v8a,x86_64")
# with a v1 signature by the original key, as Signal ships it
ok("v31-rotated-v1.apk", apk(signal_like, files(("META-INF/MANIFEST.MF", b"Manifest-Version: 1.0\r\n\r\n", 8),
                                                ("META-INF/CERT.SF", b"Signature-Version: 1.0\r\n\r\n", 8), ("META-INF/CERT.RSA", p7a, 8))),
   31, 0x0104, "b", "a", (1,))
# three certificates, e (RSA-1024, like Signal's original) → a (SHA-512 link) → b
three = lineage([("e", 0x0103), ("a", 0x0104), ("b", 0)])
ok("v31-three.apk", apk([(V2, [S("e")]), (V31, [S("b", sdk=(33, 0x7fffffff), attrs=[(LINEAGE, three)])])], files()),
   31, 0x0103, "b", "ea", (1, 1))
# WhatsApp: the original key's link isn't verified here (ECDSA here, DSA there): L flag 0, P lineage empty
wa = lineage([("c", 0x0201), ("b", 0)])
ok("v31-unverified-link.apk", apk([(V2, [S("c", [0x0201])]), (V3, [S("c", [0x0201], sdk=(24, 32), attrs=[(ROTMIN, struct.pack("<I", 33))])]),
                                   (V31, [S("b", sdk=(33, 0x7fffffff), attrs=[(LINEAGE, wa)])])], files()),
   31, 0x0103, "b", "c", (0,))
# v3.1 split at Android 17: a for 33-36 (Android 16's signer), b for 37+ (a → b): SDK 37 binds and verifies b
ok("v31-split-37.apk", apk([(V2, [S("a")]), (V31, [S("a", sdk=(33, 36)), S("b", sdk=(37, 0x7fffffff), attrs=[(LINEAGE, rot)])])], files()),
   31, 0x0103, "b", "a", (1,))
# Wire: the rotation on v3 (SDK 28+)
ok("v3-rotated.apk", apk([(V2, [S("a")]), (V3, [S("b", sdk=(28, 0x7fffffff), attrs=[(LINEAGE, rot)])])], files()),
   3, 0x0103, "b", "a", (1,))
# 2.5 MiB stored before the central directory (three chunks in the first section) and a zip comment (in the third)
ok("multichunk.apk", apk([(V2, [S("a", [0x0104])])], files(("assets/big.bin", b"\0" * (5 << 19), 0)), comment=b"a zip comment"),
   2, 0x0104, "a")
# lib/ names that aren't lib/<known abi>/<name>.so give no ABI
ok("abis-unknown.apk", apk([(V2, [S("a")])], files(("lib/sparc/libx.so", b"x", 8), ("lib/x86_64/sub/libx.so", b"x", 8),
                                                  ("lib/x86/.so", b"x", 8), ("lib/x86/libx.txt", b"x", 8))), 2, 0x0103, "a")
ok("abis-all.apk", apk([(V2, [S("a")])], files(*[("lib/%s/liba.so" % a, b"x", 8) for a in
                                                ("mips64", "x86", "armeabi", "riscv64", "x86_64", "mips", "armeabi-v7a", "arm64-v8a")])),
   2, 0x0103, "a", abis="arm64-v8a,armeabi-v7a,armeabi,x86_64,x86,riscv64,mips,mips64")

def flip_dex(loc):
    i = loc.index(b"classes.dex") + len(b"classes.dex") + 3
    loc[i] ^= 1
refuse("bad-digest.apk", apk([(V2, [S("a")])], files(), tamper=flip_dex), "content digest")
refuse("bad-digest-v31.apk", apk(signal_like, files(), tamper=flip_dex), "content digest")
refuse("eocd-unpatched.apk", apk([(V2, [S("a")])], files(), unpatched=True), "content digest")
refuse("bad-sig.apk", apk([(V2, [S("a", break_sig=True)])], files()), "doesn't verify")
# the chosen signer (v3.1) is broken; the v2 / v3 ones by a are fine: still refused
refuse("bad-sig-v31.apk", apk([(V2, [S("a")]), (V3, [S("a", sdk=(24, 32), attrs=[(ROTMIN, struct.pack("<I", 33))])]),
                               (V31, [S("b", sdk=(33, 0x7fffffff), attrs=[(LINEAGE, rot)], break_sig=True)])], files()), "doesn't verify")
refuse("key-mismatch.apk", apk([(V2, [S("a", pub="d")])], files()), "public key")
refuse("ec-signer.apk", apk([(V2, [S("c", [0x0201])])], files()), "not verifiable")
refuse("pss-only.apk", apk([(V2, [S("a", [0x0101])])], files()), "not verifiable")
# PSS SHA-512 outranks PKCS#1 SHA-256: Android checks the PSS record, so it is never replaced by the weaker one here
refuse("pss512-over-pkcs256.apk", apk([(V2, [S("a", [0x0103, 0x0102])])], files()), "not verifiable")
refuse("verity-best.apk", apk([(V2, [S("a", [0x0103, 0x0421])])], files()), "not verifiable")
refuse("digest-order.apk", apk([(V2, [S("a", [0x0103, 0x0104], digest_algs=[0x0104, 0x0103])])], files()), "different algorithms")
refuse("digest-missing.apk", apk([(V2, [S("a", [0x0103, 0x0104], digest_algs=[0x0103])])], files()), "different algorithms")
refuse("digest-short.apk", apk([(V2, [S("a", digest_len=31)])], files()), "content digest of 31")
refuse("dup-alg.apk", apk([(V2, [S("a", [0x0103, 0x0103])])], files()), "twice")
refuse("unknown-alg.apk", apk([(V2, [S("a", [0x0999])])], files()), "supports")
# the v3.1 block removed from a Signal-like APK whose v3 signer still announces it (rotation-min-SDK)
refuse("stripped-v31.apk", apk(signal_like[:2], files()), "stripped")
refuse("stripped-v3-36.apk", apk([(V2, [S("a")]), (V3, [S("a", sdk=(28, 0x7fffffff), attrs=[(ROTMIN, struct.pack("<I", 33))])])], files()), "stripped")
# a v3.2 entry (hybrid ML-DSA, which Android 17 verifies before v3.1) beside a good Signal-like rotation
refuse("v32-hybrid.apk", apk(signal_like + [(V32, [S("b", sdk=(37, 0x7fffffff))])], files()), "v3.2")
refuse("v1-only.apk", apk([], files(("META-INF/MANIFEST.MF", b"Manifest-Version: 1.0\r\n\r\n", 8),
                                    ("META-INF/CERT.SF", b"Signature-Version: 1.0\r\n\r\n", 8), ("META-INF/CERT.RSA", p7a, 8))), "")
refuse("v31-not-36-v2-other.apk", apk([(V2, [S("d")]), (V31, [S("b", sdk=(33, 0x7fffffff), attrs=[(LINEAGE, rot)])])], files()), "lineage")

open(os.path.join(out, "expected.txt"), "w").write("\n".join(expected) + "\n")

# ---- content digest vectors: section 1 (l1 bytes), a gap standing for the signing block, section 2 (l2 bytes), the end
# record (22 bytes + comment); byte i of the file is (i * 31 + 7) & 0xff in sections 1 and 2 and the gap is 0xee ----

def digest_buffer(l1, gap, l2, comment):
    body = bytearray((i * 31 + 7) & 0xff for i in range(l1 + gap + l2))
    body[l1:l1 + gap] = b"\xee" * gap
    eocd = b"PK\x05\x06" + b"\0" * 12 + struct.pack("<I", 0xdeadbeef) + struct.pack("<H", comment) + b"c" * comment
    return bytes(body), eocd

vec = []
M = 1 << 20
for l1, gap, l2, comment in [(0, 0, 46, 0), (1, 0, 46, 0), (M, 0, 46, 0), (M + 1, 0, 46, 3), (M - 1, 77, M, 0),
                             (2 * M, 0, 0, 0), (5, 1000, M + 7, 65535)]:
    body, eocd = digest_buffer(l1, gap, l2, comment)
    secs = [body[:l1], body[l1 + gap:], set_off(eocd, l1)]
    vec.append("%d %d %d %d %s %s" % (l1, gap, l2, comment, chunked(secs, "sha256").hex(), chunked(secs, "sha512").hex()))
open(os.path.join(out, "digests.txt"), "w").write("\n".join(vec) + "\n")
