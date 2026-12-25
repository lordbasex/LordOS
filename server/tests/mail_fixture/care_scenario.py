#!/usr/bin/env python3
# care_scenario.py — Inbox Care by account, a sender's mail to the Trash and the disk use of each account, end to end with
# the real lord-maild (a test tool, never installed; GitHub #449). Two accounts on two made-up IMAP servers get the same
# newsletter: "unsub-suggest" answers one entry for each account with that account's count; the requests of "Delete
# Mail…" (apps/mail/caremodel.js: "list", then "move" to the Trash) and of its Undo reach only that account's server,
# with no \Deleted and no EXPUNGE; a move to a Trash that isn't there changes nothing, with the server's MOVE or without it; "disk-use" says what each folder
# takes, as the files of the cache do.
#
# build/maild-cli plays lord-server against fake_mail_servers.py on 127.0.0.1, in a temporary HOME. From server/, after
# `make build/maild-cli build/lord-maild`:
#   python3 tests/mail_fixture/care_scenario.py
# Exit 0 passed, 1 failed, 77 skipped (no binaries).
import json, os, re, shutil, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
SERVER = os.path.abspath(os.path.join(HERE, '..', '..'))
CLI = os.path.join(SERVER, 'build/maild-cli')
if not os.path.exists(CLI) or not os.path.exists(os.path.join(SERVER, 'build/lord-maild')):
    print('skipped: needs build/maild-cli and build/lord-maild')
    sys.exit(77)

fails = 0


def check(ok, what):
    global fails
    print(('  ok    ' if ok else '  FAIL  ') + what)
    fails += 0 if ok else 1


root = tempfile.mkdtemp(prefix='mail-care-', dir='/var/tmp')
home = os.path.join(root, 'home')
os.makedirs(os.path.join(home, '.config/lordos/mail'))
servers, accounts = [], []


def letter(state, k, who, addr, subject, age, bulk=True):
    d = os.path.join(state, 'boxes', 'INBOX')
    os.makedirs(d, exist_ok=True)
    head = f'From: {who} <{addr}>\nTo: Ana <ana@fixture.example>\nSubject: {subject}\nMessage-ID: <{k}@fixture.example>\nX-Fixture-Age-Hours: {age}\n'
    if bulk:
        head += 'List-Id: <weekly.shop.example>\nPrecedence: bulk\n'
    with open(os.path.join(d, f'{k:03}-m.eml'), 'w') as f:
        f.write(head + 'Content-Type: text/plain\n\n' + 'Offers of the week.\n' * 40)


def account(aid, news, *args):
    state = os.path.join(root, aid)
    for i in range(news):
        # the sender's own capitals change: it is the same address
        letter(state, i, 'Shop Weekly', 'News@Shop.example' if i % 2 else 'news@shop.example', f'Offers {i}', 24 + i)
    letter(state, 90, 'Olga Ruiz', 'olga@friends.example', 'Dinner', 5, bulk=False)
    srv = subprocess.Popen([sys.executable, os.path.join(HERE, 'fake_mail_servers.py'), '--state', state, *args], stdout=subprocess.PIPE, text=True)
    srv.stdout.readline()
    servers.append(srv)
    ip, sp, fp = open(os.path.join(state, 'ports')).read().split()
    accounts.append({'id': aid, 'kind': 'mail', 'name': aid, 'email': f'ana@{aid}.example', 'user': f'ana@{aid}.example',
                     'imap': {'host': 'localhost', 'port': int(ip), 'security': 'ssl'}, 'smtp': {'host': 'localhost', 'port': int(sp), 'security': 'ssl'},
                     'trust': {'imap': fp, 'smtp': fp}})


def imap_log(aid):
    try:
        return open(os.path.join(root, aid, 'imap.log'), encoding='utf-8', errors='replace').read()
    except OSError:
        return ''


def maild(*reqs):
    """the answers to the requests after both sign-ins, in order: ('done' | 'err' | 'none', data)"""
    env = {'HOME': home, 'PATH': os.environ.get('PATH', ''), 'LANG': 'C.UTF-8'}
    args = [json.dumps({'op': 'auth', 'acct': a['id'], 'password': 'fixture'}) for a in accounts] + ['--wait', '12']
    for r in reqs:
        args += [json.dumps(r), '--wait', '2']
    p = subprocess.run([CLI, *args], env=env, cwd=SERVER, capture_output=True, text=True, timeout=180)
    out = {}
    for line in p.stdout.split('\n'):
        m = re.match(r'\[[^\]]*\] (\[.*\])$', line)
        for x in json.loads(m.group(1)) if m else []:
            if x.get('type') in ('done', 'err') and x.get('id'):
                out[x['id']] = (x['type'], x.get('data') or {})
    return [out.get(i + 1 + len(accounts), ('none', {})) for i in range(len(reqs))]


def du(path):
    return sum(os.lstat(os.path.join(d, n)).st_blocks * 512 for d, ds, fs in os.walk(path) for n in ds + fs)


