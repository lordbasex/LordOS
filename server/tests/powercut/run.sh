#!/bin/sh
# run.sh — real power cuts, for a person who isn't a programmer (docs/ENCRYPTED-DISKS.md 18.10): a safe grows, or a smaller copy of one is made beside it, the power goes, and
# everything that had been saved is checked. Its words are in es.txt and en.txt. mkkit.sh puts it in one folder with the programs it needs.
#
#   sudo ./run.sh                      asks what to do, and goes on by itself after each restart
#   sudo ./run.sh usb DISK             a USB disk or stick, pulled out while it works. IT IS ERASED: three partitions, ext4, exFAT and FAT32
#   sudo ./run.sh computer             this computer, unplugged while it works: a folder of its own on its disk, nothing is erased
#   sudo ./run.sh status | stop        how many are done | everything of it goes from this computer
#
# What it never does: write to a disk that wasn't chosen by its name and size and typed again; take the system's disk, one that isn't USB, or one in use; touch the safes of the people of
# this computer: it has a user of its own (lordos-cuts), and only that user's safe, in the chosen place, is opened. A round that finds a file missing stops everything and keeps it as it is.
# Ctrl+C stops it at any time, and the same command goes on another day.
# CUTS_CMD: what it says to type to go on, when something else starts it. For the tests: CUTS_AUTO=1 answers by itself, CUTS_ROUNDS=n of each kind, CUTS_HOME another folder.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
D=${CUTS_HOME:-/var/lib/lordos-cuts} U=lordos-cuts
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
    [ "$(lsblk -dnbro SIZE "/dev/$1")" -ge 7000000000 ] || { echo too_small; return; }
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
    # three alike, of what there is, up to what the 40 need
    m=$(($(lsblk -dnbro SIZE "/dev/$DISK") / 1048576 / 3 - 8)); [ $m -le 4700 ] || m=4700
    printf 'label: gpt\n,%sMiB\n,%sMiB\n,%sMiB\n' $m $m $m | sfdisk -q --wipe always --wipe-partitions always "/dev/$DISK" >/dev/null 2>&1 || stop_ cant_prepare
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
    # (an earlier one that couldn't be taken away, for something of it was still running, has lost its folder)
    [ -d "$D/home" ] || { mkdir "$D/home" && chown $U: "$D/home" && chmod 700 "$D/home"; } || stop_ cant_prepare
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
    DEV=$dev o=nosuid,nodev; [ "$1" = ext4 ] || o=$o,uid=$(id -u $U),gid=$(id -g $U),umask=077
    # what was pulled out may need its own repair before it mounts, as it would in Files
    mount -o "$o" "$dev" "$W" 2>/dev/null || { case $1 in exfat) fsck.exfat -y "$dev" ;; vfat) fsck.vfat -a "$dev" ;; *) e2fsck -p "$dev" ;; esac >>"$D/log" 2>&1; mount -o "$o" "$dev" "$W" || return 1; }
    [ "$1" = ext4 ] && chown $U: "$W"
    return 0
}
unmount_it() { [ "$(get way)" = computer ] || umount "/media/$U/stick" 2>/dev/null || umount -l "/media/$U/stick" 2>/dev/null; }

