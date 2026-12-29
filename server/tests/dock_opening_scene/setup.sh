#!/bin/sh
# setup.sh HOME — two Linux apps of dock_opening_scene's own: one whose window takes six seconds (build/deco-client, a real
# Wayland client), as a browser started from a cold hard disk, and one that never opens any.
A="$1/.local/share/applications"
HERE=$(cd "$(dirname "$0")/../.." && pwd)
mkdir -p "$A"
printf '#!/bin/sh\nsleep 6\nexec "%s/build/deco-client" office 60 999\n' "$HERE" >"$1/slow-app"
printf '#!/bin/sh\nexit 0\n' >"$1/no-window"
echo 'Dear all' >"$1/letter.txt"
chmod 755 "$1/slow-app" "$1/no-window"
entry() { printf '[Desktop Entry]\nType=Application\nName=%s\nExec=%s %%f\nIcon=%s\nCategories=Office;\nMimeType=text/plain;\n' "$2" "$3" "$1" >"$A/$1.desktop"; }
entry libreoffice-writer "Slow Writer" "$1/slow-app"
entry no-window "No Window" "$1/no-window"
