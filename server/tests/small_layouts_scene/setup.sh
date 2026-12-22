#!/bin/sh
# setup.sh HOME — 400 files with "m0" in their name: more than the 300 a search in Files shows.
mkdir -p "$1/Muchos" && cd "$1/Muchos" && seq -f 'm%05g.dat' 0 399 | xargs touch
