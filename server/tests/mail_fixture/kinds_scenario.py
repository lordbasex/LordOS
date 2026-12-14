#!/usr/bin/env python3
# kinds_scenario.py — a calendar's requests only reach calendars and an address book's only address books (pim.c
# coll_of): each names its collection by id, and the broker gives each app its own requests, not its own collections.
# Against the real lord-maild through build/maild-cli (a test tool, never installed), local collections in a temporary
# home: no account, no network. Exit 0 passed, 1 failed, 77 skipped (no binaries).
import json, os, re, shutil, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
SERVER = os.path.abspath(os.path.join(HERE, '..', '..'))
CLI = os.path.join(SERVER, 'build', 'maild-cli')
if not os.path.exists(CLI) or not os.path.exists(os.path.join(SERVER, 'build', 'lord-maild')):
    print('skipped: needs build/maild-cli and build/lord-maild')
    sys.exit(77)
home = tempfile.mkdtemp(prefix='kinds-scenario-')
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


T0, T1 = 1797000000000, 1797003600000
err = lambda r: r[0] == 'err'


def state():
    r = maild({'op': 'ev-list', 'from': T0 - 1000, 'to': T1 + 1000}, {'op': 'todo-list'}, {'op': 'contact-list'}, {'op': 'cal-list'}, {'op': 'book-list'})
    return (sorted(e.get('title', '') for e in r[0][1].get('events', [])), sorted(t.get('title', '') for t in r[1][1].get('todos', [])),
            sorted(c.get('fn', '') for c in r[2][1].get('contacts', [])), sorted(c.get('name', '') for c in r[3][1].get('cals', [])),
            sorted(c.get('name', '') for c in r[4][1].get('books', [])))


