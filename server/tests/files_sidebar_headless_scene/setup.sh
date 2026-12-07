#!/bin/sh
# setup.sh HOME — the scene's home (tests/app_scene_headless.sh files_sidebar_headless_scene, #303): the user folders
# named by user-dirs.dirs, LordOS's own (Cloud, Machines, Notes), an ordinary folder, a few files and two items in the
# Trash.
H=${1:?usage: setup.sh HOME}
mkdir -p "$H/.shots" "$H/.config" "$H/Desktop" "$H/Documents" "$H/Downloads" "$H/Music" "$H/Pictures" "$H/Videos" "$H/Templates" "$H/Public" \
    "$H/Cloud" "$H/Machines" "$H/Notes" "$H/Projects" "$H/.local/share/Trash/files" "$H/.local/share/Trash/info" || exit 1
cat >"$H/.config/user-dirs.dirs" <<'X'
XDG_DESKTOP_DIR="$HOME/Desktop"
XDG_DOWNLOAD_DIR="$HOME/Downloads"
XDG_TEMPLATES_DIR="$HOME/Templates"
XDG_PUBLICSHARE_DIR="$HOME/Public"
XDG_DOCUMENTS_DIR="$HOME/Documents"
XDG_MUSIC_DIR="$HOME/Music"
XDG_PICTURES_DIR="$HOME/Pictures"
XDG_VIDEOS_DIR="$HOME/Videos"
X
echo "shopping list" >"$H/todo.txt"; echo "# notes" >"$H/readme.md"
for f in old-report.txt draft.md; do
    head -c 40000 /dev/zero >"$H/.local/share/Trash/files/$f"
    printf '[Trash Info]\nPath=%s/%s\nDeletionDate=2026-11-29T10:00:00\n' "$H" "$f" >"$H/.local/share/Trash/info/$f.trashinfo"
done
