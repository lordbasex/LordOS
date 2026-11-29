#!/bin/sh
# pkagent_flow_test.sh: runs build/pkagent-flow-test against tests/pkagent_mock_polkit.py on a private bus of its own
# (a dbus-daemon with its own configuration and socket in a temporary folder), never the system's bus or polkit.
set -u
cd "$(dirname "$0")/.." || exit 1
command -v dbus-daemon >/dev/null 2>&1 || { echo "pkagent-flow-test: skipped: needs dbus-daemon"; exit 0; }
python3 -c 'from gi.repository import Gio' 2>/dev/null || { echo "pkagent-flow-test: skipped: needs python3-gi"; exit 0; }
dir=$(mktemp -d) || exit 1
cat > "$dir/bus.conf" <<CONF
<!DOCTYPE busconfig PUBLIC "-//freedesktop//DTD D-Bus Bus Configuration 1.0//EN"
 "http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd">
<busconfig>
  <type>session</type>
  <listen>unix:path=$dir/bus</listen>
  <auth>EXTERNAL</auth>
  <policy context="default">
    <allow send_destination="*" eavesdrop="false"/>
    <allow receive_sender="*"/>
    <allow own="*"/>
  </policy>
</busconfig>
CONF
dbus-daemon --config-file="$dir/bus.conf" --nofork --print-pid > "$dir/pid" 2>"$dir/bus.log" &
for i in 1 2 3 4 5 6 7 8 9 10; do [ -S "$dir/bus" ] && break; sleep 0.2; done
addr="unix:path=$dir/bus"
python3 -I tests/pkagent_mock_polkit.py "$addr" > "$dir/mock.out" 2>&1 &
mock=$!
for i in 1 2 3 4 5 6 7 8 9 10; do grep -q ready "$dir/mock.out" 2>/dev/null && break; sleep 0.2; done
mkdir -p "$dir/run" && chmod 700 "$dir/run"
DBUS_SYSTEM_BUS_ADDRESS="$addr" XDG_RUNTIME_DIR="$dir/run" ${PKTEST_WRAP:-} ./build/pkagent-flow-test
rc=$?
if [ $rc -ne 0 ]; then
    cat "$dir/mock.out" "$dir/bus.log"
    kill -0 "$(cat "$dir/pid")" 2>/dev/null || echo "pkagent-flow-test: the private bus had stopped"
    kill -0 "$mock" 2>/dev/null || echo "pkagent-flow-test: the stand-in for polkitd had stopped"
fi
kill "$mock" 2>/dev/null
kill "$(cat "$dir/pid")" 2>/dev/null
rm -rf "$dir"
exit $rc
