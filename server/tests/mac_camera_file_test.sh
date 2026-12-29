#!/bin/sh
# mac_camera_file_test.sh — apple-file.sh of lordos-mac-camera (docs/MAC-DRIVERS.md), with made-up files and a list of
# them in the place of Apple's: LordOS has none of Apple's.
#   sh tests/mac_camera_file_test.sh          (from server/)
set -eu
S=$(cd "$(dirname "$0")/../../drivers/mac/camera/apple" && pwd)
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
fails=0
check() { if eval "$2"; then echo "  ok   $1"; else echo "  FAIL $1"; fails=$((fails + 1)); fi; }
sum() { sha256sum < "$1" | cut -d' ' -f1; }
[ "$(id -u)" != 0 ] || { echo "skipped: not as root"; exit 77; }
mkdir "$T/pkg" "$T/w"; cp "$S/apple-file.sh" "$T/pkg/"; cd "$T/w"

# a driver with a compressed firmware inside, another file with two calibrations, a firmware on its own
{ printf FAKEFIRM; head -c 200000 /dev/urandom; } > fw
gzip -nc fw > fw.gz; z=$(wc -c < fw.gz)
{ head -c 81920 /dev/urandom; cat fw.gz; head -c 5000 /dev/urandom; } > driver
head -c 900 /dev/urandom > a; head -c 700 /dev/urandom > b
{ head -c 4096 /dev/zero; cat a; head -c 100 /dev/zero; cat b; } > assistant
{ echo "# a list"; echo "file $(sum driver) a made-up driver"; echo "gz 81920 $z $(sum fw) firmware.bin"
  echo "file $(sum assistant) made-up calibrations"; echo "raw 4096 900 $(sum a) 1_01XX.dat"; echo "raw 5096 700 $(sum b) 2_01XX.dat"
  echo "file $(sum fw) a made-up firmware"; echo "all - - $(sum fw) firmware.bin"; } > "$T/pkg/apple-files"
run() { yes=$1; shift; rm -rf facetimehd; echo "$yes" | sh "$T/pkg/apple-file.sh" "$@" > "$T/o" 2>&1; }

check "it asks first, and says whose the file is" '! run n driver && grep -q "belongs to Apple" "$T/o" && grep -q "nothing was done" "$T/o" && [ ! -e facetimehd ]'
check "no answer is a no" '! sh "$T/pkg/apple-file.sh" driver < /dev/null > "$T/o" 2>&1 && [ ! -e facetimehd ]'
check "the firmware comes out of a driver" 'run y driver && cmp -s fw facetimehd/firmware.bin'
check "it says how to put it in place, and doesn't do it" 'grep -q "sudo install -D -m 644 -t /lib/firmware/facetimehd" "$T/o"'
check "with the calibrations" 'run y driver assistant && cmp -s fw facetimehd/firmware.bin && cmp -s a facetimehd/1_01XX.dat && cmp -s b facetimehd/2_01XX.dat && [ "$(ls facetimehd | wc -l)" = 3 ]'
check "a firmware that is already out" 'run y fw && cmp -s fw facetimehd/firmware.bin'
check "the calibrations alone are not enough" '! run y assistant && [ ! -e facetimehd ]'
cp driver bad; printf x | dd of=bad bs=1 seek=100000 conv=notrunc 2>/dev/null
check "one byte changed: refused, and nothing is left" '! run y bad && grep -q "not one of the files known" "$T/o" && [ ! -e facetimehd ]'
check "a good file and a bad one: refused" '! run y driver bad && [ ! -e facetimehd ]'
sed -i "s/^gz 81920/gz 81921/" "$T/pkg/apple-files"
check "what comes out is checked too" '! run y driver && grep -q "came out different" "$T/o" && [ ! -e facetimehd ]'
head -c 9000000 /dev/zero > big
check "a file that is too large" '! run y big && grep -q "too large" "$T/o"'
check "a folder, a device, nothing" '! run y . && ! run y /dev/zero && ! run y nothere'
mkdir facetimehd; echo mine > facetimehd/x
check "it never writes over something of yours" '! echo y | sh "$T/pkg/apple-file.sh" driver > "$T/o" 2>&1 && [ "$(cat facetimehd/x)" = mine ]'
rm -r facetimehd; ln -s nowhere facetimehd
check "nor through a link that leads nowhere" '! echo y | sh "$T/pkg/apple-file.sh" fw > "$T/o" 2>&1 && [ ! -e nowhere ]'
rm facetimehd
# the folder appears while it waits for the answer
check "nor when it appears while it waits for the answer" '! { sleep 1; mkdir facetimehd; echo mine > facetimehd/firmware.bin; echo y; } | sh "$T/pkg/apple-file.sh" fw > "$T/o" 2>&1 && grep -q "there is now something" "$T/o" && [ "$(ls facetimehd)" = firmware.bin ] && [ "$(cat facetimehd/firmware.bin)" = mine ] && ! grep -q "sudo install" "$T/o"'
rm -r facetimehd
# the printed line, pasted: sudo is a program that says what it was given
mkdir "$T/bin"; printf '#!/bin/sh\nprintf "<%%s>\\n" "$@"\n' > "$T/bin/sudo"; chmod 755 "$T/bin/sudo"
for n in 'a b' '$(touch PWNED)' '`touch PWNED`' "it's; touch PWNED" '"; touch PWNED; "' 'a\b*'; do
    mkdir "$n"; cp fw "$n/"
    check "the line to paste is safe in a folder called $(printf %s "$n" | tr -d "\"\$\`'")" '(cd "$n" && echo y | sh "$T/pkg/apple-file.sh" fw > "$T/o" && grep "^    sudo install" "$T/o" > "$T/line" && [ "$(wc -l < "$T/line")" = 1 ] && PATH="$T/bin:$PATH" sh "$T/line" > "$T/args" && [ ! -e PWNED ] && [ "$(tail -1 "$T/args")" = "$(printf "<%s>" "$PWD/facetimehd/firmware.bin")" ] && [ "$(wc -l < "$T/args")" = 7 ])'
done
n=$(printf 'a\033[2Jb'); mkdir "$n"; cp fw "$n/"
check "a folder whose name would write on the terminal is refused" '(cd "$n" && ! echo y | sh "$T/pkg/apple-file.sh" fw > "$T/o" 2>&1 && [ ! -e facetimehd ])'

# the real list: well formed, and with the hashes that the facetimehd-firmware project publishes
check "every line of the real list is well formed" '[ -z "$(grep -v "^#" "$S/apple-files" | grep -vE "^file [0-9a-f]{64} .+$|^(raw|gz) [0-9]+ [0-9]+ [0-9a-f]{64} [0-9A-Za-z_]+\.(dat|bin)$|^all - - [0-9a-f]{64} firmware\.bin$")" ]'
check "it knows 5 files, the 11 calibrations and the firmware 5.60.0" '[ "$(grep -c "^file " "$S/apple-files")" = 5 ] && [ "$(grep -c "^raw .*_01XX.dat$" "$S/apple-files")" = 11 ] && grep -q "^gz 81920 602903 240ef2e991f1d089d8228ce11d92b66bfa4b3d7289ec4fee228b64a713024330 firmware.bin$" "$S/apple-files"'
check "it has no network, no sudo of its own and no way to install" '! grep -qE "curl|wget|https?:" "$S/apple-file.sh" && ! grep -vE "^ *#|^    sudo |stop |sudo rm" "$S/apple-file.sh" | grep -q sudo'
[ "$fails" = 0 ] && echo "mac-camera-file-test: all passed" || { echo "mac-camera-file-test: $fails failed"; exit 1; }
