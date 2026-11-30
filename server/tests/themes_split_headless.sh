#!/bin/sh
# themes_split_headless.sh — lordos-themes, the package that carries Classic, Workspaces and Luna apart from lordos
# (0.8.9.6.3; docs/SIGNING.md "Package manifests"), against a headless lord-server on the CPU path: whatever happens to
# that package, a session starts in Flow (themes/default, in lordos itself) and goes on. Run from server/
# (tests/run_suites.sh does). Exit 77 when build/lord-server is missing, 1 on a failure.
#
# Each case is a LordOS folder with Flow, one theme of the package (P), an unsigned code-manifest.json listing Flow (a
# development tree: the hashes are still checked) and, depending on the case, code-manifest.d/lordos-themes.json:
#   1. installed: P is listed by the package's manifest: lord.themes.use(P) switches to it
#   2. the package's manifest is missing but P's files are there: P refused (REFUSED themes/P), the session stays in Flow
#   3. the package's manifest claims a core path: refused whole at login (REFUSED code-manifest.d/lordos-themes.json),
#      P refused, the session stays in Flow
#   4. the package isn't installed (no themes/P): P is not in lord.themes.list, use(P) answers false, nothing refused
#   5. a session asked to start in P while the package's manifest is refused: start_theme falls back to Flow, never
#      the recovery screen
#   6. built for another lordos: P refused while that code-manifest.json is in use
# lord-server reads the person's own settings.json for the theme chosen (main.c chosen_theme, by the account's home,
# not $HOME): P is never the theme chosen there, so each case starts where it is asked to.
cd "$(dirname "$0")/.." || exit 1
[ -x build/lord-server ] || { echo "needs build/lord-server"; exit 77; }
D=$(mktemp -d "${TMPDIR:-/tmp}/ltsplit.XXXXXX") || exit 1
P_PID=
trap 'kill $P_PID 2>/dev/null; rm -rf "$D"' EXIT
R=0

home=$(getent passwd "$(id -u)" 2>/dev/null | cut -d: -f6)
chosen=$(sed -n 's/.*"theme" *: *"\([A-Za-z0-9_-]*\)".*/\1/p' "${home:-/nonexistent}/.config/lordos/settings.json" 2>/dev/null | head -1)
P=classic
for t in classic luna workspaces; do [ "$t" != "$chosen" ] && { P=$t; break; }; done

# Flow: logs the list, three seconds in asks for P and logs the answer
flow() {
cat > "$1" <<EOF
var t0 = 0, asked = false;
globalThis.__lordTick = function (now) {
  if (!t0) { t0 = now; console.log('THEME flow list=' + lord.themes.list().map(function (x) { return x.id; }).sort().join(',')); }
  if (!asked && now - t0 > 3000) { asked = true; console.log('THEME flow asks for $P: ' + lord.themes.use('$P')); }
  return 50;
};
globalThis.__lordWantsFrame = function () { return false; };
globalThis.__lordFrame = function () {};
lord.setRoot(lord.createNode('view'));
EOF
}
other() {
cat > "$1" <<EOF
console.log('THEME $P running');
globalThis.__lordTick = function () { return 50; };
globalThis.__lordWantsFrame = function () { return false; };
globalThis.__lordFrame = function () {};
lord.setRoot(lord.createNode('view'));
EOF
}

entry() { printf '    { "path": "%s", "size": %s, "sha256": "%s" }' "$2" "$(wc -c < "$1/$2" | tr -d ' ')" "$(sha256sum "$1/$2" | cut -c1-64)"; }
core_manifest() {   # $1: folder, $2: version
    { printf '{\n  "format": 1,\n  "kind": "lordos-system-code",\n  "version": "%s",\n  "files": [\n' "$2"
      entry "$1" themes/default/theme.bundle.js; printf '\n  ]\n}\n'; } > "$1/code-manifest.json"
}
pkg_manifest() {    # $1: folder, $2: lordos version, $3: extra path to list (a core path) or ""
    mkdir -p "$1/code-manifest.d"
    { printf '{\n  "format": 1,\n  "kind": "lordos-system-code",\n  "package": "lordos-themes",\n  "version": "%s",\n  "lordos": "%s",\n  "files": [\n' "$2" "$2"
      [ -n "$3" ] && { entry "$1" "$3"; printf ',\n'; }
      entry "$1" "themes/$P/theme.bundle.js"; printf '\n  ]\n}\n'; } > "$1/code-manifest.d/lordos-themes.json"
}

setup() {   # $1: folder; $2: 1 to install P's files
    mkdir -p "$1/home" "$1/themes/default" "$1/assets"
    chmod 700 "$1"
    cp -r ../assets/fonts "$1/assets/fonts" || exit 1
    flow "$1/themes/default/theme.bundle.js"
    if [ "$2" = 1 ]; then mkdir -p "$1/themes/$P"; other "$1/themes/$P/theme.bundle.js"; printf '{"name": "%s"}\n' "$P" > "$1/themes/$P/theme.json"; fi
    printf '{}\n' > "$1/themes/default/theme.json"
    core_manifest "$1" 0.8.9.6.3
}

