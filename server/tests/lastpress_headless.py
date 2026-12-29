#!/usr/bin/env python3
"""lastpress_headless.py — whose window the person's last press went to (src/wl/wl.c wl_press_ms), which is what tells a
chooser the person opened themselves from one that a program brings up on its own (ui/portal.c press_of).

Two processes with a window each (tests/lastpress_client.c) on a headless build/lord-server-test with --test-hooks, in a
private runtime folder and home. A press or a key counts for the program it went to, and only for the last one. Going over
a window, a button or a finger let go, the focus coming, and what an agent or a remote viewer presses count for nobody. Run from server/
(tests/run_suites.sh). Exit 77 when something it needs is missing."""
import json, os, shutil, signal, socket, subprocess, sys, tempfile, time

HERE = os.path.dirname(os.path.abspath(__file__))
os.chdir(os.path.dirname(HERE))
THEME = '../themes/default/theme.bundle.js'
NEED = ('build/lord-server-test', 'build/lastpress-client', THEME)
if not all(os.path.exists(p) for p in NEED):
    print('needs ' + ', '.join(NEED))
    sys.exit(77)

d = tempfile.mkdtemp(prefix='lpress.')
env = {k: v for k, v in os.environ.items() if k not in ('WAYLAND_DISPLAY', 'DISPLAY', 'XAUTHORITY', 'LORD_SESSIOND', 'LORDOS_SESSIOND', 'DBUS_SESSION_BUS_ADDRESS', 'PIPEWIRE_REMOTE')}
env.update(XDG_RUNTIME_DIR=d, HOME=d + '/home', LORD_GPU='0', LORD_HEADLESS_DRAW='1', LANG='en_US.UTF-8')
procs, bad, count = [], 0, 0


def check(what, ok, detail=''):
    global bad, count
    count += 1
    bad += not ok
    print(('ok   ' if ok else 'FAIL ') + what + ('' if ok else f': {detail}'))


def hook(cmd):
    with socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET) as s:
        s.settimeout(20)               # a busy computer
        s.connect(d + '/lordos-test-hooks.sock')
        s.send(cmd.encode())
        r = s.recv(200).decode()
    if not r.startswith('ok'):
        raise RuntimeError(f'{cmd}: {r}')
    return r[3:]


def until(test, secs=20):
    end = time.time() + secs
    while time.time() < end:
        r = test()
        if r:
            return r
        time.sleep(0.05)
    return None


class Win:
    def __init__(self, name, w, h):
        self.log = f'{d}/{name}.log'
        with open(self.log, 'wb') as f:
            p = subprocess.Popen(['build/lastpress-client', name, str(w), str(h)], env=dict(env, WAYLAND_DISPLAY=display), stdout=f, stderr=f)
        procs.append(p)
        self.pid = p.pid
        if not until(lambda: 'mapped' in self.said()):
            raise RuntimeError(name + ' has no window')

    def said(self):
        with open(self.log) as f:
            return f.read().split()

    def has(self, what, before):
        return until(lambda: self.said().count(what) > before, 2)

    def press(self):
        return float(hook(f'press {self.pid}'))


def over(x, y, w):
    """Is that window the one under (x, y)?"""
    hook('ptr 2 2')
    time.sleep(0.1)
    n = w.said().count('in')
    hook(f'ptr {x} {y}')
    time.sleep(0.15)
    return w.said().count('in') > n


def find(w):
    for y in range(100, 720, 45):
        for x in range(100, 1240, 60):
            if over(x, y, w):
                return x, y
    raise RuntimeError('a window with nothing showing')


def click(w):
    n = w.said().count('press')
    hook('btn 0 1')
    hook('btn 0 0')
    return w.has('press', n)


def key(w):
    n = w.said().count('key')
    hook('key 30 1')
    hook('key 30 0')
    return w.has('key', n)


