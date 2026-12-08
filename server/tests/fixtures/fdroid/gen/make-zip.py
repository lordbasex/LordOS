# make-zip.py <jar dir> <out.jar> <mode> — the jar, deflated like F-Droid's
import os, sys, zipfile
d, out, mode = sys.argv[1:4]
with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
    for n in ["META-INF/MANIFEST.MF", "META-INF/TEST.SF", "META-INF/TEST.RSA", "entry.json"]:
        z.write(os.path.join(d, n), n)
    if mode == "extra":
        z.writestr("classes.dex", b"dex\n035\0")
