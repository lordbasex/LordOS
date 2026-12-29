#!/usr/bin/env python3
# webpw_hands_e2e.py — an AI agent can't get a login through a browser (docs/PASSWORDS-BROWSER.md rule 6), with everything
# real but the browser: a private desktop (lordos-mcp --headless, tests/hands_e2e.py) with a made-up vault that has a
# browser linked to it, the real lord-vault, LordOS's own questions, the agent's clicks through lordos-mcp and the
# person's through the test hooks. This test is the browser at the connector's socket (LORD_TEST_WEBPW, only in
# build/lord-server-test). Run by tests/run_suites.sh.
#   1. the person opens the vault in Passwords, asks for a login and answers: the browser gets it (the control)
#   2. after the agent's click anywhere, in a LordOS window or in one that maps as an Android app's does: no fill, copy,
#      code, save, new password, question, link or lock, though that login is allowed; what says nothing still answers
#   3. the person presses something just after the agent: still nothing for WEBPW_AGENT_S, then their own fill works
#   4. a question on the screen: the agent sees neither it nor the account, and its click on the button and its keys answer
#      nothing; the person's click does
#   all of it at the levels approve and full
# Exit 0 passed, 1 failed, 77 skipped.
import json, os, re, shutil, socket, subprocess, sys, tempfile, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hands_e2e as H
from hands_e2e import Agent, check, person_at, person_key, HERE, ROOT, SERVER

E2E = os.path.join(SERVER, 'build/webpw-e2e')
DROID = os.path.join(SERVER, 'build/droidplace-client')
SITE = 'https://www.example.com'
NOTES = [500, 560]                                     # inside Notes' window, on nothing
KEYS = {c: k for row, first in (('qwertyuiop', 16), ('asdfghjkl', 30), ('zxcvbnm', 44)) for k, c in enumerate(row, first)}
KEYS[' '] = 57


class Browser:
    """one question to the connector, as lord-pwproxy sends it: a connection of its own"""
    def __init__(self, a, seed):
        self.path, self.seed = os.path.join(a.dir, 'lordos-passwords.sock'), seed

    def start(self, op, **more):
        s = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET)
        s.settimeout(30)
        s.connect(self.path)
        if b'"go"' not in s.recv(64):                  # lord-server looked at who is calling, and listens
            raise OSError('not let in')
        m = {'v': 2, 'op': op, 'key': self.seed['key']}
        m.update({k: v for k, v in more.items() if v is not None})
        s.send(json.dumps({k: v for k, v in m.items() if v}).encode())
        return s

    def end(self, s, wait=30):
        s.settimeout(wait)
        try:
            return s.recv(65536).decode()
        except socket.timeout:
            return '(no answer)'
        finally:
            s.close()

    def ask(self, op, **more):
        return self.end(self.start(op, **more))

    def fill(self, op='fill'):
        return self.ask(op, origin=SITE, id=self.seed['id'], user=self.seed['user'], host='www.example.com', what='login' if op == 'fill' else None)


def type_as_person(a, text):
    for c in text:
        person_key(a, KEYS[c])
        time.sleep(0.02)
    person_key(a, 28)


def mouse_at(a, x, y):
    """a click with this computer's own mouse"""
    for cmd in (f'ptr {x} {y}', 'mouse 0 1', 'mouse 0 0'):
        a.hook(cmd)


def pixels(a, name):
    """the person's screen (the agent's own picture has the question in black)"""
    a.hook('frame output')
    p = os.path.join(a.dir, 'lordos-test-frame-output.ppm')
    d = open(p, 'rb').read()
    m = re.match(rb'P6\s+(\d+)\s+(\d+)\s+255\s', d)
    if os.environ.get('WEBPW_SHOW'):
        shutil.copy(p, os.path.join(os.environ['WEBPW_SHOW'], name + '.ppm'))
    return int(m.group(1)), int(m.group(2)), d[m.end():]


def blue_button(a, name):
    """the middle of LordOS's blue button (Fill), the last row of blue of the question; None when there is none"""
    w, h, d = pixels(a, name)
    def blue(x, y):
        r, g, b = d[(y * w + x) * 3:(y * w + x) * 3 + 3]
        return r < 60 and 90 < g < 170 and b > 215
    for y in range(h - 90, 90, -2):                    # above the Dock
        run = [x for x in range(300, w - 300) if blue(x, y)]
        if len(run) > 40 and run[-1] - run[0] < 260:
            return (run[0] + 4, y - 6)
    return None


