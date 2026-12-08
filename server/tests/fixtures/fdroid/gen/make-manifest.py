# make-manifest.py <jar dir> <mode> — META-INF/MANIFEST.MF and TEST.SF the way apksigner/jarsigner write them
import base64, hashlib, os, sys
d, mode = sys.argv[1], sys.argv[2]
b64 = lambda b: base64.b64encode(hashlib.sha256(b).digest()).decode()
entry = open(os.path.join(d, "entry.json"), "rb").read()
if mode == "badmf":
    entry = entry + b" "
section = ("Name: entry.json\r\nSHA-256-Digest: %s\r\n\r\n" % b64(entry)).encode()
mf = b"Manifest-Version: 1.0\r\nCreated-By: lordos-bridge tests\r\n\r\n" + section
open(os.path.join(d, "META-INF/MANIFEST.MF"), "wb").write(mf)
mfd = b64(mf + b"x") if mode == "badsf" else b64(mf)
sf = ("Signature-Version: 1.0\r\nCreated-By: 1.0 (Android)\r\nSHA-256-Digest-Manifest: %s\r\n\r\n"
      "Name: entry.json\r\nSHA-256-Digest: %s\r\n\r\n" % (mfd, b64(section))).encode()
open(os.path.join(d, "META-INF/TEST.SF"), "wb").write(sf)
