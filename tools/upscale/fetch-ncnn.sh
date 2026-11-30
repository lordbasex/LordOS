#!/bin/sh
# fetch-ncnn.sh — ncnn (BSD-3-Clause, github.com/Tencent/ncnn) at the one release LordOS was tested with, into
# third_party/ncnn (ignored by git). Only lord-upscale links it, statically (docs/AI.md "Image"; AGENTS.md
# "lord-upscale"); server/mk/upscale.mk builds it with Vulkan (glslang and ncnn's own Vulkan header, both inside the
# release's full source; the Vulkan loader is dlopen'd at run time) and ncnn's own small OpenMP runtime. The release's
# "full source" zip is checked against the SHA-256 below: a different file is refused. Debian 13 has no ncnn package.
# Usage: sh tools/upscale/fetch-ncnn.sh   (network; the image builders run it before make)
#        NCNN_ZIP=/path/ncnn-20261020-full-source.zip sh tools/upscale/fetch-ncnn.sh   (an already downloaded copy)
set -eu
TAG=20261020
SHA256=699d9acc67489eee0993a551ca1ebc247bbf0f4e33babe1dec810e6a9a52b988
URL=https://github.com/Tencent/ncnn/releases/download/$TAG/ncnn-$TAG-full-source.zip
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
DIR="$ROOT/third_party/ncnn"
if [ -f "$DIR/.lordos-ncnn" ] && [ "$(cat "$DIR/.lordos-ncnn")" = "$TAG $SHA256" ]; then echo "ncnn $TAG already there"; exit 0; fi
command -v unzip >/dev/null 2>&1 || { echo "fetch-ncnn.sh: needs unzip" >&2; exit 1; }
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
if [ -n "${NCNN_ZIP:-}" ]; then cp "$NCNN_ZIP" "$TMP/src.zip"
else curl -fsSL --proto '=https' --tlsv1.2 -o "$TMP/src.zip" "$URL"; fi
echo "$SHA256  $TMP/src.zip" | sha256sum -c --quiet - || { echo "fetch-ncnn.sh: the zip's SHA-256 is not $SHA256" >&2; exit 1; }
mkdir "$TMP/x"
unzip -q "$TMP/src.zip" -d "$TMP/x"
# the zip holds the tree at its top level (CMakeLists.txt, src/, glslang/), or under one folder
SRC="$TMP/x"
[ -f "$SRC/CMakeLists.txt" ] || SRC=$(find "$TMP/x" -mindepth 1 -maxdepth 1 -type d | head -1)
[ -f "$SRC/CMakeLists.txt" ] && [ -f "$SRC/src/c_api.h" ] && [ -f "$SRC/glslang/CMakeLists.txt" ] || { echo "fetch-ncnn.sh: not ncnn's full source" >&2; exit 1; }
rm -rf "$DIR"
mkdir -p "$(dirname "$DIR")"
mv "$SRC" "$DIR"
echo "$TAG $SHA256" > "$DIR/.lordos-ncnn"
echo "ncnn $TAG in third_party/ncnn"
