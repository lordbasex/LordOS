# make-apks.py <out dir> <work dir> — small APKs for the --apk reader's tests (store/fdroid/apk.c), written by hand:
# a binary AndroidManifest.xml (AXML: string pool in UTF-8 or UTF-16, resource map, namespace and element chunks), a
# ZIP, and an APK Signing Block with v2 / v3 entries whose structure is right but whose digests and signatures are
# filler (the reader compares identities; Android verifies signatures), except the proof-of-rotation links, which are
# signed for real with openssl (the reader verifies them). <work> holds a..e.der (certificates: a, b, d RSA-2048, c EC
# P-256, e RSA-1024), their keys a..e.key, and a.p7, b.p7, d.p7 (v1 PKCS#7 blocks). Writes <out>/*.apk and <out>/expected.txt:
#   <file> ok <package> <versionCode> <signer sha256> <minSdk or -1> <lineage sha256s, or ->     or     <file> refuse
#   or <file> refuse-signers (refused because a signer's certificate is neither the chosen signer's nor in its lineage)
import hashlib, os, struct, subprocess, sys, zlib

out, work = sys.argv[1], sys.argv[2]
der = {k: open(os.path.join(work, k + ".der"), "rb").read() for k in "abcde"}
p7 = {k: open(os.path.join(work, k + ".p7"), "rb").read() for k in "abd"}
sha = {k: hashlib.sha256(v).hexdigest() for k, v in der.items()}

ANDROID_NS = "http://schemas.android.com/apk/res/android"
IDS = {"versionCode": 0x0101021b, "versionCodeMajor": 0x01010576, "minSdkVersion": 0x0101020c, "versionName": 0x0101021c,
       "label": 0x01010001}
NONE = 0xffffffff
T_STRING, T_INT_DEC, T_INT_HEX = 0x03, 0x10, 0x11

# ---- AXML ----

def pool_bytes(strings, utf16):
    data, offs = b"", []
    for s in strings:
        offs.append(len(data))
        if utf16:
            e = s.encode("utf-16-le")
            data += struct.pack("<H", len(s)) + e + b"\0\0"
        else:
            e = s.encode("utf-8")
            def l8(n):
                return bytes([n]) if n < 0x80 else bytes([0x80 | n >> 8, n & 0xff])
            data += l8(len(s)) + l8(len(e)) + e + b"\0"
    while len(data) % 4:
        data += b"\0"
    hs = 28
    start = hs + 4 * len(strings)
    body = b"".join(struct.pack("<I", o) for o in offs) + data
    return struct.pack("<HHIIIIII", 1, hs, hs + len(body), len(strings), 0, 0 if utf16 else 0x100, start, 0) + body

