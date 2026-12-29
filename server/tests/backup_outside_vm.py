#!/usr/bin/env python3
# backup_outside_vm.py — Backups with folders of other disks and a destination on a disk that the system opens, with real disks: the real lord.backup of a headless
# lord-server-test, file systems on loop devices behind device-mapper, pulled out in the middle, swapped, and mounted elsewhere (docs/BACKUP-JOBS.md 17.8).
#
# ONLY inside a virtual machine made for it: it needs root to mount, and it makes and breaks disks. It doesn't start anywhere else. From the computer, with the
# machine's ssh:  tests/backup_outside_vm.sh "ssh -p … tester@127.0.0.1"   (that script copies what this needs, and runs it with sudo)
import json, os, pwd, shutil, signal, subprocess, sys, time

if os.geteuid() or subprocess.run(["systemd-detect-virt", "-q", "--vm"]).returncode or not os.path.exists("/etc/lordos-throwaway-vm"):
    sys.exit("backup-outside-vm: only as root in a throwaway virtual machine (one that has /etc/lordos-throwaway-vm)")
TREE, USER = sys.argv[1], sys.argv[2]
ONLY = sys.argv[3] if len(sys.argv) > 3 else ""
U = pwd.getpwnam(USER)
HOME, W = U.pw_dir, "/var/tmp/bkout"
fails = checks = 0


def ok(c, what):
    global fails, checks
    checks += 1
    if not c:
        fails += 1
        print("FAIL", what[:3000], flush=True)
    return c


def sh(cmd, check=True, **kw):
    r = subprocess.run(["bash", "-c", cmd], capture_output=True, text=True, env={**os.environ, "PATH": "/usr/sbin:/usr/bin:/sbin:/bin"}, **kw)
    if check and r.returncode:
        raise SystemExit("backup-outside-vm: %s\n%s%s" % (cmd, r.stdout, r.stderr))
    return r.stdout.strip()


def as_user(cmd):
    return sh("runuser -u %s -- bash -c %s" % (USER, "'" + cmd.replace("'", "'\\''") + "'"))


# ---- the disks: a file, a loop and a linear target, which can turn into errors, as a cable pulled out
class Disk:
    def __init__(self, name, fs, mb=300):
        self.name, self.at = name, None
        img = "%s/%s.img" % (W, name)
        sh("truncate -s %dM %s" % (mb, img))
        self.loop = sh("losetup -f --show " + img)
        self.sectors = sh("blockdev --getsz " + self.loop)
        self.plug()
        self.dev = "/dev/mapper/bkout-" + name
        sh({"ext4": "mkfs.ext4 -q -E root_owner=0:0 ", "xfs": "mkfs.xfs -q ", "btrfs": "mkfs.btrfs -q ", "exfat": "mkfs.exfat "}[fs] + self.dev)
        sh("udevadm settle")
        self.fs = fs

    def plug(self):
        sh("dmsetup create bkout-%s --table '0 %s linear %s 0'; udevadm settle" % (self.name, self.sectors, self.loop))

    def mount(self, at, mine=True):
        sh("mkdir -p " + at)
        sh("mount %s %s %s" % ("-o uid=%d,gid=%d,umask=077" % (U.pw_uid, U.pw_gid) if self.fs == "exfat" else "", self.dev, at))
        if mine and self.fs != "exfat":
            sh("chown %s: %s; chmod 755 %s" % (USER, at, at))
        self.at = at

    def umount(self, tries=1, rm=False):
        for i in range(tries):
            if not subprocess.run(["umount", self.at], capture_output=True).returncode:
                break
            time.sleep(0.1)
        else:
            return False
        if rm:
            sh("rmdir " + self.at)
        self.at = None
        return True

    # each read and write takes ms more: long enough to pull it out in the middle
    def slow(self, ms):
        to = "delay %s 0 %d" % (self.loop, ms) if ms else "linear %s 0" % self.loop
        sh("modprobe dm-delay; dmsetup load bkout-%s --table '0 %s %s'; dmsetup resume bkout-%s" % (self.name, self.sectors, to, self.name))

    # no more answers from it, and then the desktop's helper takes its folder away
    def pull(self):
        sh("dmsetup suspend --noflush --nolockfs bkout-%s; dmsetup load bkout-%s --table '0 %s error'; dmsetup resume bkout-%s" % (self.name, self.name, self.sectors, self.name))
        sh("umount -l " + self.at)
        self.at = None

    def back(self):
        for _ in range(100):
            if not subprocess.run("dmsetup remove bkout-" + self.name, shell=True, capture_output=True).returncode:
                break
            time.sleep(0.1)
        else:
            sh("dmsetup remove --force bkout-" + self.name)
        self.plug()
        if self.fs == "ext4":
            sh("e2fsck -fy " + self.dev, check=False)


