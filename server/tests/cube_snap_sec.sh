#!/bin/sh
# cube_snap_sec.sh — the cube's snapshots can't be read (docs/CUBE.md "Snapshots"; AGENTS.md "The cube"). Static checks
# over the source, run from server/ by tests/run_suites.sh:
#
#   1. cube_snap_tex (the only way to a snapshot's texture) is named only by src/cube/snap.{c,h} and the prism pass
#      (src/gpu/cube*.c, src/cube/{prism,view}.c; src/cube/sstub.c's weak stand-in returns NULL): never by a capture, Hands, the broker, the remote desktop, a cast,
#      Wayland, or any lord.* native (src/ui/js_*.c).
#   2. Every function of gpu.c that calls glReadPixels refuses a no-readback texture or a frame that drew one, except
#      the GPU drag self-test (its own framebuffer of generated pixels), the test-only reader, which is compiled only
#      under LORD_GPU_SNAP_TEST, and gpu_offscreen_draw, which refuses any context with a display (G.offscreen).
#   3. LORD_GPU_SNAP_TEST is never defined for lord-server: only build/cube-snap-gpu-test's rule and the test program
#      build/cube-modifier-probe's (mk/cubeqa.mk) name it.
#   4. gpu_snap_compose tags the texture no-readback before it draws into it, and fills before it returns success.
#   5. lord.cube's snapshot call returns no pixels: js_cube.c (when present) names neither cube_snap_tex nor any
#      gpu_tex_read*.
#   6. Every other copy of the GPU's pixels that leaves the compositor goes through the checked functions: no other
#      file in src/ calls glReadPixels outside the separate contexts it is allowed in (Machines' dmaread.c, the
#      Studio's stgl.c), and neither of those can reach a GpuTex.
#   7. The guards are wired: the main loop ticks them, the session's lock/switch/logout frees snapshots, a theme change
#      frees them.
#   8. Theme code (official or community: the cube is open to community themes, maintainer 2026-12-06) can't reach a
#      snapshot or steer the guards: no lord.* native names the snapshot store's internals or a GPU read/compose call;
#      lord.cube.snapshot returns only a boolean; the guards' and the store's setup (hosts, closer, budget, the kill
#      switch's re-read) is called only by main.c (and tests); the person's press comes only from on_input (this
#      computer's devices); nothing in lord-server sets LORD_CUBE.
cd "$(dirname "$0")/.." || exit 1
bad=0
fail() { echo "FAILED: $*"; bad=1; }

# 1
users=$(grep -rln 'cube_snap_tex' src | grep -v -e '^src/cube/snap\.[ch]$' -e '^src/gpu/cube[a-z]*\.c$' -e '^src/cube/prism\.c$' -e '^src/cube/view\.c$' -e '^src/cube/sstub\.c$' || true)
[ -z "$users" ] || fail "cube_snap_tex named outside the snapshot store and the prism pass: $users"
if [ -f src/cube/sstub.c ] && grep -q 'cube_snap_tex' src/cube/sstub.c &&
   ! grep -q 'cube_snap_tex(int out, const char \*id) { (void)out; (void)id; return NULL; }' src/cube/sstub.c; then
    fail "sstub.c's stand-in for cube_snap_tex returns something"
fi
for d in src/hands src/media src/remote src/rdesk src/cast src/sec src/wl src/app; do
    if grep -rqE 'cube_snap_(tex|take)|CubeSnap\b' "$d" 2>/dev/null; then fail "$d names the cube's snapshots"; fi
done
if grep -lE 'cube_snap_tex' src/ui/js_*.c 2>/dev/null | grep -q .; then fail "a lord.* native names cube_snap_tex"; fi

