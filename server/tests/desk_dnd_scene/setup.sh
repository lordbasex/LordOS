#!/bin/sh
# setup.sh HOME — the scene's files (tests/app_scene_headless.sh desk_dnd_scene): a Desktop folder with plain files and
# two folders, a Docs folder for Files, and, OUTSIDE the home (beside it, as Thunderbird's /tmp/dnd_file/), a mail
# message saved the way Thunderbird hands it over and a link pointing at a system file (a drop of it must be refused).
H=${1:?usage: setup.sh HOME}
mkdir -p "$H/Desktop/Photos" "$H/Desktop/Inbox" "$H/Docs" "$H/../dnd_file" || exit 1
for n in a b c d e f; do printf '%s\n' "$n" >"$H/Desktop/$n.txt"; done
printf 'report\n' >"$H/Docs/report.txt"
printf 'From: a@example.org\nSubject: Meeting notes\n\nHello\n' >"$H/../dnd_file/Meeting notes.eml"
ln -sf /etc/hostname "$H/../dnd_file/evil.eml"
