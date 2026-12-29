#!/usr/bin/env python3
# backup_downgrade_e2e.py — back to an older LordOS and here again, with that one's own lord-server (docs/BACKUP-JOBS.md 16.2 and
# 16.7, 1): OLD=<a build of an older release>/server python3 tests/backup_downgrade_e2e.py
#   git archive v0.8.10.4-beta | tar -x -C /somewhere/old && make -C /somewhere/old/server build/lord-server-test
# Each phase is a headless lord-server-test, of one version or the other, over the same made-up home and disks, and one script
# that asks lord.backup. Nothing is copied again in either direction, the older one goes on with the first job, what it changes
# comes back, the other jobs are still there, and it can't take a destination's encryption off. Backups that open with a key set it doesn't
# see: it makes none there, changes no byte of them, and here they go on.
#
# It never sees the person's own things: a user and mount namespace of its own, an empty folder over the real home, a tmpfs over
# /run (no session's sockets), and HOME and XDG_RUNTIME_DIR in a fresh folder. The disks are tmpfs of that namespace,
# mounted in that home: a backup never goes into another disk.
import hashlib, json, os, pwd, shutil, signal, subprocess, sys, tempfile, time

SERVER = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OLD = os.environ.get("OLD", "")
if not OLD or not os.access(os.path.join(OLD, "build/lord-server-test"), os.X_OK):
    print("backup-downgrade-e2e: skipped: needs OLD=<an older release's server folder, with build/lord-server-test>")
    sys.exit(0)
OLD = os.path.abspath(OLD)
if not os.access(os.path.join(SERVER, "build/backup-keys-test"), os.X_OK):
    print("backup-downgrade-e2e: skipped: needs build/backup-keys-test")
    sys.exit(0)
if len(sys.argv) < 2:                                           # outside: the namespace, and this file again in it
    me = pwd.getpwuid(os.getuid())
    d = tempfile.mkdtemp(prefix="lord-bkdown-")
    for n in ("home", "run", "fake", "home/A", "home/B", "home/C", "home/E"):
        os.mkdir(os.path.join(d, n), 0o700)
    rc = subprocess.call(["unshare", "-Urm", "--kill-child", sys.executable, os.path.abspath(__file__), d, str(me.pw_uid), str(me.pw_gid), me.pw_name, os.path.realpath(me.pw_dir)], env={**os.environ, "OLD": OLD})
    shutil.rmtree(d, ignore_errors=True)
    sys.exit(rc)
D, UID, GID, USER, REALHOME = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), sys.argv[4], sys.argv[5]
HOME, RUN = os.path.join(D, "home"), os.path.join(D, "run")
# (the real home is covered last: this file and the two versions may be in it)
HOLD = {}
for k, v in (("new", SERVER), ("old", OLD)):
    HOLD[k] = os.path.join(D, k)
    os.mkdir(HOLD[k])
    subprocess.check_call(["mount", "--rbind", os.path.dirname(v), HOLD[k]])
subprocess.check_call(["mount", "-t", "tmpfs", "-o", "mode=755", "tmpfs", "/run"])
if os.path.isdir("/media"):
    subprocess.check_call(["mount", "-t", "tmpfs", "-o", "mode=755", "tmpfs", "/media"])
# and a /dev with nothing of the machine: a lord-server that finds a camera or a loopback opens it
dev = os.path.join(D, "dev")
os.mkdir(dev)
subprocess.check_call(["mount", "-t", "tmpfs", "-o", "mode=755", "tmpfs", dev])
for n in ("null", "zero", "full", "random", "urandom"):
    open(os.path.join(dev, n), "w").close()
    subprocess.check_call(["mount", "--bind", "/dev/" + n, os.path.join(dev, n)])
os.mkdir(os.path.join(dev, "shm"), 0o1777)
subprocess.check_call(["mount", "--rbind", dev, "/dev"])
for n in "ABCE":                                                # (with less than 512 MB free, old backups are deleted)
    subprocess.check_call(["mount", "-t", "tmpfs", "-o", "mode=700,size=1g", "tmpfs", os.path.join(HOME, n)])
subprocess.check_call(["mount", "--bind", os.path.join(D, "fake"), REALHOME])

MARK = "a line that only my own file has"


def put(rel, text):
    p = os.path.join(HOME, rel)
    os.makedirs(os.path.dirname(p), exist_ok=True)
    with open(p, "w") as f:
        f.write(text)
    os.utime(p, (1700000000, 1700000000))


for i in range(20):
    put("Documents/d%d.txt" % i, MARK + "\n%d\n" % i)