run_server() {   # $1: the folder; $2: the theme bundle; $3: seconds
    env -u WAYLAND_DISPLAY -u DISPLAY -u LORD_SESSIOND -u LORDOS_SESSIOND -u DBUS_SESSION_BUS_ADDRESS \
        XDG_RUNTIME_DIR="$1" HOME="$1/home" LORD_GPU=0 LANG=en_US.UTF-8 \
        ./build/lord-server --headless 640x480 --theme "$2" --timeout "$3" --fonts "$1/assets/fonts" >"$1/server.log" 2>&1 &
    P_PID=$!
}
logs() { cat "$1/home/.cache/lordos/compositor.log" "$1/home/.cache/lordos/shell.log" "$1/server.log" 2>/dev/null; }
has() { printf '%s\n' "$L" | grep -q -- "$1"; }
wait_log() { n=0; while [ $n -lt "$3" ] && ! logs "$1" | grep -q -- "$2"; do sleep 0.1; n=$((n + 1)); done; }
check() {   # $1: what; then a condition (a command)
    what=$1; shift
    if "$@"; then echo "ok   $what"; else echo "FAIL $what"; R=1; FAILED=1; fi
}
finish() {
    if kill -0 $P_PID 2>/dev/null; then echo "ok   lord-server is still running"; else echo "FAIL lord-server is gone"; R=1; FAILED=1; fi
    if has "recovery screen"; then echo "FAIL the recovery screen"; R=1; FAILED=1; fi
    [ "${FAILED:-0}" = 0 ] || printf '%s\n' "$L" | grep -v stall | tail -25
    FAILED=0
    kill $P_PID 2>/dev/null
    wait $P_PID 2>/dev/null
}
case_run() {   # $1: folder, $2: theme to start; waits for Flow's answer to use(P) (or P running)
    run_server "$1" "$2" 12
    wait_log "$1" "THEME flow asks for $P:\|THEME $P running" 100
    sleep 1
    L=$(logs "$1")
}

echo "the package's theme in this run: $P"

# ---- 1. installed ----
S=$D/one; setup "$S" 1; pkg_manifest "$S" 0.8.9.6.3 ""
case_run "$S" "$S/themes/default/theme.bundle.js"
check "1: the package's manifest is in use" has "code: package lordos-themes 0.8.9.6.3 (unsigned"
check "1: $P is listed" has "THEME flow list=.*$P"
check "1: use($P) switches" has "THEME flow asks for $P: true"
wait_log "$S" "THEME $P running" 50; L=$(logs "$S")
check "1: $P runs, its hash checked" has "THEME $P running"
check "1: nothing refused" eval '! has "REFUSED"'
finish

# ---- 2. the manifest is missing, the files are there ----
S=$D/two; setup "$S" 1
case_run "$S" "$S/themes/default/theme.bundle.js"
check "2: $P refused" has "REFUSED themes/$P/theme.bundle.js: its package's manifest"
check "2: use($P) answers false" has "THEME flow asks for $P: false"
check "2: $P never ran" eval '! has "THEME $P running"'
finish

# ---- 3. the manifest claims a core path ----
S=$D/three; setup "$S" 1; pkg_manifest "$S" 0.8.9.6.3 themes/default/theme.bundle.js
case_run "$S" "$S/themes/default/theme.bundle.js"
check "3: the package's manifest refused whole at login" has "REFUSED code-manifest.d/lordos-themes.json: manifest: claims a core path"
check "3: Flow (listed by code-manifest.json) still runs" has "hash ok themes/default/theme.bundle.js"
check "3: use($P) answers false" has "THEME flow asks for $P: false"
finish

# ---- 4. not installed ----
S=$D/four; setup "$S" 0
case_run "$S" "$S/themes/default/theme.bundle.js"
check "4: $P is not listed" eval '! has "THEME flow list=.*$P"'
check "4: use($P) answers false" has "THEME flow asks for $P: false"
check "4: nothing refused" eval '! has "REFUSED"'
finish

# ---- 5. asked to start in P, its package refused: Flow ----
S=$D/five; setup "$S" 1; : > "$S/assets/fonts/x.js"; pkg_manifest "$S" 0.8.9.6.3 assets/fonts/x.js
run_server "$S" "$S/themes/$P/theme.bundle.js" 12
wait_log "$S" "THEME flow list=" 100
sleep 0.5
L=$(logs "$S")
# chosen_theme starts the account's chosen theme when this folder has it: with Flow chosen, the start never tries P
if [ "$chosen" = default ]; then echo "ok   5: (the account's chosen theme is Flow: the session started in it directly)"
else check "5: $P refused at the start" has "REFUSED themes/$P/theme.bundle.js"; fi
check "5: the session fell back to Flow" has "THEME flow list="
finish

# ---- 6. built for another lordos ----
S=$D/six; setup "$S" 1; pkg_manifest "$S" 0.8.9.6.2 ""
case_run "$S" "$S/themes/default/theme.bundle.js"
check "6: $P refused: built for another LordOS" has "REFUSED themes/$P/theme.bundle.js: lordos-themes 0.8.9.6.2 was built for LordOS 0.8.9.6.2, not 0.8.9.6.3"
check "6: use($P) answers false" has "THEME flow asks for $P: false"
finish

exit $R
