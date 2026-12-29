#!/bin/sh
# theme_gallery_headless.sh — the gallery of real pictures of a desktop style (0.8.9.6.3): lordos.org/themes/ and the
# theme repositories' screenshots/<mode>-<n>.png. The real engine (build/lord-server-test, the CPU path, headless at
# SCENE_SIZE, default 1920x1080) runs the real theme with tests/theme_gallery_scene/driver.js after it and pre.js's demo
# identity before it, in a private home made here (setup.sh: demo folders, documents and pictures; never the person's).
# tests/theme_gallery_scene/conduct.py makes the input steps through the server's test hooks (❖ for the launcher, a
# click or keys for the quick settings: plans.json, per theme), so menus open the way a person opens them.
#   an official theme   THEME is its id in themes/<id> (its bundle: npm run build)
#   a community theme   THEME is its folder (a LordOS-themes-community checkout's <id>/): installed into the private
#                       home the way LordOS installs a .zip (tests/community_theme_install.mjs, the same compiler; no
#                       screenshots/ or listing.json, which a package never carries) and run in its restricted realm
#                       from LordOS's theme host, with the driver after the host (a private copy of assets/)
# From server/, after `npm run build` and `make build/lord-server-test`:
#   tests/theme_gallery_headless.sh THEME OUT_DIR [language] [dark|light]
#     → OUT_DIR/<id>-<language>-<mode>-<n>.png (n: 1 desktop, 2 launcher, 3 panel, 4 files, 5 apps)
# The driver prints "APP-SCENE" lines; the exit status is 1 when a step is missing. A test tool, never installed; not
# part of `make test`. Nothing outside the temporary folder is read or written but the PNGs (never themes/ or assets/).
cd "$(dirname "$0")/.." || exit 1
THEME=${1:?usage: tests/theme_gallery_headless.sh THEME OUT_DIR [language] [dark|light]}
OUT=${2:?usage: tests/theme_gallery_headless.sh THEME OUT_DIR [language] [dark|light]}
LANGID=${3:-en}
MODE=${4:-dark}
SIZE=${SCENE_SIZE:-1920x1080}
ROOT=$(cd .. && pwd)
SC=tests/theme_gallery_scene
case "$MODE" in dark|light) ;; *) echo "mode is dark or light"; exit 2 ;; esac
case "$LANGID" in *[!A-Za-z-]*|'') echo "not a language"; exit 2 ;; esac
case "$SIZE" in [0-9]*x[0-9]*) ;; *) echo "SCENE_SIZE is WxH"; exit 2 ;; esac
[ -x build/lord-server-test ] && [ -f "$ROOT/assets/theme-host.bundle.js" ] && [ -f "$ROOT/themes/default/theme.bundle.js" ] &&
    command -v python3 >/dev/null && command -v node >/dev/null ||
    { echo "skipped: needs build/lord-server-test, npm run build, node and python3"; exit 77; }
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
D=$(mktemp -d "${TMPDIR:-/var/tmp}/lgallery.XXXXXX") || exit 1
chmod 700 "$D"
P=
cleanup() {
    [ -n "$P" ] && { kill "$P" 2>/dev/null; sleep 1; kill -9 "$P" 2>/dev/null; }
    if [ -n "${SCENE_KEEP:-}" ]; then echo "kept $D"; else rm -rf "$D"; fi
}
trap cleanup EXIT INT TERM
mkdir -p "$D/home/.config/lordos" "$D/run"
chmod 700 "$D/home" "$D/run"
"$SC/setup.sh" "$D/home" || exit 1
FONTS=
if [ -d "$THEME" ]; then
    SRC=$(cd "$THEME" && pwd)
    ID=$(node -e 'const j = JSON.parse(require("fs").readFileSync(process.argv[1], "utf8")); process.stdout.write(String(j.id || ""))' "$SRC/theme.json")
    case "$ID" in ''|*[!A-Za-z0-9_-]*) ID=$(basename "$SRC") ;; esac
    mkdir -p "$D/stage/$ID"
    (cd "$SRC" && find . -type f ! -path './screenshots/*' ! -name listing.json ! -path './.git/*' | while read -r f; do
        mkdir -p "$D/stage/$ID/$(dirname "$f")" && cp "$f" "$D/stage/$ID/$f"; done)
    node tests/community_theme_install.mjs "$D/stage/$ID" "$D/home" >"$D/install.log" 2>&1 || { echo "== $ID: LordOS's compiler refused it:"; cat "$D/install.log"; exit 1; }
    # a private assets/: links to the checkout's files, its code copied (the verified-code check never follows a link),
    # the theme host with pre.js before it and the driver after it
    cp -rs "$ROOT/assets" "$D/assets" || exit 1
    find "$ROOT/assets" -name '*.js' -type f | while read -r f; do cp --remove-destination "$f" "$D/assets/${f#"$ROOT/assets/"}"; done
    cat tests/scene_nodisks.js "$SC/pre.js" "$ROOT/assets/theme-host.bundle.js" "$SC/driver.js" >"$D/assets/theme-host.bundle.js.new" && mv "$D/assets/theme-host.bundle.js.new" "$D/assets/theme-host.bundle.js"
    BUNDLE="$ROOT/themes/default/theme.bundle.js"
    FONTS="$D/assets/fonts"
    THEMESET=$ID
