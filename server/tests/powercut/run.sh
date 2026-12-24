#!/bin/sh
# run.sh — real power cuts, for a person who isn't a programmer (docs/ENCRYPTED-DISKS.md 18.5): a safe grows, or is cut as it closes, the power goes, and every file
# that had been saved is checked. Its words are in es.txt and en.txt. mkkit.sh puts it in one folder with the programs it needs.
#
#   sudo ./run.sh                      asks what to do, and goes on by itself after each restart
#   sudo ./run.sh usb DISK             a USB disk or stick, pulled out while it works. IT IS ERASED: three partitions, ext4, exFAT and FAT32
#   sudo ./run.sh computer             this computer, unplugged while it works: a folder of its own on its disk, nothing is erased
#   sudo ./run.sh status | stop        how many are done | everything of it goes from this computer
#
# What it never does: write to a disk that wasn't chosen by its name and size and typed again; take the system's disk, one that isn't USB, or one in use; touch the safes of the people of
# this computer: it has a user of its own (lordos-cuts), and only that user's safe, in the chosen place, is opened. A round that finds a file missing stops everything and keeps it as it is.
# For the tests: CUTS_AUTO=1 answers by itself, CUTS_ROUNDS=n, CUTS_HOME another folder.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
D=${CUTS_HOME:-/var/lib/lordos-cuts} U=lordos-cuts WANT=${CUTS_ROUNDS:-20}
P='cuts and nothing else 1'
case ${CUTS_LANG:-${LANG:-}} in es*) T=$HERE/es.txt ;; *) T=$HERE/en.txt ;; esac
[ -r "$T" ] || T=$HERE/en.txt
# say KEY [VALUE...]: a sentence of es.txt, %1 %2 %3 replaced
say() {
    k=$1; shift
    l=$(sed -n "s/^$k = //p" "$T" | head -1); [ -n "$l" ] || l=$k
    i=1; for v in "$@"; do l=$(printf '%s' "$l" | awk -v n="%$i" -v v="$v" '{ o = ""; while ((p = index($0, n)) > 0) { o = o substr($0, 1, p - 1) v; $0 = substr($0, p + length(n)) } print o $0 }'); i=$((i + 1)); done
    printf '%s\n' "$l"
}
big() { echo; echo "================================================================"; say "$@"; echo "================================================================"; echo; }
stop_() { say "$@"; exit 1; }
put() { printf '%s\n' "$2" > "$D/$1.new" && sync "$D/$1.new" && mv "$D/$1.new" "$D/$1" && sync "$D"; }
get() { cat "$D/$1" 2>/dev/null || echo "${2:-}"; }
e() { "$D/bin/safe-e2e" "$@" 2>>"$D/log"; }
ours() { dmsetup info -c --noheadings -o uuid 2>/dev/null | grep -c "^LORDSAFE-$(id -u $U)-"; }

[ "$(id -u)" = 0 ] || stop_ needs_root

