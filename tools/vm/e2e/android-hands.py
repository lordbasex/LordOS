#!/usr/bin/env python3
"""android-hands.py: end-to-end checks of Android apps on a LordOS test VM, through Hands (lordos-mcp).

Run inside the VM's own session, as the person, with Android turned on, at least one Android app installed and
Settings > AI > Hands on (the person's own switch and password; a test VM only):

    python3 -I android-hands.py <package> [--share] [--input off|ask]

Cases (QA of 2026-12-13, docs/HANDS.md "Android apps"):
  open      open_app by the package opens the app's own window (never the loading window as its answer)
  raise     open_app again answers the same window, at once (B11)
  close     close_window closes it; Android's composer logs "compositor closed toplevel" and no Wayland send
            error (B9: on the image's side a full socket made the composer deaf to close; this case tells it apart)
  off       with Android paused (after the close) or stopped, open_app answers the refusal android-off (B5)
  --input   (2026-12-25) what an agent's click, scroll, text and key in the app's window get at the level "Ask me":
            off: "Use Android apps" is off, each one answers android-not-allowed;
            ask: it is on, the person at the VM answers "Not now" to the first question, so that one is refused as
            [approval] and the next one as android-not-allowed
  --share   needs sudo: after Android's system services restart (its surfaceflinger is killed), lord-droid's state says
            shared=off lost within 90 s when the folder was shared (B3)

Prints "ok <case>" / "FAIL <case> <detail>" / "skip <case> <why>" and exits 1 when a case failed. No package, token or
password is printed. It never installs, removes or changes a setting."""
import json, os, re, subprocess, sys, time

PKG = next((a for a in sys.argv[1:] if not a.startswith('--')), '')
if not re.fullmatch(r'[A-Za-z][A-Za-z0-9_]*(\.[A-Za-z0-9_]+)+', PKG):
    sys.exit(__doc__)
SHARE = '--share' in sys.argv
INPUT = sys.argv[sys.argv.index('--input') + 1] if '--input' in sys.argv[:-1] else ''
UID = os.getuid()
STATE = '/run/lordos-android/%d/state' % UID
UNIT_CG = '/sys/fs/cgroup/system.slice/lordos-android-%d.service' % UID
# paused: Android's own cgroup frozen (android-freeze), or the whole unit (an earlier LordOS)
FREEZES = (UNIT_CG + '/android/cgroup.freeze', UNIT_CG + '/cgroup.freeze')
bad = 0

def say(kind, case, detail=''):
    global bad
    bad += kind == 'FAIL'
    print(('%s %s %s' % (kind, case, detail)).rstrip(), flush=True)

def state():
    try:
        return dict(l.split('=', 1) for l in open(STATE).read().splitlines() if '=' in l)
    except OSError:
        return {}

def frozen():
    for f in FREEZES:
        try:
            if open(f).read().strip() == '1':
                return True
        except OSError:
            pass
    return False

class Hands:
    def __init__(self):
        env = dict(os.environ)
        env.setdefault('XDG_RUNTIME_DIR', '/run/user/%d' % UID)
        env.setdefault('DBUS_SESSION_BUS_ADDRESS', 'unix:path=%s/bus' % env['XDG_RUNTIME_DIR'])
        self.p = subprocess.Popen(['lordos-mcp', '--mode', 'machine'], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, env=env, text=True)
        self.n = 0
        self.rpc('initialize', {'protocolVersion': '2024-11-05', 'capabilities': {}, 'clientInfo': {'name': 'android-e2e', 'version': '1'}})
        self.p.stdin.write(json.dumps({'jsonrpc': '2.0', 'method': 'notifications/initialized', 'params': {}}) + '\n')
        self.p.stdin.flush()

    def rpc(self, method, params):
        self.n += 1
        self.p.stdin.write(json.dumps({'jsonrpc': '2.0', 'id': self.n, 'method': method, 'params': params}) + '\n')
        self.p.stdin.flush()
        while True:
            line = self.p.stdout.readline()
            if not line:
                raise SystemExit('lordos-mcp closed')
            r = json.loads(line)
            if r.get('id') == self.n:
                return r

    def call(self, tool, **args):
        """(text, is_error) of one tool call; the person's own input pauses an agent: waited for, a few times"""
        for _ in range(8):
            res = self.rpc('tools/call', {'name': tool, 'arguments': args}).get('result', {})
            text = ' '.join(c.get('text', '') for c in res.get('content', []) if c.get('type') == 'text')
            if '[user-active]' not in text:
                return text, bool(res.get('isError'))
            time.sleep(3)
        return text, True

    def windows(self):
        text, err = self.call('windows_context')
        try:
            return json.loads(text).get('windows', [])
        except ValueError:
            return []

def logcat_since(mark):
    """Android's log lines of its composer since mark (a line count), through lord-droid as root; None without sudo"""
    try:
        out = subprocess.run(['sudo', '-n', 'timeout', '25', '/usr/lib/lordos/bin/lord-droid', 'shell', str(UID), 'logcat', '-d', '-t', '6000'],
                             capture_output=True, text=True, timeout=40).stdout
    except (OSError, subprocess.SubprocessError):
        return None
    lines = [l for l in out.splitlines() if 'hwcomposer' in l or 'wayland-hwc' in l]
    return lines[mark:] if mark is not None else lines

def of_app(w):
    return w.get('kind') == 'linux' and w.get('id', '').startswith('linux#')

