# press.py RUNTIME — the presses of mac_wifi_scene's driver.js, which writes ~/press-1, ~/press-2… as "remote X Y" (the way a
# remote viewer's click comes in) or "own X Y" (evdev events of this computer's own mouse, src/testhooks.h),
# or "watched X Y", the same while a remote viewer is connected. ~/pressing says
# that somebody presses.
import os, socket, sys, time
home = sys.argv[1] + '/home'
s = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET)
s.connect(sys.argv[1] + '/lordos-test-hooks.sock')
def do(line):
    s.send(line.encode())
    r = s.recv(200).decode()
    print(line, r, flush=True)
    time.sleep(0.05)
open(home + '/pressing', 'w').close()
n, end = 1, time.time() + 200
while time.time() < end:
    try:
        who, x, y = open(f'{home}/press-{n}').read().split()
    except (OSError, ValueError):
        time.sleep(0.1)
        continue
    n += 1
    do(f'watched {int(who == "watched")}')
    do(f'ptr {x} {y}')
    time.sleep(0.2)
    for v in (1, 0):
        if who != 'remote':
            do(f'own 1 272 {v}')        # EV_KEY BTN_LEFT, EV_SYN
            do('own 0 0 0')
        else:
            do(f'btn 0 {v}')