# ---- which disk ----
# the disks the system is on: never offered, and refused if named
system_disks() {
    for m in / /boot /boot/efi /home /usr /var; do findmnt -no SOURCE --target $m 2>/dev/null; done | sed 's/\[.*//' | sort -u | while read -r s; do lsblk -nrso NAME,TYPE "$s" 2>/dev/null | awk '$2 == "disk" {print $1}'; done
    awk 'NR > 1 {print $1}' /proc/swaps | while read -r s; do lsblk -nrso NAME,TYPE "$s" 2>/dev/null | awk '$2 == "disk" {print $1}'; done
}
# why DISK can't be used, or nothing
refused() {
    case $1 in *[!a-z0-9]* | '') echo not_a_disk; return ;; esac
    [ "$(lsblk -dnro TYPE "/dev/$1" 2>/dev/null)" = disk ] || { echo not_a_disk; return; }
    system_disks | grep -qx "$1" && { echo is_system; return; }
    [ "$(lsblk -dnro TRAN "/dev/$1")" = usb ] || { echo not_usb; return; }
    [ "$(lsblk -dnbro SIZE "/dev/$1")" -ge 15000000000 ] || { echo too_small; return; }
    [ "$(cat "/sys/block/$1/ro")" = 0 ] || { echo read_only; return; }
    lsblk -nro MOUNTPOINT "/dev/$1" | grep -q . && echo in_use
}
describe() { lsblk -dnro SIZE,VENDOR,MODEL "/dev/$1" | sed 's/\\x20/ /g; s/  */ /g'; }
choose() {
    say disks_found; n=0
    for x in $(lsblk -dnro NAME,TYPE | awk '$2 == "disk" {print $1}'); do
        w=$(refused "$x"); [ -z "$w" ] || [ "$w" = in_use ] || continue
        n=$((n + 1)); echo "   $x   $(describe "$x")$([ -z "$w" ] || echo "   ($(say in_use_short))")"
    done
    [ $n -gt 0 ] || stop_ no_disk
    say type_name; read -r DISK || exit 1
}
allowed() {
    w=$(refused "$DISK"); [ -z "$w" ] || stop_ "$w" "$DISK"
    big will_erase "$DISK" "$(describe "$DISK")"
    if [ -z "${CUTS_AUTO:-}" ]; then say type_erase "$DISK"; read -r a || exit 1; [ "$a" = "$DISK" ] || stop_ nothing_done; fi
}
prepare_usb() {
    # looked at again: what was typed is what is erased
    w=$(refused "$DISK"); [ -z "$w" ] || stop_ "$w" "$DISK"
    say preparing
    printf 'label: gpt\n,4700MiB\n,4700MiB\n,4000MiB\n' | sfdisk -q --wipe always --wipe-partitions always "/dev/$DISK" >/dev/null 2>&1 || stop_ cant_prepare
    udevadm settle; sleep 1
    p=$DISK; case $DISK in *[0-9]) p=${DISK}p ;; esac
    { mkfs.ext4 -q -F -L CUTEXT4 "/dev/${p}1" && mkfs.exfat -L CUTEXFAT "/dev/${p}2" && mkfs.vfat -F 32 -n CUTFAT32 "/dev/${p}3"; } >/dev/null 2>&1 || stop_ cant_prepare
    sync; udevadm settle
    for k in ext4 exfat vfat; do put "uuid.$k" "$(blkid -s UUID -o value "/dev/${p}$(case $k in ext4) echo 1 ;; exfat) echo 2 ;; *) echo 3 ;; esac)")"; done
}
setup() {
    for c in dmsetup lsblk findmnt sfdisk sha256sum; do command -v $c >/dev/null || stop_ missing_program "$c"; done
    mkdir -p "$D/bin" "$D/keep"; chmod 755 "$D" "$D/bin"
    [ "$HERE" = "$D/bin" ] || cp "$HERE/run.sh" "$HERE/es.txt" "$HERE/en.txt" "$HERE/safe-e2e" "$HERE/lord-vault" "$D/bin/"
    chown root: "$D/bin/"*; chmod 755 "$D/bin/"*
    id $U >/dev/null 2>&1 || useradd --system --create-home --home-dir "$D/home" --shell /bin/sh $U || stop_ cant_prepare
    mkdir -p /run/lordos
}

# ---- the place: where the safe is, in this round ----
KINDS=
mount_it() { # KIND: 0 it is there
    [ "$(get way)" = computer ] && { W=$D/home; return 0; }
    # where Files mounts that person's disks: a safe isn't made anywhere else
    W=/media/$U/stick; mkdir -p "$W"; chown "root:$(id -gn $U)" "/media/$U"; chmod 750 "/media/$U"
    dev=$(blkid -c /dev/null -U "$(get "uuid.$1")" 2>/dev/null) || return 1
    [ -n "$dev" ] || return 1
    o=nosuid,nodev; [ "$1" = ext4 ] || o=$o,uid=$(id -u $U),gid=$(id -g $U),umask=077
    # what was pulled out may need its own repair before it mounts, as it would in Files
    mount -o "$o" "$dev" "$W" 2>/dev/null || { case $1 in exfat) fsck.exfat -y "$dev" ;; vfat) fsck.vfat -a "$dev" ;; *) e2fsck -p "$dev" ;; esac >>"$D/log" 2>&1; mount -o "$o" "$dev" "$W" || return 1; }
    [ "$1" = ext4 ] && chown $U: "$W"
    return 0
}
unmount_it() { [ "$(get way)" = computer ] || umount "/media/$U/stick" 2>/dev/null || umount -l "/media/$U/stick" 2>/dev/null; }

# ---- the check ----
# every file that was said to be saved is there, whole; and nothing of the safe is left open after
check_() { # KIND
    S=$W/Cuts.safe M=/media/$U/Cuts
    o=$(e $U "open|$S|password|$P" die)
    case $o in *'"mount"'*) ;; *) put why "it doesn't open: $(echo "$o" | tail -2 | head -1)"; return 1 ;; esac
    bad=0 n=0
    while read -r h f; do
        [ -n "$f" ] || continue                                       # the last line may have been cut in the middle
        n=$((n + 1)); [ "$(sha256sum < "$M/$f" 2>/dev/null | cut -c1-64)" = "$h" ] || { bad=$((bad + 1)); echo "missing or damaged: $f" >> "$D/log"; }
    done < "$D/saved.$1"
    e $U "wait|200" "close|$S" >/dev/null
    put last "$n"
    [ $bad = 0 ] || { put why "$bad of $n files"; return 1; }
}

