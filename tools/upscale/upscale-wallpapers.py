#!/usr/bin/env python3
# upscale-wallpapers.py — 4K and Full HD versions of LordOS's own wallpapers that exist only at 1672×941 (Signature, Alma,
# Cosmos), made with LordOS's own lord-upscale (Real-ESRGAN x4plus on ncnn; docs/AI.md "Image"), never the prebuilt
# realesrgan-ncnn-vulkan program. assets/wallpapers/README.md, "Higher resolutions".
#
#   python3 -I tools/upscale/upscale-wallpapers.py upscale <models folder> <work folder> [cpu]
#       for each such wallpaper: its bundled JPEG (the 2 MB PNG originals are not kept) cut into 2 × 2 pieces that
#       overlap by 24 pixels, each enlarged 4× whole by lord-upscale (a piece stays under the helper's 3840 × 2160 area
#       cap, so nothing is scaled down inside it), the pieces joined back (each keeps its own inside half of every
#       overlap), then the 6688 × 3764 picture brought to exactly 3840 × 2160 (Lanczos, centre crop of a pixel or two):
#       <work>/originals/<category>/lordos-<name>.png, which tools/gen-wallpapers.mjs takes as originals.
#   CATALOG_OUT=<work>/catalog node tools/gen-wallpapers.mjs <work>/originals
#       the bundled 1920 × 1080 bases and thumbnails, and the catalog twins' files (ENCODE.twin)
#   python3 -I tools/upscale/upscale-wallpapers.py catalog <work>/catalog <catalog.json> [<catalog.json> …]
#       adds (or replaces) each twin's item in the catalogs given (assets/wallpapers/motion.json and the
#       LordOS-wallpapers repository's catalog.json), with every file's size and SHA-256; next to motion.json, each
#       twin's 320 × 180 thumbnail in motion/<id>.thumb.jpg (the gallery and build/wallpaper-admin-test need it)
#
# Needs server/build/upscale-run and server/build/lord-upscale (tools/upscale/fetch-ncnn.sh; make -C server), the
# models (tools/upscale/build-model-debs.sh's work folder, or /usr/share/lordos/ai/esrgan), Pillow and NumPy.
import hashlib
import json
import os
import subprocess
import sys
import tempfile

import numpy as np
from PIL import Image

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
CATEGORIES = ('signature', 'lumo', 'cosmos')
OVERLAP = 24
NAMES = {   # the English names (assets/locales/en/shell.json shell.wallpaper.*), for the catalog's own name field
    'crystal-crown': 'Crystal Crown', 'eternal-dawn': 'Eternal Dawn', 'royal-flow': 'Royal Flow', 'royal-waves': 'Royal Waves',
    'violet-horizon': 'Violet Horizon', 'lumo-aurora': 'Aurora', 'lumo-celestial': 'Celestial', 'event-horizon': 'Event Horizon',
    'infinite-galaxy': 'Infinite Galaxy', 'solar-odyssey': 'Solar Odyssey', 'stellar-voyage': 'Stellar Voyage',
}


def read_pam(path):
    d = open(path, 'rb').read()
    i = d.index(b'ENDHDR\n') + 7
    head = dict(l.split(' ', 1) for l in d[:i].decode().split('\n')[1:] if ' ' in l)
    return np.frombuffer(d[i:], np.uint8).reshape(int(head['HEIGHT']), int(head['WIDTH']), int(head['DEPTH']))


