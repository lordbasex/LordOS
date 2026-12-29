#!/bin/sh
# PICTURES ONLY: puts the scene's invented Privacy page in a throwaway copy of the tree, never in a checkout.
# prepare.sh COPY   (then build its theme and run run.sh there)
C=$(cd "${1:?the copy}" && pwd) || exit 1
[ -e "$C/.git" ] && { echo "$C is a checkout, not a copy" >&2; exit 1; }
cp "$(dirname "$0")/Privacy.jsx" "$C/apps/settings/Privacy.jsx"
