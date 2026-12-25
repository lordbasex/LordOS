#!/usr/bin/env python3
# fake_mail_servers.py — a made-up IMAP server and a made-up SMTP server on 127.0.0.1 for Mail's QA (a test tool, never
# installed): the real lord-maild talks to them over TLS with a self-signed certificate whose fingerprint the test's
# accounts.json trusts (docs/MAIL.md "Certificates"). Only synthetic messages: the .eml files of STATE/boxes/<Folder>/
# (sorted by name; ",S" in a name = already read) and, with --bulk Folder:N, N generated ones. Nothing leaves this
# computer: the SMTP server keeps what it is given in STATE/smtp/ and relays nothing.
#
#   fake_mail_servers.py --state DIR [--imap-port P] [--smtp-port Q] [--bulk Big:10000]
#     DIR/cert.pem, DIR/key.pem   made on the first run (openssl), CN=localhost
#     DIR/ports                   "imap smtp sha256-fingerprint" once both listen
#     DIR/incoming/<Folder>/*.eml a file put here is delivered (EXISTS to whoever idles) within a second
#     DIR/imap.log, DIR/smtp.log  every command (never a password), every message accepted
# Stopping it (SIGTERM) is the test's "no network": the ports refuse connections, the machine's network is untouched.
import argparse, base64, hashlib, os, re, signal, socket, ssl, subprocess, sys, threading, time
from email.utils import formatdate

LOCK = threading.RLock()
BOXES = {}          # name -> {'uidvalidity', 'uidnext', 'msgs': [ {uid, flags:set, date, raw|gen} ], 'special'}
STATE = '.'
MOVE = ' MOVE'      # '' with --no-move
SPECIAL = {'Sent': '\\Sent', 'Drafts': '\\Drafts', 'Trash': '\\Trash', 'Junk': '\\Junk', 'Archive': '\\Archive'}


def log(name, line):
    with LOCK:
        with open(os.path.join(STATE, name), 'a', encoding='utf-8', errors='replace') as f:
            f.write(f'{time.strftime("%H:%M:%S")} {line}\n')


def box(name, create=False):
    key = 'INBOX' if name.upper() == 'INBOX' else name
    if key not in BOXES and create:
        BOXES[key] = {'uidvalidity': 1700000000 + len(BOXES), 'uidnext': 1, 'msgs': []}
    return BOXES.get(key)


def add(b, raw=None, flags=(), date=None, gen=None):
    m = {'uid': b['uidnext'], 'flags': set(flags), 'date': date or time.time(), 'raw': raw, 'gen': gen}
    b['uidnext'] += 1
    b['msgs'].append(m)
    return m


def raw_of(m):
    return m['raw'] if m['raw'] is not None else m['gen'](m['uid'])


NAMES = ['Nimbus Networks', 'Garnet Payments', 'Olga Ruiz', 'Shop Weekly', 'Build Robot', 'Marcos Diaz', 'City Library']
SUBJ = ['Migration proposal', 'Your subscription was paid', 'Dinner on Friday?', 'This week offers', 'Build passed', 'Budget review', 'Your loan is due soon']


def bulk_gen(t0):
    def gen(uid):
        i = uid % len(NAMES)
        addr = NAMES[i].lower().replace(' ', '.') + '@bulk.example'
        return (f'From: {NAMES[i]} <{addr}>\r\nTo: Ana Demo <ana@fixture.example>\r\nSubject: {SUBJ[uid % len(SUBJ)]} #{uid}\r\n'
                f'Date: {formatdate(t0 - (10001 - uid) * 600)}\r\nMessage-ID: <bulk-{uid}@bulk.example>\r\nMIME-Version: 1.0\r\n'
                f'Content-Type: text/plain; charset=utf-8\r\n\r\nHello Ana,\r\n\r\nThis is synthetic message number {uid} of the long folder.\r\n'
                f'Nothing here is real.\r\n').encode()
    return gen


