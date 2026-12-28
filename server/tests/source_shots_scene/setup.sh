#!/bin/sh
# setup.sh HOME: what the made-up cameras see, a.png, b.png and c.png: drawn here, or taken from $SOURCE_STILLS
[ -n "$SOURCE_STILLS" ] && { cp "$SOURCE_STILLS/a.png" "$SOURCE_STILLS/b.png" "$SOURCE_STILLS/c.png" "$1/"; exit; }
python3 -I - "$1" <<'PY'
import struct, sys, zlib
def png(path, top, bottom, disc, w=640, h=360):
    rows = b''
    for y in range(h):
        k = y / h
        row = bytearray()
        for x in range(w):
            inside = (x - w * .5) ** 2 + (y - h * .42) ** 2 < 70 ** 2 or ((x - w * .5) / 150) ** 2 + ((y - h) / 130) ** 2 < 1
            row += bytes(disc) if inside else bytes(int(a + (b - a) * k) for a, b in zip(top, bottom))
        rows += b'\0' + bytes(row)
    part = lambda t, d: struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d))
    open(path, 'wb').write(b'\x89PNG\r\n\x1a\n' + part(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) + part(b'IDAT', zlib.compress(rows)) + part(b'IEND', b''))
png(sys.argv[1] + '/a.png', (96, 125, 139), (207, 216, 220), (55, 71, 79))
png(sys.argv[1] + '/b.png', (255, 183, 77), (109, 76, 65), (62, 39, 35))
png(sys.argv[1] + '/c.png', (92, 107, 192), (26, 35, 126), (197, 202, 233))
PY
