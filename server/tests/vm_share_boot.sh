#!/bin/sh
# Shared folders and the transfer folder in a real KVM guest (docs/VIRTUALIZATION.md 6.7, 6.7.1), on either architecture
# (the Pi's arm64 guests too): a machine with a read-only share, a writable share and its transfer folder, each its own
# virtiofsd. The guest (Debian 13 nocloud, a script in a systemd credential) mounts the three with `mount -t virtiofs`,
# reads a 64 MB file of this computer's back with its SHA-256, is refused a write in the read-only one, writes into the
# writable one and the transfer folder (seen here at once), and copies a 200 MB file out through the transfer folder
# (its time is printed). Then it runs the agent's own transfer folder script (src/vm/xferguest.h, from
# build/xferguest-test --print) for a person whose ~/LordOS still links to the old /mnt/LordOS (an older guest, #292):
# mounted again at /media/<person>/LordOS (the same tag twice), the old mount gone, the link moved, the person writes
# through it. Then: one virtiofsd per folder, QEMU holds no folder, the sandbox kept.
# The transfer folder is writable only for a machine the person allowed (#292, src/vm/xferwrite.h): the script writes the
# answer lord-server would ("write") into $HOME/.config/lordos/machines-transfer.json first, and checks the quarantine
# (src/vm/xferquar.h): a set-user-ID script and a desktop entry the guest made executable are here without any exec bit,
# and what the guest wrote carries the marks. Then a second start with the answer "read": the guest's write into the
# transfer folder is refused (read-only file system) and nothing lands here.
# A share must be inside the account's home (vm_share_allowed reads it from the password database), so the script runs only
# inside the Machines harness's namespaces, where that home is an empty scratch folder over the real one:
#   sh ../tools/vm/e2e/machines/ns-run.sh sh tests/vm_share_boot.sh BUILD_DIR DEBIAN_NOCLOUD_QCOW2
#   (from server/, a KVM host, as a normal user; not in make test)
set -u
BIN=$(cd "$1" && pwd) || exit 2
IMG=$2
[ -n "${MH_NS_DIR:-}" ] || { echo "skipped: run it through tools/vm/e2e/machines/ns-run.sh (it writes in the account's home)"; exit 0; }
H=$(getent passwd "$(id -u)" | cut -d: -f6)
[ -d "$H" ] && [ -z "$(ls -A "$H")" ] || { echo "the home folder isn't the harness's empty scratch one: not touching it"; exit 2; }
W=$MH_NS_DIR/share
LIB=$W/home/Machines
D=$LIB/share-test.lordvm
VM="$BIN/lord-vm"
mkdir -p "$LIB" "$H/RoShare" "$H/RwShare" || exit 2
export HOME="$W/home"
pass=0 fail=0
ok()  { pass=$((pass + 1)); echo "PASS  $1"; }
bad() { fail=$((fail + 1)); echo "FAIL  $1${2:+: $2}"; }
t()   { if eval "$2"; then ok "$1"; else bad "$1" "${3:-}"; fi; }
now() { date +%s; }
status_field() { "$VM" --status "$D" --json | sed -n "s/.*\"$1\":\"\{0,1\}\([^,\"]*\).*/\1/p"; }
wait_state() { end=$(( $(now) + $2 )); while [ "$(now)" -lt "$end" ]; do [ "$(status_field state)" = "$1" ] && return 0; sleep 0.5; done; return 1; }
wait_serial() { end=$(( $(now) + $2 )); while [ "$(now)" -lt "$end" ]; do grep -aq "$1" "$D/log/serial.log" 2>/dev/null && return 0; sleep 1; done; return 1; }
cleanup() { "$VM" --poweroff "$D" >/dev/null 2>&1; [ -n "${DEV_PID:-}" ] && kill "$DEV_PID" 2>/dev/null; sleep 1; chmod -R u+w "$W" 2>/dev/null; rm -rf "$W" "$H/RoShare" "$H/RwShare"; }
trap cleanup EXIT
trap 'exit 130' INT TERM
trap '' PIPE
[ -c /dev/kvm ] && [ -w /dev/kvm ] || { echo "skipped: needs KVM"; exit 0; }
command -v virtiofsd >/dev/null 2>&1 || [ -x /usr/libexec/virtiofsd ] || { echo "skipped: needs virtiofsd"; exit 0; }

