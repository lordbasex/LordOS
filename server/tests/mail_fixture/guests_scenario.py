#!/usr/bin/env python3
# guests_scenario.py — Calendar's requests that lord-server marks as set off by an AI agent's input ("hands":true,
# mail/mailkeys.h mail_agent_mark), against the real lord-maild through build/maild-cli (a test tool, never installed):
# an event with guests is neither saved, changed nor deleted then (its server would write to them); one without guests
# is, and the person's own requests (no mark) do everything. A local calendar in a temporary home: no account, no
# network. Exit 0 passed, 1 failed, 77 skipped (no binaries).
import json, os, re, shutil, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
SERVER = os.path.abspath(os.path.join(HERE, '..', '..'))
CLI = os.path.join(SERVER, 'build', 'maild-cli')
if not os.path.exists(CLI) or not os.path.exists(os.path.join(SERVER, 'build', 'lord-maild')):
    print('skipped: needs build/maild-cli and build/lord-maild')
    sys.exit(77)
home = tempfile.mkdtemp(prefix='guests-scenario-')
fails = 0


def check(ok, what):
    global fails
    print(('  ok    ' if ok else '  FAIL  ') + what)
    fails += 0 if ok else 1


def maild(*reqs):
    """the answers of lord-maild to these requests, in order: ('done' | 'err', data)"""
    env = {'HOME': home, 'PATH': os.environ.get('PATH', ''), 'LANG': 'C.UTF-8'}
    args = []
    for r in reqs:                                      # (path, request): the request with that file attached
        args += ['--file', r[0], json.dumps(r[1])] if isinstance(r, tuple) else [json.dumps(r)]
    p = subprocess.run([CLI, *args, '--wait', '1'], env=env, cwd=SERVER, capture_output=True, text=True, timeout=60)
    out = {}
    for line in p.stdout.split('\n'):
        m = re.match(r'\[[^\]]*\] (\[.*\])$', line)
        for x in json.loads(m.group(1)) if m else []:
            if x.get('type') in ('done', 'err') and x.get('id'):
                out[x['id']] = (x['type'], x.get('data') or {})
    return [out.get(i + 1, ('none', {})) for i in range(len(reqs))]


CAL = 'local-calendar'
T0, T1 = 1797000000000, 1797003600000
GUESTS = [{'email': 'guest@partner.example', 'name': 'Guest'}]
ev = lambda title, **more: {'title': title, 'start': T0, 'end': T1, **more}
refused = lambda r: r[0] == 'err' and r[1].get('error') == 'hands.refused'
try:
    r = maild({'op': 'ev-save', 'cal': CAL, 'event': ev('plain')}, {'op': 'ev-save', 'cal': CAL, 'event': ev('with guests', att=GUESTS, orgEmail='ana@fixture.example')})
    check(r[0][0] == 'done' and r[1][0] == 'done', 'the person: an event without guests and one with guests are saved')
    plain, guests = r[0][1].get('uid'), r[1][1].get('uid')
    check(bool(plain and guests), f'each has its uid ({plain}, {guests})')
    r = maild({'hands': True, 'op': 'ev-save', 'cal': CAL, 'event': ev('agent, new, guests', att=GUESTS)},
              {'hands': True, 'op': 'ev-save', 'cal': CAL, 'event': ev('agent, new, alone')},
              {'hands': True, 'op': 'ev-save', 'cal': CAL, 'event': ev('moved', uid=guests)},
              {'hands': True, 'op': 'ev-save', 'cal': CAL, 'event': ev('plain, renamed', uid=plain)},
              {'hands': True, 'op': 'ev-delete', 'cal': CAL, 'uid': guests},
              {'op': 'ev-list', 'from': T0 - 1000, 'to': T1 + 1000})
    check(refused(r[0]), f'an agent\'s input: a new event with guests is refused ({r[0]})')
    check(r[1][0] == 'done', 'an agent\'s input: a new event without guests is saved')
    check(refused(r[2]), f'an agent\'s input: a change to the stored event with guests is refused, though the request names none ({r[2]})')
    check(r[3][0] == 'done', 'an agent\'s input: a change to the event without guests is saved')
    check(refused(r[4]), f'an agent\'s input: deleting the event with guests is refused ({r[4]})')
    titles = sorted(e.get('title', '') for e in r[5][1].get('events', []))
    check(titles == ['agent, new, alone', 'plain, renamed', 'with guests'], f'what is kept: the guests\' event as it was, the others changed ({titles})')
    r = maild({'hands': True, 'op': 'ev-delete', 'cal': CAL, 'uid': plain}, {'op': 'ev-delete', 'cal': CAL, 'uid': guests}, {'op': 'ev-list', 'from': T0 - 1000, 'to': T1 + 1000})
    check(r[0][0] == 'done', 'an agent\'s input: deleting the event without guests goes on')
    check(r[1][0] == 'done', 'the person: deleting the event with guests goes on')
    titles = sorted(e.get('title', '') for e in r[2][1].get('events', []))
    check(titles == ['agent, new, alone'], f'both are gone ({titles})')
    # an .ics with one event that has a guest and one that has none
    ics = os.path.join(home, 'in.ics')
    with open(ics, 'w') as f:
        f.write('BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//scenario//EN\r\n'
                'BEGIN:VEVENT\r\nUID:imp-guests@scenario.example\r\nSUMMARY:imported with guests\r\nDTSTART:20270115T100000Z\r\nDTEND:20270115T110000Z\r\n'
                'ORGANIZER:mailto:ana@fixture.example\r\nATTENDEE;RSVP=TRUE:mailto:guest@partner.example\r\nEND:VEVENT\r\n'
                'BEGIN:VEVENT\r\nUID:imp-alone@scenario.example\r\nSUMMARY:imported alone\r\nDTSTART:20270115T120000Z\r\nDTEND:20270115T130000Z\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n')
    J0, J1 = 1799971200000, 1800057600000              # 2027-01-15, the whole day (UTC)
    r = maild((ics, {'hands': True, 'op': 'ev-import', 'cal': CAL}), {'op': 'ev-list', 'from': J0, 'to': J1})
    titles = sorted(e.get('title', '') for e in r[1][1].get('events', []))
    check(r[0][0] == 'done' and r[0][1].get('added') == 1 and titles == ['imported alone'], f'an agent\'s input: an import brings the event without guests and skips the one with guests ({r[0]}; {titles})')
    r = maild((ics, {'op': 'ev-import', 'cal': CAL}), {'op': 'ev-list', 'from': J0, 'to': J1})
    titles = sorted(e.get('title', '') for e in r[1][1].get('events', []))
    check(r[0][0] == 'done' and titles == ['imported alone', 'imported with guests'], f'the person\'s own import brings both ({r[0]}; {titles})')
finally:
    shutil.rmtree(home, ignore_errors=True)
print('mail-guests-scenario: ' + ('FAILED' if fails else 'passed'))
sys.exit(1 if fails else 0)
