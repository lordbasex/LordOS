#!/usr/bin/env python3
# qa_session.py — keeps one private headless desktop (build/lordos-mcp --headless, as tests/hands_e2e.py starts it) up
# between commands, for QA by hand or by a script (a test tool, never installed). Nothing of the person's is read: the
# desktop has its own bus, its own demo home (seeded from QA_SEED when given) and its own runtime folder.
#   qa_session.py start NAME APP [theme] [lang] [WxH]     → the daemon; prints the demo home's folder
#     QA_SEED=DIR: its files are copied into the demo home before the desktop starts (qa-lord-server.sh);
#     QA_RUN=DIR: where the sessions' sockets and runtime folders go (default /var/tmp/lordos-qa-note/run)
#   qa_session.py NAME real FILE.png                      → what the display itself shows (the person's view)
#   qa_session.py NAME type 'text'                        → the person's typing (test hooks; a US layout, @ for LatAm)
#   qa_session.py NAME call TOOL '{json args}'            → the tool's text
#   qa_session.py NAME shot FILE.png ['{json args}']      → computer screenshot kept as FILE.png (+ its text)
#   qa_session.py NAME hook 'ptr 10 10'                   → the person's own input (test hooks)
#   qa_session.py NAME click REF_TEXT_REGEX WINDOW        → the person's click on the first node matching, by its box
#   qa_session.py NAME stop
import base64, json, os, re, socket, subprocess, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
SERVER = os.path.abspath(os.path.join(HERE, '..', '..'))
RUN = os.environ.get('QA_RUN', '/var/tmp/lordos-qa-note/run')


def sockpath(name):
    return os.path.join(RUN, f'{name}.sock')


class Agent:
    def __init__(self, app, theme, lang, size):
        env = dict(os.environ, LORDOS_MCP_SERVER=os.path.join(HERE, 'qa-lord-server.sh'), LORDOS_MCP_TEST_HOOKS='1',
                   HOME=os.path.join(RUN, 'mcp-home'), XDG_RUNTIME_DIR=RUN, LORDOS_MCP_LANG=lang, LORDOS_MCP_SIZE=size)
        os.makedirs(env['HOME'], exist_ok=True)
        # the bundle the desktop starts from (lordos-mcp looks for it next to its server, which here is the wrapper); a
        # style other than Flow also needs "theme" in the seeded settings.json (QA_SEED): the shell loads the chosen one
        env['LORDOS_MCP_THEME'] = os.path.abspath(os.path.join(SERVER, '..', 'themes', theme or 'default', 'theme.bundle.js'))
        for k in ('DBUS_SESSION_BUS_ADDRESS', 'WAYLAND_DISPLAY', 'DISPLAY', 'LORD_HANDS_QA_LEVEL', 'LORDOS_MCP_LEVEL'):
            env.pop(k, None)
        self.p = subprocess.Popen([os.path.join(SERVER, 'build/lordos-mcp'), '--headless', app, '--level', 'full'], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                  stderr=subprocess.PIPE, env=env, text=True, bufsize=1)
        self.dir = None
        t0 = time.time()
        while time.time() - t0 < 180:
            line = self.p.stderr.readline()
            if not line:
                break
            m = re.search(r'demo home (\S+)/home', line)
            if m:
                self.dir = m.group(1)
                break
        self.id = 0
        self.req('initialize', {'protocolVersion': '2025-06-18', 'clientInfo': {'name': 'claude-code'}})

    def req(self, method, params=None):
        self.id += 1
        self.p.stdin.write(json.dumps({'jsonrpc': '2.0', 'id': self.id, 'method': method, 'params': params or {}}) + '\n')
        self.p.stdin.flush()
        while True:
            m = json.loads(self.p.stdout.readline())
            if 'id' in m:
                return m

    def call(self, tool, args):
        return self.req('tools/call', {'name': tool, 'arguments': args}).get('result') or {'content': [{'type': 'text', 'text': 'no result'}], 'isError': True}

    def hook(self, cmd):
        s = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET)
        s.connect(os.path.join(self.dir, 'lordos-test-hooks.sock'))
        s.send(cmd.encode())
        a = s.recv(256).decode()
        s.close()
        return a


