#!/usr/bin/env python3
# backup_notice_e2e.py — what `lordos-backup unlock` opens stays open past 15 seconds only when the person was told (docs/BACKUP-KEYS.md 6): the real command on a
# terminal, a real headless build/lord-server-test with its lord-vault, and the desktop's own bundle. With the notifications as they come, under Do Not Disturb, and with
# Backups' turned off, the notice is shown and they stay; with a desktop that doesn't show it, they close by themselves.
#
# It runs in namespaces of its own, as backup_cli_e2e.py: an empty folder over the person's home, a tmpfs over the runtime folder and another one as the disk. The encrypted
# backup is left there by build/backup-keys-test, with a password. No security key is looked for or used: there is no /dev/hidraw* in there. From server/:
#   python3 tests/backup_notice_e2e.py            (make e2e-backup-cli; TMPDIR outside of the home)
# Exit 0 all passed, 1 a check failed, 77 skipped.
import json
import os
import pty
import pwd
import shutil
import subprocess
import sys
import tempfile
import time

SERVER = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(SERVER, "build")
LSRV, CLI, KEYS = (os.path.join(BUILD, x) for x in ("lord-server-test", "lordos-backup", "backup-keys-test"))
BUNDLE = os.path.join(SERVER, "../themes/default/theme.bundle.js")
UID, GID = os.getuid(), os.getgid()
USER = pwd.getpwuid(UID).pw_name
REALHOME = os.path.realpath(pwd.getpwuid(UID).pw_dir)
PW = "correct horse 1"                      # backup_keys_test.c's
TOLD_S = 15                                 # bkopen.h BKO_TOLD_S
fails = checks = 0


def check(cond, what):
    global fails, checks
    checks += 1
    print(("  ok   " if cond else "  FAIL ") + what, flush=True)
    fails += not cond


def skip(why):
    print("skipped: needs " + why)
    sys.exit(77)


for b in (LSRV, CLI, KEYS, BUNDLE):
    if not os.path.exists(b):
        skip(os.path.relpath(b, SERVER))
if not shutil.which("nsenter") or subprocess.run(["unshare", "-Urm", "true"], capture_output=True).returncode:
    skip("unprivileged user namespaces")
D = os.path.realpath(tempfile.mkdtemp(prefix="bknotice.", dir=os.environ.get("TMPDIR") or "/tmp"))
if D.startswith(REALHOME + "/"):
    skip("a scratch folder outside the home folder (TMPDIR)")
HOME, FAKE, RUN = (os.path.join(D, x) for x in ("home", "fake", "run"))
DISK = os.path.join(HOME, "BackupDisk")
for d in (HOME, FAKE, RUN, DISK):
    os.mkdir(d, 0o700)
DEAF = os.path.join(D, "deaf.js")           # a desktop that gets the status and shows nothing
with open(DEAF, "w") as f:
    f.write("globalThis.__lordEvent = () => {};\nglobalThis.__lordBackup = () => {};\n")
ENV = {"PATH": "/usr/bin:/bin", "HOME": HOME, "XDG_RUNTIME_DIR": RUN, "LANG": "C.UTF-8", "LORD_GPU": "0", "LORD_BACKUP_NOPRIO": "1", "TMPDIR": D}

inner = ('for v in /dev/video* /dev/hidraw*; do [ ! -e "$v" ] || mount --bind /dev/null "$v" || exit 1; done; mount --bind "$1" "$2" && mount -t tmpfs -o mode=755 tmpfs /run && { [ ! -d /media ] || mount -t tmpfs -o mode=755 tmpfs /media; } && '
         'mkdir -p "$3" && mount -t tmpfs -o mode=700,size=256m tmpfs "$4" && shift 4 && exec unshare --user --map-user=%d --map-group=%d "$@"') % (UID, GID)
holder = subprocess.Popen(["unshare", "-Urm", "sh", "-c", inner, "ns", FAKE, REALHOME, "/run/user/%d" % UID, DISK, "sleep", "100000"], stdin=subprocess.DEVNULL, start_new_session=True)
for _ in range(200):
    with open("/proc/%d/cmdline" % holder.pid, "rb") as f:
        if f.read().startswith(b"sleep"):
            break
    time.sleep(0.05)
