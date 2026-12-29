#!/usr/bin/python3 -I
# bt-chip.py <mode> <uart socket> <gpio socket> <log> — an emulated Broadcom Bluetooth chip for the VM (bluetooth.sh).
# QEMU connects its second serial port to the first socket and I/O port 0x620, where bt-ssdt.dsl's methods write, to the
# other. The log has everything the driver did, in order. It shows what a driver does, never that a Mac's chip likes it.
# modes: ok        answers whenever it is on
#        fragile   REPORTED behaviour, modelled: a command less than 300 ms after power-up, or BT_WAKE low at power-up,
#                  leaves it mute until the next power-up
#        late:N    mute for the first N power-ups
#        dead      never answers
#        noise     answers, with empty packets between the answers and later random bytes; and empty packets all the time, even switched off
import os, random, select, socket, struct, sys, time
mode, up, gp, logp = sys.argv[1:5]
late = int(mode[5:]) if mode.startswith('late:') else 0
def srv(p):
    s = socket.socket(socket.AF_UNIX); s.bind(p); s.listen(1); return s
us, gs = srv(up), srv(gp)
log = open(logp, 'w', buffering=1); t0 = time.time()
def L(m): log.write('%8.3f %s\n' % (time.time() - t0, m))
u = us.accept()[0]; g = gs.accept()[0]
on, wake_low, ton, mute, ups, buf, ncmd, nacl = True, False, 0.0, False, 0, b'', 0, 0
NAME = b'BCM4350C0 UART 37.4 MHz (emulated)'
R = {0x1001: bytes([8]) + struct.pack('<HBHH', 0x15e2, 8, 15, 0x617f), 0x1002: bytes([0x20] + [0]*4 + [0x80] + [0]*58),
     0x1003: bytes([0xbf, 0xfe, 0xcf, 0xfe, 0xdb, 0xff, 0x7b, 0x87]), 0x1005: struct.pack('<HBHH', 1021, 64, 8, 1),
     0x1009: bytes([1, 2, 3, 0xaa, 0xbb, 0xcc]), 0x0c14: NAME.ljust(248, b'\0'), 0x0c23: bytes(3), 0x0c25: b'\x60\0',
     0x0c38: b'\1', 0x0c39: b'\1\x33\x8b\x9e', 0x2002: struct.pack('<HB', 251, 8), 0x2003: bytes(8), 0x201c: b'\xff'*8,
     0xfc79: bytes([92, 0, 0, 0, 0, 0]), 0xfc6e: bytes([0x2f]) + bytes(7), 0x200f: b'\x20', 0x1004: bytes([1, 1]) + bytes(8), 0x0c58: b'\0'}
def send(b):
    if mode == 'noise': b = random.choice([b'', b'\x00', b'\x00\x34', b'\x31']) + b
    try: u.sendall(b)
    except OSError: pass
while True:
    r = select.select([u, g], [], [], 0.0005 if mode == 'noise' else 0.2)[0]
    if mode == 'noise' and not r: send(b'\x00\x31')       # also before the driver is ready and while it goes away
    if g in r:
        d = g.recv(64)
        if not d: break
        for c in d.decode('latin1'):
            now = time.time()
            if c == 'U':
                on, ton, mute, buf = True, now, False, b''; ups += 1
                if mode == 'fragile' and wake_low: mute = True
                if ups <= late: mute = True
                L('power on' + (' with BT_WAKE low' if wake_low else '') + (' -> mute' if mute else ''))
            elif c == 'D': on = False; L('power off')
            elif c in '01':
                wake_low = c == '1'; L('BT_WAKE ' + ('low' if wake_low else 'released') + ('' if on else ' (chip off)'))
            else: L('gpio? %r' % c)
    if u in r:
        d = u.recv(4096)
        if not d: break
        if not on: L('%d bytes while off' % len(d)); continue
        buf += d
        while buf:
            if buf[0] == 1 and len(buf) >= 4 and len(buf) >= 4 + buf[3]:
                op = buf[1] | buf[2] << 8; p = buf[4:4 + buf[3]]; buf = buf[4 + buf[3]:]; ncmd += 1
                ms = (time.time() - ton) * 1000 if ton else -1
                if mode == 'fragile' and ton and ms < 300 and not mute: mute = True; L('command %d ms after power on -> mute' % ms)
                dead = mute or mode == 'dead'
                L('cmd %04x %s%s' % (op, p.hex()[:40], ' (no answer)' if dead else '') + (' [%d ms after power on]' % ms if ncmd == 1 or op in (0xfc18, 0x0c03) else ''))
                if dead: continue
                st = b'\x0c' if op == 0xfc18 else b'\0'
                body = b'\1' + struct.pack('<H', op) + st + (b'' if op == 0xfc18 else R.get(op, b'' if op in (0x0c03, 0x0c01) or p else bytes(8)))
                send(b'\4\x0e' + bytes([len(body)]) + body)
                if mode == 'noise' and op == 0x0c5b or (mode == 'noise' and ncmd > 60 and ncmd % 5 == 0):
                    send(os.urandom(random.randrange(1, 900)))
            elif buf[0] == 1: break
            elif buf[0] == 2 and len(buf) >= 5:
                n = 5 + (buf[3] | buf[4] << 8)
                if len(buf) < n: break
                L('acl %d bytes, echoed' % n); nacl += 1
                send((b'\x07' + os.urandom(63) if nacl % 5 == 0 else b'') + buf[:n])      # every fifth after a diagnostic packet
                buf = buf[n:]
            elif buf[0] == 2: break
            else: L('junk from the host: %s' % buf[:16].hex()); buf = b''
L('end')