def load(bulk):
    for name in ('INBOX', 'Sent', 'Drafts', 'Trash', 'Junk', 'Archive'):
        box(name, True)
    root = os.path.join(STATE, 'boxes')
    for name in sorted(os.listdir(root)) if os.path.isdir(root) else []:
        b = box(name, True)
        for fn in sorted(os.listdir(os.path.join(root, name))):
            if not fn.endswith('.eml'):
                continue
            raw = open(os.path.join(root, name, fn), 'rb').read().replace(b'\r\n', b'\n').replace(b'\n', b'\r\n')
            m = re.search(rb'^X-Fixture-Age-Hours:\s*([0-9.]+)', raw, re.M)
            add(b, raw, {'\\Seen'} if ',S' in fn else (), time.time() - float(m.group(1)) * 3600 if m else None)
    for spec in bulk:
        name, n = spec.split(':')
        b = box(name, True)
        t0 = time.time()
        g = bulk_gen(t0)
        for k in range(int(n)):
            add(b, None, {'\\Seen'} if k % 4 else (), t0 - (int(n) - k) * 600, g)


def deliver():
    """files dropped in STATE/incoming/<Folder>/ become messages; True when something came"""
    root = os.path.join(STATE, 'incoming')
    got = False
    if not os.path.isdir(root):
        return False
    with LOCK:
        for name in sorted(os.listdir(root)):
            d = os.path.join(root, name)
            if not os.path.isdir(d):
                continue
            for fn in sorted(os.listdir(d)):
                if not fn.endswith('.eml'):
                    continue
                p = os.path.join(d, fn)
                raw = open(p, 'rb').read().replace(b'\r\n', b'\n').replace(b'\n', b'\r\n')
                os.remove(p)
                add(box(name, True), raw)
                log('imap.log', f'delivered {fn} to {name}')
                got = True
    return got


def uid_set(spec, b):
    top = b['msgs'][-1]['uid'] if b['msgs'] else 0
    want = []
    for part in spec.split(','):
        if ':' in part:
            lo, hi = part.split(':', 1)
            lo = top if lo == '*' else int(lo)
            hi = top if hi == '*' else int(hi)
            if lo > hi:
                lo, hi = hi, lo
            want.append((lo, hi))
        elif part:
            v = top if part == '*' else int(part)
            want.append((v, v))
    return [(i + 1, m) for i, m in enumerate(b['msgs']) if any(lo <= m['uid'] <= hi for lo, hi in want)]


def seq_set(spec, b):
    n = len(b['msgs'])
    out = []
    for part in spec.split(','):
        if ':' in part:
            lo, hi = part.split(':', 1)
            lo = n if lo == '*' else int(lo)
            hi = n if hi == '*' else int(hi)
            if lo > hi:
                lo, hi = hi, lo
        else:
            lo = hi = n if part == '*' else int(part)
        out += [(i, b['msgs'][i - 1]) for i in range(max(lo, 1), min(hi, n) + 1)]
    return out


def split_msg(raw):
    i = raw.find(b'\r\n\r\n')
    return (raw[:i + 4], raw[i + 4:]) if i >= 0 else (raw + b'\r\n\r\n', b'')


def header_fields(head, names):
    names = {n.upper() for n in names}
    out, keep = [], False
    for line in head.split(b'\r\n'):
        if not line:
            break
        if line[:1] in b' \t':
            if keep:
                out.append(line)
            continue
        keep = line.split(b':', 1)[0].decode('latin-1').strip().upper() in names
        if keep:
            out.append(line)
    return b'\r\n'.join(out) + (b'\r\n' if out else b'') + b'\r\n'


def flags_str(m):
    return '(' + ' '.join(sorted(m['flags'])) + ')'


def idate(t):
    return time.strftime('%d-%b-%Y %H:%M:%S +0000', time.gmtime(t))


