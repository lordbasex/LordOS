#!/usr/bin/env python3
# upscale_model_check.py — a converted Real-ESRGAN model (tools/upscale/esrgan2ncnn.py) against a NumPy forward pass of
# the original weights, written from the network's description (RRDBNet, ESRGAN paper / Real-ESRGAN's basicsr
# arch), not from the converter's graph. A small picture goes through lord-upscale on the processor (one tile, so no
# seams) and through NumPy; the two must agree to within rounding of the 8-bit output.
#
# Usage: upscale_model_check.py <upscale-run> <lord-upscale> <models folder> <MODEL.pth> <model name>
#          (tools/upscale/build-model-debs.sh runs it for each model it packages; run with python3 -I)
#        upscale_model_check.py <upscale-run> <lord-upscale> synthetic
#          (tests/upscale_test.sh, no download and no model package: a small RRDBNet with random weights, two blocks
#          of 8 features, converted by esrgan2ncnn.py into a temporary models folder and run the same way)
import os
import subprocess
import sys
import tempfile

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', '..', 'tools', 'upscale'))
from esrgan2ncnn import build, load_pth  # noqa: E402  (the converter and the restricted .pth reader; the graph below is independent)


def conv(x, w, b):
    c, h, wd = x.shape
    p = np.pad(x, ((0, 0), (1, 1), (1, 1)))
    win = np.lib.stride_tricks.sliding_window_view(p, (3, 3), axis=(1, 2))   # c, h, w, 3, 3
    return np.einsum('chwij,ocij->ohw', win, w, optimize=True) + b[:, None, None]


def lrelu(x):
    return np.where(x > 0, x, 0.2 * x)


def forward(sd, x):
    L = lambda n, v: conv(v, sd[n + '.weight'], sd[n + '.bias'])       # noqa: E731
    feat = L('conv_first', x)
    body = feat
    i = 0
    while f'body.{i}.rdb1.conv1.weight' in sd:
        rin = body
        for r in (1, 2, 3):
            p = f'body.{i}.rdb{r}'
            x0 = body
            x1 = lrelu(L(p + '.conv1', x0))
            x2 = lrelu(L(p + '.conv2', np.concatenate([x0, x1])))
            x3 = lrelu(L(p + '.conv3', np.concatenate([x0, x1, x2])))
            x4 = lrelu(L(p + '.conv4', np.concatenate([x0, x1, x2, x3])))
            x5 = L(p + '.conv5', np.concatenate([x0, x1, x2, x3, x4]))
            body = x5 * 0.2 + x0
        body = body * 0.2 + rin
        i += 1
    feat = feat + L('conv_body', body)
    up = lambda v: v.repeat(2, axis=1).repeat(2, axis=2)                  # noqa: E731  nearest ×2
    feat = lrelu(L('conv_up1', up(feat)))
    feat = lrelu(L('conv_up2', up(feat)))
    return L('conv_last', lrelu(L('conv_hr', feat)))


def synthetic_sd(blocks=2, nf=8, gc=4, seed=3):
    rng = np.random.default_rng(seed)
    sd = {}

    def c(name, o, i):
        sd[name + '.weight'] = (rng.normal(0, 1, (o, i, 3, 3)) * (1.0 / np.sqrt(i * 9))).astype(np.float32)
        sd[name + '.bias'] = rng.normal(0, 0.02, o).astype(np.float32)
    c('conv_first', nf, 3)
    for b in range(blocks):
        for r in (1, 2, 3):
            for k in range(1, 6):
                c(f'body.{b}.rdb{r}.conv{k}', gc if k < 5 else nf, nf + (k - 1) * gc)
    for n in ('conv_body', 'conv_up1', 'conv_up2', 'conv_hr'):
        c(n, nf, nf)
    c('conv_last', 3, nf)
    return sd


def main():
    if len(sys.argv) == 4 and sys.argv[3] == 'synthetic':
        sd = synthetic_sd()
        with tempfile.TemporaryDirectory() as t:
            g = build(sd, half=False)
            with open(os.path.join(t, 'realesrgan-x4plus.param'), 'w') as f:
                f.write(g.text())
            with open(os.path.join(t, 'realesrgan-x4plus.bin'), 'wb') as f:
                f.write(g.bin)
            check(sys.argv[1], sys.argv[2], t, sd, 'x4plus')
        return
    run, helper, models, pth, name = sys.argv[1:6]
    check(run, helper, models, load_pth(pth), name)


def check(run, helper, models, sd, name):
    rng = np.random.default_rng(7)
    h, w = 12, 16
    # a smooth picture with an edge (noise alone says little about a super-resolution network)
    yy, xx = np.mgrid[0:h, 0:w]
    img = np.stack([(xx * 13 + 40) % 256, (yy * 17 + 30) % 256, np.where(xx > 7, 220, 35)]).astype(np.float32)
    img = np.clip(img + rng.normal(0, 6, img.shape), 0, 255).round().astype(np.uint8)
    with tempfile.TemporaryDirectory() as t:
        src, out = os.path.join(t, 'in.ppm'), os.path.join(t, 'out.pam')
        with open(src, 'wb') as f:
            f.write(b'P6\n%d %d\n255\n' % (w, h) + img.transpose(1, 2, 0).tobytes())
        r = subprocess.run([run, helper, models, 'run', src, out, name, 'cpu', '32'], capture_output=True, text=True)
        if r.returncode:
            raise SystemExit(f'lord-upscale failed: {r.stdout} {r.stderr}')
        d = open(out, 'rb').read()
        got = np.frombuffer(d[d.index(b'ENDHDR\n') + 7:], np.uint8).reshape(h * 4, w * 4, 4)[..., :3].astype(np.float32)
    ref = forward(sd, img.astype(np.float32) / 255.0)
    ref = np.clip(ref * 255.0 + 0.5, 0, 255).astype(np.uint8).transpose(1, 2, 0).astype(np.float32)
    diff = np.abs(got - ref)
    print(f'{name}: mean |ncnn - numpy| = {diff.mean():.3f}, max = {diff.max():.0f} (8-bit levels)')
    # fp16 weights and ncnn's own arithmetic: a level or two at most, on average far below one
    if diff.mean() > 0.6 or diff.max() > 12:
        raise SystemExit(f'{name}: the converted model does not match the original weights')


if __name__ == '__main__':
    main()
