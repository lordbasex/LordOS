#!/usr/bin/env python3
# screener_scenario.py — Mail's arrival rules while Mail is closed, end to end with the real lord-maild (a test tool, not
# part of `make test`: it listens on 127.0.0.1 and takes a minute). QA ws226, checklist 12.6: the first mail that
# arrived after "Screen new senders" was turned on stayed in the Inbox when Mail was closed.
#
# build/maild-cli plays lord-server (no desktop, no Mail window: that is "Mail closed") against the made-up servers of
# fake_mail_servers.py, in a temporary HOME. From server/, after `make build/maild-cli build/lord-maild`:
#   python3 tests/mail_fixture/screener_scenario.py
#   1. the account syncs its 14 synthetic messages; the rules are off: nothing is moved;
#   2. "tools-set" turns the screener on: none of the old mail is moved;
#   3. the FIRST message after that, from a sender never seen, goes to "To Approve"; one from an approved sender stays;
#   4. a sender is blocked (tools-set again, the rules were already on): the next message of theirs goes to Junk;
#   5. lord-maild is started again (the mark is in its own file): mail that came while it was down is sorted once, and
#      nothing older is touched.
# Exit 0 passed, 1 failed, 77 skipped (no binaries).
import json, os, re, shutil, subprocess, sys, tempfile, time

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
    if not ok:
        fails += 1


root = tempfile.mkdtemp(prefix='mail-screener-', dir='/var/tmp')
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
LOG = os.path.join(state, 'imap.log')


def log():
    try:
        return open(LOG, encoding='utf-8', errors='replace').read()
    except OSError:
        return ''


def wait_for(pattern, since=0, seconds=60):
    t0 = time.time()
    while time.time() - t0 < seconds:
        m = re.search(pattern, log()[since:])
        if m:
            return m
        time.sleep(0.3)
    return None


def deliver(name, sender, subject):
    d = os.path.join(state, 'incoming', 'INBOX')
    os.makedirs(d, exist_ok=True)
    with open(os.path.join(d, name + '.tmp'), 'w') as f:
        f.write(f'From: {sender}\nTo: Ana Demo <ana@fixture.example>\nSubject: {subject}\nDate: {time.strftime("%a, %d %b %Y %H:%M:%S +0000", time.gmtime())}\n'
                f'Message-ID: <{name}@scenario.example>\nMIME-Version: 1.0\nContent-Type: text/plain; charset=utf-8\n\nSynthetic.\n')
    os.rename(os.path.join(d, name + '.tmp'), os.path.join(d, name + '.eml'))


def maild(*reqs, wait=40):
    """lord-maild through maild-cli, kept running for `wait` seconds after its requests"""
    env = {'HOME': home, 'PATH': os.environ.get('PATH', ''), 'LANG': 'C.UTF-8'}
    return subprocess.Popen([CLI, *reqs, '--wait', str(wait)], env=env, cwd=SERVER, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)


APPROVED = ['maria@partner.example', 'olga@friends.example', 'news@shop.example', 'pablo@signed.example', 'sara@smime.example', 'deals@travel.example',
            'alert@paypa1-secure.example', 'billing@garnet-supplies.example', 'newsletter@openmaps.example']
tools = {'v': 1, 'screener': True, 'receipts': False, 'approved': APPROVED, 'blocked': [], 'vip': [], 'folders': {'fx': {'screen': 'To Approve', 'receipts': '', 'snoozed': ''}}, 'snoozed': []}
moves = lambda: re.findall(r'UID MOVE (\S+) "([^"]+)"', log())
try:
    print('1. the account syncs, the rules are off')
    p = maild(json.dumps({'op': 'auth', 'acct': 'fx', 'password': 'fixture'}), '--wait', '12',
              json.dumps({'op': 'create-folder', 'acct': 'fx', 'name': 'To Approve'}), '--wait', '4',
              json.dumps({'op': 'tools-set', 'tools': tools}), wait=45)
    check(wait_for(r'IDLE', 0, 60) is not None, 'the Inbox synced (lord-maild idles)')
    check(wait_for(r'CREATE "To Approve"', 0, 40) is not None, 'the screener\'s folder was made')
    time.sleep(8)                         # tools-set has been answered by now
    print('2. the screener was turned on: nothing that was there is moved')
    check(moves() == [], f'no old mail moved ({moves()})')
    print('3. the first mail after it')
    at = len(log())
    deliver('s1', 'Rita Stranger <rita@unknown-sender.example>', 'Hello from someone new')
    deliver('s2', 'Maria Lopez <maria@partner.example>', 'From a known sender')
    m = wait_for(r'UID MOVE (\S+) "To Approve"', at, 40)
    check(m is not None, 'the first message of a new sender went to To Approve (it stayed in the Inbox before)')
    time.sleep(3)
    check(len(moves()) == 1, f'and only that one: the approved sender\'s stayed ({moves()})')
    p.wait(60)
    print('4. a sender blocked while the rules are on')
    at = len(log())
    tools2 = dict(tools, blocked=['spammer@blocked.example'])
    p = maild(json.dumps({'op': 'auth', 'acct': 'fx', 'password': 'fixture'}), '--wait', '10', json.dumps({'op': 'tools-set', 'tools': tools2}), wait=30)
    check(wait_for(r'IDLE', at, 40) is not None, 'lord-maild is up again')
    time.sleep(12)
    at = len(log())
    n0 = len(moves())
    deliver('b1', 'Spammer <spammer@blocked.example>', 'Buy now')
    check(wait_for(r'UID MOVE (\S+) "Junk"', at, 40) is not None, 'the blocked sender\'s next message went to Junk')
    time.sleep(3)
    check(len(moves()) == n0 + 1, f'nothing else moved ({moves()[n0:]})')
    p.wait(60)
    print('5. lord-maild started again: the mark is its own, what came while it was down is sorted once')
    deliver('s3', 'Tomas Newman <tomas@second-stranger.example>', 'Came while Mail and its service were down')
    time.sleep(2)
    at = len(log())
    n0 = len(moves())
    p = maild(json.dumps({'op': 'auth', 'acct': 'fx', 'password': 'fixture'}), wait=25)
    check(wait_for(r'UID MOVE (\S+) "To Approve"', at, 40) is not None, 'the message that came meanwhile went to To Approve')
    time.sleep(4)
    check(len(moves()) == n0 + 1, f'and nothing older was sorted again ({moves()[n0:]})')
    p.wait(60)
    t = open(os.path.join(home, '.local/share/lordos/mail/tools.json')).read() if os.path.exists(os.path.join(home, '.local/share/lordos/mail/tools.json')) else ''
    check('"marks":{"fx":[' in t, 'the mark is in lord-maild\'s own file')
finally:
    srv.terminate()
    shutil.rmtree(root, ignore_errors=True)
print('mail-screener-scenario: ' + ('FAILED' if fails else 'passed'))
sys.exit(1 if fails else 0)
