#!/usr/bin/env python3
"""safe_replay.py — a power cut at every write (docs/ENCRYPTED-DISKS.md 18.10). As root, IN A THROWAWAY VIRTUAL MACHINE ONLY.

The kernel's dm-log-writes keeps every write that reaches the disk a safe's file is on, in the order in which it was on the disk, with every flush, while a safe is filled, grows and closes. Then
the disk is made again as it was after the first n of them, for thousands of n, and each time the safe is opened with LordOS's own code (safe-e2e: the root helper, lord-vault, e2fsck) and
every file that had been said to be saved by then has to be there, whole. A third of the times the last writes that no flush had confirmed are lost at random, as a drive with a memory of its own may do.

What it doesn't prove: a drive that says it flushed and didn't. That is what real cuts are for (tests/powercut).

  safe_replay.py --yes-this-is-a-throwaway-vm FOLDER ext4|exfat|vfat POINTS [SEED]      FOLDER: safe-e2e, lord-vault
"""
import hashlib, os, random, struct, subprocess, sys, time

if len(sys.argv) < 5 or os.geteuid() or sys.argv[1] != '--yes-this-is-a-throwaway-vm':
    print(__doc__); sys.exit(2)
B, KIND, POINTS = sys.argv[2], sys.argv[3], int(sys.argv[4])
SEED = int(sys.argv[5]) if len(sys.argv) > 5 else 1
rnd = random.Random(SEED)
W, U, M = '/var/tmp/replay', 'ana', '/media/ana/Cuts'
DISK, S, P = '/media/ana/disk', '/media/ana/disk/Cuts.safe', 'cuts and nothing else 1'
GB, MB = 1 << 30, 1 << 20
SIZE = (4 if KIND == 'ext4' else 3) * GB
FLUSH, FUA, DISCARD, MARK = 1, 2, 4, 8

def sh(c, ok=False):
    r = subprocess.run(c, shell=True, capture_output=True, text=True)
    if r.returncode and not ok: raise SystemExit(f'{c}\n{r.stdout}{r.stderr}')
    return r.stdout.strip() if not r.returncode else None
def e2e(*a, env=None):
    return subprocess.run([f'{B}/safe-e2e', U, *a], capture_output=True, text=True, timeout=300).stdout
uid, gid = int(sh(f'id -u {U} || (useradd -m -s /bin/sh {U}; id -u {U})').split()[-1]), int(sh(f'id -g {U}'))
OPT = 'nosuid,nodev' + ('' if KIND == 'ext4' else f',uid={uid},gid={gid},umask=077')
os.makedirs(W, exist_ok=True); os.makedirs(DISK, exist_ok=True); os.makedirs('/run/lordos', exist_ok=True)
sh(f'chown root:{U} /media/ana; chmod 750 /media/ana; su {U} -c "mkdir -p ~/.config/lordos"')
def as_user(c, data=None): return subprocess.run(['su', U, '-s', '/bin/sh', '-c', c], input=data, capture_output=True).returncode == 0

# the disk, right after a safe in it closed: the kernel lets go of its file a moment later (the loop device frees itself). How long, when it isn't at once
def leave():
    t = time.time()
    while sh(f'umount {DISK}', ok=True) is None:
        if time.time() - t > 5: raise SystemExit(f'{DISK} is busy: ' + str(sh(f'losetup -a; dmsetup ls; fuser -vm {DISK} 2>&1', ok=True)))
        time.sleep(.01)
    if time.time() - t > .05: print(f'  the disk was free {1000 * (time.time() - t):.0f} ms after the safe closed', flush=True)

