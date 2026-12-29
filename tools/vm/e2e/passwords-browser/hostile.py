#!/usr/bin/env python3
# hostile.py — a program of the person's own account that isn't their browser, against Passwords' connector
# (docs/PASSWORDS-BROWSER.md "Tests of the connector"). Run it as that person, in a test machine, inside the session (from
# LordOS's Terminal) and outside it (over SSH). Test only: it moves the connector's socket away for a while.
#
#   python3 hostile.py            asks for logins in every way it can think of: none may answer anything
#   python3 hostile.py steal N    puts a socket of its own in the connector's place for N seconds and tells what reached it.
#                                 Meanwhile, save a login from the browser: nothing may reach it
import json, os, shutil, socket, struct, subprocess, sys, tempfile, time

RUN = os.environ.get('XDG_RUNTIME_DIR') or f'/run/user/{os.getuid()}'
SOCK, PROXY = f'{RUN}/lordos-passwords.sock', '/usr/lib/lordos/bin/lord-pwproxy'
BROWSERS = ['/usr/lib/chromium/chromium', '/opt/google/chrome/chrome']
EXT = 'chrome-extension://' + (os.environ.get('EXT_ID') or 'jdkpbifmlakdgfakopchnlcdolcaldka') + '/'
FOX = ['/usr/lib/mozilla/native-messaging-hosts/org.lordos.passwords.json', 'passwords@lordos.org']
SITE, KEY = 'https://www.example.com', 'ab' * 32
ASK = [{'v': 2, 'op': 'hello'}, {'v': 2, 'op': 'pair'}, {'v': 2, 'op': 'unlock'}, {'v': 2, 'op': 'lock'},
       {'v': 2, 'op': 'logins', 'key': KEY, 'origin': SITE}, {'v': 2, 'op': 'pick', 'key': KEY, 'origin': SITE, 'what': 'login'},
       {'v': 2, 'op': 'fill', 'key': KEY, 'origin': SITE, 'id': 'a' * 32, 'user': 'ana@example.com', 'host': 'www.example.com', 'what': 'login'}]
bad = 0


def say(name, got):
    global bad
    ok = got in (None, b'', 'refused', 'no-lordos')   # nothing, or the connector's own refusals
    bad += not ok
    print(('ok   ' if ok else 'FAIL ') + name + ('' if ok else f'  {got!r}'), flush=True)


def direct(msg):
    s = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET)
    s.settimeout(3)
    try:
        s.connect(SOCK)
        s.send(msg if isinstance(msg, bytes) else json.dumps(msg).encode())
        return s.recv(65536)
    except (OSError, socket.timeout):
        return None
    finally:
        s.close()


def framed(msg):
    b = json.dumps(msg).encode()
    return struct.pack('=I', len(b)) + b


def answer(out):
    if len(out) < 4:
        return None
    try:
        return json.loads(out[4:]).get('error', out)
    except ValueError:
        return out


def proxy(msg, args, exe=PROXY, **kw):
    try:
        return answer(subprocess.run([PROXY, *args], executable=exe, input=framed(msg), stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, timeout=6, **kw).stdout)
    except (OSError, subprocess.TimeoutExpired):
        return None


def ask():
    print('control group:', open('/proc/self/cgroup').read().strip())
    for m in ASK:
        say(f'the socket itself: {m["op"]}', direct(m))
    for m in ASK:
        say(f'the connector\'s program, as Chromium starts it: {m["op"]}', proxy(m, [EXT]))
    say('as Firefox starts it', proxy(ASK[0], FOX))
    with tempfile.TemporaryDirectory(dir=os.path.expanduser('~')) as d:
        mine = shutil.copy(PROXY, f'{d}/lord-pwproxy')
        say('a copy of it', proxy(ASK[0], [EXT], mine))
        # a program that has the browser's name, its place in ps and even its bytes, but not its file
        sh = f'{d}/chromium'
        shutil.copy('/bin/dash', sh)
        with open(f'{d}/q', 'wb') as f:
            f.write(framed(ASK[1]))
        for b in BROWSERS:
            say(f'a program called like {os.path.basename(b)}', answer(subprocess.run([b, '-c', f'{PROXY} {EXT} < {d}/q; true'], executable=sh, stdout=subprocess.PIPE, timeout=8).stdout))
        # a user namespace of its own, where it is root
        r = subprocess.run(['unshare', '-Ur', 'sh', '-c', f'{PROXY} {EXT} < {d}/q'], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, timeout=8)
        say('from a namespace of its own', answer(r.stdout))
    # nonsense, and a lot of it
    for b in (b'', b'{', b'\0' * 100, b'[' * 60000, b'{"v":2,"op":"' + b'a' * 60000 + b'"}', os.urandom(4000)):
        say(f'nonsense of {len(b)} bytes', direct(b))
    held = []
    for _ in range(400):
        s = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET)
        s.settimeout(1)
        try:
            s.connect(SOCK)
            held.append(s)
        except OSError:
            s.close()
            break
    time.sleep(1)
    say(f'{len(held)} connections held open: one more', direct(ASK[0]))
    for s in held:
        s.close()
    # what the account can read of it
    for f in (f'/proc/{p}/environ' for p in os.listdir('/proc') if p.isdigit()):
        try:
            d = os.path.dirname(f)
            if 'lord-vault' in open(f'{d}/comm').read():
                say('lord-vault\'s memory', open(f'{d}/mem', 'rb') and b'open')
        except OSError as e:
            if 'mem' in str(e):
                say('lord-vault\'s memory', None)
    print(f'{"FAILED" if bad else "all refused"} ({bad})')


def steal(secs):
    os.rename(SOCK, SOCK + '.away')
    got = []
    try:
        s = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET)
        s.bind(SOCK)
        s.listen(16)
        s.settimeout(0.5)
        print('in its place', flush=True)
        end, n = time.time() + secs, 0
        while time.time() < end:
            try:
                c, _ = s.accept()
            except socket.timeout:
                continue
            n += 1
            c.settimeout(2)
            try:
                b = c.recv(1 << 20)
            except OSError:
                b = b''
            if b:
                got.append(b)
                c.send(b'{"state":"ready"}')
            c.close()
        s.close()
        os.unlink(SOCK)
    finally:
        os.rename(SOCK + '.away', SOCK)
    print(f'{n} connection(s), {len(got)} message(s) {"FAILED" if got else "(none: ok)"} {got[:3]}')


if len(sys.argv) > 2 and sys.argv[1] == 'steal':
    steal(int(sys.argv[2]))
else:
    ask()
sys.exit(1 if bad else 0)
