#!/bin/sh
# setup.sh HOME — a home with 700 small files and a large one, and in /media/scene/Respaldo a backup of it from five hours ago, so the next one is overdue
H=${1:?usage: setup.sh HOME}
M="/media/scene/Respaldo/LordOS-Backups/$(hostname | cut -c1-63 | tr -c 'A-Za-z0-9-\n' '_')-${SUDO_USER:-scene}"
S="$M/$(date -d '-5 hours' +%Y-%m-%d-%H%M%S)"
mkdir -p "$H/.config/lordos" "$S" || exit 1
for d in Documentos Fotos Música Proyectos; do
    for k in 1 2 3 4 5; do mkdir -p "$H/$d/$k"; for i in $(seq 35); do echo "$d $k $i" >"$H/$d/$k/archivo-$i.txt"; done; done
done
cp -a "$H/Documentos" "$H/Fotos" "$H/Música" "$H/Proyectos" "$S/"
head -c 60M /dev/zero | tr '\0' v >"$H/Fotos/video.mov"
: >"$H/slow.txt"
printf '{"dest": "/media/scene/Respaldo", "interval": "hourly", "pauseOnBattery": false}\n' >"$H/.config/lordos/backup.json"