def fetch_reply(seq, m, items, uid_cmd):
    raw = raw_of(m)
    head, body = split_msg(raw)
    parts = []
    its = items.upper()
    if uid_cmd or 'UID' in re.sub(r'\[[^\]]*\]', '', its).split():
        parts.append(b'UID %d' % m['uid'])
    flat = re.sub(r'\[[^\]]*\]', '[]', its)
    if 'FLAGS' in flat:
        parts.append(('FLAGS ' + flags_str(m)).encode())
    if 'INTERNALDATE' in flat:
        parts.append(('INTERNALDATE "%s"' % idate(m['date'])).encode())
    if 'RFC822.SIZE' in flat:
        parts.append(b'RFC822.SIZE %d' % len(raw))
    seen = False
    for mt in re.finditer(r'(BODY(?:\.PEEK)?)\[([^\]]*)\](?:<(\d+)\.(\d+)>)?', items, re.I):
        sect = mt.group(2)
        su = sect.upper()
        if su == '':
            data = raw
        elif su == 'HEADER':
            data = head
        elif su == 'TEXT':
            data = body
        elif su.startswith('HEADER.FIELDS'):
            names = re.search(r'\(([^)]*)\)', sect).group(1).split()
            data = header_fields(head, names)
        else:
            data = b''
        label = 'BODY[%s]' % sect
        if mt.group(3) is not None:
            o, n = int(mt.group(3)), int(mt.group(4))
            data = data[o:o + n]
            label += '<%d>' % o
        parts.append(label.encode() + b' {%d}\r\n' % len(data) + data)
        if '.PEEK' not in mt.group(1).upper():
            seen = True
    if re.search(r'\bRFC822\b(?!\.)', flat):
        parts.append(b'RFC822 {%d}\r\n' % len(raw) + raw)
    if seen:
        m['flags'].add('\\Seen')
    return b'* %d FETCH (' % seq + b' '.join(parts) + b')\r\n'


