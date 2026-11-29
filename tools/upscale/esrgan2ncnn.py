#!/usr/bin/env python3
# esrgan2ncnn.py — Real-ESRGAN's official RRDBNet weights (.pth) to ncnn's .param/.bin, without PyTorch.
#
# Used by tools/upscale/build-model-debs.sh (docs/AI.md "Image": the lordos-ai-esrgan-* packages). Upstream's own
# path is torch.load + scripts/pytorch2onnx.py + onnx2ncnn; this writes the same network (RRDBNet: conv_first, the RRDB
# trunk, conv_body, two nearest ×2 upsamplings each followed by a 3×3 convolution, conv_hr, conv_last; every leaky ReLU
# 0.2, every residual scaled by 0.2) straight in ncnn's format, for two reasons:
#   - safety: a .pth is a Python pickle, and torch.load runs whatever a pickle asks for. Here the pickle is read by an
#     unpickler that knows exactly three things (an OrderedDict, a tensor rebuilt from a storage, the storage record)
#     and refuses any other global, so a tampered file can't run code on the build machine (the SHA-256 is checked
#     first anyway);
#   - a build machine needs only Python 3 and NumPy (Debian 13's python3-numpy), not PyTorch, basicsr and protobuf.
# The output is checked against a NumPy forward pass of the same weights (--check, tests/upscale_model_check.py), an
# implementation written from the paper's network, not from this graph.
#
# Usage: esrgan2ncnn.py MODEL.pth OUT.param OUT.bin [--fp32]
#   weights are stored as half floats (ncnn's 0x01306B47 tag) unless --fp32; biases stay float32 (ncnn reads them raw).
import collections
import pickle
import struct
import sys
import zipfile

import numpy as np

DTYPES = {'FloatStorage': np.float32, 'HalfStorage': np.float16, 'DoubleStorage': np.float64}


def load_pth(path):
    """The state dict of a PyTorch zip checkpoint as {name: numpy array}, with no code from the file run."""
    z = zipfile.ZipFile(path)
    names = z.namelist()
    pkl = [n for n in names if n.endswith('/data.pkl')]
    if len(pkl) != 1:
        raise SystemExit(f'{path}: not a PyTorch zip checkpoint')
    root = pkl[0][:-len('data.pkl')]

    class Storage:
        def __init__(self, dtype, key, numel):
            self.dtype, self.key, self.numel = dtype, key, numel

    class StorageType:
        def __init__(self, name):
            if name not in DTYPES:
                raise pickle.UnpicklingError(f'storage type {name} refused')
            self.name = name

    def rebuild_tensor_v2(storage, offset, size, stride, requires_grad=False, hooks=None, metadata=None):
        if not isinstance(storage, Storage):
            raise pickle.UnpicklingError('a tensor without a storage')
        raw = z.read(root + 'data/' + storage.key)
        arr = np.frombuffer(raw, dtype=storage.dtype)
        if len(arr) != storage.numel:
            raise pickle.UnpicklingError('storage size mismatch')
        size, stride = tuple(int(s) for s in size), tuple(int(s) for s in stride)
        item = arr.dtype.itemsize
        return np.lib.stride_tricks.as_strided(arr[int(offset):], shape=size,
                                               strides=tuple(s * item for s in stride)).astype(np.float32).copy()

    class Restricted(pickle.Unpickler):
        def find_class(self, module, name):
            if (module, name) == ('collections', 'OrderedDict'):
                return collections.OrderedDict
            if (module, name) == ('torch._utils', '_rebuild_tensor_v2'):
                return rebuild_tensor_v2
            if module == 'torch' and name in DTYPES:
                return StorageType(name)
            raise pickle.UnpicklingError(f'global {module}.{name} refused')

        def persistent_load(self, pid):
            if not (isinstance(pid, tuple) and len(pid) == 5 and pid[0] == 'storage' and isinstance(pid[1], StorageType)):
                raise pickle.UnpicklingError('unexpected persistent id')
            key = str(pid[2])
            if not key.isdigit() or root + 'data/' + key not in names:
                raise pickle.UnpicklingError('storage key refused')
            return Storage(DTYPES[pid[1].name], key, int(pid[4]))

    sd = Restricted(z.open(pkl[0])).load()
    for k in ('params_ema', 'params'):           # basicsr saves the EMA weights first (what upstream uses)
        if isinstance(sd, dict) and k in sd:
            sd = sd[k]
            break
    if not isinstance(sd, dict) or not all(isinstance(v, np.ndarray) for v in sd.values()):
        raise SystemExit(f'{path}: no state dict')
    return sd


def blocks_of(sd):
    n = 0
    while f'body.{n}.rdb1.conv1.weight' in sd:
        n += 1
    if not n or 'conv_first.weight' not in sd or 'conv_last.weight' not in sd:
        raise SystemExit('not an RRDBNet state dict')
    return n


