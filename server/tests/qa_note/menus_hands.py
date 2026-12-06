#!/usr/bin/env python3
# menus_hands.py — checklist 15.5/15.6 through Hands (a test tool): on a private desktop started with each style, the
# Text Editor's Window menu is opened by the agent's click, then its "Move & Resize" submenu; from the tree's boxes:
# the menu is a real pop-up (a panel of menu items, wider than 150 px), no wider than the cap, and the submenu's box
# starts beside the menu (not below it, not a flattened list). One screenshot per style.
import json, os, re, subprocess, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
S = os.path.join(HERE, 'qa_session.py')
OUT = sys.argv[1]
CAP = 420


def run(*a):
    return subprocess.run(['python3', S, *a], capture_output=True, text=True).stdout


def boxes(tree, pat):
    return [(m.group(1), *map(int, m.groups()[1:])) for m in re.finditer(pat + r'[^\n]*?\[(ref_\d+)\][^\n]*? @(-?\d+),(-?\d+) (\d+)x(\d+)', tree)]


res = {}
for theme in sys.argv[2:]:
    name = 'mh' + theme[:3]
    os.environ['QA_SEED'] = os.path.join(os.environ.get('QA_SEEDS', '/var/tmp/lordos-qa-note'), 'seed-' + theme)   # settings.json with "theme": the style the desktop starts in
    run('start', name, 'editor', theme, 'en', '1440x900')
    time.sleep(3)
    # a style other than the first one is loaded after the desktop starts: the window opened before it is gone
    if '"app":"editor"' not in run(name, 'call', 'windows_context', '{}'):
        run(name, 'call', 'open_app', json.dumps({'app': 'editor'}))
        time.sleep(3)
    ok, notes = True, []
    t = run(name, 'call', 'read_window', json.dumps({'window_id': ''}))
    bar = boxes(t, r'clickable "Window"')
    if not bar:
        res[theme] = (False, ['no Window menu label in the tree'])
        run(name, 'stop')
        continue
    run(name, 'call', 'computer', json.dumps({'action': 'left_click', 'ref': bar[-1][0]}))
    time.sleep(1.2)
    t = run(name, 'call', 'read_window', json.dumps({'window_id': ''}))
    items = boxes(t, r'(?:menuitem|clickable) "(?:Minimize|Zoom|Fill|Center|Always on Top|Move & Resize[^"]*|Bring All to Front|Close Window[^"]*)"')
    if len(items) < 5:
        ok = False
        notes.append(f'menu rows found: {len(items)}')
    else:
        x0, x1 = min(i[1] for i in items), max(i[1] + i[3] for i in items)
        y0, y1 = min(i[2] for i in items), max(i[2] + i[4] for i in items)
        w = x1 - x0
        notes.append(f'menu rows {len(items)}, box {x0},{y0} {w}x{y1 - y0}')
        if not (150 <= w <= CAP + 2):
            ok = False
            notes.append('width out of bounds')
        sub = [i for i in items if 'Move' in t[t.find(i[0]) - 60:t.find(i[0])]]
        mv = boxes(t, r'(?:menuitem|clickable) "Move & Resize[^"]*"')
        if mv:
            run(name, 'call', 'computer', json.dumps({'action': 'left_click', 'ref': mv[0][0]}))
            time.sleep(1.2)
            t2 = run(name, 'call', 'read_window', json.dumps({'window_id': ''}))
            new = [b for b in boxes(t2, r'(?:menuitem|clickable) "[^"]{2,40}"') if b[0] not in {i[0] for i in boxes(t, r'(?:menuitem|clickable) "[^"]{2,40}"')}]
            new = [b for b in new if b[3] >= 100 and 16 <= b[4] <= 40]
            if not new:
                ok = False
                notes.append('no submenu rows came')
            else:
                sx0 = min(b[1] for b in new)
                sx1 = max(b[1] + b[3] for b in new)
                sy0 = min(b[2] for b in new)
                beside = sx0 >= x1 - 12 or sx1 <= x0 + 12
                notes.append(f'submenu rows {len(new)}, box {sx0},{sy0} {sx1 - sx0}w; beside the menu: {beside}; first: {t2[t2.find(new[0][0]) - 40:t2.find(new[0][0])].strip()[:40]}')
                if not beside or sx1 - sx0 > CAP + 2:
                    ok = False
        else:
            ok = False
            notes.append('no Move & Resize row')
    print(run(name, 'shot', os.path.join(OUT, f'15.5-hands-{theme}-window-menu-submenu.png'), '{}').strip().split('\n')[-1])
    res[theme] = (ok, notes)
    run(name, 'stop')
    time.sleep(2)
for th, (ok, notes) in res.items():
    print(('PASS ' if ok else 'FAIL ') + th + ': ' + '; '.join(notes))