# ---- lord-server, and its lord.backup from here: each order is a script that it runs
DRIVER = r"""
if (!globalThis.W) { globalThis.__lordEvent = () => {}; globalThis.__lordBackup = () => {}; }
(function () {
const B = lord.backup, DIR = '@DIR@';
let n = 0;
const st = (d) => B.status().jobs.flatMap((j) => j.dests).find((x) => x.id === d);
const quiet = () => { const s = B.status(); return !s.now.length && !s.choices.some((c) => c.pending) && s.jobs.every((j) => j.dests.every((d) => !d.checking && !['waiting', 'running', 'deleting', 'restoring'].includes(d.state))); };
const nap = (ms) => new Promise((r) => setTimeout(r, ms));
const until = async (fn, s) => { for (let i = 0; i < (s || 60) * 50; i++) { const v = fn(); if (v) return v; await nap(20); } throw new Error('too long: ' + JSON.stringify(B.status().jobs)); };
const run = async (at) => { const w = st(at.dest).last.when; await nap(1100); B.runNow(at); await nap(60); await until(() => quiet() && (st(at.dest).last.when !== w || !['idle', 'failed'].includes(st(at.dest).state))); return st(at.dest); };
const list = async (id, rel, at) => until(() => B.ls(id, rel, at));
const back = async (id, rel, o) => { B.restore(id, rel, o); await nap(100); await until(() => B.status().restore.done && quiet()); return B.status().restore; };
const go = async () => {
  for (;;) {
    let t = null;
    try { t = lord.fs.read(DIR + '/' + n + '.js'); } catch (e) { t = null; }
    if (typeof t !== 'string' || !t.endsWith('//end')) { await nap(20); continue; }
    let r;
    try { r = { ok: await (0, eval)('(async () => {' + t + '\n})')() } ; } catch (e) { r = { error: String((e && e.message) || e) }; }
    lord.fs.write(DIR + '/' + n + '.out', JSON.stringify(r) + '//end');
    n++;
  }
};
Object.assign(globalThis, { B, st, quiet, nap, until, run, list, back });
go();
})();
"""
server, order = None, 0
CMDS = HOME + "/orders"


def start(window=False):
    global server, order
    order = 0
    as_user("mkdir -p ~/orders ~/.config/lordos && find ~/orders -type f -delete")
    with open(W + "/theme.js", "w") as f:
        if window:                          # Backups' own window, in the whole desktop
            for p in ("server/tests/backup_jobs_scene/pre.js", "themes/default/theme.bundle.js", "server/tests/backup_outside_window.js"):
                f.write(read(TREE + "/" + p) + "\n")
        f.write(DRIVER.replace("@DIR@", CMDS))
    os.chmod(W + "/theme.js", 0o644)
    env = {"PATH": "/usr/bin:/bin", "HOME": HOME, "XDG_RUNTIME_DIR": "/run/user/%d" % U.pw_uid, "LANG": "C.UTF-8", "LORD_GPU": "0", "LORD_HEADLESS_DRAW": "1", "USER": USER}
    server = subprocess.Popen(["runuser", "-u", USER, "--", "env", "-i"] + ["%s=%s" % kv for kv in env.items()] +
                              [TREE + "/server/build/lord-server-test", "--headless", "1280x900" if window else "800x600", "--theme", W + "/theme.js", "--fonts", "../assets/fonts", "--shell", "../assets/shell", "--user", USER],
                              cwd=TREE + "/server", stdout=open(W + "/server.log", "a"), stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL)


def stop():
    if server.poll() is None:
        subprocess.run(["pkill", "-TERM", "-P", str(server.pid)])
        try:
            server.wait(20)
        except subprocess.TimeoutExpired:
            subprocess.run(["pkill", "-KILL", "-P", str(server.pid)])
            server.wait()


def js_begin(code):
    global order
    p = "%s/%d" % (CMDS, order)
    order += 1
    with open(p + ".tmp", "w") as f:
        f.write(code + "\n//end")
    os.chmod(p + ".tmp", 0o644)
    os.rename(p + ".tmp", p + ".js")
    return p + ".out"


