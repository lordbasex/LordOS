#!/bin/bash
# A snapshot of a running machine that QEMU hangs over (docs/VIRTUALIZATION.md 6.2, "When QEMU hangs"), end to end with the
# real QEMU/KVM and the test build of lord-vm (short limits, LORDVM_TEST_SNAP): taking, going back and deleting with QEMU
# frozen (SIGSTOP) end by themselves with exit 5, the machine runs again if it ran and stays off if it was paused, and its
# disk and its earlier snapshots hash the same as before; a job QEMU never begins ends with exit 6 and the same QEMU goes
# on; a save that goes on slower than the limit isn't cut, nor one that waits for this computer's disk; and a round of
# taking and going back while the firmware writes its variables, which hung about 1 time in 40 before (SNAP_CYCLES).
# Headless, isolated network, a private HOME under VM_TEST_DIR (/var/tmp). Run from server/.
set -u
cd "$(dirname "$0")/.." || exit 1
LV=$PWD/build/lord-vm-testpaths
[ -x "$LV" ] || make -s build/lord-vm-testpaths >/dev/null 2>&1
[ -x "$LV" ] || { echo "skipped: needs build/lord-vm-testpaths"; exit 77; }
[ -r /dev/kvm ] && [ -w /dev/kvm ] && command -v qemu-system-x86_64 >/dev/null && command -v qemu-img >/dev/null && command -v qemu-io >/dev/null &&
    command -v python3 >/dev/null && [ -f /usr/share/OVMF/OVMF_CODE_4M.fd ] ||
    { echo "skipped: needs KVM, QEMU (qemu-img, qemu-io), OVMF and python3"; exit 77; }
T=$(mktemp -d "${VM_TEST_DIR:-/var/tmp}/lordos-vmsnaphang-test.XXXXXX") || exit 1
export HOME=$T/home XDG_RUNTIME_DIR=/run/user/$(id -u)/lordos-vmsnaphang.$$
[ -d "/run/user/$(id -u)" ] || XDG_RUNTIME_DIR=$T/run
mkdir -p "$HOME" "$T/lib"; mkdir -m 700 "$XDG_RUNTIME_DIR" || exit 1
M=$T/lib/s.lordvm
# QEMU may be frozen when the test stops half-way: it goes on first, so it can end
cleanup() { q=$(qpid); [ -n "$q" ] && kill -CONT "$q" 2>/dev/null; "$LV" --poweroff "$M" >/dev/null 2>&1; sleep 1; rm -r "${T:?}" 2>/dev/null; [ "$XDG_RUNTIME_DIR" = "$T/run" ] || rm -r "${XDG_RUNTIME_DIR:?}" 2>/dev/null; }
trap cleanup EXIT
export LORDVM_TEST_SNAP_IDLE=4000 LORDVM_TEST_SNAP_STUCK=15000 LORDVM_TEST_NOFLUSH=1
FAILS=0 PASSES=0
ok() { echo "ok: $*"; PASSES=$((PASSES + 1)); }
bad() { echo "FAIL: $*"; FAILS=$((FAILS + 1)); }
t() { if eval "$2"; then ok "$1"; else bad "$1${3:+: $3}"; fi; }
status() { "$LV" --status "$M" --json 2>/dev/null; }
field() { status | python3 -I -c 'import json,sys; print(json.load(sys.stdin).get(sys.argv[1], ""))' "$1" 2>/dev/null; }
qpid() { q=$(field qemu_pid); [ "$(field live)" = True ] && [ "${q:-0}" -gt 1 ] && [ "$(cat "/proc/$q/comm" 2>/dev/null)" = qemu-system-x86 ] && echo "$q"; }
wait_state() { for _ in $(seq 1 150); do [ "$(field state)" = "$1" ] && [ "$(field live)" = "$2" ] && return 0; sleep 0.2; done; return 1; }
off() { "$LV" --poweroff "$M" >/dev/null 2>&1; wait_state stopped False; sleep 0.3; }
listed() { "$LV" --snapshot "$M" list | grep -q "\"tag\":\"$1\""; }
# the disk's data now, and as each snapshot has it (machine off)
SYS=$M/disks/system.qcow2
hash_now() { qemu-img convert -f qcow2 -O raw "$SYS" "$T/x.raw" && sha256sum <"$T/x.raw"; rm -f "$T/x.raw"; }
hash_snap() { qemu-img convert -f qcow2 -O raw -l "snapshot.name=$1" "$SYS" "$T/x.raw" && sha256sum <"$T/x.raw"; rm -f "$T/x.raw"; }
whole() { # what
    off
    t "$1: the disk's data is the same" '[ "$(hash_now)" = "$H0" ]'
    t "$1: the earlier snapshots' data is the same" '[ "$(hash_snap s1)" = "$H1" ] && [ "$(hash_snap sbase)" = "$H0" ]'
    t "$1: the disks pass qemu-img check" 'qemu-img check -q "$SYS" && qemu-img check -q "$M/disks/nvram.qcow2"'
    t "$1: no operation is left half-way" '[ ! -e "$M/operation.json" ]' "$(cat "$M/operation.json" 2>/dev/null)"
}
start() { "$LV" --start "$M" --detach >/dev/null 2>&1; wait_state running True || bad "the machine didn't start: $(tail -3 "$M/log/lord-vm.log")"; }