# 2: function bodies of gpu.c with glReadPixels; each must test noread / frame_noread, or be an allowed one
awk '
    fn == "" && depth == 0 && /^[A-Za-z_].*\(/ && !/;[[:space:]]*$/ { fn = $0; body = ""; opened = 0 }
    fn != "" { body = body "\n" $0; o = gsub(/\{/, "{"); c = gsub(/\}/, "}"); depth += o - c; if (o > 0) opened = 1
        if (opened && depth == 0) {
            k = gsub(/glReadPixels\(/, "glReadPixels(", body); seen += k
            if (k && body !~ /noread/ && fn !~ /gdrag_pass|gpu_snap_test_read/ && !(fn ~ /gpu_offscreen_draw/ && body ~ /!G\.offscreen/)) print "unguarded: " fn
            fn = ""; body = ""
        } }
    END { print "seen " seen }
' src/gpu/gpu.c > "${TMPDIR:-/tmp}/cube_sec.$$" 2>&1
seen=$(sed -n 's/^seen //p' "${TMPDIR:-/tmp}/cube_sec.$$")
if grep -q '^unguarded' "${TMPDIR:-/tmp}/cube_sec.$$"; then fail "gpu.c reads pixels back without the no-readback check: $(grep '^unguarded' "${TMPDIR:-/tmp}/cube_sec.$$")"; fi
rm -f "${TMPDIR:-/tmp}/cube_sec.$$"
n=$(grep -c 'glReadPixels(' src/gpu/gpu.c)
[ "$n" = "$seen" ] || fail "gpu.c has $n glReadPixels calls but this test attributed $seen to functions"
grep -q 'if (G.frame_noread) return;' src/gpu/gpu.c || fail "read_back lost its frame_noread check"
awk '/^static void read_back\(/,/^}/' src/gpu/gpu.c | grep -q 'frame_noread' || fail "read_back (remote desktop) does not check frame_noread"
awk '/^void gpu_draw_uv\(/,/^}/' src/gpu/gpu.c | grep -q 'noread) G.frame_noread = 1' || fail "gpu_draw_uv does not mark the frame"
awk '/^int gpu_tex_bind\(/,/^}/' src/gpu/gpu.c | grep -q 'G.frame_noread = 1' || fail "gpu_tex_bind does not mark the frame"
awk '/^int gpu_frame_ex\(/,/^}/' src/gpu/gpu.c | grep -q 'G.frame_noread = 0' || fail "gpu_frame_ex does not start each frame unmarked"
for f in gpu_tex_read gpu_tex_read_rows gpu_frost_image frost_core; do
    awk "/^(static )?int $f\\(/,/^}/" src/gpu/gpu.c | head -4 | grep -q 'noread' || fail "$f does not refuse a no-readback texture"
done
# the test-only reader sits inside #ifdef LORD_GPU_SNAP_TEST
awk '/#ifdef LORD_GPU_SNAP_TEST/{on=1} /#endif/{on=0} /gpu_snap_test_read\(/{ if (!on) print }' src/gpu/gpu.c src/gpu/gpu.h | grep -q . &&
    fail "gpu_snap_test_read outside #ifdef LORD_GPU_SNAP_TEST"

# 3
if grep -n 'LORD_GPU_SNAP_TEST' Makefile mk/*.mk | grep -v '^mk/cubesnap.mk:.*cube-snap-gpu-test\|^mk/cubesnap.mk:[0-9]*:	\$(CC).*-DLORD_GPU_SNAP_TEST.*-o \$@ tests/cube_snap_gpu_test.c\|^mk/cubeqa.mk:[0-9]*:	\$(CC).*-DLORD_GPU_SNAP_TEST.*-o \$@ tests/cube_modifier_probe.c' | grep -q .; then
    fail "LORD_GPU_SNAP_TEST appears outside build/cube-snap-gpu-test's rule"
fi
grep -rq 'LORD_GPU_SNAP_TEST' src --include=*.c --include=*.h -l | grep -v -e 'src/gpu/gpu\.[ch]' | grep -q . 2>/dev/null &&
    fail "LORD_GPU_SNAP_TEST used outside gpu.c/gpu.h"

# 4
body=$(awk '/^int gpu_snap_compose_tex\(/,/^}/' src/gpu/gpu.c)
tag=$(printf '%s\n' "$body" | grep -n 't->noread = 1' | head -1 | cut -d: -f1)
draw=$(printf '%s\n' "$body" | grep -n 'glDrawArrays' | head -1 | cut -d: -f1)
clr=$(printf '%s\n' "$body" | grep -n 'glClear(GL_COLOR_BUFFER_BIT)' | head -1 | cut -d: -f1)
ret=$(printf '%s\n' "$body" | grep -n 'return 0;' | tail -1 | cut -d: -f1)
if [ -z "$tag" ] || [ -z "$draw" ] || [ -z "$clr" ] || [ -z "$ret" ] || [ "$tag" -gt "$draw" ] || [ "$clr" -lt "$draw" ] || [ "$ret" -lt "$clr" ]; then
    fail "gpu_snap_compose_tex: tag ($tag) before draw ($draw), fill ($clr) before success ($ret)"
fi
printf '%s\n' "$body" | grep -q 'gpu_tex_free(t); \*dst = NULL; return -1;' || fail "gpu_snap_compose_tex keeps a half drawn texture"
awk '/^int cube_snap_take\(/,/^}/' src/cube/snap.c | grep -q 'cube_guard_snap_ok()' || fail "cube_snap_take does not ask the guards"

# 5
if [ -f src/ui/js_cube.c ] && grep -qE 'cube_snap_tex|gpu_tex_read|gpu_snap_test_read' src/ui/js_cube.c; then
    fail "js_cube.c reaches a snapshot's pixels"
fi

# 6
others=$(grep -rln 'glReadPixels' src | grep -v -e '^src/gpu/gpu\.c$' -e '^src/gpu/dmaread\.c$' -e '^src/media/studio/stgl\.c$' -e '^src/gpu/cube[a-z]*\.c$' || true)
[ -z "$others" ] || fail "glReadPixels in a file this test doesn't know: $others"
for f in src/gpu/dmaread.c src/media/studio/stgl.c; do
    [ -f "$f" ] && grep -q 'GpuTex' "$f" && fail "$f can reach a GpuTex"
done
for f in $(ls src/gpu/cube*.c 2>/dev/null); do
    if grep -q 'glReadPixels' "$f" && ! grep -q 'LORD_CUBE_TEST\|CUBE_RENDER_TEST\|ifdef .*TEST' "$f"; then fail "$f reads pixels back outside a test-only block"; fi
done

# 7
grep -q 'cube_guard_tick();' src/main.c || fail "the main loop does not tick the cube's guards"
grep -q 'cube_snap_poll();' src/main.c || fail "the main loop does not drop snapshots of a dead GPU context"
grep -q 'cube_guard_session(json);' src/remote/mirror.c || fail "lock/switch/logout do not reach the cube's guards"
[ "$(grep -c 'cube_guard_session(NULL);' src/remote/mirror.c)" -ge 2 ] || fail "the seat lost / undisplay do not reach the cube's guards"
awk '/^static int start_theme\(/,/^}/' src/main.c | grep -q 'cube_snap_free_all();' || fail "a theme change keeps snapshots"
grep -q 'cube_guard_session_back();' src/main.c || fail "the session coming back is not told to the guards"
awk '/^static int cube_capture\(/,/^}/' src/main.c | grep -q 'mirror_watchers' || fail "a remote viewer is not a capture for the cube"

# 8
for f in src/ui/js_*.c src/ui/js.c; do
    if grep -qE 'cube_snap_(tex|find|reserve|drop|host|config)|gpu_tex_gl|gpu_compose_to|gpu_snap_|gpu_offscreen_draw' "$f"; then
        fail "$f (a lord.* native) names the snapshot store or a GPU read/compose call"
    fi
done
if [ -f src/ui/js_cube.c ]; then
    snapfn=$(awk '/^static JSValue f_snapshot\(/,/^}/' src/ui/js_cube.c)
    [ -n "$snapfn" ] || fail "js_cube.c: f_snapshot not found (update this test)"
    printf '%s\n' "$snapfn" | grep 'return ' | grep -vqE 'return (JS_TRUE|JS_FALSE|JS_NewBool\(c, [a-z_]+\)|JS_EXCEPTION);' &&
        fail "lord.cube.snapshot returns something other than a boolean"
fi
for fn in cube_guard_host cube_guard_closer cube_snap_host cube_snap_config cube_snap_config_for cube_guard_session_back; do
    who=$(grep -rlE "\b$fn\(" src | grep -v -e '^src/cube/' -e '^src/main\.c$' || true)
    [ -z "$who" ] || fail "$fn called outside main.c: $who"
done
who=$(grep -rlE '\bcube_guard_reset_kill\(' src | grep -v -e '^src/cube/guard\.[ch]$' || true)
[ -z "$who" ] || fail "the kill switch is re-read from lord-server code: $who"
who=$(grep -rlE '\bcube_guard_person_press\(' src | grep -v -e '^src/cube/guard\.[ch]$' -e '^src/main\.c$' || true)
[ -z "$who" ] || fail "a person's press is told to the cube from outside main.c: $who"
[ "$(grep -c 'cube_guard_person_press(' src/main.c)" = 1 ] || fail "main.c tells the cube of a press in more than one place"
awk '/^static void on_input\(/,/^}/' src/main.c | grep -q 'cube_guard_person_press(now_ms())' || fail "the press does not come from on_input"
grep -rnE '(setenv|putenv)\([^)]*LORD_CUBE' src && fail "lord-server sets LORD_CUBE"
awk '/^int cube_snap_take\(/,/^}/' src/cube/snap.c | grep -q 'cube_guard_take_allowed(' || fail "cube_snap_take does not ask for the person's press"

[ "$bad" = 0 ] && echo "cube-snap-sec: ok"
exit "$bad"
