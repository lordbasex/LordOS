#!/bin/sh
# build-model-debs.sh — the Whisper model packages for lord-stt (docs/VOICE.md "Dictation"; docs/RELEASING.md, "AI
# models"), built on the maintainer's machine from upstream's own files:
#
#   sh tools/stt/build-model-debs.sh <work folder> <output folder> <version: YYYY.MM.DD[.N]>
#
#   lordos-ai-whisper-base    /usr/share/lordos/ai/whisper/ggml-base.bin                (148 MB, fast)
#   lordos-ai-whisper-small   /usr/share/lordos/ai/whisper/ggml-small.bin               (488 MB, recommended)
#   lordos-ai-whisper-turbo   /usr/share/lordos/ai/whisper/ggml-large-v3-turbo-q5_0.bin (574 MB, the most accurate)
#
# 1. The files are whisper.cpp's own ggml conversions of OpenAI's Whisper weights (MIT), downloaded over HTTPS from
#    huggingface.co/ggerganov/whisper.cpp at the revision pinned below into <work folder>/src (kept and reused when
#    intact) and checked against the SHA-256 pinned below: a file that doesn't match is refused. Nothing is converted.
# 2. Each one is run through the real lord-stt (server/build/lord-stt, server/build/stt-run) on whisper.cpp's own
#    sample (third_party/whispercpp/samples/jfk.wav); a model that doesn't hear "ask not what your country" is not
#    packaged. This needs sh tools/stt/fetch-whispercpp.sh and make -C server.
# 3. Architecture: all packages, reproducible (SOURCE_DATE_EPOCH from the version's date, files owned by root), with
#    upstream's licenses and where every byte came from in /usr/share/doc/<package>/copyright.
# Needs: curl, dpkg-deb.
set -eu
WORK=${1:?usage: build-model-debs.sh <work folder> <output folder> <version>}
OUT=${2:?usage: build-model-debs.sh <work folder> <output folder> <version>}
VERSION=${3:?usage: build-model-debs.sh <work folder> <output folder> <version>}
echo "$VERSION" | grep -Eq '^[0-9]{4}\.[0-9]{2}\.[0-9]{2}(\.[0-9]{1,2})?$' || { echo "build-model-debs.sh: version is YYYY.MM.DD[.N]" >&2; exit 2; }
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
RUN="$ROOT/server/build/stt-run"
HELPER="$ROOT/server/build/lord-stt"
SAMPLE="$ROOT/third_party/whispercpp/samples/jfk.wav"
[ -x "$RUN" ] && [ -x "$HELPER" ] && [ -f "$SAMPLE" ] || { echo "build-model-debs.sh: needs server/build/lord-stt and stt-run (fetch-whispercpp.sh; make -C server)" >&2; exit 1; }

# huggingface.co/ggerganov/whisper.cpp at this revision (the files are Git LFS objects named by their SHA-256)
REV=5359861c739e955e79d9a303bcbc70fb988958b1
# package | file | bytes | SHA-256 | what it's for
MODELS="lordos-ai-whisper-base|ggml-base.bin|147951465|60ed5bc3dd14eea856493d334349b405782ddcaf0028d4b5df4088345fba2efe|fast dictation on any computer
lordos-ai-whisper-small|ggml-small.bin|487601967|1be3a9b2063867b937e64e2ec7483364a79917e157fa98c5d94b5c1fffea987b|dictation in every language, the recommended model
lordos-ai-whisper-turbo|ggml-large-v3-turbo-q5_0.bin|574041195|394221709cd5ad1f40c46e6031ca61bce88931e6e088c188294c6d5a55ffa7e2|the most accurate dictation, for computers with 2 GB of memory to spare"

mkdir -p "$WORK/src" "$OUT"
EPOCH=$(date -u -d "$(echo "$VERSION" | cut -d. -f1-3 | tr . -)" +%s)
echo "$MODELS" | while IFS='|' read -r pkg file bytes sha what; do
    src="$WORK/src/$file"
    url="https://huggingface.co/ggerganov/whisper.cpp/resolve/$REV/$file"
    if ! { [ -s "$src" ] && echo "$sha  $src" | sha256sum -c --quiet - 2>/dev/null; }; then
        curl -fsSL --proto '=https' --tlsv1.2 --retry 3 -o "$src.part" "$url"
        [ "$(stat -c %s "$src.part")" = "$bytes" ] || { echo "$file: wrong size (pinned $bytes)" >&2; rm -f "$src.part"; exit 1; }
        echo "$sha  $src.part" | sha256sum -c --quiet - || { echo "$file: wrong SHA-256 (pinned $sha)" >&2; rm -f "$src.part"; exit 1; }
        mv "$src.part" "$src"
    fi
    "$RUN" "$HELPER" "$src" "$SAMPLE" en 4 > "$WORK/$file.check" 2>&1 || true
    grep -qi "ask not what your country" "$WORK/$file.check" || { echo "$file: lord-stt didn't hear the sample:" >&2; cat "$WORK/$file.check" >&2; exit 1; }
    R=$(mktemp -d)
    D="$R/usr/share/lordos/ai/whisper"
    mkdir -p "$D" "$R/usr/share/doc/$pkg" "$R/DEBIAN"
    install -m 644 "$src" "$D/$file"
    {
        echo "Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/"
        echo "Upstream-Name: Whisper ($file)"
        echo "Source: $url"
        echo "Comment: Packaged by LordOS (https://lordos.org) for lord-stt, the confined helper behind dictation"
        echo " (Mail's Dictate; Settings -> AI -> Ear). The file is whisper.cpp's own ggml conversion of OpenAI's"
        echo " Whisper weights, unchanged (SHA-256 $sha), checked by running it through lord-stt on whisper.cpp's"
        echo " sample recording."
        echo
        echo "Files: *"
        echo "Copyright: 2022, OpenAI (the Whisper weights); 2023-2026, The ggml authors (the ggml conversion)"
        echo "License: MIT"
        sed 's/^$/./; s/^/ /' "$ROOT/third_party/whispercpp/LICENSE"
    } > "$R/usr/share/doc/$pkg/copyright"
    chmod 644 "$R/usr/share/doc/$pkg/copyright"
    size=$(du -sk --apparent-size "$R/usr" | cut -f1)
    cat > "$R/DEBIAN/control" <<C
Package: $pkg
Version: $VERSION
Architecture: all
Section: sound
Priority: optional
Maintainer: LordOS <lordos@lordos.org>
Installed-Size: $size
Enhances: lordos
Homepage: https://lordos.org
Description: Whisper speech recognition model for LordOS's dictation
 OpenAI's Whisper ($file, MIT, through whisper.cpp) for $what.
 LordOS's confined lord-stt helper uses it to turn what is dictated into
 text (Mail: Dictate), on the processor, without network.
C
    find "$R" -type d -exec chmod 755 {} +
    find "$R" -exec touch -h -d "@$EPOCH" {} +
    deb="$OUT/${pkg}_${VERSION}_all.deb"
    SOURCE_DATE_EPOCH=$EPOCH dpkg-deb --root-owner-group -Zxz --build "$R" "$deb" >/dev/null
    rm -rf "$R"
    echo "$deb"
done
