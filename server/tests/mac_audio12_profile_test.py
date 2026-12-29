#!/usr/bin/env python3
"""mac_audio12_profile_test.py: the desktop's part of lordos-mac-audio12 (drivers/mac/audio12/desktop) in a PipeWire and
a WirePlumber of its own, with a null sink in the place of the speakers. It runs inside bubblewrap without /dev/snd and
without the session's sockets: this computer's sound is out of its reach.
    python3 tests/mac_audio12_profile_test.py      (from server/; needs bwrap, pipewire, wireplumber)
Checks that sound for the speakers passes through the filter, what the filter does to it, and that another sink's doesn't.
"""
import array, json, math, os, shutil, subprocess, sys, tempfile, time, wave

HERE = os.path.dirname(os.path.abspath(__file__))
DESK = os.path.join(HERE, "../../drivers/mac/audio12/desktop")
fails = 0


def check(what, ok):
    global fails
    print("  %s %s" % ("ok  " if ok else "FAIL", what), flush=True)
    fails += not ok


def outside():
    for t in ("bwrap", "pipewire", "wireplumber", "pw-cat", "pw-dump", "pw-link", "dbus-run-session"):
        if not shutil.which(t):
            print("skipped: needs " + t)
            return 77
    with tempfile.TemporaryDirectory() as d:
        desk = os.path.realpath(DESK)
        etc = d + "/etc-wp"
        os.makedirs(etc + "/wireplumber.conf.d")
        os.makedirs(d + "/data/wireplumber/scripts/lordos")
        shutil.copy(desk + "/lordos-mac-audio12.conf", etc + "/wireplumber.conf.d/")
        shutil.copy(desk + "/mac-audio12.lua", d + "/data/wireplumber/scripts/lordos/")
        shutil.copy("/usr/share/wireplumber/wireplumber.conf", etc)
        with open(etc + "/wireplumber.conf.d/test.conf", "w") as f:
            f.write("wireplumber.profiles = { main = { hardware.audio = disabled, hardware.bluetooth = disabled, "
                    "hardware.video-capture = disabled, support.logind = disabled, support.reserve-device = disabled } }\n")
        cmd = ["bwrap", "--ro-bind", "/usr", "/usr", "--symlink", "usr/lib", "/lib", "--symlink", "usr/lib64", "/lib64",
               "--symlink", "usr/bin", "/bin", "--ro-bind", "/etc", "/etc", "--proc", "/proc", "--dev", "/dev",
               "--tmpfs", "/tmp", "--tmpfs", "/run", "--bind", d, "/t", "--ro-bind", HERE, "/tests",
               "--unshare-all", "--die-with-parent", "--clearenv",
               "--setenv", "PATH", "/usr/bin:/usr/sbin", "--setenv", "HOME", "/t", "--setenv", "XDG_RUNTIME_DIR", "/t/run",
               "--setenv", "XDG_CONFIG_HOME", "/t/config", "--setenv", "XDG_STATE_HOME", "/t/state",
               "--setenv", "XDG_DATA_HOME", "/t/data", "--setenv", "WIREPLUMBER_CONFIG_DIR", "/t/etc-wp",
               "--ro-bind", desk, "/desk"]
        # the filter's path is the installed one
        with open(etc + "/wireplumber.conf.d/lordos-mac-audio12.conf") as f:
            t = f.read()
        with open(etc + "/wireplumber.conf.d/lordos-mac-audio12.conf", "w") as f:
            f.write(t.replace("/usr/share/lordos-mac-audio12/", "/desk/"))
        os.makedirs(d + "/run", 0o700)
        return subprocess.run(cmd + ["dbus-run-session", "--", "python3", "/tests/" + os.path.basename(__file__), "inside"]).returncode


