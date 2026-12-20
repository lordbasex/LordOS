#!/usr/bin/env python3
# trash_scenario.py — a mail delete under an AI agent's input, end to end with the real lord-maild (a test tool, never
# installed). QA Round 15 (HC-1 sweep): Mail's Delete in the Trash removes for good, with no confirmation; while an
# agent owns the input lord-server marks every "delete" (mail/mailkeys.h mail_agent_mark) and lord-maild refuses the
# one that would remove for good (maild.c): in the Trash, in an account without one, or asked "permanent". A delete
# anywhere else still goes to the Trash, the agent's too.
#
# build/maild-cli plays lord-server against the made-up IMAP server of fake_mail_servers.py, in a temporary HOME. From
# server/, after `make build/maild-cli build/lord-maild`:
#   python3 tests/mail_fixture/trash_scenario.py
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


root = tempfile.mkdtemp(prefix='mail-trash-', dir='/var/tmp')
state, home = os.path.join(root, 'fx'), os.path.join(root, 'home')
subprocess.run([sys.executable, os.path.join(HERE, 'make_fixture.py'), state], check=True, capture_output=True)
srv = subprocess.Popen([sys.executable, os.path.join(HERE, 'fake_mail_servers.py'), '--state', state], stdout=subprocess.PIPE, text=True)
srv.stdout.readline()
ip, sp, fp = open(os.path.join(state, 'ports')).read().split()
os.makedirs(os.path.join(home, '.config/lordos/mail'))
with open(os.path.join(home, '.config/lordos/mail/accounts.json'), 'w') as f:
    json.dump({'accounts': [{'id': 'fx', 'kind': 'mail', 'name': 'Fixture', 'email': 'ana@fixture.example', 'user': 'ana@fixture.example',
                             'imap': {'host': 'localhost', 'port': int(ip), 'security': 'ssl'}, 'smtp': {'host': 'localhost', 'port': int(sp), 'security': 'ssl'},
                             'trust': {'imap': fp, 'smtp': fp}}], 'notify': False}, f)


def imap_log():
    try:
        return open(os.path.join(state, 'imap.log'), encoding='utf-8', errors='replace').read()
    except OSError:
        return ''


def maild(*reqs):
    """lord-maild's answers to the requests after the sign-in (and a wait for the folders), in order: ('done' | 'err', data)"""
    env = {'HOME': home, 'PATH': os.environ.get('PATH', ''), 'LANG': 'C.UTF-8'}
    args = [json.dumps({'op': 'auth', 'acct': 'fx', 'password': 'fixture'}), '--wait', '12']
    for r in reqs:
        args += [json.dumps(r), '--wait', '3']
    p = subprocess.run([CLI, *args, '--wait', '4'], env=env, cwd=SERVER, capture_output=True, text=True, timeout=120)
    out = {}
    for line in p.stdout.split('\n'):
        m = re.match(r'\[[^\]]*\] (\[.*\])$', line)
        for x in json.loads(m.group(1)) if m else []:
            if x.get('type') in ('done', 'err') and x.get('id'):
                out[x['id']] = (x['type'], x.get('data') or {})
    return [out.get(i + 2, ('none', {})) for i in range(len(reqs))]


refused = lambda r: r[0] == 'err' and r[1].get('error') == 'hands.refused'
try:
    r = maild({'hands': True, 'op': 'delete', 'acct': 'fx', 'folder': 'Trash', 'uids': [1]},
              {'hands': True, 'op': 'delete', 'acct': 'fx', 'folder': 'INBOX', 'uids': [1], 'permanent': True},
              {'hands': True, 'op': 'delete', 'acct': 'fx', 'folder': 'INBOX', 'uids': [2]},
              {'op': 'delete', 'acct': 'fx', 'folder': 'Trash', 'uids': [2]})
    check(refused(r[0]), f'an agent\'s input: a delete in the Trash (for good) is refused ({r[0]})')
    check(refused(r[1]), f'an agent\'s input: a delete asked "permanent" is refused ({r[1]})')
    check(r[2][0] == 'done', f'an agent\'s input: a delete in the Inbox goes on ({r[2]})')
    log = imap_log()
    check(re.search(r'UID MOVE 2 "?Trash"?', log) is not None, 'and it went to the Trash')
    check(not refused(r[3]) and r[3][0] != 'none', f'the person\'s own delete in the Trash is not refused ({r[3]})')
    check(re.search(r'UID (?:MOVE|STORE|EXPUNGE) 1\b', log) is None, 'nothing was done to the refused messages')
finally:
    srv.terminate()
    shutil.rmtree(root, ignore_errors=True)
print('mail-trash-scenario: ' + ('FAILED' if fails else 'passed'))
sys.exit(1 if fails else 0)
