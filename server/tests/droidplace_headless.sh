#!/bin/sh
# droidplace_headless.sh — where a new Linux window opens and when its app learns its size (docs/WINDOWS.md, "Remembered
# places"), against a headless build/lord-server-test that nobody watches (nothing is painted: no LORD_HEADLESS_DRAW, no
# test hooks, no screen connection), the default theme, 1280x720. Each case runs build/droidplace-client
# (tests/droidplace_client.c), which maps one window with one buffer and then only answers, as an Android app's window
# from lord-droid's composer does:
#   1. an Android app (waydroid.*) with a place LordOS saved by itself (the whole work area): opens at its own 921x576;
#   2. an Android app with a place the person made (person: true, 700x450): gets 700x450, configured at once, though
#      nothing is painted (it used to wait for the next frame something else drew: 11 to 46 s in a QA session);
#   3. an ordinary Linux app with a remembered place (800x500): unchanged, it still reopens there, configured at once;
#   4. an ordinary Linux app with no place: keeps the size it asked for;
#   5. the Android app of case 1 again: still no place of its own (LordOS didn't save where it put it);
#   6. the app switcher open over two windows of an app with the theme's frame (its live cards are <Surface>s of the
#      frame's size): neither window is configured to another size, painted (LORD_HEADLESS_DRAW=1) or not.
#   7. an app that keeps a surface the size of the whole work area whatever it is asked (QA 2026-12-13, N-2: an Android
#      app at the size of Android's display), with the theme's frame: the window stays inside the work area, and the
#      size that fits is asked for a few times, not at every frame for ever.
#   8. ordinary Linux apps that keep a size of their own against a remembered 800x500: a dialog that keeps its size and a
#      terminal with size increments: asked once, the frame follows the size they keep, no configure after 2 s.
#   9. two Android apps opened while the count of open windows is the same: the second is cascaded, not on the first.
#  10. with case 7's frame, an app that answers the first size asked with its old buffer once and then takes it: asked
#      again at once, painted or not (unseen, the second ask waited for the next change something else made to the
#      tree, the clock's minute: case 7 then failed when a minute began 2 to 3.5 s after its window opened).
# Run from server/. Exit 77 when something it needs is missing, 1 on a failure.
cd "$(dirname "$0")/.." || exit 1
[ -x build/lord-server-test ] && [ -x build/droidplace-client ] || { echo "skipped: needs build/lord-server-test and build/droidplace-client"; exit 77; }
command -v node >/dev/null 2>&1 && command -v python3 >/dev/null 2>&1 || { echo "skipped: needs node and python3"; exit 77; }
D=$(mktemp -d "${TMPDIR:-/tmp}/lordos-droidplace.XXXXXX") || exit 1
chmod 700 "$D"
stop() { pkill -f "$D/theme/theme.bundle.js" 2>/dev/null; [ -z "$DROIDPLACE_KEEP" ] && rm -rf "$D"; }
trap stop EXIT
node tests/droidplace_scene.mjs "$D/theme" >"$D/scene.log" 2>&1 || { echo "skipped: the scene needs node with esbuild (npm install)"; cat "$D/scene.log"; exit 77; }
mkdir -p "$D/home/.config/lordos"
# the display's key in a headless session: "LordOS|LORD-1" (outputs.c); y is from the display's top
cat >"$D/home/.config/lordos/settings.json" <<'JSON'
{"schema": 9, "desktopChosen": true, "language": "en", "welcomeShown": true,
 "windowPlaces": {
  "linux:waydroid.org.example.auto": {"d": "LordOS|LORD-1", "x": 0, "y": 28, "w": 1280, "h": 610, "max": false},
  "linux:waydroid.org.example.moved": {"d": "LordOS|LORD-1", "x": 100, "y": 100, "w": 700, "h": 450, "max": false, "person": true},
  "linux:org.example.plain": {"d": "LordOS|LORD-1", "x": 60, "y": 80, "w": 800, "h": 500, "max": false},
  "linux:org.example.fixed": {"d": "LordOS|LORD-1", "x": 60, "y": 80, "w": 800, "h": 500, "max": false, "person": true},
  "linux:org.example.cells": {"d": "LordOS|LORD-1", "x": 60, "y": 80, "w": 800, "h": 500, "max": false, "person": true}
 }}
