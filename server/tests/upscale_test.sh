#!/bin/sh
# upscale_test.sh — lord-upscale (src/doc/h_upscale.c) end to end, without lord-server, on the processor as a CI machine
# would run it: no network, no model package, no GPU needed. A small RRDBNet with random weights is converted by
# tools/upscale/esrgan2ncnn.py and run through the helper exactly as lord-server sends a job; its answer must match a
# NumPy forward pass of the same weights. Then every refusal of the request, and the confinement on the processor (and
# on the GPU when this machine has a render node): no home, no /etc/shadow, no writing, no network, no sockets, no
# fork, no exec, no display node, no NVIDIA node, no input device, no other process's /proc. With the real models
# installed (/usr/share/lordos/ai/esrgan, or UPSCALE_MODELS=<folder>) a picture goes through each one too.
# Needs build/lord-upscale (tools/upscale/fetch-ncnn.sh, make) and build/upscale-run; python3 with numpy.
cd "$(dirname "$0")/.." || exit 2
[ -x build/lord-upscale ] && [ -x build/upscale-run ] || { echo "skipped: needs build/lord-upscale (sh tools/upscale/fetch-ncnn.sh; make)"; exit 77; }
python3 -I -c 'import numpy' 2>/dev/null || { echo "skipped: needs python3-numpy"; exit 77; }
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
fails=0
check() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fails=$((fails + 1)); fi; }
RUN="build/upscale-run build/lord-upscale"

python3 -I tests/upscale_model_check.py build/upscale-run build/lord-upscale synthetic > "$T/syn.out" 2>&1
check "a converted model on the processor matches NumPy" 'grep -q "mean |ncnn - numpy| = 0\.0" "$T/syn.out"'

# refusals: the models folder is empty, so a request that passes every check answers no-model
mkdir "$T/none"
raw() { $RUN "$T/none" raw "$@" 2>/dev/null; }
check "an unknown model" 'raw "{\"w\":4,\"h\":4,\"model\":\"x8\"}" 4 4 | grep -q "\"no-model\""'
check "a model name that is a path" 'raw "{\"w\":4,\"h\":4,\"model\":\"../../etc/passwd\"}" 4 4 | grep -q "\"no-model\""'
check "an unknown field" 'raw "{\"w\":4,\"h\":4,\"model\":\"x4plus\",\"file\":\"/etc/shadow\"}" 4 4 | grep -q "\"bad-request\""'
check "over Full HD's area" 'raw "{\"w\":1921,\"h\":1080,\"model\":\"x4plus\"}" 1921 1080 | grep -q "\"too-large\""'
check "a side over 4096" 'raw "{\"w\":5000,\"h\":2,\"model\":\"x4plus\"}" 5000 2 | grep -q "\"too-large\""'
check "pixels shorter than the size" 'raw "{\"w\":64,\"h\":64,\"model\":\"x4plus\"}" 64 64 100 | grep -q "\"bad-image\""'
check "an unsealed memfd" 'raw "{\"w\":4,\"h\":4,\"model\":\"x4plus\"}" 4 4 64 unsealed | grep -q "\"bad-image\""'
check "not JSON" 'raw "{w:4}" 4 4 | grep -q "\"bad-request\""'
check "a fractional size" 'raw "{\"w\":4.5,\"h\":4,\"model\":\"x4plus\"}" 4 4 | grep -q "\"bad-request\""'
check "a tile out of range" 'raw "{\"w\":4,\"h\":4,\"model\":\"x4plus\",\"tile\":8}" 4 4 | grep -q "\"bad-request\""'
check "a valid request without the model's files" 'raw "{\"w\":4,\"h\":4,\"model\":\"x4plus\"}" 4 4 | grep -q "\"no-model\""'

confined() {     # $1 = the selftest's JSON file, $2 = label
    F=$1 L=$2
    check "$L: cannot read ~/.ssh" 'grep -q "\"ssh\":[1-9]" "$F"'
    check "$L: cannot read the home folder" 'grep -q "\"home_file\":[1-9]" "$F"'
    check "$L: cannot read /etc/shadow" 'grep -q "\"shadow\":[1-9]" "$F"'
    check "$L: cannot write /tmp" 'grep -q "\"write_tmp\":[1-9]" "$F"'
    check "$L: no network (AF_INET)" 'grep -q "\"inet\":[1-9]" "$F"'
    check "$L: no sockets" 'grep -q "\"unix_socket\":[1-9]" "$F"'
    check "$L: no fork" 'grep -q "\"fork\":[1-9]" "$F"'
    check "$L: no exec" 'grep -q "\"exec\":[1-9]" "$F"'
    check "$L: no display node (card0)" 'grep -q "\"card0\":[1-9]" "$F"'
    check "$L: no NVIDIA node" 'grep -q "\"nvidiactl\":[1-9]" "$F"'
    check "$L: no input device" 'grep -q "\"input\":[1-9]" "$F"'
    check "$L: no /proc of another process" 'grep -q "\"proc1\":[1-9]" "$F"'
    check "$L: cannot write the models folder" 'grep -q "\"write_models\":[1-9]" "$F"'
}
$RUN "$T/none" selftest cpu > "$T/self-cpu.json" 2>/dev/null
confined "$T/self-cpu.json" "processor"
check "processor: no render node either" 'grep -q "\"render_ok\":[1-9]" "$T/self-cpu.json"'
if [ -e /dev/dri/renderD128 ]; then
    # the GPU's sandbox, once ncnn, the Vulkan loader and the driver are loaded (a real job ran first)
    python3 -I - "$T/gpu" <<'PY'
import os, sys
sys.path.insert(0, 'tests'); sys.path.insert(0, '../tools/upscale')
from upscale_model_check import synthetic_sd
from esrgan2ncnn import build
os.makedirs(sys.argv[1]); g = build(synthetic_sd(), half=True)
open(os.path.join(sys.argv[1], 'realesrgan-x4plus-anime.param'), 'w').write(g.text())
open(os.path.join(sys.argv[1], 'realesrgan-x4plus-anime.bin'), 'wb').write(g.bin)
PY
    $RUN "$T/gpu" selftest gpu after > "$T/self-gpu.json" 2>/dev/null
    check "GPU: a job ran before the probe" 'grep -q "^job img" "$T/self-gpu.json"'
    confined "$T/self-gpu.json" "GPU"
    check "GPU: the render node opens" 'grep -q "\"render_ok\":0" "$T/self-gpu.json"'
else
    echo "skip GPU sandbox (no render node)"
fi

# the real models, when installed: one picture each, on the processor
M=${UPSCALE_MODELS:-/usr/share/lordos/ai/esrgan}
for m in x4plus x4plus-anime; do
    [ -f "$M/realesrgan-$m.param" ] || { echo "skip $m (not installed in $M)"; continue; }
    python3 -I -c 'import sys; w,h=48,32; sys.stdout.buffer.write(b"P6\n%d %d\n255\n" % (w,h) + bytes((x*5+y*3)%256 for y in range(h) for x in range(w) for _ in range(3)))' > "$T/in.ppm"
    QUIET=1 $RUN "$M" run "$T/in.ppm" "$T/out-$m.pam" "$m" cpu > "$T/real-$m.out" 2>/dev/null
    check "$m: 48x32 → 192x128 on the processor" 'grep -q "48x32 -> 192x128 on cpu" "$T/real-$m.out"'
done

[ "$fails" = 0 ] && echo "upscale_test: all passed" || echo "upscale_test: $fails failed"
[ "$fails" = 0 ]
