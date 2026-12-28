#!/usr/bin/env python3
# rconnect_cross_e2e.py — Connect to Server with two real servers (rclone's own, on 127.0.0.1) and the real lan/rconnect.c:
# a change that waits for one never reaches the other, open one after the other or both at once, and what waits in the cache
# all of them shared before goes to "Recovered Files". By hand, about 2 minutes: needs lordos-rclone and fuse3, and
#   make build/rconnect-cli && python3 -I tests/rconnect_cross_e2e.py build/rconnect-cli [--old]
# (--old: a tool built from an rconnect.c without the fix, to see it fail). In a throwaway home.
import glob, os, shutil, subprocess, sys, tempfile, time

CLI, OLD, R = os.path.abspath(sys.argv[1]), '--old' in sys.argv, '/usr/lib/lordos/rclone/rclone'
T = tempfile.mkdtemp(prefix='rcross-', dir='/var/tmp')
HOME = f'{T}/home'
os.makedirs(HOME)
ENV = {k: v for k, v in os.environ.items() if k not in ('LORDOS_SESSIOND', 'XDG_CACHE_HOME', 'XDG_CONFIG_HOME')} | {'HOME': HOME}
good = bad = 0

def check(name, ok, seen=''):
    global good, bad
    good, bad = good + bool(ok), bad + (not ok)
    print(f"  {'ok  ' if ok else 'FAIL'}  {name}{'' if ok else f'   {seen}'}", flush=True)

def read(p):
    try: return open(p).read()
    except OSError: return None

def write(p, s):
    os.makedirs(os.path.dirname(p), exist_ok=True)
    with open(p, 'w') as f: f.write(s)

def until(f, s=25):
    for _ in range(s * 5):
        if f(): return True
        time.sleep(.2)
    return False