"$LV" --create "$M" --name Snaps --vcpus 2 --memory 512 --disk 1 --display none --network isolated >/dev/null || { bad create; exit 1; }
qemu-io -f qcow2 "$SYS" -c "write -P 0x41 0 40M" -c "write -P 0x42 700M 8M" >/dev/null || bad "write the first data"
"$LV" --snapshot "$M" take "Earlier" s1 >/dev/null || bad "take s1"
H1=$(hash_now)
qemu-io -f qcow2 "$SYS" -c "write -P 0x43 20M 40M" -c "write -P 0x44 900M 8M" >/dev/null || bad "write the second data"
H0=$(hash_now)
t "the snapshot's data and today's differ" '[ -n "$H0" ] && [ "$H0" != "$H1" ]'
start; sleep 2
"$LV" --snapshot "$M" take "Base" sbase >/dev/null 2>"$T/e" || bad "take sbase: $(cat "$T/e")"
t "the machine goes on after a snapshot" 'wait_state running True'
"$LV" --snapshot "$M" revert sbase >/dev/null 2>"$T/e" || bad "revert sbase: $(cat "$T/e")"
t "the machine goes on after going back" 'wait_state running True'
"$LV" --pause "$M" >/dev/null 2>&1; wait_state paused True || bad "pause"
"$LV" --snapshot "$M" take "While paused" spaused >/dev/null 2>"$T/e" || bad "take spaused: $(cat "$T/e")"
t "a machine the person paused stays paused after a snapshot" 'sleep 0.5; [ "$(field state)" = paused ]'
"$LV" --snapshot "$M" revert spaused >/dev/null 2>"$T/e" || bad "revert spaused: $(cat "$T/e")"
t "and after going back" 'sleep 0.5; [ "$(field state)" = paused ]'
"$LV" --resume "$M" >/dev/null 2>&1; wait_state running True || bad "resume"
"$LV" --snapshot "$M" delete spaused >/dev/null 2>"$T/e" || bad "delete spaused: $(cat "$T/e")"
t "it runs after a deletion" 'wait_state running True'

# ---- slower than the limit, but it goes on: not cut
Q=$(qpid)
( for _ in 1 2 3 4 5; do kill -STOP "$Q"; sleep 5; kill -CONT "$Q"; sleep 0.1; done ) & P=$!
sleep 0.3
"$LV" --snapshot "$M" take "Slow" sslow >/dev/null 2>"$T/e"; rc=$?
wait $P
t "a save that goes on slower than the limit is finished, not cut" '[ $rc = 0 ] && [ "$(qpid)" = "$Q" ]' "$rc $(cat "$T/e")"
"$LV" --snapshot "$M" delete sslow >/dev/null 2>&1

# ---- QEMU frozen while taking
hang() { # exit code wanted, then the --snapshot arguments; QEMU frozen first
    want=$1; shift
    Q=$(qpid); kill -STOP "$Q"; a=$(date +%s)
    timeout 200 "$LV" --snapshot "$M" "$@" >/dev/null 2>"$T/e"; rc=$?
    took=$(($(date +%s) - a)); why=$(grep "^lord-vm:" "$T/e" | head -1)
    t "$1 with QEMU frozen: ends by itself, exit $want (${took} s: $why)" '[ $rc = $want ] && [ -n "$why" ]' "$rc $(cat "$T/e")"
}
hang 5 take "Hung" shung
t "it said it was at it meanwhile" 'grep -Eq "^progress (still|disk) " "$T/e"' "$(cat "$T/e")"
t "the machine runs again, in a new QEMU" 'wait_state running True && [ "$(qpid)" != "$Q" ]'
t "the snapshot that wasn't taken isn't listed" '! listed shung'
whole "take"
t "nothing of it is left on the disk" '! qemu-img snapshot -l "$SYS" | grep -q shung'

# ---- QEMU frozen with the snapshot half-written (as soon as it says it stopped the machine; one that ended first is tried again)
start; sleep 1
for n in 1 2 3 4 5 6 7 8; do
    Q=$(qpid); L=$(wc -l <"$M/log/lord-vm.log")
    ( for _ in $(seq 1 2000); do tail -n +$((L + 1)) "$M/log/lord-vm.log" | grep -q "state paused" && break; sleep 0.005; done; kill -STOP "$Q" ) & P=$!
    timeout 200 "$LV" --snapshot "$M" take "Half $n" shalf$n >/dev/null 2>"$T/e"; rc=$?
    wait $P; kill -CONT "$Q" 2>/dev/null
    [ $rc = 0 ] || break
    "$LV" --snapshot "$M" delete shalf$n >/dev/null 2>&1; sleep 0.3
