#!/bin/sh
# bench-real-gpu.sh — the desktop cube's frame times on this computer's real GPU (docs/CUBE.md "Tests and
# measurements"). For the maintainer to run by hand on his PC, a Raspberry Pi or a laptop: it never runs in CI and no
# agent runs it without his OK. It draws offscreen on a render node (no display is touched, the session keeps running)
# and writes a CSV plus a few stills.
#
#   tools/cube/bench-real-gpu.sh [OUTDIR]          (default /var/tmp/lordos-cube-bench/<host>-<date>)
#   RENDER=/dev/dri/renderD129 SIZES="1920x1080 3840x2160" FACES="4 6" FRAMES=600 tools/cube/bench-real-gpu.sh
#
#   HW=0 runs the same on Mesa's llvmpipe (to check the script itself; its times mean nothing)
# Needs a built tree (make -C server build/cube-bench). Reads: GL renderer, CPU, kernel; nothing personal.
set -eu
cd "$(dirname "$0")/../../server"
[ -x build/cube-bench ] || { echo "build it first: make -C server build/cube-bench" >&2; exit 2; }
HOST=$(hostname -s 2>/dev/null || echo host)
OUT=${1:-/var/tmp/lordos-cube-bench/$HOST-$(date +%Y%m%d-%H%M%S)}
mkdir -p "$OUT"
SIZES=${SIZES:-"1920x1080 2560x1440 3840x2160"}
FACES=${FACES:-"4"}
FRAMES=${FRAMES:-600}
FISH=${FISH:-34}
R=${RENDER:+--render $RENDER}
HWF=--hw
[ "${HW:-1}" = 0 ] && HWF=
{
    echo "date: $(date -Is)"
    echo "kernel: $(uname -r)"
    echo "cpu: $(grep -m1 'model name' /proc/cpuinfo 2>/dev/null | cut -d: -f2- | sed 's/^ //' || uname -m)"
    echo "load before: $(cut -d' ' -f1-3 /proc/loadavg)"
} >"$OUT/system.txt"
for s in $SIZES; do
    for f in $FACES; do
        echo "== $s, $f faces"
        # shellcheck disable=SC2086
        build/cube-bench perf $HWF $R --size "$s" --faces "$f" --frames "$FRAMES" --fish "$FISH" --csv "$OUT/frames.csv" | tee -a "$OUT/perf.txt"
    done
done
# stills at the first size: what the measured scene looked like
W=${SIZES%% *}
sed "s/^size .*/size ${W%x*} ${W#*x}/" tests/cube_scenes/smoke.txt >"$OUT/scene.txt"
# shellcheck disable=SC2086
build/cube-bench scene $HWF $R "$OUT/scene.txt" "$OUT/shots" | tee -a "$OUT/perf.txt"
echo "load after: $(cut -d' ' -f1-3 /proc/loadavg)" >>"$OUT/system.txt"
echo "results in $OUT (frames.csv: one row per size, faces and quality; p95 above the refresh period means the cube steps down)"