class Server:
    n = 26100
    def __init__(self, kind, **files):
        Server.n += 1
        self.kind, self.port, self.dir = kind, Server.n, f'{T}/srv{Server.n}'
        os.makedirs(self.dir)
        for k, v in files.items(): write(f'{self.dir}/{k}.txt', v)
        self.up()
    def up(self):
        extra = ['--passive-port', '26300-26900'] if self.kind == 'ftp' else []
        self.p = subprocess.Popen([R, 'serve', self.kind, self.dir, '--addr', f'127.0.0.1:{self.port}', '--user', 'u', '--pass', 'p', '--dir-cache-time', '1s', '--config', '/dev/null'] + extra, env=ENV, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        time.sleep(2)
    def down(self): self.p.kill(); self.p.wait()
    def file(self, n): return read(f'{self.dir}/{n}.txt')

class Mount:
    def __init__(self, s):
        self.p = subprocess.Popen([CLI, s.kind, '127.0.0.1', str(s.port), 'u', 'p', ''], env=ENV, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
        self.said = self.p.stdout.readline()
        self.dir = f'{HOME}/.local/share/lordos/remote/{s.kind} on 127.0.0.1:{s.port}'
        self.ok = os.path.ismount(self.dir)
        if not self.ok: print('   not mounted:', self.said)
    def eject(self):
        subprocess.run(['/usr/bin/fusermount3', '-u', self.dir], stderr=subprocess.DEVNULL)
        until(lambda: not os.path.ismount(self.dir), 5)
        time.sleep(2)
        self.p.stdin.close(); self.p.kill(); self.p.wait()

def cache_of(name): return glob.glob(f'{HOME}/.cache/**/vfs/r/{name}', recursive=True)
def recovered(name): return [read(p) for p in glob.glob(f'{HOME}/Recovered Files/**/{name}', recursive=True)]

try:
    for kind in ('webdav', 'sftp', 'ftp'):
        print(f'== {kind}: one after the other')
        a, b = Server(kind, notes="A's"), Server(kind, notes="B's")
        m = Mount(a); os.listdir(m.dir)
        a.down()                                                    # A leaves the network with changes waiting
        for n, s in (('notes', 'CHANGE FOR A'), ('secret', 'NEW FOR A')):
            try: write(f'{m.dir}/{n}.txt', s)
            except OSError as e: print(f'   ({n}: {e})')
        waiting = [n for n in ('notes', 'secret') if cache_of(f'{n}.txt')]
        check('changes wait for A', waiting, waiting)
        m.eject()
        if not OLD: check('its cache says rclone ended by itself', until(lambda: glob.glob(f'{HOME}/.cache/lordos/remote/*/ended/r'), 5))
        m = Mount(b); check('B opens', m.ok)
        time.sleep(12)                                              # rclone sends what waits 5 s after it starts
        check("B's file is B's", b.file('notes') == "B's", b.file('notes'))
        check("nothing of A's reached B", b.file('secret') is None, b.file('secret'))
        m.eject()
        marks = len(glob.glob(f'{HOME}/.cache/lordos/remote/*/ended/r'))
        a.up(); m = Mount(a); check('A opens again', m.ok)
        if not OLD: check('and its cache says it only while closed', len(glob.glob(f'{HOME}/.cache/lordos/remote/*/ended/r')) == marks - 1)
        want = {'notes': 'CHANGE FOR A', 'secret': 'NEW FOR A'}
        check('and gets what waited for it', until(lambda: all(a.file(n) == want[n] for n in waiting)), [a.file(n) for n in waiting])
        m.eject(); a.down(); b.down()

    print('== both open at once')
    a, b = Server('webdav', same='content of A'), Server('webdav', same='content of B')
    ma, mb = Mount(a), Mount(b)
    f, g = open(f'{ma.dir}/same.txt', 'r+'), open(f'{mb.dir}/same.txt', 'r+')
    f.write('EDITED IN A.'); f.flush(); g.write('edit B'); g.flush(); f.close(); g.close()
    until(lambda: a.file('same') == 'EDITED IN A.' and b.file('same') == 'edit Bt of B', 20)
    check("A has A's", a.file('same') == 'EDITED IN A.', a.file('same'))
    check("B has B's", b.file('same') == 'edit Bt of B', b.file('same'))
    ma.eject(); mb.eject()

    if not OLD:
        print('== a change whose record is damaged, then the same server again')
        ma = Mount(a); os.listdir(ma.dir); a.down(); write(f'{ma.dir}/draft.txt', 'MY DRAFT'); time.sleep(1)
        ma.eject()
        meta = [p.replace('/vfs/', '/vfsMeta/') for p in cache_of('draft.txt')]
        check('it has a record', len(meta) == 1 and os.path.getsize(meta[0]) > 0, meta)
        open(meta[0], 'w').close()                                  # as a full disk leaves it
        a.up(); ma = Mount(a); check('A opens', ma.ok)
        check('the change is in Recovered Files', recovered('draft.txt') == ['MY DRAFT'], recovered('draft.txt'))
        time.sleep(8); check('and was not sent by guess', a.file('draft') is None)
        ma.eject()

        print('== what waits in the cache every server shared before')
        old = f'{HOME}/.cache/rclone'
        rec = '{"ModTime":"2026-12-01T10:00:00Z","ATime":"2026-12-01T10:00:00Z","Size":%d,"Rs":[{"Pos":0,"Size":%d}],"Fingerprint":"","Dirty":%s}'
        for n, s, d in (('waited', 'FOR WHO KNOWS', 'true'), ('seen', 'ALREADY UP', 'false')):
            write(f'{old}/vfs/r/{n}.txt', s); write(f'{old}/vfsMeta/r/{n}.txt', rec % (len(s), len(s), d))
        mb = Mount(b); check('B opens', mb.ok)
        time.sleep(12)
        check('it went to no server', b.file('waited') is None and a.file('waited') is None)
        check('it is in Recovered Files', recovered('waited.txt') == ['FOR WHO KNOWS'], recovered('waited.txt'))
        check('nothing else of that folder is touched', read(f'{old}/vfs/r/seen.txt') == 'ALREADY UP')
        mb.eject()
    a.down(); b.down()
finally:
    subprocess.run(f'pkill -P {os.getpid()}', shell=True)
    for l in open('/proc/self/mounts'):
        if T in l: subprocess.run(['/usr/bin/fusermount3', '-uz', l.split()[1].replace('\\040', ' ')])
    time.sleep(1); shutil.rmtree(T, ignore_errors=True)
print(f'rconnect cross e2e: {good} passed, {bad} failed')
sys.exit(bad > 0)