JSON
python3 - "$D" "$(id -un)" <<'PY'
import os, re, subprocess, sys, time, json, shutil
d0, user = sys.argv[1], sys.argv[2]
d = d0
servers = []
def start(sub, draw):
    # a session of its own (runtime folder and home): its windowPlaces are the ones the first one was given
    global d
    d = os.path.join(d0, sub); os.makedirs(os.path.join(d, 'home/.config/lordos'), mode=0o700)
    os.chmod(d, 0o700)
    shutil.copy(os.path.join(d0, 'home/.config/lordos/settings.json'), os.path.join(d, 'home/.config/lordos/settings.json'))
    env = {k: v for k, v in os.environ.items() if k not in ('WAYLAND_DISPLAY', 'DISPLAY', 'XAUTHORITY', 'LORD_SESSIOND', 'LORDOS_SESSIOND', 'DBUS_SESSION_BUS_ADDRESS', 'LORD_HEADLESS_DRAW')}
    env.update(XDG_RUNTIME_DIR=d, HOME=os.path.join(d, 'home'), LORD_GPU='0', LANG='en_US.UTF-8')
    if draw: env['LORD_HEADLESS_DRAW'] = '1'
    log = open(os.path.join(d, 'server.log'), 'w')
    servers.append(subprocess.Popen(['./build/lord-server-test', '--headless', '1280x720', '--theme', os.path.join(d0, 'theme/theme.bundle.js'),
        '--timeout', '90', '--user', user], env=env, stdout=log, stderr=subprocess.STDOUT))
def stop():
    for p in servers:
        if p.poll() is None: p.terminate()
        try: p.wait(3)
        except subprocess.TimeoutExpired: p.kill()
def logs():
    out = ''
    for f in (os.path.join(d, 'home/.cache/lordos/shell.log'), os.path.join(d, 'server.log')):
        try: out += open(f, errors='replace').read()
        except OSError: pass
    return out
def ready():
    t0 = time.time()
    while time.time() - t0 < 60 and 'SCENE ready' not in logs(): time.sleep(0.2)
    return re.search(r'SCENE ready area=(-?\d+),(-?\d+),(\d+),(\d+)', logs())
def socket_env():
    sock = next((f for f in os.listdir(d) if re.fullmatch(r'wayland-\d+', f)), None)
    return dict(os.environ, WAYLAND_DISPLAY=sock, XDG_RUNTIME_DIR=d) if sock else None
start('unseen', False)
t0 = time.time()
m = ready()
if not m: print(logs()[-3000:]); print('FAIL: the scene never got ready'); stop(); sys.exit(1)
ax, ay, aw, ah = map(int, m.groups())
env = socket_env()
if not env: print('FAIL: no Wayland socket'); stop(); sys.exit(1)
bad = 0
def fail(m):
    global bad; bad += 1; print('FAIL: ' + m)
def run(app, w, h):
    r = subprocess.run(['./build/droidplace-client', app, str(w), str(h), '2500'], env=env, capture_output=True, text=True, timeout=30)
    confs = [tuple(map(int, l.split()[1:])) for l in r.stdout.splitlines() if l.startswith('configure ')]
    time.sleep(0.3)
    rects = re.findall(r'SCENE win (\S+) app=%s t=\d+ rect=(-?\d+),(-?\d+),(\d+),(\d+)' % re.escape(app), logs())
    return confs, [tuple(map(int, x[1:])) for x in rects]
# the content's size of a configure is the frame's less the theme's frame; the default theme's Linux windows draw their
# own (no xdg-decoration asked): frame = content
def last_size(confs): return (confs[-1][1], confs[-1][2]) if confs else None
def came_by(confs, size, ms):
    return any((c[1], c[2]) == size and c[0] <= ms for c in confs)