def js_end(p, s=120):
    end = time.time() + s
    while time.time() < end and server.poll() is None:
        try:
            with open(p) as f:
                t = f.read()
            if t.endswith("//end"):
                r = json.loads(t[:-5])
                return r["error"] if "error" in r else r.get("ok")
        except OSError:
            pass
        time.sleep(0.02)
    raise SystemExit("backup-outside-vm: lord-server didn't answer\n" + sh("tail -c 3000 %s/server.log" % W))


def js(code, s=120):
    return js_end(js_begin(code), s)


def tree(at):
    """everything of a folder but the time it was read: what a backup may never change in a source"""
    return sh("cd %s && find . -printf '%%P %%y %%s %%m %%U %%T@ %%C@\\n' | LC_ALL=C sort" % at)


def inside(at):
    return sh("cd %s && find . -mindepth 1 | LC_ALL=C sort | head -50" % at)


def job(dests, sources, jid="00000000"):
    return """const c = B.config({ jobs: true }); const j = c.jobs.find((x) => x.id === '%s') || { name: 'More', icon: 'folder' };
      B.configure({ ...c, jobs: [...c.jobs.filter((x) => x !== j), { ...j, sources: %s, exclude: [], dests: %s }] });
      await until(() => !B.status().choices.some((x) => x.pending)); await until(quiet); return [B.config({ jobs: true }).jobs.at(-1), B.status().choices];""" % (jid, json.dumps(sources), json.dumps(dests))


def dest(path, **more):
    return {"path": path, "include": None, "interval": "manual", "at": None, "encrypt": False, **more}


def place(state, n):
    return next((p for p in state["places"] if p["n"] == n), {})


def newest(at):
    base = sh("ls -d %s/LordOS-Backups/*/ | head -1" % at)
    ids = sorted(x for x in os.listdir(base) if x.startswith("2"))
    return base + ids[-1]


def read(p):
    try:
        with open(p, errors="replace") as f:
            return f.read()
    except OSError as e:
        return "(%s)" % e.strerror


M = "/media/" + USER
sh("mkdir -p %s %s /mnt/copies /srv/photos; chown root:%s %s; chmod 750 %s; chmod 755 %s" % (W, M, U.pw_gid, M, M, W))
sh("find %s -mindepth 1 -delete; rm -f %s/.config/lordos/backup*.json %s/.local/state/lordos/backup-state.json" % (W, HOME, HOME))
as_user("mkdir -p ~/Documents ~/Back ~/.cache/lordos && find ~/.cache/lordos -name \"*.log*\" -delete; find ~/Back -mindepth 1 -delete && echo letter > ~/Documents/letter.txt")
data, photos, stick, copies, other = Disk("data", "ext4"), Disk("photos", "btrfs"), Disk("stick", "exfat"), Disk("copies", "ext4", 1500), Disk("other", "ext4")
data.mount(M + "/Data")
photos.mount("/srv/photos")
stick.mount(M + "/Stick")
copies.mount("/mnt/copies", mine=False)
as_user("mkdir -p '%s/Data/Code/src' && echo code > %s/Data/Code/src/x.c && ln -s /etc/hostname %s/Data/Code/link && mkdir -p /srv/photos/2025 && echo sea > /srv/photos/2025/sea.jpg && echo plan > %s/Stick/plan.ods" % (M, M, M, M))
sh("install -d -o %s -g %s -m 700 /mnt/copies/mine; echo theirs > /mnt/copies/readme" % (USER, USER))
start()
D1, D2 = M + "/Stick", "/mnt/copies/mine"


def t_choose():
    """what may be chosen, with the real places of a system"""
    sh("mkdir -p /srv/theirs /srv/shared /srv/anas /srv/photos/anas; chown 4321: /srv/anas /srv/photos/anas; chmod 777 /srv/shared; mkdir -p /export /srv/net /etc/exports.d; chown %s: /export; echo '/export 127.0.0.1(rw,insecure,no_subtree_check)' > /etc/exports.d/bkout.exports; exportfs -ra; systemctl start nfs-server; mount -t nfs 127.0.0.1:/export /srv/net" % USER)
    for path, code in [("/etc", "sourceSystem"), (HOME + "/Documents", "sourceHasHome"), ("/srv/theirs", "sourceSystem"), ("/srv/anas", "sourceSystem"), ("/srv/photos/anas", "sourceNotYours"), ("/srv/net", "sourceNotLocal"), (M + "/No", "placeAway"), ("/", "sourceHasHome")]:
        r = js(job([], ["", {"n": 1, "path": path}]))
        ok(isinstance(r, list) and any("backup." in (c.get("error") or "") for c in r[1]) and len(r[0]["sources"]) == 1, "%s is refused: %s" % (path, r))
        ok(isinstance(r, list) and code in str(r[1]), "%s: %s, not %s" % (path, code, r[1] if isinstance(r, list) else r))
    for path in ["/etc", "/mnt/copies", "/srv/theirs", "/srv/anas", "/srv/net", "/srv/shared"]:
        r = js(job([dest(path)], [""]))
        ok(isinstance(r, list) and not r[0]["dests"] and "backup.dest" in str(r[1]), "%s as a destination: %s" % (path, r))
    sh("rmdir /srv/photos/anas; umount /srv/net; systemctl stop nfs-server")
    ok(not os.path.exists("/mnt/copies/LordOS-Backups") and not inside("/srv/theirs"), "and nothing was made in them")