def axml(elements, utf16=False, mapped=True, root="manifest"):
    """elements: list of (depth-ordered) events: ("start", name, [(ns, attr, kind, value)]) / ("end", name).
    ns is None or 'android'; kind 'str' | 'int' | 'hex' | ('id', resid) to force a resource id for a name."""
    names = []
    def idx(s):
        if s not in names:
            names.append(s)
        return names.index(s)
    # attribute names with resource ids first (the map covers them)
    forced = {}
    for ev in elements:
        if ev[0] == "start":
            for ns, an, kind, val in ev[2]:
                if isinstance(kind, tuple):
                    forced[an] = kind[1]
    idnames = []
    if mapped:
        for ev in elements:
            if ev[0] == "start":
                for ns, an, kind, val in ev[2]:
                    if (ns == "android" or an in forced) and (an in IDS or an in forced) and an not in idnames:
                        idnames.append(an)
    for n in idnames:
        idx(n)
    idx("android")
    idx(ANDROID_NS)
    chunks = []
    nsuri = names.index(ANDROID_NS)
    chunks.append(struct.pack("<HHIIIII", 0x100, 16, 24, 1, NONE, names.index("android"), nsuri))
    for ev in elements:
        if ev[0] == "start":
            attrs = b""
            for ns, an, kind, val in ev[2]:
                k = kind[2] if isinstance(kind, tuple) else kind
                ni = idx(an)
                nsi = nsuri if ns == "android" else NONE
                if k == "str":
                    vi = idx(val)
                    attrs += struct.pack("<IIIHBBI", nsi, ni, vi, 8, 0, T_STRING, vi)
                else:
                    attrs += struct.pack("<IIIHBBI", nsi, ni, NONE, 8, 0, T_INT_HEX if k == "hex" else T_INT_DEC,
                                         val & 0xffffffff)
            cnt = len(ev[2])
            ext = struct.pack("<IIHHHHHH", NONE, idx(ev[1]), 20, 20, cnt, 0, 0, 0)
            chunks.append(struct.pack("<HHIII", 0x102, 16, 16 + len(ext) + len(attrs), 1, NONE) + ext + attrs)
        else:
            chunks.append(struct.pack("<HHIIIII", 0x103, 16, 24, 1, NONE, NONE, idx(ev[1])))
    chunks.append(struct.pack("<HHIIIII", 0x101, 16, 24, 1, NONE, names.index("android"), nsuri))
    pool = pool_bytes(names, utf16)
    rmap = b""
    if mapped and idnames:
        ids = [forced.get(n, IDS.get(n, 0)) for n in idnames]
        rmap = struct.pack("<HHI", 0x180, 8, 8 + 4 * len(ids)) + b"".join(struct.pack("<I", i) for i in ids)
    body = pool + rmap + b"".join(chunks)
    return struct.pack("<HHI", 3, 8, 8 + len(body)) + body

def manifest(pkg, vc, minsdk=21, major=None, utf16=False, mapped=True, extra=(), root="manifest", sdk_kind="int"):
    attrs = [("android", "versionCode", "int", vc), ("android", "versionName", "str", "1.0"), (None, "package", "str", pkg)]
    if major is not None:
        attrs.append(("android", "versionCodeMajor", "int", major))
    attrs += list(extra)
    ev = [("start", root, attrs)]
    if minsdk is not None:
        ev += [("start", "uses-sdk", [("android", "minSdkVersion", sdk_kind, minsdk), ("android", "targetSdkVersion", "int", 34)]),
               ("end", "uses-sdk")]
    ev += [("start", "application", [("android", "label", "str", "Hello")]), ("end", "application"), ("end", root)]
    return axml(ev, utf16=utf16, mapped=mapped)

# ---- signing block ----

def lp(b):
    return struct.pack("<I", len(b)) + b

def seq(items):
    return lp(b"".join(lp(i) for i in items))

def v2_signer(certs, pad=b""):
    digests = seq([struct.pack("<I", 0x0103) + lp(b"\x11" * 32)])
    sd = digests + seq(certs) + lp(b"") + pad
    sigs = seq([struct.pack("<I", 0x0103) + lp(b"\x22" * 256)])
    return lp(sd) + sigs + lp(b"\x30\x03\x02\x01\x00")

def v3_signer(certs, lo=28, hi=0x7fffffff, attrs=(), slo=None, shi=None):
    """attrs: (id, value) pairs of the signed data; slo / shi: a signed SDK range other than the unsigned one"""
    digests = seq([struct.pack("<I", 0x0103) + lp(b"\x11" * 32)])
    sd = digests + seq(certs) + struct.pack("<II", lo if slo is None else slo, hi if shi is None else shi) + \
        seq([struct.pack("<I", i) + v for i, v in attrs])
    sigs = seq([struct.pack("<I", 0x0103) + lp(b"\x22" * 256)])
    return lp(sd) + struct.pack("<II", lo, hi) + sigs + lp(b"\x30\x03\x02\x01\x00")

# ---- proof-of-rotation (SigningCertificateLineage, Android's V3SigningCertificateLineage) ----

