#!/bin/sh
# run.sh OUTDIR — docs/WEBAPPS.md "Out of sight: memory": every page through three variants at once, ~18 minutes.
#   today: hidden at 120 s, shown at 1020 s. leave: also out of its window at 150 s. crit: as leave, in a context whose
#   memory pressure limit is 1 MB polled every 10 s (stands in for lordos-hidden-memory-release.patch's release).
# Needs: build of wmbench (below), node (server.mjs on 127.0.0.1:8765, started here), network for the real pages.
#   cc -O1 -Wall -Wextra -o wmbench wmbench.c $(pkg-config --cflags --libs wpe-webkit-2.0 wpe-platform-headless-2.0)
# Discard: ./wmbench URL label "hide@90,discard@180,show@300,quit@360" --sample 30
set -eu
D=$(cd "$(dirname "$0")" && pwd); O=${1:?usage: run.sh OUTDIR}; mkdir -p "$O"
export TMPDIR=$O
node "$D/server.mjs" > "$O/server.log" 2>&1 &
SRV=$!
trap 'kill $SRV' EXIT
A="hide@120,show@1020,quit@1060"
B="hide@120,leave@150,show@1020,quit@1060"
PIDS=""
for p in "chat http://127.0.0.1:8765/" "wa https://web.whatsapp.com/" "yt https://www.youtube.com/" "rd https://www.reddit.com/"; do
  set -- $p
  nice -n 10 "$D/wmbench" "$2" "$1-today" "$A" --sample 30 > "$O/$1-today.out" 2>"$O/$1-today.err" & PIDS="$PIDS $!"
  nice -n 10 "$D/wmbench" "$2" "$1-leave" "$B" --sample 30 > "$O/$1-leave.out" 2>"$O/$1-leave.err" & PIDS="$PIDS $!"
  nice -n 10 "$D/wmbench" "$2" "$1-crit" "$B" --sample 30 --limit-mb 1 --poll 10 > "$O/$1-crit.out" 2>"$O/$1-crit.err" & PIDS="$PIDS $!"
done
wait $PIDS