h = Hands()
first, err = h.call('windows_context')
for _ in range(60):                                   # the person's "This session" on LordOS's prompt: waited for, 2 min
    if not (err and '[asking]' in first):
        break
    time.sleep(2)
    first, err = h.call('windows_context')
if err:
    sys.exit('Hands is not usable here: %s' % first[:160])
st = state()
if not st or frozen():
    say('skip', 'open', 'Android is stopped or paused: open the app once by hand (starting Android is the person\'s), then run this again')
    text, err = h.call('open_app', app=PKG, why='e2e: Android stopped or paused')
    say('ok' if err and '(android-off)' in text else 'FAIL', 'off', text[:160])
    sys.exit(1 if bad else 0)

before = {w['id'] for w in h.windows()}
mark = len(logcat_since(None) or [])
text, err = h.call('open_app', app=PKG, why='e2e: open an Android app')
new = []
for _ in range(40):
    new = [w for w in h.windows() if of_app(w) and w['id'] not in before]
    if new:
        break
    time.sleep(1)
try:
    ans = json.loads(text)
except ValueError:
    ans = {}
if err or not new:
    say('FAIL', 'open', text[:200])
    sys.exit(1)
# which of the new windows is the app's own: open_app again answers it (LordOS finds it by the window's app id; after
# Android restarted its services it brings other apps' windows back by itself, and those are new windows too)
time.sleep(3)
t0 = time.time()
text2, err2 = h.call('open_app', app=PKG, why='e2e: the same app again')
dt = time.time() - t0
try:
    again = json.loads(text2).get('window')
except ValueError:
    again = None
win = next((w for w in h.windows() if w['id'] == again and of_app(w)), None)
if err2 or not win:
    say('FAIL', 'open', 'no window of the app came: %s' % text2[:160])
    sys.exit(1)
# the first answer names the app's own window, or none yet (never the loading window, never another app's)
say('ok' if ans.get('window') in (win['id'], None) else 'FAIL', 'open', 'window %s, answered %s' % (win['id'], ans.get('window')))
say('ok' if dt < 5 else 'FAIL', 'raise', 'answered %s in %.1f s' % (again, dt))

if INPUT in ('off', 'ask'):
    b = win.get('bounds') or [win.get('x', 0), win.get('y', 0), win.get('w', 0), win.get('h', 0)]
    at = [int(b[0] + b[2] / 2), int(b[1] + b[3] / 2)]
    tries = [('left_click', {'coordinate': at}), ('scroll', {'coordinate': at, 'scroll_direction': 'down', 'scroll_amount': 2}), ('type', {'text': 'a'}), ('key', {'text': 'Return'})]
    for i, (action, args) in enumerate(tries):
        text, err = h.call('computer', action=action, why='e2e: input in an Android app', **args)
        want = '[approval]' if INPUT == 'ask' and i == 0 else '(android-not-allowed)'
        say('ok' if err and want in text else 'FAIL', 'input %s' % action, text[:160])

time.sleep(6)
text, err = h.call('close_window', window_id=win['id'], why='e2e: close the Android window')
gone = False
for _ in range(20):
    if win['id'] not in {w['id'] for w in h.windows()}:
        gone = True
        break
    time.sleep(1)
log = logcat_since(mark)
sent = None if log is None else any('compositor closed toplevel' in l for l in log)
broke = None if log is None else any('Error sending request' in l for l in log)
if gone and '"closed":true' in text.replace(' ', ''):
    say('ok', 'close', 'composer log: %s' % ('not read (no sudo)' if log is None else 'close seen' if sent else 'no close line'))
else:
    why = 'no sudo to read Android\'s log' if log is None else ('Android\'s composer lost its Wayland connection (Error sending request): the image\'s side' if broke
          else 'the composer never logged the close' if not sent else 'the composer took the close and the window stayed')
    say('FAIL', 'close', '%s; %s' % (text[:80], why))

for _ in range(60):
    if not state() or frozen():
        break
    time.sleep(2)
if not state() or frozen():
    text, err = h.call('open_app', app=PKG, why='e2e: Android paused or stopped')
    shown = [w for w in h.windows() if w.get('app') == 'androidstart']
    say('ok' if err and '(android-off)' in text and not shown else 'FAIL', 'off', '%s%s' % (text[:140], '; a loading window was left' if shown else ''))
else:
    say('skip', 'off', 'Android did not pause within 2 min (another Android window is open, or an app is allowed in the background)')

if SHARE:
    st = state()
    if not st:
        say('skip', 'share', 'Android is stopped')
    elif not st.get('shared', '').startswith('on'):
        say('skip', 'share', 'the folder is not shared now (shared=%s)' % st.get('shared', ''))
    else:
        subprocess.run(['sudo', '-n', 'systemctl', 'thaw', 'lordos-android-%d.service' % UID], capture_output=True)
        pids = subprocess.run(['pgrep', '-x', 'surfaceflinger'], capture_output=True, text=True).stdout.split()
        if not pids or subprocess.run(['sudo', '-n', 'kill', '-9', pids[0]], capture_output=True).returncode:
            say('skip', 'share', 'needs sudo and a running surfaceflinger')
        else:
            said = ''
            for _ in range(45):
                time.sleep(2)
                said = state().get('shared', '')
                if said == 'off lost':
                    break
            say('ok' if said == 'off lost' else 'FAIL', 'share', 'shared=%s after Android restarted its system services' % said)
sys.exit(1 if bad else 0)