done
t "taking, frozen half-way (try $n): exit 5, and the machine runs again" '[ $rc = 5 ] && wait_state running True && ! listed shalf$n' "$rc $(cat "$T/e")"
whole "take, half-way"
t "nothing of the half-made one is left on the disk" '! qemu-img snapshot -l "$SYS" | grep -q shalf'

# ---- while going back: the machine ends up in the snapshot, memory too
start; sleep 1
hang 5 revert sbase
t "the machine runs again, from the snapshot with its memory" 'wait_state running True && [ "$(qpid)" != "$Q" ] && grep -q "snapshot: revert sbase done" <(tail -20 "$M/log/lord-vm.log")' "$(tail -5 "$M/log/lord-vm.log")"
whole "revert"

# ---- while deleting
start; sleep 1
"$LV" --snapshot "$M" take "To delete" sdel >/dev/null 2>&1 || bad "take sdel"
hang 5 delete sdel
t "the machine runs again after the deletion" 'wait_state running True'
t "the deleted snapshot isn't listed" '! listed sdel'
whole "delete"
t "nothing of the deleted one is left on the disk" '! qemu-img snapshot -l "$SYS" | grep -q sdel'

# ---- a paused machine stays off (its memory can't be kept), and the disk is whole
start; "$LV" --pause "$M" >/dev/null 2>&1; wait_state paused True
hang 5 take "Hung paused" shung2
t "a machine that was paused isn't started" 'sleep 2; [ "$(field live)" = False ]'
start       # its next start clears what was half-made
whole "take, paused"

# ---- this computer's disk doesn't answer for 15 s: waited for past the limit, and said
off; export LORDVM_TEST_SNAP=slowdisk; start; sleep 1
hang 5 take "Slow disk" sdisk
t "the wait for the disk is said, and outlives the limit" '[ $took -ge 30 ] && grep -q "^progress disk " "$T/e"' "$took s: $(cat "$T/e")"
wait_state running True

# ---- QEMU takes the job and never begins it: the same QEMU goes on
off; export LORDVM_TEST_SNAP=nojob; start; sleep 1; Q=$(qpid)
timeout 60 "$LV" --snapshot "$M" take "Never" snever >/dev/null 2>"$T/e"; rc=$?
t "a job never begun: exit 6" '[ $rc = 6 ]' "$rc $(cat "$T/e")"
t "the same QEMU goes on, running" 'wait_state running True && [ "$(qpid)" = "$Q" ] && ! listed snever'
timeout 60 "$LV" --snapshot "$M" take "Never" snever2 >/dev/null 2>"$T/e"; rc=$?
t "no other one in this QEMU" '[ $rc = 6 ] && grep -q "shut the machine down" "$T/e"' "$rc $(cat "$T/e")"
unset LORDVM_TEST_SNAP
whole "never begun"

# ---- taking and going back while the firmware writes its variables (the hang's own conditions)
N=${SNAP_CYCLES:-30}; start; sleep 2; hung=0
"$LV" --snapshot "$M" take "Boot" sboot >/dev/null 2>&1 || bad "take sboot"
for i in $(seq "$N"); do
    sleep "0.$((RANDOM % 30 + 10))"
    if [ $((i % 2)) = 0 ]; then timeout 120 "$LV" --snapshot "$M" take "C $i" "sc$i" >/dev/null 2>"$T/e"; rc=$?; "$LV" --snapshot "$M" delete "sc$i" >/dev/null 2>&1
    else timeout 120 "$LV" --snapshot "$M" revert sboot >/dev/null 2>"$T/e"; rc=$?; fi
    [ $rc = 0 ] || { hung=$((hung + 1)); echo "   cycle $i: $rc $(cat "$T/e")"; }
done
# with nothing between them, as "take a snapshot of now first" does: each comes before QEMU says the machine goes on
for i in $(seq 1 10); do
    "$LV" --snapshot "$M" take "B $i" "sb$i" >/dev/null 2>"$T/e" && "$LV" --snapshot "$M" revert "sb$i" >/dev/null 2>"$T/e" && "$LV" --snapshot "$M" delete "sb$i" >/dev/null 2>"$T/e" || { hung=$((hung + 1)); echo "   back to back $i: $(cat "$T/e")"; }
done
t "one right after another: the machine goes on after the last" 'wait_state running True'
t "$N rounds of taking and going back while it boots: none hung" '[ $hung = 0 ]'
off
t "the disk's data is the same after them" '[ "$(hash_now)" = "$H0" ]'
echo "== $PASSES passed, $FAILS failed"
[ "$FAILS" = 0 ]