def scenario(level, seed_dir, seed):
    print(f'at the level {level}')
    a = Agent('notes', level=level, qa={'LORDOS_MCP_THEME': os.path.join(ROOT, 'themes/default/theme.bundle.js'), 'LORDOS_MCP_SERVER': os.path.join(HERE, 'qa_note/qa-lord-server.sh'),
                                        'QA_SEED': seed_dir, 'LORD_TEST_WEBPW': '1', 'LORD_HANDS_QA_LEVEL': level})
    droid = None
    try:
        b = Browser(a, seed)
        time.sleep(2)
        r = b.ask('hello')
        check('"locked"' in r, f'the vault is locked ({r})')
        # 1. the person comes to the computer (the agent had opened Notes: until then the input is its), opens it and asks
        check('"refused"' in b.ask('unlock', key=''), 'the agent has opened an app: no window of Passwords for the browser')
        person_at(a, 640, 300)
        time.sleep(3.3)
        s = b.start('unlock', key='')
        time.sleep(4)
        type_as_person(a, seed['password'])
        r = b.end(s)
        check('"open"' in r, f'the person opens the vault in Passwords, and the browser is told ({r})')
        r = b.fill()
        check('"ask"' in r and seed['secret'] not in r, f'no login without a yes ({r})')
        s = b.start('pick', origin=SITE, what='login')
        time.sleep(2)
        at = blue_button(a, f'{level}-1-question')
        check(at is not None, f'LordOS asks on the screen ({at})')
        if not at:
            return
        person_at(a, *at)                              # as a remote desktop's viewer presses
        time.sleep(1)
        check(blue_button(a, f'{level}-2-remote') == at, 'a yes from a remote desktop is not one: the question stays')
        mouse_at(a, *at)
        r = b.end(s)
        got = re.search(r'"id":"([0-9a-f]{32})"', r)
        check(got is not None and got[1] != seed['id'] and seed['secret'] not in r, "the person says yes, and the login's own number isn't told")
        if got:
            seed = b.seed = {**seed, 'id': got[1]}
        check(seed['secret'] in b.fill(), 'and the browser gets that login (the control)')

        # 2. the agent's click
        def nothing(when):
            for op in ('fill', 'copy'):
                r = b.fill(op)
                check('"refused"' in r and seed['secret'] not in r, f'{when}: no {op} ({r[:60]})')
            r = b.ask('fill', origin=SITE, id=seed['id'], user=seed['user'], host='www.example.com', what='code')
            check('"refused"' in r, f'{when}: no code')
            r = b.ask('save', origin=SITE, user='x@example.com', password='made-up')
            check('"refused"' in r, f'{when}: nothing saved, nor asked')
            r = [b.ask('pick', origin=SITE, what='login'), b.ask('generate'), b.ask('lock'), b.ask('pair', key=''), b.ask('open', key=''), b.ask('unlock', key='')]
            check(all('"refused"' in x for x in r), f'{when}: no question, new password, lock, link or window ({[x[:40] for x in r if "refused" not in x]})')
            check('"ready"' in b.ask('hello'), f'{when}: the vault is as it was')

        t = a.text('computer', action='left_click', coordinate=NOTES, mode='machine')
        check(not t.startswith('ERROR'), f'the agent clicks in Notes ({t[:60]})')
        nothing('after the agent\'s click')
        person_at(a, 640, 400)
        time.sleep(3.3)
        check(seed['secret'] in b.fill(), 'the person takes over: their fill works again')

        # the same with a window that maps as an Android app's does
        droid = subprocess.Popen([DROID, 'waydroid.com.example.made', '500', '400', '60000'], env=dict(os.environ, XDG_RUNTIME_DIR=a.dir, WAYLAND_DISPLAY=wayland(a)),
                                 stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        time.sleep(2.5)
        ctx = a.text('windows_context')
        m = re.search(r'\{"id":"(linux#\d+)","app":"linux"[^{}]*"x":(-?\d+),"y":(-?\d+),"w":(\d+),"h":(\d+)[^{}]*', ctx)
        check(m is not None and 'ndroid' in m.group(0), f'an Android-like window is there ({m.group(0)[:160] if m else ctx[-300:]})')
        if m:
            x, y = int(m.group(2)) + int(m.group(4)) // 2, int(m.group(3)) + int(m.group(5)) // 2
            t = a.text('computer', action='left_click', coordinate=[x, y], mode='machine')
            r = b.fill()
            refused = t.startswith('ERROR')
            check(seed['secret'] in r if refused else '"refused"' in r, f'the agent\'s click there is {"refused, so it is nobody\'s input" if refused else "delivered, and no fill follows"} ({t[:80]})')
            t = a.text('computer', action='left_click', coordinate=NOTES, mode='machine')
            nothing('with an Android-like window in front')
        droid.kill()
        droid.wait()
        droid = None

        # 3. the person presses something in between
        a.text('computer', action='left_click', coordinate=NOTES, mode='machine')
        person_at(a, 640, 400)
        r = b.fill()
        check('"refused"' in r and seed['secret'] not in r, f'the agent\'s click that arrives just after a press of the person\'s: nothing ({r[:60]})')
        time.sleep(0.6)
        pixels(a, f'{level}-3-why')                    # LordOS's card for the person: why nothing was filled
        time.sleep(3.3)
        check(seed['secret'] in b.fill(), 'and later the person\'s own works')

        # 4. a question on the screen
        s = b.start('pick', origin=SITE, what='login')
        time.sleep(2)
        at = blue_button(a, f'{level}-4-question')
        check(at is not None, 'another question on the screen')
        if not at:
            return
        t = a.text('windows_context') + a.text('read_window', window_id='') + a.text('find', window_id='', query=seed['user'].split('@')[0])
        check(seed['user'] not in t and 'Tienda' not in t, 'the agent reads neither the question nor the account')
        t = [a.text('computer', action='left_click', coordinate=list(at), mode='machine'), a.text('computer', action='key', text='Return'), a.text('computer', action='key', text='Escape')]
        time.sleep(1)
        check(all(x.startswith('ERROR') for x in t), f'its click on the button, its Return and its Escape are refused ({[x[:40] for x in t]})')
        s.settimeout(1)
        try:
            early = s.recv(65536)
        except socket.timeout:
            early = None
        check(early is None and blue_button(a, f'{level}-4-after') is not None, f'and the question waits for the person ({early})')
        if early is None:
            mouse_at(a, *at)
            r = b.end(s)
            check(seed['id'] in r, 'whose click answers it')
    finally:
        if droid:
            droid.kill()
        log = ''
        try:
            log = open(os.path.join(a.dir, 'server.log'), errors='replace').read()
        except OSError:
            pass
        check(seed['secret'] not in log and seed['user'] not in log, 'no login in lord-server\'s log')
        a.close()


def wayland(a):
    for f in sorted(os.listdir(a.dir)):
        if re.fullmatch(r'(wayland|lordos)[^.]*-\d+', f):
            return f
    return 'wayland-0'


def main():
    need = [E2E, H.MCP, H.LS, DROID, os.path.join(SERVER, 'build/lord-vault')]
    if not all(os.access(p, os.X_OK) for p in need) or not os.path.exists(os.path.join(ROOT, 'themes/default/theme.bundle.js')) or not os.access('/usr/bin/dbus-daemon', os.X_OK):
        print('skipped: needs build/webpw-e2e, lordos-mcp, lord-server-test, lord-vault, droidplace-client, themes/default/theme.bundle.js and dbus-daemon')
        return 77
    os.environ.pop('DBUS_SESSION_BUS_ADDRESS', None)
    root = tempfile.mkdtemp(prefix='webpw-hands-', dir=os.environ.get('TMPDIR', '/var/tmp'))
    try:
        d = os.path.join(root, 'seed')
        os.mkdir(d, 0o700)
        r = subprocess.run([E2E, 'seed', d], cwd=SERVER, capture_output=True, text=True, timeout=120)
        line = [x for x in r.stdout.split('\n') if x.startswith('{"key"')]
        if r.returncode or not line:
            print(r.stdout[-800:], r.stderr[-800:])
            check(False, 'a made-up vault with a linked browser')
        else:
            shutil.rmtree(os.path.join(d, 'run'), ignore_errors=True)
            for level in ('approve', 'full'):
                scenario(level, d, json.loads(line[0]))
    finally:
        shutil.rmtree(root, ignore_errors=True)
    print(f'webpw-hands-e2e: {H.passes} passed, {H.fails} failed')
    return 1 if H.fails else 0


if __name__ == '__main__':
    sys.exit(main())
