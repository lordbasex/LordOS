# privbus.sh — the shell side of privbus.h ("." it, sh or bash): a test never reaches the desktop it is run on.
#
#   vm_only NAME      ends with exit 2 outside a virtual machine: for the end-to-end tests that need a real session (its
#                     bus, its PipeWire, its windows, its firewall.json). No variable turns it off.
#   privbus_start DIR starts a private session bus in DIR (no service files) and exports its address; $PRIVBUS_PID is its
#                     daemon, the caller ends it. Whatever address was given before is never opened.
vm_only() {
    # the processor's own flag (x86), or the firmware's device tree (arm64), as in privbus.h
    grep -qm1 '^flags.* hypervisor' /proc/cpuinfo 2>/dev/null && return 0
    [ -e /proc/device-tree/hypervisor ] && return 0
    echo "$1: stopped before doing anything: it uses the running session, so only in a virtual machine for tests" >&2
    exit 2
}
privbus_start() {
    unset DBUS_SESSION_BUS_ADDRESS DBUS_STARTER_ADDRESS DBUS_STARTER_BUS_TYPE
    cat >"$1/bus.conf" <<BUS
<busconfig><type>session</type><listen>unix:path=$1/bus</listen><auth>EXTERNAL</auth><policy context="default"><allow send_destination="*" eavesdrop="true"/><allow eavesdrop="true"/><allow own="*"/></policy></busconfig>
BUS
    dbus-daemon --config-file="$1/bus.conf" --nofork --nopidfile >"$1/bus.log" 2>&1 &
    PRIVBUS_PID=$!
    DBUS_SESSION_BUS_ADDRESS="unix:path=$1/bus"
    export DBUS_SESSION_BUS_ADDRESS
    for _ in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 27 28 29 30; do [ -S "$1/bus" ] && return 0; sleep 0.1; done
    echo "stopped before doing anything: its own bus didn't start (needs dbus-daemon)" >&2
    exit 2
}
