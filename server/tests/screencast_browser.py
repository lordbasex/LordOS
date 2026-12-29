#!/usr/bin/env python3
"""screencast_browser.py — how many times LordOS's chooser opens for one share of a real browser.

A real Google Chrome or Chromium against a headless build/lord-server-test, everything of its own in one private folder: the
runtime folder, home, browser profile, session bus (a dbus-daemon with no service files, so nothing can be started on
it), PipeWire and WirePlumber (the policy alone: no sound card, camera or Bluetooth), and no system bus. The
environment is built from nothing, so no variable of the session it is run from is inherited, and it stops when somebody
else owns org.freedesktop.portal.Desktop on its bus.

The page (http://localhost, this program's own server) calls getDisplayMedia; the clicks go in through the test hooks,
as a person's: in the browser's own dialog, then in LordOS's chooser. Every call to the ScreenCast portal is recorded from
the bus (busctl monitor) with its time, sender and options, beside what lord-server showed (the bundle of
screencast_browser_scene.mjs). For each case it prints the sequence and the number of choosers.

  python3 tests/screencast_browser.py [--browser PATH] [--out DIR] [--measure] [case ...]      (from server/)

Each case knows how many choosers it should open and fails otherwise (--measure: only says so). Opt-in (tests/run_suites.sh
does not run it: it needs a browser and takes minutes). Exit 77 when something is missing, 1 on a failure. Never against a live session."""
import argparse, http.server, json, os, shutil, signal, socket, subprocess, sys, tempfile, threading, time

HERE = os.path.dirname(os.path.abspath(__file__))
SERVER = os.path.dirname(HERE)
W, H = 1600, 900
PORTAL = 'org.freedesktop.portal.Desktop'
PAGE = b"""<!doctype html><title>Meeting</title><body style="font:20px sans-serif"><h1>Meeting</h1><video id=v autoplay muted width=480></video>
<script>
let stream = null; window.result = 'none';
async function share(opts) {
  window.result = 'asking';
  try { stream = await navigator.mediaDevices.getDisplayMedia(opts); v.srcObject = stream;
    const t = stream.getVideoTracks()[0]; t.onended = () => { window.result = 'ended'; };
    window.result = 'sharing ' + t.getSettings().displaySurface; }
  catch (e) { window.result = 'error ' + e.name; }
}
function stop() { if (stream) stream.getTracks().forEach((t) => t.stop()); stream = null; window.result = 'stopped'; }
</script>"""
BUS_CONF = """<!DOCTYPE busconfig PUBLIC "-//freedesktop//DTD D-Bus Bus Configuration 1.0//EN" "http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd">
<busconfig><type>session</type><listen>unix:path=%s</listen><auth>EXTERNAL</auth>
<policy context="default"><allow send_destination="*" eavesdrop="true"/><allow eavesdrop="true"/><allow own="*"/></policy></busconfig>"""
PW_CONF = """context.properties = { core.daemon = true  core.name = pipewire-0  support.dbus = false  log.level = 1 }
context.spa-libs = { support.* = support/libspa-support  videoconvert.* = videoconvert/libspa-videoconvert  audio.convert.* = audioconvert/libspa-audioconvert }
context.modules = [
 { name = libpipewire-module-protocol-native } { name = libpipewire-module-metadata } { name = libpipewire-module-access }
 { name = libpipewire-module-client-node } { name = libpipewire-module-client-device } { name = libpipewire-module-adapter }
 { name = libpipewire-module-link-factory } { name = libpipewire-module-session-manager } { name = libpipewire-module-spa-node-factory } ]
"""


class Missing(Exception):
    pass