state = {}


def t_first():
    before = [tree(M + "/Data"), tree("/srv/photos"), tree("/etc")]
    r = js(job([dest(D2)], ["", {"n": 1, "path": M + "/Data/Code"}, {"n": 2, "path": "/srv/photos"}, {"n": 3, "path": M + "/Stick/plan.ods"}]))
    ok(isinstance(r, list) and len(r[0]["sources"]) == 4 and len(r[0]["dests"]) == 1, "taken: %s" % r)
    by = {s["path"]: s["n"] for s in r[0]["sources"] if isinstance(s, dict)}
    state.update(code=by[M + "/Data/Code"], photos=by["/srv/photos"], plan=by[M + "/Stick/plan.ods"], d=r[0]["dests"][0]["id"])
    s = js("return run({ job: '00000000', dest: '%s' })" % state["d"])
    ok(isinstance(s, dict) and s["last"]["ok"] == 1 and all(p["state"] == "copied" for p in s["places"]) and len(s["places"]) == 3, "a backup: %s" % s)
    at = newest(D2)
    ok(read("%s/.lordos-places/%d/src/x.c" % (at, state["code"])) == "code\n" and os.path.islink("%s/.lordos-places/%d/link" % (at, state["code"])), "the folder, and its link as a link")
    ok(read("%s/.lordos-places/%d/2025/sea.jpg" % (at, state["photos"])) == "sea\n" and read("%s/.lordos-places/%d/plan.ods" % (at, state["plan"])) == "plan\n" and read(at + "/Documents/letter.txt") == "letter\n", "and the rest: " + inside(at))
    ok([tree(M + "/Data"), tree("/srv/photos"), tree("/etc")] == before, "nothing of the sources' disks has changed")
    ok(sorted(os.listdir("/mnt/copies")) == ["lost+found", "mine", "readme"] and os.listdir(D2) == ["LordOS-Backups"], "and on the other one, only LordOS-Backups is new")
    ok(all(d.umount(30) for d in (data, photos)), "the disks can be ejected right away: nothing holds them")
    data.mount(M + "/Data")
    photos.mount("/srv/photos")
    state["ok"] = s["lastOk"]


def t_nobody_else():
    """those disks are open to Backups' own engine only"""
    r = js("const o = {}; for (const [k, f] of Object.entries({ write: () => lord.fs.write('/mnt/copies/mine/x', 'x'), write2: () => lord.fs.write('/srv/photos/x', 'x'), mkdir: () => lord.fs.mkdir && lord.fs.mkdir('/mnt/copies/mine/y') })) { try { o[k] = f(); } catch (e) { o[k] = String(e); } } return o;")
    ok(not os.path.exists("/mnt/copies/mine/x") and not os.path.exists("/srv/photos/x") and not os.path.exists("/mnt/copies/mine/y"), "lord.fs writes there: %s" % r)


