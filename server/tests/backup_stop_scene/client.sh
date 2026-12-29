#!/bin/sh
# client.sh RUNTIME — the command, when the scene's driver asks for it: what is in home/ask is given to lordos-backup, and its answer goes to home/answer
D=$1
export XDG_RUNTIME_DIR="$D" HOME="$D/home"
while [ -d "$D/home" ]; do
    if [ -s "$D/home/ask" ]; then
        a=$(cat "$D/home/ask"); rm -f "$D/home/ask"
        # shellcheck disable=SC2086
        if [ "$a" = plant ]; then
            cd /media/scene/Respaldo/LordOS-Backups/*/ && cp -al "$(ls -d 2*-*-*-* | tail -1)" ".deleting-2020-01-01-$(date +%H%M%S)"; cd - >/dev/null || exit
            echo planted >"$D/home/answer"; continue
        fi
        t=$(date +%s%3N); out=$(./build/lordos-backup $a 2>&1 | tr '\n' ' '); u=$(date +%s%3N)
        printf '%s ms: %s\n' $((u - t)) "$out" >"$D/home/answer.tmp"; mv "$D/home/answer.tmp" "$D/home/answer"
    fi
    sleep 0.03
done