LIMIT = 1500           # "at once": the bug was never until something else drew; generous under load

confs, rects = run('waydroid.org.example.auto', 921, 576)
if last_size(confs) != (921, 576): fail(f'1. the Android app with a place LordOS saved by itself must keep its 921x576: configures {confs}')
elif not rects or rects[-1][2:] != (921, 576): fail(f'1. its window 921x576: {rects}')
elif not (ax <= rects[-1][0] and rects[-1][0] + 921 <= ax + aw and ay <= rects[-1][1] and rects[-1][1] + 576 <= ay + ah): fail(f'1. inside the work area: {rects[-1]}')
else: print(f'ok: 1. an Android app\'s window opens at its own size, {rects[-1]}, not at the place LordOS saved by itself')

confs, rects = run('waydroid.org.example.moved', 921, 576)
if not came_by(confs, (700, 450), LIMIT): fail(f'2. the person\'s place 700x450 configured within {LIMIT} ms with nothing painted: {confs}')
elif not rects or rects[-1][2:] != (700, 450): fail(f'2. its window 700x450: {rects}')
else: print(f'ok: 2. the place the person gave an Android app: 700x450, configured {[c[0] for c in confs if (c[1], c[2]) == (700, 450)][0]} ms after its first buffer')

confs, rects = run('org.example.plain', 640, 400)
if not came_by(confs, (800, 500), LIMIT): fail(f'3. an ordinary Linux app\'s remembered 800x500 configured within {LIMIT} ms: {confs}')
elif not rects or rects[-1][2:] != (800, 500): fail(f'3. its window 800x500: {rects}')
else: print('ok: 3. an ordinary Linux app still reopens at its remembered place, configured at once')

confs, rects = run('org.example.fresh', 640, 400)
if last_size(confs) != (640, 400) or not rects or rects[-1][2:] != (640, 400): fail(f'4. an ordinary Linux app with no place keeps its 640x400: {confs} {rects}')
else: print('ok: 4. an ordinary Linux app with no place keeps the size it asked for')

time.sleep(1.2)                                    # windowmemory.js saves 800 ms after a change
try: places = json.load(open(os.path.join(d, 'home/.config/lordos/settings.json'))).get('windowPlaces', {})
except (OSError, ValueError): places = {}
a = places.get('linux:waydroid.org.example.auto')
if a and a.get('person') is True: fail(f'5. LordOS saved where it put an Android app\'s window as the person\'s: {a}')
confs, rects = run('waydroid.org.example.auto', 921, 576)
if last_size(confs) != (921, 576): fail(f'5. the Android app opened again keeps its own size: {confs}')
else: print('ok: 5. opened again, the Android app still gets its own size (nothing saved for it)')
if servers[-1].poll() is not None: fail('lord-server died')
stop()

# 6. the app switcher over two framed windows of one app, painted and not
for mode in ('drawn', 'unseen2'):
    start(mode, mode == 'drawn')
    if not ready(): fail(f'6 ({mode}): the scene never got ready'); stop(); continue
    env = socket_env()
    cl = [subprocess.Popen(['./build/droidplace-client', 'waydroid.org.example.switch', '600', '400', '6000', 'ssd'], env=env,
                           stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True) for _ in range(2)]
    outs = [c.communicate(timeout=30)[0] for c in cl]
    L = logs()
    if 'SCENE switcher open 2' not in L or 'SCENE switcher closed' not in L: fail(f'6 ({mode}): the switcher never opened over both windows'); stop(); continue
    sizes = [[tuple(map(int, l.split()[2:])) for l in o.splitlines() if l.startswith('configure ')] for o in outs]
    wrong = [x for c in sizes for x in c if x != (600, 400)]
    if wrong: fail(f'6 ({mode}): a window configured to another size while the switcher showed it: {sizes}')
    else: print(f'ok: 6. ({mode}) the app switcher\'s live cards never changed their windows\' size: every configure 600x400')
    if servers[-1].poll() is not None: fail('lord-server died')
    stop()