NS = ["nsenter", "-t", str(holder.pid), "-U", "-m", "--preserve-credentials", "--wd=" + SERVER, "--", "env", "-i"] + ["%s=%s" % kv for kv in ENV.items()]
SOCK = os.path.join(RUN, "lordos-backup.sock")


def cli(*a):
    return subprocess.run(NS + [CLI] + list(a), capture_output=True, text=True, stdin=subprocess.DEVNULL, timeout=120)


def unlock():
    """on a terminal, with the password typed when it is asked for"""
    pid, fd = pty.fork()
    if pid == 0:
        os.execvp(NS[0], NS + [CLI, "unlock"])
    out, sent, end = b"", False, time.time() + 120
    while time.time() < end:
        try:
            more = os.read(fd, 4096)
        except OSError:
            break
        if not more:
            break
        out += more
        if not sent and b"Password:" in out:
            time.sleep(0.2)
            os.write(fd, PW.encode() + b"\n")
            sent = True
    st = os.waitpid(pid, 0)[1]
    os.close(fd)
    return os.waitstatus_to_exitcode(st), out.decode(errors="replace")


def session(name, theme, notifications, stays):
    settings = os.path.join(HOME, ".config/lordos/settings.json")
    with open(settings, "w") as f:
        json.dump({"language": "en", "languages": ["en"], "welcomeShown": True, "firstStartDone": True, "notifications": notifications}, f)
    if os.path.exists(SOCK):
        os.unlink(SOCK)
    with open(os.path.join(D, "server.log"), "a") as log:
        p = subprocess.Popen(NS + [LSRV, "--headless", "1280x800", "--theme", theme, "--fonts", "../assets/fonts", "--shell", "../assets/shell", "--user", USER],
                             cwd=SERVER, stdout=log, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL, start_new_session=True)
    try:
        end = time.time() + 60
        while time.time() < end and p.poll() is None and not os.path.exists(SOCK):
            time.sleep(0.1)
        time.sleep(5)                       # the desktop has drawn itself
        shut = cli("ls", "latest")
        check(shut.returncode == 4, "%s: shut at first (%d %s)" % (name, shut.returncode, shut.stderr.strip()[:120]))
        rc, said = unlock()
        check(rc == 0 and PW not in said, "%s: opened from a terminal (%d %s)" % (name, rc, said.strip()[-160:]))
        t = time.time()
        r = cli("status")
        check("open now" in r.stdout, "%s: open right after" % name)
        time.sleep(max(0, t + TOLD_S + 5 - time.time()))
        r = cli("ls", "latest")
        check((r.returncode == 0 and "carta.txt" in r.stdout) if stays else r.returncode == 4,
              "%s: %d seconds later %s (%d %s)" % (name, TOLD_S + 5, "still open" if stays else "shut by itself", r.returncode, r.stderr.strip()[:120]))
        check(p.poll() is None, "%s: the session goes on" % name)
    finally:
        p.terminate()
        try:
            p.wait(15)
        except subprocess.TimeoutExpired:
            p.kill()
            p.wait()


try:
    r = subprocess.run(NS + [KEYS, "leave", HOME, DISK, USER], capture_output=True, text=True, timeout=180)
    check(r.returncode == 0, "a disk with an encrypted backup: " + r.stdout.strip()[-300:])
    off = {"apps": {"backup": {"allow": False}}}
    session("as it comes", BUNDLE, {}, True)
    session("Do Not Disturb", BUNDLE, {"dnd": True}, True)
    session("Backups' notifications off", BUNDLE, off, True)
    session("both", BUNDLE, {"dnd": True, **off}, True)
    session("a desktop that doesn't show it", DEAF, {}, False)
finally:
    try:
        os.killpg(holder.pid, 15)
    except OSError:
        pass
    holder.wait()
    if fails:
        print("kept: " + D)
    else:
        shutil.rmtree(D, ignore_errors=True)
print("backup-notice e2e: %d checks, %d failed" % (checks, fails))
sys.exit(1 if fails else 0)
