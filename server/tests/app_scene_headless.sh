#!/bin/sh
# app_scene_headless.sh — runs one app scene in a headless lord-server and keeps its screenshots: the real theme bundle
# with tests/<scene>/pre.js before it and tests/<scene>/driver.js after it, in a private home made here (the scene's
# setup.sh, when there is one, fills it first: `setup.sh HOME`). Scenes: notes_scene (Notes: the window, its attachments
# and the sticky notes on the desktop, GitHub #238), files_marquee_scene (Files' rubber-band selection, GitHub #233),
# screenshots_menu_scene (Screenshots' Options menu above the bar on its first open, #237) and settings_region_scene
# (Settings → Region names each region's language, #239), files_renamelayout_scene (Files' rename field keeps the layout)
# passwords_vaults_scene (several vaults: the start, the switcher, adding, settings, narrow windows; made-up vaults, no lord-vault; ar too),
# passwords_offer_scene (two .kdbx opened from outside with the real isolated Passwords; TMPDIR on a disk, not in memory) and
# settings_defaults_scene (Settings → Default Apps' row for .kdbx, changed and back),
# notes_pick_scene (Notes: a note written elsewhere shows by itself, the catalog's pick, round checklists; 0.8.9.6.2),
# ws_topbar_scene (Workspaces' top band in any language and size; run it with the workspaces theme),
# settings_wallpaper_scene (Settings → Wallpaper's gallery: the cards, a collection, a sheet, a search; run it in ar too),
# settings_ai_scene (Settings → Artificial intelligence, the store around Alma: home, Voice, Brain, Image, Sentinela; ar too),
# alma_scene (the 3D Alma in the tour, an empty state and About; it also takes docs/brand/mascot/screens),
# Every scene goes after tests/scene_nodisks.js: none lists the disks of whoever runs it (SCENE_DISKS=<name> lets one test disk in).
# about_labels_scene (About's list: no label cut, at its own size and narrow; run it in es, de, ar and fi),
# files_copyfail_scene (2026-12-24: a copy with no room, a drag and a cancel on a real slow disk; its driver.js says how to make one),
# files_conflict_headless_scene (Files asks on a taken name: Merge, then Replace; the Trash holds the old ones, #263), and
# theme_tour_scene (any theme in themes/<id>, a community one too, the way a reviewer looks at it: the desktop, two
# windows, a sidebar app; lordos-theme-kit's tour; run it in ar too), and theme_shots_scene (0.8.9.6.3: a theme's README
# pictures, dark or light: its own wallpaper, Settings → Appearance and the Calculator; SCENE_SIZE=1920x1080).
# settings_flatpak_folders_scene (0.8.9.6.3: the folders a Flatpak app may change: Files' Open with sheet, the app picker,
# Settings → Flatpak's apps and an app's list; two fake installed apps, nothing run; run it in es and ar too).
# files_keyscroll_scene (#484, #600: the arrows, Home, End and typing keep their item in sight in Files' list, icons and
# columns, with a key held down and past 300 files too, and Shift inside an unfolded folder; run it in ar too).
# mail_setup_scene (0.8.9.6.3: Mail's Add Account shows the app-password steps for a Gmail address and the calendars preset).
# mail_icloud_scene (#241: an iCloud-style account syncs Mail, Calendars and Contacts apart and only the calendars checked;
# the sidebars read "iCloud – Calendar" / "iCloud – Contacts"; SCENE_SIZE=1440x900, run it in ar too).
# mail_window_scene (Mail roadmap stage 1: the new window over a made-up lord-maild: Focused / Other, My Day, the reading pane at
# the bottom, the Calendar view, Settings → Accounts; nothing real is read or sent) and mail_compose_scene (Mail roadmap stage 2: a reply in
# the rich text editor, the From pop-up, schedule send, Undo send, the Scheduled folder, Settings → Signatures, Templates, Spelling).
# clipboard_item_scene (0.8.9.6.3, #288: the optional clipboard icon in the bar: off by default, on, the quick panel next to it,
# its menu, the question before clearing, the dot when the history is not saved; run it with every official theme) and
# editor_wrap_scene (0.8.9.6.3, #264: the Text Editor's View → Wrap Long Lines over a 10 000-line file; en and ar).
# mail_alma_scene (Mail roadmap stage 4: Alma in Mail over a made-up lord-maild and a made-up model: a mail translated, its summary,
# suggested replies, Ask Alma's confirmation card, Undo, Alma activity, a refused order, a question, Settings → Alma; run it in es).
# backup_item_scene (0.8.10: Backups' item by the clock: off by default, idle and still, its menu with Back Up Now final for
# Hands, the arrow turning while a backup runs and nothing else repainted, the error badge, Reduce motion's pulse; every theme).
# files_sidebar_headless_scene (#303: Files' sidebar and folder glyphs: the home folder in three views, a Favorite's and the
# Trash's right-click menus, Settings → Sidebar; run it with every official theme, dark and light, and in ar).
# backup_multirestore_scene (QA ws188: Backups restores a folder and two files picked together in a subfolder, with the
# real backup thread; a one-letter folder name is listed; run it with SUDO_USER=scene, as Backups need a session user).
# mac_wifi_scene (Broadcom's Wi-Fi driver on a made-up Mac: the question, the Store's card, installing, removing, a failure;
# every official theme and ar).
# launcher_terminal_scene (0.8.10: Flow's launcher without terminal programs, then with Settings → Desktop & Dock →
# App launcher's switch on; the System chip and a search for "term" both ways, and the switch; SCENE_SIZE=1920x1080).
# menus_scene (0.8.10: the Terminal's six menus and the Text Editor's, one at a time, with 70 profiles in 16 tags and a
# window with a very long title: a real width, the SDK's cap, labels and shortcuts inside, the long title cut, Profiles'
# tag submenu beside it; run it with every official theme, dark and light, ar too; SCENE_SIZE=1920x1080).
# mail_html_scene (0.8.10: Mail opens the synthetic newsletters and receipts of tests/mail_html/ on a 900 and a 600 px
# paper, a screenshot each, with how long each took to show and the longest the app stayed busy; SCENE_SIZE=1600x2400).
# passwords_lostkey_scene (0.8.10.4: Passwords → Mail keys over a made-up vault: the page and the row of a key that lost its
# private part, OpenPGP and S/MIME, and of a whole one; run it in es, ar and de).
# hands_banner_headless_scene (2026-12-04: Hands' banner whole, its idle pill, the "Hands is paused" notice and its small pill,
# the notice on Settings → AI → Hands and in Alma's panel, over a made-up status; every style, dark and light, ar too).
# settings_sound_scene (#332: Settings → Sound over a made-up sound server: a card left on Pro Audio has a row that says
# so, its pop-up names the modes, the choice sends the card's own profile and is remembered; nothing real is changed).
# source_shots_scene (the microphone and the camera in the settings of Voice Recorder, Camera, Screenshots, LordOS Studio and
# Personal Voice, whole and narrow, with one unplugged, denied and none, over a made-up sound server and camera; nothing real is
# opened; SCENE_SIZE=1280x1040, SOURCE_STILLS=a folder with pictures for the camera, optional; es and ar too).
# settings_menus_scene (docs/SETTINGS-MENUS.md: Settings' menus: every row of AI, Privacy, Cloud, Network and Sharing by a
# click in a wide, a small and a narrow window, with every text in its room; the links to each row, the keyboard, what an AI
# agent reaches and reads, over a made-up network, cloud and sharing; SCENE_SIZE=1400x1000 SCENE_TIMEOUT=560
# SCENE_WAIT=540, SCENE_ONLY=the parts; es, de, el, fil and ar too; the part "empty" goes last).
# settings_hands_scene (2026-12-04: Settings → AI → Hands, its column and every page over a made-up status: each control,
# the links, the page remembered, a search, the chips, and that an agent reads none of it; SCENE_SIZE=1440x900, every
# style, dark and light, ar too).
# greeter_scene (0.8.10, #337 and #341: the login and lock screen over a made-up lord-sessiond: the language list fits
# the display and scrolls, every key, Arabic, the keyboard list; a saved English gives way to the computer's language,
# a pick stays; run it with the greeter theme at SCENE_SIZE=1024x768, 1366x768 and 1920x1080; GREETER_LANG=pt_BR.UTF-8).
# settings_appearance_narrow_scene (0.8.10, #328: Settings → Appearance with its page 760, 880 and 1000 px wide: the
# panel's buttons end inside it and the search row starts under it; then the bar under the page in a narrow window;
# SCENE_SIZE=1600x1000, run it in fr too).
# settings_language_scene (0.8.10: Settings → Language & Region → Preferred languages: the count in the header, the
# rows' places, the buttons by name as an agent reads them, a language added through the pop-up, moved, made primary and
# removed, the whole list, "Ask for a language" (the address only recorded), the bar from 1000 to 540 px of window; all in
# the private home, no region changed; SCENE_SIZE=1440x900, run it in es, en, ar, fr and de).
# settings_region_follow_scene (QA 228: Appearance's categories two to a row where two fit, at six window widths; with
# LANG=es_AR and no region chosen, French added moves LANG and the region to fr_FR and Spanish first again brings es_AR
# back, nothing saved; a region picked with Change… stays; Settings stays on Language & Region after each change; needs
# fr_FR, es_AR and es_MX generated; run it in es at SCENE_SIZE=1600x1700).
# desk_icons_scene (#307: the desktop's icons, sdk/deskicons.jsx, mounted through a widget type when the theme
# doesn't draw them), desk_icons_flow_scene (Flow's icons round widgets, the menu bar and the Dock), classic_deskicons_scene
# (Classic's icons; run it with classic), ws_desk_icons_scene (the icons in Workspaces round its empty-activity card and a
# widget; run it with workspaces), desk_dnd_scene (their drag and drop: the grid, folders, Trash, Files, LordOS and Linux
# apps, a Linux app's .eml), desk_icons_all_scene (the same icon checks in every official theme: drawn, clear of a widget,
# F2 rename, opening) and desk_icons_switch_scene (Settings → Desktop & Dock → Desktop icons' switch: on, off and on again
# in every official theme, the icons following it; run it in es and ar too).
# desk_places_scene (0.8.10.3, #410: Home, the Trash empty and full, made-up disks and a network place on the desktop, each with
# its own picture and a system's mark only where one is known; Empty Trash asks, internal and external disks switched apart,
# Settings' rows; run it with every official theme, dark and light, ar too; SCENE_SIZE=1280x900).
# settings_wifi_held_scene (#350: Settings → Network → Wi-Fi while ifupdown holds the card: the kernel's view read-only, no
# scan, no "not in range", the hand-over button; then net-manage and the scan; over a made-up lord.net; run it in es too).
# fullscreen_desktops_headless_scene (0.8.10: full screen in its own desktop: the Text Editor's own desktop, the bars away and
# back at the edges, a made-up capture and a made-up agent above it, the Overview's card, ❖⌃← and ❖⌃→, ❖⌃F out; run it with
# default, classic and luna, and with workspaces, which keeps full screen in place).
# dock_other_display_scene (0.8.10.6: two monitors, Flow's Dock on the edge between them, full screen and sliding: nothing of it on
# the other one, by its pixels; needs SCENE_SERVER=build/lord-server-test SCENE_ARGS=--test-hooks SCENE_SIZE=2560x800, and python3).
# disks_resize_scene (0.8.10: Disks' resize over a made-up helper answering disk-resize-probe and disk-resize: free space
# where it is, the Resize dialog, the pending list with Undo, the dry run, the confirmation, the run's log, the report and
# the table backup in the home folder, the refusals with what to do; SCENE_SIZE=1440x1000, run it in es and ar too).
# cube_flat_scene (the desktop cube on the CPU path, sdk/cubeflat.js: a switch held at a quarter, half and three quarters
# of the turn, both faces drawn, then at rest; a device too slow for it gets the slide; run it in en, es and ar).
# cube_shell_scene (the desktop cube: the Cube theme's own shell, its pills with four desktops in the pager, the reef, glass
# windows, a switch with Cube chosen but no GPU, and Settings → Desktop & Dock's Desktop cube rows; needs
# LordOS-themes-official's cube/ in themes/cube; run it in en dark and light, es and ar).
# android_ux_scene (Android apps on LordOS, LordOS-bridge docs/ANDROID.md §3.1/§3.2: made-up apps in the launcher's
# "Android apps" section and chip, their squircle icons with the "A" badge in the Dock, the Store's section over a made-up
# bridge source, the loading window and its failure; run it in es and ar).
# android_store_scene (2026-12-08: the Store's "Android apps" section over a made-up lord.android.store with the contract's
# shapes, the real sdk/androidstore.js on it: home, cards, an ARM-only app, an install by a click and one refused outside
# a click, an app's page, Installed with Update and Remove, Settings' repositories, Updates, Installed's chip; the progress
# bar's side in right to left; run it in en and ar).
# settings_microg_scene (QA ws239 M-3: Settings → Android's microG card with microG off and its two apps still installed:
# they are listed with Remove, Remove sends the store's microG job, and a failed removal is said in the card with what is
# still there; over a made-up lord.android.store).
# installer_t1_scene (the installer on a MacBook Pro with a T1 chip: the warning before its EFI partition is erased, its
# tick, Advanced, and that another computer has none of it; SCENE_SIZE=1440x1000, also in es and ar; docs/ISO.md).
# sysinfo_answers_scene (0.8.10.6: System Information > Report > Share on GitHub: the questions with nothing chosen, two answered, the
# preview, Skip and Back, wide and narrow, over a made-up laptop; nothing is saved or opened; run it in es, de and ar too).
# The driver prints lines starting with "APP-SCENE" in the shell log; each check says "done" or "missing", and the exit
# status is 1 when one is missing. Nothing outside the temporary home is read or written (never the person's own notes).
# A test tool, never installed; not part of `make test` (`make test-full` runs files_slowrename_scene and
# files_renamelayout_scene in every desktop, ws_topbar_scene and about_labels_scene). From server/, after `npm run build` and `make`:
#   tests/app_scene_headless.sh SCENE OUT_DIR [theme] [language] [dark|light] [restart]
#     → OUT_DIR/<scene>-<theme>-<language>-<mode>-1.png …
#   SCENE_TIMEOUT (seconds, default 170): how long the server runs, for a longer scene.
#   SCENE_SIZE (WxH, default 1280x800): the headless screen's size.
#   SCENE_WAIT (seconds, default 160): how long the scene may take to say it is done; SCENE_TIMEOUT goes a little over it.
#   SCENE_ONLY (names with commas): the parts to run, for a scene that has them (settings_menus_scene).
#   SCENE_GPU (default 0): LORD_GPU for the server.
#   SCENE_ARGS: more lord-server arguments (e.g. --profile, which logs each frame's repainted share); SCENE_LOG=1 keeps
#   the server's log (and its compositor.log) as OUT_DIR/<scene>-<theme>-<language>-<mode>-server.log.
#   SCENE_COMMUNITY (an installed community style's folder, e.g. ~/.local/share/lordos/themes/celeste): copied into the
#   private home and chosen (its crash count and watchdog stop cleared in the copy), run from the theme given.
#   window_corners_scene (0.8.9.6.3, 2026-11-29: the Terminal and a Wayland window with its own frame, build/deco-client csd, through
#   maximize and restore, rounded in both; its client.sh starts the client: a scene's client.sh runs once the Wayland socket is there).
#   restart: the server is started a second time on the same home (the scene's driver is told RESTART=1), to check what
#   persists across a new session.
# flow_green_glyph_scene (0.8.10, Flow: the green light's tiling glyph at the four button sizes, at rest and with the
# pointer on the lights, focused and unfocused, then the tiling menu from it; run it with default, dark and light, and ar).
# settings_motion_add_scene (GitHub #468: Settings → Wallpaper → "Add video…" opens its file dialog over the window, in
# sight, not inside its section far down the scrolled page; the GPU codecs are stubbed, nothing is played).
# inputsource_bar_scene (0.8.10.3, #529 and #476: the "+kbd" grab with two input sources and not with one, the indicator, ⌃⌥Space
# to the next source, Classic's indicator on a taskbar at the left, and the network item: Privacy's switch turns Desktop &
# Dock's Network on, stacked and side by side; run it with default and classic).
# flow_slideshow_mine_scene (0.8.10.3, GitHub #478: Flow's slideshow on Your pictures: two copies where wallpaper-image
# keeps them, drawn through "thumb:" sources, Settings → Wallpaper offering the slideshow in Flow, the next change after
# a minute; SCENE_TIMEOUT=200 SCENE_SIZE=1920x1080).
# settings_fileshare_scene (GitHub #528: Settings → Sharing → Folder sharing over a made-up root side: what is asked in
# order when it is turned on, the page with it on, a folder changed, paused on another network, removing it;
# SCENE_SIZE=1440x2400, run it in es, de and ar too).
# settings_notify_all_scene (GitHub #690: Settings → Notifications → All apps at once: chosen, said, cancelled, changed, undone;
# every official theme, dark and light, es and ar; SCENE_SIZE=1280x1000).
# settings_session_scene (GitHub #500: Settings → Log Out & Session lists what starts at login: the Dock's Open at Login
# apps with Remove, the machines that start with the session, and how long the session's desktop took to come).
# safes_scene (docs/ENCRYPTED-DISKS.md part A, in development: New safe, its recovery key, opening with a password and a
# security key, something using it, the ways to open, when it closes, Files' sidebar and Passwords' list, over a stand-in
# that encrypts nothing (standin.js); run it with every
# official theme, dark and light, es and ar; SCENE_SIZE=1920x1080 SCENE_TIMEOUT=240).
# backup_safes_scene (docs/ENCRYPTED-DISKS.md section 9: Backups' page after a backup made with safes open; run it in es and ar too).
# small_layouts_scene (QA 0.8.10.3: Machines' Logs header, a Configure section opening at its top, Files' "first 300
# results" whole at the default width, a keyboard layout found by its Spanish name; run it in es, es-ES, de and ar).
# fs_slowsave_scene (saving on a disk that takes seconds: the Text Editor, and a log out with a file being written; its driver.js says how).
# fs_unsaved_scene (a log out while a disk never finishes; with SLOW_DISK_MS=300000 SCENE_END=75, otherwise as fs_slowsave_scene).
# fs_slowdisk_scene (how long the desktop stands still on a slow stick; tests/fs_slowdisk_vm.sh runs it, in a virtual machine).
# fs_export_scene (what apps export and record to a disk that takes its time to make a file, too; its driver.js says how).
# updates_notices_scene (GitHub #637: the first start says LordOS looks for updates every day and where to turn it off, and a
# wrong clock is said, with its button to Date & Time, and by the Store; over a made-up helper; run it in es and ar too).
#   SCENE_SERVER (default build/lord-server): build/lord-server-test has the hooks some scenes ask for.
#   SCENE_PRELOAD (a library): LD_PRELOAD for the server. SCENE_END (seconds): the first session ends by itself, waited for so long.
cd "$(dirname "$0")/.." || exit 1
SCENE=${1:?usage: tests/app_scene_headless.sh SCENE OUT_DIR [theme] [language] [dark|light] [restart]}
OUT=${2:?usage: tests/app_scene_headless.sh SCENE OUT_DIR [theme] [language] [dark|light] [restart]}
THEME=${3:-default}
LANGID=${4:-en}
MODE=${5:-dark}
AGAIN=${6:-}
ROOT=$(cd .. && pwd)
[ -f "tests/$SCENE/driver.js" ] || { echo "no scene tests/$SCENE"; exit 2; }
[ -x build/lord-server ] && [ -f "$ROOT/themes/$THEME/theme.bundle.js" ] || { echo "skipped: needs build/lord-server and themes/$THEME/theme.bundle.js"; exit 77; }
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
T="$ROOT/themes/zscene/$THEME"
D=$(mktemp -d "${TMPDIR:-/var/tmp}/lscene.XXXXXX") || exit 1
P=
cleanup() {
    [ -n "$P" ] && { kill "$P" 2>/dev/null; sleep 1; kill -9 "$P" 2>/dev/null; }
    [ -f "$D/theme-host.bundle.js" ] && cp "$D/theme-host.bundle.js" "$ROOT/assets/theme-host.bundle.js"
    rm -rf "$D" "$ROOT/themes/zscene"
    node "$ROOT/tools/code-manifest.mjs" >/dev/null
}
trap cleanup EXIT
rm -rf "$ROOT/themes/zscene"
mkdir -p "$ROOT/themes/zscene" "$D/home/.config/lordos"
cp -r "$ROOT/themes/$THEME" "$T"
[ -x "tests/$SCENE/setup.sh" ] && { "tests/$SCENE/setup.sh" "$D/home" || exit 1; }
bundle() {
    { printf 'globalThis.SCENE_RESTART = %s;\n' "$1"
      for ns in notes files shell; do printf 'globalThis.L_%s = ' "$ns"; cat "$ROOT/assets/locales/$LANGID/$ns.json"; printf ';\n'; done
      printf 'globalThis.SCENE_DISKS = ["%s"];\n' "$(printf '%s' "${SCENE_DISKS:-}" | tr -cd 'A-Za-z0-9_-')"
      printf 'globalThis.SCENE_ONLY = "%s";\n' "$(printf '%s' "${SCENE_ONLY:-}" | tr -cd 'A-Za-z0-9_,-')"
      cat tests/scene_nodisks.js "tests/$SCENE/pre.js"
      # a native the scene plays itself, written as a module (safes_scene)
      if [ -f "tests/$SCENE/standin.js" ]; then "$ROOT/node_modules/.bin/esbuild" "tests/$SCENE/standin.js" --bundle --format=iife --global-name=__sceneStandin --log-level=warning; echo "__sceneStandin.installSafeStandin();"; fi
      cat "$ROOT/themes/$THEME/theme.bundle.js" "tests/$SCENE/driver.js"; } >"$T/theme.bundle.js"
    # a community theme runs in the theme host (a new realm, assets/theme-host.bundle.js): the driver goes after it too,
    # and the host's own copy comes back when the scene ends
    if [ -n "$SCENE_COMMUNITY" ]; then
        { printf 'globalThis.SCENE_RESTART = %s;\n' "$1"; cat tests/scene_nodisks.js "$D/theme-host.bundle.js" "tests/$SCENE/driver.js"; } >"$ROOT/assets/theme-host.bundle.js"
    fi
    node tests/perf/manifest.mjs "$ROOT" "themes/zscene/$THEME/theme.bundle.js" || exit 1
}
chmod 700 "$D"
CHOSEN=
# SCENE_COMMUNITY=<folder>: an installed community theme (its theme.js, theme.json and install.json, as lord-server's
# install leaves them) copied into the private home and chosen, so the scene runs it from the theme given above
if [ -n "$SCENE_COMMUNITY" ]; then
    CID=$(basename "$SCENE_COMMUNITY")
    mkdir -p "$D/home/.local/share/lordos/themes" && cp -r "$SCENE_COMMUNITY" "$D/home/.local/share/lordos/themes/$CID" || exit 1
    # (the copy only) a crash count or a watchdog stop of the person's own sessions doesn't keep it off this one
    sed -i 's/"crashes":[0-9]*/"crashes":0/; s/"failed":"[^"]*"/"failed":""/' "$D/home/.local/share/lordos/themes/$CID/install.json"
    CHOSEN=", \"theme\": \"$CID\""
    cp "$ROOT/assets/theme-host.bundle.js" "$D/theme-host.bundle.js" || exit 1