def t_pulled():
    as_user("for i in $(seq 400); do head -c 150000 /dev/urandom > %s/Data/Code/src/big$i; done" % M)
    sh("sync; echo 3 > /proc/sys/vm/drop_caches")
    data.slow(15)
    p = js_begin("return run({ job: '00000000', dest: '%s' })" % state["d"])
    base = sh("ls -d %s/LordOS-Backups/*/ | head -1" % D2)
    for _ in range(3000):
        if sh("find %s -path '*/.inprogress-*' -name 'big*' 2>/dev/null | head -20 | wc -l" % base) == "20":
            break
    else:
        ok(False, "it never began")
    data.pull()
    s = js_end(p)
    q = place(s, state["code"]) if isinstance(s, dict) else {}
    ok(q.get("state") in ("kept", "part") and q.get("why") in ("lost", "away") and s["lastOk"] == state["ok"], "pulled out in the middle: %s" % s)
    at = newest(D2)
    ok(read("%s/.lordos-places/%d/src/x.c" % (at, state["code"])) == "code\n", "what there was stays in the new one")
    ok(not os.path.ismount(M + "/Data") and os.listdir(M + "/Data") == [], "and nothing was written where the disk was: %s" % os.listdir(M + "/Data"))
    # another disk with the same name, at the same path, with a folder of the same name
    other.mount(M + "/Data")
    as_user("mkdir -p %s/Data/Code/src && echo other > %s/Data/Code/src/x.c" % (M, M))
    s = js("return run({ job: '00000000', dest: '%s' })" % state["d"])
    ok(place(s, state["code"]).get("why") == "away" and read("%s/.lordos-places/%d/src/x.c" % (newest(D2), state["code"])) == "code\n", "another disk isn't it: %s" % s)
    r = js("return back((await until(() => B.list({ job: '00000000' }))).at(-1).id, '.lordos-places/%d/src/x.c', { replace: true, job: '00000000', dest: '%s' })" % (state["code"], state["d"]))
    ok(not r["ok"] and "placeAway" in json.dumps(r) and read(M + "/Data/Code/src/x.c") == "other\n", "nor is it written on: %s" % r)
    other.umount(20)
    # and it comes back with another name
    data.back()
    data.mount(M + "/Data1")
    s = js("return run({ job: '00000000', dest: '%s' })" % state["d"])
    ok(all(p["state"] == "copied" for p in s["places"]) and s["lastOk"] > state["ok"], "found where it is now: %s" % s)
    ok(read("%s/.lordos-places/%d/src/big400" % (newest(D2), state["code"])) != "" and os.path.getsize("%s/.lordos-places/%d/src/big400" % (newest(D2), state["code"])) == 150000, "whole")
    state["ok"] = s["lastOk"]


def t_left_folder():
    """the disk of /srv/photos isn't mounted: what is there is a folder of the system's disk"""
    photos.umount(20)
    sh("mkdir -p /srv/photos/2025; chown -R %s: /srv/photos; echo wrong > /srv/photos/2025/sea.jpg" % USER)
    s = js("return run({ job: '00000000', dest: '%s' })" % state["d"])
    ok(place(s, state["photos"]).get("why") == "away" and s["last"]["ok"] == 1 and s["lastOk"] == state["ok"], "away: %s" % s)
    ok(read("%s/.lordos-places/%d/2025/sea.jpg" % (newest(D2), state["photos"])) == "sea\n", "and what is in the backup is the disk's")
    sh("rm -r /srv/photos/2025")
    photos.mount("/srv/photos")


def t_restore():
    i = js("return (await until(() => B.list({ job: '00000000' }))).at(-1).id")
    at = "job: '00000000', dest: '%s'" % state["d"]
    l = js("return list('%s', '', { %s })" % (i, at))
    ps = {e["place"]["n"]: e["place"] for e in l if "place" in e}
    ok(ps[state["code"]]["away"] is False and ps[state["photos"]]["away"] is True and ps[state["code"]]["path"] == M + "/Data/Code", "listed: %s" % ps)
    os.unlink(M + "/Data1/Code/src/x.c")
    os.unlink("/srv/photos/2025/sea.jpg")
    r = js("return back('%s', '', { %s })" % (i, at))
    ok(read(M + "/Data1/Code/src/x.c") == "code\n" and os.stat(M + "/Data1/Code/src/x.c").st_uid == U.pw_uid, "to its disk, where it is now: %s" % r)
    ok(not r["ok"] and not os.path.exists("/srv/photos/2025/sea.jpg") and [f["rel"] for f in r["failed"]] == [".lordos-places/%d" % state["photos"]], "one that LordOS can't write on is told: %s" % r)
    r = js("return back('%s', ['.lordos-places/%d', '.lordos-places/%d', 'Documents'], { into: '%s/Back', %s })" % (i, state["photos"], state["plan"], HOME, at))
    ok(r["ok"] and read(HOME + "/Back/photos/2025/sea.jpg") == "sea\n" and read(HOME + "/Back/plan.ods") == "plan\n" and read(HOME + "/Back/Documents/letter.txt") == "letter\n", "where the person says: %s %s" % (r, inside(HOME + "/Back")))
    as_user("cp ~/Back/photos/2025/sea.jpg /srv/photos/2025/")
    data.umount(20, rm=True)
    data.mount(M + "/Data")


