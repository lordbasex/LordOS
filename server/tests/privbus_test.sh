#!/bin/sh
# privbus_test.sh — no test of this repository reaches the desktop it is run on (tests/privbus.h, tests/privbus.sh). Every
# program and script that speaks to a portal, the notifications or lord-server on the session bus is started with the
# address of a stand-in for the running desktop: a second private bus with org.freedesktop.portal.Desktop owned on it, at
# /run/user/<uid>/bus and at another path. A monitor on that bus writes down all that reaches it.
#   - a test that starts its own bus: nothing arrives, not even a connection;
#   - a tool that needs the bus it is given: it ends with 2 and says why. Given the session's path it never connects; given
#     another, all it asks is whether the portal has an owner;
#   - what needs a real session: it ends with 2 outside a virtual machine.
# And a check over the sources, so that a new test that speaks on a session bus can't be added without the guard.
# All in bubblewrap with an empty /run/user/<uid>, so the real desktop's bus can't be reached even if the guard fails.
# Exit 77 without bwrap, dbus-daemon or busctl. Run from server/ (tests/run_suites.sh), after `make test` built them.
cd "$(dirname "$0")/.." || exit 1
for t in bwrap dbus-daemon busctl timeout; do command -v $t >/dev/null || { echo "skipped: needs $t"; exit 77; }; done
U=$(id -u)
if [ "$1" != --inside ]; then
    [ -d "/run/user/$U" ] || { echo "skipped: needs /run/user/$U"; exit 77; }
    exec env -u WAYLAND_DISPLAY -u DISPLAY -u PIPEWIRE_REMOTE -u DBUS_SESSION_BUS_ADDRESS \
        bwrap --die-with-parent --dev-bind / / --tmpfs "/run/user/$U" --tmpfs /tmp --chdir "$PWD" sh tests/privbus_test.sh --inside
fi
S=/run/user/$U/bus R=0 N=0
ok()  { N=$((N + 1)); echo "ok   $*"; }
bad() { R=1; echo "FAIL $*"; }
[ -e "$S" ] && { echo "FAIL: the real bus is in sight"; exit 1; }
D=$(mktemp -d /tmp/privbus-test.XXXXXX) || exit 1
O=$D/bus
cat >"$D/conf" <<BUS
<busconfig><type>session</type><listen>unix:path=$S</listen><listen>unix:path=$O</listen><auth>EXTERNAL</auth><policy context="default"><allow send_destination="*" eavesdrop="true"/><allow eavesdrop="true"/><allow own="*"/></policy></busconfig>
BUS
dbus-daemon --config-file="$D/conf" --nofork --nopidfile & B=$!
W='' M=''
trap 'kill $W $M $B 2>/dev/null' EXIT
waitfor() { i=0; while ! eval "$1" && [ $i -lt 50 ]; do sleep 0.1; i=$((i + 1)); done; }
waitfor '[ -S "$O" ]'
# the desktop's portal, played by the portal itself; its own guard lets it: nobody serves this bus yet
DBUS_SESSION_BUS_ADDRESS="unix:path=$O" build/portal-open-test --serve 600 >"$D/serve" 2>&1 & W=$!
waitfor 'grep -q ^serving "$D/serve"'
busctl "--address=unix:path=$O" status org.freedesktop.portal.Desktop >/dev/null 2>&1 && ok "a stand-in for the desktop, its portal served" || { bad "no stand-in desktop"; cat "$D/serve"; exit 1; }
busctl "--address=unix:path=$O" --json=short monitor >"$D/seen" 2>/dev/null & M=$!
sleep 0.5
new() { tail -n "+$((from + 1))" "$D/seen" | grep -o '"member":"[A-Za-z]*"' | sort | uniq -c | tr -s ' \n' ' '; }
mark() { from=$(wc -l <"$D/seen"); }
# the monitor sees a program that isn't careful
mark; busctl "--address=unix:path=$S" --auto-start=no call org.freedesktop.portal.Desktop /org/freedesktop/portal/desktop org.freedesktop.DBus.Peer Ping >/dev/null 2>&1; sleep 0.2
new | grep -q Hello && ok "the monitor sees what reaches the desktop" || bad "the monitor sees nothing"

