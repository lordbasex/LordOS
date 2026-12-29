#!/usr/bin/env python3
# backup_cli_e2e.py — the lordos-backup command end to end (docs/SYSTEM.md "Backups from the terminal"): the real
# build/lordos-backup against a real headless build/lord-server-test, nothing else driving it.
#
# Everything runs in a private user and mount namespace: an empty folder over the person's real home folder, a tmpfs
# over the real runtime folder, and a tmpfs as the backup disk (a mount of its own inside the test's home, so it is a
# destination the session takes). The session has its own HOME and XDG_RUNTIME_DIR in a fresh folder; it never sees
# the person's files, their backups or their ~/.config/lordos/backup.json. Run from server/:
#   python3 tests/backup_cli_e2e.py            (make e2e-backup-cli)
# Exit 0 all passed, 1 a check failed, 77 skipped (no unprivileged user namespaces, nothing built).
import json
import os
import pwd
import shutil
import socket
import subprocess
import sys
import tempfile
import time

SERVER = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(SERVER, "build")
LSRV = os.path.join(BUILD, "lord-server-test")
CLI = os.path.join(BUILD, "lordos-backup")
UID, GID = os.getuid(), os.getgid()
USER = pwd.getpwuid(UID).pw_name
REALHOME = os.path.realpath(pwd.getpwuid(UID).pw_dir)

fails = 0
checks = 0


def check(cond, what):
    global fails, checks
    checks += 1
    print(("  ok   " if cond else "  FAIL ") + what, flush=True)
    if not cond:
        fails += 1


def skip(why):
    print("skipped: needs " + why)
    sys.exit(77)


for b in (LSRV, CLI):
    if not os.access(b, os.X_OK):
        skip("%s (make -C server %s)" % (b, os.path.relpath(b, SERVER)))
for t in ("unshare", "nsenter"):
    if not shutil.which(t):
        skip(t)
if subprocess.run(["unshare", "-Urm", "true"], capture_output=True).returncode:
    skip("unprivileged user namespaces")

base = os.environ.get("TMPDIR") or "/tmp"
D = tempfile.mkdtemp(prefix="bkcli-e2e.", dir=base)
if os.path.realpath(D).startswith(REALHOME + "/"):
    skip("a scratch folder outside the home folder (TMPDIR)")
os.chmod(D, 0o700)
HOME = os.path.join(D, "home")
RUN = os.path.join(D, "run")
FAKE = os.path.join(D, "fake")
DISK = os.path.join(HOME, "BackupDisk")
DISK2 = os.path.join(HOME, "SecretDisk")       # for the encrypted backups
DISK3 = os.path.join(HOME, "SharedDisk")       # one that other computers have open (docs/FOLDER-SHARING.md 7.1)
for d in (HOME, RUN, FAKE, DISK, DISK2, DISK3, os.path.join(HOME, ".config/lordos"), os.path.join(HOME, "Documents"),
          os.path.join(HOME, "Pictures"), os.path.join(HOME, ".cache")):
    os.makedirs(d, exist_ok=True)
os.chmod(RUN, 0o700)
os.chmod(HOME, 0o700)
with open(os.path.join(HOME, ".config/lordos/settings.json"), "w") as f:
    json.dump({"language": "en", "languages": ["en"], "welcomeShown": True, "firstStartDone": True, "schema": 1}, f)
THEME = os.path.join(D, "theme.js")
with open(THEME, "w") as f:
    f.write("globalThis.__lordEvent = () => {};\n")


def put(rel, data):
    p = os.path.join(HOME, rel)
    os.makedirs(os.path.dirname(p), exist_ok=True)
    with open(p, "wb") as f:
        f.write(data)


def get(rel):
    with open(os.path.join(HOME, rel), "rb") as f:
        return f.read()


A = b"the first document\n" * 50
B = b"second\n"
P = os.urandom(300000)
N = b"notes as they were\n"
put("Documents/a.txt", A)
put("Documents/b.txt", B)
put("Pictures/p.bin", P)
put("notes.txt", N)
put(".cache/skip.bin", b"x" * 1000)

ENV = {"PATH": "/usr/bin:/bin", "HOME": HOME, "XDG_RUNTIME_DIR": RUN, "LANG": "C.UTF-8", "LORD_GPU": "0", "LORD_BACKUP_NOPRIO": "1"}