class Bench:
    def __init__(self, browser, out):
        self.browser, self.out = browser, out
        self.procs, self.logs = [], []
        self.d = tempfile.mkdtemp(prefix='castb.', dir=os.environ.get('TMPDIR', '/tmp'))
        os.chmod(self.d, 0o700)
        self.cdp_id, self.replies = 0, {}
        self.t0 = time.time()

    def path(self, *p):
        return os.path.join(self.d, *p)

    def env(self, **more):
        e = {'PATH': '/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin', 'LANG': 'en_US.UTF-8', 'HOME': self.path('home'), 'XDG_RUNTIME_DIR': self.d,
             'USER': os.environ.get('USER', ''), 'LOGNAME': os.environ.get('USER', ''), 'DBUS_SESSION_BUS_ADDRESS': 'unix:path=' + self.path('bus'),
             'DBUS_SYSTEM_BUS_ADDRESS': 'unix:path=' + self.path('no-system-bus'), 'PIPEWIRE_RUNTIME_DIR': self.d,
             'PULSE_SERVER': 'unix:' + self.path('no-pulse'), 'ALSA_CONFIG_PATH': '/dev/null', 'TMPDIR': self.d}
        e.update(more)
        return e

    def spawn(self, name, argv, **kw):
        log = open(self.path(name + '.log'), 'wb')
        env = kw.pop('env', None) or self.env()
        p = subprocess.Popen(argv, env=env, stdin=subprocess.DEVNULL, stdout=kw.pop('stdout', log), stderr=log, start_new_session=True, **kw)
        self.procs.append((name, p))
        return p

    def wait(self, what, test, secs=20):
        end = time.time() + secs
        while time.time() < end:
            r = test()
            if r:
                return r
            time.sleep(0.05)
        raise RuntimeError('timed out: ' + what)

    def busctl(self, *a):
        return subprocess.run(['busctl', '--address=unix:path=' + self.path('bus'), *a], env=self.env(), capture_output=True, text=True, timeout=10).stdout

    def owner(self, name):
        """The pid that owns a name on the private bus, or 0."""
        r = self.busctl('--json=short', 'call', 'org.freedesktop.DBus', '/org/freedesktop/DBus', 'org.freedesktop.DBus', 'GetConnectionUnixProcessID', 's', name)
        return json.loads(r)['data'][0] if r.strip() else 0

    def start(self):
        for p in ('dbus-daemon', 'busctl', 'pipewire', 'wireplumber', 'node'):
            if not shutil.which(p):
                raise Missing(p)
        if not os.access(self.browser, os.X_OK):
            raise Missing(self.browser)
        for p in ('build/lord-server-test', 'build/lord-screencast'):
            if not os.access(os.path.join(SERVER, p), os.X_OK):
                raise Missing(p)
        os.makedirs(self.path('home/.config/lordos'))
        with open(self.path('home/.config/lordos/settings.json'), 'w') as f:
            json.dump({'schema': 9, 'desktopChosen': True, 'language': 'en', 'welcomeShown': True, 'mode': 'light'}, f)
        subprocess.run(['node', os.path.join(HERE, 'screencast_browser_scene.mjs'), self.path('theme')], check=True, stdout=subprocess.DEVNULL)
        with open(self.path('bus.conf'), 'w') as f:
            f.write(BUS_CONF % self.path('bus'))
        self.spawn('bus', ['dbus-daemon', '--config-file=' + self.path('bus.conf'), '--nofork', '--nopidfile'])
        self.wait('the private bus', lambda: os.path.exists(self.path('bus')))
        if self.owner(PORTAL):
            raise RuntimeError('somebody else owns ' + PORTAL + ' on the private bus')
        with open(self.path('pw.conf'), 'w') as f:
            f.write(PW_CONF)
        self.spawn('pipewire', ['pipewire', '-c', self.path('pw.conf')])
        self.wait('PipeWire', lambda: os.path.exists(self.path('pipewire-0')))
        os.mkdir(self.path('wp'))
        with open('/usr/share/wireplumber/wireplumber.conf') as f, open(self.path('wp/wireplumber.conf'), 'w') as g:
            g.write(f.read())
        os.mkdir(self.path('wp/wireplumber.conf.d'))
        with open(self.path('wp/wireplumber.conf.d/bench.conf'), 'w') as f:
            f.write('wireplumber.profiles = { bench = { inherits = [ policy, mixin.systemwide-session, mixin.stateless ] } }\n')
        self.spawn('wireplumber', ['wireplumber', '-p', 'bench'], env=self.env(WIREPLUMBER_CONFIG_DIR=self.path('wp')))
        self.monitor = open(self.path('monitor.json'), 'wb')
        self.spawn('monitor', ['busctl', '--address=unix:path=' + self.path('bus'), '--json=short', 'monitor'], stdout=self.monitor)
        srv = self.spawn('server', ['build/lord-server-test', '--headless', f'{W}x{H}', '--theme', self.path('theme/theme.bundle.js'), '--timeout', '900',
                                    '--user', self.env()['USER'], '--test-hooks'], cwd=SERVER, env=self.env(LORD_GPU='0', LORD_HEADLESS_DRAW='1'))
        self.wait('the desktop', lambda: 'SCENE ready' in self.shell_log(), 40)
        self.wait('the portal', lambda: self.owner(PORTAL))
        if self.owner(PORTAL) != srv.pid:
            raise RuntimeError(PORTAL + ' is not our lord-server\'s')
        self.hooks = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET)
        self.hooks.connect(self.path('lordos-test-hooks.sock'))
        self.hooks.settimeout(10)
        self.start_page()
        self.start_browser()

    def shell_log(self):
        t = ''
        for p in ('home/.cache/lordos/shell.log', 'server.log'):
            try:
                with open(self.path(p), errors='replace') as f:
                    t += f.read()
            except OSError:
                pass
        return t

    def start_page(self):
        class Page(http.server.BaseHTTPRequestHandler):
            def do_GET(self):
                self.send_response(200)
                self.send_header('Content-Type', 'text/html')
                self.end_headers()
                self.wfile.write(PAGE)

            def log_message(self, *a):
                pass
        self.http = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Page)
        threading.Thread(target=self.http.serve_forever, daemon=True).start()

    def start_browser(self):
        disp = sorted(f for f in os.listdir(self.d) if f.startswith('wayland-') and not f.endswith('.lock'))[0]
        r_in, self.cdp_w = os.pipe()
        self.cdp_r, w_out = os.pipe()
        # --remote-debugging-pipe reads fd 3 and writes fd 4 (a shell places them: a Popen has no dup2 of its own)
        self.chrome = self.spawn('browser', ['sh', '-c', f'exec 3<&{r_in} 4>&{w_out} "$@"', 'sh', self.browser, '--user-data-dir=' + self.path('profile'), '--no-first-run',
                                 '--no-default-browser-check', '--ozone-platform=wayland', '--disable-gpu', '--password-store=basic', '--mute-audio', '--disable-sync',
                                 '--disable-background-networking', '--disable-component-update', '--host-resolver-rules=MAP * ~NOTFOUND , EXCLUDE localhost',
                                 '--remote-debugging-pipe', f'http://localhost:{self.http.server_address[1]}/'], env=self.env(WAYLAND_DISPLAY=disp, XDG_SESSION_TYPE='wayland', XDG_CURRENT_DESKTOP='LordOS'), pass_fds=(r_in, w_out))
        os.close(r_in)
        os.close(w_out)
        threading.Thread(target=self.cdp_read, daemon=True).start()
        self.wait('the browser\'s page', self.attach, 40)
        self.cdp('Target.createTarget', url='data:text/html,<title>Another tab</title><h1>Another tab', background=True)     # to share a tab
        time.sleep(2)

    def cdp_read(self):
        buf = b''
        while True:
            b = os.read(self.cdp_r, 65536)
            if not b:
                return
            buf += b
            while b'\0' in buf:
                m, buf = buf.split(b'\0', 1)
                m = json.loads(m)
                if 'id' in m:
                    self.replies[m['id']] = m

    def cdp(self, method, session=None, **params):
        self.cdp_id += 1
        i, m = self.cdp_id, {'id': self.cdp_id, 'method': method, 'params': params}
        if session:
            m['sessionId'] = session
        os.write(self.cdp_w, json.dumps(m).encode() + b'\0')
        return self.wait(method, lambda: self.replies.pop(i, None)).get('result', {})

    def attach(self):
        for t in self.cdp('Target.getTargets').get('targetInfos', []):
            if t['type'] == 'page' and 'localhost' in t['url']:
                self.page = self.cdp('Target.attachToTarget', targetId=t['targetId'], flatten=True)['sessionId']
                return True
        return False

    def js(self, code):
        """In the page, as after a click of the person."""
        r = self.cdp('Runtime.evaluate', session=self.page, expression=code, userGesture=True, returnByValue=True)
        return r.get('result', {}).get('value')

    def hook(self, c):
        self.hooks.send(c.encode())
        return self.hooks.recv(64).decode()

    def click(self, x, y, button='btn'):
        self.hook(f'ptr {x} {y}')
        time.sleep(0.08)
        self.hook(button + ' 0 1')
        time.sleep(0.04)
        self.hook(button + ' 0 0')

    def viewer_click(self, x, y):
        """The same click by somebody who looks at the session from another place."""
        self.click(x, y, 'vbtn')

    def picture(self, name):
        from PIL import Image
        self.hook('frame output')
        p = os.path.join(self.out, name + '.png')
        Image.open(self.path('lordos-test-frame-output.ppm')).save(p)
        return p

    # ---- what happened, from the bus and from the shell ----

    def events(self, since=0.0):
        """The portal's calls and answers, and the chooser's comings and goings, in order: [(seconds, text, kind)]."""
        ev, calls = [], {}
        with open(self.path('monitor.json'), errors='replace') as f:
            for line in f:
                try:
                    m = json.loads(line)
                except ValueError:
                    continue
                at = m.get('timestamp-realtime', 0) / 1e6
                iface, mem = m.get('interface', ''), m.get('member', '')
                data = (m.get('payload') or {}).get('data') or []
                if m['type'] == 'method_call' and iface == 'org.freedesktop.portal.ScreenCast':
                    opts = {k: v.get('data') for k, v in (data[-1] if data and isinstance(data[-1], dict) else {}).items()}
                    calls[(m.get('sender'), opts.get('handle_token'))] = mem
                    ev.append((at, f"{m.get('sender')} {mem} {json.dumps(opts, sort_keys=True)}", mem))
                elif m['type'] == 'method_call' and iface == 'org.freedesktop.portal.Session' and mem == 'Close':
                    ev.append((at, f"{m.get('sender')} Session.Close {m.get('path', '').rsplit('/', 1)[-1]}", 'Close'))
                elif m['type'] == 'signal' and iface == 'org.freedesktop.portal.Session' and mem == 'Closed':
                    ev.append((at, f"-> Session.Closed {m.get('path', '').rsplit('/', 1)[-1]}", 'Closed'))
                elif m['type'] == 'signal' and iface == 'org.freedesktop.portal.Request' and mem == 'Response':
                    what = calls.get((m.get('destination'), m.get('path', '').rsplit('/', 1)[-1]), '')
                    if what == 'Start':
                        res = data[1] if len(data) > 1 else {}
                        ev.append((at, f"-> Response of Start: {data[0]}{' with a restore token' if 'restore_token' in res else ''}", 'Response'))
        for line in self.shell_log().splitlines():
            i = line.find('SCENE cast ')
            if i >= 0:
                _, _, ms, kind, rest = line[i:].split(' ', 4)
                if kind == 'portal-cast':
                    ev.append((int(ms) / 1e3, f'*** LordOS\'s chooser opens {rest}', 'chooser'))
                elif kind == 'portal-casts':
                    ev.append((int(ms) / 1e3, f'indicator {rest}', 'indicator'))
            i = line.find('SCENE answer ')
            if i >= 0:
                _, _, ms, rest = line[i:].split(' ', 3)
                ev.append((int(ms) / 1e3, f'the person answers {rest}', 'answer'))
        return sorted((e for e in ev if e[0] >= since), key=lambda e: e[0])

    def choosers(self, since):
        return sum(e[2] == 'chooser' for e in self.events(since))

    def chooser_up(self):
        k = [e[2] for e in self.events(self.t0) if e[2] in ('chooser', 'answer')]
        return bool(k) and k[-1] == 'chooser'

    def stop(self):
        for name, p in reversed(self.procs):
            if p.poll() is None:
                try:
                    os.killpg(p.pid, signal.SIGTERM)
                except ProcessLookupError:
                    pass
        end = time.time() + 3
        for name, p in self.procs:
            try:
                p.wait(max(0.1, end - time.time()))
            except subprocess.TimeoutExpired:
                os.killpg(p.pid, signal.SIGKILL)
                p.wait(5)
        for f in ('server.log', 'browser.log', 'monitor.json'):
            if os.path.exists(self.path(f)):
                shutil.copy(self.path(f), os.path.join(self.out, f))
        if os.path.basename(self.d).startswith('castb.'):
            shutil.rmtree(self.d, ignore_errors=True)