head -c 64M /dev/urandom >"$H/RoShare/data.bin"
SUM=$(sha256sum "$H/RoShare/data.bin" | cut -d' ' -f1)
"$VM" --create "$D" --name share-test --import "$IMG" --vcpus 2 --memory 1024 >"$W/create.json" 2>&1
t "create" '[ -f "$D/machine.json" ]' "$(cat "$W/create.json")"
"$VM" --set "$D" --share "ro:roshare:$H/RoShare" --share "rw:rwshare:$H/RwShare" --transfer on >"$W/set.json" 2>&1
t "set: a read-only share, a writable share, the transfer folder" 'grep -q "\"transfer\":true" "$W/set.json" && [ "$(grep -o "\"tag\"" "$D/machine.json" | wc -l)" = 2 ]' "$(cat "$W/set.json")"

# the person's answer, as lord.vm.setTransferWrite writes it: this machine may write into its transfer folder
MID=$(sed -n 's/.*"id": *"\([0-9a-f-]\{36\}\)".*/\1/p' "$D/machine.json" | head -n1)
# keyed on the id and the machine's own folder: device, inode and the nonce lord-server writes into it
# (src/vm/xferwrite.h, XW_NONCE_FILE)
xw() { N=$(od -An -N32 -tx1 /dev/urandom | tr -d ' \n')
       (umask 077; printf '%s' "$N" >"$D/transfer-grant")
       mkdir -p -m 700 "$HOME/.config/lordos" && (umask 077; printf '{"version":3,"machines":[{"id":"%s","dir":"%s","dev":"%s","ino":"%s","nonce":"%s","state":"%s"}]}\n' \
         "$MID" "$(realpath "$D")" "$(stat -c %d "$D")" "$(stat -c %i "$D")" "$N" "$1" >"$HOME/.config/lordos/machines-transfer.json"); }