HASH = {0x0103: "sha256", 0x0104: "sha512", 0x0421: "sha256", 0x0201: "sha256", 0x0202: "sha512"}

def sign(key, data, h):
    return subprocess.run(["openssl", "dgst", "-" + h, "-sign", os.path.join(work, key + ".key")], input=data,
                          capture_output=True, check=True).stdout

def lineage(nodes, version=1, flags=0x17, break_at=None, mismatch_at=None):
    """nodes: (certificate, algorithm this node signs the next one with), oldest first. Node i's signed data
    (its certificate, the algorithm it is signed with) is signed by node i-1's key. break_at: node whose signature is
    damaged; mismatch_at: node whose signed algorithm isn't its parent's (signed consistently, so only that differs)."""
    out, prev = b"", None
    for i, (k, alg) in enumerate(nodes):
        salg = prev[1] if prev else 0
        if mismatch_at == i:
            salg = 0x0104 if salg == 0x0103 else 0x0103
        sd = lp(der[k]) + struct.pack("<I", salg)
        sig = b""
        if prev:
            # an algorithm without a hash here (an ID Android doesn't define): filler, refused before it is checked
            sig = sign(prev[0], sd, HASH[prev[1]]) if prev[1] in HASH else b"\x33" * 64
            if break_at == i:
                sig = sig[:-1] + bytes([sig[-1] ^ 1])
        out += lp(lp(sd) + struct.pack("<II", flags, alg) + lp(sig))
        prev = (k, alg)
    return struct.pack("<I", version) + out

LINEAGE = 0x3ba06f8c
ROTMIN = 0x559f8b02                     # v3's "rotation min SDK" attribute (here only to be skipped)

def v_value(signers):
    return seq(signers)

def block(pairs, size_lie=0, tail_lie=0):
    body = b"".join(struct.pack("<QI", len(v) + 4, i) + v for i, v in pairs)
    size = len(body) + 8 + 16
    return struct.pack("<Q", size + size_lie) + body + struct.pack("<Q", size + tail_lie) + b"APK Sig Block 42"

V2, V3, V31, V32 = 0x7109871a, 0xf05368c0, 0x1b93ad61, 0x70e1c89f
PAD = (0x42726577, b"\0" * 64)

# ---- ZIP ----

def zipfile_bytes(entries, sigblock=b""):
    """entries: (name, data, method 0|8)"""
    loc, cd = b"", b""
    for name, data, method in entries:
        n = name.encode()
        crc = zlib.crc32(data) & 0xffffffff
        comp = data if method == 0 else zlib.compress(data, 9)[2:-4]
        off = len(loc)
        loc += struct.pack("<IHHHHHIIIHH", 0x04034b50, 20, 0, method, 0, 0x21, crc, len(comp), len(data), len(n), 0) + n + comp
        cd += struct.pack("<IHHHHHHIIIHHHHHII", 0x02014b50, 20, 20, 0, method, 0, 0x21, crc, len(comp), len(data), len(n),
                          0, 0, 0, 0, 0, off) + n
    cdoff = len(loc) + len(sigblock)
    eocd = struct.pack("<IHHHHIIH", 0x06054b50, 0, 0, len(entries), len(entries), len(cd), cdoff, 0)
    return loc + sigblock + cd + eocd

DEX = b"dex\n035\0" + b"\0" * 100
expected = []

def write(name, data, expect):
    open(os.path.join(out, name), "wb").write(data)
    expected.append(name + " " + expect)

def ok(pkg, vc, signer, minsdk, older=()):
    return "ok %s %d %s %d %s" % (pkg, vc, signer, minsdk, ",".join(sha[k] for k in older) or "-")

def apk(man, sig=b"", extra=(), man_method=8):
    return zipfile_bytes([("AndroidManifest.xml", man, man_method), ("classes.dex", DEX, 8)] + list(extra), sig)

