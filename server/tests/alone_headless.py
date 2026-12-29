#!/usr/bin/env python3
"""alone_headless.py — when a program with "the whole screen without asking" may go on with no chooser as far as the computer
goes (src/main.c portal_cast_alone): one display, not a mirror, nobody watching or driving from another place, no AI agent
connected. The function itself, in a headless build/lord-server-test with --test-hooks; "say" gives it each thing that needs
hardware or another computer. Run from server/ (tests/run_suites.sh). Exit 77 when something it needs is missing."""
import json, os, shutil, signal, socket, subprocess, sys, tempfile, time

HERE = os.path.dirname(os.path.abspath(__file__))
os.chdir(os.path.dirname(HERE))
THEME = '../themes/default/theme.bundle.js'
NEED = ('build/lord-server-test', THEME)
if not all(os.path.exists(p) for p in NEED):
    print('needs ' + ', '.join(NEED))
    sys.exit(77)

d = tempfile.mkdtemp(prefix='alone.')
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

    def alone(**said):
        """What portal_cast_alone answers with those things so, the rest as they should be."""
        now = dict({'screens': 1, 'mirror': 0, 'viewers': 0, 'holder': 0, 'agent-on': 0, 'agent-input': 0}, **{k.replace('_', '-'): v for k, v in said.items()})
        for k, v in now.items():
            hook(f'say {k} {v}')
        return hook('alone') == '1'

    check('one display, nobody else: yes', alone())
    check('two displays: no', not alone(screens=2))
    check('a mirror: no', not alone(mirror=1))
    check('somebody watching from another place: no', not alone(viewers=1))
    check('an app that shares the session: no', not alone(holder=1))
    check('an agent with the input: no', not alone(agent_input=1))
    check('an agent only connected, the person having pressed last: no', not alone(agent_on=1))
    check('all as it was: yes', alone())
    hook('ptr 2 400')
    hook('vbtn 0 1')
    hook('vbtn 0 0')
    check('a remote viewer pressed last: no', not alone())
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
    if os.environ.get('ALONE_DEBUG'):
        with open(d + '/server.log', errors='replace') as f:
            print(f.read()[-4000:])
    shutil.rmtree(d, ignore_errors=True)
print(f'{count} checks, {bad} failed')
sys.exit(1 if bad else 0)