def text_of(r):
    return ('ERROR: ' if r.get('isError') else '') + '\n'.join(c.get('text', '') for c in r['content'] if c['type'] == 'text')


def daemon(name, app, theme, lang, size):
    os.makedirs(RUN, exist_ok=True)
    a = Agent(app, theme, lang, size)
    ls = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    try:
        os.remove(sockpath(name))
    except OSError:
        pass
    ls.bind(sockpath(name))
    ls.listen(4)
    with open(os.path.join(RUN, f'{name}.dir'), 'w') as f:
        f.write(a.dir or '')
    while True:
        c, _ = ls.accept()
        data = b''
        while not data.endswith(b'\n'):
            d = c.recv(65536)
            if not d:
                break
            data += d
        q = json.loads(data)
        out = ''
        try:
            if q['cmd'] == 'call':
                out = text_of(a.call(q['tool'], q['args']))
            elif q['cmd'] == 'shot':
                r = a.call('computer', dict(q['args'], action=q['args'].get('action', 'screenshot')))
                out = text_of(r)
                for part in r['content']:
                    if part['type'] == 'image':
                        with open(q['file'], 'wb') as f:
                            f.write(base64.b64decode(part['data']))
                        out += f'\nsaved {q["file"]}'
            elif q['cmd'] == 'hook':
                out = '; '.join(a.hook(x.strip()) for x in q['line'].split(';'))
            elif q['cmd'] == 'click':
                t = text_of(a.call('find', {'window_id': q['window'], 'query': q['query']})) if q.get('query') else text_of(a.call('read_window', {'window_id': q['window']}))
                m = re.search(q['pattern'] + r'[^\n]*?\[ref_\d+\][^\n]*? @(-?\d+),(-?\d+) (\d+)x(\d+)', t)
                if not m:
                    out = 'ERROR: no node matches\n' + t[:1500]
                else:
                    cx, cy = int(m.group(1)) + int(m.group(3)) // 2, int(m.group(2)) + int(m.group(4)) // 2
                    for cmd in (f'ptr {cx} {cy}', 'btn 0 1', 'btn 0 0'):
                        a.hook(cmd)
                    out = f'person clicked {cx},{cy}'
            elif q['cmd'] == 'real':
                # what the display itself shows (the test hooks' frame: the person's view, person-only areas too)
                out = a.hook('frame output')
                import zlib, struct
                d = open(os.path.join(a.dir, 'lordos-test-frame-output.ppm'), 'rb').read()
                m = re.match(rb'P6\s+(\d+)\s+(\d+)\s+255\s', d)
                w, h, px = int(m.group(1)), int(m.group(2)), d[m.end():]
                raw = b''.join(b'\x00' + px[y * w * 3:(y + 1) * w * 3] for y in range(h))
                ch = lambda k, b: struct.pack('>I', len(b)) + k + b + struct.pack('>I', zlib.crc32(k + b) & 0xffffffff)
                with open(q['file'], 'wb') as f:
                    f.write(b'\x89PNG\r\n\x1a\n' + ch(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) + ch(b'IDAT', zlib.compress(raw, 6)) + ch(b'IEND', b''))
                out += f' saved {q["file"]} {w}x{h}'
            elif q['cmd'] == 'type':
                # the person's typing (test hooks' key codes, a US layout): letters, digits, a few signs
                KEYS = {**{c: k for c, k in zip('1234567890', range(2, 12))}, **{c: k for c, k in zip('qwertyuiop', range(16, 26))},
                        **{c: k for c, k in zip('asdfghjkl', range(30, 39))}, **{c: k for c, k in zip('zxcvbnm', range(44, 51))},
                        ' ': 57, '-': 12, '=': 13, '.': 52, ',': 51, '/': 53, ';': 39, "'": 40, '\n': 28, '\t': 15, '@': (3,), '!': (2,), '?': (53,), ':': (39,), '_': (12,)}
                for chx in q['text']:
                    k = KEYS.get(chx.lower())
                    shift = isinstance(k, tuple) or chx.isupper()
                    k = k[0] if isinstance(k, tuple) else k
                    if chx == '@':
                        # the private desktop takes this machine's layout (Latin American here): AltGr+Q
                        for one in ('key 100 1', 'key 16 1', 'key 16 0', 'key 100 0'):
                            a.hook(one)
                        continue
                    if k is None:
                        continue
                    if shift:
                        a.hook('key 42 1')
                    a.hook(f'key {k} 1')
                    a.hook(f'key {k} 0')
                    if shift:
                        a.hook('key 42 0')
                    time.sleep(0.02)
                out = 'typed'
            elif q['cmd'] == 'stop':
                c.sendall(b'stopping\n')
                c.close()
                break
        except Exception as e:      # the daemon stays up: the caller reads what went wrong
            out = f'ERROR: {type(e).__name__}: {e}'
        c.sendall(out.encode() + b'\n')
        c.close()
    try:
        a.p.stdin.close()
        a.p.wait(20)
    except Exception:
        a.p.kill()
    os.remove(sockpath(name))