m_hello = manifest("org.example.hello", 3, 21)
write("good-v2.apk", apk(m_hello, block([(V2, v_value([v2_signer([der["a"]])])), PAD])), ok("org.example.hello", 3, sha["a"], 21))
write("good-v3.apk", apk(manifest("org.example.three", 7, 24),
                         block([(V2, v_value([v2_signer([der["a"]])])), (V3, v_value([v3_signer([der["a"]])])), PAD])),
      ok("org.example.three", 7, sha["a"], 24))
v1files = [("META-INF/MANIFEST.MF", b"Manifest-Version: 1.0\r\n\r\n", 8), ("META-INF/CERT.SF", b"Signature-Version: 1.0\r\n\r\n", 8)]
write("v1-only.apk", apk(manifest("org.example.old", 1, 9), extra=v1files + [("META-INF/CERT.RSA", p7["b"], 8)]),
      ok("org.example.old", 1, sha["b"], 9))
write("v1-stored.apk", apk(manifest("org.example.old", 2, 9), extra=v1files + [("META-INF/CERT.RSA", p7["a"], 0)]),
      ok("org.example.old", 2, sha["a"], 9))
write("v2-over-v1.apk", apk(m_hello, block([(V2, v_value([v2_signer([der["a"]])]))]),
                            extra=v1files + [("META-INF/CERT.RSA", p7["a"], 8)]),
      ok("org.example.hello", 3, sha["a"], 21))
write("ec-v2.apk", apk(m_hello, block([(V2, v_value([v2_signer([der["c"], der["a"]])]))])), ok("org.example.hello", 3, sha["c"], 21))
write("major.apk", apk(manifest("org.example.big", 5, 21, major=1), block([(V2, v_value([v2_signer([der["a"]])]))])),
      ok("org.example.big", (1 << 32) | 5, sha["a"], 21))
write("utf16.apk", apk(manifest("org.example.wide", 12, 26, utf16=True), block([(V2, v_value([v2_signer([der["a"]])]))])),
      ok("org.example.wide", 12, sha["a"], 26))
write("stored-manifest.apk", apk(m_hello, block([(V2, v_value([v2_signer([der["a"]])]))]), man_method=0),
      ok("org.example.hello", 3, sha["a"], 21))
write("no-uses-sdk.apk", apk(manifest("org.example.nosdk", 4, None), block([(V2, v_value([v2_signer([der["a"]])]))])),
      ok("org.example.nosdk", 4, sha["a"], -1))
write("by-name.apk", apk(manifest("org.example.named", 6, 23, mapped=False), block([(V2, v_value([v2_signer([der["a"]])]))])),
      ok("org.example.named", 6, sha["a"], 23))
write("hex-code.apk", apk(axml([("start", "manifest", [("android", "versionCode", "hex", 0x40), (None, "package", "str", "org.example.hex")]),
                                ("end", "manifest")]), block([(V2, v_value([v2_signer([der["a"]])]))])),
      ok("org.example.hex", 0x40, sha["a"], -1))
# apksigner's v2 signed data ends with 4 zero bytes after the attributes (seen on real F-Droid / IzzyOnDroid APKs)
write("v2-padded.apk", apk(m_hello, block([(V2, v_value([v2_signer([der["a"]], pad=b"\0\0\0\0")]))])),
      ok("org.example.hello", 3, sha["a"], 21))
write("sdk-string.apk", apk(manifest("org.example.sdkstr", 8, "19", sdk_kind="str"), block([(V2, v_value([v2_signer([der["a"]])]))])),
      ok("org.example.sdkstr", 8, sha["a"], 19))

# ---- v3 signer per SDK range, v3.1, proof-of-rotation ----
# v3 lists hold one signer per SDK range: Android 17 (37) takes b, whose lineage holds a (the 28-32 signer)
write("two-signers-v3.apk", apk(m_hello, block([(V3, v_value([v3_signer([der["a"]], 28, 32),
                                                              v3_signer([der["b"]], 33, attrs=[(LINEAGE, lineage([("a", 0x0103), ("b", 0)]))])]))])),
      ok("org.example.hello", 3, sha["b"], 21, "a"))