LIST = lambda acct, folder: {'op': 'list', 'acct': acct, 'folder': folder, 'threaded': False, 'filter': 'all', 'offset': 0, 'count': 500}
of = lambda r: [i['uid'] for i in r[1].get('items', []) if i['email'].lower() == 'news@shop.example']
try:
    account('one', 6)
    account('two', 5, '--no-move')
    with open(os.path.join(home, '.config/lordos/mail/accounts.json'), 'w') as f:
        json.dump({'accounts': accounts, 'notify': False}, f)
    r = maild({'op': 'unsub-suggest'}, LIST('one', 'INBOX'), {'op': 'disk-use'})
    got = [(i['acct'], i['email'].lower(), i['count']) for i in r[0][1].get('items', [])]
    check(got == [('one', 'news@shop.example', 6), ('two', 'news@shop.example', 5)], f'the same list in two accounts: an entry and a count for each ({got})')
    uids = of(r[1])
    check(len(uids) == 6, f'account one has the sender\'s 6 messages ({uids})')
    use = {a['id']: a for a in r[2][1].get('accounts', [])}
    check(r[2][0] == 'done' and set(use) == {'one', 'two'}, f'disk-use: each mail account ({r[2][0]} {sorted(use)})')
    if set(use) == {'one', 'two'}:
        inbox = next(f for f in use['one']['folders'] if f['special'] == 'inbox')
        check(inbox['n'] == 7 and inbox['bytes'] > 0 and use['one']['bytes'] >= sum(f['bytes'] for f in use['one']['folders']), f'the Inbox has its messages and its bytes ({inbox}, {use["one"]["bytes"]})')
        real = du(os.path.join(home, '.local/share/lordos/mail/one'))
        check(use['one']['bytes'] == real, f'the account\'s bytes are its files\' ({use["one"]["bytes"]} = {real})')

    r = maild({'op': 'move', 'acct': 'one', 'folder': 'INBOX', 'uids': uids, 'to': 'No such Trash'}, LIST('one', 'INBOX'),
              {'op': 'move', 'acct': 'one', 'folder': 'INBOX', 'uids': uids, 'to': 'Trash'}, LIST('one', 'INBOX'), LIST('one', 'Trash'), {'op': 'unsub-suggest'})
    check(r[0][0] == 'err' and len(of(r[1])) == 6, f'a move to a Trash that isn\'t there is refused and nothing leaves ({r[0]}, {len(of(r[1]))})')
    check(r[2][0] == 'done' and not of(r[3]) and len(r[3][1]['items']) == 1, f'moved: the other sender\'s mail stays ({r[2]}, {[i["email"] for i in r[3][1].get("items", [])]})')
    there = of(r[4])
    check(len(there) == 6, f'all 6 are in the Trash ({there})')
    got = [(i['acct'], i['count']) for i in r[5][1].get('items', [])]
    check(got == [('two', 5)], f'only the other account\'s is left to suggest ({got})')
    log = imap_log('one')
    check(re.search(r'UID MOVE [0-9:,]+ "?Trash"?', log) is not None and not re.search(r'STORE .*Deleted|EXPUNGE', log),
          'the server was asked for a move to the Trash; nothing was marked deleted or expunged')
    check(not re.search(r'UID (?:MOVE|COPY|STORE|EXPUNGE)', imap_log('two')), 'the other account\'s server was asked for no change')
    r = maild({'op': 'move', 'acct': 'one', 'folder': 'Trash', 'uids': there, 'to': 'INBOX'}, LIST('one', 'Trash'), LIST('one', 'INBOX'))
    check(r[0][0] == 'done' and not of(r[1]) and len(of(r[2])) == 6, f'Undo: back in the Inbox ({r[0]}, {len(of(r[2]))})')
    # a server without MOVE: COPY, and only what was copied is taken out of the Inbox
    two = of(maild(LIST('two', 'INBOX'))[0])
    r = maild({'op': 'move', 'acct': 'two', 'folder': 'INBOX', 'uids': two, 'to': 'No such Trash'}, LIST('two', 'INBOX'))
    log = imap_log('two')
    check(len(two) == 5 and r[0][0] == 'err' and of(r[1]) == two and 'UID COPY' in log and not re.search(r'STORE .*Deleted|EXPUNGE', log),
          f'without MOVE, a Trash that isn\'t there: the copy is refused, and nothing is marked deleted or expunged ({r[0]})')
    r = maild({'op': 'move', 'acct': 'two', 'folder': 'INBOX', 'uids': two, 'to': 'Trash'}, LIST('two', 'INBOX'), LIST('two', 'Trash'))
    check(r[0][0] == 'done' and not of(r[1]) and len(r[1][1]['items']) == 1 and len(of(r[2])) == 5, f'without MOVE: all 5 are in the Trash, the other sender\'s mail stays ({r[0]}, {len(of(r[2]))})')
finally:
    for s in servers:
        s.terminate()
    shutil.rmtree(root, ignore_errors=True)
print('mail-care-scenario: ' + ('FAILED' if fails else 'passed'))
sys.exit(1 if fails else 0)
