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
#   5. the Android app of case 1 again: still no place of its own (LordOS didn't save where it put it).
# Run from server/. Exit 77 when something it needs is missing, 1 on a failure.
cd "$(dirname "$0")/.." || exit 1
[ -x build/lord-server-test ] && [ -x build/droidplace-client ] || { echo "skipped: needs build/lord-server-test and build/droidplace-client"; exit 77; }
command -v node >/dev/null 2>&1 && command -v python3 >/dev/null 2>&1 || { echo "skipped: needs node and python3"; exit 77; }
D=$(mktemp -d "${TMPDIR:-/tmp}/lordos-droidplace.XXXXXX") || exit 1
chmod 700 "$D"
P=''
stop() { [ -n "$P" ] && { kill $P 2>/dev/null; sleep 0.3; kill -9 $P 2>/dev/null; }; [ -z "$DROIDPLACE_KEEP" ] && rm -rf "$D"; }
trap stop EXIT
node tests/droidplace_scene.mjs "$D/theme" >"$D/scene.log" 2>&1 || { echo "skipped: the scene needs node with esbuild (npm install)"; cat "$D/scene.log"; exit 77; }
mkdir -p "$D/home/.config/lordos"
# the display's key in a headless session: "LordOS|LORD-1" (outputs.c); y is from the display's top
cat >"$D/home/.config/lordos/settings.json" <<'JSON'
{"schema": 9, "desktopChosen": true, "language": "en", "welcomeShown": true,
 "windowPlaces": {
  "linux:waydroid.org.example.auto": {"d": "LordOS|LORD-1", "x": 0, "y": 28, "w": 1280, "h": 610, "max": false},
  "linux:waydroid.org.example.moved": {"d": "LordOS|LORD-1", "x": 100, "y": 100, "w": 700, "h": 450, "max": false, "person": true},
  "linux:org.example.plain": {"d": "LordOS|LORD-1", "x": 60, "y": 80, "w": 800, "h": 500, "max": false}
 }}
JSON
env -u WAYLAND_DISPLAY -u DISPLAY -u XAUTHORITY -u LORD_SESSIOND -u LORDOS_SESSIOND -u DBUS_SESSION_BUS_ADDRESS -u LORD_HEADLESS_DRAW \
    XDG_RUNTIME_DIR="$D" HOME="$D/home" LORD_GPU=0 LANG=en_US.UTF-8 \
    ./build/lord-server-test --headless 1280x720 --theme "$D/theme/theme.bundle.js" --timeout 90 --user "$(id -un)" >"$D/server.log" 2>&1 &
P=$!
python3 - "$D" <<'PY'
import os, re, subprocess, sys, time, json
d = sys.argv[1]
shell = os.path.join(d, 'home/.cache/lordos/shell.log')
def logs():
    out = ''
    for f in (shell, os.path.join(d, 'server.log')):
        try: out += open(f, errors='replace').read()
        except OSError: pass
    return out
t0 = time.time()
while time.time() - t0 < 60 and 'SCENE ready' not in logs(): time.sleep(0.2)
m = re.search(r'SCENE ready area=(-?\d+),(-?\d+),(\d+),(\d+)', logs())
if not m: print(logs()[-3000:]); print('FAIL: the scene never got ready'); sys.exit(1)
ax, ay, aw, ah = map(int, m.groups())
sock = next((f for f in os.listdir(d) if re.fullmatch(r'wayland-\d+', f)), None)
if not sock: print('FAIL: no Wayland socket'); sys.exit(1)
env = dict(os.environ, WAYLAND_DISPLAY=sock, XDG_RUNTIME_DIR=d)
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
if 'droidplace' in logs() and 'Segmentation' in logs(): fail('a crash in the log')
sys.exit(1 if bad else 0)
PY
R=$?
kill -0 $P 2>/dev/null || { echo "FAIL: lord-server died"; tail -20 "$D/server.log"; R=1; }
[ $R = 0 ] && echo "droid placement headless: ok" || grep -E "SCENE|rror" "$D/home/.cache/lordos/shell.log" "$D/server.log" 2>/dev/null | tail -30
exit $R
