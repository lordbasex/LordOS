#!/bin/sh
# gen.sh <drivers/mac/audio/upstream> > cs8409-answers.h — the chip's recorded answers ({node, verb, parameter, value})
# from the "expected" values in the project's own sources. The AFG's (node 1) are not there: these are its known ones.
set -eu
cat <<'C'
{ 0x01, AC_VERB_PARAMETERS, 0x04, 0x00020046 }, { 0x01, AC_VERB_PARAMETERS, 0x05, 0x00000101 },
{ 0x01, AC_VERB_PARAMETERS, 0x0a, 0x001e01f5 }, { 0x01, AC_VERB_PARAMETERS, 0x0b, 0x00000001 },
{ 0x01, AC_VERB_PARAMETERS, 0x0f, 0x8000000f }, { 0x01, AC_VERB_PARAMETERS, 0x11, 0xc0000008 },
{ 0x47, AC_VERB_PARAMETERS, 0x09, 0x00f00040 },
C
cat "$1"/patch_cirrus_*84*.h | grep -oE 'snd_hda_codec_read_check\(codec, 0x[0-9a-f]+, 0, AC_VERB_(PARAMETERS|GET_CONNECT_LIST|GET_CONFIG_DEFAULT), 0x[0-9a-f]+, 0x[0-9a-f]+' |
    sed -E 's/.*\(codec, (0x[0-9a-f]+), 0, (AC_VERB_[A-Z_]+), 0x0*([0-9a-f]+), (0x[0-9a-f]+)$/\1 \2 \3 \4/' | sort -u |
    awk '$1 != "0x01" && !s[$1 $2 $3]++ { printf "{ %s, %s, 0x%s, %s },\n", $1, $2, $3, $4 }'