else
    ID=$THEME
    [ -f "$ROOT/themes/$ID/theme.bundle.js" ] || { echo "no themes/$ID/theme.bundle.js (npm run build)"; exit 2; }
    mkdir -p "$D/themes"
    cp -r "$ROOT/themes/$ID" "$D/themes/$ID"
    # its pictures (Luna's Paper hills) stay the checkout's: lord-server reads images from LordOS's own folders
    [ -d "$ROOT/themes/$ID/assets" ] && { rm -rf "$D/themes/$ID/assets"; ln -s "$ROOT/themes/$ID/assets" "$D/themes/$ID/assets"; }
    cat tests/scene_nodisks.js "$SC/pre.js" "$ROOT/themes/$ID/theme.bundle.js" "$SC/driver.js" >"$D/themes/$ID/theme.bundle.js"
    BUNDLE="$D/themes/$ID/theme.bundle.js"
    THEMESET=
fi
# the session's settings, with what plans.json's "settings" adds for the theme (Workspaces' first activity set up)
node -e 'const [plans, id, lang, mode, theme] = process.argv.slice(1); const p = JSON.parse(require("fs").readFileSync(plans, "utf8"));
  const s = { schema: 9, desktopChosen: true, welcomeShown: true, language: lang, mode, ...(theme ? { theme } : {}), ...((p["*"] || {}).settings || {}), ...((p[id] || {}).settings || {}) };
  process.stdout.write(JSON.stringify(s) + "\n");' "$SC/plans.json" "$ID" "$LANGID" "$MODE" "$THEMESET" >"$D/home/.config/lordos/settings.json" || exit 1
printf '{ "version": 1, "apps": { "screenshots": { "screen": { "state": "allow", "when": 1 } } } }\n' >"$D/home/.config/lordos/permisos.json"
echo "== $ID $LANGID $MODE ($SIZE)"
env -u WAYLAND_DISPLAY -u DISPLAY -u XAUTHORITY -u LORD_SESSIOND -u LORDOS_SESSIOND -u DBUS_SESSION_BUS_ADDRESS \
    XDG_RUNTIME_DIR="$D/run" HOME="$D/home" LORD_GPU=0 LANG=en_US.UTF-8 LORD_HEADLESS_DRAW=1 \
    ./build/lord-server-test --headless "$SIZE" --theme "$BUNDLE" ${FONTS:+--fonts "$FONTS"} --timeout "${SCENE_TIMEOUT:-240}" \
    --user demo --test-hooks >"$D/server.log" 2>&1 &
P=$!
python3 -I "$SC/conduct.py" "$D/run/lordos-test-hooks.sock" "$D/home" "$SC/plans.json" "$ID" "${SIZE%x*}" "${SIZE#*x}"
sleep 2
logs() { cat "$D/home/.cache/lordos/"*.log "$D/server.log" 2>/dev/null; }
logs | grep -ah 'APP-SCENE' | sed 's/.*APP-SCENE/ /'
logs | grep -ai 'TypeError\|ReferenceError\|exception\|taken off\|the theme failed\|marked failed' | tail -8
kill "$P" 2>/dev/null; sleep 1; kill -9 "$P" 2>/dev/null; P=
for k in $(seq 1 12); do [ -f "$D/home/shot-$k.png" ] && mv "$D/home/shot-$k.png" "$OUT/$ID-$LANGID-$MODE-$k.png"; done
ls "$OUT/$ID-$LANGID-$MODE-"*.png 2>/dev/null
! logs | grep -aq 'APP-SCENE .* missing' && logs | grep -aq 'APP-SCENE done'