xw write
t "the answer: this machine may write into its transfer folder" '[ -n "$MID" ] && grep -q "\"id\":\"$MID\"" "$HOME/.config/lordos/machines-transfer.json"'
mark() { python3 -c 'import os,sys
try: print(os.getxattr(sys.argv[1],"user.lordos.quarantine").decode(), os.getxattr(sys.argv[1],"user.lordos.from").decode())
except OSError as e: print("none", e.errno)' "$1"; }

XB64=$("$BIN/xferguest-test" --print | base64 -w0) && [ -n "$XB64" ] || { echo "FAIL  needs $BIN/xferguest-test (make build/xferguest-test)"; exit 1; }
GUEST=$(cat <<EOF
sleep 3
for tg in roshare rwshare LordOS; do mkdir -p /mnt/\$tg
  if mount -t virtiofs \$tg /mnt/\$tg; then echo "<3>SH-MOUNT \$tg ok" >/dev/kmsg; else echo "<3>SH-MOUNT \$tg fail" >/dev/kmsg; fi; done
echo "<3>SH-SUM \$(sha256sum /mnt/roshare/data.bin | cut -d' ' -f1)" >/dev/kmsg
if (echo x >/mnt/roshare/new.txt) 2>/run/ro.err; then echo "<3>SH-ROWRITE allowed" >/dev/kmsg; else echo "<3>SH-ROWRITE refused \$(cat /run/ro.err | tr -d '\n' | cut -c1-80)" >/dev/kmsg; fi
echo "from-guest-rw" >/mnt/rwshare/guest.txt && echo "<3>SH-RWWRITE ok" >/dev/kmsg
if [ -e /mnt/roshare/phase2 ]; then
  if (echo x >/mnt/LordOS/p2.txt) 2>/run/p2.err; then echo "<3>SH-P2 allowed" >/dev/kmsg; else echo "<3>SH-P2 refused \$(tr -d '\n' </run/p2.err | cut -c1-80)" >/dev/kmsg; fi
  echo "<3>SH-DONE2" >/dev/kmsg; exit 0
fi
echo "from-guest-xfer" >/mnt/LordOS/guest.txt && echo "<3>SH-XFWRITE ok" >/dev/kmsg
printf '#!/bin/sh\necho hi\n' >/mnt/LordOS/run.sh && chmod 4755 /mnt/LordOS/run.sh && printf '[Desktop Entry]\nType=Application\nExec=sh\n' >/mnt/LordOS/x.desktop && chmod 755 /mnt/LordOS/x.desktop && echo "<3>SH-XFEXEC \$(stat -c %a /mnt/LordOS/run.sh)" >/dev/kmsg
head -c 200M /dev/urandom >/root/big.bin
s=\$(date +%s.%N); cp /root/big.bin /mnt/LordOS/big.bin; sync -f /mnt/LordOS/big.bin; e=\$(date +%s.%N)
echo "<3>SH-BIG \$(sha256sum /root/big.bin | cut -d" " -f1) \$(awk -v a=\$s -v b=\$e 'BEGIN{printf "%.2f", b - a}')" >/dev/kmsg
useradd -m -s /bin/sh xfperson && ln -s /mnt/LordOS /home/xfperson/LordOS && chown -h xfperson: /home/xfperson/LordOS
echo "$XB64" | base64 -d >/run/xfer.sh
xo=\$(sh -c "\$(cat /run/xfer.sh)" lordos-drop /media /mnt/LordOS 2>/run/xfer.err); xr=\$?
echo "<3>SH-XFSCRIPT \$xr \$xo \$(findmnt -rn -o FSTYPE,OPTIONS -M /media/xfperson/LordOS | cut -c1-60) \$(mountpoint -q /mnt/LordOS && echo old-mounted || echo old-gone) \$(readlink /home/xfperson/LordOS) \$(tr -d '\n' </run/xfer.err | cut -c1-80)" >/dev/kmsg
runuser -u xfperson -- sh -c 'echo from-person >"\$HOME/LordOS/person.txt"' && echo "<3>SH-XFPERSON ok" >/dev/kmsg
echo "<3>SH-DONE" >/dev/kmsg
EOF
)
# the script in pieces of its own credentials (lord-vm takes lines of up to 2 KB), joined in the guest
printf '%s\n' "$GUEST" | split -b 1200 - "$W/gpart."
UNIT=$(printf '[Unit]\nAfter=multi-user.target\n[Service]\nType=oneshot\nRemainAfterExit=yes\nExecStart=/bin/sh -c "cat /run/credentials/@system/shtest.* >/run/shtest.sh; exec /bin/bash /run/shtest.sh"\n')
DROP=$(printf '[Unit]\nWants=shtest.service\n')
PW="s-$(od -An -N6 -tx1 /dev/urandom | tr -d ' \n')"
umask 077
{ echo "firstboot.locale=C.UTF-8"; echo "firstboot.keymap=us"; echo "firstboot.timezone=UTC"
  echo "passwd.plaintext-password.root=$PW"
  for f in "$W"/gpart.*; do echo "binary:shtest.${f##*.}=$(base64 -w0 "$f")"; done
  echo "binary:systemd.extra-unit.shtest.service=$(printf '%s\n' "$UNIT" | base64 -w0)"
  echo "binary:systemd.unit-dropin.multi-user.target=$(printf '%s\n' "$DROP" | base64 -w0)"; } >"$W/creds"
umask 022
"$BIN/lordvm-dev" run "$D" --keep-running --credentials-file "$W/creds" </dev/null >"$W/dev.out" 2>"$W/dev.err" &
DEV_PID=$!
if wait_state running 90; then ok "start: running"; else bad "start" "$(tail -5 "$D/log/lord-vm.log" 2>/dev/null) $(tail -3 "$W/dev.err")"; exit 1; fi
LVPID=$(pgrep -f "lord-vm.*--run.*$D" | head -n1)
[ -n "$LVPID" ] || LVPID=$(pgrep -f "lord-vm.*$D" | head -n1)
XF=$(ls -d "$LIB/Transfer/share-test" 2>/dev/null)
if wait_serial "SH-DONE" 400; then
    grep -a "SH-" "$D/log/serial.log" | sed 's/^.*SH-/      SH-/' | tr -d '\r'
    t "the guest mounts the three folders (virtiofs)" '[ "$(grep -a "SH-MOUNT" "$D/log/serial.log" | grep -c " ok")" = 3 ]'
    t "the read-only share reads back with this computer's SHA-256" 'grep -aq "SH-SUM $SUM" "$D/log/serial.log"'
    t "a write in the read-only share is refused (read-only file system)" 'grep -a "SH-ROWRITE" "$D/log/serial.log" | grep -qi "refused.*read-only" && [ ! -e "$H/RoShare/new.txt" ]'
    t "a write in the writable share is here" '[ "$(cat "$H/RwShare/guest.txt" 2>/dev/null)" = "from-guest-rw" ]'
    t "the transfer folder is <library>/Transfer/<name>, 0700 parent" '[ -n "$XF" ] && [ "$(stat -c %a "$LIB/Transfer")" = 700 ]'
    t "what the guest saved in the transfer folder is here" '[ "$(cat "$XF/guest.txt" 2>/dev/null)" = "from-guest-xfer" ]'
    BIG=$(grep -a "SH-BIG" "$D/log/serial.log" | sed 's/.*SH-BIG //' | tr -d '\r')
    t "the 200 MB file out through the transfer folder is whole here" '[ "$(sha256sum "$XF/big.bin" 2>/dev/null | cut -d" " -f1)" = "$(echo "$BIG" | cut -d" " -f1)" ]' "$BIG"
    XS=$(grep -a "SH-XFSCRIPT" "$D/log/serial.log" | sed 's/.*SH-XFSCRIPT //' | tr -d '\r')
    t "the agent's script moves an older guest to /media/<person>/LordOS (nosuid,nodev; link moved)" 'echo "$XS" | grep -Eq "^0 mounted( [0-9]+:[0-9]+)* virtiofs .*nosuid.*nodev.* old-gone /media/xfperson/LordOS"' "$XS"
    t "the person writes through ~/LordOS, here at once" 'grep -aq "SH-XFPERSON ok" "$D/log/serial.log" && [ "$(cat "$XF/person.txt" 2>/dev/null)" = "from-person" ]'
    sleep 3
    t "lord-vm: writable by the person's answer, the quarantine child running" 'grep -q "transfer: the machine may write into it" "$D/log/lord-vm.log" && grep -q "transfer: quarantine child" "$D/log/lord-vm.log"'
    t "quarantine: the guest's set-user-ID script and desktop entry have no exec bit here (644)" '[ "$(stat -c %a "$XF/run.sh" 2>/dev/null)" = 644 ] && [ "$(stat -c %a "$XF/x.desktop" 2>/dev/null)" = 644 ]' "$(stat -c '%a %n' "$XF/run.sh" "$XF/x.desktop" 2>&1 | tr '\n' ' ') guest: $(grep -a SH-XFEXEC "$D/log/serial.log" | tr -d '\r' | sed 's/.*SH-//') log: $(grep "transfer" "$D/log/lord-vm.log" | tail -n 6)"
    t "quarantine: what the guest wrote is marked as share-test's" '[ "$(mark "$XF/run.sh")" = "1 share-test" ] && [ "$(mark "$XF/guest.txt")" = "1 share-test" ] && [ "$(mark "$XF/big.bin")" = "1 share-test" ] && [ "$(mark "$XF/person.txt")" = "1 share-test" ]' "$(mark "$XF/run.sh") / $(mark "$XF/big.bin")"
    t "the guest still reads what it wrote (the quarantine only takes exec bits)" '[ "$(cat "$XF/run.sh")" = "$(printf "#!/bin/sh\necho hi")" ]'
    echo "      200 MB out through the transfer folder: $(echo "$BIG" | cut -d' ' -f2) s"
else bad "guest report" "$(tail -5 "$D/log/serial.log")"; fi
NV=$(pgrep -c -f "virtiofsd .*--fd=3" -P "$LVPID" 2>/dev/null || echo 0)
NVA=$(pgrep -f "virtiofsd" | while read -r p; do grep -q "^PPid:[[:space:]]*$LVPID$" "/proc/$p/status" 2>/dev/null && echo "$p"; done | wc -l)
t "one virtiofsd per folder (3)" '[ "$NVA" -ge 3 ]' "found $NVA (by -P: $NV)"
QPID=$(status_field qemu_pid)
t "QEMU holds no shared folder (vhost-user sockets only)" '! ls -l "/proc/$QPID/fd" 2>/dev/null | grep -q "RoShare\|RwShare\|Transfer"'
"$VM" --status "$D" --json >"$W/status.json"
t "sandbox kept (Landlock, our seccomp allowlist, namespaces)" 'grep -q "\"landlock_fs\":1" "$W/status.json" && grep -q "\"seccomp_allowlist\":1" "$W/status.json" && grep -q "\"namespaces\":1" "$W/status.json"'
"$VM" --poweroff "$D" >/dev/null 2>&1
wait_state off 60 >/dev/null
kill "$DEV_PID" 2>/dev/null; wait "$DEV_PID" 2>/dev/null; DEV_PID=
t "no virtiofsd left once it's off" '! pgrep -f "virtiofsd.*share-test" >/dev/null'
t "no quarantine child left once it's off" 'grep -q "transfer: quarantine child" "$D/log/lord-vm.log" && ! pgrep -P "$LVPID" >/dev/null 2>&1'

# the second start: the person answered "Read Only" (as Configure → Sharing writes it): the guest can't write there
xw read
: >"$H/RoShare/phase2"
"$BIN/lordvm-dev" run "$D" --keep-running --credentials-file "$W/creds" </dev/null >"$W/dev2.out" 2>"$W/dev2.err" &
DEV_PID=$!
if wait_state running 90 && wait_serial "SH-DONE2" 300; then
    P2=$(grep -a "SH-P2" "$D/log/serial.log" | tail -n1 | sed 's/.*SH-P2 //' | tr -d '\r')
    t "read-only by the person's answer: the guest's write is refused (read-only file system)" 'echo "$P2" | grep -qi "refused.*read-only" && [ ! -e "$XF/p2.txt" ]' "$P2"
    t "lord-vm: read-only by the person's answer, no quarantine child" 'grep -q "transfer: read-only for the machine (the person.s answer)" "$D/log/lord-vm.log" && [ "$(grep -c "transfer: quarantine child" "$D/log/lord-vm.log")" = 0 ]'
else bad "second start (read-only)" "$(tail -5 "$D/log/lord-vm.log" 2>/dev/null) $(tail -3 "$D/log/serial.log" 2>/dev/null)"; fi
"$VM" --poweroff "$D" >/dev/null 2>&1
wait_state off 60 >/dev/null
kill "$DEV_PID" 2>/dev/null; wait "$DEV_PID" 2>/dev/null; DEV_PID=
echo "== $pass passed, $fail failed ($(uname -m))"
[ "$fail" = 0 ]
