#!/usr/bin/env python3
# conduct.py SOCKET HOME PLANS THEME W H — the input side of tests/theme_gallery_headless.sh (a test tool, never shipped):
# it follows the scene's log ("APP-SCENE need <step> <n>") and makes each step's input through lord-server-test's hooks
# (a real pointer, buttons and keys, as a person's), from plans.json's entry for the theme, then answers the driver
# with the file HOME/.scene-go-<n>. It stops at "APP-SCENE done", when the theme is taken off (a community theme that
# failed) or when the server's socket goes away.
# Plan actions: ["key", code, …] taps the keys together (pressed in order, released in reverse), ["click", x, y],
# ["ptr", x, y], ["wait", seconds]. A coordinate below 0 counts from the right or bottom edge.
import glob, json, os, re, socket, sys, time

sock_path, home, plans_file, theme, W, H = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4], int(sys.argv[5]), int(sys.argv[6])
plans = json.load(open(plans_file))
plan = dict(plans.get('*', {}))
plan.update(plans.get(theme, {}))

s = None
for _ in range(240):
    try:
        s = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET)
        s.connect(sock_path)
        s.settimeout(5)
        break
    except OSError:
        s = None
        time.sleep(0.5)
if s is None:
    print('conduct: no test hooks socket')
    sys.exit(1)

def cmd(c):
    s.send(c.encode())
    s.recv(256)

def at(v, size):
    return size + v if v < 0 else v

def run(actions):
    for a in actions:
        if a[0] == 'key':
            for k in a[1:]:
                cmd(f'key {k} 1'); time.sleep(0.04)
            for k in reversed(a[1:]):
                cmd(f'key {k} 0'); time.sleep(0.04)
        elif a[0] == 'ptr':
            cmd(f'ptr {at(a[1], W)} {at(a[2], H)}')
        elif a[0] == 'click':
            cmd(f'ptr {at(a[1], W)} {at(a[2], H)}'); time.sleep(0.25)
            cmd('btn 0 1'); time.sleep(0.08); cmd('btn 0 0')
        elif a[0] == 'wait':
            time.sleep(a[1])
        time.sleep(0.15)

done = set()
logs = os.path.join(home, '.cache/lordos')
deadline = time.time() + 400
while time.time() < deadline:
    text = ''
    for f in glob.glob(os.path.join(logs, '*.log')):
        try:
            text += open(f, errors='replace').read()
        except OSError:
            pass
    if 'APP-SCENE done' in text:
        break
    if 'taken off' in text:
        print('conduct: the theme was taken off (its failure is in the log)')
        sys.exit(1)
    for n, k in re.findall(r'APP-SCENE need (\w+) (\d+)', text):
        if k in done:
            continue
        done.add(k)
        try:
            run(plan.get(n, []))
        except OSError as e:
            print(f'conduct: {n}: {e}')
            sys.exit(1)
        open(os.path.join(home, f'.scene-go-{k}'), 'w').close()
        print(f'conduct: {n} ({len(plan.get(n, []))} actions)')
    time.sleep(0.2)