# ---- the check ----
S= M=/media/$U/Cuts
opens() { # FILE FOLDER: it opens and closes, and every file that was said to be saved is there, whole
    o=$(e $U "open|$1|password|$P" die)
    case $o in *'"mount"'*) ;; *)
        # exFAT and FAT32 may not show a file until the stick is repaired, as Windows would ask to. Said, because it counts
        [ "$KIND" = ext4 ] && { put why "it doesn't open: $(echo "$o" | tail -2 | head -1)"; return 1; }
        umount "/media/$U/stick"; dev=$(blkid -c /dev/null -U "$(get "uuid.$KIND")")
        case $KIND in exfat) fsck.exfat -y "$dev" ;; *) fsck.vfat -a "$dev" ;; esac >>"$D/log" 2>&1
        put repaired $(($(get repaired 0) + 1)); mount_it "$KIND" || { put why "the stick doesn't mount any more"; return 1; }
        o=$(e $U "open|$1|password|$P" die); case $o in *'"mount"'*) ;; *) put why "it doesn't open, and the stick was repaired: $(echo "$o" | tail -2 | head -1)"; return 1 ;; esac ;;
    esac
    bad=0 n=0
    while read -r h f; do
        [ -n "$f" ] || continue                                       # the last line may have been cut in the middle
        n=$((n + 1)); [ "$(sha256sum < "$2/$f" 2>/dev/null | cut -c1-64)" = "$h" ] || { bad=$((bad + 1)); echo "missing or damaged: $f" >> "$D/log"; }
    done < "$D/saved.$KIND"
    e $U "wait|200" "close|$1" >/dev/null; [ "$(ours)" = 0 ] || "$D/bin/safe-e2e" end $U certain >>"$D/log" 2>&1
    put last "$n"
    [ $bad = 0 ] || { put why "$bad of $n files"; return 1; }
}
check_() { # WHAT
    S=$W/Cuts.safe
    if [ "$1" = smaller ]; then
        # the person's own was only read: not one byte of it is another. What was being made is there whole, or it isn't there
        [ -e "$S" ] || opens "$S" "$M" || return 1
        # (only when the copy had begun: before that what it was isn't known, and opening it to look changes it, as it always does)
        [ "$(get phase)" != smaller ] || [ "$(sha256sum < "$S")" = "$(get "sum.$KIND")" ] || { put why "the original isn't as it was"; return 1; }
        rm -f "$W/Cuts (smaller).part.safe"
        [ ! -e "$W/Cuts (smaller).safe" ] || { opens "$W/Cuts (smaller).safe" "/media/$U/Cuts (smaller)" || return 1; rm -f "$W/Cuts (smaller).safe"; }
    fi
    opens "$S" "$M"
}