# WHERE as an environment: the session's path, another bus with a desktop, only the runtime folder
env_of() { case $1 in session) echo "DBUS_SESSION_BUS_ADDRESS=unix:path=$S" ;; other) echo "DBUS_SESSION_BUS_ADDRESS=unix:path=$O" ;; folder) echo "XDG_RUNTIME_DIR=/run/user/$U" ;; esac; }
for p in portal-cast-test portal-gs-test portal-open-test webalive-test; do for w in session other folder; do
    mark; env "$(env_of $w)" timeout 2 "build/$p" >"$D/out" 2>&1 & T=$!
    own=0; i=0
    while kill -0 $T 2>/dev/null && [ $i -lt 30 ]; do ls /tmp/lordos-privbus.*/bus >/dev/null 2>&1 && own=1; sleep 0.05; i=$((i + 1)); done
    wait $T; c=$?; sleep 0.2
    if [ -z "$(new)" ] && [ $own = 1 ] && { [ $c = 0 ] || [ $c = 124 ]; }; then ok "$p ($w): on its own bus, nothing reaches the desktop"
    else bad "$p ($w): exit $c, own bus $own, the desktop got:$(new)"; tail -3 "$D/out"; fi
    rm -rf /tmp/lordos-privbus.*
done; done
refuses() {   # WHAT WHERE CMD...
    n=$1 w=$2; shift 2
    mark; env "$(env_of $w)" timeout 5 "$@" >"$D/out" 2>&1; c=$?; sleep 0.2; got=$(new)
    case $w in other) extra=$(echo "$got" | sed 's/[0-9]* "member":"\(Hello\|NameHasOwner\|NameAcquired\|NameLost\|NameOwnerChanged\)"//g' | tr -d ' ') ;; *) extra=$got ;; esac
    if [ $c = 2 ] && grep -q 'stopped before doing anything' "$D/out" && [ -z "$extra" ]; then ok "$n ($w): refused"
    else bad "$n ($w): exit $c, the desktop got:$got"; tail -3 "$D/out"; fi
}
for w in session other folder; do
    refuses notifyd-cli $w build/notifyd-cli 1
    refuses fpspawn-cli $w build/fpspawn-cli org.example.App 1
    refuses webalive-fake $w build/webalive-fake --app chat --profile default
    refuses "portal-open-test --serve" $w build/portal-open-test --serve 1
done
if (. tests/privbus.sh; vm_only x) 2>/dev/null; then echo "note: a virtual machine: what needs a real session is allowed here, not checked"
else
    for w in session other folder; do
        refuses secretsvc-demo $w build/secretsvc-demo --seconds 1
        [ -x build/fpportal-probe ] && refuses fpportal-probe $w build/fpportal-probe shot
    done
    for s in fwlinux/bluetooth fwlinux/devices fwlinux/files fwlinux/mic fwlinux/notify fwlinux/screen fwflatpak/flatpak fwflatpak/spawn; do refuses "$s.sh" session bash "tests/$s.sh"; done
    refuses secretsvc/run-pw-116.sh session sh tests/secretsvc/run-pw-116.sh
    refuses keyfocus/shellkeys.sh session sh tests/keyfocus/shellkeys.sh 1
fi

# the sources: whatever connects to a session bus or serves a name on it has the guard, or is its own bus (it plays the
# bus's side on a socket of its own; each read before it was put here)
OWN='alma_test.c gtkact_test.c hands_test.c notifyd_test.c'
for f in $(grep -lE 'dbus_connect_session\(|portal_start\(|notifyd_start\(|fpspawn_start\(|sni_start\(|mpris_start\(' tests/*.c); do
    b=$(basename "$f")
    if grep -qE 'privbus_(start|only)\(' "$f"; then ok "$b has the guard"
    elif echo " $OWN " | grep -q " $b "; then grep -q 'setenv("DBUS_SESSION_BUS_ADDRESS"' "$f" && ok "$b is its own bus" || bad "$b is listed as its own bus and sets no address"
    else bad "$b speaks on the session bus with no guard: privbus_start or privbus_only (tests/privbus.h)"; fi
done
# scripts that use the session's tools, or start a server: the guard, no session variables, or a bus of their own
for f in $(grep -rlE 'busctl --user|gdbus call --session|dbus-send --session|dbus-monitor --session|notify-send |lord-server(-test|-pkgtest)?"? --headless' tests --include='*.sh' --include='*.py'); do
    case $f in tests/privbus_test.sh|tests/run_suites.sh) continue ;; esac
    if grep -qE 'vm_only |privbus_start |/lib\.sh"|-u DBUS_SESSION_BUS_ADDRESS|(unset|pop\().*DBUS_SESSION_BUS_ADDRESS|env -i |dbus-run-session -- |'"'DBUS_SESSION_BUS_ADDRESS': 'unix:path='" "$f"; then ok "$f keeps to itself"
    else bad "$f may reach the running desktop: privbus.sh, or env -u DBUS_SESSION_BUS_ADDRESS with its own XDG_RUNTIME_DIR"; fi
done
echo "privbus-test: $N ok$([ $R = 0 ] || echo ', FAILED')"
exit $R