def t_dest_away():
    """the destination's disk isn't mounted, and where it was there is a folder of the system's disk with the same name, the person's: every order, and nothing is written"""
    i = js("return (await until(() => B.list({ job: '00000000' }))).at(-1).id")
    ok(copies.umount(30), "it can be ejected")
    sh("install -d -o %s -g %s -m 700 /mnt/copies/mine" % (USER, USER))
    d = state["d"]
    r = js("""const at = { job: '00000000', dest: '%s' }, o = {}; const t = async (k, f) => { try { o[k] = await f(); } catch (e) { o[k] = String((e && e.message) || e); } await nap(150); await until(quiet); };
      await t('run', async () => { B.runNow(at); await nap(300); await until(quiet); return st(at.dest).state; });
      await t('restore', async () => (await back('%s', 'Documents', at)).ok);
      await t('ls', () => B.ls('%s', 'Documents', at));
      await t('remove', () => B.remove('%s', at));
      await t('unlock', () => B.unlock('a long passphrase', true, at));
      await t('run2', async () => { B.runNow(at); await nap(300); await until(quiet); return st(at.dest).state; });
      return o;""" % (d, i, i, i))
    ok(isinstance(r, dict) and r["run"] == "nodest" and r["run2"] == "nodest" and r["restore"] is not True, "%s" % r)
    ok(inside("/mnt/copies") == "./mine", "nothing was written on the system's disk: " + inside("/mnt/copies"))
    sh("rmdir /mnt/copies/mine")
    copies.mount("/srv/elsewhere", mine=False)
    s = js("return run({ job: '00000000', dest: '%s' })" % d)
    ok(s["available"] is True and s["last"]["ok"] == 1 and s["count"] > 3 and all(p["state"] == "copied" for p in s["places"]), "found where it is now: %s" % s)
    ok(inside("/mnt/copies") == "", "and nothing where it was: " + inside("/mnt/copies"))
    copies.umount(30, rm=True)
    copies.mount("/mnt/copies", mine=False)


def t_dest_pulled():
    as_user("for i in $(seq 300); do head -c 200000 /dev/urandom > %s/Data/Code/src/new$i; done" % M)
    n = js("return st('%s').count" % state["d"])
    sh("sync; echo 3 > /proc/sys/vm/drop_caches")
    data.slow(15)
    p = js_begin("return run({ job: '00000000', dest: '%s' })" % state["d"])
    base = sh("ls -d %s/LordOS-Backups/*/ | head -1" % D2)
    for _ in range(3000):
        if sh("find %s -path '*/.inprogress-*' -name 'new*' 2>/dev/null | head -20 | wc -l" % base) == "20":
            break
    else:
        ok(False, "it never began")
    copies.pull()
    s = js_end(p)
    ok(isinstance(s, dict) and (s["last"]["ok"] == 0 or s["state"] == "nodest") and s["lastOk"] == js("return st('%s').lastOk" % state["d"]), "the destination pulled out: %s" % s)
    ok(inside("/mnt/copies") == "", "nothing where it was: " + inside("/mnt/copies"))
    data.slow(0)
    copies.back()
    copies.mount("/mnt/copies", mine=False)
    s = js("return run({ job: '00000000', dest: '%s' })" % state["d"])
    ok(s["last"]["ok"] == 1 and s["count"] >= n and all(p["state"] == "copied" for p in s["places"]), "and it goes on when it is back: %s" % s)


def t_stop_eject():
    """Stop, and the disks can be ejected a moment later"""
    as_user("for i in $(seq 300); do head -c 200000 /dev/urandom > %s/Data/Code/src/new$i; done" % M)
    sh("sync; echo 3 > /proc/sys/vm/drop_caches")
    data.slow(15)
    js("await nap(1100); B.runNow({ job: '00000000', dest: '%s' }); await until(() => { const p = st('%s').progress; return p && p.phase === 'copy' && p.files > 3; }); B.cancel({ job: '00000000' }); return 1;" % (state["d"], state["d"]))
    t = time.time()
    r = [d.umount(50) for d in (data, copies)]
    ok(all(r), "ejected: %s in %.1f s" % (r, time.time() - t))
    print("    both disks ejected %.1f s after Stop" % (time.time() - t))
    data.slow(0)
    data.mount(M + "/Data")
    copies.mount("/mnt/copies", mine=False)
    s = js("return until(() => quiet() && st('%s'))" % state["d"])
    ok(s["last"]["ok"] in (-1, 1), "stopped: %s" % s)


