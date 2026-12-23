#!/bin/sh
# setup.sh HOME — the scene's home (tests/app_scene_headless.sh safes_scene): the user folders and a few files, and two
# files of the safes' stand-in (sdk/safestandin.js; nothing in them is encrypted).
H=${1:?usage: setup.sh HOME}
mkdir -p "$H/.config" "$H/Desktop" "$H/Documents/2026" "$H/Downloads" "$H/Music" "$H/Pictures" "$H/Videos" \
    "$H/.cache/lordos-safe-standin/Papers/Taxes" "$H/.cache/lordos-safe-standin/Papers/House" || exit 1
cat >"$H/.config/user-dirs.dirs" <<'X'
XDG_DESKTOP_DIR="$HOME/Desktop"
XDG_DOWNLOAD_DIR="$HOME/Downloads"
XDG_DOCUMENTS_DIR="$HOME/Documents"
XDG_MUSIC_DIR="$HOME/Music"
XDG_PICTURES_DIR="$HOME/Pictures"
XDG_VIDEOS_DIR="$HOME/Videos"
X
for s in Papers Keys; do echo 'LordOS safe stand-in: nothing in it is encrypted' >"$H/Documents/$s.safe"; done
echo "a list" >"$H/Documents/list.txt"; echo "# notes" >"$H/Documents/notes.md"
echo x >"$H/.cache/lordos-safe-standin/Papers/Contract.odt"; echo x >"$H/.cache/lordos-safe-standin/Papers/Passport.pdf"
