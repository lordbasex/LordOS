#!/bin/sh
# stt_test.sh — lord-stt (src/stt/lordstt.c) end to end, without lord-server: whisper.cpp's own sample ("ask not what
# your country can do for you") through sttrun.c exactly as lord-server sends a dictation, when a Whisper model is
# installed (/usr/share/lordos/ai/whisper, or LORDOS_STT_MODEL=<ggml file>); then every refusal (a bad request, an
# unknown language, an audio that isn't a sealed memfd, missing descriptors, an argument) and the confinement of a
# running lord-stt before it has read anything: seccomp filtering, no new privileges, no capabilities, not dumpable.
# Needs build/lord-stt (sh tools/stt/fetch-whispercpp.sh; make) and build/stt-run.
cd "$(dirname "$0")/.." || exit 2
[ -x build/lord-stt ] && [ -x build/stt-run ] || { echo "skipped: needs build/lord-stt (sh tools/stt/fetch-whispercpp.sh; make)"; exit 77; }
T=$(mktemp -d)
trap 'rm -rf "$T"; [ -n "$PID" ] && kill "$PID" 2>/dev/null' EXIT
fails=0
check() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fails=$((fails + 1)); fi; }

MODEL=${LORDOS_STT_MODEL:-}
[ -n "$MODEL" ] || for f in /usr/share/lordos/ai/whisper/ggml-base.bin /usr/share/lordos/ai/whisper/ggml-small.bin /usr/share/lordos/ai/whisper/ggml-large-v3-turbo-q5_0.bin; do
    [ -f "$f" ] && { MODEL=$f; break; }
done
SAMPLE=../third_party/whispercpp/samples/jfk.wav
if [ -n "$MODEL" ] && [ -f "$SAMPLE" ]; then
    build/stt-run build/lord-stt "$MODEL" "$SAMPLE" auto 4 > "$T/jfk.out" 2>&1
    check "the sample is heard (auto)" 'head -1 "$T/jfk.out" | grep -qx "ok en" && grep -qi "ask not what your country" "$T/jfk.out"'
    build/stt-run build/lord-stt "$MODEL" "$SAMPLE" en 2 > "$T/jfk2.out" 2>&1
    check "the sample is heard (en, 2 threads)" 'grep -qi "your country" "$T/jfk2.out"'
    # as a dictation: the sample twice with two seconds of room noise between, cut at the pauses (sttseg.c), each
    # piece written down as it ends, in order
    build/stt-run --pieces 2 build/lord-stt "$MODEL" "$SAMPLE" en 4 > "$T/pieces.out" 2>&1
    check "said twice with a pause: at least two pieces" '[ "$(sed -n "s/^pieces //p" "$T/pieces.out")" -ge 2 ]'
    check "both sayings are written, in order" '[ "$(grep -c "^piece .*[Yy]our country" "$T/pieces.out")" -ge 2 ] && ! grep -q "^error" "$T/pieces.out"'
    check "the first piece came before the second saying started" 'awk "/^piece 1 /{ok = (\$3 + \$4 < 14.5)} END{exit !ok}" "$T/pieces.out"'
else
    echo "skip transcription (no Whisper model: LORDOS_STT_MODEL=<ggml file> or the lordos-ai-whisper-* packages)"
    MODEL=$T/fake.bin
    head -c 4096 /dev/zero > "$MODEL"
fi

# refusals: lord-stt run by hand with plain files (never a sealed memfd, which only sttrun.c makes)
head -c 64000 /dev/zero > "$T/audio.raw"
: > "$T/text"
stt() { printf "$1" | build/lord-stt 3<"$MODEL" 4<"$T/audio.raw" 5<>"$T/text" 2>/dev/null; }
check "a request in capitals" 'stt "stt ES 4 16000\n" | grep -qx "error request"'
check "a request with no newline" 'stt "stt es 4 16000" | grep -qx "error request"'
check "too many threads" 'stt "stt es 64 16000\n" | grep -qx "error request"'
check "too many samples" 'stt "stt es 4 99999999\n" | grep -qx "error request"'
check "a request with a path" 'stt "stt ../etc 4 16000\n" | grep -qx "error request"'
check "an unknown language" 'stt "stt qq 4 16000\n" | grep -qx "error language"'
check "an audio that is not a sealed memfd" 'stt "stt es 4 16000\n" | grep -qx "error audio"'
check "missing descriptors: refused at once" 'printf "stt es 4 16000\n" | build/lord-stt >"$T/o" 2>/dev/null; [ $? -eq 2 ] && [ ! -s "$T/o" ]'
check "an argument: refused" 'printf "" | build/lord-stt --model /etc/shadow 3<"$MODEL" 4<"$T/audio.raw" 5<>"$T/text" >"$T/o2" 2>/dev/null; [ $? -eq 2 ]'
check "nothing written into the text file" '[ ! -s "$T/text" ]'

# confinement: a lord-stt waiting for its request has its sandbox on already
mkfifo "$T/req"
build/lord-stt <"$T/req" 3<"$MODEL" 4<"$T/audio.raw" 5<>"$T/text" >"$T/conf.out" 2>/dev/null &
PID=$!
exec 7>"$T/req"
i=0
while [ $i -lt 50 ] && ! grep -q "^Seccomp:[[:space:]]*2" "/proc/$PID/status" 2>/dev/null; do sleep 0.1; i=$((i + 1)); done
check "seccomp filtering" 'grep -q "^Seccomp:[[:space:]]*2" /proc/$PID/status'
check "no new privileges" 'grep -q "^NoNewPrivs:[[:space:]]*1" /proc/$PID/status'
check "no capabilities" 'grep -q "^CapEff:[[:space:]]*0000000000000000" /proc/$PID/status'
check "not dumpable (its /proc is root's: no ptrace, no core)" '[ "$(stat -c %u /proc/$PID/fd 2>/dev/null)" = 0 ]'
exec 7>&-
wait "$PID" 2>/dev/null
PID=
check "a closed request pipe ends it with an answer" 'grep -qx "error request" "$T/conf.out"'

[ $fails -eq 0 ] && echo "stt-test: all passed" || echo "stt-test: $fails failed"
[ $fails -eq 0 ]
