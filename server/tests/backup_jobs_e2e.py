#!/usr/bin/env python3
# backup_jobs_e2e.py — lord.backup with several jobs, for real (docs/BACKUP-JOBS.md 16.5, 16.7): a headless build/lord-server-test
# whose only script is DRIVER, below. `make -C server e2e-backup-jobs`
#
# It never sees the person's own things: a user and mount namespace of its own, an empty folder over the real home, a tmpfs over
# /run (no session's sockets), and HOME and XDG_RUNTIME_DIR in a fresh folder. The disks are tmpfs of that namespace, and so is one
# more mounted inside the home, which no job can have as a source.
import json, os, pwd, shutil, signal, subprocess, sys, tempfile, time

SERVER = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LSRV = os.path.join(SERVER, "build", "lord-server-test")
UID, GID = os.getuid(), os.getgid()
USER = pwd.getpwuid(UID).pw_name
REALHOME = os.path.realpath(pwd.getpwuid(UID).pw_dir)

DRIVER = r"""
globalThis.__lordEvent = () => {};
let events = 0, last = null;
globalThis.__lordBackup = (s) => { events++; last = s; };
const B = lord.backup, HOME = '@HOME@';
const ok = (c, what) => lord.log('E2E ' + (c ? 'ok ' : 'FAIL ') + what);
const code = (fn) => { try { const r = fn(); return 'no error: ' + JSON.stringify(r); } catch (e) { return String((e && e.message) || e); } };
const refused = (fn, want, what) => { const c = code(fn); ok(c.includes(want), what + ' → ' + c); };
const wait = async (fn, what, s = 20) => {
  for (let i = 0; i < s * 50; i++) { let v; try { v = fn(); } catch (e) { v = null; } if (v) return v; await new Promise((r) => setTimeout(r, 20)); }
  ok(false, 'in time: ' + what + ' ' + JSON.stringify(B.status()).slice(0, 3000));
  return null;
};
const conf = () => B.config({ jobs: true });
const dest = (path, more = {}) => ({ path: HOME + '/' + path, include: null, interval: 'manual', at: null, encrypt: false, ...more });
const st = (j, d) => { const x = B.status().jobs.find((q) => q.id === j); return x && x.dests.find((q) => q.id === d); };
const settled = () => !B.status().choices.some((c) => c.pending);
const quiet = () => { const s = B.status(); return !s.now.length && s.jobs.every((j) => j.dests.every((d) => !d.checking && d.state !== 'waiting')); };

(async () => {
  const c0 = conf();
  ok(c0 && c0.jobs.length === 1 && c0.jobs[0].id === '00000000' && c0.jobs[0].dests.length === 0, 'the settings are known from the start');
  await wait(() => last, 'the first event');
  ok(last && last.jobs.length === 1 && last.last.ok === 1 && last.last.when === 0, 'an event says so, and nothing has failed yet');
  ok(last.state === 'idle' && last.dest === '' && last.destAvailable === false && last.jobs[0].dests.length === 0, 'without a destination: ' + last.state);
  // the fixture that the menu bar item and the window are built from says the same of a LordOS with nothing set up
  const N = @NEW@;
  const flat = (o, at, out) => { for (const [k, v] of Object.entries(o)) { if (v && typeof v === 'object') { out[at + k] = Array.isArray(v) ? 'list' : 'object'; flat(v, at + k + '.', out); } else out[at + k] = v; } return out; };
  for (const [what, real, want] of [['status', last, N.status], ['config', c0, N.config]]) {
    const a = flat(real, '', {}), b = flat(want, '', {}), own = ['reads', 'battery', 'checking'];
    const odd = [...new Set([...Object.keys(a), ...Object.keys(b)])].filter((k) => !own.includes(k) && a[k] !== b[k]).map((k) => k + ': ' + JSON.stringify(a[k]) + ', not ' + JSON.stringify(b[k]));
    ok(!odd.length, 'the fixture\'s "new", ' + what + ': ' + odd.join('; '));
  }

  // two jobs, a source that is another disk, and marks
  ok(B.configure({ ...c0, jobs: [
    { ...c0.jobs[0], exclude: ['Music'], dests: [dest('DiskA'), dest('DiskB', { include: ['Documents'] })] },
    { name: 'Photos', icon: 'pictures', sources: ['Pictures', 'OtherDisk'], exclude: [], dests: [dest('DiskB'), dest('DiskC')] },
  ] }) === true, 'configure');
  const c1 = conf(), [J, P] = c1.jobs;
  ok(c1.jobs.length === 2 && /^[0-9a-f]{8}$/.test(P.id) && P.dests.every((d) => /^[0-9a-f]{8}$/.test(d.id)) && J.dests.length === 2, 'everything new has its id at once: ' + JSON.stringify(c1));
  await wait(settled, 'the choices');
  const bad = B.status().choices.find((c) => c.path === 'OtherDisk');
  ok(bad && bad.source && !bad.ok && bad.error === 'backup.sourceOutside', 'a source that is another disk is refused: ' + JSON.stringify(bad));
  ok(JSON.stringify(conf().jobs[1].sources) === '["Pictures"]', 'and it isn\'t in the settings');
  const [A1, A2] = J.dests, [P1, P2] = P.dests;
  refused(() => B.configure(c1), 'backup.changedMeanwhile', 'settings made from others');

  ok(B.runNow({ all: true }) === true, 'run now, all');
  await wait(() => [[J, A1], [J, A2], [P, P1], [P, P2]].every(([j, d]) => st(j.id, d.id).last.id), 'four backups');
  await wait(quiet, 'the end');
  ok(st(P.id, P2.id).last.files === 1 && st(J.id, A2.id).last.files === 2, 'each with what is its own: ' + st(P.id, P2.id).last.files + ', ' + st(J.id, A2.id).last.files);

  // an `at` that isn't one is an error, never the first destination
  const id = B.list({ job: P.id })[0].id;
  for (const [name, at] of Object.entries({ unknown: { job: 'ffffffff' }, 'no such destination': { job: J.id, dest: P1.id }, nothing: {}, 'only a destination': { dest: A1.id },
    'not a text': { job: 5 }, 'a text cut by a NUL': { job: J.id + '\0' }, 'a destination cut by a NUL': { job: J.id, dest: A1.id + '\0x' }, 'not an object': 'all', a_number: 7 })) {
    for (const [what, fn] of Object.entries({ runNow: () => B.runNow(at), pause: () => B.pause(true, at), cancel: () => B.cancel(at), lock: () => B.lock(at), list: () => B.list(at),
      ls: () => B.ls(id, '', at), path: () => B.path(id, at), remove: () => B.remove(id, at), unlock: () => B.unlock('a passphrase', false, at), unlockSecret: () => B.unlockSecret(0, 0, false, at) }))
      { const c2 = code(fn); ok(c2.includes('backup.noSuchJob') || (what === 'unlockSecret' && c2.includes('missing passphrase')), what + ', ' + name + ' → ' + c2); }
  }
  for (const o of [{ job: 'ffffffff' }, { dest: A1.id }, { all: true }, { job: 5 }, { job: J.id + '\0' }]) refused(() => B.restore(id, 'Documents', o), 'backup.noSuchJob', 'restore, ' + JSON.stringify(o));
  for (const [what, fn] of Object.entries({ list: () => B.list({ all: true }), remove: () => B.remove(id, { all: true }), create: () => B.unlock('a passphrase', true, { all: true }) })) refused(fn, 'backup.noSuchJob', what + ' of all');
  ok(quiet() && !B.status().jobs.some((j) => j.dests.some((d) => d.state === 'paused')) && B.list({ job: P.id }).length === 1, 'and nothing was done');

  // a refused source takes the marks under it with it: that destination copies nothing, and the settings can still be saved
  let m = conf();
  ok(B.configure({ ...m, jobs: [m.jobs[0], { ...m.jobs[1], sources: ['Pictures', 'Lost'], dests: [...m.jobs[1].dests, dest('DiskA', { include: ['Lost/x'] })] }] }) === true, 'a mark under a source that isn\'t there');
  await wait(settled, 'the answer');
  m = conf();
  const E = m.jobs[1].dests[2];
  ok(E && JSON.stringify(E.include) === '[]' && JSON.stringify(m.jobs[1].sources) === '["Pictures"]', 'an empty include is left: ' + JSON.stringify(m.jobs[1]));
  B.runNow({ job: P.id, dest: E.id });
  await wait(() => st(P.id, E.id).last.error, 'it is told');
  ok(st(P.id, E.id).last.error === 'backup.sourceMissing' && st(P.id, E.id).state === 'failed' && !B.list({ job: P.id, dest: E.id })?.length, 'nothing is copied there: ' + st(P.id, E.id).last.error);
  ok(B.configure({ ...m, jobs: [m.jobs[0], { ...m.jobs[1], name: 'My photos' }] }) === true && conf().jobs[1].name === 'My photos' && JSON.stringify(conf().jobs[1].dests[2].include) === '[]', 'the job can be renamed, and it is still empty');
  m = conf();
  refused(() => B.configure({ ...m, jobs: [m.jobs[0], { ...m.jobs[1], dests: [...m.jobs[1].dests, dest('DiskC/new', { include: [] })] }] }), 'backup.badConfig', 'a new one like that');
  // everything of it excluded isn't "it isn't there"
  ok(B.configure({ ...m, jobs: [m.jobs[0], { ...m.jobs[1], name: 'Photos', exclude: ['Pictures'], dests: m.jobs[1].dests.slice(0, 2) }] }) === true, 'and it goes');
  B.runNow({ job: P.id, dest: P2.id });
  await wait(() => st(P.id, P2.id).last.error, 'excluded');
  ok(st(P.id, P2.id).last.error === 'backup.allExcluded', 'everything excluded: ' + st(P.id, P2.id).last.error);
  m = conf();
  B.configure({ ...m, jobs: [m.jobs[0], { ...m.jobs[1], exclude: [] }] });

  // of one destination
  ok(B.path(id, { job: P.id, dest: P1.id }).includes('/DiskB/LordOS-Backups/') && B.path(id, { job: P.id, dest: P1.id }).includes('~' + P.id + '/'), 'path: ' + B.path(id, { job: P.id, dest: P1.id }));
  const ls = await wait(() => B.ls(id, '', { job: P.id }), 'ls');
  ok(ls && ls.map((e) => e.name).join() === 'Pictures', 'ls: ' + JSON.stringify(ls));
  B.pause(true, { all: true });
  ok(B.status().jobs.every((j) => j.dests.every((d) => d.state === 'paused')), 'pause, all');
  B.pause(false, { all: true });
  ok(B.status().jobs.every((j) => j.dests.every((d) => d.state !== 'paused')), 'and on again');
  lord.fs.rename(HOME + '/Pictures/p.bin', 'old.bin');
  ok(B.restore(id, ['Pictures/p.bin'], { suffix: ' (r)', job: P.id, dest: P1.id }) === true, 'restore');
  const r = await wait(() => B.status().restore.done && B.status().restore, 'the restore');
  ok(r && r.ok && r.files === 1 && r.job === P.id && r.dest === P1.id, 'restored: ' + JSON.stringify(r));

  // encryption of one, and the lock of all
  let c = conf();
  ok(B.configure({ ...c, jobs: [c.jobs[0], c.jobs[1], { name: 'Secret', icon: 'folder', sources: ['Documents'], exclude: [], dests: [dest('DiskC', { encrypt: true })] }] }) === true, 'one more job');
  await wait(settled, 'taken');
  const S = conf().jobs[2], s = { job: S.id, dest: S.dests[0].id };
  B.runNow(s);
  await wait(() => st(s.job, s.dest).state === 'locked', 'locked');
  ok(B.unlock('a long passphrase', true, s) === true, 'encrypt');
  await wait(() => st(s.job, s.dest).last.id, 'its backup');
  ok(st(s.job, s.dest).encrypted && !st(s.job, s.dest).locked && !st(P.id, P2.id).encrypted, 'it is, and the other one on that disk isn\'t');
  B.lock();
  ok(st(s.job, s.dest).locked, 'lock, of all');
  B.unlock('a long passphrase', false, { all: true });
  await wait(() => !st(s.job, s.dest).locked, 'opened');

  // without `at`, as always: the first one
  const n = B.list().length;
  await new Promise((r2) => setTimeout(r2, 1100));
  B.runNow();
  await wait(() => B.list() && B.list().length === n + 1, 'one more of the first');
  const o = B.config();
  ok(o.dest === HOME + '/DiskA' && o.interval === 'manual' && o.exclude.join() === 'Music' && !('jobs' in o), 'config, as always: ' + JSON.stringify(o));
  ok(B.configure({ ...o, interval: 'daily' }) === true && conf().jobs[0].dests[0].interval === 'daily' && conf().jobs.length === 3, 'configure, as always, leaves the rest');
  ok(events > 5, events + ' events');
  c = conf();
  ok(B.configure({ ...c, jobs: c.jobs.filter((j) => j.id !== P.id) }) === true && !st(P.id, P1.id), 'a job removed');
  refused(() => B.runNow({ job: P.id }), 'backup.noSuchJob', 'and it is no more');
  lord.log('E2E DONE');
})().catch((e) => { ok(false, 'the script: ' + e + ' ' + (e && e.stack)); lord.log('E2E DONE'); });
"""


