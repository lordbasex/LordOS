#!/bin/sh
# watchdog_repaint_headless.sh — the desktop goes on drawing after the watchdog stopped a JavaScript task, against a
# headless build/lord-server-test with --test-hooks, on the CPU path, in a private runtime folder and home.
#
# 2026-12-06 (VM 146, a memory stall): the main loop stalled for more than 10 s, the watchdog stopped the JavaScript
# task that was running, the loop answered again, and the shell never repainted until the session restarted (the clock
# stood still). QuickJS's "interrupted" can't be caught, and React's scheduler kept "a task is running" for good. Here
# a small shell (tests/watchdog_repaint_scene.mjs) starts a task that never ends in five places, one after the other: a
# timer outside React, a render, the commit's mutations, a layout effect and a passive effect. With the watchdog's
# limits shortened (LORD_WDOG_STALL_MS, LORD_WDOG_JS_MS, LORD_WDOG_GRACE_MS) each is stopped within ~1.5 s; after each
# the clock must count on (its commits in the log) and the screen must be repainted (the test hooks' "painted"), and
# the shell must say how it put React back in order. Never against a live session. Run from server/
# (tests/run_suites.sh does). Exit 77 when something it needs is missing (node with esbuild: npm install; python3;
# build/lord-server-test), 1 on a failure. WDOG_DEBUG=1 shows the logs.
cd "$(dirname "$0")/.." || exit 1
[ -x build/lord-server-test ] || { echo "needs build/lord-server-test"; exit 77; }
command -v python3 >/dev/null 2>&1 || { echo "skipped: needs python3"; exit 77; }
command -v node >/dev/null 2>&1 || { echo "skipped: needs node"; exit 77; }
P='' D=''
stop() { [ -n "$P" ] && { kill $P 2>/dev/null; sleep 0.3; kill -9 $P 2>/dev/null; }; [ -n "$D" ] && rm -rf "$D"; P='' D=''; }
trap stop EXIT
D=$(mktemp -d "${TMPDIR:-/tmp}/lwd.XXXXXX") || exit 1
chmod 700 "$D"
if ! node tests/watchdog_repaint_scene.mjs "$D/theme" >"$D/scene.log" 2>&1; then
    echo "skipped: the scene needs node with esbuild (npm install)"; cat "$D/scene.log"; exit 77
fi
mkdir -p "$D/home/.config/lordos"
printf '{"schema": 9, "desktopChosen": true, "language": "en", "welcomeShown": true}\n' >"$D/home/.config/lordos/settings.json"
env -u WAYLAND_DISPLAY -u DISPLAY -u XAUTHORITY -u LORD_SESSIOND -u LORDOS_SESSIOND -u DBUS_SESSION_BUS_ADDRESS \
    XDG_RUNTIME_DIR="$D" HOME="$D/home" LORD_GPU=0 LORD_HEADLESS_DRAW=1 LANG=en_US.UTF-8 \
    LORD_WDOG_STALL_MS=300 LORD_WDOG_JS_MS=800 LORD_WDOG_GRACE_MS=1000 \
    ./build/lord-server-test --headless 640x480 --theme "$D/theme/theme.bundle.js" --timeout 60 --user "$(id -un)" --test-hooks >"$D/server.log" 2>&1 &
P=$!
python3 - "$D" "$P" <<'EOF'
import os, re, socket, sys, time
d, pid = sys.argv[1], int(sys.argv[2])
def logs():
    out = ''
    for f in ('home/.cache/lordos/shell.log', 'home/.cache/lordos/compositor.log', 'server.log'):
        try:
            with open(os.path.join(d, f), errors='replace') as fh: out += fh.read()
        except OSError: pass
    return out
def wait(pred, secs):
    end = time.time() + secs
    while time.time() < end:
        if pred(logs()): return True
        if not alive(): return False
        time.sleep(0.1)
    return False
def alive():
    try: os.kill(pid, 0); return True
    except OSError: return False
bad = 0
def check(ok, what):
    global bad
    print(('ok   ' if ok else 'FAIL ') + what)
    if not ok: bad += 1
if not wait(lambda l: 'SCENE clock 5' in l, 30):
    print('FAIL the scene never started'); print(logs()[-3000:]); sys.exit(1)
s = None
for _ in range(50):
    try:
        s = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET); s.connect(os.path.join(d, 'lordos-test-hooks.sock')); break
    except OSError: s = None; time.sleep(0.1)
if not s: print('FAIL no test hooks socket'); sys.exit(1)
s.settimeout(10)
def painted():
    s.send(b'painted'); r = s.recv(64).decode()
    return int(r.split()[1]) if r.startswith('ok ') else -1
stopped = lambda l: l.count('the JavaScript task stopped')
clocks = lambda l: [int(x) for x in re.findall(r'SCENE clock (\d+)', l)]
for i, where in enumerate(['timer', 'render', 'mutation', 'layout', 'passive']):
    if not wait(lambda l: f'SCENE arm {where}' in l, 15):
        check(False, f'{where}: never armed'); break
    if not wait(lambda l: stopped(l) >= i + 1, 10):
        check(False, f'{where}: the watchdog did not stop the task'); break
    n0 = len(clocks(logs()))
    painted()
    time.sleep(1.5)
    l = logs()
    after = clocks(l)[n0:]
    p = painted()
    check(len(after) >= 5, f'{where}: the clock counts on after the stop ({len(after)} commits in 1.5 s: {after[:3]}…{after[-2:]})')
    check(p > 0, f'{where}: the screen is repainted after the stop ({p} pixels)')
    check(alive(), f'{where}: lord-server is still running')
l = logs()
check('put back in order' in l, 'lord-server asked the shell to put back what the stopped task left (js.c after_stop)')
check(l.count('react: the watchdog stopped a task in a commit: the shell is mounted again') == 3, 'a commit cut three times (mutation, layout, passive): the shell mounted again each time')
check('react: the watchdog stopped a task (in a render): React goes on' in l, 'a render cut: React goes on from what is on screen')
# the scene's nodes before the first stop (4 or 6: the odd clock shows one more box) and at the end
cut = l.find('SCENE arm timer')
base = [int(x) for x in re.findall(r'SCENE nodes (\d+)', l[:cut])]
end = [int(x) for x in re.findall(r'SCENE nodes (\d+)', l[cut:])][-3:]
check(bool(base) and bool(end) and max(end) <= max(base), f'no node left over by the cut commits (at most {max(base) if base else "-"} before, {end} at the end)')
if os.environ.get('WDOG_DEBUG'): print('\n'.join(x for x in l.splitlines() if 'SCENE clock' not in x)[-6000:])
sys.exit(1 if bad else 0)
EOF
R=$?
[ $R = 0 ] && echo "watchdog repaint headless: ok"
exit $R