def ask(name, q, timeout=300):
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    s.settimeout(timeout)
    s.connect(sockpath(name))
    s.sendall(json.dumps(q).encode() + b'\n')
    out = b''
    while True:
        d = s.recv(65536)
        if not d:
            break
        out += d
    return out.decode()


if __name__ == '__main__':
    av = sys.argv[1:]
    if av[0] == 'start':
        name, app = av[1], av[2]
        theme, lang, size = (av[3:] + ['default', 'en', '1440x900'])[:3] if len(av) < 6 else av[3:6]
        os.makedirs(RUN, exist_ok=True)
        for old in (sockpath(name), os.path.join(RUN, f'{name}.dir')):
            for _ in range(100):
                if not os.path.exists(old):
                    break
                time.sleep(0.2)
            if os.path.exists(old):
                os.remove(old)
        if os.fork() == 0:
            os.setsid()
            sys.stdin.close()
            lf = open(os.path.join(RUN, f'{name}.log'), 'w') if os.path.isdir(RUN) or not os.makedirs(RUN) else None
            os.dup2(lf.fileno(), 1)
            os.dup2(lf.fileno(), 2)
            daemon(name, app, theme, lang, size)
            os._exit(0)
        for _ in range(900):
            if os.path.exists(sockpath(name)):
                break
            time.sleep(0.2)
        print(open(os.path.join(RUN, f'{name}.dir')).read() if os.path.exists(sockpath(name)) else 'ERROR: did not start')
    else:
        name, cmd = av[0], av[1]
        if cmd == 'call':
            print(ask(name, {'cmd': 'call', 'tool': av[2], 'args': json.loads(av[3]) if len(av) > 3 else {}}))
        elif cmd == 'shot':
            print(ask(name, {'cmd': 'shot', 'file': av[2], 'args': json.loads(av[3]) if len(av) > 3 else {}}))
        elif cmd == 'hook':
            print(ask(name, {'cmd': 'hook', 'line': av[2]}))
        elif cmd == 'click':
            print(ask(name, {'cmd': 'click', 'pattern': av[2], 'window': av[3], 'query': av[4] if len(av) > 4 else ''}))
        elif cmd == 'real':
            print(ask(name, {'cmd': 'real', 'file': av[2]}))
        elif cmd == 'type':
            print(ask(name, {'cmd': 'type', 'text': av[2].replace('\\n', '\n').replace('\\t', '\t')}))
        elif cmd == 'stop':
            print(ask(name, {'cmd': 'stop'}))
