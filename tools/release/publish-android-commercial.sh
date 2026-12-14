#!/usr/bin/env bash
# Publishes the Store's signed Android vendor-apps list ("Comerciales"; LordOS-bridge
# docs/proto/store-commercial-design.md §2, server/src/droidstore/acomm.h) on lordos.org, where lord-fetch's FQ_ACOMM
# job reads it: android/commercial-<arch>.json and android/commercial-<arch>.json.sig.
#
#   tools/release/publish-android-commercial.sh <commercial-<arch>.json> [<its .sig>]
#
# The list is built unsigned by LordOS-bridge's tools/commercial/run-sandboxed.sh and signed afterwards by the release
# key holder with tools/commercial/sign.sh, from a shell of their own. Here, before anything is uploaded: the signature
# is checked with tools/release/lordos-release.pub.pem, and the list's kind, arch and sdk with what this LordOS accepts
# (acomm.h AC_SDK: a list for another Android level names other signers and lord-server would refuse it anyway).
# lord-server verifies the signature again in C with the key compiled in, so this site is not trusted for anything.
# Both files are revalidated on every visit. tools/web/deploy.sh never uploads or deletes android/commercial-*.
# The profile, bucket and distribution come from tools/web/aws-env.sh, like deploy.sh.
set -euo pipefail

list=${1:?usage: publish-android-commercial.sh <commercial-<arch>.json> [<its .sig>]}
sig=${2:-$list.sig}
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
pub=$ROOT/tools/release/lordos-release.pub.pem
[ -f "$list" ] && [ -f "$sig" ] || { echo "no $list and $sig" >&2; exit 1; }
command -v openssl >/dev/null || { echo "openssl is needed" >&2; exit 1; }
command -v python3 >/dev/null || { echo "python3 is needed" >&2; exit 1; }
sdk=$(sed -n 's/^#define AC_SDK \([0-9]*\)$/\1/p' "$ROOT/server/src/droidstore/acomm.h")
[ -n "$sdk" ] || { echo "can't read AC_SDK from server/src/droidstore/acomm.h" >&2; exit 1; }

tmp=$(mktemp -d)
trap 'rm -f "$tmp"/*; rmdir "$tmp"' EXIT
base64 -d < "$sig" > "$tmp/sig.bin" 2>/dev/null || base64 -D < "$sig" > "$tmp/sig.bin"
openssl pkeyutl -verify -pubin -inkey "$pub" -rawin -in "$list" -sigfile "$tmp/sig.bin" >/dev/null ||
    { echo "$sig does not verify with $pub: not uploading" >&2; exit 1; }
arch=$(python3 -I - "$list" "$sdk" <<'EOF'
import json, sys
d = json.load(open(sys.argv[1], 'rb'))
if d.get('format') != 1 or d.get('kind') != 'lordos-android-commercial':
    sys.exit('not a commercial list (format / kind)')
if d.get('arch') not in ('amd64', 'arm64'):
    sys.exit('unknown arch %r' % d.get('arch'))
if d.get('sdk') != int(sys.argv[2]):
    sys.exit('the list is for sdk %r, this LordOS accepts %s (acomm.h AC_SDK)' % (d.get('sdk'), sys.argv[2]))
print(d['arch'])
EOF
)
[ "$(basename "$list")" = "commercial-$arch.json" ] || { echo "the file is named $(basename "$list"), its arch says commercial-$arch.json" >&2; exit 1; }
seq=$(sed -n 's/^ "sequence": \([0-9]*\),$/\1/p' "$list")

. "$ROOT/tools/web/aws-env.sh"
lordos_aws_env LORDOS_AWS_PROFILE LORDOS_S3_BUCKET LORDOS_CF_DISTRIBUTION
aws() { command aws --profile "$LORDOS_AWS_PROFILE" "$@"; }

dest="s3://$LORDOS_S3_BUCKET/android"
# the signature first: until the list itself changes, the old list with a new .sig fails closed in lord-server
aws s3 cp "$sig" "$dest/commercial-$arch.json.sig" --cache-control "no-cache" --content-type "text/plain; charset=utf-8" --only-show-errors
aws s3 cp "$list" "$dest/commercial-$arch.json" --cache-control "no-cache" --content-type "application/json" --only-show-errors
id=$(aws cloudfront create-invalidation --distribution-id "$LORDOS_CF_DISTRIBUTION" --paths "/android/commercial-*" --query Invalidation.Id --output text)

# what the site now serves: the same bytes
if command -v curl >/dev/null; then
    sleep 5
    curl -fsS "https://lordos.org/android/commercial-$arch.json" -o "$tmp/served.json"
    curl -fsS "https://lordos.org/android/commercial-$arch.json.sig" -o "$tmp/served.sig"
    if cmp -s "$list" "$tmp/served.json" && cmp -s "$sig" "$tmp/served.sig"; then
        echo "lordos.org serves android/commercial-$arch.json (sequence $seq) and its .sig (invalidation $id)"
    else
        echo "uploaded (invalidation $id), but lordos.org still serves other bytes: check again once the invalidation is done" >&2
    fi
else
    echo "uploaded android/commercial-$arch.json (sequence $seq) and its .sig (invalidation $id)"
fi
