#!/bin/sh
# fetch-whispercpp.sh — whisper.cpp (MIT, github.com/ggml-org/whisper.cpp) at the one commit LordOS was tested with (the
# v1.9.5 release, the same one apt/recipes/whisper.cpp builds for the Store), into third_party/whispercpp (ignored by
# git). Only lord-stt links it (docs/VOICE.md "Dictation"); server/mk/stt.mk builds just the library, CPU only, with
# every x86-64 CPU variant as a backend module picked when it starts. The commit id fixes the content: a different one
# is refused.
# Usage: sh tools/stt/fetch-whispercpp.sh   (network; the image builders run it before make)
set -eu
COMMIT=d1be6fde11ac6e0407606b4e42fe72d34add8037
URL=https://github.com/ggml-org/whisper.cpp.git
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
DIR="$ROOT/third_party/whispercpp"
if [ -d "$DIR/.git" ] && [ "$(git -C "$DIR" rev-parse HEAD 2>/dev/null)" = "$COMMIT" ]; then echo "whisper.cpp $COMMIT already there"; exit 0; fi
rm -rf "$DIR"
mkdir -p "$DIR"
git -C "$DIR" init -q
git -C "$DIR" remote add origin "$URL"
git -C "$DIR" fetch -q --depth 1 origin "$COMMIT"
git -C "$DIR" checkout -q FETCH_HEAD
[ "$(git -C "$DIR" rev-parse HEAD)" = "$COMMIT" ] || { echo "fetch-whispercpp.sh: got another commit" >&2; exit 1; }
echo "whisper.cpp $COMMIT in third_party/whispercpp"