m_rot = manifest("org.example.rotated", 10, 23)
def rotated(lin, signer="b", v31_lo=33, extra_attrs=(), old="a"):
    """the shape Signal / AnyDesk ship: v2 and v3 (SDK 24-32) by the original key old, v3.1 (33+) by signer"""
    return block([(V2, v_value([v2_signer([der[old]])])),
                  (V3, v_value([v3_signer([der[old]], 24, 32, attrs=[(ROTMIN, struct.pack("<I", v31_lo))])])),
                  (V31, v_value([v3_signer([der[signer]], v31_lo, attrs=list(extra_attrs) + ([(LINEAGE, lin)] if lin else []))])),
                  PAD])
write("v31-rotated.apk", apk(m_rot, rotated(lineage([("a", 0x0103), ("b", 0)]))), ok("org.example.rotated", 10, sha["b"], 23, "a"))
# three certificates: e (RSA-1024, like Signal's original) → a with SHA-256 → b with SHA-512
write("v31-three.apk", apk(m_rot, rotated(lineage([("e", 0x0103), ("a", 0x0104), ("b", 0)]))),
      ok("org.example.rotated", 10, sha["b"], 23, "ea"))
# the verity form of RSA PKCS#1 SHA-256 (0x0421) signs a link the same way
write("v31-verity-link.apk", apk(m_rot, rotated(lineage([("a", 0x0421), ("b", 0)]))), ok("org.example.rotated", 10, sha["b"], 23, "a"))
# an ECDSA link (not checked here, like WhatsApp's DSA original): c stays out, the verified a → b link still counts,
# and the older signers (v2, v3) are a, in the verified part
write("v31-ec-link.apk", apk(m_rot, rotated(lineage([("c", 0x0201), ("a", 0x0103), ("b", 0)]))),
      ok("org.example.rotated", 10, sha["b"], 23, "a"))
# WhatsApp's shape: the original key (here EC c, WhatsApp's is DSA) signs v2 / v3 and its link to b isn't verified
# here; Android verifies it at install. c passes the every-signer check (it is in b's proof-of-rotation) but isn't in
# the lineage field, so an index naming c doesn't match
write("v31-unverified-old.apk", apk(m_rot, rotated(lineage([("c", 0x0201), ("b", 0)]), old="c")), ok("org.example.rotated", 10, sha["b"], 23))
# the older signers (a) before an unverified link (a → c by RSA, c → b by ECDSA): in the proof-of-rotation, not listed
write("v31-gap.apk", apk(m_rot, rotated(lineage([("a", 0x0103), ("c", 0x0201), ("b", 0)]))), ok("org.example.rotated", 10, sha["b"], 23))
write("v31-only-37.apk", apk(m_rot, block([(V2, v_value([v2_signer([der["a"]])])),
                                           (V3, v_value([v3_signer([der["a"]], 24)]))])),
      ok("org.example.rotated", 10, sha["a"], 23))
# rotation on plain v3 (SDK 28+)
write("v3-rotated.apk", apk(m_rot, block([(V2, v_value([v2_signer([der["a"]])])),
                                          (V3, v_value([v3_signer([der["b"]], 28, attrs=[(LINEAGE, lineage([("a", 0x0103), ("b", 0)]))])]))])),
      ok("org.example.rotated", 10, sha["b"], 23, "a"))
# v3 for SDK 24-32 only and no v3.1: v2's signer, the same key
write("v3-not-36.apk", apk(m_rot, block([(V2, v_value([v2_signer([der["a"]])])), (V3, v_value([v3_signer([der["a"]], 24, 32)]))])),
      ok("org.example.rotated", 10, sha["a"], 23))