# ---- a person's steps: the places where this 1600×900 scene puts the browser's dialog and LordOS's chooser ----

DIALOG = {'tab': (661, 294), 'window': (843, 294), 'screen': (1028, 294), 'share': (1089, 815), 'cancel': (922, 815), 'different': (675, 815)}
IDLE_DENY = (760, 316)          # the idle permission Chrome asks for at its start: Don't allow
PILL, STOP = (1266, 34), (1510, 150)     # the capture indicator by the clock, and its Stop sharing


class Person:
    def __init__(self, b):
        self.b = b
        self.since = time.time()
        self.wrong = []             # steps where a chooser was missing, or one too many

    def dialog(self, what, wait=1.2):
        self.b.click(*DIALOG[what])
        time.sleep(wait)

    def chooser(self, answer, wait=1.5, card=0):
        """The person is asked here: answers 'share' (a source: the middle one, or card places after it) or 'cancel'."""
        if not self.b.chooser_up():
            self.wrong.append('no chooser where the person should choose')
            return
        self.answer(answer, wait, card)

    def shares(self):
        """Share in the browser's own dialog: what was chosen a moment ago, with no question more."""
        self.dialog('share', 2)
        if self.b.chooser_up():
            self.wrong.append('asked again after Share')
            self.answer('share')

    def answer(self, answer, wait=1.5, card=0):
        # a click on a picture shares it; Cancel is alone, in the middle. Fewer than three pictures here, so they are centred
        ask = [e for e in self.b.events(self.since) if e[2] == 'chooser'][-1][1]
        window = '"monitor":false' in ask                   # a window's card has a second line
        if answer == 'share':
            self.b.click(800 + 168 * card, 240)
        else:
            self.b.click(800, 364 if window else 344)
        time.sleep(wait)

    def ask(self, **video):
        """The page asks to share, as a call's Present button does; video: getDisplayMedia's hints."""
        self.since = time.time()
        self.b.js('void share(%s)' % json.dumps({'video': video or True, 'audio': True}))
        time.sleep(2)

    def end(self):
        """Back to an idle page: nothing shared, no dialog, no chooser."""
        self.b.js('stop()')
        self.b.cdp('Page.bringToFront', session=self.b.page)        # sharing a tab brings that tab forward
        if self.b.chooser_up():
            self.answer('cancel', 0.5)
        if self.b.js('result') == 'asking':
            self.b.hook('key 1 1')          # Esc closes the browser's dialog
            self.b.hook('key 1 0')
        time.sleep(0.5)


