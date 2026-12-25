#!/usr/bin/env python3
# safe_grow_writer.py FILE MB: writes it 1 MB at a time and says how long each write() made it wait (tests/safe_grow_measure.sh)
import os, sys, time
f = os.open(sys.argv[1], os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
b, w, t0 = b'\0' * 1048576, [], time.monotonic()
for i in range(int(sys.argv[2])):
    a, n = time.monotonic(), 0
    while n < len(b): n += os.write(f, b[n:])
    w.append(time.monotonic() - a)
t1 = time.monotonic(); os.fsync(f); t2 = time.monotonic()
w.sort(reverse=True)
print(f'writer: {t1 - t0:.0f} s and {t2 - t1:.0f} to have it on its disk; its longest waits {" ".join(f"{x:.1f}" for x in w[:5])} s; {sum(x > 1 for x in w)} of more than one second')