# the original key a also signs v1 (Signal, AnyDesk): in the lineage
write("v31-rotated-v1.apk", apk(m_rot, rotated(lineage([("a", 0x0103), ("b", 0)])), extra=v1files + [("META-INF/CERT.RSA", p7["a"], 8)]),
      ok("org.example.rotated", 10, sha["b"], 23, "a"))
# another v3.1 range (33-36: Android 16) signed by the lineage's a, b for 37+: Android 17 takes b (Android 16 took a)
write("v31-ranges-lineage.apk", apk(m_rot, block([(V2, v_value([v2_signer([der["a"]])])),
                                                  (V31, v_value([v3_signer([der["a"]], 33, 36),
                                                                 v3_signer([der["b"]], 37, attrs=[(LINEAGE, lineage([("a", 0x0103), ("b", 0)]))])]))])),
      ok("org.example.rotated", 10, sha["b"], 23, "a"))

# the same v3.1 entry twice, as WhatsApp 2.26 ships it: Android reads the first, and both are the same bytes
w31 = (V31, v_value([v3_signer([der["b"]], 33, attrs=[(LINEAGE, lineage([("a", 0x0103), ("b", 0)]))])]))
write("v31-twice-same.apk", apk(m_rot, block([w31, (V2, v_value([v2_signer([der["a"]])])), w31, (V3, v_value([v3_signer([der["a"]], 24, 32)]))])),
      ok("org.example.rotated", 10, sha["b"], 23, "a"))

R = "refuse"
RS = "refuse-signers"                   # refused because another signer's key isn't the signer's or in its lineage
good_v2 = block([(V2, v_value([v2_signer([der["a"]])]))])
# ---- every signer must be the chosen one's key or in its verified lineage ----
# v2 and v3 by unrelated keys (Android 17 would take a, older Androids b)
write("v2-unrelated-v3.apk", apk(manifest("org.example.three", 7, 24),
                                 block([(V2, v_value([v2_signer([der["b"]])])), (V3, v_value([v3_signer([der["a"]])]))])), RS)
# v3 ranges by unrelated keys, no lineage
write("v3-ranges-unrelated.apk", apk(m_hello, block([(V3, v_value([v3_signer([der["a"]], 28, 32), v3_signer([der["b"]], 33)]))])), RS)
# a v1 signature by another key beside a v2 block
write("v1-unrelated.apk", apk(m_hello, block([(V2, v_value([v2_signer([der["a"]])]))]),
                              extra=v1files + [("META-INF/CERT.RSA", p7["b"], 8)]), RS)
write("v31-v1-unrelated.apk", apk(m_rot, rotated(lineage([("a", 0x0103), ("b", 0)])), extra=v1files + [("META-INF/CERT.RSA", p7["d"], 8)]), RS)
# beside a block, v1 is still read: two files or a broken one are refused
write("two-v1-with-block.apk", apk(m_hello, good_v2,
                                   extra=v1files + [("META-INF/CERT.RSA", p7["a"], 8), ("META-INF/OTHER.RSA", p7["a"], 8)]), R)
write("v1-broken-with-block.apk", apk(m_hello, good_v2, extra=v1files + [("META-INF/CERT.RSA", b"\x30\x03\x02\x01\x00", 8)]), R)
# v2 chosen (no v3 range covers 37), a v3 signer of 24-32 by another key
write("v2-chosen-v3-unrelated.apk", apk(m_rot, block([(V2, v_value([v2_signer([der["d"]])])), (V3, v_value([v3_signer([der["a"]], 24, 32)]))])), RS)
# another v3.1 range (33-36) by a key outside the lineage
write("v31-range-unrelated.apk", apk(m_rot, block([(V2, v_value([v2_signer([der["a"]])])),
                                                   (V31, v_value([v3_signer([der["d"]], 33, 36),
                                                                  v3_signer([der["b"]], 37, attrs=[(LINEAGE, lineage([("a", 0x0103), ("b", 0)]))])]))])), RS)
