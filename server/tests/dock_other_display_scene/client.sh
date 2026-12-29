#!/bin/sh
# client.sh RUNTIME — started by tests/app_scene_headless.sh dock_other_display_scene once the server is up: the real
# pointer and the real picture of the screen for driver.js, through build/lord-server-test's hooks (src/testhooks.h).
# driver.js asks with a line "APP-SCENE ask N COMMAND …" in the shell log; the answer goes to HOME/.answer-N.txt:
#   ptr X Y | btn B 1|0     as the hooks
#   keep X0 Y0 X1 Y1        remembers the picture of that box of the screen
#   shot N                  the screen as it is, pointer included, to HOME/shot-N.png
#   watch X Y MS            moves the pointer to X Y and looks at the screen for MS: "same" or "CHANGED" for the kept box,
#                           with how many pictures were taken and how many differed outside it (the slide was really seen)
exec python3 -I - "$1" <<'PY'
import os, re, socket, struct, sys, time, zlib
run = sys.argv[1]
home, log = os.path.join(run, 'home'), os.path.join(run, 'home/.cache/lordos/shell.log')
sock = os.path.join(run, 'lordos-test-hooks.sock')
if not os.path.exists(sock):
    sys.exit('no test hooks: SCENE_SERVER=build/lord-server-test SCENE_ARGS=--test-hooks')
s = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET)
s.settimeout(10)
s.connect(sock)
def hook(line):
    s.send(line.encode())
    return s.recv(4096).decode(errors='replace').strip('\0\n ')
def frame():
    a = hook('frame output')
    if not a.startswith('ok'):
        raise RuntimeError(a)
    with open(os.path.join(run, 'lordos-test-frame-output.ppm'), 'rb') as f:
        b = f.read()
    m = re.match(rb'P6\s+(\d+)\s+(\d+)\s+255\s', b)
    return int(m[1]), int(m[2]), b[m.end():]
def cut(f, box):
    w, _, px = f
    x0, y0, x1, y1 = box
    return b''.join(px[(y * w + x0) * 3:(y * w + x1) * 3] for y in range(y0, y1))
kept, done = None, set()
def answer(cmd):
    global kept
    if cmd[0] in ('ptr', 'btn'):
        return hook(' '.join(cmd))
    if cmd[0] == 'keep':
        box = tuple(int(v) for v in cmd[1:5])
        kept = (box, cut(frame(), box))
        return 'ok'
    if cmd[0] == 'shot':
        w, h, px = frame()
        chunk = lambda t, d: struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d))
        rows = b''.join(b'\0' + px[y * w * 3:(y + 1) * w * 3] for y in range(h))
        with open(os.path.join(home, 'shot-%d.png' % int(cmd[1])), 'wb') as f:
            f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(rows, 6)) + chunk(b'IEND', b''))
        return 'ok'
    if cmd[0] == 'watch':
        end, n, seen, worst = time.monotonic() + int(cmd[3]) / 1000, 0, set(), 0
        hook('ptr %s %s' % (cmd[1], cmd[2]))
        while time.monotonic() < end:
            f = frame()
            now = cut(f, kept[0])
            if now != kept[1]:
                worst = max(worst, sum(1 for i in range(0, len(now), 3) if now[i:i + 3] != kept[1][i:i + 3]))
            seen.add(hash(f[2]))
            n += 1
        return '%s pictures=%d different=%d pixels=%d' % ('CHANGED' if worst else 'same', n, len(seen), worst)
    return 'err'
while True:
    try:
        lines = open(log, 'rb').read().decode(errors='replace')
    except OSError:
        lines = ''
    for m in re.finditer(r'APP-SCENE ask (\d+) ([^\n]*)\n', lines):
        if m[1] in done:
            continue
        done.add(m[1])
        try:
            a = answer(m[2].split())
        except Exception as e:
            a = 'err %s' % e
        p = os.path.join(home, '.answer-%s.txt' % m[1])
        with open(p + '.part', 'w') as f:
            f.write(a)
        os.rename(p + '.part', p)
    time.sleep(0.02)
PY