for i in range(5):
    put("Pictures/p%d.jpg" % i, "a picture %d\n" % i)
put("Music/song.ogg", "a song\n")
put("Videos/film.mkv", "a film\n")
put(".config/lordos/settings.json", json.dumps({"language": "en", "languages": ["en"], "welcomeShown": True, "firstStartDone": True, "schema": 1}))

PRE = r"""
globalThis.__lordEvent = () => {};
globalThis.__lordBackup = () => {};
const B = lord.backup, D = '@D@', PASS = 'a long passphrase', S = () => B.status();
const ok = (c, what) => lord.log('E2E ' + (c ? 'ok ' : 'FAIL ') + what);
const code = (fn) => { try { return 'no error: ' + JSON.stringify(fn()); } catch (e) { return String((e && e.message) || e); } };
const wait = async (fn, what, s = 20) => {
  for (const end = Date.now() + s * 1000; Date.now() < end;) { let v; try { v = fn(); } catch (e) { v = null; } if (v) return v; await new Promise((r) => setTimeout(r, 20)); }
  ok(false, 'in time: ' + what + ' ' + JSON.stringify(S()).slice(0, 1500)); return null;
};
const nap = (ms) => new Promise((r) => setTimeout(r, ms));
// the first destination of the first job, asked for as every version does: what its new backup says
const now = async (what) => {
  await wait(() => S().destAvailable && !S().checking && B.list(), what + ': the disk');
  const had = B.list().length, id = S().last.id; await nap(1100);
  B.runNow(); await wait(() => S().last.id && S().last.id !== id && S().state === 'idle' && B.list().length === had + 1, what);
  return S().last;
};
// (the settings files that LordOS itself has just written are new; the person's own files are looked at from outside, below)
const same = (l, what) => ok(l.ok === 1 && l.copied <= 4 && l.linked >= 25 && !l.errors, what + ': only LordOS\'s own settings are new: ' + l.copied + ' copied, ' + l.linked + ' as they were');
const jobs = () => B.config({ jobs: true });
(async () => {
"""
POST = r"""
  lord.log('E2E DONE');
})().catch((e) => { ok(false, 'the script: ' + e + ' ' + (e && e.stack)); lord.log('E2E DONE'); });
"""
PHASES = [
    ("old", "the older one makes the first backup", r"""
  ok(!('jobs' in S()), 'it knows of no jobs');
  B.configure({ dest: D + '/A', interval: 'manual', pauseOnBattery: false, encrypt: false, exclude: ['Music'] });
  await wait(() => S().dest === D + '/A' && S().destAvailable, 'its destination');
  const l = await now('its backup');
  ok(l.ok === 1 && l.copied >= 26, 'made: ' + l.copied + ' copied');
"""),
    ("new", "here", r"""
  const c = await wait(jobs, 'the settings');
  ok(c.jobs.length === 1 && c.jobs[0].id === '00000000' && c.jobs[0].dests[0].path === D + '/A' && c.jobs[0].dests[0].interval === 'manual' && c.jobs[0].exclude.join() === 'Music' && c.pauseOnBattery === false,
    'what there was is the first job: ' + JSON.stringify(c));
  same(await now('the first one here'), 'the first backup after updating');
  ok(B.configure({ ...c, jobs: [{ ...c.jobs[0], dests: [{ ...c.jobs[0].dests[0], interval: 'daily', at: '03:00' }] },
    { name: 'Photos', icon: 'pictures', sources: ['Pictures'], exclude: [], dests: [{ path: D + '/B', include: null, interval: 'manual', at: null, encrypt: false }] }] }) === true, 'a second job');
  await wait(() => !S().choices.some((x) => x.pending), 'taken');
  const P = jobs().jobs[1];
  B.runNow({ job: P.id });
  await wait(() => S().jobs[1].dests[0].last.id, 'its backup');
  ok(S().jobs[1].dests[0].last.files === 5, 'its own files');
"""),
    ("old", "back", r"""
  const c = B.config();
  ok(c.dest === D + '/A' && c.interval === 'daily' && c.exclude.join() === 'Music' && c.pauseOnBattery === false, 'the first job is there: ' + JSON.stringify(c));
  same(await now('its backup'), 'the first backup after going back');
  B.configure({ ...c, interval: 'weekly', exclude: ['Music', 'Videos'] });
  ok(B.config().interval === 'weekly', 'changed there');
"""),
    ("new", "here again", r"""
  const c = await wait(jobs, 'the settings');
  const [J, P] = c.jobs;
  ok(c.jobs.length === 2 && J.dests.length === 1 && J.dests[0].path === D + '/A' && J.dests[0].interval === 'weekly' && J.exclude.join() === 'Music,Videos', 'what it changed comes: ' + JSON.stringify(J));
  ok(P.name === 'Photos' && P.dests[0].path === D + '/B' && S().settings === 'ok', 'and the other job is as it was');
  same(await now('its backup'), 'the first backup here again');
  // the first destination is another one now, encrypted
  ok(B.configure({ ...c, jobs: [{ ...J, dests: [{ path: D + '/E', include: null, interval: 'manual', at: null, encrypt: true }] }, P] }) === true, 'an encrypted one');
  await wait(() => !S().choices.some((x) => x.pending), 'taken');
  await wait(() => B.unlock(PASS, true) === true, 'its passphrase');
  await wait(() => S().destEncrypted && !S().locked, 'set');
  const l = await now('its backup');
  ok(l.ok === 1 && l.copied >= 25 && S().encrypted, 'made: ' + l.copied);
"""),
    ("old", "back, with an encrypted one", r"""
  const c = B.config();
  ok(c.dest === D + '/E' && c.encrypt === true, 'it is told so: ' + JSON.stringify(c));
  await wait(() => S().destEncrypted && S().locked, 'locked');
  B.unlock(PASS, false);
  await wait(() => !S().locked, 'the same passphrase opens it');
  same(await now('its backup'), 'an encrypted backup there');
  B.configure({ ...c, encrypt: false });
  lord.log('E2E ok there, encrypt says ' + B.config().encrypt);
"""),
    ("write", "its settings say no encryption", None),
    ("new", "here, after it was turned off there", r"""
  const c = await wait(jobs, 'the settings');
  ok(c.jobs[0].dests[0].path === D + '/E' && c.jobs[0].dests[0].encrypt === true, 'an older LordOS can\'t turn it off: ' + JSON.stringify(c.jobs[0].dests));
  await wait(() => S().destEncrypted && S().locked, 'locked');
  B.unlock(PASS, false);
  await wait(() => !S().locked, 'opened');
  same(await now('its backup'), 'the encrypted one here');
  // only a part of the home: an older one can't do that, so it is told of no destination
  const J = c.jobs[0];
  ok(B.configure({ ...jobs(), jobs: [{ ...J, dests: [{ path: D + '/C', include: ['Documents'], interval: 'daily', at: null, encrypt: false }] }, c.jobs[1]] }) === true, 'a part');
  await wait(() => !S().choices.some((x) => x.pending), 'taken');
"""),
    ("old", "back, with a first job it can't do", r"""
  const c = B.config();
  ok(!c.dest && c.exclude.join() === 'Music,Videos', 'no destination, and what isn\'t copied is still known: ' + JSON.stringify(c));
  const r = code(() => B.runNow());
  await nap(1500);
  ok(!S().last.id, 'it makes no backup: ' + r);
"""),
    ("new", "here, at the end", r"""
  const c = await wait(jobs, 'the settings');
  ok(c.jobs.length === 2 && c.jobs[0].dests.length === 1 && c.jobs[0].dests[0].path === D + '/C' && c.jobs[0].dests[0].include.join() === 'Documents' && c.jobs[0].exclude.join() === 'Music,Videos', 'everything is there: ' + JSON.stringify(c.jobs));
"""),
]
# then another home, whose backups open with a key set (docs/BACKUP-KEYS.md): backup-keys-test leaves it with one made. @K@ is its disk
KEYED = [
    ("new", "with a key set", r"""
  const c = await wait(jobs, 'the settings'), d = c.jobs[0].dests[0];
  ok(d.keys && d.encrypt === true && S().keySets.length === 1 && !S().keySets[0].open, 'its backups open with a set, which is shut: ' + JSON.stringify(d));
  const l = await now('its backup');
  ok(l.ok === 1 && B.list().length === 2, 'a second one, with nobody typing the password');
"""),
    ("old", "back, with a key set", r"""
  const c = B.config();
  ok(!c.dest, 'no destination: ' + JSON.stringify(c));
  const r = code(() => B.runNow());
  await nap(1500);
  ok(!S().last.id, 'it makes no backup: ' + r);
  B.configure({ ...c, exclude: ['Music'] });
  ok(B.config().exclude.join() === 'Music', 'changed there');
"""),
    ("new", "here again, with the key set", r"""
  const c = await wait(jobs, 'the settings'), d = c.jobs[0].dests[0];
  ok(c.jobs.length === 1 && c.jobs[0].dests.length === 1 && d.keys && d.encrypt === true && c.jobs[0].exclude.join() === 'Music', 'as it was, and what was changed there: ' + JSON.stringify(c.jobs));
  const l = await now('its backup');
  ok(l.ok === 1 && B.list().length === 3 && S().keySets.length === 1, 'it goes on');
"""),
    ("old", "back, and the same disk is chosen there", r"""
  B.configure({ ...B.config(), dest: '@K@', interval: 'manual', encrypt: false });
  await wait(() => S().dest === '@K@' && S().destAvailable, 'its destination');
  const l = await now('its backup');
  ok(l.ok === 1, 'a plain one, in a folder of its own');
"""),
    ("new", "here, with both", r"""
  const c = await wait(jobs, 'the settings'), D_ = c.jobs[0].dests, k = D_.find((d) => d.keys), p = D_.find((d) => !d.keys);
  ok(D_.length === 2 && k && k.encrypt === true && p && p.path === '@K@', 'the encrypted one stays, and the one chosen there is another: ' + JSON.stringify(D_));
  const of = (d) => S().jobs[0].dests.find((x) => x.id === d.id);
  await wait(() => of(k).count === 3 && of(p).count === 1, 'their backups');
  await nap(1100);
  B.runNow({ job: c.jobs[0].id, dest: k.id });
  await wait(() => of(k).count === 4 && !of(k).why, 'and it goes on');
"""),
]
ENV = {"PATH": "/usr/bin:/bin", "HOME": HOME, "XDG_RUNTIME_DIR": RUN, "LANG": "C.UTF-8", "LORD_GPU": "0", "LORD_BACKUP_NOPRIO": "1"}
checks = failed = 0