# a v3 signer whose own lineage reaches a doesn't count: only the chosen signer's lineage does
write("v3-own-lineage.apk", apk(m_rot, block([(V2, v_value([v2_signer([der["a"]])])),
                                              (V3, v_value([v3_signer([der["d"]], 24, 32, attrs=[(LINEAGE, lineage([("a", 0x0103), ("d", 0)]))])])),
                                              (V31, v_value([v3_signer([der["b"]], 33, attrs=[(LINEAGE, lineage([("a", 0x0103), ("b", 0)]))])]))])), RS)
# a descendant of the chosen signer: v3.1 for 38+ by b (a → b), Android 17 takes v3's a, whose lineage is empty
write("v31-excludes-37.apk", apk(m_rot, block([(V2, v_value([v2_signer([der["a"]])])),
                                               (V3, v_value([v3_signer([der["a"]], 24)])),
                                               (V31, v_value([v3_signer([der["b"]], 38, attrs=[(LINEAGE, lineage([("a", 0x0103), ("b", 0)]))])]))])), RS)
# a v3.2 entry (hybrid ML-DSA: Android 17 verifies it before v3.1) beside a good rotation: refused, its signer unread
write("v32-hybrid.apk", apk(m_rot, block([(V2, v_value([v2_signer([der["a"]])])),
                                         (V3, v_value([v3_signer([der["a"]], 24, 32, attrs=[(ROTMIN, struct.pack("<I", 33))])])),
                                         (V31, v_value([v3_signer([der["b"]], 33, attrs=[(LINEAGE, lineage([("a", 0x0103), ("b", 0)]))])])),
                                         (V32, v_value([v3_signer([der["b"]], 37)])), PAD])), R)
# v3.1 without a lineage beside v2 / v3 by a: two unrelated keys
write("v31-no-lineage.apk", apk(m_rot, rotated(None)), RS)
# the older signers (a) not in the lineage at all (c → b by ECDSA)
write("v31-unverified.apk", apk(m_rot, rotated(lineage([("c", 0x0201), ("b", 0)]))), RS)
# a link algorithm Android doesn't define, and links whose algorithm the parent's key can't make (RSA a with ECDSA,
# EC c with RSA): Android refuses them at install, so the reader does too
write("v31-link-alg-unknown.apk", apk(m_rot, rotated(lineage([("a", 0x0999), ("b", 0)]))), R)
write("v31-link-rsa-as-ec.apk", apk(m_rot, rotated(lineage([("a", 0x0201), ("b", 0)]))), R)
write("v31-link-ec-as-rsa.apk", apk(m_rot, rotated(lineage([("c", 0x0103), ("b", 0)]), old="c")), R)
write("v31-broken-link.apk", apk(m_rot, rotated(lineage([("a", 0x0103), ("b", 0)], break_at=1))), R)
write("v31-broken-sha512.apk", apk(m_rot, rotated(lineage([("e", 0x0103), ("a", 0x0104), ("b", 0)], break_at=2))), R)
write("v31-not-signer.apk", apk(m_rot, rotated(lineage([("a", 0x0103), ("d", 0)]))), R)
write("v31-alg-mismatch.apk", apk(m_rot, rotated(lineage([("a", 0x0103), ("b", 0)], mismatch_at=1))), R)
write("v31-dup-cert.apk", apk(m_rot, rotated(lineage([("a", 0x0103), ("a", 0x0103), ("b", 0)]))), R)
write("v31-version2.apk", apk(m_rot, rotated(lineage([("a", 0x0103), ("b", 0)], version=2))), R)
write("v31-two-lineages.apk", apk(m_rot, rotated(lineage([("a", 0x0103), ("b", 0)]),
                                                 extra_attrs=[(LINEAGE, lineage([("a", 0x0103), ("b", 0)]))])), R)