def case_screen(p):
    """Entire Screen tab, the screen, Share"""
    p.ask()
    p.dialog('screen')
    p.chooser('share')
    p.shares()
    return 'sharing monitor'


def case_window(p):
    """Window tab, a window, Share"""
    p.ask()
    p.dialog('window')
    p.chooser('share')
    p.shares()
    return 'sharing window'


def case_tab(p):
    """a browser tab, Share: never LordOS's business"""
    p.ask()
    p.b.click(700, 345)
    time.sleep(0.5)
    p.dialog('share', 2)
    return 'sharing browser'


def case_wander(p):
    """Window tab first, then Entire Screen, the screen, Share"""
    p.ask()
    p.dialog('window')
    p.chooser('cancel')
    p.dialog('screen')
    p.chooser('share')
    p.shares()
    return 'sharing monitor'


def case_hint_window(p):
    """the page prefers a window (displaySurface), the person wants the screen"""
    p.ask(displaySurface='window')
    p.chooser('cancel')
    p.dialog('screen')
    p.chooser('share')
    p.shares()
    return 'sharing monitor'


def case_hint_monitor(p):
    """the page prefers the screen (displaySurface)"""
    p.ask(displaySurface='monitor')
    p.chooser('share')
    p.shares()
    return 'sharing monitor'