class Imap(threading.Thread):
    def __init__(self, sock, peer):
        super().__init__(daemon=True)
        self.s, self.peer = sock, peer
        self.buf = b''
        self.sel = None
        self.known = 0
        self.authed = False

    def send(self, data):
        self.s.sendall(data if isinstance(data, bytes) else data.encode())

    def readline(self, timeout=None):
        self.s.settimeout(timeout)
        while b'\n' not in self.buf:
            d = self.s.recv(65536)
            if not d:
                raise ConnectionError('closed')
            self.buf += d
        line, self.buf = self.buf.split(b'\n', 1)
        return line.rstrip(b'\r')

    def readn(self, n):
        self.s.settimeout(60)
        while len(self.buf) < n:
            d = self.s.recv(65536)
            if not d:
                raise ConnectionError('closed')
            self.buf += d
        data, self.buf = self.buf[:n], self.buf[n:]
        return data

    def command(self):
        """one command: its text with every literal's bytes kept apart"""
        line = self.readline(1800)
        lits = []
        while True:
            m = re.search(rb'\{(\d+)(\+?)\}$', line)
            if not m:
                break
            if not m.group(2):
                self.send('+ go on\r\n')
            lits.append(self.readn(int(m.group(1))))
            line = line[:m.start()] + b'\x00LIT%d\x00' % (len(lits) - 1) + self.readline(60)
        return line.decode('utf-8', 'replace'), lits

    def changes(self):
        if self.sel is None:
            return
        deliver()
        with LOCK:
            n = len(BOXES[self.sel]['msgs'])
        if n != self.known:
            self.known = n
            self.send('* %d EXISTS\r\n' % n)

    def run(self):
        try:
            self.send('* OK [CAPABILITY IMAP4rev1 IDLE UIDPLUS%s SPECIAL-USE AUTH=PLAIN] fixture ready\r\n' % MOVE)
            while True:
                text, lits = self.command()
                if not text.strip():
                    continue
                tag, _, rest = text.partition(' ')
                word = rest.split(' ', 1)[0].upper()
                args = rest[len(word):].strip()
                log('imap.log', f'{self.peer} {tag} {word} {"<hidden>" if word in ("LOGIN", "AUTHENTICATE") else args[:300]}')
                if self.handle(tag, word, args, lits) == 'bye':
                    break
        except (ConnectionError, OSError, ssl.SSLError, socket.timeout):
            pass
        finally:
            try:
                self.s.close()
            except OSError:
                pass

    def unq(self, s, lits):
        s = s.strip()
        m = re.match(r'\x00LIT(\d+)\x00', s)
        if m:
            return lits[int(m.group(1))].decode('utf-8', 'replace'), s[m.end():].strip()
        if s.startswith('"'):
            out, i = '', 1
            while i < len(s) and s[i] != '"':
                if s[i] == '\\':
                    i += 1
                out += s[i]
                i += 1
            return out, s[i + 1:].strip()
        a, _, r = s.partition(' ')
        return a, r.strip()

    def handle(self, tag, word, args, lits):
        ok = lambda t='done': self.send(f'{tag} OK {t}\r\n')
        if word == 'CAPABILITY':
            self.send('* CAPABILITY IMAP4rev1 IDLE UIDPLUS%s SPECIAL-USE AUTH=PLAIN\r\n' % MOVE)
            return ok()
        if word == 'NOOP' or word == 'CHECK':
            self.changes()
            return ok()
        if word == 'LOGOUT':
            self.send('* BYE bye\r\n')
            ok()
            return 'bye'
        if word == 'LOGIN':
            self.authed = True
            return ok('[CAPABILITY IMAP4rev1 IDLE UIDPLUS%s SPECIAL-USE] logged in' % MOVE)
        if word == 'AUTHENTICATE':
            if len(args.split()) < 2:
                self.send('+ \r\n')
                self.readline(60)
            self.authed = True
            return ok('[CAPABILITY IMAP4rev1 IDLE UIDPLUS%s SPECIAL-USE] logged in' % MOVE)
        if word in ('ENABLE', 'ID', 'NAMESPACE', 'SUBSCRIBE', 'UNSUBSCRIBE'):
            if word == 'NAMESPACE':
                self.send('* NAMESPACE (("" "/")) NIL NIL\r\n')
            if word == 'ID':
                self.send('* ID NIL\r\n')
            return ok()
        if not self.authed:
            return self.send(f'{tag} NO log in first\r\n')
        if word in ('LIST', 'LSUB'):
            with LOCK:
                for name in BOXES:
                    sp = SPECIAL.get(name)
                    self.send('* %s (\\HasNoChildren%s) "/" "%s"\r\n' % (word, ' ' + sp if sp else '', name))
            return ok()
        if word == 'CREATE':
            name, _ = self.unq(args, lits)
            with LOCK:
                box(name, True)
            return ok()
        if word == 'STATUS':
            name, _ = self.unq(args, lits)
            with LOCK:
                b = box(name)
                if not b:
                    return self.send(f'{tag} NO no such mailbox\r\n')
                self.send('* STATUS "%s" (MESSAGES %d UIDNEXT %d UIDVALIDITY %d UNSEEN %d)\r\n' % (name, len(b['msgs']), b['uidnext'], b['uidvalidity'], sum(1 for m in b['msgs'] if '\\Seen' not in m['flags'])))
            return ok()
        if word in ('SELECT', 'EXAMINE'):
            name, _ = self.unq(args, lits)
            deliver()
            with LOCK:
                b = box(name)
                if not b:
                    self.sel = None
                    return self.send(f'{tag} NO no such mailbox\r\n')
                self.sel = 'INBOX' if name.upper() == 'INBOX' else name
                self.known = len(b['msgs'])
                self.send('* %d EXISTS\r\n* 0 RECENT\r\n* FLAGS (\\Answered \\Flagged \\Deleted \\Seen \\Draft $Forwarded)\r\n'
                          '* OK [PERMANENTFLAGS (\\Answered \\Flagged \\Deleted \\Seen \\Draft $Forwarded \\*)] ok\r\n'
                          '* OK [UIDVALIDITY %d] ok\r\n* OK [UIDNEXT %d] ok\r\n' % (self.known, b['uidvalidity'], b['uidnext']))
            return ok('[READ-WRITE] selected' if word == 'SELECT' else '[READ-ONLY] examined')
        if word == 'APPEND':
            name, rest = self.unq(args, lits)
            m = re.search(r'\x00LIT(\d+)\x00', rest)
            if not m:
                return self.send(f'{tag} BAD no literal\r\n')
            fl = re.match(r'\(([^)]*)\)', rest)
            with LOCK:
                b = box(name, True)
                msg = add(b, lits[int(m.group(1))], fl.group(1).split() if fl else ())
                r = '[APPENDUID %d %d] appended' % (b['uidvalidity'], msg['uid'])
            self.changes()
            return ok(r)
        if word == 'IDLE':
            self.send('+ idling\r\n')
            while True:
                try:
                    line = self.readline(1.0)
                    if line.strip().upper() == b'DONE':
                        break
                except socket.timeout:
                    self.changes()
                except ssl.SSLError as e:
                    if 'timed out' in str(e):
                        self.changes()
                    else:
                        raise
            return ok('idle done')
        if self.sel is None:
            return self.send(f'{tag} BAD no mailbox selected\r\n')
        if word in ('CLOSE', 'UNSELECT'):
            self.sel = None
            return ok()
        uid = word == 'UID'
        if uid:
            word = args.split(' ', 1)[0].upper()
            args = args[len(word):].strip()
        with LOCK:
            b = BOXES[self.sel]
            pick = (lambda spec: uid_set(spec, b)) if uid else (lambda spec: seq_set(spec, b))
            if word == 'SEARCH':
                m = re.search(r'\bUID\s+([0-9:,*]+)', args, re.I)
                hits = [x for _, x in uid_set(m.group(1), b)] if m else list(b['msgs'])
                if re.search(r'\bUNSEEN\b', args, re.I):
                    hits = [x for x in hits if '\\Seen' not in x['flags']]
                if re.search(r'\bDELETED\b', args, re.I):
                    hits = [x for x in hits if '\\Deleted' in x['flags']]
                self.send('* SEARCH' + ''.join(' %d' % (x['uid'] if uid else b['msgs'].index(x) + 1) for x in hits) + '\r\n')
                return ok()
            if word == 'FETCH':
                spec, _, items = args.partition(' ')
                out = [fetch_reply(seq, m, items, uid) for seq, m in pick(spec)]
                self.send(b''.join(out))
                return ok()
            if word == 'STORE':
                spec, _, rest = args.partition(' ')
                op, _, fl = rest.partition(' ')
                fl = fl.strip().strip('()').split()
                for seq, m in pick(spec):
                    if op.startswith('+'):
                        m['flags'] |= set(fl)
                    elif op.startswith('-'):
                        m['flags'] -= set(fl)
                    else:
                        m['flags'] = set(fl)
                    if 'SILENT' not in op.upper():
                        self.send('* %d FETCH (UID %d FLAGS %s)\r\n' % (seq, m['uid'], flags_str(m)))
                return ok()
            if word == 'COPY' or (word == 'MOVE' and MOVE):
                spec, _, rest = args.partition(' ')
                name, _ = self.unq(rest, lits)
                dest = box(name)
                if not dest:            # RFC 9051 6.4.7: never made by a copy or a move
                    return self.send(f'{tag} NO [TRYCREATE] no such mailbox\r\n')
                moved = pick(spec)
                src, dst = [], []
                for seq, m in moved:
                    n = add(dest, raw_of(m), set(m['flags']) - {'\\Deleted'}, m['date'])
                    src.append(str(m['uid']))
                    dst.append(str(n['uid']))
                if word == 'MOVE':
                    for seq, m in sorted(moved, key=lambda x: -x[0]):
                        b['msgs'].remove(m)
                        self.send('* %d EXPUNGE\r\n' % seq)
                    self.known = len(b['msgs'])
                return ok('[COPYUID %d %s %s] done' % (dest['uidvalidity'], ','.join(src), ','.join(dst)) if src else 'done')
            if word == 'EXPUNGE':
                only = {m['uid'] for _, m in uid_set(args, b)} if uid and args else None
                for i in range(len(b['msgs']), 0, -1):
                    m = b['msgs'][i - 1]
                    if '\\Deleted' in m['flags'] and (only is None or m['uid'] in only):
                        del b['msgs'][i - 1]
                        self.send('* %d EXPUNGE\r\n' % i)
                self.known = len(b['msgs'])
                return ok()
        return self.send(f'{tag} BAD unknown command\r\n')