# ---- the work, until the power goes ----
save_one() { # KIND NAME KILOBYTES: written, on its disk, and only then in the list
    head -c "$(($3 * 1024))" /dev/urandom > "$D/one" && h=$(sha256sum < "$D/one" | cut -c1-64) || return 1
    su $U -s /bin/sh -c "cat > '$M/$2'" < "$D/one" 2>/dev/null && sync "$M/$2" 2>/dev/null && sync "$M" 2>/dev/null || return 1
    echo "$h $2" >> "$D/saved.$1" && sync "$D/saved.$1"
}
work() { # KIND WHAT
    S=$W/Cuts.safe M=/media/$U/Cuts r=$(get round 0)
    top=$((9 * 1073741824)); [ "$1" = vfat ] && top=3221225472
    [ "$1" = exfat ] && top=4294967296; [ "$(get way)" = usb ] && [ "$1" = ext4 ] && top=4294967296
    if [ ! -e "$S" ] || [ ! -s "$D/saved.$1" ]; then
        [ -e "$S" ] && unlink "$S"; : > "$D/saved.$1"
        e $U "create|$S|$top|$P" "wait|300" "close|$S" | sed -n 's/.*"recovery":"\([^"]*\)".*/\1/p' > "$D/recovery.$1"; sync "$D/recovery.$1"
        # (the stick may have been pulled out already)
        [ -s "$S" ] || { gone "$1" && return; stop_ cant_prepare; }
    fi
    put phase starting; i=0
    if [ "$2" = grow ]; then
        "$D/bin/safe-e2e" $U "open|$S|password|$P" "wait|3600000" >/dev/null 2>>"$D/log" & SP=$!
        t=0; while ! mountpoint -q "$M" && [ $t -lt 200 ]; do sleep 0.1; t=$((t + 1)); done; sleep 1
        put phase grow
        # small ones that are checked, and in between room taken and given back, so that it grows without stopping
        while save_one "$1" "r$r-$i" $((40 + i % 7 * 90)); do
            su $U -s /bin/sh -c "head -c 150000000 /dev/zero > '$M/fill$i'" 2>/dev/null || break
            i=$((i + 1)); [ $((i % 6)) = 0 ] && su $U -s /bin/sh -c "rm -f '$M'/fill*" 2>/dev/null
            [ -n "${CUTS_LIMIT:-}" ] && [ $i -ge "$CUTS_LIMIT" ] && break
        done
        kill -9 $SP 2>/dev/null; wait $SP 2>/dev/null
    else
        # (by its recovery key, which is quicker than a password: more of the time is the cut's)
        # opened, a little saved, room taken and given back, and closed: the cut is at the closing. phase says when it is in it
        while :; do
            o=$(e $U "open|$S|recovery|$(cat "$D/recovery.$1")" "wait|150" die); case $o in *'"mount"'*) ;; *) break ;; esac
            save_one "$1" "r$r-$i" 60 || break
            put phase cut
            o=$(e $U "wait|20" "close|$S" die); case $o in *done*) ;; *) break ;; esac
            put phase between; i=$((i + 1))
            [ -n "${CUTS_LIMIT:-}" ] && [ $i -ge "$CUTS_LIMIT" ] && break
        done
    fi
}