def enlarge(run, helper, models, rgb, device, t):
    """rgb (h, w, 3) uint8 → (4h, 4w, 3), in 2 × 2 overlapping pieces through lord-upscale"""
    h, w, _ = rgb.shape
    xs, ys = [0, w // 2, w], [0, h // 2, h]
    out = np.zeros((h * 4, w * 4, 3), np.uint8)
    for j in range(2):
        for i in range(2):
            x0, x1 = max(0, xs[i] - OVERLAP), min(w, xs[i + 1] + OVERLAP)
            y0, y1 = max(0, ys[j] - OVERLAP), min(h, ys[j + 1] + OVERLAP)
            src, dst = os.path.join(t, 'piece.ppm'), os.path.join(t, 'piece.pam')
            Image.fromarray(rgb[y0:y1, x0:x1]).save(src)
            r = subprocess.run([run, helper, models, 'run', src, dst, 'x4plus', device], capture_output=True, text=True,
                               env={'QUIET': '1', 'PATH': '/usr/bin:/bin'})
            print('   ', r.stdout.strip().splitlines()[-1] if r.stdout.strip() else r.stderr.strip())
            if r.returncode:
                raise SystemExit('lord-upscale failed')
            big = read_pam(dst)[..., :3]
            if big.shape[:2] != ((y1 - y0) * 4, (x1 - x0) * 4):
                raise SystemExit(f'a piece came back {big.shape}: over the helper\'s cap?')
            # this piece's own part: up to the middle of each overlap
            ox0, oy0 = xs[i] * 4, ys[j] * 4
            ox1, oy1 = xs[i + 1] * 4, ys[j + 1] * 4
            out[oy0:oy1, ox0:ox1] = big[oy0 - y0 * 4:oy1 - y0 * 4, ox0 - x0 * 4:ox1 - x0 * 4]
    return out


def cover(img, W=3840, H=2160):
    h, w = img.shape[:2]
    s = max(W / w, H / h)
    nw, nh = max(W, round(w * s)), max(H, round(h * s))
    p = Image.fromarray(img).resize((nw, nh), Image.LANCZOS)
    x, y = (nw - W) // 2, (nh - H) // 2
    return p.crop((x, y, x + W, y + H))


def upscale(models, work, device):
    run, helper = os.path.join(ROOT, 'server/build/upscale-run'), os.path.join(ROOT, 'server/build/lord-upscale')
    index = json.load(open(os.path.join(ROOT, 'assets/wallpapers/index.json')))
    with tempfile.TemporaryDirectory() as t:
        for e in index:
            if e['category'] not in CATEGORIES or max(v['w'] for v in e['variants']) >= 3840:
                continue
            src = os.path.join(ROOT, 'assets/wallpapers', max(e['variants'], key=lambda v: v['w'])['file'])
            rgb = np.asarray(Image.open(src).convert('RGB'))
            print(f'{e["id"]}: {rgb.shape[1]}x{rgb.shape[0]}')
            big = enlarge(run, helper, models, rgb, device, t)
            dst = os.path.join(work, 'originals', e['category'], f'lordos-{e["id"]}.png')
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            cover(big).save(dst, optimize=False, compress_level=6)
            print(f'  → {dst}')


def catalog(cat_out, targets):
    items = []
    for sec in CATEGORIES:
        base = os.path.join(cat_out, 'stills', sec)
        if not os.path.isdir(base):
            continue
        for id_ in sorted(os.listdir(base)):
            variants = []
            for name, (w, h) in (('1080', (1920, 1080)), ('2160', (3840, 2160))):
                f = os.path.join(base, id_, f'{name}.jpg')
                b = open(f, 'rb').read()
                got = Image.open(f).size
                if got != (w, h):
                    raise SystemExit(f'{f}: {got}, not {w}x{h}')
                variants.append({'name': f'{name}.jpeg', 'codec': 'jpeg', 'w': w, 'h': h, 'fps': 0.0, 'seconds': 0.0,
                                 'file': f'stills/{sec}/{id_}/{name}.jpg', 'size': len(b), 'sha256': hashlib.sha256(b).hexdigest()})
            items.append({'id': id_, 'section': sec, 'name': NAMES.get(id_, id_), 'author': 'iPERFEX, LordOS (AI-generated)',
                          'license': 'MIT', 'licenseUrl': 'https://opensource.org/license/mit', 'source': 'https://lordos.org',
                          'variants': variants})
    for t in targets:
        if os.path.basename(t) == 'motion.json':          # LordOS's copy: the gallery's thumbnails ship next to it
            for it in items:
                src = os.path.join(cat_out, 'stills', it['section'], it['id'], 'thumb.jpg')
                with open(src, 'rb') as a, open(os.path.join(os.path.dirname(t), 'motion', f'{it["id"]}.thumb.jpg'), 'wb') as b:
                    b.write(a.read())
        d = json.load(open(t))
        ids = {i['id'] for i in items}
        d['items'] = [i for i in d['items'] if i['id'] not in ids] + items
        with open(t, 'w') as f:
            json.dump(d, f, indent=1, ensure_ascii=False)
            f.write('\n')
        print(f'{t}: {len(items)} twins')


def main():
    a = sys.argv[1:]
    if len(a) >= 3 and a[0] == 'upscale':
        upscale(os.path.abspath(a[1]), os.path.abspath(a[2]), 'cpu' if len(a) > 3 and a[3] == 'cpu' else 'gpu')
    elif len(a) >= 3 and a[0] == 'catalog':
        catalog(a[1], a[2:])
    else:
        raise SystemExit('usage: upscale-wallpapers.py upscale <models> <work> [cpu] | catalog <catalog out> <catalog.json>…')


if __name__ == '__main__':
    main()