# the namespace's holder: root of a user namespace only to mount, then this account again in a nested one; the paths
# are sh's positional parameters, never part of the script's text
# (nor its cameras: a lord-server that finds the loopback of LordOS Studio opens it)
inner = ('for v in /dev/video*; do [ ! -e "$v" ] || mount --bind /dev/null "$v" || exit 1; done; mount --bind "$1" "$2" && mount -t tmpfs -o mode=755 tmpfs /run && { [ ! -d /media ] || mount -t tmpfs -o mode=755 tmpfs /media; } && mkdir -p "$3" /run/lordos-fileshare/s/1 && '
         'mount -t tmpfs -o mode=700,size=256m tmpfs "$4" && mount -t tmpfs -o mode=700,size=256m tmpfs "$5" && '
         'mount -t tmpfs -o mode=700,size=256m tmpfs "$6" && mkdir "$6/Pub" && mount --bind "$6/Pub" /run/lordos-fileshare/s/1 && shift 6 && exec unshare --user --map-user=%d --map-group=%d "$@"') % (UID, GID)
holder = subprocess.Popen(["unshare", "-Urm", "sh", "-c", inner, "ns", FAKE, REALHOME, "/run/user/%d" % UID, DISK, DISK2, DISK3, "sleep", "100000"],
                          stdin=subprocess.DEVNULL, start_new_session=True)
end = time.time() + 10
while time.time() < end:
    try:
        with open("/proc/%d/cmdline" % holder.pid, "rb") as f:
            if f.read().startswith(b"sleep"):
                break
    except OSError:
        pass
    time.sleep(0.05)
NS = ["nsenter", "-t", str(holder.pid), "-U", "-m", "--preserve-credentials", "--wd=" + SERVER, "--"]

server = None
log = open(os.path.join(D, "server.log"), "w")


def start_server():
    global server
    server = subprocess.Popen(NS + ["env", "-i"] + ["%s=%s" % kv for kv in ENV.items()] +
                              [LSRV, "--headless", "800x600", "--theme", THEME, "--fonts", "../assets/fonts", "--shell", "../assets/shell",
                               "--user", USER], cwd=SERVER, stdout=log, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL, start_new_session=True)
    sock = os.path.join(RUN, "lordos-backup.sock")
    end = time.time() + 30
    while time.time() < end and not os.path.exists(sock):
        if server.poll() is not None:
            break
        time.sleep(0.1)
    return os.path.exists(sock)


def stop_server():
    if server and server.poll() is None:
        server.terminate()
        try:
            server.wait(10)
        except subprocess.TimeoutExpired:
            server.kill()
            server.wait()


def cli(*args, stdin=None, show=True):
    r = subprocess.run(NS + ["env", "-i"] + ["%s=%s" % kv for kv in ENV.items()] + [CLI] + list(args), capture_output=True, text=True,
                       input=stdin, timeout=180)
    if show:
        print("$ lordos-backup " + " ".join(args) + "   (exit %d)" % r.returncode)
        for line in (r.stdout + r.stderr).rstrip("\n").split("\n"):
            if line:
                print("    " + line)
    return r


def cj(*args):
    r = cli(*args, "--json", show=False)
    try:
        return r.returncode, json.loads(r.stdout)
    except ValueError:
        return r.returncode, None


def unlock_tty(passphrase):
    """lordos-backup unlock on a terminal of its own (its controlling tty): the prompt, then the passphrase typed"""
    import pty
    pid, fd = pty.fork()
    if pid == 0:
        os.execvp(NS[0], NS + ["env", "-i"] + ["%s=%s" % kv for kv in ENV.items()] + [CLI, "unlock"])
    out = b""
    sent = False
    end = time.time() + 120
    while time.time() < end:
        try:
            chunk = os.read(fd, 4096)
        except OSError:
            break
        if not chunk:
            break
        out += chunk
        if not sent and b"Passphrase:" in out:
            time.sleep(0.2)
            os.write(fd, passphrase.encode() + b"\n")
            sent = True
    _, st = os.waitpid(pid, 0)
    os.close(fd)
    return os.waitstatus_to_exitcode(st), out.decode(errors="replace")


def in_ns(argv):
    """a program's output, run inside the namespace (the disks are mounts only there)"""
    return subprocess.run(NS + argv, capture_output=True, text=True, timeout=60).stdout