fi
printf '{"schema": 9, "desktopChosen": true, "welcomeShown": true, "language": "%s", "mode": "%s"%s}\n' "$LANGID" "$MODE" "$CHOSEN" >"$D/home/.config/lordos/settings.json"
printf '{ "version": 1, "apps": { "screenshots": { "screen": { "state": "allow", "when": 1 } } } }\n' >"$D/home/.config/lordos/permisos.json"
run() {
    rm -f "$D/home/.cache/lordos/shell.log"
    env -u WAYLAND_DISPLAY -u DISPLAY -u LORD_SESSIOND -u LORDOS_SESSIOND -u DBUS_SESSION_BUS_ADDRESS \
        XDG_RUNTIME_DIR="$D" HOME="$D/home" LORD_GPU="${SCENE_GPU:-0}" LANG=en_US.UTF-8 LORD_HEADLESS_DRAW=1 \
        ${SCENE_PRELOAD:+LD_PRELOAD="$(realpath "$SCENE_PRELOAD")"} \
        "${SCENE_SERVER:-./build/lord-server}" --headless "${SCENE_SIZE:-1280x800}" --theme "$T/theme.bundle.js" --timeout "${SCENE_TIMEOUT:-170}" ${SCENE_ARGS:-} >"$D/server.log" 2>&1 &
    P=$!
    # the scene's client.sh, when there is one, starts its own Wayland clients once the socket is there (`client.sh RUNTIME`)
    C=
    if [ -x "tests/$SCENE/client.sh" ]; then
        for i in $(seq 1 100); do [ -S "$D/wayland-0" ] && break; sleep 0.2; done
        XDG_RUNTIME_DIR="$D" WAYLAND_DISPLAY=wayland-0 "tests/$SCENE/client.sh" "$D" >"$D/client.log" 2>&1 &
        C=$!
    fi
    for i in $(seq 1 $((${SCENE_WAIT:-160} * 2))); do grep -aq 'APP-SCENE done' "$D/home/.cache/lordos/shell.log" 2>/dev/null && break; sleep 0.5; done
    # SCENE_END: the scene ends the session itself, in so many seconds at most
    for i in $(seq 1 "${SCENE_END:-0}"); do { [ "$2" ] || ! kill -0 "$P" 2>/dev/null; } && break; sleep 1; done
    sleep 2
    grep -ah 'APP-SCENE' "$D/home/.cache/lordos/shell.log" 2>/dev/null | sed 's/.*APP-SCENE/ /'
    grep -ai 'TypeError\|ReferenceError\|exception' "$D/home/.cache/lordos/shell.log" "$D/server.log" 2>/dev/null | tail -8
    cat "$D/home/.cache/lordos/shell.log" >>"$D/all.log" 2>/dev/null
    [ -n "$C" ] && kill "$C" 2>/dev/null
    kill "$P" 2>/dev/null; sleep 1; kill -9 "$P" 2>/dev/null; P=
    [ -n "$SCENE_LOG" ] && cat "$D/server.log" "$D/home/.cache/lordos/compositor.log" >"$OUT/$SCENE-$THEME-$LANGID-$MODE-$2server.log" 2>/dev/null
    for k in $(seq 1 40); do [ -f "$D/home/shot-$k.png" ] && mv "$D/home/shot-$k.png" "$OUT/$SCENE-$THEME-$LANGID-$MODE-$2$k.png"; done
}
bundle 0
run 0 ''
if [ "$AGAIN" = restart ]; then bundle 1; run 1 r; fi
ls "$OUT"/"$SCENE-$THEME-$LANGID-$MODE"-*.png 2>/dev/null
! grep -aq 'APP-SCENE .* missing' "$D/all.log" 2>/dev/null && grep -aq 'APP-SCENE done' "$D/all.log" 2>/dev/null
