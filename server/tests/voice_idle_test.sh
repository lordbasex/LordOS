#!/bin/bash
# voice_idle_test.sh — the microphone opens only while something records "LordOS Noise Reduction" (lordos-voice.conf),
# with a real PipeWire and WirePlumber of its own: in bubblewrap, with no /dev/snd, no network, no session bus and its
# own XDG_RUNTIME_DIR, so it can't reach this computer's sound, and a speaker and a microphone made of nothing.
# Their priorities are a real card's (speaker 1009, microphone 2009): the microphone then drives the graph and the
# speaker follows it, and only so does PipeWire walk from the speaker to what is linked to it. With the priorities the
# other way round the old file passes too, so the old file is run first and must fail.
#   - what shipped up to 0.8.10.4 (the shipped file without its three lines): playing opens the microphone;
#   - the shipped file: playing doesn't; a recorder of Noise Reduction that comes while it plays opens it; when it goes, it
#     closes; with Noise Reduction off (the microphone recorded directly) the filter stays still.
# The capture indicator needs the session's own daemon, known by its systemd unit (src/sec/pwguard.c): build/pwguard-test,
# tests/fwlinux/mic.sh and a VM. Run from server/ by tests/run_suites.sh.
set -u
if [ "${1:-}" != inside ]; then
    TOP=$(cd "$(dirname "$0")/../.." && pwd)
    CONF=$TOP/tools/iso/rootfs/usr/share/pipewire/pipewire.conf.d/lordos-voice.conf
    for t in bwrap pipewire wireplumber pw-dump pw-play pw-record python3; do
        command -v $t >/dev/null 2>&1 || { echo "skipped: needs $t"; exit 0; }
    done
    ls /usr/lib/*/spa-0.2/aec/libspa-aec-webrtc.so >/dev/null 2>&1 || { echo "skipped: needs libspa-0.2-modules"; exit 0; }
    box() {
        timeout 90 bwrap --ro-bind / / --dev /dev --proc /proc --tmpfs /tmp --tmpfs /run --ro-bind "$CONF" /tmp/voice.conf \
            --ro-bind "$TOP/server/tests/voice_idle_test.sh" /tmp/t.sh --unshare-pid --unshare-net --unshare-ipc --die-with-parent \
            --clearenv --setenv PATH /usr/bin:/bin --setenv HOME /tmp/home --setenv XDG_RUNTIME_DIR /tmp/run --setenv PIPEWIRE_CONFIG_DIR /tmp/pw "$@"
    }
    box true 2>/dev/null || { echo "skipped: needs bubblewrap with user namespaces"; exit 0; }
    r=0
    box bash /tmp/t.sh inside old || r=1
    box bash /tmp/t.sh inside new || r=1
    [ $r = 0 ] && echo "voice-idle: all passed"
    exit $r
fi

W=$2
[ ! -e /dev/snd ] || { echo "FAIL: the sandbox has sound cards"; exit 1; }
mkdir -p -m 700 /tmp/run; mkdir -p /tmp/pw/pipewire.conf.d /tmp/home/.config/wireplumber/wireplumber.conf.d
cp /usr/share/pipewire/pipewire.conf /usr/share/pipewire/client.conf /tmp/pw/
if [ $W = old ]; then
    grep -v -e 'node.autoconnect = false' -e 'media.class = "Stream/Input/Audio/Internal"' /tmp/voice.conf > /tmp/pw/pipewire.conf.d/voice.conf
    [ $(($(wc -l < /tmp/voice.conf) - $(wc -l < /tmp/pw/pipewire.conf.d/voice.conf))) = 3 ] || { echo "FAIL: the shipped file doesn't have its three lines"; exit 1; }
else cp /tmp/voice.conf /tmp/pw/pipewire.conf.d/voice.conf; fi
cat > /tmp/pw/pipewire.conf.d/devices.conf <<'C'
context.objects = [
  { factory = adapter args = { factory.name = support.null-audio-sink node.name = t_speaker media.class = Audio/Sink
      audio.position = [ FL FR ] priority.session = 1009 priority.driver = 1009 } }
  { factory = adapter args = { factory.name = support.null-audio-sink node.name = t_mic media.class = Audio/Source/Virtual
      audio.position = [ FL FR ] priority.session = 2009 priority.driver = 2009 } }
]
C
cat > /tmp/home/.config/wireplumber/wireplumber.conf.d/no-devices.conf <<'C'
wireplumber.profiles = { main = { hardware.audio = disabled hardware.bluetooth = disabled hardware.video-capture = disabled
  support.reserve-device = disabled support.portal-permissionstore = disabled support.logind = disabled } }
C
cat > /tmp/is.py <<'P'
# is.py [node=running|still]... [from>to]...: waits up to 8 s until PipeWire says all of it, and then that it still does 1.5 s later
import json, subprocess, sys, time
def look():
    try: d = json.loads(subprocess.run(['pw-dump'], capture_output=True, text=True, timeout=5).stdout)
    except (ValueError, subprocess.TimeoutExpired): return {}, set()
    n = {o['id']: o['info'] for o in d if o['type'].endswith(':Node')}
    name = lambda i: n.get(i, {}).get('props', {}).get('node.name')
    return {name(i): n[i]['state'] for i in n}, {(name(o['info']['output-node-id']), name(o['info']['input-node-id'])) for o in d if o['type'].endswith(':Link')}
def good():
    global now
    st, links = now = look()
    for w in sys.argv[1:]:
        if '>' in w:
            if tuple(w.split('>')) not in links: return False
        else:
            k, v = w.split('=')
            if k not in st or (st[k] == 'running') != (v == 'running'): return False
    return True
end = time.time() + 8
while not good():
    if time.time() > end: print('   ', *now); sys.exit(1)
    time.sleep(0.3)
time.sleep(1.5)
if not good(): print('   ', *now); sys.exit(1)
P
fails=0
is() { local what=$1; shift; if python3 /tmp/is.py "$@"; then echo "  ok:   $W file: $what"; else echo "  FAIL: $W file: $what"; fails=1; fi; }
python3 -c "
import wave
w = wave.open('/tmp/quiet.wav', 'wb'); w.setnchannels(2); w.setsampwidth(2); w.setframerate(48000); w.writeframes(bytes(48000 * 4 * 80))"
pipewire > /tmp/pipewire.log 2>&1 &
for i in 1 2 3 4 5 6 7 8 9 10; do [ -S /tmp/run/pipewire-0 ] && break; sleep 0.3; done
wireplumber > /tmp/wireplumber.log 2>&1 &
is "nothing plays: the filter waits on the microphone, closed" 't_mic>lordos_voice_capture' t_mic=still lordos_voice_isolation=still
pw-play /tmp/quiet.wav & PLAY=$!
if [ $W = old ]; then
    is "playing opens the microphone (the defect: this check sees it)" 'pw-play>t_speaker' t_speaker=running t_mic=running
    exit $fails
fi
is "only playing: the microphone stays closed" 'pw-play>t_speaker' t_speaker=running t_mic=still lordos_voice_capture=still
pw-record --target lordos_voice_isolation /tmp/a.wav & REC=$!
is "a recorder of Noise Reduction arrives: the microphone opens" 'lordos_voice_isolation>pw-record' t_mic=running lordos_voice_isolation=running t_speaker=running
kill -INT $REC; wait $REC 2>/dev/null
[ "$(stat -c %s /tmp/a.wav)" -gt 20000 ] && echo "  ok:   $W file: it recorded" || { echo "  FAIL: $W file: it recorded nothing"; fails=1; }
is "it leaves, the sound goes on: closed again" 'pw-play>t_speaker' t_speaker=running t_mic=still lordos_voice_capture=still
pw-record --target t_mic /tmp/b.wav & REC=$!
is "Noise Reduction off, the microphone recorded directly: the filter stays still" 't_mic>pw-record' t_mic=running lordos_voice_isolation=still lordos_voice_capture=still
kill -INT $REC; wait $REC 2>/dev/null
is "it leaves: closed again" t_speaker=running t_mic=still
kill $PLAY
exit $fails