def case_back(p):
    """Entire Screen picked, over to Window and picked, back to Entire Screen, Share"""
    p.ask()
    p.dialog('screen')
    p.chooser('share')
    p.dialog('window')
    p.chooser('share')
    p.dialog('screen')          # its preview is still running: nothing to ask
    p.shares()
    return 'sharing monitor'


def case_different(p):
    """Entire Screen picked, the dialog's own "Choose a different screen", Share"""
    p.ask()
    p.dialog('screen')
    p.chooser('share')
    p.dialog('different')
    p.chooser('share')
    p.shares()
    return 'sharing monitor'


def case_cancel(p):
    """Entire Screen, Cancel in LordOS's chooser, Cancel in the dialog"""
    p.ask()
    p.dialog('screen')
    p.chooser('cancel')         # Chrome goes back to its own tabs' list
    p.dialog('cancel')
    return 'error NotAllowedError'


def case_slow(p):
    """Entire Screen, 14 s before Share"""
    p.ask()
    p.dialog('screen')
    p.chooser('share')
    time.sleep(14)
    p.shares()
    return 'sharing monitor'


def case_late(p):
    """Entire Screen, 32 s before Share: the choice is forgotten (CSM_TOKEN_MS), so the person is asked again"""
    p.ask()
    p.dialog('screen')
    p.chooser('share')
    time.sleep(30.5)
    p.dialog('share', 2)
    p.chooser('share')
    return 'sharing monitor'


