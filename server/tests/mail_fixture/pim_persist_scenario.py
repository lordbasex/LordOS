#!/usr/bin/env python3
# pim_persist_scenario.py — local calendars, events and reminders survive a restart when the cache key comes late
# (issue #503). lord-maild starts with the session, usually before the keyring opens: its cache is "locked" until
# lord-server sends the key (MQ_CACHEKEY), and the calendars it kept must be read then, never written over by the empty
# first-run ones. Against the real lord-maild through build/maild-cli (a test tool, never installed), whose
# mail_cache_key plays the keyring (LORD_TEST_CACHEKEY, LORD_TEST_CACHEKEY_LOCKED), local collections in a temporary
# home: no account, no network. Exit 0 passed, 1 failed, 77 skipped (no binaries).
import json, os, re, shutil, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
SERVER = os.path.abspath(os.path.join(HERE, '..', '..'))
CLI = os.path.join(SERVER, 'build', 'maild-cli')
if not os.path.exists(CLI) or not os.path.exists(os.path.join(SERVER, 'build', 'lord-maild')):
    print('skipped: needs build/maild-cli and build/lord-maild')
    sys.exit(77)
home = tempfile.mkdtemp(prefix='pim-persist-scenario-')
KEY = '5c' * 32
fails = 0


def check(ok, what):
    global fails
    print(('  ok    ' if ok else '  FAIL  ') + what)
    fails += 0 if ok else 1


def maild(*reqs, locked=0):
    """lord-maild's answers to these requests, in order: ('done' | 'err', data). A number among them waits that many
    seconds; locked: how many times the keyring answers "locked" before it gives the key (it is asked at the start and
    then every 2 s)."""
    env = {'HOME': home, 'PATH': os.environ.get('PATH', ''), 'LANG': 'C.UTF-8', 'LORD_TEST_CACHEKEY': KEY,
           'LORD_TEST_CACHEKEY_LOCKED': str(locked)}
    args, n = [], 0
    for r in reqs:
        if isinstance(r, (int, float)):
            args += ['--wait', str(r)]
        else:
            args.append(json.dumps(r))
            n += 1
    p = subprocess.run([CLI, *args, '--wait', '1'], env=env, cwd=SERVER, capture_output=True, text=True, timeout=90)
    out, events = {}, []
    for line in p.stdout.split('\n'):
        m = re.match(r'\[[^\]]*\] (\[.*\])$', line)
        for x in json.loads(m.group(1)) if m else []:
            if x.get('type') in ('done', 'err') and x.get('id'):
                out[x['id']] = (x['type'], x.get('data') or {})
            elif x.get('type') == 'evt':
                events.append(x.get('data') or {})
    return [out.get(i + 1, ('none', {})) for i in range(n)], events


T0, T1 = 1797000000000, 1797003600000
LIST = [{'op': 'cal-list'}, {'op': 'ev-list', 'from': T0 - 1000, 'to': T1 + 1000}, {'op': 'todo-list'}]


def state(r):
    cals = r[0][1].get('cals', [])
    return (sorted(c.get('name', '') for c in cals), sorted(e.get('title', '') for e in r[1][1].get('events', [])),
            sorted(t.get('title', '') for t in r[2][1].get('todos', [])), cals)


try:
    # session 1: the key from the start (the keyring was open): a calendar, an event in it, a reminder, "Personal" renamed
    r, _ = maild({'op': 'cal-list'})
    cals = r[0][1].get('cals', [])
    rem = next((c['id'] for c in cals if c.get('todos') and not c.get('events')), None)
    personal = next((c['id'] for c in cals if c.get('events')), None)
    check(bool(rem and personal), f'first run: a calendar and a reminders list ({cals})')
    r, _ = maild({'op': 'cal-create', 'name': 'Личен', 'events': True})
    cal = r[0][1].get('uid')
    check(r[0][0] == 'done' and bool(cal), f'a local calendar ({r})')
    r, _ = maild({'op': 'ev-save', 'cal': cal, 'event': {'title': 'birthday', 'start': T0, 'end': T1}},
                 {'op': 'todo-save', 'list': rem, 'todo': {'title': 'buy bread'}},
                 {'op': 'cal-update', 'id': personal, 'name': 'Home'})
    check(all(x[0] == 'done' for x in r), f'an event, a reminder, a rename ({r})')
    sealed = os.path.join(home, '.local', 'share', 'lordos', 'mail', 'pim', 'colls')
    with open(sealed, 'rb') as f:
        check(f.read(4) == b'LMC1', 'kept sealed in the cache')

    # session 2 (after a reboot): the keyring opens a few seconds after lord-maild started
    r, events = maild(*LIST, 4, *LIST, {'op': 'ev-save', 'cal': cal, 'event': {'title': 'after unlock', 'start': T0, 'end': T1}},
                      {'op': 'cal-create', 'name': 'Made later', 'events': True}, locked=1)
    before, after = state(r[0:3]), state(r[3:6])
    check(any(e.get('ev') == 'cache' and e.get('state') == 'encrypted' for e in events), f'the late key came ({events})')
    check(any(e.get('ev') == 'pim-changed' and e.get('what') == 'all' for e in events), 'the apps are told everything changed')
    check('Личен' in after[0] and 'Home' in after[0], f'the calendars are back once the key came ({after[0]})')
    check(after[1] == ['birthday'] and after[2] == ['buy bread'], f'the event and the reminder are back ({after[1]}, {after[2]})')
    check('Personal' not in after[0], f'no empty "Personal" beside the renamed one ({after[0]})')
    check(r[6][0] == 'done' and r[7][0] == 'done', f'saving works after the key ({r[6:8]})')

    # session 3: the key from the start again: everything, once
    r, _ = maild(*LIST)
    s = state(r)
    check('Личен' in s[0] and 'Home' in s[0] and 'Made later' in s[0], f'the calendars survived the second restart ({s[0]})')
    check(s[1] == ['after unlock', 'birthday'] and s[2] == ['buy bread'], f'every event and reminder survived ({s[1]}, {s[2]})')
    check('Personal' not in s[0] and len(s[0]) == len(set(s[0])), f'no placeholder, no duplicate ({s[0]})')

    # session 4: a calendar made while the cache is still locked is written once the key comes
    r, _ = maild({'op': 'cal-create', 'name': 'While locked', 'events': True}, 4, locked=1)
    check(r[0][0] == 'done', f'a calendar while locked ({r})')
    r, _ = maild(*LIST)
    s = state(r)
    check('While locked' in s[0] and 'Личен' in s[0] and s[1] == ['after unlock', 'birthday'], f'it was kept, with the rest ({s[0]}, {s[1]})')

    # session 5: deleting the in-memory placeholder of the reminders list while locked never removes what an earlier
    # session kept in it
    r, _ = maild({'op': 'cal-delete', 'id': rem}, locked=100)
    check(r[0][0] == 'done', f'the placeholder deleted while locked ({r})')
    r, _ = maild(*LIST)
    s = state(r)
    check('Home' in s[0] and 'Личен' in s[0] and s[2] == ['buy bread'], f'nothing on disk was removed while locked ({s[0]}, {s[2]})')
finally:
    shutil.rmtree(home, ignore_errors=True)

print('pim persist scenario: ' + ('passed' if not fails else f'{fails} failed'))
sys.exit(1 if fails else 0)
