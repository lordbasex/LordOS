#!/bin/sh
# termdup_e2e.sh — the Terminal's Duplicate Connection end to end with real OpenSSH, as the user, no root: a private sshd
# on a free high port with throwaway keys (nothing in ~/.ssh is read or changed), an ssh master as the shell integration
# makes one, and build/termdup-test reading it as lord-server does (term/termdup.c). The line it builds is then run:
# with BatchMode and no key it can only get in through the master. Then a duplicate of the duplicate, and an ssh with
# no master (the line signs in again: no -S).
#   sh tests/termdup_e2e.sh <build dir>
set -u
B=${1:?build dir}
case $B in /*) ;; *) B=$(pwd)/$B ;; esac
SSHD=/usr/sbin/sshd
for x in "$SSHD" /usr/bin/ssh /usr/bin/ssh-keygen; do
    [ -x "$x" ] || { echo "skipped: needs $x"; exit 0; }
done
# a short folder: a control socket's path (with ssh's temporary suffix) must fit in 108 bytes
T=$(mktemp -d /tmp/tdup.XXXXXX) || exit 1
SPID= MPID= CPID= NPID=
cleanup() {
    for p in $CPID $NPID $MPID $SPID; do kill "$p" 2>/dev/null; done
    sleep 0.2
    rm -rf "$T"
}
trap cleanup EXIT INT TERM
fail() { echo "termdup-e2e: FAIL $*"; exit 1; }
ssh-keygen -q -t ed25519 -N '' -f "$T/hostkey" >/dev/null
ssh-keygen -q -t ed25519 -N '' -f "$T/key" >/dev/null
cp "$T/key.pub" "$T/authorized_keys"
PORT=$(python3 -c 'import socket; s=socket.socket(); s.bind(("127.0.0.1",0)); print(s.getsockname()[1])')
cat > "$T/sshd_config" <<EOF
Port $PORT
ListenAddress 127.0.0.1
HostKey $T/hostkey
AuthorizedKeysFile $T/authorized_keys
PasswordAuthentication no
KbdInteractiveAuthentication no
UsePAM no
StrictModes no
PidFile $T/sshd.pid
EOF
"$SSHD" -D -f "$T/sshd_config" -E "$T/sshd.log" &
SPID=$!
D="$T/m"
mkdir -p -m 700 "$D"
for i in 1 2 3 4 5 6 7 8 9 10; do
    python3 -c "import socket,sys; socket.create_connection(('127.0.0.1',$PORT),1)" 2>/dev/null && break
    sleep 0.3
done
O="-F /dev/null -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR"
# the tab's ssh, as the shell integration's ssh() makes it: a master named after this shell's pid, in the foreground
# of the "tab" (this script stands for its login shell)
ssh $O -i "$T/key" -p "$PORT" -o BatchMode=yes -o ControlMaster=auto -o "ControlPath=$D/%C-$$" -o ControlPersist=no \
    -N -l "$(id -un)" 127.0.0.1 &
MPID=$!
for i in $(seq 1 30); do ls "$D/" 2>/dev/null | grep -q . && break; sleep 0.2; done
if ! ls "$D/" | grep -q .; then
    echo "skipped: the private sshd did not take the login (see its log)"; tail -5 "$T/sshd.log"; exit 0
fi

# 1. the master's tab: the line rides it
OUT=$("$B/termdup-test" find $$ "$MPID" "$D")
echo "$OUT" | head -1 | grep -qx 'mux=1' || fail "no master found: $OUT"
LINE=$(echo "$OUT" | sed -n 2p)
case $LINE in "ssh -S $D/"*" -o ControlMaster=no -p $PORT -l $(id -un) -- 127.0.0.1") ;; *) fail "line: $LINE" ;; esac
# run it (no key, no agent, BatchMode): only the master can let it in
GOT=$(SSH_AUTH_SOCK= ssh $O -o BatchMode=yes ${LINE#ssh } echo dup-ok 2>&1 </dev/null) || fail "the duplicate did not connect: $GOT"
[ "$GOT" = dup-ok ] || fail "the duplicate said: $GOT"

# 2. a duplicate of the duplicate: its ssh is a mux client given -S; the same socket again
SSH_AUTH_SOCK= ssh $O -o BatchMode=yes ${LINE#ssh } sleep 30 </dev/null >/dev/null 2>&1 &
CPID=$!
sleep 0.8
OUT2=$("$B/termdup-test" find $$ "$CPID" "$D")
[ "$(echo "$OUT2" | sed -n 2p)" = "$LINE" ] || fail "duplicate of a duplicate: $OUT2"

# 3. another shell's master is not this tab's: a tab whose shell is not an ancestor finds no master
OUT3=$("$B/termdup-test" find 1 "$MPID" "$D")
echo "$OUT3" | head -1 | grep -qx 'mux=0' || fail "another tab's master: $OUT3"

# 4. an ssh with no master: the line signs in again
ssh $O -i "$T/key" -p "$PORT" -o BatchMode=yes -l "$(id -un)" 127.0.0.1 sleep 30 </dev/null >/dev/null 2>&1 &
NPID=$!
sleep 0.8
OUT4=$("$B/termdup-test" find $$ "$NPID" "$D")
[ "$OUT4" = "$(printf 'mux=0\nssh -p %s -l %s -- 127.0.0.1' "$PORT" "$(id -un)")" ] || fail "no master: $OUT4"

# 5. the master gone: its tab's duplicate signs in again too (the dead socket is not offered)
kill "$CPID" "$MPID" 2>/dev/null
wait "$MPID" 2>/dev/null
MPID=
OUT5=$("$B/termdup-test" find $$ "$NPID" "$D")
echo "$OUT5" | head -1 | grep -qx 'mux=0' || fail "dead master: $OUT5"

# 6. not ssh at all
sleep 30 & SL=$!
OUT6=$("$B/termdup-test" find $$ "$SL" "$D")
kill "$SL" 2>/dev/null
[ "$OUT6" = none ] || fail "not ssh: $OUT6"
echo "termdup-e2e: ok"
