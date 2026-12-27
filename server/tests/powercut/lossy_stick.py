#!/usr/bin/env python3
"""lossy_stick.py DISK SOCKET CONTROL [MB_PER_SECOND] [CACHE_MB] - a virtual stick that can lose what it hadn't been told to keep.

An NBD server for a virtual machine's usb-storage disk (QEMU: file=nbd:unix:SOCKET). What is written stays in memory, as in a stick with a write cache, until the guest flushes, or the
cache is full (then blocks go to DISK in any order). On CONTROL, a Unix socket, one line at a time:
  cut keep     the stick is gone; what it had received is kept (a stick that writes at once)
  cut lose     the stick is gone; each block of 4 KB that wasn't flushed is kept or lost by chance, in no order
  plug         it answers again
  stall SECONDS [MB]   it stops answering for that long, once, at the first write or flush after MB more of writing; then it goes on and nothing is lost. A cut ends it
  state        flushes, blocks waiting, what the last cut lost, MB written, and when the last stall began and ended
This is a rehearsal: a cut made here is never counted as a real one (docs/ENCRYPTED-DISKS.md 18.10). DISK IS WRITTEN TO: a disk or file of a throwaway virtual machine only.
"""
import os, random, socket, struct, sys, threading, time

B = 4096
fd = os.open(sys.argv[1], os.O_RDWR)
SIZE = os.lseek(fd, 0, os.SEEK_END) // B * B
RATE = float(sys.argv[4]) * 1e6 if len(sys.argv) > 4 else 0
MOST = int(sys.argv[5] if len(sys.argv) > 5 else 32) * 1048576 // B
lock = threading.Lock()
cache = {}                       # block number -> its bytes, not flushed yet
gone = False
flushes = 0
last = 'none'
written = 0                      # bytes, since it started
stall = None                     # (seconds, at what `written` it begins)
stalls = 'none'


def stalled():
    """One command at a time, as usb-storage: what comes behind it waits too."""
    global stall, stalls
    if not stall or written < stall[1] or gone:
        return
    began, (secs, _) = time.time(), stall
    stall = None
    stalls = f'{began:.1f}-'
    while time.time() - began < secs and not gone:
        time.sleep(0.05)
    stalls = f'{began:.1f}-{time.time():.1f}'


def put(n, d):
    os.pwrite(fd, d, n * B)


def flush():
    global flushes
    for n, d in cache.items():
        put(n, d)
    cache.clear()
    flushes += 1                 # (this computer isn't the one that is cut: DISK needn't be synced)


def read(off, ln):
    out = bytearray(os.pread(fd, ln, off))
    for n in range(off // B, (off + ln - 1) // B + 1):
        d = cache.get(n)
        if d is not None:
            a, b = max(off, n * B), min(off + ln, n * B + B)
            out[a - off:b - off] = d[a - n * B:b - n * B]
    return bytes(out)


def write(off, d):
    end = off + len(d)
    for n in range(off // B, (end - 1) // B + 1):
        a, b = max(off, n * B), min(end, n * B + B)
        if b - a == B:
            cache[n] = d[a - off:b - off]
        else:
            w = bytearray(cache.get(n) or os.pread(fd, B, n * B))
            w[a - n * B:b - n * B] = d[a - off:b - off]
            cache[n] = bytes(w)
    if len(cache) > MOST:
        for n in random.sample(list(cache), len(cache) - MOST):
            put(n, cache.pop(n))


def cut(how):
    global gone, last
    with lock:
        gone = True
        waiting = len(cache)
        keep = 1.0 if how == 'keep' else random.choice((0.0, 0.5, 0.9))
        lost = 0
        for n, d in cache.items():
            if random.random() < keep:
                put(n, d)
            else:
                lost += 1
        cache.clear()
        last = f'{how}: {waiting} blocks waiting, {lost} lost'
        return last


def exactly(c, n):
    d = bytearray()
    while len(d) < n:
        p = c.recv(min(n - len(d), 1 << 20))
        if not p:
            raise EOFError
        d += p
    return bytes(d)


FLAGS = 1 | 4 | 8                # has flags, flush, FUA


def client(c):
    global written
    try:
        c.sendall(b'NBDMAGIC' + b'IHAVEOPT' + struct.pack('>H', 3))
        quiet = struct.unpack('>I', exactly(c, 4))[0] & 2
        while True:
            _, opt, ln = struct.unpack('>QII', exactly(c, 16))
            data = exactly(c, ln)
            rep = lambda t, d=b'': c.sendall(struct.pack('>QIII', 0x3e889045565a9, opt, t, len(d)) + d)
            if opt == 1:
                c.sendall(struct.pack('>QH', SIZE, FLAGS) + (b'' if quiet else bytes(124)))
                break
            if opt in (6, 7):
                rep(3, struct.pack('>HQH', 0, SIZE, FLAGS))
                rep(3, struct.pack('>HIII', 3, 512, B, 1 << 25))
                rep(1)
                if opt == 7:
                    break
            elif opt == 2:
                rep(1)
                return
            else:
                rep(0x80000001)
        while True:
            _, fl, cmd, h, off, ln = struct.unpack('>IHHQQI', exactly(c, 28))
            d = exactly(c, ln) if cmd == 1 else b''
            if cmd == 2:
                return
            if cmd == 1 and RATE:
                time.sleep(ln / RATE)
            if cmd in (1, 3):
                stalled()
            if cmd == 1:
                written += ln
            err, out = 0, b''
            with lock:
                if gone:
                    err = 5
                elif cmd == 0:
                    out = read(off, ln)
                elif cmd == 1:
                    write(off, d)
                    if fl & 1:
                        flush()
                elif cmd == 3:
                    flush()
                else:
                    err = 22
            c.sendall(struct.pack('>IIQ', 0x67446698, err, h) + out)
    except (EOFError, OSError):
        pass
    finally:
        c.close()


def listen(path, mode):
    if os.path.exists(path):
        os.unlink(path)
    s = socket.socket(socket.AF_UNIX)
    s.bind(path)
    os.chmod(path, mode)
    s.listen(4)
    return s


def control(s):
    global gone, stall
    while True:
        c, _ = s.accept()
        with c:
            w = c.recv(100).decode().split()
            if w[:1] == ['cut'] and w[1:] in (['keep'], ['lose']):
                r = cut(w[1])
            elif w == ['plug']:
                gone = False
                r = 'plugged'
            elif w[:1] == ['stall'] and len(w) in (2, 3):
                stall = (float(w[1]), written + (float(w[2]) * 1e6 if len(w) > 2 else 0))
                r = f'will stall {w[1]} s'
            else:
                r = f'{"gone" if gone else "there"}, {flushes} flushes, {len(cache)} blocks waiting, last cut {last}, {written / 1e6:.1f} MB written, last stall {stalls}{", one to come" if stall else ""}'
            c.sendall((r + '\n').encode())


threading.Thread(target=control, args=(listen(sys.argv[3], 0o600),), daemon=True).start()
srv = listen(sys.argv[2], 0o600)
while True:
    threading.Thread(target=client, args=(srv.accept()[0],), daemon=True).start()