def raw(line):
    """one request straight on the socket, from inside the namespace; the answer's bytes"""
    code = ("import socket,sys\ns=socket.socket(socket.AF_UNIX)\ns.connect(sys.argv[1])\n"
            "try:\n s.sendall(bytes.fromhex(sys.stdin.read()))\nexcept OSError:\n pass\n"
            "b=b''\nwhile True:\n try:\n  c=s.recv(65536)\n except OSError:\n  break\n if not c: break\n b+=c\nsys.stdout.write(b.hex())\n")
    r = subprocess.run(NS + ["python3", "-I", "-c", code, os.path.join(RUN, "lordos-backup.sock")], input=line.hex(), capture_output=True,
                       text=True, timeout=30)
    return bytes.fromhex(r.stdout.strip() or "")


try:
    check(start_server(), "the session's lord-server is up and its lordos-backup channel listens")
    st = os.lstat(os.path.join(RUN, "lordos-backup.sock"))
    check((st.st_mode & 0o777) == 0o600 and st.st_uid == UID, "the socket is 0600 and ours")

    print("\n-- status before a destination")
    rc, s = cj("status")
    check(rc == 0 and s and s.get("session") is True and s.get("dest") == "", "status --json: a session, no destination")
    cli("status")

    print("\n-- destinations")
    r = cli("dest", HOME)
    check(r.returncode == 1 and "home folder" in r.stderr, "the home folder itself is refused (backup.destInHome)")
    r = cli("dest", os.path.join(HOME, "Documents"))
    check(r.returncode == 1, "a folder of the home folder on its own disk is refused")
    r = cli("dest", "/proc")
    check(r.returncode == 1, "a destination outside home and the person's disks is refused")
    r = cli("dest", DISK)
    check(r.returncode == 0, "a disk mounted inside the home folder is taken")
    r = cli("dest", os.path.join(DISK3, "Pub"))
    check(r.returncode == 1 and "other computers" in r.stderr, "a folder other computers have open is refused (fileshare.placeShared)")
    r = cli("interval", "manual")
    check(r.returncode == 0, "interval manual")
    r = cli("battery", "off")
    check(r.returncode == 0, "battery off")
    r = cli("exclude", "add", "~/Pictures/Big")
    check(r.returncode == 0, "exclude add ~/Pictures/Big")
    r = cli("exclude", "add", "/etc")
    check(r.returncode == 1, "exclude add outside home is refused")
    rc, ex = cj("exclude", "list")
    check(rc == 0 and ex == ["Pictures/Big"], "exclude list --json: %s" % ex)
    r = cli("exclude", "remove", "Pictures/Big")
    check(r.returncode == 0, "exclude remove")
    r = cli("exclude", "remove", "Pictures/Big")
    check(r.returncode == 1, "removing it again says it isn't there")
    rc, s = cj("status")
    check(rc == 0 and s["dest"] == DISK and s.get("interval") == "manual" and s.get("pauseOnBattery") is False and s.get("exclude") == [],
          "status --json shows the new settings")
    cli("status")

    print("\n-- a backup")
    r = cli("now", "--wait")
    check(r.returncode == 0 and "is done" in r.stdout, "now --wait: done, exit 0")
    rc, lst = cj("list")
    check(rc == 0 and isinstance(lst, list) and len(lst) == 1 and lst[0].get("files", 0) >= 4, "list --json: one backup with its files")
    snap = lst[0]["id"] if lst else "x"
    cli("list")
    rc, top = cj("ls", "latest")
    names = sorted(e["name"] for e in top or [])
    check(rc == 0 and "Documents" in names and "notes.txt" in names and ".cache" not in names, "ls latest: the top, without .cache (%s)" % names)
    rc, docs = cj("ls", snap[:13], "Documents")
    check(rc == 0 and sorted(e["name"] for e in docs or []) == ["a.txt", "b.txt"], "ls by the start of its name, in Documents")
    check(any(e["name"] == "a.txt" and e["size"] == len(A) for e in docs or []), "ls gives the sizes")
    cli("ls", "latest", "~/Documents")
    r = cli("ls", "latest", "../etc")
    check(r.returncode != 0, "ls ../etc is refused")
    r = cli("ls", "1999")
    check(r.returncode == 1, "ls of a backup that isn't there")

    print("\n-- lose files, then restore two of them")
    os.unlink(os.path.join(HOME, "Documents/a.txt"))
    os.unlink(os.path.join(HOME, "Pictures/p.bin"))
    put("notes.txt", b"notes changed since\n")
    r = cli("restore", "latest", "Documents/a.txt", os.path.join(HOME, "Pictures/p.bin"), "--wait")
    check(r.returncode == 0 and "Restored" in r.stdout, "restore of two paths --wait: exit 0")
    check(os.path.exists(os.path.join(HOME, "Documents/a.txt")) and get("Documents/a.txt") == A, "Documents/a.txt is back, the same bytes")
    check(os.path.exists(os.path.join(HOME, "Pictures/p.bin")) and get("Pictures/p.bin") == P, "Pictures/p.bin is back, the same bytes")
    r = cli("restore", "latest", "notes.txt", "--wait")
    kept = [n for n in os.listdir(HOME) if n.startswith("notes") and n != "notes.txt"]
    check(r.returncode == 0 and get("notes.txt") == b"notes changed since\n" and len(kept) == 1 and get(kept[0]) == N,
          "without --replace the changed file stays and the old one is kept alongside (%s)" % kept)
    r = cli("restore", "latest", "notes.txt", "--replace", "--wait")
    check(r.returncode == 0 and get("notes.txt") == N, "restore --replace brings notes.txt back as it was")
    os.makedirs(os.path.join(HOME, "Out"), exist_ok=True)
    r = cli("restore", "latest", "Documents", "--to", os.path.join(HOME, "Out"), "--wait")
    check(r.returncode == 0 and os.path.exists(os.path.join(HOME, "Out/Documents/b.txt")), "restore --to another folder")
    check("Links aren" not in r.stderr, "a backup that isn't encrypted: nothing about links")
    r = cli("restore", "latest", "/etc/passwd")
    check(r.returncode == 2, "restore of a path outside home is refused (exit 2)")
    r = cli("restore", "latest", "", "Documents")
    check(r.returncode == 2, "the whole home only alone")
    r = cli("restore", "latest", "Documents", "--to", "/etc", "--wait")
    check(r.returncode == 1, "restore --to outside home is refused")

    print("\n-- the channel itself")
    check(raw(b"garbage\n") == b"2 \n", "an unknown verb: 2")
    check(raw(b"status\nstatus\n") == b"2 \n", "two lines: 2")
    check(raw(b"ls\t%s\t../../..\n" % snap.encode()) == b"2 \n", "ls with ..: 2")
    check(raw(b"restore\t%s\t1\t (r)\t\t/etc/shadow\n" % snap.encode()) == b"2 \n", "restore of an absolute path: 2")
    check(raw(b"dest\trelative\n") == b"2 \n", "a relative destination: 2")
    check(raw(b"exec\t/bin/sh\n") == b"2 \n", "no such verb as exec: 2")
    a = raw(b"x" * 200000)
    check(a in (b"2 \n", b""), "a line too long is refused")
    a = raw(b"status\n")
    check(a.startswith(b"0 {") and a.endswith(b"}\n") and a.count(b"\n") == 1, "status: one JSON line")
    a = raw(b"ls\t2001-01-01-000000\t\n")
    check(a.startswith(b"1 backup.noSuchBackup"), "ls of a missing backup: 1 with its code (%r)" % a[:40])
    # (from outside the namespace the socket path is the same folder: connecting from there is another user
    # namespace, so lord-server must refuse it)
    try:
        c = socket.socket(socket.AF_UNIX)
        c.settimeout(5)
        c.connect(os.path.join(RUN, "lordos-backup.sock"))
        c.sendall(b"status\n")
        got = c.recv(100)
        check(got == b"", "a peer in another user namespace is refused (closed at once)")
        c.close()
    except OSError as e:
        check(True, "a peer in another user namespace is refused (%s)" % e)

    print("\n-- a second backup, then delete one")
    put("Documents/c.txt", b"third\n")
    time.sleep(1.1)                     # names have one-second resolution
    r = cli("now", "--wait")
    check(r.returncode == 0, "a second backup")
    rc, lst = cj("list")
    check(rc == 0 and len(lst) == 2, "two backups")
    r = cli("delete", snap)
    check(r.returncode == 2, "delete without --yes and nobody to ask: exit 2")
    r = cli("delete", snap, "--yes")
    check(r.returncode == 0, "delete --yes")
    rc, lst = cj("list")
    check(rc == 0 and len(lst) == 1 and lst[0]["id"] != snap, "one backup left, not the deleted one")
    left = in_ns(["find", DISK, "-maxdepth", "3", "-type", "d"])
    check(snap not in left and lst and lst[0]["id"] in left, "its folder is gone from the disk, the other is there")

    print("\n-- unlock reads no passphrase from the command line")
    r = cli("unlock", "secret")
    check(r.returncode == 2, "unlock refuses a word on the command line")
    r = cli("unlock", "--passphrase-stdin", stdin="whatever\n")
    check(r.returncode == 1, "unlock of an unencrypted destination fails (from stdin)")

    r = cli("check")
    check(r.returncode == 1 and "not encrypted" in r.stderr, "check of an unencrypted destination says so")

    print("\n-- encrypted backups")
    r = cli("dest", DISK2)
    check(r.returncode == 0, "another disk")
    r = cli("unlock", "--create", "--passphrase-stdin", stdin="short\n")
    check(r.returncode == 1, "a passphrase shorter than 8 is refused")
    r = cli("unlock", "--create", "--passphrase-stdin", stdin="correct horse battery\n")
    check(r.returncode == 0, "unlock --create from stdin turns encryption on")
    rc, s = cj("status")
    check(rc == 0 and s["destEncrypted"] is True and s["locked"] is False, "status: encrypted, unlocked")
    r = cli("now", "--wait")
    check(r.returncode == 0, "an encrypted backup")
    enc = in_ns(["find", DISK2, "-name", "a.txt", "-type", "f"]).split()
    plain = subprocess.run(NS + ["grep", "-rlF", "the first document", DISK2], capture_output=True).returncode
    check(len(enc) >= 1 and plain == 1, "on the disk, a.txt is there and its bytes are not readable (%s)" % enc)
    rc, docs = cj("ls", "latest", "Documents")
    check(rc == 0 and any(e["name"] == "a.txt" and e["size"] == len(A) for e in docs or []), "ls gives the real sizes")
    r = cli("check")
    check(r.returncode == 0 and "are right" in r.stdout, "check: the encrypted backups are right, exit 0")
    r = cli("restore", "latest", "Documents/a.txt", "--wait")
    check("Links aren" in r.stderr, "an encrypted backup: links are spoken of before the restore")
    r = cli("restore", "latest", "Documents", "--recover", "--replace")
    check(r.returncode == 2, "--recover has its own folder: not with --replace")
    r = cli("restore", "latest", "Documents", "--recover", "--wait")
    check(r.returncode == 0 and not [n for n in os.listdir(HOME) if n.startswith("LordOS-Recovered")], "--recover with nothing unprotected: no folder is made")
    r = cli("lock")
    check(r.returncode == 0, "lock")
    r = cli("check")
    check(r.returncode == 4, "check while locked: exit 4")
    rc, s = cj("status")
    check(rc == 0 and s["locked"] is True, "status: locked")
    r = cli("now", "--wait")
    check(r.returncode == 4, "a backup while locked: exit 4")
    r = cli("unlock", "--passphrase-stdin", stdin="wrong passphrase\n")
    check(r.returncode == 1 and "Wrong passphrase" in r.stderr, "a wrong passphrase")
    rc, out = unlock_tty("correct horse battery")
    check(rc == 0 and "Passphrase:" in out and "correct horse" not in out and "Unlocked" in out,
          "the right one, typed at the terminal without echo, unlocks (%r)" % out[-120:])
    put("notes.txt", b"changed again\n")
    r = cli("restore", "latest", "notes.txt", "--replace", "--wait")
    check(r.returncode == 0 and get("notes.txt") == N, "an encrypted restore brings notes.txt back")
    log_text = open(os.path.join(D, "server.log")).read()
    check("correct horse" not in log_text and "wrong passphrase" not in log_text, "no passphrase in lord-server's log")
    r = cli("dest", DISK)
    check(r.returncode == 0, "back to the first disk")

    print("\n-- without a session")
    stop_server()
    rc, s = cj("status")
    check(rc == 0 and s and s.get("session") is False and s.get("dest") == DISK and s.get("backups") == 1, "status --json reads the destination")
    cli("status")
    rc, lst = cj("list")
    check(rc == 0 and len(lst) == 1, "list reads the destination")
    rc, top = cj("ls", "latest", "Documents")
    check(rc == 0 and sorted(e["name"] for e in top or []) == ["a.txt", "b.txt", "c.txt"], "ls reads the destination")
    r = cli("now")
    check(r.returncode == 5 and "No LordOS session" in r.stderr, "now: no session (exit 5)")
    r = cli("restore", "latest", "Documents")
    check(r.returncode == 5, "restore: no session (exit 5)")
    r = cli("delete", "latest", "--yes")
    check(r.returncode == 5, "delete: no session (exit 5)")

    print("\n-- the folder of the backups is opened to other computers afterwards")
    # as if sharing had started with the destination already there: the same backups, on the shared disk
    subprocess.run(NS + ["cp", "-a", os.path.join(DISK, "LordOS-Backups"), os.path.join(DISK3, "Pub")], check=True)
    # A LordOS from before the jobs saves backup.json without `jobs`, and what it changed is taken at the next start
    # (docs/BACKUP-JOBS.md 16.2)
    cfgp = os.path.join(HOME, ".config/lordos/backup.json")
    with open(cfgp) as fh:
        cfg = json.load(fh)
    print("    " + json.dumps(cfg))
    check(isinstance(cfg.pop("jobs", None), int), "backup.json says which jobs it was written from")

    def older_session(dest):
        cfg["dest"] = dest
        cfg["encrypt"] = False
        for s in ("lordos-backup.sock", "wayland-0"):
            if os.path.lexists(os.path.join(RUN, s)):
                os.unlink(os.path.join(RUN, s))
        with open(cfgp, "w") as fh:
            json.dump(cfg, fh)
        return start_server()

    # The settings have DISK as one to encrypt (it came after DISK2 in the same place), and nobody has given it a passphrase. That
    # LordOS says no: it isn't heard, and nothing goes there in the clear
    before = in_ns(["find", DISK, "-type", "f"])
    check(cfg["dest"] == DISK and cfg["encrypt"] is True, "the first disk is one to encrypt")
    check(older_session(DISK), "the session after an older LordOS turned its encryption off")
    rc, s = cj("status")
    check(rc == 0 and s["dest"] == DISK and s["encrypted"] is True and s["locked"] is True, "it is still one to encrypt, and locked")
    r = cli("now", "--wait")
    check(r.returncode == 4 and in_ns(["find", DISK, "-type", "f"]) == before, "a backup there: exit 4, and nothing was written")
    stop_server()
    with open(cfgp) as fh:
        now = json.load(fh)
    with open(os.path.join(HOME, ".config/lordos/backup-jobs.json")) as fh:
        jobs = json.load(fh)
    check(now["encrypt"] is True and isinstance(now.get("jobs"), int) and jobs["jobs"][0]["dests"][0]["encrypt"] is True, "both files say so")

    # DISK again after another place is one that LordOS chose anew, without encryption. It is the control: the same steps as the
    # shared ones, with a disk nobody else has open
    for where, what in ((os.path.join(DISK3, "Pub"), "a shared folder"), (DISK, "a disk of one's own"), (DISK3, "a link to a shared one"),
                        (os.path.join(DISK3, "In"), "what holds a shared one")):
        if where == DISK3:          # LordOS-Backups beside Pub, and only this computer's folder in it is the shared one
            subprocess.run(NS + ["sh", "-c", 'mkdir -p "$1/LordOS-Backups" && cd "$1/LordOS-Backups" && for i in "$1"/Pub/LordOS-Backups/*; do ln -s "$i" .; done', "sh", DISK3], check=True)
        if where.endswith("/In"):   # the folder of the backups is a link to the disk, which has them and the shared folder
            subprocess.run(NS + ["sh", "-c", 'mkdir "$1/In" && ln -s .. "$1/In/LordOS-Backups" && cp -a "$1"/Pub/LordOS-Backups/* "$1/"', "sh", DISK3], check=True)
        check(older_session(where), "the session with that destination")
        put("notes.txt", b"mine\n")
        r = cli("restore", "latest", "notes.txt", "--replace", "--wait")
        if where == DISK:
            check(r.returncode == 0 and get("notes.txt") == N, "a restore from %s: works" % what)
        else:
            # our folders on a disk are opened without following links: behind one there is no backup to restore
            why = "other computers" if where.endswith("/Pub") else "no backups on this destination"
            check(r.returncode != 0 and why in r.stdout + r.stderr and get("notes.txt") == b"mine\n", "a restore from %s: refused, nothing replaced" % what)
        r = cli("now", "--wait")
        check(r.returncode == 0 if where == DISK else r.returncode != 0 and "other computers" in r.stdout + r.stderr, "a backup to %s: %s" % (what, "works" if where == DISK else "refused"))
        stop_server()
finally:
    stop_server()
    try:
        os.killpg(holder.pid, 15)
    except OSError:
        pass
    holder.wait()
    log.close()
    if fails or os.environ.get("BKCLI_KEEP") == "1":
        print("kept: " + D)
    else:
        shutil.rmtree(D, ignore_errors=True)

print("\nbackup-cli e2e: %d checks, %d failed" % (checks, fails))
sys.exit(1 if fails else 0)
