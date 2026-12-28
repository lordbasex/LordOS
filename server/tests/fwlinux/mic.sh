#!/bin/bash
# mic.sh — "no microphone" for Linux apps inside PipeWire (src/sec/pwguard.c): the restricted
# app's capture streams are closed and the capture nodes hidden from it, live. Runs the real guard
# (build/pwguard-cli) against the session's PipeWire and records from inside an app scope with
# pw-record (native PipeWire) and parecord (PulseAudio API), and arecord (ALSA → PipeWire) if
# present. Needs an Audio/Source node (any, even a virtual sound card's).
#
#   bash server/tests/fwlinux/mic.sh
. "$(dirname "$0")/lib.sh"
D=$(cd "$(dirname "$0")" && pwd)
CLI=$D/../../build/pwguard-cli
[ -x "$CLI" ] || { echo "missing build/pwguard-cli (make -C server test)"; exit 2; }
export XDG_RUNTIME_DIR=/run/user/$U
[ -S "$XDG_RUNTIME_DIR/pipewire-0-manager" ] || { echo "skipped: needs the session's PipeWire"; exit 0; }
APP=desktop:fwmic
SC=$(scope fwmic)
OUTD=$(mktemp -d); chmod 755 "$OUTD"
GLOG=$OUTD/guard.log
restrict $APP ""
"$CLI" 120 > "$GLOG" 2>&1 &
GPID=$!
sleep 1
# rec <tool> <seconds>: records inside the scope; prints the bytes of audio it got
rec() {
    local f=$OUTD/$1.raw
    rm -f "$f"
    case $1 in
        pw-record) in_scope "$SC" timeout "$2" pw-record --rate 48000 --channels 1 --format s16 "$f" >/dev/null 2>&1 ;;
        parecord) in_scope "$SC" timeout "$2" parecord --raw --rate=48000 --channels=1 --format=s16le "$f" >/dev/null 2>&1 ;;
        arecord) in_scope "$SC" timeout "$2" arecord -q -D pipewire -f S16_LE -r 48000 -c 1 -t raw "$f" >/dev/null 2>&1 ;;
    esac
    stat -c %s "$f" 2>/dev/null || echo 0
}
TOOLS="pw-record parecord"
command -v arecord >/dev/null && [ -e /usr/share/alsa/alsa.conf.d/50-pipewire.conf ] && TOOLS="$TOOLS arecord"

echo "1. not restricted: each tool records"
for t in $TOOLS; do n=$(rec $t 3); [ "$n" -gt 20000 ] && ok "$t recorded $n bytes" || bad "$t recorded only $n bytes"; done

echo "2. no-mic: nothing is recorded"
restrict $APP no-mic
sleep 1.5                               # the guard rereads the rules every second
for t in $TOOLS; do n=$(rec $t 3); [ "$n" -lt 4096 ] && ok "$t got $n bytes" || bad "$t still recorded $n bytes"; done
grep -q "fwmic is restricted (no-mic)" "$GLOG" && ok "the guard closed the capture stream(s)" || bad "no closing in the guard's log"
seen=$(in_scope "$SC" pw-dump 2>/dev/null | grep -c '"media.class": "Audio/Source"')
all=$(pw-dump 2>/dev/null | grep -c '"media.class": "Audio/Source"')
[ "$seen" = 0 ] && [ "$all" -gt 0 ] && ok "the app sees no microphone node ($all exist)" || bad "the app sees $seen of $all microphone nodes"
python3 -c "import wave,sys; w=wave.open(sys.argv[1],'wb'); w.setnchannels(1); w.setsampwidth(2); w.setframerate(48000); w.writeframes(bytes(96000)); w.close()" "$OUTD/silence.wav"; chmod 644 "$OUTD/silence.wav"
in_scope "$SC" timeout 5 pw-play "$OUTD/silence.wav" >/dev/null 2>&1 && ok "playback still works for the app" || bad "playback failed"

echo "3. live: a recording that is running is cut when the restriction is set"
restrict $APP ""
sleep 1.5
f=$OUTD/live.raw
in_scope "$SC" timeout 8 pw-record --rate 48000 --channels 1 --format s16 "$f" >/dev/null 2>&1 &
RP=$!
sleep 2.5
before=$(stat -c %s "$f" 2>/dev/null || echo 0)
restrict $APP no-mic
sleep 3
mid=$(stat -c %s "$f" 2>/dev/null || echo 0)
sleep 2
after=$(stat -c %s "$f" 2>/dev/null || echo 0)
wait $RP 2>/dev/null
[ "$before" -gt 20000 ] && ok "it was recording ($before bytes)" || bad "it wasn't recording ($before)"
[ "$after" = "$mid" ] && ok "it stopped growing once restricted ($mid → $after)" || bad "it kept recording ($mid → $after)"

