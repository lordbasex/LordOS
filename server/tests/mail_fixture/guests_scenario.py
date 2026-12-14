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
    # the security review of 2026-12-14: the rule is about the stored item that is written over or removed, whichever
    # request does it, and wherever it is
    r = maild({'op': 'ev-save', 'cal': CAL, 'event': ev('kept, guests', att=GUESTS, orgEmail='ana@fixture.example')},
              {'op': 'todo-save', 'list': CAL, 'todo': {'title': 'a reminder'}},
              {'op': 'cal-create', 'name': 'Second'},
              {'op': 'ev-save', 'cal': CAL, 'event': ev('to move')})
    kept, todo, second, mover = r[0][1].get('uid'), r[1][1].get('uid'), r[2][1].get('uid') or r[2][1].get('id'), r[3][1].get('uid')
    check(all(x[0] == 'done' for x in r) and bool(kept and todo and second and mover), f'the person: an event with guests, a reminder, a second calendar, an event to move ({r[2]})')
    listed = lambda: sorted(e.get('title', '') for e in maild({'op': 'ev-list', 'from': T0 - 1000, 'to': T1 + 1000})[0][1].get('events', []))
    before = listed()
    r = maild({'hands': True, 'op': 'todo-save', 'list': CAL, 'todo': {'uid': kept, 'title': 'over it'}},
              {'hands': True, 'op': 'todo-delete', 'list': CAL, 'uid': kept},
              {'hands': True, 'op': 'ev-save', 'cal': CAL, 'event': ev('an event now', uid=todo)},
              {'hands': True, 'op': 'ev-delete', 'cal': CAL, 'uid': todo},
              {'hands': True, 'op': 'contact-delete', 'book': CAL, 'uid': kept},
              {'op': 'contact-delete', 'book': CAL, 'uid': kept},
              {'hands': True, 'op': 'cal-delete', 'id': CAL},
              {'hands': True, 'op': 'todo-save', 'list': CAL, 'todo': {'uid': todo, 'title': 'a reminder, renamed'}})
    check(r[0][0] == 'err', f'a reminder saved over the event with guests is refused, as for everyone ({r[0]})')
    check(r[1][0] == 'err', f'a reminder delete of the event with guests is refused, as for everyone ({r[1]})')
    check(r[2][0] == 'err' and r[3][0] == 'err', f'an event request on a reminder is refused, save and delete, as for everyone ({r[2]}, {r[3]})')
    check(r[4][0] == 'err' and r[5][0] == 'err', f'a contact delete never reaches a calendar\'s item, an agent\'s or the person\'s ({r[4]}, {r[5]})')
    check(refused(r[6]), f'an agent\'s input: removing a calendar that holds an event with guests is refused ({r[6]})')
    check(r[7][0] == 'done', f'an agent\'s input: a reminder is still changed as a reminder ({r[7]})')
    check(listed() == before and 'kept, guests' in before, f'the events are as they were ({listed()})')
    # a move: the guests are in the calendar it is saved into (the same uid there), not in the one it comes from
    r = maild({'op': 'ev-save', 'cal': second, 'event': ev('target, guests', uid=mover, att=GUESTS, orgEmail='ana@fixture.example')})
    check(r[0][0] == 'done', f'the person: an event with guests and the same uid in the second calendar ({r[0]})')
    r = maild({'hands': True, 'op': 'ev-save', 'cal': second, 'from': CAL, 'event': ev('moved over it', uid=mover)},
              {'hands': True, 'op': 'ev-save', 'cal': CAL, 'from': second, 'event': ev('moved out', uid=mover)})
    check(refused(r[0]), f'an agent\'s input: a move over an event with guests in the calendar it goes to is refused ({r[0]})')
    check(refused(r[1]), f'an agent\'s input: a move that takes the event with guests out of its calendar is refused ({r[1]})')
    now = listed()
    check('target, guests' in now and 'to move' in now and 'moved over it' not in now and 'moved out' not in now, f'both are as they were ({now})')
    # an import with the uid of a stored event with guests, itself naming none
    ics2 = os.path.join(home, 'over.ics')
    with open(ics2, 'w') as f:
        f.write('BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//scenario//EN\r\n'
                f'BEGIN:VEVENT\r\nUID:{kept}\r\nSUMMARY:imported over it\r\nDTSTART:20261207T100000Z\r\nDTEND:20261207T110000Z\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n')
    r = maild((ics2, {'hands': True, 'op': 'ev-import', 'cal': CAL}))
    now = listed()
    check(r[0][0] == 'done' and r[0][1].get('added') == 0 and 'kept, guests' in now, f'an agent\'s input: an import with the uid of a stored event with guests is skipped ({r[0]}; {now})')
    # guests only in one occurrence (a recurrence override). No request of ours writes such an item, it comes from a
    # server: the item is written into the store as a sync leaves it (the stored file of a series, with the override added)
    r = maild({'op': 'ev-save', 'cal': CAL, 'event': ev('series', rrule='FREQ=DAILY;COUNT=5')})
    series = r[0][1].get('uid')
    store = os.path.join(home, '.local', 'share', 'lordos', 'mail', 'pim', CAL)
    path = next((os.path.join(store, l.split('\t')[0]) for l in open(os.path.join(store, 'meta')) if l.split('\t')[1:2] == [series]), None)
    check(bool(series and path and os.path.exists(path)), f'the person: a series, and its file in the store ({series})')
    text = open(path).read()
    override = ('BEGIN:VEVENT\r\n' f'UID:{series}\r\n' 'RECURRENCE-ID:20261212T144000Z\r\nDTSTART:20261212T150000Z\r\nDTEND:20261212T160000Z\r\nSUMMARY:series, one day with a guest\r\n'
                'ORGANIZER:mailto:ana@fixture.example\r\nATTENDEE;RSVP=TRUE:mailto:guest@partner.example\r\nEND:VEVENT\r\n')
    nl = '\r\n' if '\r\n' in text else '\n'
    with open(path, 'w', newline='') as f:
        f.write(text.replace('END:VCALENDAR', override.replace('\r\n', nl) + 'END:VCALENDAR'))
    ics3 = os.path.join(home, 'series.ics')
    with open(ics3, 'w') as f:
        f.write('BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//scenario//EN\r\n'
                f'BEGIN:VEVENT\r\nUID:{series}\r\nSUMMARY:imported over the series\r\nDTSTART:20261211T144000Z\r\nDTEND:20261211T154000Z\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n')
    r = maild({'hands': True, 'op': 'ev-save', 'cal': CAL, 'event': ev('series, renamed', uid=series, rrule='FREQ=DAILY;COUNT=5')},
              {'hands': True, 'op': 'ev-delete', 'cal': CAL, 'uid': series, 'occ': T0},
              {'hands': True, 'op': 'ev-delete', 'cal': CAL, 'uid': series, 'all': True},
              {'hands': True, 'op': 'todo-delete', 'list': CAL, 'uid': series},
              {'hands': True, 'op': 'ev-save', 'cal': second, 'from': CAL, 'event': ev('series, moved', uid=series)},
              (ics3, {'hands': True, 'op': 'ev-import', 'cal': CAL}),
              {'op': 'ev-list', 'from': T0 - 1000, 'to': T0 + 5 * 86400000})
    titles = sorted(set(e.get('title', '') for e in r[6][1].get('events', [])))
    check('series, one day with a guest' in titles, f'lord-maild reads the override with its guest ({titles})')
    names = ['a change to the series', 'deleting one occurrence', 'deleting the series', 'a reminder delete', 'a move to another calendar']
    for what, x in zip(names, r):
        check(refused(x) or (what == 'a reminder delete' and x[0] == 'err'), f'an agent\'s input, guests only in one occurrence: {what} is refused ({x})')
    check(r[5][0] == 'done' and r[5][1].get('added') == 0, f'an agent\'s input, guests only in one occurrence: an import over it is skipped ({r[5]})')
    check('series' in titles and 'series, renamed' not in titles and 'series, moved' not in titles and 'imported over the series' not in titles, f'the series is as it was ({titles})')
    r = maild({'op': 'ev-delete', 'cal': CAL, 'uid': series, 'all': True})
    check(r[0][0] == 'done', f'the person: the series is deleted ({r[0]})')
    r = maild({'op': 'cal-delete', 'id': second}, {'op': 'ev-delete', 'cal': CAL, 'uid': kept})
    check(r[0][0] == 'done' and r[1][0] == 'done', f'the person: the second calendar and the event with guests are removed ({r})')
finally:
    shutil.rmtree(home, ignore_errors=True)
print('mail-guests-scenario: ' + ('FAILED' if fails else 'passed'))
sys.exit(1 if fails else 0)