CONF = """
context.properties = { core.daemon = true, core.name = pipewire-0, default.clock.rate = 48000 }
context.spa-libs = { audio.convert.* = audioconvert/libspa-audioconvert, support.* = support/libspa-support }
context.modules = [
  { name = libpipewire-module-protocol-native } { name = libpipewire-module-metadata }
  { name = libpipewire-module-spa-node-factory } { name = libpipewire-module-client-node }
  { name = libpipewire-module-client-device } { name = libpipewire-module-access }
  { name = libpipewire-module-adapter } { name = libpipewire-module-link-factory }
  { name = libpipewire-module-session-manager }
]
context.objects = [
  { factory = spa-node-factory, args = { factory.name = support.node.driver, node.name = Dummy-Driver, node.group = pipewire.dummy, priority.driver = 20000 } }
  { factory = adapter, args = { factory.name = support.null-audio-sink, node.name = fake-speakers, media.class = Audio/Sink,
      device.profile.name = lordos-macbook12-speakers, audio.position = [ FL FR AUX0 AUX1 ], priority.session = 2000, monitor.channel-volumes = true } }
  { factory = adapter, args = { factory.name = support.null-audio-sink, node.name = other-sink, media.class = Audio/Sink,
      audio.position = [ FL FR ], priority.session = 100 } }
]
"""
RATE = 48000


def write(path, gen, secs):
    a = array.array("h")
    for i in range(int(secs * RATE)):
        l, r = gen(i / RATE)
        a += array.array("h", [int(max(-1, min(1, l)) * 32767), int(max(-1, min(1, r)) * 32767)])
    with wave.open(path, "wb") as w:
        w.setnchannels(2); w.setsampwidth(2); w.setframerate(RATE); w.writeframes(a.tobytes())