# 7. a surface the size of the work area that the app keeps, in a framed window, painted and not
for mode in ('drawn7', 'unseen7'):
    start(mode, mode == 'drawn7')
    m = ready()
    if not m: fail(f'7 ({mode}): the scene never got ready'); stop(); continue
    ax, ay, aw, ah = map(int, m.groups())
    env = socket_env()
    for app, extra in (('waydroid.org.example.whole', ['ssd', 'stubborn']), ('org.example.wholeplain', ['stubborn'])):
        r = subprocess.run(['./build/droidplace-client', app, str(aw), str(ah), '3500'] + extra, env=env, capture_output=True, text=True, timeout=30)
        confs = [tuple(map(int, l.split()[1:])) for l in r.stdout.splitlines() if l.startswith('configure ')]
        time.sleep(0.3)
        rects = [tuple(map(int, x)) for x in re.findall(r'SCENE win \S+ app=%s t=\d+ rect=(-?\d+),(-?\d+),(\d+),(\d+)' % re.escape(app), logs())]
        late = [c for c in confs if c[0] > 2000]
        if not rects: fail(f'7 ({mode}) {app}: no window'); continue
        x, y, w, h = rects[-1]
        if not (ax <= x and ay <= y and x + w <= ax + aw and y + h <= ay + ah): fail(f'7 ({mode}) {app}: its frame {rects[-1]} passes the work area {(ax, ay, aw, ah)}')
        elif len(confs) > 12 or late: fail(f'7 ({mode}) {app}: asked again and again for a size it refused: {len(confs)} configures, {len(late)} after 2 s: {confs[:6]} ... {confs[-3:]}')
        else: print(f'ok: 7. ({mode}) {app}: a surface the size of the work area stays inside it, frame {rects[-1]}, {len(confs)} configures, none after 2 s')
    # 10. refused once on the way to the size asked: asked again at once, then taken; no ask after 2 s
    app = 'waydroid.org.example.once'
    r = subprocess.run(['./build/droidplace-client', app, str(aw), str(ah), '3500', 'ssd', 'once'], env=env, capture_output=True, text=True, timeout=30)
    confs = [tuple(map(int, l.split()[1:])) for l in r.stdout.splitlines() if l.startswith('configure ')]
    other = [c for c in confs if (c[1], c[2]) != (aw, ah)]
    late = [c for c in confs if c[0] > 2000]
    if len(other) < 2 or (other[0][1], other[0][2]) != (other[1][1], other[1][2]): fail(f'10 ({mode}) {app}: the size it refused once must be asked again: {confs}')
    elif other[1][0] > LIMIT: fail(f'10 ({mode}) {app}: asked again {other[1][0]} ms after its first buffer, not at once (within {LIMIT} ms): {confs}')
    elif len(confs) > 4 or late: fail(f'10 ({mode}) {app}: asked again and again: {len(confs)} configures, {len(late)} after 2 s: {confs}')
    else: print(f'ok: 10. ({mode}) refused once, the size {other[1][1]}x{other[1][2]} asked again {other[1][0]} ms after its first buffer, {len(confs)} configures, none after 2 s')
    if servers[-1].poll() is not None: fail('lord-server died')
    stop()

