#!/bin/sh
# setup.sh HOME — the scene's catalog (tests/app_scene_headless.sh settings_appearance_scene, 0.8.9.6.3): the site's
# catalog fixture (web/content/themes/catalog.json) turned into the clean copy lord-server gives Settings
# (ui/themecat.c tc_clean_json: no address, the screenshots as flags, the zip as size and hash) in HOME/catalog.json,
# because a fixture can't carry the release key's signature (build/themecat-test checks that path in C).
# Screenshots: with THEMES_SHOTS="<folder> …" (local clones of the theme repositories, never in the repository), each
# <folder>/<id or flow>/screenshots/{dark,light}.png found is copied to HOME/shots/<id>-<dark|light>.png and the
# style says it has that shot; without it every picture is drawn from the style's wallpaper and chrome.
H=${1:?usage: setup.sh HOME}
R=$(cd "$(dirname "$0")/../../.." && pwd)
mkdir -p "$H/shots" || exit 1
for d in ${THEMES_SHOTS:-}; do
    for id in default classic workspaces luna celeste meridian; do
        f=$id; [ "$id" = default ] && f=flow
        for half in dark light; do
            [ -f "$d/$f/screenshots/$half.png" ] && [ ! -f "$H/shots/$id-$half.png" ] && cp "$d/$f/screenshots/$half.png" "$H/shots/$id-$half.png"
        done
    done
done
node -e '
const fs = require("fs"), [cat, home] = process.argv.slice(1);
const c = JSON.parse(fs.readFileSync(cat, "utf8"));
const has = (id, h) => fs.existsSync(`${home}/shots/${id}-${h}.png`);
const out = { sequence: c.sequence, updated: c.updated, expires: c.expires, expired: false, categories: c.categories,
  themes: c.themes.map(({ shots, zip, ...t }) => ({ ...t, shots: { dark: has(t.id, "dark"), light: has(t.id, "light") },
    ...(zip ? { zip: { size: zip.size, sha256: zip.sha256 } } : {}), compatible: true })), revoked: [] };
fs.writeFileSync(`${home}/catalog.json`, JSON.stringify(out));
' "$R/web/content/themes/catalog.json" "$H" || exit 1
