#!/bin/sh
# fetch-voices.sh — downloads what the voice packages are built from (docs/VOICE.md, phase 3), on the maintainer's
# machine, once per new set of models:
#
#   tools/voice/fetch-voices.sh <source folder>
#
#   <lang>/hd/{model.safetensors,tokenizer.model,embeddings/<voice>.safetensors}  Kyutai's 24-layer models (gated:
#       accept the conditions at https://huggingface.co/kyutai/pocket-tts and keep a read token in
#       ~/.cache/huggingface/token; LordOS's users never need one: they download LordOS's packages)
#   <lang>/standard.gguf, <lang>/embeddings/<voice>.safetensors  audio.cpp's Q8_0 conversions (audio-cpp/audio.cpp-gguf)
#   <lang>/standard/{model.safetensors,tokenizer.model,embeddings/<voice>.safetensors}  Kyutai's own 6-layer model, for
#       a language audio.cpp publishes no GGUF of (Dutch: the catalog's standardDir)
#
# Only sdk/voicecatalog.js's voices, from the revisions named there. Each file is checked against the SHA-256 written
# there, never against one Hugging Face gives (GitHub #635); a file already there and intact is kept. Then tools/voice/make-previews.sh and tools/voice/mkdeb-voice.mjs.
set -eu
OUT=${1:?usage: fetch-voices.sh <source folder>}
[ -f sdk/voicecatalog.js ] || { echo "fetch-voices.sh: run from the repository root" >&2; exit 1; }
TOKEN=$HOME/.cache/huggingface/token
[ -r "$TOKEN" ] || { echo "no Hugging Face token at $TOKEN (see the header)" >&2; exit 1; }
H=$(mktemp); chmod 600 "$H"; trap 'rm -f "$H"' EXIT
printf 'Authorization: Bearer %s\n' "$(cat "$TOKEN")" > "$H"
LIST=$(node --input-type=module -e "const c = await import('./sdk/voicecatalog.js');
for (const f of c.voiceFiles()) { if (!/^[0-9a-f]{64}\$/.test(f.sha256 || '')) throw new Error('no SHA-256 for ' + f.file); console.log([f.file, f.repo, f.revision, f.path, f.sha256].join(' ')); }")

get() { # url, destination, expected sha256
    if [ -s "$2" ] && echo "$3  $2" | sha256sum -c --quiet - 2>/dev/null; then return 0; fi
    mkdir -p "$(dirname "$2")"
    curl -sSfL --retry 3 -H @"$H" -o "$2.part" "$1"
    echo "$3  $2.part" | sha256sum -c --quiet - || { echo "$1: not the file sdk/voicecatalog.js names (wrong SHA-256)" >&2; rm -f "$2.part"; exit 1; }
    mv "$2.part" "$2"
}
echo "$LIST" | while read -r file repo rev path sum; do
    get "https://huggingface.co/$repo/resolve/$rev/$path" "$OUT/$file" "$sum"
done
echo "done: $(echo "$LIST" | wc -l) files"