try:
    os.makedirs(d + '/home/.config/lordos')
    with open(d + '/home/.config/lordos/settings.json', 'w') as f:
        json.dump({'schema': 9, 'desktopChosen': True, 'language': 'en', 'welcomeShown': True}, f)
    with open(d + '/server.log', 'wb') as f:
        srv = subprocess.Popen(['build/lord-server-test', '--headless', '1280x800', '--theme', THEME, '--timeout', '120', '--user', os.environ.get('USER') or str(os.getuid()), '--test-hooks'], env=env, stdout=f, stderr=f)
    procs.append(srv)
    display = until(lambda: next((n for n in sorted(os.listdir(d)) if n.startswith('wayland-') and not n.endswith('.lock')), None))
    if not display or not until(lambda: os.path.exists(d + '/lordos-test-hooks.sock')):
        raise RuntimeError('lord-server did not start')
    time.sleep(2.5)                         # the theme is up
    hook('touch 0 0 0')                     # a touchscreen, before they look for one
    a = Win('a', 760, 160)                  # one wide and one tall: each shows where the other isn't
    time.sleep(0.6)
    b = Win('b', 160, 560)
    time.sleep(0.6)

    pa = find(a)                            # b is above: where only a shows
    check('going over a window is no press of its program', a.press() == 0, a.press())
    t0 = time.monotonic() * 1e3
    reached = click(a)
    ta = a.press()
    check('a press in a window is its program\'s, at that moment', reached and t0 <= ta <= time.monotonic() * 1e3, (reached, t0, ta))
    check('and not another\'s', b.press() == 0, b.press())
    n = a.said().count('release')
    hook('btn 0 1')
    t1 = a.press()
    time.sleep(0.1)
    hook('btn 0 0')
    check('letting the button go is no press', a.has('release', n) and a.press() == t1, (t1, a.press()))

    pb = find(b)                            # a is above now: where only b shows
    check('going from one to the other changes nothing', a.press() == t1 and b.press() == 0, (a.press(), b.press()))
    f = b.said().count('focus')
    hook('agent 1')
    reached = click(b)
    hook('agent 0')
    check('an agent\'s press reaches the window and is nobody\'s press', reached and b.press() == 0 and a.press() == t1, (reached, a.press(), b.press()))
    check('the focus it brings is no press either', b.has('focus', f - 1) and b.press() == 0, b.press())
    reached = click(b)
    tb = b.press()
    check('the person\'s, there: its program\'s, and no longer the other\'s', reached and tb > t1 and a.press() == 0, (reached, tb, a.press()))
    hook('agent 1')
    reached = key(b)
    hook('agent 0')
    check('an agent\'s key is no press', reached and b.press() == tb, (reached, tb, b.press()))
    check('the person\'s key is', key(b) and b.press() > tb, (tb, b.press()))
    tb = b.press()
    n = b.said().count('press')
    hook('vbtn 0 1')
    hook('vbtn 0 0')
    check('a remote viewer\'s press reaches the window and is no press of the person\'s', b.has('press', n) and b.press() == tb, (tb, b.press()))
    n = b.said().count('touch')
    hook(f'touch {pb[0]} {pb[1]} 1')
    reached, held = b.has('touch', n), b.press()
    hook(f'touch {pb[0]} {pb[1]} 0')
    check('nor a finger while the last press is the viewer\'s', reached and held == tb, (reached, tb, held))
    check('the person\'s again is', click(b) and b.press() > tb, (tb, b.press()))
    tb = b.press()
    hook('agent 1')
    n = b.said().count('touch')
    hook(f'touch {pb[0]} {pb[1]} 1')
    reached = b.has('touch', n)
    hook(f'touch {pb[0]} {pb[1]} 0')
    hook('agent 0')
    check('an agent\'s finger is no press', reached and b.press() == tb, (reached, tb, b.press()))
    n = b.said().count('touch')
    hook(f'touch {pb[0]} {pb[1]} 1')
    reached, tt = b.has('touch', n), b.press()
    hook(f'touch {pb[0]} {pb[1]} 0')
    check('a finger down is', reached and tt > tb and b.has('lift', 0) and b.press() == tt, (reached, tb, tt, b.press()))
    check('no process: no press', float(hook('press 1')) == 0)
    check('lord-server is still there', srv.poll() is None)
finally:
    for p in reversed(procs):
        if p.poll() is None:
            p.send_signal(signal.SIGTERM)
    for p in procs:
        try:
            p.wait(5)
        except subprocess.TimeoutExpired:
            p.kill()
            p.wait()
    if os.environ.get('LASTPRESS_DEBUG'):
        with open(d + '/server.log', errors='replace') as f:
            print(f.read()[-4000:])
    shutil.rmtree(d, ignore_errors=True)
print(f'{count} checks, {bad} failed')
sys.exit(1 if bad else 0)