def t_command():
    """lordos-backup: it makes them, says by its name what wasn't copied, and restores nothing on other disks"""
    photos.umount(20)
    r = as_user("XDG_RUNTIME_DIR=/run/user/%d LANG=C.UTF-8 %s/server/build/lordos-backup now --wait 2>&1; echo rc=$?" % (U.pw_uid, TREE))
    ok("photos" in r and "rc=0" in r, "it says what wasn't copied: " + r)
    r = as_user("XDG_RUNTIME_DIR=/run/user/%d LANG=C.UTF-8 %s/server/build/lordos-backup jobs 2>&1; echo rc=$?" % (U.pw_uid, TREE))
    ok(D2 in r and "rc=0" in r, "jobs: " + r)
    before = tree(M + "/Data")
    i = js("return (await until(() => B.list({ job: '00000000' }))).at(-1).id")
    for what in (".lordos-places/%d" % state["code"], "Documents"):
        r = as_user("XDG_RUNTIME_DIR=/run/user/%d LANG=C.UTF-8 %s/server/build/lordos-backup restore %s %s --wait 2>&1; echo rc=$?" % (U.pw_uid, TREE, i, what))
        ok(("rc=0" in r) == (what == "Documents"), "restore %s: %s" % (what, r))
    ok(tree(M + "/Data") == before, "and it wrote nothing on the other disk")
    photos.mount("/srv/photos")


def t_again():
    """signing in again (then the date is of when it began, not of when it ended)"""
    s0 = js("return st('%s')" % state["d"])
    stop()
    start()
    s = js("return until(() => quiet() && st('%s'))" % state["d"])
    ok(abs(s["lastOk"] - s0["lastOk"]) <= 2 and [(p["n"], p["state"], p["copied"]) for p in s["places"]] == [(p["n"], p["state"], p["copied"]) for p in s0["places"]], "the same is told: %s / %s" % (s0, s))


def t_window():
    """Backups' window, the real one, with the real lord.backup and those disks"""
    stop()
    as_user("mkdir -p ~/shots ~/Put && find ~/shots ~/Put -mindepth 1 -delete")
    with open(HOME + "/.config/lordos/settings.json", "w") as f:
        json.dump({"schema": 9, "desktopChosen": True, "welcomeShown": True, "firstStartDone": True, "language": "es", "languages": ["es"]}, f)
    with open(HOME + "/.config/lordos/permisos.json", "w") as f:
        json.dump({"version": 1, "apps": {"screenshots": {"screen": {"state": "allow", "when": 1}}}}, f)
    sh("chown %s: %s/.config/lordos/*.json" % (USER, HOME))
    photos.umount(20)
    start()
    s = js("return run({ job: '00000000', dest: '%s' })" % state["d"])
    ok(place(s, state["photos"]).get("why") == "away", "one is away: %s" % s)
    stop()
    start(window=True)
    def see(what, *texts):
        for t in texts:
            ok(js("return W.seen(W.t(%s))" % t) is True, "%s: %s isn't seen: %s" % (what, t, js("return W.all().join(' | ')")))
        r = js("return W.shot('%s')" % what)
        ok(r is True, "a picture of %s: %s" % (what, r))
    ok(js("return W.open()") is True, "the window opens")
    see("again", "'backup.job.personal'", "'backup.place.away', { name: 'photos' }", "'backup.card.lastFull'")          # signed in again, and nothing was copied since
    s = js("return run({ job: '00000000', dest: '%s' })" % state["d"])
    ok(place(s, state["photos"]).get("why") == "away", "one is away: %s" % s)
    see("away", "'backup.place.away', { name: 'photos' }")
    js("await W.click(W.t('backup.tabRestore'), 0); await nap(1500); return 1")
    see("restore", "'backup.restore.outside'")
    ok(js("return W.all().includes('Documents') && !W.all().includes('photos')") is True, "first, the home: %s" % js("return W.all().join(' | ')"))
    js("await W.click(W.t('backup.restore.outside') + ' (3)', 'new'); return 1")
    see("others", "'backup.restore.placeOf', { path: '/srv/photos' }")
    ok(js("return !W.all().includes('Documents')") is True, "and only those")
    js("await W.click('photos', 'new'); await W.click(W.t('backup.restoreItem', { name: 'photos' })); return 1")
    see("nowhere", "'backup.restore.awayTitle', { name: 'photos' }")
    js("await W.click(W.t('backup.restore.awayOk'), 'new'); await nap(800); return 1")
    see("picker", "'backup.restore.pickInto', { name: 'photos' }")
    js("await W.click('Put', 'new'); await W.click(W.t('shell.picker.chooseFolder'), 'new'); await until(() => B.status().restore.done && quiet()); await nap(600); return 1")
    ok(js("return W.shot('put')") is True, "a picture of the end")
    ok(read(HOME + "/Put/photos/2025/sea.jpg") == "sea\n", "it is where the person chose: " + inside(HOME + "/Put"))
    photos.mount("/srv/photos")
    # one more folder, chosen in the window: lord-server says which disk it is, and it is copied
    as_user("mkdir -p %s/Data/Drawings && echo line > %s/Data/Drawings/a.svg" % (M, M))
    js("await W.click(W.t('backup.tabJobs'), 0); await W.click(W.t('backup.change'), 0); await W.click(W.t('backup.sheet.addOutside'), 'new'); await nap(800); await W.click('Data', 'new'); await nap(600); return 1")
    see("choose", "'shell.picker.chooseFolder'")
    js("await W.click('Drawings', 'new'); await W.click(W.t('shell.picker.chooseFolder'), 'new'); await nap(600); return 1")
    see("chosen", "'backup.sheet.outsideIs'")
    js("await W.click(W.t('backup.sheet.save'), 'new'); await until(() => !B.status().choices.some((x) => x.pending)); await nap(600); return 1")
    mine = [x for x in js("return B.config({ jobs: true }).jobs[0].sources") if isinstance(x, dict) and x["path"].endswith("/Drawings")]
    ok(len(mine) == 1 and mine[0]["n"] >= 1000000, "it is in the job, with lord-server's number: %s" % mine)
    see("added", "'backup.source.onDisk', { disk: 'Data', path: '%s/Data/Drawings' }" % M)
    js("await W.click(W.t('backup.nowJob'), 0); await nap(300); await until(quiet); return 1")
    at = newest(D2)
    ok(mine and read("%s/.lordos-places/%d/a.svg" % (at, mine[0]["n"])) == "line\n", "and it is copied: %s" % js("return st('%s')" % state["d"]))