# ---- the work, until the power goes ----
# as_user COMMAND: by that user, its number kept in "writer" for watch_
WP=
as_user() { su $U -s /bin/sh -c "echo \$\$ >&3; exec $1" 3> "$D/writer"; }
end_writer() { p=$(get writer); case $p in '' | *[!0-9]*) return 1 ;; esac; case $(cat "/proc/$p/comm" 2>/dev/null) in head | cat | safe-e2e) kill -9 "$p" 2>/dev/null ;; *) return 1 ;; esac; }
# A program that was writing in the safe when the stick went may wait for ever for what can't be written down any more (18.11). It is ended after 10 s, and counted: a round isn't to stay there
watch_() {
    [ "$(get way)" = usb ] || return 0
    b=/sys/class/block/${DEV##*/} t=0
    while sleep 1; do [ -e "$b" ] && continue; t=$((t + 1)); [ $t -ge 10 ] || continue
        echo "after 10 s without the stick, who wrote was in: $(for x in "/proc/$(get writer)/task/"*/wchan; do cat "$x" 2>/dev/null; echo; done | sort -u | tr '\n' ' ')" >> "$D/log"
        end_writer && put stuck $(($(get stuck 0) + 1)); return 0; done
}
save_one() { # NAME KILOBYTES: written, on its disk, and only then in the list
    head -c "$(($2 * 1024))" /dev/urandom > "$D/one" && h=$(sha256sum < "$D/one" | cut -c1-64) || return 1
    as_user "cat > '$M/$1'" < "$D/one" 2>/dev/null && sync "$M/$1" 2>/dev/null && sync "$M" 2>/dev/null || return 1
    echo "$h $1" >> "$D/saved.$KIND" && sync "$D/saved.$KIND"
}
# closed, and it is so: asked while its file is being made longer the answer may be no, and it stays open
closed_() { t=0; while [ "$(ours)" != 0 ]; do [ $t -lt 60 ] || return 1; e $U "wait|200" "close|$S" >/dev/null; t=$((t + 1)); [ "$(ours)" = 0 ] || sleep 1; done; }
# said only when what is tried has begun: a cut before it isn't counted, and is work for nothing
now_pull() { if [ "$(get way)" = usb ]; then big pull_usb "$(nice_kind "$KIND")"; else big pull_plug; fi; }
work() { # WHAT
    S=$W/Cuts.safe; r=$(get round 0); i=0
    # half of its partition, so that a smaller copy fits beside it
    top=$(($(df -B1 --output=size "$W" | tail -1) / 2 / 1048576 * 1048576)); [ $top -le 3221225472 ] || top=3221225472
    # a new one when there is none, and when it has got nearly as long as it can: then it wouldn't grow any more
    if [ ! -s "$S" ] || [ ! -s "$D/saved.$KIND" ] || { [ "$1" = grow ] && [ "$(stat -c %s "$S")" -gt $((top / 4 * 3)) ]; }; then
        rm -f "$S" "$W/Cuts (smaller)"*.safe; : > "$D/saved.$KIND"
        e $U "create|$S|$top|$P" "wait|300" "close|$S" >/dev/null; closed_
        # (the stick may have been pulled out already)
        [ -s "$S" ] || { gone "$KIND" && return; stop_ cant_prepare; }
    fi
    rm -f "$D/step" "$D/sum.$KIND"
    if [ "$1" = grow ]; then
        SAFE_E2E_STEPS=$D/step "$D/bin/safe-e2e" $U "open|$S|password|$P" "wait|3600000" >/dev/null 2>>"$D/log" & SP=$!
        t=0; while ! mountpoint -q "$M" && [ $t -lt 300 ]; do sleep 0.1; t=$((t + 1)); done; sleep 1
        put phase grow; rm -f "$D/writer"; watch_ & WP=$!; now_pull
        # small ones that are checked, and large ones in between so that it has to get longer all the time
        while save_one "r$r-$i" $((40 + i % 7 * 90)); do
            as_user "head -c 60000000 /dev/zero > '$M/fill$r-$i'" 2>/dev/null || break
            i=$((i + 1)); [ -z "${CUTS_LIMIT:-}" ] || [ $i -lt "$CUTS_LIMIT" ] || break
        done
        kill -9 $SP $WP 2>/dev/null; wait $SP $WP 2>/dev/null
    else
        # a few files at least, and what it was before
        if [ "$(wc -l < "$D/saved.$KIND")" -lt 5 ]; then
            e $U "open|$S|password|$P" "wait|600" die >/dev/null; for k in 1 2 3 4 5; do save_one "s$r-$k" $((300 * k)) || break; done
            su $U -s /bin/sh -c "head -c 200000000 /dev/urandom > '$M/large'" 2>/dev/null
        fi
        # what it was is taken of a closed one: an open one is written in
        closed_ || { gone "$KIND" || stop_ cant_prepare; return; }
        sum=$(sha256sum < "$S") && [ -n "$sum" ] && put "sum.$KIND" "$sum" || return
        put phase smaller; rm -f "$D/writer"; watch_ & WP=$!; now_pull
        while :; do
            rm -f "$W/Cuts (smaller).safe" 2>/dev/null; "$D/bin/safe-e2e" $U "shrink|$S|$W/Cuts (smaller).safe|password|$P" > "$D/how" 2>>"$D/log" & echo $! > "$D/writer"; wait $!; grep -q ' done ' "$D/how" || break
            i=$((i + 1)); [ -z "${CUTS_LIMIT:-}" ] || [ $i -lt "$CUTS_LIMIT" ] || break
        done
        kill -9 $WP 2>/dev/null; wait $WP 2>/dev/null
    fi
    WP=
}

# ---- rounds ----
kinds() { [ "$(get way)" = computer ] && echo ext4 || echo "exfat vfat ext4"; }
nice_kind() { case $1 in vfat) echo FAT32 ;; exfat) echo exFAT ;; *) echo ext4 ;; esac; }
# how many of each: 20 and 20 with a stick, most on the two that have no journal; with a computer, on its own disk
want() { [ -n "${CUTS_ROUNDS:-}" ] && { echo "$CUTS_ROUNDS"; return; }; [ "$(get way)" = computer ] && { echo 5; return; }; case $1 in ext4) echo 4 ;; *) echo 8 ;; esac; }
next() { # the kind and the work with the most left to do, so that a day's work has some of each
    best=0 what=
    for k in $(kinds); do for w in grow smaller; do n=$(($(want "$k") - $(get "ok.$k.$w" 0))); [ $n -gt $best ] && { best=$n; what="$k $w"; }; done; done
    # nobody can aim: until three of them have fallen while its file was being made longer, a few more
    [ -z "$what" ] && [ -z "${CUTS_ROUNDS:-}" ] && [ "$(get hit.longer 0)" -lt 3 ] && [ "$(get extra 0)" -lt 10 ] && { put extra $(($(get extra 0) + 1)); what="$(kinds | cut -d' ' -f1) grow"; }
    echo "$what"
}
status() {
    for k in $(kinds); do echo "   $(nice_kind "$k"): $(say count_grow "$(get "ok.$k.grow" 0)" "$(want "$k")"), $(say count_smaller "$(get "ok.$k.smaller" 0)" "$(want "$k")")"; done
    echo "   $(say count_where "$(get hit.writing 0)" "$(get hit.longer 0)" "$(get hit.copy 0)")"
    [ "$(get repaired 0)" = 0 ] || echo "   $(say count_repaired "$(get repaired)")"
    [ "$(get stuck 0)" = 0 ] || echo "   $(say count_stuck "$(get stuck)")"
}
# where the cut fell: root's last step while it grew (disk/safe_grow.c: 40 to 42 and 44 are in the middle of it), or the copy
where_() { [ "$1" = smaller ] && { echo copy; return; }; case $(cat "$D/step" 2>/dev/null) in 40 | 41 | 42 | 44) echo longer ;; *) echo writing ;; esac; }
# whole as it was: now the stick's own file system is put right, as another system would do when it is plugged in, so that what this cut left there isn't found by the next one
mend() {
    [ "$KIND" != ext4 ] && [ "$(get way)" = usb ] || return 0
    dev=$(blkid -c /dev/null -U "$(get "uuid.$KIND")") || return 0
    case $KIND in exfat) fsck.exfat -y "$dev" ;; *) fsck.vfat -a -w "$dev" ;; esac >>"$D/log" 2>&1
    return 0
}
finish_round() { # after the power came back
    set -- $(get doing); [ $# = 2 ] || return 0
    KIND=$1; say checking
    if [ "$(ours)" != 0 ]; then "$D/bin/safe-e2e" end $U certain >>"$D/log" 2>&1; fi
    mount_it "$1" || return 2
    ph=$(get phase)
    if [ "$ph" != "$2" ] && { [ ! -s "$W/Cuts.safe" ] || [ ! -s "$D/saved.$1" ]; }; then big round_early; rm -f "$W/Cuts.safe"; : > "$D/saved.$1"
    elif check_ "$2"; then
        # one that didn't fall in what is tried is whole too, and isn't counted
        if [ "$ph" = "$2" ]; then put "ok.$1.$2" $(($(get "ok.$1.$2" 0) + 1)); w=$(where_ "$2"); put "hit.$w" $(($(get "hit.$w" 0) + 1)); big round_good "$(get last)"; else big round_early; fi
    else
        put broken "$1 $2: $(get why)"; cp "$D/saved.$1" "$D/keep/"
        big round_bad "$(get why)" "$D"; unmount_it; exit 1
    fi
    unmount_it; mend; rm -f "$D/doing"; put round $(($(get round 0) + 1)); status
}
gone() { # KIND: the disk isn't there any more
    [ "$(get way)" = usb ] && ! blkid -c /dev/null -U "$(get "uuid.$1")" >/dev/null 2>&1; }
pause_() { # Ctrl+C: everything is closed as it should be, and it isn't a cut
    trap - INT TERM; echo; say pausing; end_writer; [ -z "$WP" ] || kill -9 "$WP" 2>/dev/null
    "$D/bin/safe-e2e" end $U certain >>"$D/log" 2>&1; sync; unmount_it; rm -f "$D/doing"
    systemctl disable -q lordos-cuts.service 2>/dev/null
    big paused "${CUTS_CMD:-sudo ./run.sh}"; status; exit 0
}
loop() {
    [ -e "$D/broken" ] && { big round_bad "$(get broken)" "$D"; exit 1; }
    trap pause_ INT TERM
    [ "$(get way)" = computer ] && systemctl enable -q lordos-cuts.service 2>/dev/null
    say can_stop
    while :; do
        while finish_round; [ $? = 2 ]; do say plug_back; sleep 3; done
        set -- $(next); [ $# = 2 ] || { big all_done; status; touch "$D/finished"; systemctl disable -q lordos-cuts.service 2>/dev/null; exit 0; }
        KIND=$1
        until mount_it "$1"; do say plug_back; sleep 3; done
        put phase starting; put doing "$1 $2"
        say preparing
        work "$2"
        # only here when the disk went (or, in a computer that is to be unplugged, when something is wrong)
        # (the first errors come a moment before the system says that it isn't there)
        [ "$(get way)" = usb ] && for i in 1 2 3 4 5 6 7 8 9 10; do gone "$1" && break; sleep 1; done
        if gone "$1"; then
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
Environment=CUTS_LANG=${CUTS_LANG:-${LANG:-}} CUTS_ROUNDS=${CUTS_ROUNDS:-} CUTS_HOME=$D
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
    for i in 1 2 3 4 5 6 7 8 9 10; do userdel $U 2>/dev/null; id $U >/dev/null 2>&1 || break; sleep 1; done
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
