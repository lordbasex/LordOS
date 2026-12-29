#!/bin/sh
# apple-file.sh <file> [<file> ...] — takes the camera's firmware out of a file of Apple's that you already have, and
# checks it (docs/MAC-DRIVERS.md, "The file of Apple's"). It uses no network and no administrator rights and installs
# nothing: it leaves the files in ./facetimehd and prints the command that puts them in place.
# It reads apple-files, beside it, for what each file must be. Terminal text in English only, like install.sh.
set -eu
LIST=$(dirname "$0")/apple-files OUT=facetimehd MAX=8388608
stop() { echo "apple-file: $*" >&2; exit 1; }
# for a line that a person pastes in a terminal: nothing inside is a command, whatever the folder is called
quote() { printf "'%s'" "$(printf '%s' "$1" | sed "s/'/'\\\\''/g")"; }
[ $# -gt 0 ] || stop "which file? (AppleCameraInterface, AppleCameraAssistant or firmware.bin)"
[ "$(id -u)" != 0 ] || stop "run it as yourself, not with sudo"
case "$PWD" in *[[:cntrl:]]*) stop "this folder's name has characters that can't be shown; use another folder" ;; esac
[ ! -e "$OUT" ] && [ ! -h "$OUT" ] || stop "there is already something called $OUT here; use another folder"
for f in "$@"; do [ -f "$f" ] && [ -r "$f" ] || stop "$f is not a file I can read"; done
cat <<'T'
The camera of these Macs needs a program of its own, its firmware. It belongs to Apple. LordOS doesn't have it, doesn't
download it and doesn't give it to anybody: it can only take it out of a file of Apple's that you have. Whether you may use
it depends on Apple's license, not on LordOS.
T
printf 'Go on with %s? [y/N] ' "$*"
read -r a || a=
case "$a" in y | Y | yes) ;; *) stop "nothing was done" ;; esac
umask 077
T=$(mktemp -d) MADE=
trap 'rm -rf "$T"; [ -z "$MADE" ] || rm -rf "$OUT"' EXIT
sum() { sha256sum < "$1" | cut -d' ' -f1; }
mkdir "$T/out"
for f in "$@"; do
    # a copy, so that what is checked is what is used
    head -c $((MAX + 1)) < "$f" > "$T/in"
    [ "$(wc -c < "$T/in")" -le $MAX ] || stop "$f is too large to be one of these files"
    s=$(sum "$T/in")
    what=$(sed -n "s/^file $s //p" "$LIST")
    [ -n "$what" ] || stop "$f is not one of the files known to work (SHA-256 $s). Nothing was used."
    echo "$f: $what"
    sed -n "/^file $s /,/^file /p" "$LIST" | grep -v '^file ' > "$T/parts"
    while read -r how at size want name; do
        case "$how" in
        all) cp "$T/in" "$T/part" ;;
        raw) tail -c +$((at + 1)) "$T/in" | head -c "$size" > "$T/part" ;;
        gz) tail -c +$((at + 1)) "$T/in" | head -c "$size" | gzip -dc 2>/dev/null | head -c $MAX > "$T/part" ;;
        *) stop "apple-files is damaged" ;;
        esac
        [ "$(sum "$T/part")" = "$want" ] || stop "$name came out different from what it should be. Nothing was used."
        mv "$T/part" "$T/out/$name"
        echo "    $name, checked"
    done < "$T/parts"
done
[ -f "$T/out/firmware.bin" ] || stop "that has the calibration but not the firmware: give me AppleCameraInterface too"
# mkdir and not cp -r: if something called the same has appeared meanwhile, it isn't ours and its files haven't been checked
mkdir "$OUT" 2>/dev/null || stop "there is now something called $OUT here; use another folder"
MADE=yes
for f in "$T/out"/*; do cp "$f" "$OUT/"; done
chmod 755 "$OUT"; chmod 644 "$OUT"/*
MADE=
cat <<T

They are in $PWD/$OUT. To put them in place:

    sudo install -D -m 644 -t /lib/firmware/facetimehd $(quote "$PWD/$OUT")/*

and restart. To take them away again: sudo rm -r /lib/firmware/facetimehd
T
