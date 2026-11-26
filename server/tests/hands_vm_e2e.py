#!/usr/bin/env python3
# hands_vm_e2e.py — Hands and a virtual machine end to end (docs/HANDS.md, "A virtual machine"): the real
# build/lordos-mcp --headless as Claude Code speaks it, a private headless desktop, and a made-up machine folder in its
# demo home. No machine ever runs: lord-server runs from a private copy of the build folder whose lord-vm is a stand-in
# that refuses everything (a start fails at once, as a broken machine's would), so nothing of the person's machines,
# ~/Machines or KVM is read or touched. From server/, after `npm run build` and `make`:
#   python3 tests/hands_vm_e2e.py
#   1. "Hands may use this machine" off (a machine.json with no "hands"): windows_context says kind vm, the machine's
#      name and hands false; its window has no tree, a click and a key on it are refused, it is black in a screenshot;
#      open_path never opens the machines' library;
#   2. on (schema 24, "hands": true, as Configure → Security writes it): hands true, the window's tree and its screen
#      (pixels only) are there, a click on it goes through, and the banner names the machine;
#   3. a tampered file (the anonymity lock or a group with "hands": true): never allowed, refused and black again.
# Exit 0 passed, 1 failed, 77 skipped (no theme bundle or binaries).
import json, os, re, shutil, sys, tempfile, time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import hands_e2e as H  # noqa: E402  (the same Agent, PNG and frame readers)

SERVER = os.path.abspath(os.path.join(HERE, '..'))
ROOT = os.path.abspath(os.path.join(SERVER, '..'))
MID = '0f8e2c1a-3b4d-4e5f-8a6b-7c8d9e0f1a2b'
BASE = {"schema": 23, "id": MID, "name": "Ubuntu", "arch": "amd64", "accel": "kvm", "vcpus": 2, "memory_mb": 2048, "disk_gb": 20,
        "firmware": "bios", "machine_type": "pc-q35-10.0", "display": "window", "network": "shared", "mac": "52:54:00:12:ab:cd",
        "created": "2026-11-04T20:00:00Z", "updated": "2026-11-04T20:00:00Z"}


def private_tree():
    """the repository seen through links, with a build folder of its own: lord-server-test copied (its siblings are found
    next to /proc/self/exe), every other program linked, and lord-vm a stand-in that refuses everything"""
    top = tempfile.mkdtemp(prefix='hands-vm-e2e-')
    for f in os.listdir(ROOT):
        if f != 'server':
            os.symlink(os.path.join(ROOT, f), os.path.join(top, f))
    os.mkdir(os.path.join(top, 'server'))
    for f in os.listdir(SERVER):
        if f != 'build':
            os.symlink(os.path.join(SERVER, f), os.path.join(top, 'server', f))
    b = os.path.join(top, 'server', 'build')
    os.mkdir(b)
    for f in os.listdir(os.path.join(SERVER, 'build')):
        p = os.path.join(SERVER, 'build', f)
        if f.startswith('lord-vm') or not (os.path.isfile(p) and os.access(p, os.X_OK)):
            continue
        if f == 'lord-server-test':
            shutil.copy2(p, os.path.join(b, f))
        else:
            os.symlink(p, os.path.join(b, f))
    with open(os.path.join(b, 'lord-vm'), 'w') as fh:
        fh.write('#!/bin/sh\necho "lord-vm: a stand-in for tests/hands_vm_e2e.py: no machine runs here" >&2\nexit 1\n')
    os.chmod(os.path.join(b, 'lord-vm'), 0o755)
    return top, os.path.join(b, 'lord-server-test')


def write_machine(home, **extra):
    d = os.path.join(home, 'Machines', 'Ubuntu.lordvm')
    os.makedirs(d, exist_ok=True)
    m = dict(BASE, **extra)
    with open(os.path.join(d, 'machine.json.tmp'), 'w') as fh:
        json.dump(m, fh)
    os.rename(os.path.join(d, 'machine.json.tmp'), os.path.join(d, 'machine.json'))


def vm_window(a):
    w = json.loads(a.text('windows_context'))
    return next((x for x in w['windows'] if x.get('kind') == 'vm'), None)


def is_fill(p):
    """the protected fill: a dark, even gray"""
    return abs(p[0] - p[1]) < 10 and abs(p[1] - p[2]) < 10 and p[0] < 90