# 8. ordinary Linux apps that keep a size of their own against a remembered place of 800x500: a dialog that keeps its size
#    (400x300 whatever it is asked) and a terminal with size increments (whole 9x17 cells: 792x493)
for mode in ('drawn8', 'unseen8'):
    start(mode, mode == 'drawn8')
    if not ready(): fail(f'8 ({mode}): the scene never got ready'); stop(); continue
    env = socket_env()
    for app, extra, want, what in (('org.example.fixed', ['stubborn'], (400, 300), 'a dialog that keeps its size'),
                                   ('org.example.cells', ['cells'], (792, 493), 'a terminal with size increments')):
        r = subprocess.run(['./build/droidplace-client', app, '400', '300', '3500'] + extra, env=env, capture_output=True, text=True, timeout=30)
        confs = [tuple(map(int, l.split()[1:])) for l in r.stdout.splitlines() if l.startswith('configure ')]
        time.sleep(0.3)
        rects = [tuple(map(int, x)) for x in re.findall(r'SCENE win \S+ app=%s t=\d+ rect=(-?\d+),(-?\d+),(\d+),(\d+)' % re.escape(app), logs())]
        late = [c for c in confs if c[0] > 2000]
        if not rects: fail(f'8 ({mode}) {app}: no window'); continue
        if not any((c[1], c[2]) == (800, 500) for c in confs): fail(f'8 ({mode}) {app}: never asked for its remembered 800x500: {confs}')
        elif rects[-1][2:] != want: fail(f'8 ({mode}) {app}: {what}: its frame must follow the size it keeps, {want}: {rects[-3:]} (configures {confs})')
        elif len(confs) > 4 or late: fail(f'8 ({mode}) {app}: asked again and again: {len(confs)} configures, {len(late)} after 2 s: {confs[:6]} ... {confs[-3:]}')
        else: print(f'ok: 8. ({mode}) {what}: asked for 800x500, keeps {want[0]}x{want[1]}, the frame follows it ({rects[-1]}), {len(confs)} configures, none after 2 s')
    if servers[-1].poll() is not None: fail('lord-server died')
    stop()

# 9. two Android apps opened while the count of open windows is the same (a window came and went in between, as an
#    Android app's loading window does): the second is not put exactly on the first (QA 2026-12-13, O-2)
start('cascade9', False)
if not ready(): fail('9: the scene never got ready'); stop()
else:
    env = socket_env()
    def bg(app, hold): return subprocess.Popen(['./build/droidplace-client', app, '921', '576', str(hold)], env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    # each step waits for the scene to say the count of windows it expects (no sleeps: under load the order would not
    # hold and the check would pass for nothing): passing 1, first 2, passing gone 1, second 2
    def counts(): return [int(x) for x in re.findall(r'SCENE count (\d+)', logs())]
    def wait_counts(want, secs=40):
        t1 = time.time()
        while time.time() - t1 < secs:
            if counts()[-len(want):] == want: return True
            time.sleep(0.1)
        return False
    base = len(counts())
    gone = bg('org.example.passing', 600000); ok9 = wait_counts([1])
    one = bg('waydroid.org.example.first', 600000); ok9 = ok9 and wait_counts([1, 2])
    gone.kill(); gone.communicate(); ok9 = ok9 and wait_counts([1, 2, 1])
    two = bg('waydroid.org.example.second', 600000); ok9 = ok9 and wait_counts([1, 2, 1, 2])
    time.sleep(0.5)
    seq = counts()[base:]
    two.kill(); two.communicate()
    L = logs()
    def last(app):
        r = re.findall(r'SCENE win \S+ app=%s t=\d+ rect=(-?\d+),(-?\d+),(\d+),(\d+)' % re.escape(app), L)
        return tuple(map(int, r[-1])) if r else None
    a, b = last('waydroid.org.example.first'), last('waydroid.org.example.second')
    one.kill(); one.communicate()
    if not ok9 or seq[-4:] != [1, 2, 1, 2]: fail(f'9: the windows did not open and close in the order the case needs (counts {seq})')
    elif not a or not b: fail(f'9: both windows must show: {a} {b}')
    elif abs(a[0] - b[0]) < 8 and abs(a[1] - b[1]) < 8: fail(f'9: the second Android window opened exactly on the first: {a} {b}')
    elif not (ax <= b[0] and ay <= b[1] and b[0] + b[2] <= ax + aw and b[1] + b[3] <= ay + ah): fail(f'9: the second window passes the work area: {b}')
    else: print(f'ok: 9. a second Android window opened with the same count of windows is cascaded: {a[:2]} then {b[:2]}')
    if servers[-1].poll() is not None: fail('lord-server died')
    stop()
sys.exit(1 if bad else 0)
PY
R=$?
[ $R = 0 ] && echo "droid placement headless: ok" || grep -E "SCENE|rror" "$D"/*/home/.cache/lordos/shell.log "$D"/*/server.log 2>/dev/null | tail -30
exit $R
