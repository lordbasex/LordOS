#!/bin/sh
# gen-desktop-icons.sh — the desktop's place and disk icons (GitHub #410, sdk/placeicons.jsx): renders LordOS's own
# drawings, assets/brand/desktop/*.svg, as 256 px PNGs in assets/icons/desktop/, the way the Trash and the logo ship, so
# the desktop shows them on its first frame without asking lord-media. Needs rsvg-convert (librsvg2-bin); run it after
# changing a drawing and commit both. tests/diskicon_test.mjs checks that none is missing.
cd "$(dirname "$0")/.." || exit 1
command -v rsvg-convert >/dev/null || { echo "gen-desktop-icons.sh: needs rsvg-convert (librsvg2-bin)" >&2; exit 1; }
mkdir -p assets/icons/desktop
for f in assets/brand/desktop/*.svg; do
    rsvg-convert -w 256 -h 256 "$f" -o "assets/icons/desktop/$(basename "$f" .svg).png" || exit 1
done