def skip(why):
    print("skipped: needs " + why)
    sys.exit(77)


if not os.access(LSRV, os.X_OK):
    skip("build/lord-server-test (make -C server build/lord-server-test)")
if not shutil.which("unshare") or subprocess.run(["unshare", "-Urm", "true"], capture_output=True).returncode:
    skip("unprivileged user namespaces")
D = os.path.realpath(tempfile.mkdtemp(prefix="bkjobs-e2e.", dir=os.environ.get("TMPDIR") or "/tmp"))
if D.startswith(REALHOME + "/"):
    skip("a scratch folder outside the home folder (TMPDIR)")
HOME, RUN, FAKE = (os.path.join(D, n) for n in ("home", "run", "fake"))
MOUNTS = [os.path.join(HOME, n) for n in ("DiskA", "DiskB", "DiskC", "OtherDisk")]
for d in [HOME, RUN, FAKE, os.path.join(HOME, ".config/lordos")] + MOUNTS:
    os.makedirs(d, mode=0o700, exist_ok=True)
for rel, data in {"Documents/a.txt": b"one\n", "Documents/b.txt": b"two\n", "Pictures/p.bin": os.urandom(200000), "Music/m.bin": b"m" * 1000}.items():
    p = os.path.join(HOME, rel)
    os.makedirs(os.path.dirname(p), exist_ok=True)
    with open(p, "wb") as f:
        f.write(data)
