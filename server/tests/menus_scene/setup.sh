#!/bin/sh
# setup.sh — fills the private home of tests/app_scene_headless.sh menus_scene: Terminal profiles grouped by 16 tags
# (3 to 6 profiles each, one profile under two tags), so Profiles shows one submenu per tag (profiles.js profileMenu)
# and a theme that flattens submenus would list over 70 rows (the menu then scrolls).
H=${1:?usage: setup.sh HOME}
mkdir -p "$H/.config/lordos" || exit 1
node -e '
const profiles = [{ id: "default", name: "" }];
let k = 0;
for (let i = 0; i < 16; i++) {
  const tag = `Group ${String.fromCharCode(65 + i)}${i % 5 === 0 ? " (second site)" : ""}`;
  for (let j = 0; j < 3 + (i % 4); j++) { k++; profiles.push({ id: `p${k}`, name: `server-${String(k).padStart(2, "0")}.example (ssh)`, tags: [tag] }); }
}
profiles.push({ id: "plong", name: "Database replica in the second data centre", tags: ["Group A (second site)", "Group B"] });
process.stdout.write(JSON.stringify({ schema: 1, profiles, defaultProfile: "default" }, null, 1));
' >"$H/.config/lordos/terminal.json"