def content_pixel(a, win):
    """a pixel of the window's content (a quarter in, below its title bar) in a screenshot of the display"""
    sw, sh, rows = H.png_rgb(a.png())
    x = int((win['x'] + win['w'] * 0.25) * sw / 1280)
    y = int((win['y'] + win['h'] * 0.6) * sh / 800)
    return rows[y][x * 3:x * 3 + 3]


def banner_white(a):
    """white pixels of the banner's text (its words get longer when it names a machine)"""
    a.hook('frame output')
    w, h, px = H.ppm(os.path.join(a.dir, 'lordos-test-frame-output.ppm'))
    n = 0
    for y in range(12, 36):
        row = [px[(y * w + x) * 3:(y * w + x) * 3 + 3] for x in range(w)]
        purple = [x for x, p in enumerate(row) if p[0] > 150 and p[1] < 130 and p[2] > 190]
        if not purple:
            continue
        lo, hi = purple[0], purple[-1] - 110          # the text, not the Ctrl+Alt+Esc hint and Stop at its end
        n += sum(1 for x in range(lo, max(lo, hi)) if row[x][0] > 230 and row[x][1] > 230 and row[x][2] > 230)
    return n


def flows():
    print('Hands and a virtual machine')
    top, ls = private_tree()
    H.LS = ls
    a = H.Agent('notes')
    try:
        home = os.path.join(a.dir, 'home')
        write_machine(home)                                     # schema 23: no "hands", so off
        a.text('open_app', app='machines')
        time.sleep(2.5)
        r = H.ref(a.text('find', window_id='machines', query='Start Ubuntu'), r'clickable "Start Ubuntu"')
        H.check(r is not None, 'the made-up machine is in the library')
        a.text('computer', action='left_click', ref=r)            # its window opens; the stand-in refuses the start
        time.sleep(3)
        win = vm_window(a)
        H.check(win is not None and win.get('machine') == 'Ubuntu' and win.get('hands') is False and win['id'] == f'machines#vm-{MID}',
                f'off: windows_context says kind vm, the machine and hands false ({win})')
        if not win:
            return
        t = a.text('read_window', window_id=win['id'])
        H.check('Screen of Ubuntu' not in t and 'Start Again' not in t and 'Stopped with an error' in t.split('\n')[0],
                'off: nothing of the window\'s content in its tree (its title only)')
        cx, cy = win['x'] + win['w'] // 2, win['y'] + win['h'] // 2
        c = a.text('computer', action='left_click', coordinate=[cx, cy])
        H.check('Refused (hidden-from-agent)' in c, f'off: a click on the machine refused ({c})')
        k = a.text('computer', action='key', text='a')
        H.check('Refused (hidden-from-agent)' in k, f'off: a key to the machine refused ({k})')
        time.sleep(0.6)
        p = fill = content_pixel(a, win)
        H.check(is_fill(p), f'off: black in a screenshot ({tuple(p)})')
        o = a.text('open_path', path=os.path.join(home, 'Machines', 'Ubuntu.lordvm', 'machine.json'))
        H.check(o.startswith('ERROR'), f'open_path never opens the machines\' library ({o[:60]})')
        os.symlink(os.path.join(home, 'Machines', 'Ubuntu.lordvm'), os.path.join(home, 'Documents', 'vm-link'))
        for what, p in (('through a link', os.path.join(home, 'Documents', 'vm-link', 'machine.json')),
                        ('the link itself', os.path.join(home, 'Documents', 'vm-link')),
                        ('spelled with ..', os.path.join(home, 'Documents', '..', 'Machines', 'Ubuntu.lordvm')),
                        ('spelled with //', home + '//Machines/Ubuntu.lordvm')):
            o = a.text('open_path', path=p)
            H.check(o.startswith('ERROR'), f'open_path refuses the library {what} ({o[:50]})')
        # Files isn't a way around it: its window shows nothing of the library to the agent
        o = a.text('open_path', path=os.path.join(home, 'Documents'))
        H.check(not o.startswith('ERROR'), f'open_path elsewhere in the home folder still works ({o[:50]})')
        time.sleep(1.5)
        fw = next((x for x in json.loads(a.text('windows_context'))['windows'] if x['app'] == 'files'), None)
        t = a.text('read_window', window_id=fw['id'], filter='interactive') if fw else ''
        r = H.ref(t, r'clickable "⌂ Home"')
        if r:
            a.text('computer', action='left_click', ref=r)
            time.sleep(1.2)
        t = a.text('find', window_id=fw['id'], query='Machines') if fw else ''
        r = H.ref(t, r'"Machines')
        H.check(r is not None, 'Files lists the library folder in the home folder')
        if r:
            a.text('computer', action='double_click', ref=r)
            time.sleep(1.5)
            t = a.text('read_window', window_id=fw['id'])
            body = t.split('\nclickable')[0]                      # the window, before the menu bar's lines
            H.check('Ubuntu.lordvm' not in t and 'Search' not in body and len(body.splitlines()) <= 6, f'Files inside the library: nothing of it in the tree ({len(body.splitlines())} lines)')
            c = a.text('computer', action='left_click', coordinate=[fw['x'] + fw['w'] // 2, fw['y'] + fw['h'] // 2])
            H.check('Refused' in c, f'Files inside the library: a click refused ({c[:60]})')
            a.text('close_window', window_id=fw['id'])
            time.sleep(0.5)

        before = banner_white(a)
        write_machine(home, schema=24, hands=True)              # what Configure → Security's switch writes
        time.sleep(3)
        win = vm_window(a)
        H.check(win and win.get('hands') is True, f'on: hands true ({win and win.get("hands")})')
        t = a.text('read_window', window_id=win['id'], filter='interactive')
        r = H.ref(t, r'clickable "Screen of Ubuntu"')
        H.check(r is not None, 'on: the window\'s tree and the machine\'s screen in it (pixels only)')
        # the stand-in's failure card covers the screen's middle: a point of the screen beside it
        m = re.search(r'clickable "Screen of Ubuntu" \[ref_\d+\] @(\d+),(\d+) (\d+)x(\d+)', t)
        sx, sy = (int(m.group(1)) + 12, int(m.group(2)) + int(m.group(4)) - 12) if m else (cx, cy)
        c = a.text('computer', action='left_click', coordinate=[sx, sy])
        H.check(not c.startswith('ERROR'), f'on: a click on the machine\'s screen goes through ({c})')
        time.sleep(0.6)
        mid = banner_white(a)
        H.check(mid > before + 20, f'on: after the click, the banner names the machine ({before} → {mid} white pixels of text)')
        k = a.text('computer', action='key', text='a')
        H.check(not k.startswith('ERROR'), f'on: a key to the machine goes through ({k})')
        time.sleep(0.6)
        p = content_pixel(a, win)
        H.check(tuple(p) != tuple(fill), f'on: the window\'s own pixels in a screenshot ({tuple(p)}, the fill was {tuple(fill)})')
        after = banner_white(a)
        H.check(after > before + 20, f'on: the banner names the machine ({before} → {after} white pixels of text)')

        for what, extra in (('the anonymity lock', {'profile_lock': 'anonymity'}),
                            ('a group', {'group': '6f1c2b3a-1111-4222-8333-444455556666', 'role': 'workstation', 'network': 'link'})):
            write_machine(home, schema=24, hands=True, **extra)
            time.sleep(3)
            win = vm_window(a)
            H.check(win and win.get('hands') is False, f'tampered ({what} with "hands": true): never allowed')
            c = a.text('computer', action='left_click', coordinate=[cx, cy])
            H.check('Refused' in c, f'tampered ({what}): a click refused ({c})')
            time.sleep(0.6)
            p = content_pixel(a, win)
            H.check(tuple(p) == tuple(fill), f'tampered ({what}): black in a screenshot ({tuple(p)})')
    finally:
        a.close()
        shutil.rmtree(top, ignore_errors=True)


def main():
    if not (os.access(H.MCP, os.X_OK) and os.access(H.LS, os.X_OK) and os.path.exists(os.path.join(ROOT, 'themes/default/theme.bundle.js'))
            and os.access('/usr/bin/dbus-daemon', os.X_OK) and shutil.which('node')):
        print('skipped: needs build/lordos-mcp, build/lord-server-test, themes/default/theme.bundle.js, dbus-daemon and node')
        return 77
    os.environ.pop('DBUS_SESSION_BUS_ADDRESS', None)
    flows()
    print(f'hands-vm-e2e: {H.passes} passed, {H.fails} failed')
    return 1 if H.fails else 0


if __name__ == '__main__':
    sys.exit(main())