with open(os.path.join(HOME, ".config/lordos/settings.json"), "w") as f:
    json.dump({"language": "en", "languages": ["en"], "welcomeShown": True, "firstStartDone": True, "schema": 1}, f)
with open(os.path.join(SERVER, "tests/fixtures/backup-status-jobs.json")) as f:
    NEW = json.load(f)["new"]
THEME = os.path.join(D, "theme.js")
with open(THEME, "w") as f:
    f.write(DRIVER.replace("@HOME@", HOME).replace("@NEW@", json.dumps(NEW)))

env = {"PATH": "/usr/bin:/bin", "HOME": HOME, "XDG_RUNTIME_DIR": RUN, "LANG": "C.UTF-8", "LORD_GPU": "0", "LORD_BACKUP_NOPRIO": "1"}
# the paths are sh's positional parameters, never part of its text; then this account again, in a nested namespace
# (nor its cameras: a lord-server that finds the loopback of LordOS Studio opens it)
inner = ('for v in /dev/video*; do [ ! -e "$v" ] || mount --bind /dev/null "$v" || exit 1; done; mount --bind "$1" "$2" && mount -t tmpfs -o mode=755 tmpfs /run && { [ ! -d /media ] || mount -t tmpfs -o mode=755 tmpfs /media; } && shift 2 && for d in "$1" "$2" "$3" "$4"; do '
         'mount -t tmpfs -o mode=700,size=64m tmpfs "$d" || exit 1; done && shift 4 && exec unshare --user --map-user=%d --map-group=%d "$@"') % (UID, GID)