# ---- rounds ----
kinds() { [ "$(get way)" = computer ] && echo ext4 || echo "ext4 exfat vfat"; }
nice_kind() { case $1 in vfat) echo FAT32 ;; exfat) echo exFAT ;; *) echo ext4 ;; esac; }
next() { for k in $(kinds); do for w in grow cut; do [ "$(get "ok.$k.$w" 0)" -lt "$WANT" ] && { echo "$k $w"; return; }; done; done; }
status() { for k in $(kinds); do echo "   $(nice_kind "$k"): $(say count_grow "$(get "ok.$k.grow" 0)" "$WANT"), $(say count_cut "$(get "ok.$k.cut" 0)" "$WANT")"; done; }
finish_round() { # after the power came back
    set -- $(get doing); [ $# = 2 ] || return 0
    say checking
    if [ "$(ours)" != 0 ]; then "$D/bin/safe-e2e" end $U certain >>"$D/log" 2>&1; fi
    mount_it "$1" || return 2
    ph=$(get phase)
    if check_ "$1"; then
        # one that didn't fall in the moment that is tried is whole too, and isn't counted
        if [ "$ph" = "$2" ]; then put "ok.$1.$2" $(($(get "ok.$1.$2" 0) + 1)); big round_good "$(get last)"; else big round_early; fi
    else
        put broken "$1 $2: $(get why)"; cp "$D/saved.$1" "$D/keep/"
        big round_bad "$(get why)" "$D"; unmount_it; exit 1
    fi
    unmount_it; put doing ""; rm -f "$D/doing"; put round $(($(get round 0) + 1)); status
}
gone() { # KIND: the disk isn't there any more
    [ "$(get way)" = usb ] && ! blkid -c /dev/null -U "$(get "uuid.$1")" >/dev/null 2>&1; }
loop() {
    [ -e "$D/broken" ] && { big round_bad "$(get broken)" "$D"; exit 1; }
    while :; do
        while finish_round; [ $? = 2 ]; do say plug_back; sleep 3; done
        set -- $(next); [ $# = 2 ] || { big all_done "$WANT"; status; touch "$D/finished"; systemctl disable lordos-cuts.service >/dev/null 2>&1; exit 0; }
        until mount_it "$1"; do say plug_back; sleep 3; done
        put phase starting; put doing "$1 $2"
        if [ "$(get way)" = usb ]; then big pull_usb "$(nice_kind "$1")"; else big pull_plug; fi
        work "$1" "$2"
        # only here when the disk went (or, in a computer that is to be unplugged, when something is wrong)
        if [ "$(get way)" = usb ] && gone "$1"; then
            "$D/bin/safe-e2e" end $U certain >>"$D/log" 2>&1; umount -l "/media/$U/stick" 2>/dev/null
            big pulled
            while gone "$1"; do sleep 1; done; sleep 2
        else
            [ -n "${CUTS_LIMIT:-}" ] || say work_ended
            e $U "wait|100" "close|$W/Cuts.safe" >/dev/null; unmount_it; put phase none
            sleep 2
        fi
    done
}
# what goes on after a restart: on a screen of its own
service() {
    cat > /etc/systemd/system/lordos-cuts.service <<X
[Unit]
Description=LordOS: real power cuts of a safe (server/tests/powercut)
After=multi-user.target
[Service]
Environment=CUTS_LANG=${CUTS_LANG:-${LANG:-}} CUTS_ROUNDS=$WANT CUTS_HOME=$D
ExecStartPre=-/usr/bin/chvt 9
ExecStart=/bin/sh $D/bin/run.sh go-on
StandardInput=tty
StandardOutput=tty
TTYPath=/dev/tty9
[Install]
WantedBy=multi-user.target
X
    systemctl daemon-reload; systemctl enable -q lordos-cuts.service
}
remove() {
    systemctl disable -q --now lordos-cuts.service 2>/dev/null; rm -f /etc/systemd/system/lordos-cuts.service; systemctl daemon-reload 2>/dev/null
    [ "$(ours 2>/dev/null)" = 0 ] || "$D/bin/safe-e2e" end $U certain >/dev/null 2>&1
    umount "/media/$U/stick" 2>/dev/null
    mountpoint -q "/media/$U/stick" && stop_ in_use "/media/$U/stick"
    rmdir "/media/$U/stick" "/media/$U" 2>/dev/null
    userdel $U 2>/dev/null
    case $D in /var/lib/lordos-cuts | /var/tmp/*) [ -d "$D" ] && find "$D" -xdev -delete ;; esac
    say removed
}

case ${1:-} in
status) [ -d "$D" ] || stop_ not_started; status; [ -e "$D/broken" ] && say round_bad "$(get broken)" "$D"; exit 0 ;;
stop) remove; exit 0 ;;
go-on) mkdir -p /run/lordos; loop ;;
esac
if [ -e "$D/way" ] && [ ! -e "$D/finished" ]; then say goes_on; mkdir -p /run/lordos; loop; fi
WAY=${1:-}; DISK=${2:-}
if [ -z "$WAY" ]; then big hello; say choose_way; say choose_1; say choose_2; read -r a || exit 1; case $a in 1) WAY=usb ;; 2) WAY=computer ;; *) stop_ nothing_done ;; esac; fi
[ -e "$D/finished" ] && remove >/dev/null
case $WAY in
usb) [ -n "$DISK" ] || choose; allowed; setup; prepare_usb; put way usb ;;
computer) big computer_first; if [ -z "${CUTS_AUTO:-}" ]; then say type_ready; read -r a || exit 1; [ "$a" = "$(say ready_word)" ] || stop_ nothing_done; fi; setup; put way computer; service ;;
*) stop_ nothing_done ;;
esac
loop
