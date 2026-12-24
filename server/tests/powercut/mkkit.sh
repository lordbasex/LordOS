#!/bin/sh
# mkkit.sh OUT.tar.gz: run.sh with the programs it needs, as one folder "power-cuts". They are built here with the cut at closing switched on (E2E_CUT=1),
# which nothing that is shipped has. Run it from server/ on Debian 13
set -eu
OUT=${1:?where to put it}; cd "$(dirname "$0")/../.."
make -s build/safe-e2e build/lord-vault E2E_CUT=1
T=$(mktemp -d); K=$T/power-cuts; mkdir "$K"
cp tests/powercut/run.sh tests/powercut/es.txt tests/powercut/en.txt build/safe-e2e build/lord-vault "$K/"; chmod 755 "$K/run.sh"
tar czf "$OUT" --owner=0 --group=0 -C "$T" power-cuts
find "$T" -delete