echo "4. lifted: records again"
restrict $APP ""
sleep 1.5
n=$(rec pw-record 3); [ "$n" -gt 20000 ] && ok "pw-record recorded $n bytes" || bad "pw-record recorded only $n bytes"

echo "5. outside the app's scope while it is restricted"
restrict $APP no-mic
sleep 1.5
f=$OUTD/out.raw; timeout 3 pw-record --rate 48000 --channels 1 --format s16 "$f" >/dev/null 2>&1
n=$(stat -c %s "$f" 2>/dev/null || echo 0)
[ "$n" -gt 20000 ] && ok "another program records ($n bytes)" || bad "another program got $n bytes"
echo "6. straight from the sound card (ALSA hw device, not PipeWire): refused by lord-netperm"
CAP=$(ls /dev/snd/pcmC*D*c 2>/dev/null | head -1)
if [ -n "$CAP" ] && [ -S /run/lordos/netperm.sock ]; then
    got=$(in_scope "$SC" python3 -c 'import os,sys,errno
try: os.close(os.open(sys.argv[1], os.O_RDONLY | os.O_NONBLOCK)); print("ok")
except OSError as e: print(errno.errorcode.get(e.errno))' "$CAP" 2>&1 | tail -1)
    [ "$got" = EPERM ] && ok "open $CAP → EPERM" || bad "open $CAP → $got"
    PB=$(ls /dev/snd/pcmC*D*p 2>/dev/null | head -1)
    got=$(in_scope "$SC" python3 -c 'import os,sys,errno
try: os.close(os.open(sys.argv[1], os.O_RDONLY | os.O_NONBLOCK)); print("ok")
except OSError as e: print(errno.errorcode.get(e.errno))' "$PB" 2>&1 | tail -1)
    [ "$got" != EPERM ] && ok "the playback node $PB is not refused ($got)" || bad "playback node refused"
    # an ALSA node the last scan hasn't seen (a microphone plugged in a moment ago): refused to the
    # app (fail closed), but not to the user's own services in user@ (the restriction union)
    NODE=$HOME/fwlinux-snd-new
    sudo rm -f "$NODE"; sudo mknod -m 666 "$NODE" c 116 250
    got=$(in_scope "$SC" python3 -c 'import os,sys,errno
try: os.close(os.open(sys.argv[1], os.O_RDONLY | os.O_NONBLOCK)); print("ok")
except OSError as e: print(errno.errorcode.get(e.errno))' "$NODE" 2>&1 | tail -1)
    [ "$got" = EPERM ] && ok "an unknown ALSA node → EPERM in the app's scope" || bad "unknown ALSA node in the scope → $got"
    if command -v systemd-run >/dev/null; then
        got=$(timeout 10 systemd-run --user --pipe --quiet python3 -c 'import os,sys,errno
try: os.close(os.open(sys.argv[1], os.O_RDONLY | os.O_NONBLOCK)); print("ok")
except OSError as e: print(errno.errorcode.get(e.errno))' "$NODE" 2>&1 | tail -1)
        [ "$got" != EPERM ] && ok "the same node from user@ is not refused ($got)" || bad "unknown ALSA node refused in user@"
    fi
    sudo rm -f "$NODE"
fi

echo "7. lying about who it is: still nothing recorded"
# an unrestricted recorder outside the scope, whose pid the restricted app claims
timeout 12 parecord --raw "$OUTD/decoy.raw" >/dev/null 2>&1 &
DECOY=$!
sleep 1
spoof() {   # spoof <name> <command...>: records in the scope with a lie; prints the bytes it got
    local name=$1; shift
    local f=$OUTD/$name.raw
    in_scope "$SC" env "$@" "$f" >/dev/null 2>&1
    stat -c %s "$f" 2>/dev/null || echo 0
}
n=$(spoof claim-pulse PULSE_PROP="application.process.id=$DECOY" timeout 3 parecord --raw)
[ "$n" -lt 4096 ] && ok "pulse client claiming another process's pid: $n bytes" || bad "spoofed application.process.id recorded $n bytes"
n=$(spoof fake-pulse PIPEWIRE_PROPS="{ \"pulse.server.type\": \"unix\", \"application.process.id\": \"$DECOY\" }" timeout 3 pw-record --rate 48000 --channels 1 --format s16)
[ "$n" -lt 4096 ] && ok "native client posing as a pulse client: $n bytes" || bad "fake pulse.server.type recorded $n bytes"
n=$(spoof bad-pid PULSE_PROP="application.process.id=999999" timeout 3 parecord --raw)
[ "$n" -lt 4096 ] && ok "pulse client claiming a pid that doesn't exist: $n bytes" || bad "unresolvable pid recorded $n bytes"
kill $DECOY 2>/dev/null; wait $DECOY 2>/dev/null
# a recorder in another PID namespace reports its inner pid, so its outer pid has a connection no
# client claims: claiming that pid must not pass
if unshare --user --pid --fork --map-current-user true 2>/dev/null; then
    unshare --user --pid --fork --map-current-user timeout 12 parecord --raw "$OUTD/nsdecoy.raw" >/dev/null 2>&1 &
    sleep 1.5
    NSDECOY=$(pgrep -u "$U" -n -x parecord)
    n=$(spoof claim-nspid PULSE_PROP="application.process.id=$NSDECOY" timeout 3 parecord --raw)
    [ "$n" -lt 4096 ] && ok "claiming the outer pid of a process in another PID namespace: $n bytes" || bad "claimed outer pid recorded $n bytes"
    pkill -u "$U" -x parecord 2>/dev/null; sleep 0.5
fi

echo "8. loading a module through pipewire-pulse (a loopback from the microphone): its stream is closed"
SRC=$(pactl get-default-source 2>/dev/null)
NULLMOD=$(in_scope "$SC" pactl load-module module-null-sink sink_name=fwmicnull 2>/dev/null)
LOOPMOD=$(in_scope "$SC" pactl load-module module-loopback source="$SRC" sink=fwmicnull 2>/dev/null)
sleep 2
if grep -q "pipewire-pulse (a loaded module) is restricted (no-mic)" "$GLOG"; then ok "the loopback's capture stream was closed"
elif [ -z "$LOOPMOD" ]; then ok "the loopback could not start"
else bad "a module's capture stream stayed open"; fi
[ -n "$LOOPMOD" ] && pactl unload-module "$LOOPMOD" 2>/dev/null
[ -n "$NULLMOD" ] && pactl unload-module "$NULLMOD" 2>/dev/null

echo "9. escaped to the user manager while an app is restricted, posing as the sound server's unit"
UM=/sys/fs/cgroup/user.slice/user-$U.slice/user@$U.service/app.slice
if command -v systemd-run >/dev/null && [ -d "$UM" ]; then
    in_scope "$SC" sleep 60 & HOLD=$!; sleep 2                  # what runs there is taken for restricted only while the app itself runs
    f=$OUTD/fakeunit.raw
    for leaf in "fwfake.scope/session.slice/pipewire.service" "fwfake.scope/session.slice/wireplumber.service"; do
        rm -f "$f"
        timeout 10 systemd-run --user --scope -q bash -c 'mkdir -p "$1/$2" && echo $$ > "$1/$2/cgroup.procs" && exec timeout 3 pw-record --rate 48000 --channels 1 --format s16 "$3"' _ "$UM" "$leaf" "$f" >/dev/null 2>&1
        n=$(stat -c %s "$f" 2>/dev/null || echo 0)
        [ "$n" -lt 4096 ] && ok "a recorder in user@…/$leaf: $n bytes" || bad "a nested $leaf recorded $n bytes"
    done
    for d in session.slice/pipewire.service session.slice/wireplumber.service session.slice ""; do rmdir "$UM/fwfake.scope/$d" 2>/dev/null; done
    rm -f "$f"
    f=$OUTD/um.raw
    timeout 10 systemd-run --user --scope -q timeout 3 pw-record --rate 48000 --channels 1 --format s16 "$f" >/dev/null 2>&1
    n=$(stat -c %s "$f" 2>/dev/null || echo 0)
    [ "$n" -lt 4096 ] && ok "systemd-run --user pw-record: $n bytes" || bad "systemd-run --user recorded $n bytes"
    sudo pkill -P $HOLD 2>/dev/null; kill $HOLD 2>/dev/null; wait $HOLD 2>/dev/null; for p in $(cat "$SC/cgroup.procs"); do kill $p 2>/dev/null; done; sleep 1.5
fi

echo "10. through a node left in PipeWire: made while the app was free, by another program, behind another node, or already being recorded"
# a tone is the microphone, so that what is recorded can be told from silence
if command -v pw-link >/dev/null && command -v pw-cli >/dev/null; then
    restrict $APP ""
    python3 -c "import wave,math,struct,sys
w=wave.open(sys.argv[1],'wb'); w.setnchannels(1); w.setsampwidth(2); w.setframerate(48000)
w.writeframes(b''.join(struct.pack('<h',int(12000*math.sin(2*math.pi*1000*i/48000))) for i in range(48000*120))); w.close()" "$OUTD/tone.wav"
    pw-play -P '{ media.class=Audio/Source node.name=fwtone node.autoconnect=false }' "$OUTD/tone.wav" >/dev/null 2>&1 &
    TONE=$!
    leave() { timeout 5 pw-cli create-node adapter "{ factory.name=support.null-audio-sink node.name=$1 object.linger=true node.autoconnect=false audio.position=[MONO] monitor.passthrough=true media.class=Stream/Input/Audio/Internal }" </dev/null >/dev/null 2>&1; sleep 0.7; }
    away() { for n in fwleft fwleft2; do timeout 3 pw-cli destroy $n </dev/null >/dev/null 2>&1; done; restrict $APP ""; sleep 2; }
    # through <node> <seconds> <file>: the app records what the node gives, linking itself
    cat > "$OUTD/through" <<'T'
timeout $2 pw-record --rate 48000 --channels 1 --format s16 -P '{ node.autoconnect=false node.name=fwrec media.class=Stream/Input/Audio/Internal }' $3 >/dev/null 2>&1 &
for i in 1 2 3 4 5 6; do sleep 0.3; pw-link $1:monitor_MONO fwrec:input_MONO >/dev/null 2>&1; done
wait
T
    # heard <file> [from byte]: ms in which it isn't silent
    heard() { python3 -c "import array,sys
d=open(sys.argv[1],'rb').read()[int(sys.argv[2])//2*2:]; a=array.array('h'); a.frombytes(d[:len(d)//2*2]); print(sum(10 for i in range(0,len(a),480) if max(map(abs,a[i:i+480]))>1000))" "$1" "${2:-0}" 2>/dev/null || echo 0; }
    leave fwleft; pw-link fwtone:capture_MONO fwleft:input_MONO
    in_scope "$SC" bash "$OUTD/through" fwleft 4 "$OUTD/n0.raw"; n=$(heard "$OUTD/n0.raw")
    if [ "$n" -gt 1000 ]; then
        ok "not restricted, it hears the microphone through it ($n ms)"
        restrict $APP no-mic; sleep 2
        in_scope "$SC" bash "$OUTD/through" fwleft 4 "$OUTD/n1.raw"; n=$(heard "$OUTD/n1.raw"); [ "$n" = 0 ] && ok "left before the restriction: nothing" || bad "left before the restriction: heard $n ms"
        away; restrict $APP no-mic; sleep 2
        leave fwleft; leave fwleft2; pw-link fwtone:capture_MONO fwleft:input_MONO; pw-link fwleft:monitor_MONO fwleft2:input_MONO; sleep 1.5
        in_scope "$SC" bash "$OUTD/through" fwleft2 4 "$OUTD/n2.raw"; n=$(heard "$OUTD/n2.raw"); [ "$n" = 0 ] && ok "left by another program, behind a second one: nothing" || bad "behind a second node: heard $n ms"
        away; leave fwleft; pw-link fwtone:capture_MONO fwleft:input_MONO
        in_scope "$SC" bash "$OUTD/through" fwleft 10 "$OUTD/n3.raw" & RP=$!
        sleep 4; restrict $APP no-mic; sleep 2.5; at=$(stat -c %s "$OUTD/n3.raw"); wait $RP; n=$(heard "$OUTD/n3.raw" "$at"); b=$(heard "$OUTD/n3.raw")
        [ "$b" -gt 1000 ] && [ "$n" = 0 ] && ok "already being recorded: cut" || bad "already being recorded: heard $b ms, $n ms of them 2.5 s after the restriction"
        away; restrict $APP no-mic; sleep 2
        in_scope "$SC" bash -c "$(declare -f leave); leave fwleft"
        n=$(pw-link -i 2>/dev/null | grep -c '^fwleft:'); [ "$n" = 0 ] && ok "restricted, it can't leave one" || bad "restricted, it left a node in PipeWire"
    else bad "the check itself didn't work: not restricted, it heard $n ms"; fi
    away; kill $TONE 2>/dev/null; wait $TONE 2>/dev/null
fi
restrict $APP ""
sleep 1.5
f=$OUTD/after.raw; timeout 3 pw-record --rate 48000 --channels 1 --format s16 "$f" >/dev/null 2>&1
n=$(stat -c %s "$f" 2>/dev/null || echo 0)
all=$(pw-dump 2>/dev/null | grep -c '"media.class": "Audio/Source"')
[ "$n" -gt 20000 ] && [ "$all" -gt 0 ] && ok "once lifted, the desktop still records ($n bytes, $all microphone nodes)" || bad "the desktop lost the microphone ($n bytes, $all nodes)"
kill $GPID 2>/dev/null; wait $GPID 2>/dev/null
rm -rf "$OUTD"
fwlinux_done