try:
    r = maild({'op': 'cal-create', 'name': 'Work', 'todos': True, 'events': True}, {'op': 'book-create', 'name': 'People'})
    cal, book = r[0][1].get('uid'), r[1][1].get('uid')
    check(r[0][0] == 'done' and r[1][0] == 'done' and bool(cal and book), f'a calendar and an address book ({r})')
    r = maild({'op': 'ev-save', 'cal': cal, 'event': {'title': 'meeting', 'start': T0, 'end': T1}},
              {'op': 'todo-save', 'list': cal, 'todo': {'title': 'buy bread'}},
              {'op': 'contact-save', 'book': book, 'contact': {'fn': 'Ana Fixture', 'emails': [{'value': 'ana@fixture.example'}]}})
    ev, todo, person = r[0][1].get('uid'), r[1][1].get('uid'), r[2][1].get('uid')
    check(all(x[0] == 'done' for x in r) and bool(ev and todo and person), f'an event, a reminder and a contact ({r})')
    before = state()
    check(before[0] == ['meeting'] and before[1] == ['buy bread'] and before[2] == ['Ana Fixture'] and 'Work' in before[3] and 'People' in before[4], f'they are there ({before})')

    ics = os.path.join(home, 'in.ics')
    with open(ics, 'w') as f:
        f.write('BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//scenario//EN\r\nBEGIN:VEVENT\r\nUID:imp@scenario.example\r\nSUMMARY:imported\r\n'
                'DTSTART:20261211T144500Z\r\nDTEND:20261211T150000Z\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n')
    vcf = os.path.join(home, 'in.vcf')
    with open(vcf, 'w') as f:
        f.write('BEGIN:VCARD\r\nVERSION:3.0\r\nUID:imp-card@scenario.example\r\nFN:Imported Card\r\nEMAIL:card@fixture.example\r\nEND:VCARD\r\n')

    # an address book's requests naming the calendar
    r = maild({'op': 'contact-delete', 'book': cal, 'uid': ev},
              {'op': 'contact-delete', 'book': cal, 'uid': todo},
              {'op': 'contact-save', 'book': cal, 'contact': {'uid': ev, 'fn': 'Over The Event'}},
              (vcf, {'op': 'contact-import', 'book': cal}),
              {'op': 'contact-photo', 'book': cal, 'uid': ev},
              {'op': 'book-update', 'id': cal, 'name': 'Renamed by Contacts'},
              {'op': 'book-delete', 'id': cal})
    names = ['contact-delete of an event', 'contact-delete of a reminder', 'contact-save', 'contact-import', 'contact-photo', 'book-update', 'book-delete']
    for what, x in zip(names, r):
        check(err(x), f'an address book request naming a calendar is refused: {what} ({x})')
    check(state() == before, f'the calendar is as it was ({state()})')

    # a calendar's requests naming the address book
    r = maild({'op': 'ev-delete', 'cal': book, 'uid': person},
              {'op': 'todo-delete', 'list': book, 'uid': person},
              {'op': 'ev-save', 'cal': book, 'event': {'uid': person, 'title': 'over the contact', 'start': T0, 'end': T1}},
              {'op': 'todo-save', 'list': book, 'todo': {'uid': person, 'title': 'over the contact'}},
              {'op': 'cal-update', 'id': book, 'name': 'Renamed by Calendar'},
              {'op': 'cal-delete', 'id': book})
    names = ['ev-delete', 'todo-delete', 'ev-save', 'todo-save', 'cal-update', 'cal-delete']
    for what, x in zip(names, r):
        check(err(x), f'a calendar request naming an address book is refused: {what} ({x})')
    check(state() == before, f'the address book is as it was ({state()})')
    # a move (ev-save with "from") takes its item out of the collection it names: never out of an address book
    r = maild({'op': 'ev-save', 'cal': cal, 'from': book, 'event': {'uid': person, 'title': 'moved out of the book', 'start': T0, 'end': T1}})
    now = state()
    check(now[2] == before[2], f'a move that names an address book as where it comes from leaves the contact ({r[0]}; {now[2]})')
    r = maild({'op': 'ev-delete', 'cal': cal, 'uid': person})
    r = maild({'op': 'todo-save', 'list': cal, 'from': book, 'todo': {'uid': person, 'title': 'moved out of the book'}})
    check(state()[2] == before[2], f'nor does a reminder moved from it ({r[0]})')
    r = maild({'op': 'todo-delete', 'list': cal, 'uid': person})
    # reading: a list that names the other kind is empty
    r = maild({'op': 'contact-list', 'book': cal}, {'op': 'ev-list', 'from': T0 - 1000, 'to': T1 + 1000, 'cals': [book]}, {'op': 'todo-list', 'lists': [book]})
    check(r[0][1].get('contacts') == [] and r[1][1].get('events') == [] and r[2][1].get('todos') == [], f'a list that names the other kind of collection is empty ({r})')
    # a real move, between two calendars, still takes the item out of the one it comes from
    r = maild({'op': 'cal-create', 'name': 'Other', 'todos': True, 'events': True})
    other = r[0][1].get('uid')
    r = maild({'op': 'ev-save', 'cal': other, 'from': cal, 'event': {'uid': ev, 'title': 'meeting', 'start': T0, 'end': T1}},
              {'op': 'todo-save', 'list': other, 'from': cal, 'todo': {'uid': todo, 'title': 'buy bread'}},
              {'op': 'ev-list', 'from': T0 - 1000, 'to': T1 + 1000, 'cals': [cal]}, {'op': 'ev-list', 'from': T0 - 1000, 'to': T1 + 1000, 'cals': [other]},
              {'op': 'todo-list', 'lists': [cal]}, {'op': 'todo-list', 'lists': [other]})
    check(r[0][0] == 'done' and r[1][0] == 'done' and r[2][1].get('events') == [] and len(r[3][1].get('events', [])) == 1 and r[4][1].get('todos') == [] and len(r[5][1].get('todos', [])) == 1,
          f'a move between two calendars takes the event and the reminder out of the first ({r[0]}, {r[1]})')
    r = maild({'op': 'ev-save', 'cal': cal, 'from': other, 'event': {'uid': ev, 'title': 'meeting', 'start': T0, 'end': T1}},
              {'op': 'todo-save', 'list': cal, 'from': other, 'todo': {'uid': todo, 'title': 'buy bread'}}, {'op': 'cal-delete', 'id': other})
    check(all(x[0] == 'done' for x in r) and state() == before, f'and back ({state()})')
    # an import that names an address book goes to the default calendar, as one that names none does
    r = maild((ics, {'op': 'ev-import', 'cal': book}), {'op': 'contact-list'})
    check(r[0][0] == 'done' and sorted(c.get('fn', '') for c in r[1][1].get('contacts', [])) == before[2], f'an event import naming an address book puts nothing in it: it goes to the default calendar ({r[0]})')

    # and each still does its own
    r = maild({'op': 'cal-update', 'id': cal, 'name': 'Work 2'}, {'op': 'book-update', 'id': book, 'name': 'People 2'},
              (vcf, {'op': 'contact-import', 'book': book}), (ics, {'op': 'ev-import', 'cal': cal}),
              {'op': 'ev-delete', 'cal': cal, 'uid': ev}, {'op': 'todo-delete', 'list': cal, 'uid': todo}, {'op': 'contact-delete', 'book': book, 'uid': person})
    check(all(x[0] == 'done' for x in r), f'each kind of request on its own kind of collection goes on ({r})')
    now = state()
    check(now[0] == ['imported', 'imported'] and now[1] == [] and now[2] == ['Imported Card'] and 'Work 2' in now[3] and 'People 2' in now[4], f'and did what it says ({now})')
    r = maild({'op': 'cal-delete', 'id': cal}, {'op': 'book-delete', 'id': book})
    now = state()
    check(r[0][0] == 'done' and r[1][0] == 'done' and 'Work 2' not in now[3] and 'People 2' not in now[4], f'a calendar and an address book are removed by their own request ({r})')
finally:
    shutil.rmtree(home, ignore_errors=True)
print('mail-kinds-scenario: ' + ('FAILED' if fails else 'passed'))
sys.exit(1 if fails else 0)