def case_viewer(p):
    """a remote viewer clicks a source, twice: refused, the chooser stays; the person at the computer picks"""
    p.ask()
    p.dialog('screen')
    p.b.viewer_click(800, 240)
    time.sleep(1)
    p.b.picture('viewer-refused')
    p.b.viewer_click(800, 240)
    time.sleep(1)
    if not p.b.chooser_up() or p.b.js('result') != 'asking':
        p.wrong.append('the viewer\'s click answered')
    p.chooser('share')
    p.shares()
    said = [ln.split('SCENE privacy ')[1] for ln in p.b.shell_log().splitlines() if 'SCENE privacy ' in ln][-3:]
    if said[:2] != ['portal.viewer portal.viewer true'] * 2 or said[2:] != ['true true true']:
        p.wrong.append(f'Privacy\'s value: {said}')
    return 'sharing monitor'


def case_stop(p):
    """Entire Screen, Stop sharing in LordOS's indicator, then Share: asked again"""
    p.ask()
    p.dialog('screen')
    p.chooser('share')
    p.b.click(*PILL)
    time.sleep(0.8)
    p.b.click(*STOP)
    time.sleep(1)
    p.dialog('share', 2)
    p.chooser('share')
    return 'sharing monitor'


def case_again(p):
    """shares the screen, stops, shares it again, stops, and asks a third time: the person is asked for each share"""
    p.ask()
    since = p.since
    for n in range(2):
        p.dialog('screen')
        p.chooser('share')
        p.shares()
        p.b.js('stop()')
        time.sleep(0.5)
        p.ask()
    p.dialog('screen')
    p.chooser('cancel')
    p.dialog('cancel')
    p.since = since
    return 'error NotAllowedError'


# the choosers each case may open: one for each question the person really is asked
CASES = {'screen': (case_screen, 1), 'window': (case_window, 1), 'tab': (case_tab, 0), 'wander': (case_wander, 2), 'hint-window': (case_hint_window, 2),
         'hint-monitor': (case_hint_monitor, 1), 'back': (case_back, 2), 'different': (case_different, 2), 'cancel': (case_cancel, 1), 'slow': (case_slow, 1),
         'again': (case_again, 3), 'stop': (case_stop, 2), 'late': (case_late, 2), 'viewer': (case_viewer, 1)}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--browser', default='/opt/google/chrome/chrome')
    ap.add_argument('--out')
    ap.add_argument('--measure', action='store_true', help='only print the sequences: a case with more choosers than it should is no failure')
    ap.add_argument('case', nargs='*', metavar='case', help=' '.join(CASES))
    a = ap.parse_args()
    out = a.out or tempfile.mkdtemp(prefix='castb-out.')
    os.makedirs(out, exist_ok=True)
    b, bad = Bench(a.browser, out), 0
    try:
        b.start()
        time.sleep(1)
        b.click(*IDLE_DENY)
        for name in a.case or CASES:
            fn, want = CASES[name]
            p = Person(b)
            result = fn(p)
            time.sleep(0.5)
            got, page = b.choosers(p.since), b.js('result')
            ok = got == want and page == result and not p.wrong
            print(f"\n== {name}: {fn.__doc__}")
            for at, text, _ in b.events(p.since):
                print(f'  {at - p.since:6.2f} s  {text}')
            print(f"{'ok' if ok else 'more' if a.measure else 'FAIL'}: {got} chooser{'' if got == 1 else 's'} (should be {want}); the page: {page}{'; ' + ', '.join(p.wrong) if p.wrong else ''}", flush=True)
            bad += not ok
            b.picture(name)
            p.end()
    except Missing as e:
        print(f'skipped: needs {e}')
        return 77
    finally:
        b.stop()
    print(f'\nscreencast browser: {"ok" if not bad else str(bad) + " case(s) open the chooser too often"} ({out})')
    return 1 if bad and not a.measure else 0


if __name__ == '__main__':
    sys.exit(main())