class Smtp(threading.Thread):
    def __init__(self, sock, peer):
        super().__init__(daemon=True)
        self.s, self.peer = sock, peer

    def run(self):
        f = self.s.makefile('rwb', buffering=0)
        say = lambda t: f.write((t + '\r\n').encode())
        try:
            log('smtp.log', f'{self.peer} connected')
            say('220 localhost fixture ESMTP')
            frm, rcpt = '', []
            while True:
                line = f.readline()
                if not line:
                    break
                cmd = line.decode('utf-8', 'replace').rstrip('\r\n')
                up = cmd.upper()
                if up.startswith(('EHLO', 'HELO')):
                    f.write(b'250-localhost\r\n250-AUTH PLAIN LOGIN\r\n250-8BITMIME\r\n250 SIZE 52428800\r\n')
                elif up.startswith('AUTH PLAIN'):
                    if len(cmd.split()) < 3:
                        say('334 ')
                        f.readline()
                    say('235 ok')
                elif up.startswith('AUTH LOGIN'):
                    if len(cmd.split()) < 3:
                        say('334 VXNlcm5hbWU6')
                        f.readline()
                    say('334 UGFzc3dvcmQ6')
                    f.readline()
                    say('235 ok')
                elif up.startswith('MAIL FROM'):
                    frm, rcpt = cmd[10:], []
                    say('250 ok')
                elif up.startswith('RCPT TO'):
                    rcpt.append(cmd[8:])
                    say('250 ok')
                elif up == 'DATA':
                    say('354 go on')
                    data = b''
                    while True:
                        l = f.readline()
                        if not l or l in (b'.\r\n', b'.\n'):
                            break
                        data += l[1:] if l.startswith(b'..') else l
                    with LOCK:
                        d = os.path.join(STATE, 'smtp')
                        os.makedirs(d, exist_ok=True)
                        n = len(os.listdir(d)) + 1
                        open(os.path.join(d, '%04d.eml' % n), 'wb').write(data)
                    log('smtp.log', f'{self.peer} message {n} from {frm} to {" ".join(rcpt)} ({len(data)} bytes)')
                    say('250 kept, relayed nowhere')
                elif up in ('RSET', 'NOOP'):
                    say('250 ok')
                elif up == 'QUIT':
                    say('221 bye')
                    break
                else:
                    say('502 not here')
        except (OSError, ssl.SSLError):
            pass
        finally:
            try:
                self.s.close()
            except OSError:
                pass