def play(gen, secs=2.0, target=None, sink="fake-speakers", chans=4):
    """what arrives at @sink, a list per channel, from the first sound on"""
    write("/tmp/in.wav", gen, secs)
    raw = open("/tmp/out.raw", "wb")
    rec = subprocess.Popen(["pw-cat", "-r", "--raw", "--format", "f32", "--rate", str(RATE), "--channels", str(chans),
                            "--channel-map", "FL,FR,AUX0,AUX1" if chans == 4 else "FL,FR",
                            "-P", "{ node.name = recorder, node.autoconnect = false }", "--target", "0", "-"], stdout=raw)
    time.sleep(1)
    # by hand: a recorder that WirePlumber connects gets what goes into the filter
    for c in ("FL", "FR", "AUX0", "AUX1")[:chans]:
        subprocess.run(["pw-link", "%s:monitor_%s" % (sink, c), "recorder:input_" + c], check=True)
    time.sleep(0.3)
    subprocess.run(["pw-cat", "-p"] + (["--target", target] if target else []) + ["/tmp/in.wav"], timeout=60)
    time.sleep(0.7)
    rec.terminate(); rec.wait(); raw.close()
    a = array.array("f")
    with open("/tmp/out.raw", "rb") as f:
        b = f.read()
    a.frombytes(b[:len(b) // (4 * chans) * 4 * chans])
    ch = [a[i::chans] for i in range(chans)]
    s = next((i for i, v in enumerate(ch[0]) if abs(v) > 1e-4), 0)
    return [c[s:s + int(secs * RATE)] for c in ch]


def peak(a): return max((abs(v) for v in a), default=0)
def rms(a): return math.sqrt(sum(v * v for v in a) / len(a)) if len(a) else 0
def db(x): return 20 * math.log10(max(x, 1e-9))
def mid(a): return a[len(a) * 3 // 8:len(a) * 7 // 8]
def tone(f, lvl): return lambda t: (lvl * math.sin(2 * math.pi * f * t),) * 2


def inside():
    check("no sound device in here", not os.path.exists("/dev/snd"))
    with open("/tmp/pw.conf", "w") as f:
        f.write(CONF)
    log = open("/t/log", "w")
    pw = subprocess.Popen(["pipewire", "-c", "/tmp/pw.conf"], stdout=log, stderr=log)
    time.sleep(1)
    wp = subprocess.Popen(["wireplumber"], stdout=log, stderr=log, env=dict(os.environ, WIREPLUMBER_DEBUG="3"))
    time.sleep(3)
    try:
        dump = json.loads(subprocess.run(["pw-dump"], capture_output=True, text=True, timeout=20).stdout or "[]")
        nodes = {}
        for o in dump:
            p = (o.get("info") or {}).get("props") or {}
            if o["type"].endswith("Node"):
                nodes[p.get("node.name")] = p
        check("WirePlumber runs with our files", wp.poll() is None)
        check("the filter is made for the speakers, once", list(nodes).count("lordos-macbook12-protection") == 1)
        sinks = [n for n, p in nodes.items() if p.get("media.class") == "Audio/Sink"]
        check("the list of outputs has no extra one: %s" % sorted(sinks), sorted(sinks) == ["fake-speakers", "other-sink"])

        o = play(tone(1000, 0.25))
        lk = subprocess.run(["pw-link", "-l"], capture_output=True, text=True).stdout
        check("the filter's output goes to the speakers", "fake-speakers:playback_FL" in lk and "lordos-macbook12-protection-out" in lk)
        ref = db(peak(mid(o[0])))
        print("       1 kHz at -12 dB comes out at %.1f dB" % ref)
        check("a normal sound comes through as it was", abs(ref + 12.04) < 0.5)
        check("the other two channels get nothing", peak(o[2]) < 1e-6 and peak(o[3]) < 1e-6)
        lv = {f: db(rms(mid(play(tone(f, 0.25))[0])) * math.sqrt(2)) - ref for f in (40, 90, 180, 360, 4000)}
        print("       " + ", ".join("%d Hz %.1f dB" % x for x in lv.items()))
        check("the high-pass: 40 and 90 Hz gone, 180 Hz 3 dB down, 360 Hz and 4 kHz untouched",
              lv[40] < -45 and lv[90] < -20 and abs(lv[180] + 3) < 1 and abs(lv[360]) < 0.6 and abs(lv[4000]) < 0.3)
        check("no boost anywhere", max(lv.values()) < 0.3)

        o = play(tone(1000, 1.0))
        p = db(peak(mid(o[0])))
        print("       1 kHz at full scale comes out at %.1f dB, its start peaks at %.1f dB" % (p, db(peak(o[0]))))
        check("the limiter brings a full-scale tone down to 0.7", abs(p + 3.1) < 0.4)
        s = mid(o[0]); k = 2 * math.pi * 1000 / RATE
        n = len(s) // 48 * 48
        a = sum(s[i] * math.sin(k * i) for i in range(n)) * 2 / n; b = sum(s[i] * math.cos(k * i) for i in range(n)) * 2 / n
        thd = math.sqrt(max(0, rms(s[:n]) ** 2 - (a * a + b * b) / 2)) / rms(s[:n])
        print("       distortion of that tone: %.2f %%" % (thd * 100))
        check("without distortion to speak of", thd < 0.02)
        worst = 0
        for name, g in (("square", lambda t: (1.0 if int(t * 600) % 2 else -1.0,) * 2),
                        ("bursts", lambda t: (math.sin(2 * math.pi * 700 * t) if int(t * 5) % 2 else 0.0,) * 2),
                        ("clicks", lambda t: (1.0 if int(t * RATE) % 4800 < 5 else 0.0,) * 2)):
            v = max(peak(c) for c in play(g)[:2])
            print("       %s at full scale: peak %.3f" % (name, v))
            worst = max(worst, v)
        check("nothing passes 0.8", worst <= 0.8001)
        o = play(lambda t: (math.sin(2 * math.pi * 1000 * t), 0.2 * math.sin(2 * math.pi * 1000 * t)))
        r = db(rms(mid(o[0]))) - db(rms(mid(o[1])))
        check("both sides come down together (%.1f dB apart, 14.0 before)" % r, abs(r - 13.98) < 0.3)

        o = play(tone(40, 0.25), target="other-sink", sink="other-sink", chans=2)
        check("another output doesn't pass through the filter", abs(db(rms(mid(o[0])) * math.sqrt(2)) + 12.04) < 0.3)
    finally:
        wp.terminate(); pw.terminate(); wp.wait(); pw.wait()
    log.close()
    bad = [l for l in open("/t/log") if ("error" in l.lower() or " E " in l) and "lordos" in l.lower() or "software-dsp" in l and "W " in l]
    check("no complaint about our files in the log", not bad)
    if bad or fails:
        print("".join(bad[:10]))
        print("".join(open("/t/log").readlines()[-40:]) if fails else "")
    print("mac-audio12-profile-test: " + ("%d failed" % fails if fails else "all passed"))
    return 1 if fails else 0


sys.exit(inside() if sys.argv[1:] == ["inside"] else outside())