# another key's lineage pasted in front of the signer: d never signed b
assert len(der["a"]) == len(der["d"])
write("v31-forged-link.apk", apk(m_rot, rotated(lineage([("d", 0x0103), ("b", 0)]).replace(der["d"], der["a"]))), R)
write("v3-overlap.apk", apk(m_hello, block([(V3, v_value([v3_signer([der["a"]], 28), v3_signer([der["b"]], 33)]))])), R)
write("v3-ranges-differ.apk", apk(m_hello, block([(V3, v_value([v3_signer([der["a"]], 28, slo=24)]))])), R)
write("v3-empty-range.apk", apk(m_hello, block([(V3, v_value([v3_signer([der["a"]], 40, 30)]))])), R)
write("two-v31-entries.apk", apk(m_rot, block([(V31, v_value([v3_signer([der["b"]], 33)])), (V31, v_value([v3_signer([der["a"]], 33)]))])), R)
write("three-v31-entries.apk", apk(m_rot, block([(V31, v_value([v3_signer([der["b"]], 33)]))] * 3)), R)
write("two-signers-v2.apk", apk(m_hello, block([(V2, v_value([v2_signer([der["a"]]), v2_signer([der["b"]])]))])), R)
write("two-v1.apk", apk(m_hello, extra=v1files + [("META-INF/CERT.RSA", p7["a"], 8), ("META-INF/OTHER.RSA", p7["b"], 8)]), R)
write("unsigned.apk", apk(m_hello), R)
write("block-sizes-differ.apk", apk(m_hello, block([(V2, v_value([v2_signer([der["a"]])]))], tail_lie=8)), R)
write("block-truncated.apk", apk(m_hello, block([(V2, v_value([v2_signer([der["a"]])]))], size_lie=1 << 20, tail_lie=1 << 20)), R)
lying = bytearray(good_v2)
i = lying.index(der["a"]) - 4
lying[i:i + 4] = struct.pack("<I", len(der["a"]) + 4000)
write("lying-cert-length.apk", apk(m_hello, bytes(lying)), R)
lying = bytearray(good_v2)
lying[8:16] = struct.pack("<Q", 1 << 40)
write("lying-pair-length.apk", apk(m_hello, bytes(lying)), R)
write("two-v2-entries.apk", apk(m_hello, block([(V2, v_value([v2_signer([der["a"]])])), (V2, v_value([v2_signer([der["b"]])]))])), R)
write("no-manifest.apk", zipfile_bytes([("classes.dex", DEX, 8)], good_v2), R)
write("two-manifests.apk", zipfile_bytes([("AndroidManifest.xml", m_hello, 8), ("AndroidManifest.xml", manifest("org.evil.other", 3), 8)], good_v2), R)
write("dup-versioncode.apk", apk(manifest("org.example.dup", 3, 21, extra=[("android", "versionCode", "int", 9)]), good_v2), R)
write("id-name-disagree.apk", apk(manifest("org.example.lie", 3, 21, extra=[("android", "label", ("id", 0x0101021b, "int"), 99)]), good_v2), R)
write("root-not-manifest.apk", apk(manifest("org.example.root", 3, 21, root="application"), good_v2), R)
write("sdk-preview.apk", apk(manifest("org.example.preview", 3, "Q", sdk_kind="str"), good_v2), R)
write("code-is-string.apk", apk(axml([("start", "manifest", [("android", "versionCode", "str", "12"), (None, "package", "str", "org.example.s")]),
                                      ("end", "manifest")]), good_v2), R)
write("bad-package.apk", apk(manifest("hello", 3, 21), good_v2), R)
bad_crc = bytearray(apk(m_hello, good_v2))
j = bad_crc.index(b"AndroidManifest.xml") + 19 + 2
bad_crc[j] ^= 0xff
write("bad-crc.apk", bytes(bad_crc), R)

open(os.path.join(out, "expected.txt"), "w").write("\n".join(expected) + "\n")
