#!/bin/sh
# setup.sh HOME — many Linux apps with long names, to fill the Dock from side to side.
A="$1/.local/share/applications"
mkdir -p "$A"
for i in $(seq 10 40); do
    printf '[Desktop Entry]\nType=Application\nName=Hoja de cálculo número %s del presupuesto de la casa\nExec=/bin/true\nIcon=none\n' "$i" >"$A/long-$i.desktop"
done