def check(good, what):
    global checks, failed
    checks += 1
    if not good:
        failed += 1
        print("  FAIL " + what)


def plain(disk):
    """is a line of the person's files in the clear anywhere on that disk?"""
    for d, _, names in os.walk(os.path.join(HOME, disk)):
        for n in names:
            with open(os.path.join(d, n), "rb") as f:
                if MARK.encode() in f.read():
                    return True
    return False


def kept(disk):
    """how many backups are on that disk, and how many of the person's own files were stored more than once"""
    seen, n = {}, 0
    for top in sorted(os.listdir(os.path.join(HOME, disk, "LordOS-Backups"))):
        for s in sorted(os.listdir(os.path.join(HOME, disk, "LordOS-Backups", top))):
            if os.path.isdir(os.path.join(HOME, disk, "LordOS-Backups", top, s, "Documents")):
                n += 1
                for f in ["Documents/d%d.txt" % i for i in range(20)] + ["Pictures/p%d.jpg" % i for i in range(5)]:
                    seen.setdefault(f, set()).add(os.stat(os.path.join(HOME, disk, "LordOS-Backups", top, s, f)).st_ino)
    return n, sum(len(v) > 1 for v in seen.values()), len(seen)


def sealed_folder():
    """what the older one must leave as it is, byte by byte: the encrypted backups, and this computer's keys and what it knows of them"""
    out = []
    for root in [os.path.join(KHOME, "Disk/LordOS-Backups", n) for n in os.listdir(os.path.join(KHOME, "Disk/LordOS-Backups")) if n.endswith(".v2")] + [os.path.join(KHOME, ".local/share/lordos/backup")]:
        for d, dirs, names in os.walk(root):
            dirs.sort()
            for n in sorted(names):
                p = os.path.join(d, n)
                with open(p, "rb") as f:
                    out.append((os.path.relpath(p, KHOME), os.stat(p).st_mtime_ns, hashlib.sha256(f.read()).hexdigest()))
    return out