# ---- what is recorded ----
def record():
    for f, n in (('data', SIZE), ('log', 14 * GB)):
        if os.path.exists(f'{W}/{f}'): os.unlink(f'{W}/{f}')
        with open(f'{W}/{f}', 'wb') as x: x.truncate(n)
    sh({'ext4': 'mkfs.ext4 -q -F', 'exfat': 'mkfs.exfat', 'vfat': 'mkfs.vfat -F 32'}[KIND] + f' {W}/data')
    sh(f'mount -o loop,{OPT} {W}/data {DISK}')
    if KIND == 'ext4': sh(f'chown {U}: {DISK}')
    o = e2e(f'create|{S}|{(3 if KIND == "ext4" else 2) * GB}|{P}', 'wait|300', f'close|{S}')
    rec = o.split('"recovery":"')[1].split('"')[0]
    leave(); sh(f'cp --sparse=always {W}/data {W}/base')
    d, l = sh(f'losetup -f --show {W}/data'), sh(f'losetup -f --show {W}/log')
    sh(f'echo "0 {SIZE // 512} log-writes {d} {l}" | dmsetup create lw')
    sh(f'mount -o {OPT} /dev/mapper/lw {DISK}')
    saved, n = {}, 0
    def mark(t): sh(f'dmsetup message lw 0 mark {t}')
    def save(k):
        nonlocal n
        b = rnd.randbytes(k * 1024); name = f'f{n}'
        if not as_user(f'cat > {M}/{name} && sync {M}/{name} && sync {M}', b): raise SystemExit(f'{name} couldn\'t be saved')
        saved[name] = hashlib.sha256(b).hexdigest(); mark(f'saved:{n}'); n += 1
    for turn in range(3):
        mark('grow')
        p = subprocess.Popen([f'{B}/safe-e2e', U, f'open|{S}|recovery|{rec}', 'wait|600000'], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        t = time.time()
        while not os.path.ismount(M) and time.time() - t < 30: time.sleep(.05)
        time.sleep(.5)
        for i in range(8):
            save(20 + 70 * (i % 4))
            # room taken quickly and given back: it has to get longer
            as_user(f'head -c {(150 if KIND == "ext4" else 60) * MB} /dev/zero > {M}/fill{i}')
        as_user(f'rm -f {M}/fill*; sync'); save(5)
        p.kill(); p.wait()
        mark('close'); o = e2e('wait|100', f'close|{S}'); mark('closed')
        if ' done ' not in o: raise SystemExit(f'it didn\'t close: {o}')
        print(f'  turn {turn + 1}: {n} files saved, closed at {os.path.getsize(S) // MB} MB', flush=True)
    leave(); sh('dmsetup remove --retry lw'); sh(f'losetup -d {d}; losetup -d {l}')
    return rec, saved

# ---- the log: include/uapi has no header for it; drivers/md/dm-log-writes.c ----
def entries():
    f = open(f'{W}/log', 'rb'); magic, ver, count, ss = struct.unpack('<QQQI', f.read(28))
    assert magic == 0x6a736677736872 and ver == 1, 'not a log'
    at, out = ss, []
    for _ in range(count):
        f.seek(at); h = f.read(ss); sector, n, flags, dl = struct.unpack('<QQQQ', h[:32]); at += ss
        text = h[32:32 + dl].decode(errors='replace') if flags & MARK else ''
        out.append((sector, n, flags, at, text))
        if not flags & (DISCARD | MARK): at += (n * 512 + ss - 1) // ss * ss
    return f, out

# ---- one point ----
def check(gone, again, want, saved, rec):
    """The disk as it is in now (without the writes in gone; again: the ones over them), opened as a person would. None, or what is wrong. It is
    looked at through a snapshot, because opening it writes"""
    ro = sh(f'losetup -r -f --show {W}/now')
    with open(f'{W}/cow', 'wb') as x: x.truncate(2 * GB)
    cow = sh(f'losetup -f --show {W}/cow')
    sh(f'echo "0 {SIZE // 512} snapshot {ro} {cow} N 16" | dmsetup create try')
    lo = '/dev/mapper/try'
    try:
        if gone:
            with open(lo, 'r+b', buffering=0) as t, open(f'{W}/flushed', 'rb') as old:
                for y in gone: old.seek(y[0] * 512); b = old.read(y[1] * 512); t.seek(y[0] * 512); t.write(b)
                for y in again: put(y, t)
                os.fsync(t.fileno())
        if sh(f'mount -o {OPT} {lo} {DISK}', ok=True) is None:
            sh({'ext4': f'e2fsck -p {lo}', 'exfat': f'fsck.exfat -y {lo}', 'vfat': f'fsck.vfat -a {lo}'}[KIND], ok=True)
            if sh(f'mount -o {OPT} {lo} {DISK}', ok=True) is None: return 'the disk doesn\'t mount'
        o = e2e(f'open|{S}|recovery|{rec}', 'die')
        if '"mount"' not in o and KIND != 'ext4' and '"place"' in o:
            # the stick's own file system doesn't show the file until it is repaired, as Windows and every other system would ask to
            sh(f'umount {DISK}')
            out = subprocess.run({'exfat': f'fsck.exfat -y {lo}', 'vfat': f'fsck.vfat -a -w {lo}'}[KIND], shell=True, capture_output=True, text=True)
            if sh(f'mount -o {OPT} {lo} {DISK}', ok=True) is None: return 'the disk doesn\'t mount, repaired'
            o = e2e(f'open|{S}|recovery|{rec}', 'die')
            global REPAIRED
            REPAIRED += 1
            if '"mount"' not in o: return 'it doesn\'t open, and the disk was repaired: ' + o.replace('\n', ' ')[-90:] + ' | ' + out.stdout.replace('\n', ' ')[-200:]
        if '"mount"' not in o: return 'it doesn\'t open: ' + o.replace('\n', ' ')[-120:]
        bad = []
        for name in want:
            try:
                with open(f'{M}/{name}', 'rb') as x: ok = hashlib.sha256(x.read()).hexdigest() == saved[name]
            except OSError as e: ok = False
            if not ok: bad.append(name)
        o = e2e(f'close|{S}', 'die')
        if bad: return f'{len(bad)} of {len(want)} files missing or damaged: {bad[:3]}'
        return None if ' done ' in o else 'it doesn\'t close: ' + o[-120:]
    finally:
        subprocess.run([f'{B}/safe-e2e', 'end', U, 'certain'], capture_output=True)
        sh(f'umount {DISK} || umount -l {DISK}', ok=True); sh('dmsetup remove --retry try', ok=True); sh(f'losetup -d {ro}; losetup -d {cow}', ok=True)

LOG, REPAIRED = None, 0
def put(x, to):
    sector, n, flags, at, _ = x
    if flags & DISCARD or not n: return                                     # what a discard leaves can be anything: it stays as it was
    LOG.seek(at); to.seek(sector * 512); to.write(LOG.read(n * 512))

def main():
    global LOG
    print(f'safe-replay {KIND}: recording', flush=True)
    rec, saved = record()
    LOG, log = entries()
    writes = [i for i, x in enumerate(log) if not x[2] & MARK]
    cuts, on = [], None
    for i, x in enumerate(log):
        if x[4] in ('grow', 'close', 'closed'): on = x[4]
        elif on == 'close' and not x[2] & MARK: cuts.append(i)
    # the closings, the flushes, and the rest anywhere
    flushes = [i for i in writes if log[i][2] & (FLUSH | FUA)]
    pick = set(cuts if len(cuts) <= POINTS // 4 else rnd.sample(cuts, POINTS // 4))
    pick |= set(rnd.sample(flushes, min(len(flushes), POINTS // 4)))
    while len(pick) < min(POINTS, len(writes)): pick.add(rnd.choice(writes))
    print(f'  {len(writes)} writes and flushes, {len(cuts)} of them while it closed; {len(pick)} points', flush=True)
    # now: every write so far. flushed: only the ones that a flush (or FUA) has confirmed
    for x in ('now', 'flushed'): sh(f'cp --sparse=always {W}/base {W}/{x}')
    now, flushed = open(f'{W}/now', 'r+b', buffering=0), open(f'{W}/flushed', 'r+b', buffering=0)
    want, pending, bad, done, lost, t0 = [], [], 0, 0, 0, time.time()
    kinds = {'grow': 0, 'close': 0}; on = 'grow'
    for i, x in enumerate(log):
        if x[2] & MARK:
            if x[4].startswith('saved:'): want.append('f' + x[4][6:])
            elif x[4] == 'grow' or x[4] == 'close': on = x[4]
            elif x[4] == 'closed': on = 'grow'
            continue
        if x[2] & FLUSH:
            for y in pending: put(y, flushed)
            pending = []
        put(x, now)
        if x[2] & FUA: put(x, flushed)
        elif x[1]: pending.append(x)
        if i not in pick: continue
        # some of the ones that no flush confirmed never got there. The ones that stayed are put again, in order, because they may be over them
        gone = [y for y in pending if rnd.random() < .5] if len(pending) > 1 and rnd.random() < .34 else []
        lost += len(gone) > 0
        why = check(gone, [y for y in pending if y not in gone] if gone else [], want, saved, rec)
        done += 1; kinds[on] += 1
        if why:
            bad += 1; print(f'FAIL after write {i} ({on}), {len(want)} files saved: {why}', flush=True)
            if bad >= 10: break
        if done % 100 == 0: print(f'  {done} points, {bad} bad, {time.time() - t0:.0f} s', flush=True)
    print(f'safe-replay {KIND}: {done} points ({kinds["grow"]} while it was used and grew, {kinds["close"]} while it closed; {lost} with writes lost; {REPAIRED} needed the stick\'s own repair first), {len(saved)} files, seed {SEED}: {bad} failed')
    return bad != 0

sys.exit(main())