class Graph:
    """ncnn's param text and bin bytes, with a Split layer for every blob read more than once (ncnn needs it)."""

    def __init__(self, half):
        self.layers, self.half, self.bin, self.n = [], half, bytearray(), 0

    def blob(self):
        self.n += 1
        return f'b{self.n}'

    def add(self, kind, name, ins, outs, params=''):
        self.layers.append([kind, name, list(ins), list(outs), params])

    def conv(self, name, x, w, b, act):
        out = self.blob()
        oc, ic, kh, kw = w.shape
        p = f'0={oc} 1={kw} 11={kh} 4={kw // 2} 14={kh // 2} 5=1 6={w.size}'
        if act:
            p += ' 9=2 -23310=1,2.000000e-01'
        self.add('Convolution', name, [x], [out], p)
        if self.half:
            self.bin += struct.pack('<I', 0x01306B47) + w.astype('<f2').tobytes()
            pad = (-len(w.astype('<f2').tobytes())) % 4      # ncnn aligns each half-float block to 4 bytes
            self.bin += b'\0' * pad
        else:
            self.bin += struct.pack('<I', 0) + w.astype('<f4').tobytes()
        self.bin += b.astype('<f4').tobytes()
        return out

    def text(self):
        uses = collections.Counter(i for L in self.layers for i in L[2])
        out, renamed, nsplit = [], {}, 0
        consumers = collections.defaultdict(list)
        for L in self.layers:
            for i in L[2]:
                consumers[i].append(L)
        for L in self.layers:
            L[2] = [renamed.get((i, id(L)), i) for i in L[2]]
            out.append(L)
            for o in L[3]:
                if uses[o] > 1:
                    nsplit += 1
                    names = [f'{o}_s{k}' for k in range(uses[o])]
                    out.append(['Split', f'split{nsplit}', [o], names, ''])
                    for k, c in enumerate(consumers[o]):
                        renamed[(o, id(c))] = names[k]
        # inputs of layers added after their producer's split was emitted were renamed on the way
        for L in out:
            if L[0] != 'Split':
                L[2] = [renamed.get((i, id(L)), i) for i in L[2]]
        blobs = set()
        for L in out:
            blobs.update(L[3])
        lines = ['7767517', f'{len(out)} {len(blobs)}']
        for kind, name, ins, outs, params in out:
            lines.append(f'{kind:<16} {name:<24} {len(ins)} {len(outs)} {" ".join(ins + outs)} {params}'.rstrip())
        return '\n'.join(lines) + '\n'


def build(sd, half=True):
    g = Graph(half)
    nb = blocks_of(sd)
    g.add('Input', 'data', [], ['data'], '0=0 1=0 2=3')

    def C(name, x, act):
        return g.conv(name, x, sd[name + '.weight'], sd[name + '.bias'], act)

    def scale_add(x, res, tag):
        s = g.blob()
        g.add('BinaryOp', f'{tag}_mul', [x], [s], '0=2 1=1 2=2.000000e-01')
        o = g.blob()
        g.add('BinaryOp', f'{tag}_add', [s, res], [o], '0=0')
        return o

    feat = C('conv_first', 'data', False)
    x = feat
    for i in range(nb):
        rin = x
        for r in (1, 2, 3):
            p = f'body.{i}.rdb{r}'
            dense = [x]
            for k in range(1, 5):
                cat = dense[0] if len(dense) == 1 else None
                if cat is None:
                    cat = g.blob()
                    g.add('Concat', f'{p}.cat{k}', dense, [cat], '0=0')
                dense.append(C(f'{p}.conv{k}', cat, True))
            cat = g.blob()
            g.add('Concat', f'{p}.cat5', dense, [cat], '0=0')
            x5 = C(f'{p}.conv5', cat, False)
            x = scale_add(x5, dense[0], f'{p}.res')
        x = scale_add(x, rin, f'body.{i}.res')
    body = C('conv_body', x, False)
    x = g.blob()
    g.add('BinaryOp', 'trunk_add', [feat, body], [x], '0=0')
    for k in (1, 2):
        u = g.blob()
        g.add('Interp', f'up{k}', [x], [u], '0=1 1=2.000000e+00 2=2.000000e+00')
        x = C(f'conv_up{k}', u, True)
    x = C('conv_hr', x, True)
    out = C('conv_last', x, False)
    # the output blob is named "output" (h_upscale.c extracts it by name)
    g.layers[-1][3] = ['output']
    return g


def main():
    a = [x for x in sys.argv[1:] if not x.startswith('--')]
    if len(a) != 3:
        raise SystemExit('usage: esrgan2ncnn.py MODEL.pth OUT.param OUT.bin [--fp32]')
    sd = load_pth(a[0])
    g = build(sd, half='--fp32' not in sys.argv)
    with open(a[1], 'w') as f:
        f.write(g.text())
    with open(a[2], 'wb') as f:
        f.write(g.bin)
    print(f'{a[0]}: {blocks_of(sd)} RRDB blocks, {sum(v.size for v in sd.values())} weights -> {a[1]}, {a[2]} ({len(g.bin)} bytes)')


if __name__ == '__main__':
    main()
