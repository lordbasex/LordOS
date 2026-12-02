#!/bin/sh
# setup.sh HOME — the demo home of tests/theme_gallery_headless.sh: the usual folders, a few documents and pictures
# (LordOS's own wallpapers), a text file for the Text Editor and a demo shell prompt. Never the person's own files.
H=${1:?usage: setup.sh HOME}
ROOT=$(cd "$(dirname "$0")/../../.." && pwd)
mkdir -p "$H/Desktop" "$H/Documents/Projects" "$H/Downloads" "$H/Music" "$H/Pictures/Trips" "$H/Videos" || exit 1
W="$ROOT/assets/wallpapers"
for f in alma/lordos-lumo-aurora cyberpunk/lordos-cyberpunk-neon-cherry-avenue cosmos/lordos-stellar-voyage \
    cyberpunk/lordos-cyberpunk-sky-terrace cosmos/lordos-infinite-galaxy cyberpunk/lordos-cyberpunk-pier-and-train; do
  [ -f "$W/$f.jpg" ] && cp "$W/$f.jpg" "$H/Pictures/$(basename "$f" | sed 's/^lordos-//; s/^cyberpunk-//').jpg"
done
cp "$W/lumo/lordos-lumo-celestial.jpg" "$H/Pictures/Trips/celestial.jpg" 2>/dev/null
# Notes (apps/notes: one folder per note with its nota.md)
n=0
for spec in 'Groceries|yellow|Apples, bread, coffee and oat milk.' 'Ideas for the weekend|blue|A walk by the lake, then the new museum.' 'Guitar practice|green|Twenty minutes of chords every evening.'; do
  n=$((n + 1))
  title=${spec%%|*} rest=${spec#*|}
  color=${rest%%|*} body=${rest#*|}
  d="$H/Notes/note-2026112${n}-100000"; mkdir -p "$d"
  printf -- '---\ntitle: %s\ncolor: %s\ncreated: "2026-11-2%sT10:00:00.000Z"\nupdated: "2026-11-2%sT10:00:00.000Z"\n---\n# %s\n\n%s\n' \
    "$title" "$color" "$n" "$n" "$title" "$body" >"$d/nota.md"
done
cat >"$H/Documents/welcome.md" <<'EOF'
# Weekend trip

A short list before we leave on Friday.

## Packing
- Camera and the spare battery
- Hiking boots
- The map of the coast

## Plan
1. Leave at 8:00, coffee on the way
2. Lunch by the lighthouse
3. Sunset walk on the dunes

> Remember to water the plants.
EOF
printf 'Budget for the trip\n\nFuel     45\nFood     80\nTickets  30\n' >"$H/Documents/budget.txt"
printf '# Ideas\n\n- A new desktop wallpaper\n- Learn a song on the guitar\n' >"$H/Documents/Projects/ideas.md"
printf '%%PDF-1.4\n' >"$H/Documents/manual.pdf"
# the shell's prompt names a demo account and computer, never the real ones (the pictures go on the site)
printf "PS1='demo@demo-pc:\\\\w\\\\\$ '\nexport PS1\n" >"$H/.bashrc"
cp "$H/.bashrc" "$H/.bash_profile"