logp = os.path.join(D, "server.log")
with open(logp, "w") as log:
    server = subprocess.Popen(["unshare", "-Urm", "--kill-child", "sh", "-c", inner, "ns", FAKE, REALHOME] + MOUNTS + ["env", "-i"] + ["%s=%s" % kv for kv in env.items()] +
                              [LSRV, "--headless", "800x600", "--theme", THEME, "--fonts", "../assets/fonts", "--shell", "../assets/shell", "--user", USER],
                              cwd=SERVER, stdout=log, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL, start_new_session=True)


def logs():
    """what it wrote: its own output, and the session's logs in its home once it has them"""
    out = ""
    for d, _, names in [(D, [], ["server.log"])] + list(os.walk(os.path.join(HOME, ".cache"))):
        for n in names:
            if n.endswith(".log"):
                with open(os.path.join(d, n), errors="replace") as f:
                    out += f.read()
    return out


end, text = time.time() + 120, ""
while time.time() < end and "E2E DONE" not in text and server.poll() is None:
    time.sleep(0.1)
    text = logs()
try:
    os.killpg(server.pid, signal.SIGTERM)
    server.wait(10)
except (OSError, subprocess.TimeoutExpired):
    os.killpg(server.pid, signal.SIGKILL)
    server.wait()
lines = [line.split("E2E ", 1)[1] for line in text.split("\n") if "E2E " in line]
fails = [line for line in lines if line.startswith("FAIL")]
for line in fails:
    print("  " + line)
if "DONE" not in lines:
    fails.append("the script didn't end")
    print("  FAIL the script didn't end\n" + text[-3000:])
if "passphrase" in "\n".join(line for line in text.split("\n") if "E2E " not in line):
    fails.append("a passphrase in the log")
    print("  FAIL a passphrase in the log")
stalls = [line for line in text.split("\n") if "stall:" in line and "backup." in line]
if stalls:
    fails.append("stalls")
    print("  FAIL " + "\n".join(stalls))
shutil.rmtree(D, ignore_errors=True)
print("backup-jobs-e2e: %d checks, %d failed" % (sum(line != "DONE" for line in lines) + 3, len(fails)))
sys.exit(1 if fails else 0)
