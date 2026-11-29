#!/bin/sh
# build-model-debs.sh — the Real-ESRGAN model packages for lord-upscale (docs/AI.md "Image"; docs/RELEASING.md,
# "AI image models"), built on the maintainer's machine from upstream's own files:
#
#   sh tools/upscale/build-model-debs.sh <work folder> <output folder> <version: YYYY.MM.DD[.N]>
#
#   lordos-ai-esrgan-x4         /usr/share/lordos/ai/esrgan/realesrgan-x4plus.{param,bin}        (general pictures)
#   lordos-ai-esrgan-x4-anime   /usr/share/lordos/ai/esrgan/realesrgan-x4plus-anime.{param,bin}  (drawings, anime)
#
# 1. The weights are xinntao/Real-ESRGAN's official release files (BSD-3-Clause), downloaded over HTTPS into
#    <work folder>/src (kept and reused when intact) and checked against the SHA-256 pinned below: a file that doesn't
#    match is refused. The prebuilt realesrgan-ncnn-vulkan program and its models are never used.
# 2. tools/upscale/esrgan2ncnn.py converts each one to ncnn's format (half-float weights) with a reader that runs no
#    code from the file (a .pth is a Python pickle; see the script).
# 3. tests/upscale_model_check.py runs each converted model through the real lord-upscale on the processor and
#    compares it with a NumPy forward pass of the original weights; a model that doesn't match is not packaged. This
#    needs server/build/lord-upscale and server/build/upscale-run (sh tools/upscale/fetch-ncnn.sh; make -C server).
# 4. Two Architecture: all packages, reproducible (SOURCE_DATE_EPOCH from the version's date, files owned by root),
#    with upstream's license and where every byte came from in /usr/share/doc/<package>/copyright.
# Needs: curl, python3 with python3-numpy, dpkg-deb. No PyTorch.
set -eu
WORK=${1:?usage: build-model-debs.sh <work folder> <output folder> <version>}
OUT=${2:?usage: build-model-debs.sh <work folder> <output folder> <version>}
VERSION=${3:?usage: build-model-debs.sh <work folder> <output folder> <version>}
echo "$VERSION" | grep -Eq '^[0-9]{4}\.[0-9]{2}\.[0-9]{2}(\.[0-9]{1,2})?$' || { echo "build-model-debs.sh: version is YYYY.MM.DD[.N]" >&2; exit 2; }
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
RUN="$ROOT/server/build/upscale-run"
HELPER="$ROOT/server/build/lord-upscale"
[ -x "$RUN" ] && [ -x "$HELPER" ] || { echo "build-model-debs.sh: needs server/build/lord-upscale and upscale-run (fetch-ncnn.sh; make -C server)" >&2; exit 1; }
python3 -I -c 'import numpy' || { echo "build-model-debs.sh: needs python3-numpy" >&2; exit 1; }

# id | package | upstream file | release URL | SHA-256 | what it's for
MODELS="x4plus|lordos-ai-esrgan-x4|RealESRGAN_x4plus.pth|https://github.com/xinntao/Real-ESRGAN/releases/download/v0.1.0/RealESRGAN_x4plus.pth|4fa0d38905f75ac06eb49a7951b426670021be3018265fd191d2125df9d682f1|photos and general pictures
x4plus-anime|lordos-ai-esrgan-x4-anime|RealESRGAN_x4plus_anime_6B.pth|https://github.com/xinntao/Real-ESRGAN/releases/download/v0.2.2.4/RealESRGAN_x4plus_anime_6B.pth|f872d837d3c90ed2e05227bed711af5671a6fd1c9f7d7e91c911a61f155e99da|drawings, anime and illustrations"

mkdir -p "$WORK/src" "$WORK/ncnn" "$OUT"
EPOCH=$(date -u -d "$(echo "$VERSION" | cut -d. -f1-3 | tr . -)" +%s)
echo "$MODELS" | while IFS='|' read -r id pkg file url sha what; do
    src="$WORK/src/$file"
    if ! { [ -s "$src" ] && echo "$sha  $src" | sha256sum -c --quiet - 2>/dev/null; }; then
        curl -fsSL --proto '=https' --tlsv1.2 --retry 3 -o "$src.part" "$url"
        echo "$sha  $src.part" | sha256sum -c --quiet - || { echo "$file: wrong SHA-256 (pinned $sha)" >&2; rm -f "$src.part"; exit 1; }
        mv "$src.part" "$src"
    fi
    python3 -I "$ROOT/tools/upscale/esrgan2ncnn.py" "$src" "$WORK/ncnn/realesrgan-$id.param" "$WORK/ncnn/realesrgan-$id.bin"
    python3 -I "$ROOT/server/tests/upscale_model_check.py" "$RUN" "$HELPER" "$WORK/ncnn" "$src" "$id"
    R=$(mktemp -d)
    D="$R/usr/share/lordos/ai/esrgan"
    mkdir -p "$D" "$R/usr/share/doc/$pkg" "$R/DEBIAN"
    install -m 644 "$WORK/ncnn/realesrgan-$id.param" "$WORK/ncnn/realesrgan-$id.bin" "$D/"
    psha=$(sha256sum "$D/realesrgan-$id.param" | cut -d' ' -f1)
    bsha=$(sha256sum "$D/realesrgan-$id.bin" | cut -d' ' -f1)
    {
        echo "Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/"
        echo "Upstream-Name: Real-ESRGAN ($file)"
        echo "Source: $url"
        echo "Comment: Packaged by LordOS (https://lordos.org) for lord-upscale, the confined helper behind \"Enhance"
        echo " image (x4)\" in Files and Settings -> AI -> Image. The weights are upstream's official release file"
        echo " $file (SHA-256 $sha), converted unchanged to ncnn's format (weights stored as half floats) by"
        echo " LordOS's tools/upscale/esrgan2ncnn.py and checked against a NumPy forward pass of the original"
        echo " weights (server/tests/upscale_model_check.py). realesrgan-$id.param SHA-256 $psha;"
        echo " realesrgan-$id.bin SHA-256 $bsha."
        echo
        echo "Files: *"
        echo "Copyright: 2021, Xintao Wang"
        echo "License: BSD-3-Clause"
        sed 's/^$/./; s/^/ /' "$ROOT/tools/upscale/LICENSE-Real-ESRGAN.txt"
    } > "$R/usr/share/doc/$pkg/copyright"
    chmod 644 "$R/usr/share/doc/$pkg/copyright"
    size=$(du -sk --apparent-size "$R/usr" | cut -f1)
    cat > "$R/DEBIAN/control" <<C
Package: $pkg
Version: $VERSION
Architecture: all
Section: graphics
Priority: optional
Maintainer: LordOS <lordos@lordos.org>
Installed-Size: $size
Enhances: lordos
Homepage: https://lordos.org
Description: Real-ESRGAN $id model for LordOS's image enhancement
 Real-ESRGAN ($file, BSD-3-Clause, github.com/xinntao/Real-ESRGAN) in ncnn's
 format, for $what. LordOS's confined lord-upscale helper uses it to enlarge
 a picture four times (Files: right-click -> Lumo -> Enhance image), on the
 graphics card through Vulkan or on the processor, without network.
C
    find "$R" -type d -exec chmod 755 {} +
    find "$R" -exec touch -h -d "@$EPOCH" {} +
    deb="$OUT/${pkg}_${VERSION}_all.deb"
    SOURCE_DATE_EPOCH=$EPOCH dpkg-deb --root-owner-group -Zxz --build "$R" "$deb" >/dev/null
    rm -rf "$R"
    echo "$deb"
done