KHOME = os.path.join(D, "two")
before = None
for which, what, body in PHASES + [("keys", "a home with a key set", None)] + KEYED:
    if which == "keys":
        os.makedirs(os.path.join(KHOME, "Disk"))
        subprocess.check_call(["mount", "-t", "tmpfs", "-o", "mode=700,size=1g", "tmpfs", os.path.join(KHOME, "Disk")])
        p = subprocess.run(["unshare", "--user", "--map-user=%d" % UID, "--map-group=%d" % GID, os.path.join(HOLD["new"], "server/build/backup-keys-test"), "leave", KHOME, os.path.join(KHOME, "Disk"), USER], cwd=os.path.join(HOLD["new"], "server"),
                           env={"PATH": "/usr/bin:/bin", "HOME": KHOME, "TMPDIR": D, "LANG": "C.UTF-8", "LORD_BACKUP_NOPRIO": "1"}, capture_output=True, text=True, timeout=180)
        check(p.returncode == 0, what + ": " + (p.stdout + p.stderr)[-1500:])
        if p.returncode:
            break
        HOME = ENV["HOME"] = KHOME
        put(".config/lordos/settings.json", json.dumps({"language": "en", "languages": ["en"], "welcomeShown": True, "firstStartDone": True, "schema": 1}))
        continue
    if HOME == KHOME:
        before = sealed_folder()
        check(len(before) > 6, "there are encrypted backups: %d files" % len(before))
    if which == "write":                                        # 0.8.10.4's window writes it like this after "Don't Encrypt"
        p = os.path.join(HOME, ".config/lordos/backup.json")
        with open(p) as f:
            o = json.load(f)
        check("jobs" not in o, "the older one saved its settings: " + json.dumps(o))
        if o.get("encrypt"):
            print("  (0.8.10.4 kept \"encrypt\" by itself: the file is written without it)")
            o["encrypt"] = False
            with open(p, "w") as f:
                json.dump(o, f)
        continue
    theme, logp = os.path.join(D, "theme.js"), os.path.join(D, "server.log")
    with open(theme, "w") as f:
        f.write((PRE + body + POST).replace("@D@", HOME).replace("@K@", os.path.join(HOME, "Disk")))
    shutil.rmtree(os.path.join(HOME, ".cache"), ignore_errors=True)
    server_dir = os.path.join(HOLD[which], "server")
    with open(logp, "w") as log:
        p = subprocess.Popen(["unshare", "--user", "--map-user=%d" % UID, "--map-group=%d" % GID, "env", "-i"] + ["%s=%s" % kv for kv in ENV.items()] +
                             [os.path.join(server_dir, "build/lord-server-test"), "--headless", "800x600", "--theme", theme, "--fonts", "../assets/fonts", "--shell", "../assets/shell", "--user", USER],
                             cwd=server_dir, stdout=log, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL, start_new_session=True)
    end, text = time.time() + 90, ""
    while time.time() < end and "E2E DONE" not in text and p.poll() is None:
        time.sleep(0.1)
        text = ""
        for d, names in [(D, ["server.log"])] + [(a, c) for a, _, c in os.walk(os.path.join(HOME, ".cache"))]:
            for n in names:
                if n.endswith(".log"):
                    with open(os.path.join(d, n), errors="replace") as f:
                        text += f.read()
    try:
        os.killpg(p.pid, signal.SIGTERM)
        p.wait(10)
    except ProcessLookupError:                                  # it ended by itself: its log is told below
        p.wait()
    except (OSError, subprocess.TimeoutExpired):
        os.killpg(p.pid, signal.SIGKILL)
        p.wait()
    lines = [x.split("E2E ", 1)[1] for x in text.split("\n") if "E2E " in x]
    print("%s, %s: %d" % (which, what, sum(x != "DONE" for x in lines)))
    for x in lines:
        if x != "DONE":
            check(x.startswith("ok "), x)
        if os.environ.get("V"):
            print("    " + x[:300])
    check("DONE" in lines, what + ": the script didn't end\n" + text[-2500:])
    if which == "old" and HOME == KHOME:
        after = sealed_folder()
        check(after == before, "the older one changed nothing of the encrypted backups: %s" % [x[0] for x in set(after) ^ set(before)][:6])