def serve(port, ctx, cls):
    ls = socket.socket()
    ls.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    ls.bind(('127.0.0.1', port))
    ls.listen(32)

    def loop():
        while True:
            c, peer = ls.accept()

            def start(c=c, peer=peer):
                try:
                    c.settimeout(20)
                    t = ctx.wrap_socket(c, server_side=True)
                    cls(t, '%s:%d' % peer).start()
                except (OSError, ssl.SSLError):
                    c.close()
            threading.Thread(target=start, daemon=True).start()
    threading.Thread(target=loop, daemon=True).start()
    return ls.getsockname()[1]


def main():
    global STATE, MOVE
    ap = argparse.ArgumentParser()
    ap.add_argument('--state', required=True)
    ap.add_argument('--imap-port', type=int, default=0)
    ap.add_argument('--smtp-port', type=int, default=0)
    ap.add_argument('--no-move', action='store_true', help='a server without the MOVE extension (RFC 6851)')
    ap.add_argument('--bulk', action='append', default=[])
    a = ap.parse_args()
    MOVE = '' if a.no_move else MOVE
    STATE = os.path.abspath(a.state)
    os.makedirs(STATE, exist_ok=True)
    cert, key = os.path.join(STATE, 'cert.pem'), os.path.join(STATE, 'key.pem')
    if not os.path.exists(cert):
        subprocess.run(['openssl', 'req', '-x509', '-newkey', 'rsa:2048', '-nodes', '-keyout', key, '-out', cert, '-days', '30', '-subj', '/CN=localhost',
                        '-addext', 'subjectAltName=DNS:localhost,IP:127.0.0.1'], check=True, capture_output=True)
    der = ssl.PEM_cert_to_DER_cert(open(cert).read())
    fp = ':'.join('%02X' % c for c in hashlib.sha256(der).digest())
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.load_cert_chain(cert, key)
    load(a.bulk)
    ip = serve(a.imap_port, ctx, Imap)
    sp = serve(a.smtp_port, ctx, Smtp)
    with open(os.path.join(STATE, 'ports'), 'w') as f:
        f.write(f'{ip} {sp} {fp}\n')
    print(f'fixture: imap {ip} smtp {sp} sha256 {fp}', flush=True)
    signal.signal(signal.SIGTERM, lambda *_: os._exit(0))
    while True:
        time.sleep(3600)


if __name__ == '__main__':
    main()
