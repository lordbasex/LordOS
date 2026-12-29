#!/bin/sh
# setup.sh HOME — two files of passwords of the tests (made up), to be opened from outside, and one that isn't one
mkdir -p "$1/Keys" && cp tests/import/kx4-aes-argon2d.kdbx "$1/Keys/Work.kdbx" && cp tests/import/kx4-chacha-aeskdf.kdbx "$1/Keys/Family.kdbx" && echo "no" >"$1/Keys/Damaged.kdbx"