HOME = os.path.join(D, "home")
def stored_again(disk):
    """what a backup stored although an earlier one on that disk had that path (the sizes of the files may differ: both made it)"""
    seen, again = {}, set()
    root = os.path.join(HOME, disk, "LordOS-Backups")
    for top in sorted(os.listdir(root)):
        for snap in sorted(os.listdir(os.path.join(root, top))):
            base = os.path.join(root, top, snap)
            if not os.path.isdir(os.path.join(base, "Documents")):
                continue
            for d, _, names in os.walk(base):
                for n in names:
                    f = os.path.join(d, n)
                    rel, ino = os.path.relpath(f, base), os.lstat(f).st_ino
                    if rel in seen and seen[rel] != ino:
                        again.add(rel)
                    seen[rel] = ino
    return again, set(seen)


for disk, n in (("A", 4), ("E", 3)):
    again, names = stored_again(disk)
    print("  %s, stored again: %s" % (disk, ", ".join(sorted(again)) or "nothing"))
    check(all(x.startswith(".config/lordos/") for x in again), disk + ": only LordOS's own settings are stored again: " + ", ".join(sorted(again)))
    check(kept(disk) == (n, 0, 25), "%s: %d backups by both, and each of the person's files stored once: %s" % (disk, n, kept(disk)))
check(plain("A") and plain("C") is False and not plain("E"), "in the clear: only on the disk that isn't encrypted")
print("backup-downgrade-e2e: %d checks, %d failed" % (checks, failed))
sys.exit(1 if failed else 0)