def t_log():
    log = sh("cat %s/server.log; cat %s/.cache/lordos/*.log* %s/.cache/lordos/*/*.log* /var/log/lordos/%s/*.log 2>/dev/null; true" % (W, HOME, HOME, USER))
    mine = [x for x in log.split("\n") if "backup" in x]
    ok(len(mine) > 5, "the log was read")
    ok(not [x for x in mine if any(w in x for w in ("photos", "Data", "/Code", "copies", "plan.ods"))], "no name of a folder in the log: %s" % [x for x in mine if "photos" in x or "Data" in x or "copies" in x][:5])
    stalls = [x for x in log.split("\n") if "stall:" in x and "backup." in x]
    cpu = [int(x) for x in read("/proc/stat").split("\n")[0].split()[1:]]
    if cpu[7] * 100 > sum(cpu[:8]):       # the computer that runs this machine didn't let it run: the waits are that one's (backup-sched-test and the e2e of the jobs look at this too)
        print("    this machine waited %d%% of the time for its processors, so how long the interface waited isn't looked at%s" % (cpu[7] * 100 // sum(cpu[:8]), "".join("\n      " + x for x in stalls)))
    else:
        ok(not stalls, "and the interface never waited: %s" % stalls)


try:
    for f in (t_choose, t_first, t_nobody_else, t_pulled, t_left_folder, t_restore, t_dest_away, t_dest_pulled, t_stop_eject, t_command, t_again, t_window, t_log):
        if ONLY and f.__name__ not in ("t_first",) and ONLY not in f.__name__:
            continue
        a, b, t0 = checks, fails, time.time()
        try:
            f()
        except (KeyError, TypeError, IndexError, ValueError, OSError) as e:
            ok(False, "%s: %r" % (f.__name__, e))
        print("  %-14s %3d checks, %d failed, %.1f s" % (f.__name__[2:], checks - a, fails - b, time.time() - t0), flush=True)
finally:
    stop()
    for d in (data, photos, stick, copies, other):
        if d.at:
            d.umount(20)
        sh("dmsetup remove --force bkout-%s; losetup -d %s" % (d.name, d.loop), check=False)
print("backup-outside-vm: %d checks, %d failed" % (checks, fails))
sys.exit(1 if fails else 0)
