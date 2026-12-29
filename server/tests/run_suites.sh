#!/bin/sh
# run_suites.sh — runs the test programs that `make test` builds but whose own rules don't run
# them (the other suites run inside their build rule). Called from server/ by the Makefile:
#
#   make -C server test         sh tests/run_suites.sh        self-contained suites, a few seconds
#   make -C server test-full    sh tests/run_suites.sh full   also the helpers (lord-media, lord-doc),
#                                                             the sandbox and the external comparisons
#
# Exits with 1 if any suite fails. A suite whose tool or data isn't installed is reported as
# "skipped: needs X" and doesn't fail the run. Optional data: BIDI_TEST=<BidiCharacterTest.txt>,
# GRAPHEME_TEST=<GraphemeBreakTest.txt>.
cd "$(dirname "$0")/.." || exit 1
# nothing here may reach the desktop it is run on: no suite needs these, and those that need a bus or a server start their own
# (tests/privbus.h; checked by tests/privbus_test.sh)
unset DBUS_SESSION_BUS_ADDRESS DBUS_STARTER_ADDRESS DBUS_STARTER_BUS_TYPE WAYLAND_DISPLAY WAYLAND_SOCKET DISPLAY PIPEWIRE_REMOTE
mode=${1:-quick}
T=$(mktemp -d "${TMPDIR:-/tmp}/lord-suites.XXXXXX") || exit 1
trap 'rm -rf "$T"' EXIT
trap 'exit 130' INT TERM
pass=0 fails=0 skips=0 failed=''

ok()   { pass=$((pass + 1)); printf '  ok       %s\n' "$1"; }
skip() { skips=$((skips + 1)); printf '  skipped  %s: needs %s\n' "$1" "$2"; }
bad()  {                                # NAME [file with the details; default: the output]
    fails=$((fails + 1)); failed="$failed${failed:+; }$1"
    printf '  FAILED   %s\n' "$1"
    # what failed first: the checks' own lines, when the end of the output below doesn't reach them (guest-perf, 2026-12-24)
    head -n -30 "${2:-$T/out}" | grep -a 'FAIL' | head -n 10 | sed 's/^/           | (before) /'
    tail -n 30 "${2:-$T/out}" | sed 's/^/           | /'
}
# run NAME CMD...: passes when CMD exits with 0
run() { n=$1; shift; if "$@" >"$T/out" 2>&1; then ok "$n"; else bad "$n"; fi; }
# has_all FILE: every line of $T/want appears in FILE
has_all() { while IFS= read -r l; do grep -qF -- "$l" "$1" || return 1; done <"$T/want"; }
have() { command -v "$1" >/dev/null 2>&1; }

# vt NAME INPUT COLS ROWS [COLS2 ROWS2 [SEARCH]] <<EOF (exact expected grid) — terminal emulator.
# INPUT is a printf format (octal escapes: /bin/sh may be dash).
vt() {
    n=$1 in=$2; shift 2
    cat >"$T/want"
    # shellcheck disable=SC2059
    printf "$in" | build/vt-dump "$@" >"$T/out" 2>&1
    if cmp -s "$T/want" "$T/out"; then ok "$n"; else diff "$T/want" "$T/out" >"$T/diff"; bad "$n" "$T/diff"; fi
}

# ime NAME ENGINE KEYS DICT <<EOF (lines that must appear) — input methods; DICT is what to install
# when the engine needs a dictionary ("" for none). Without it, ime-test prints an empty «».
ime() {
    n=$1 eng=$2 keys=$3 dict=$4
    cat >"$T/want"
    if ! build/ime-test "$eng" "$keys" >"$T/out" 2>&1; then bad "$n"; return; fi
    if [ -n "$dict" ] && grep -qF '«»' "$T/out"; then skip "$n" "$dict"; return; fi
    if has_all "$T/out"; then ok "$n"; else bad "$n"; fi
}

# shape NAME FONT MODE ARGS... <<EOF (exact glyphs) — OpenType shaping of the bundled fonts, against
# the output of the last checked build (regression; the HarfBuzz comparison is hb_compare.py)
shape() {
    n=$1; shift
    cat >"$T/want"
    build/shape-test "$@" >"$T/out" 2>&1
    if cmp -s "$T/want" "$T/out"; then ok "$n"; else diff "$T/want" "$T/out" >"$T/diff"; bad "$n" "$T/diff"; fi
}

quick() {
    echo "== suites (tests/run_suites.sh)"
    # the cube's snapshots (docs/CUBE.md "Snapshots"): nothing reaches their pixels (static checks), and on Mesa's
    # software renderer through a render node: protected boxes filled before the texture is kept, every read back refused
    run "cube-snap-sec (no capture, Hands, broker or remote path reaches a cube snapshot)" sh tests/cube_snap_sec.sh
    if [ -x build/cube-snap-gpu-test ]; then
        rn=$(ls /dev/dri/renderD* 2>/dev/null | head -n 1)
        if [ -n "$rn" ]; then
            GBM_ALWAYS_SOFTWARE=1 build/cube-snap-gpu-test "$rn" >"$T/out" 2>&1
            case $? in
                0) ok "cube-snap-gpu-test (snapshot fill and no-readback, llvmpipe)" ;;
                77) skip "cube-snap-gpu-test" "a render node with Mesa's software renderer" ;;
                *) bad "cube-snap-gpu-test (snapshot fill and no-readback, llvmpipe)" ;;
            esac
        else skip "cube-snap-gpu-test" "a render node (/dev/dri/renderD*)"; fi
    else skip "cube-snap-gpu-test" "build/cube-snap-gpu-test (make, Mesa's -dev packages)"; fi
    # a full-screen buffer shown directly and then composed again, with the real Mesa of every render node (#573): only
    # buffers of its own, offscreen. An Intel card is the one that ends the process when a buffer's handle is lost
    if [ -x build/scanout-test ]; then
        srun=0
        for rn in /dev/dri/renderD*; do
            [ -r "$rn" ] && [ -w "$rn" ] || continue
            build/scanout-test "$rn" >"$T/out" 2>&1
            case $? in
                0) ok "scanout-test $(basename "$rn") (direct scanout keeps Mesa's handles)"; srun=1 ;;
                77) ;;
                *) bad "scanout-test $(basename "$rn") (direct scanout keeps Mesa's handles)"; srun=1 ;;
            esac
        done
        [ "$srun" = 1 ] || skip "scanout-test (real Mesa)" "a render node with EGL that imports dmabufs"
    else skip "scanout-test (real Mesa)" "build/scanout-test (make, Mesa's -dev packages)"; fi
    # an app's window lets nothing of what is behind it show beside its frame, still or dragged, at every display scale
    # (GitHub #691): offscreen, on every render node
    if [ -x build/winhole-test ]; then
        wrun=0
        for rn in /dev/dri/renderD*; do
            [ -r "$rn" ] && [ -w "$rn" ] || continue
            build/winhole-test "$rn" >"$T/out" 2>&1
            case $? in
                0) ok "winhole-test $(basename "$rn") (no gap between a window's frame and its app)"; wrun=1 ;;
                77) ;;
                *) bad "winhole-test $(basename "$rn") (no gap between a window's frame and its app)"; wrun=1 ;;
            esac
        done
        [ "$wrun" = 1 ] || skip "winhole-test" "a render node with EGL"
    else skip "winhole-test" "build/winhole-test (make, Mesa's -dev packages)"; fi
    # terminal emulator (examples of docs/TERMINAL.md and docs/VM-SETUP.md)
    vt "vt-dump: colors, resize and search" 'hello\033[31m red\r\n' 20 5 12 6 red <<'EOF'
--- 20x5 cursor 0,1 history 0 alt 0
   |hello red|
   ||
   ||
   ||
   ||
--- 12x6 cursor 0,1 history 0 alt 0
   |hello red|
   ||
   ||
   ||
   ||
   ||
search 'red': 1 matches
EOF
    # (the expected grid has "e" + U+0301, as the emulator keeps it)
    vt "vt-dump: combining mark and flag (mode 2027)" 'e\314\201\033[?2027h\360\237\207\246\360\237\207\267' 10 2 <<'EOF'
--- 10x2 cursor 3,0 history 0 alt 0
   |[é][🇦🇷]|
   ||
EOF
    # an inline image (OSC 1337 File=): a 2x2 PNG is placed; the same PNG with an empty first IDAT is refused before
    # stb_image sees it (src/ui/pngcheck.h)
    vt "vt-dump: inline PNG" 'a\033]1337;File=inline=1:iVBORw0KGgoAAAANSUhEUgAAAAIAAAACCAYAAABytg0kAAAAEUlEQVR4nGP4z8DwH4QZYAwAR8oH+WdZbrcAAAAASUVORK5CYII=\007b' 10 3 <<'EOF'
--- 10x3 cursor 3,0 history 0 alt 0
   |a.b|
   ||
   ||
images: 1
EOF
    vt "vt-dump: inline PNG with an empty first IDAT refused" 'a\033]1337;File=inline=1:iVBORw0KGgoAAAANSUhEUgAAAAIAAAACCAYAAABytg0kAAAAAElEQVQ1rwYeAAAAEUlEQVR4nGP4z8DwH4QZYAwAR8oH+WdZbrcAAAAASUVORK5CYII=\007b' 10 3 <<'EOF'
--- 10x3 cursor 2,0 history 0 alt 0
   |ab|
   ||
   ||
EOF
    vt "vt-dump: reflow with wide characters" '123456789日本語\r\n' 10 3 7 3 <<'EOF'
--- 10x3 cursor 0,2 history 0 alt 0
  +|123456789|
   |日本語|
   ||
--- 7x3 cursor 0,2 history 1 alt 0
h +|1234567|
  +|89日本|
   |語|
   ||
EOF
    # (the Terminal's triggers: each screen line after the absolute row it starts on, a wrapped one whole)
    vt "vt-dump: screen lines with their rows" 'a\r\nerror\r\nabcdefghijkl\r\nerror\r\nb\r\nc' 5 4 5 4 --lines <<'EOF'
--- 5x4 cursor 1,3 history 4 alt 0
h  |a|
h  |error|
h +|abcde|
h +|fghij|
   |kl|
   |error|
   |b|
   |c|
--- 5x4 cursor 1,3 history 4 alt 0
h  |a|
h  |error|
h +|abcde|
h +|fghij|
   |kl|
   |error|
   |b|
   |c|
lines:
2	abcdefghijkl
5	error
6	b
7	c
EOF

    shape "shape-test: Inter kerning (GPOS)" ../assets/fonts/Inter-Regular.ttf ui latn 0 AVATAR <<'EOF'
2@0,0|456@1273,0|2@2546,0|411@3785,0|2@4933,0|384@6346,0
EOF
    shape "shape-test: JetBrains Mono ligatures (GSUB)" ../assets/fonts/JetBrainsMono-Regular.ttf liga 'a->b != c' <<'EOF'
189|1742|881|214|958|1742|912|958|215
EOF

    ime "ime-test: hangul" hangul gksrmf "" <<'EOF'
committed: 한
preedit: 글
EOF
    # (#163) Shift alone (+, sent before every capital) keeps the syllable: ㅆ and ㄲ as finals, ㅒ and ㅖ after an initial
    ime "ime-test: hangul Shift jamo" hangul 'dl+T_qk+R_rk+Rk_dl+Tdj_r+O_d+P_+dl+T_' "" <<'EOF'
committed: 있 밖 가까 있어 걔 예 있
EOF
    # (ws170 QA BUG-20) a key that is no jamo (Space, punctuation, Enter) commits the syllable first, then types itself;
    # js_key renders that commit before the key reaches the field
    ime "ime-test: hangul Space and punctuation commit first" hangul 'rk_+Qk_dk.x' "" <<'EOF'
committed: 가 빠 아.
preedit: ㅌ
EOF
    ime "ime-test: hangul Enter commits first" hangul 'rk^' "" <<'EOF'
committed: 가
EOF
    # every double final consonant, and how one splits when a vowel follows
    ime "ime-test: hangul double finals" hangul 'rkrt_ahrt_dksw_dksg_ekfr_tkfa_sjfq_rhft_gkfx_dmfv_dlfg_djqt_ekfrl_dkswdk_djqtdj_' "" <<'EOF'
committed: 갃 몫 앉 않 닭 삶 넓 곬 핥 읊 잃 없 달기 앉아 없어
EOF
    ime "ime-test: kana" kana toukyou_ "skkdic" <<'EOF'
preedit: 東京
EOF
    ime "ime-test: pinyin" pinyin nihao_ "rime-data-pinyin-simp" <<'EOF'
committed: 你好
EOF

    # bidi: the Unicode conformance file isn't in the repository
    bidi=${BIDI_TEST:-}
    for f in /usr/share/unicode/BidiCharacterTest.txt /usr/share/unicode-data/BidiCharacterTest.txt tests/BidiCharacterTest.txt; do
        [ -z "$bidi" ] && [ -r "$f" ] && bidi=$f
    done
    if [ -n "$bidi" ] && [ -r "$bidi" ]; then run "bidi-test: $(basename "$bidi")" build/bidi-test "$bidi"
    else skip "bidi-test" "BidiCharacterTest.txt (unicode-data, or BIDI_TEST=<file>)"; fi
    # grapheme clusters (what the arrows and Backspace step over) and the caret's edges in mixed directions
    gbt=${GRAPHEME_TEST:-}
    for f in /usr/share/unicode/auxiliary/GraphemeBreakTest.txt /usr/share/unicode-data/auxiliary/GraphemeBreakTest.txt tests/GraphemeBreakTest.txt; do
        [ -z "$gbt" ] && [ -r "$f" ] && gbt=$f
    done
    if [ -n "$gbt" ] && [ -r "$gbt" ]; then run "bidi-test: carets and $(basename "$gbt")" build/bidi-test "$gbt"
    else run "bidi-test: carets" build/bidi-test; skip "bidi-test: graphemes" "GraphemeBreakTest.txt (unicode-data, or GRAPHEME_TEST=<file>)"; fi

    # Thai word breaks: the dictionary is libthai-data's; the comparison needs libthai itself
    if [ ! -r /usr/share/libthai/thbrk.tri ]; then skip "thbrk-test" "libthai-data (/usr/share/libthai/thbrk.tri)"
    elif pkg-config --exists libthai 2>/dev/null && have python3; then run "thbrk-test against libthai" sh tests/thbrk_compare.sh
    else
        run "thbrk-test (dictionary)" sh -c 'build/thbrk-test < tests/th-break.txt'
        skip "thbrk_compare.sh" "libthai-dev and python3"
    fi

    # Alma's runtime renders (assets/mascot, what sdk/mascot.js draws) are the ones the 3D masters give (tools/gen-mascot.py)
    if ! have python3 || ! python3 -c 'import PIL, numpy' 2>/dev/null; then skip "gen-mascot --check" "python3 with Pillow and NumPy"
    else run "gen-mascot --check (assets/mascot)" python3 -I ../tools/gen-mascot.py --check; fi

    # the toolkit audit's plain X11 harness (lordos-testbench --toolkits, docs/TOOLKIT-AUDIT.md) against a private Xvfb
    if ! have python3; then skip "toolkit-audit x11.py" "python3"
    elif ! have Xvfb; then skip "toolkit-audit x11.py" "Xvfb"
    else run "toolkit-audit x11.py" python3 -I ../tools/toolkit-audit/x11_test.py; fi

    run "sound-test" build/sound-test
    run "mic-source-test (the microphone a recording opens, the level meter; a pretend sound server)" build/mic-source-test
    # the same from the call: lord.media.cameraRecord and audioRecord, lord.sound.meter, to the sound server
    sh tests/mic_source_headless.sh >"$T/out" 2>&1
    case $? in
        0) ok "mic-source (tests/mic_source_scene, headless lord-server-test: the chosen microphone, never a monitor, permission, agent)" ;;
        77) skip "mic-source" "build/lord-server-test, build/pulse-fake and build/lord-media (make)" ;;
        *) bad "mic-source (tests/mic_source_scene, headless lord-server-test)"; cat "$T/out" ;;
    esac
    # lordos-issue's parsers of untrusted text (packaging/bin/lordos-issue): the WAYLAND_DEBUG scrubbing, the programs on the
    # Wayland and X11 sockets, lordos-testbench --globals' summary, --app with a fake program (tests/data/lordos-issue)
    run "session-keep-test (lordos-keep@.service and its PAM file, as approved)" bash tests/session_keep_test.sh
    run "lordos-issue-test (WAYLAND_DEBUG scrubbing, connected programs, --app)" sh tests/lordos_issue_test.sh
    # WebAssembly modules: built by tests/wasm/build.sh (*.wasm is not committed)
    if [ -f tests/wasm/demo.wasm ] && [ -f tests/wasm/api.wasm ] || { have clang && have wasm-ld && have wat2wasm && sh tests/wasm/build.sh >"$T/out" 2>&1; }; then
        run "wasm-test" build/wasm-test
        run "wasm-js-test" build/wasm-js-test
    else
        skip "wasm-test, wasm-js-test" "clang, lld (wasm-ld) and wabt (wat2wasm) to build tests/wasm"
    fi
    run "net-test crypto" build/net-test crypto
    run "net-test errors" build/net-test errors
    run "net-test managers" build/net-test managers
    run "net-test nmtake" build/net-test nmtake
    run "net-test ifdtake" build/net-test ifdtake
    run "net-test prochold" build/net-test prochold
    run "net-test ifwatch" build/net-test ifwatch
    run "net-test wake" build/net-test wake
    run "net-test wifi-saved" build/net-test wifi-saved
    run "net-test wireless" build/net-test wireless
    run "net-test wifi-status" build/net-test wifi-status
    run "net-test wifi-hidden" build/net-test wifi-hidden
    run "pkg-test" build/pkg-test
    run "pkg-asan-test (pkg-test under AddressSanitizer, #462)" build/pkg-asan-test
    # (0.8.8.9) lordos + lordos-web updated together: the engine's dpkg order against a real dpkg in a throwaway root
    if have dpkg && have dpkg-deb; then run "pkg-breaks-dpkg-test (lordos + lordos-web, dpkg --root)" sh tests/pkg_breaks_dpkg_test.sh
    else skip "pkg-breaks-dpkg-test" "dpkg and dpkg-deb"; fi
    # a .deb file that conflicts with grub-efi-ia32 on a computer with a 32-bit EFI: refused before dpkg (docs/ISO.md)
    if have dpkg-deb && unshare -rm true 2>/dev/null; then run "pkg-local-ia32-test (a private namespace)" sh tests/pkg_local_ia32_test.sh
    else skip "pkg-local-ia32-test" "dpkg-deb and unshare with user namespaces"; fi
    # the key a Raspberry Pi image trusts for apt is exactly the expected one (tools/release/pgp-one-key.sh)
    if have gpg; then run "pgp-one-key (tests/pgp_one_key_test.sh)" sh tests/pgp_one_key_test.sh
    else skip "pgp-one-key" "gpg"; fi
    run "fsops-test" build/fsops-test
    # Mail's Microsoft sign-in: lord-oauthcb's request parser (cases + fuzz) and the binary over loopback
    run "oauthcb-test (lord-oauthcb parser, fuzz, loopback end to end)" build/oauthcb-test
    run "portal-check-test" build/portal-check-test
    # the guard of all that speaks on a session bus; first, before anything that does
    sh tests/privbus_test.sh >"$T/out" 2>&1; case $? in
        0) ok "privbus-test (no test reaches the running desktop)" ;; 77) skip "privbus-test" "bwrap, dbus-daemon and busctl" ;; *) bad "privbus-test" ;; esac
    if have dbus-daemon; then run "portal-gs-test (GlobalShortcuts over a private bus)" build/portal-gs-test
    else skip "portal-gs-test" "dbus-daemon"; fi
    if have dbus-daemon; then run "portal-cast-test (ScreenCast restore token, Screenshot, FileChooser lending)" build/portal-cast-test
    else skip "portal-cast-test" "dbus-daemon"; fi
    if ! have dbus-daemon; then skip "portal-id-test" "dbus-daemon"
    elif [ ! -x /usr/lib/systemd/systemd-socket-proxyd ]; then skip "portal-id-test" "systemd-socket-proxyd (systemd)"
    else run "portal-id-test (which program asks for the screen, with real processes over a private bus)" build/portal-id-test; fi
    if have dbus-daemon; then run "portal-away-test (the screen asked for around a lock, a console and a user switch, with the session's own code)" build/portal-away-test
    else skip "portal-away-test" "dbus-daemon"; fi
    if have dbus-daemon; then run "portal-open-test (OpenURI.OpenFile, FileManager1 and lord-open over a private bus)" build/portal-open-test
    else skip "portal-open-test" "dbus-daemon"; fi
    if have dbus-daemon; then run "webalive-test (a web app that hangs is started again, over a private bus)" build/webalive-test
    else skip "webalive-test" "dbus-daemon"; fi
    run "fsasync-test" build/fsasync-test
    run "fssave-test (a save on a slow disk, ASan)" build/fssave-test
    run "speaksave-test (speech saved as a sound file)" build/speaksave-test
    if have setarch; then run "fssave-test (TSan)" setarch -R build/fssave-tsan; else skip "fssave-test (TSan)" "setarch"; fi
    if have node; then run "saves-model-test (what waits for a file being written; the editor)" node tests/saves_model_test.mjs; fi
    run "fssearch-test" build/fssearch-test
    run "netcache-test" build/netcache-test
    run "droidshare-test" build/droidshare-test
    run "bgsave-test (#250: saves off the interface's thread)" build/bgsave-test
    run "fonts-cache-test (QA ws229: the font catalog's cache, its first scan on a thread)" build/fonts-cache-test
    run "fswatch-test" build/fswatch-test
    run "loginonce-test (what starts with the session starts once)" build/loginonce-test
    if have node; then run "fs-watch-sdk-test (sdk/fs.js watch)" node tests/fs_watch_sdk_test.mjs; fi
    if have node; then run "desk-icons-watch-test (sdk/deskicons.js follows the Desktop folder)" node tests/desk_icons_watch_test.mjs; fi
    run "sign-test" build/sign-test
    # migration 008: a tablet's power-button defaults (packaging/migrations, issue #131)
    run "migration 008 tablet-power" sh tests/migration_tablet_power_test.sh
    # (#187) another display manager enabled next to lordos.service: the package's postinst warns (packaging/bin)
    run "dm-check-test (packaging/bin/lordos-dm-check)" sh tests/dm_check_test.sh
    # (0.8.8.9) the Chromium-based browsers' initial preferences (src/pkg/browserprefs.c) and migration 009
    run "browserprefs-test" build/browserprefs-test
    run "migration 009 chromium-family" sh tests/migration_chromium_family_test.sh
    # (0.8.9.6) shared memory's huge pages for Machines: shmem_enabled never -> advise, nothing else (docs/VIRTUALIZATION.md 3.7.2)
    run "migration 011 shmem-huge-pages" sh tests/migration_shmem_huge_test.sh
    run "migration 014 grub-meta" sh tests/migration_grub_meta_test.sh
    # (0.8.10) GRUB through the firmware's GOP on UEFI systems beside another one (rc1 dual-boot test: Windows chainloaded on a garbled screen)
    run "migration 015 grub-gop" sh tests/migration_grub_gop_test.sh
    # (0.8.10.1) zram swap by default: started once on a running system, never fstab or the swap file
    run "migration 016 zram" sh tests/migration_zram_test.sh
    # (0.8.10.3) that swap is turned off last at a shutdown: both files, as the package installs them (#500)
    run "zram at shutdown" sh tests/zram_shutdown_test.sh
    # (0.8.10.1) the memory pressure guard on by default: written once, a later "off" stays off
    run "migration 017 memory-guard" sh tests/migration_memguard_test.sh
    # (0.8.10.3) the Android images became a package: the removed image actions' temporary files go, the images stay
    run "migration 018 android-image leftovers" sh tests/migration_android_images_test.sh
    # (0.8.10.3) USB scanners: the scanner group made and every person's account in it (GitHub #370)
    run "migration 019 scanner-group" sh tests/migration_scanner_group_test.sh
    run "migration 020 folder-sharing, and the unit's limits" sh tests/migration_folder_sharing_test.sh
    # (0.8.10.6) Debian's sources over HTTPS: only the files LordOS wrote, only when HTTPS answers; and the images' (#637)
    run "migration 021 https-sources, and the images' sources" sh tests/migration_https_sources_test.sh
    # (0.8.10.6) the daily check said at the first start, and a wrong clock (sdk/updates.js, #637)
    if have node; then run "updates-test (the daily check's notices)" node tests/updates_test.mjs
    else skip "updates-test" "node"; fi
    # (0.8.9.6) LordOS as a Machines guest: the agent port for the video group, lordos-guest started after the update
    run "migrations 012, 013 guest-agent port" sh tests/migration_guest_port_test.sh
    # the LordOS Guest Tools disc's installer: its choices per package manager, init system and prompt (tools/guest/install.sh)
    run "guest-tools install.sh (--plan)" sh tests/guest_tools_install_test.sh
    # fastfetch / neofetch fall back to lordos-fetch; the real package wins (packaging/fallback-bin)
    run "fetch-fallback (fastfetch, neofetch)" sh tests/fetch_fallback_test.sh
    run "adb-wrapper (packaging/android-bin/adb)" sh tests/adb_wrapper_test.sh
    run "mmdb-test" build/mmdb-test
    run "canvas-test" build/canvas-test
    run "imgops-test" build/imgops-test
    run "arcpath-test" build/arcpath-test
    run "ipp-test" build/ipp-test
    run "tp-test" build/tp-test
    run "fan-test" build/fan-test
    run "term-damage-test" build/term-damage-test
    run "symbols-font-test (the second part of Noto's symbols, and nothing else changes)" build/symbols-font-test
    run "freespace-test" build/freespace-test
    run "install-plan-test" build/install-plan-test
    # the firewall rule sheet's parser (sdk/fwrule.js) against the same cases as build/fwdest-test
    if have node; then run "remotecert-test (sdk/remotecert.js)" node tests/remotecert_test.mjs; fi
    if have node; then run "vaultwire-test (sdk/vaultwire.js: an answer only from the vault that was asked)" node tests/vaultwire_test.mjs; fi
    if have node; then run "flatpak-folders-model-test (sdk/flatpakfoldersmodel.js)" node tests/flatpak_folders_model_test.mjs; fi
    if have node; then run "wl-input-gate-test (what goes to an Android window)" node tests/wl_input_gate_test.mjs; fi
    if have node; then run "android-share-model-test (sdk/androidsharemodel.js)" node tests/android_share_model_test.mjs; fi
    if have node; then run "settings-region-status-test (QA Round 15 TZ-1: Language & Region's admin replies translated, every language)" node tests/settings_region_status_test.mjs; fi
    if have node; then run "theme-stack-model-test (sdk/themestackmodel.js: the windows' order across a theme switch)" node tests/theme_stack_model_test.mjs; fi
    if have node; then run "android-sys-model-test (sdk/androidsysmodel.js: the Android lifecycle)" node tests/android_sys_model_test.mjs; fi
    if have node; then run "android-gpu-model-test (sdk/androidgpumodel.js: the graphics card for Android, its start judged)" node tests/android_gpu_model_test.mjs; fi
    if have node; then run "android-camera-model-test (sdk/androidcammodel.js: the computer's camera for Android apps)" node tests/android_camera_model_test.mjs; fi
    if have node; then run "android-microg-model-test (sdk/microgmodel.js: microG's switch, M2–M6)" node tests/android_microg_model_test.mjs; fi
    if have node; then run "remotedesk-test (sdk/remotedeskmodel.js)" node tests/remotedesk_test.mjs; fi
    if have node; then run "root-guard-test (runtime: an error in the shell mounts it again, never a black desktop)" node tests/root_guard_test.mjs; fi
    if have node; then run "watchdog-stop-test (runtime: React goes on after the watchdog stopped a task, nothing half-applied)" node tests/watchdog_stop_test.mjs; fi
    if have node; then run "text-node-leak-test (runtime: a text React takes out by itself is destroyed in lord-server, once)" node tests/text_node_leak_test.mjs; fi
    if have node; then run "store-subscribers-test (sdk/store.js: one failing subscriber skips none)" node tests/store_subscribers_test.mjs; fi
    if have node; then run "monitor-denied-test (Monitor → Network: Recently denied, every direction)" node tests/monitor_denied_test.mjs; fi
    if have node; then run "place-model-test (sdk/placemodel.js)" node tests/place_model_test.mjs; fi
    if have node; then run "file-undo-model-test (sdk/fileundomodel.js: Files' Undo and Redo never overwrite)" node tests/file_undo_model_test.mjs; fi
    if have node; then run "window-corners-test (sdk/cornermodel.js, a frame's corners)" node tests/window_corners_test.mjs; fi
    if have node; then run "window-menu-model-test (sdk/windowmenumodel.js, Linux apps: one menu bar)" node tests/window_menu_model_test.mjs; fi
    if have node; then run "gtk-menus-model-test (sdk/gtkmenusmodel.js, GTK apps' menus in the menu bar)" node tests/gtk_menus_model_test.mjs; fi
    if have node; then run "launcher-grid-model-test (sdk/launchergridmodel.js, terminal programs off the launcher)" node tests/launcher_grid_model_test.mjs; fi
    if have node; then run "app-search-test (sdk/appsearchmodel.js and every app's search words in every language)" node tests/app_search_test.mjs; fi
    if have node; then run "hands-model-test (sdk/handsmodel.js, Hands' reader)" node tests/hands_model_test.mjs; fi
    if have node; then run "hands-app-model-test (sdk/handsappmodel.js, an isolated app's tree for Hands)" node tests/hands_app_model_test.mjs; fi
    if have node; then run "hands-event-model-test (sdk/handsevent.js: an app's event for Hands is closed words and numbers, paused while Hands is off)" node tests/hands_event_model_test.mjs; fi
    if have node; then run "mail-hands-events-test (apps/mail/handseventsmodel.js: what Mail tells Hands, no content, all of it in lord-server's table)" node tests/mail_hands_events_test.mjs; fi
    if have node; then run "app-hands-events-test (apps/{calendar,contacts,notes,terminal,settings,editor}/handseventsmodel.js: what each app tells Hands, no content, all of it in lord-server's table)" node tests/app_hands_events_test.mjs; fi
    if have node; then run "alma-hands-model-test (sdk/almahandsmodel.js: Alma's tool loop for Hands with a scripted model: closed tools, asked first, bounded, Stop)" node tests/alma_hands_model_test.mjs; fi
    # Alma with a REAL model on a private desktop (tests/alma_eval.mjs: 28 orders, about ten minutes on half the cores): only
    # when asked for with ALMA_EVAL=1, and then only where the model, the engine and build/alma-agent-body are (77: skipped)
    if have node && [ -n "$ALMA_EVAL" ]; then node tests/alma_eval.mjs >"$T/out" 2>&1; rc=$?; if [ $rc = 0 ]; then ok "alma-eval (Alma's Hands loop with the installed model; its numbers: node tests/alma_eval.mjs)"; elif [ $rc = 77 ]; then skip "alma-eval" "$(sed -n 's/^alma-eval: skipped: needs //p' "$T/out" | head -n 1)"; else bad "alma-eval"; fi
    else skip "alma-eval (Alma's Hands loop with a real model)" "ALMA_EVAL=1, the installed model and about ten minutes"; fi
    if have node; then run "hands-events-model-test (sdk/handseventsmodel.js, the desktop's events for Hands)" node tests/hands_events_model_test.mjs; fi
    if have node; then run "hands-log-model-test (sdk/handslogmodel.js, the action log's rows)" node tests/hands_log_model_test.mjs; fi
    if have node; then run "hands-audit-model-test (sdk/handsauditmodel.js, the audit trail's records, filters and export)" node tests/hands_audit_model_test.mjs; fi
    if have node; then run "hands-deny-test (sdk/handsdeny.js, the surfaces an agent never reaches)" node tests/hands_deny_test.mjs; fi
    # Hands end to end: lordos-mcp --headless against a private desktop (Notes import, a permission prompt, the banner's Stop)
    if have python3; then python3 -I tests/hands_e2e.py >"$T/out" 2>&1; rc=$?; if [ $rc = 0 ]; then ok "hands-e2e (lordos-mcp --headless)"; elif [ $rc = 77 ]; then skip "hands-e2e" "npm run build and make"; else bad "hands-e2e (lordos-mcp --headless)"; fi; fi
    if have node; then run "protect-model-test (sdk/protectmodel.js, Machines' protected machines)" node tests/protect_model_test.mjs; fi
    run "spectrum-test" build/spectrum-test
    if have node; then run "soundwave-model-test (sdk/soundwavemodel.js, widgetgrid.js pins)" node tests/soundwave_model_test.mjs; fi
    if have node; then run "crashreport-test (sdk/crashreport.js, an app crash's Copy details)" node tests/crashreport_test.mjs; fi
    if have node; then run "admin-js-test (sdk/admin.js: PROGRESS is progress, not the answer)" node tests/admin_js_test.mjs; fi
    if have node; then run "installer-disk-model-test (apps/installer/diskmodel.js, #280)" node tests/installer_disk_model_test.mjs; fi
    if have node; then run "installer-warnings-test (apps/installer/warningsmodel.js, Windows warnings W1-W4, the T1 chip's EFI partition)" node tests/installer_warnings_test.mjs; fi
    if have node; then run "installer-manual-test (apps/installer/manualmodel.js, the Advanced editor: closed mount points, BIOS and UEFI, plan fields)" node tests/installer_manual_test.mjs; fi
    if have node; then run "installer-templates-test (apps/installer/templates.js, Simple / Separate /home / Server, 20 GB to 4 TB, 2 to 64 GB of RAM)" node tests/installer_templates_test.mjs; fi
    if have node; then run "filepicker-model-test (sdk/filepickermodel.js, the system file dialog)" node tests/filepicker_model_test.mjs; fi
    if have node; then run "folder-kinds-test (sdk/folderkinds.js + folderglyphs.js, the special folders' glyphs, #303)" node tests/folder_kinds_test.mjs; fi
    if have node; then run "files-scrollmemo-test (apps/files/scrollmemo.js, each tab's scroll per place, #407)" node tests/files_scrollmemo_test.mjs; fi
    if have node; then run "files-sidebar-model-test (apps/files/sidebarmodel.js, Favorites order/hide/reorder, #303)" node tests/files_sidebar_model_test.mjs; fi
    # every place that writes to the disk: none with what is inside a safe
    if have node; then run "safe-outside-test (docs/ENCRYPTED-DISKS.md section 7: what is inside a safe isn't written outside)" node tests/safe_outside_test.mjs; fi
    if have node; then run "safe-clipboard-test (sdk/clipboard.js: nothing copied since a safe was open is saved)" node tests/safe_clipboard_test.mjs; fi
    if have node; then run "print-forget-test (sdk/printforget.js: what is printed from a safe leaves the printing system)" node tests/print_forget_test.mjs; fi
    if have node; then run "safe-model-test (sdk/safemodel.js, safes: names, places, states, the sidebar, closing, ways, errors)" node tests/safe_model_test.mjs; fi
    if have node; then run "files-split-model-test (apps/files/splitmodel.js, the split view: two panes, swap, F3/Tab/F5/F6, copy/move to the other pane)" node tests/files_split_model_test.mjs; fi
    if have node; then run "trash-menu-model-test (sdk/trashmenumodel.js, the Trash's quick menu, #303)" node tests/trash_menu_model_test.mjs; fi
    if have node; then run "calculator-model-test (apps/calculator/model.js, % and ±, #271)" node tests/calculator_model_test.mjs; fi
    if have node; then run "statusplace-test (sdk/statusplace.js)" node tests/statusplace_test.mjs; fi
    if have node; then run "logfile-test (sdk/logfile.js)" node tests/logfile_test.mjs; fi
    if have node; then run "browserframe-notes-test (sdk/browserframe.js, #222)" node tests/browserframe_notes_test.mjs; fi
    if have node; then run "menubar-model-test (sdk/menubarmodel.js, sdk/ticker.js)" node tests/menubar_model_test.mjs; fi
    if have node; then run "app-menus-model-test (sdk/appmenusmodel.js: the menu bar is told only when an app's menus changed)" node tests/app_menus_model_test.mjs; fi
    if have node; then run "themes-sync-test (tools/themes-sync.mjs: themes/<id> is the pinned LordOS-themes commit)" node tests/themes_sync_test.mjs; fi
    if have node; then run "codesig-pkgs-test (lordos-themes: codesig.c's package table = tools/code-manifest.mjs, no overlap)" node tests/codesig_pkgs_test.mjs; fi
    sh tests/sign_code_test.sh >"$T/out" 2>&1
    case $? in
        0) ok "sign-code-test (tools/release/sign-code.sh and sign-themes.sh with a throwaway key)" ;;
        77) skip "sign-code-test" "openssl with Ed25519 and node" ;;
        *) bad "sign-code-test (tools/release/sign-code.sh, sign-themes.sh)"; cat "$T/out" ;;
    esac
    # the cube's GL pass on a surfaceless context (mk/cube.mk); a software renderer only unless CUBE_RENDER_HW=1
    if [ -x build/cube-render-test ]; then
        build/cube-render-test >"$T/out" 2>&1
        case $? in
            0) ok "cube-render-test (src/cube/view.c: prism, glass, interior order, no read back of cube textures)" ;;
            77) skip "cube-render-test" "$(sed -n 's/^cube-render-test: skipped: needs //p' "$T/out" | head -n 1)" ;;
            *) bad "cube-render-test (src/cube/view.c)" ;;
        esac
    else skip "cube-render-test" "a build with Mesa (GPU=1)"; fi
    if have node; then run "editor-scrollbar-test (apps/editor/scrollbar.js)" node tests/editor_scrollbar_test.mjs; fi
    if have node; then run "editor-recent-test (apps/editor/recent.js, File → Open Recent, #113)" node tests/editor_recent_test.mjs; fi
    if have node; then run "editor-wrap-test (apps/editor/wrapmodel.js, View → Wrap Long Lines, #264)" node tests/editor_wrap_test.mjs; fi
    if have node; then run "backup-model-test (apps/backup/model.js exclusions, FilePicker cloud={false}, #200)" node tests/backup_model_test.mjs; fi
    if have node; then run "backup-status-model-test (sdk/backupstatusmodel.js: the bar item idle, running, error; its menu)" node tests/backup_status_model_test.mjs; fi
    if have node; then run "backup-fixture-test (tests/fixtures/backup-status-jobs.json: every state of the jobs, docs/BACKUP-JOBS.md 16.5)" node tests/backup_fixture_test.mjs; fi
    if have node; then run "mem-figure-test (sdk/memfigure.js)" node tests/mem_figure_test.mjs; fi
    if have node; then run "openwith-model-test (sdk/openwithmodel.js, Files' Open with providers)" node tests/openwith_model_test.mjs; fi
    if have node; then run "vm-openwith-test (apps/machines/openwith.js, a machine in Open with)" node tests/vm_openwith_test.mjs; fi
    run "xferwrite-test (src/vm/xferwrite.c, xferquar.c: a machine writing into its transfer folder, the list and the quarantine, #292)" build/xferwrite-test
    if have node; then run "vm-xfer-test (apps/machines/xfer.js, apps/files/quarantine.js: the file copy panel, files from a machine)" node tests/vm_xfer_test.mjs; fi
    if have node; then run "guest-apps-test (sdk/guestappsmodel.js, guest apps in the launcher)" node tests/guest_apps_test.mjs; fi
    if have node; then run "theme-gallery-test (sdk/themegallery.js, Settings → Appearance)" node tests/theme_gallery_test.mjs; fi
    if have node; then run "theme-mode-test (theme.json mode: the mode follows the theme, sdk/thememeta.js themeModePatch)" node tests/theme_mode_test.mjs; fi
    if have node; then run "theme-supports-test (theme.json \"supports\": what Settings shows per style; the hero's Preview)" node tests/theme_supports_test.mjs; fi
    if have node; then run "style-colors-model-test (#481: custom accent, active window border, widgets colour; sdk/stylecolorsmodel.js)" node tests/style_colors_model_test.mjs; fi
    if have node; then run "theme-carry-model-test (QA Round 12 TL-1: unsaved work across a theme switch, the editor's tabs; sdk/themecarrymodel.js)" node tests/theme_carry_model_test.mjs; fi
    if have node; then run "theme-catalog-model-test (sdk/themecatalog.js: Settings → Appearance's gallery with the verified styles catalog)" node tests/theme_catalog_model_test.mjs; fi
    # lord-upscale end to end on the processor (a converted random model against NumPy), its refusals and its sandbox
    # (also on the GPU when there is a render node); skipped without the ncnn source (tools/upscale/fetch-ncnn.sh)
    sh tests/upscale_test.sh >"$T/out" 2>&1
    case $? in
        0) ok "upscale-test (lord-upscale: Real-ESRGAN on ncnn, refusals, confinement)" ;;
        77) skip "upscale-test" "build/lord-upscale (sh tools/upscale/fetch-ncnn.sh; make) and python3-numpy" ;;
        *) bad "upscale-test (lord-upscale: Real-ESRGAN on ncnn, refusals, confinement)" ;;
    esac
    if have node; then run "dictate-model-test (sdk/dictatemodel.js: Mail's Dictate, where the heard words go)" node tests/dictate_model_test.mjs; fi
    # lord-stt end to end (whisper.cpp's sample, when a Whisper model is installed or LORDOS_STT_MODEL names one), its
    # refusals and its sandbox; skipped without the whisper.cpp source (tools/stt/fetch-whispercpp.sh)
    sh tests/stt_test.sh >"$T/out" 2>&1
    case $? in
        0) ok "stt-test (lord-stt: Whisper on whisper.cpp, refusals, confinement)" ;;
        77) skip "stt-test" "build/lord-stt (sh tools/stt/fetch-whispercpp.sh; make)" ;;
        *) bad "stt-test (lord-stt: Whisper on whisper.cpp, refusals, confinement)" ;;
    esac
    if have node; then run "themes-catalog-test (tools/themes-catalog.mjs: lordos.org/themes/catalog.json, its schema and checks)" node tests/themes_catalog_test.mjs; fi
    if have node; then run "themec-test (tools/themec/themec.js: the community theme compiler and its checks)" node tests/themec_test.mjs; fi
    if have node; then run "power-model-test (sdk/powermodel.js: a countdown a community theme started never confirms)" node tests/power_model_test.mjs; fi
    if have node; then run "theme-keys-model-test (sdk/themekeysmodel.js: a theme never hears keys LordOS takes)" node tests/theme_keys_model_test.mjs; fi
    if have node; then run "theme-focus-model-test (sdk/themefocusmodel.js: a theme's text focus is its own, never LordOS's)" node tests/theme_focus_model_test.mjs; fi
    if have node; then run "theme-child-model-test (sdk/themechildmodel.js: a render prop reaches a community theme's own component)" node tests/theme_child_model_test.mjs; fi
    if have node; then run "gpu-report-test (sdk/gpureport.js, Settings → Graphics cards' compatibility report)" node tests/gpu_report_test.mjs; fi
    if have node; then run "csd-lights-test (a style's lights over a libadwaita window's and the GTK 4 sheet agree)" node tests/csd_lights_test.mjs; fi
    if have node; then run "toolkit-pkgs-test (the toolkit audit's bindings and Qt theme in both images and the Recommends)" node tests/toolkit_pkgs_test.mjs; fi
    if have node; then run "iso-firmware-test (tools/iso/build.sh firmware list vs the Store map, #227)" node tests/iso_firmware_test.mjs; fi
    if have node; then run "vm-cli-test (apps/machines/model.js cliPlan, the machines command's session requests)" node tests/vm_cli_test.mjs; fi
    if have node; then run "vm-group-model-test (apps/machines/model.js groupPlan: a machine group's start and stop order, its link)" node tests/vm_group_model_test.mjs; fi
    if have node; then run "vm-storage-model-test (apps/machines/storagemodel.js: key steps, recovery key, disposable, Export)" node tests/vm_storage_model_test.mjs; fi
    if have node; then run "vm-usb-model-test (apps/machines/model.js: host USB devices' menu rows, rules, indicator, permissions)" node tests/vm_usb_model_test.mjs; fi
    if have node; then run "vm-group-ui-test (apps/machines/group.js and catalog.js: a group's one card, its menu, Start Fresh, its budget, the Whonix card)" node tests/vm_group_ui_test.mjs; fi
    if have node; then run "vm-profiles-test (apps/machines/profiles.js, systems.js: .lordprofile import, your systems, PNG logos, library chips)" node tests/vm_profiles_test.mjs; fi
    if have node; then run "photos-places-test (apps/photos/places.js)" node tests/photos_places_test.mjs; fi
    if have node; then run "photos-trash-test (apps/photos/trash.js)" node tests/photos_trash_test.mjs; fi
    if have node; then run "bt-power-model-test (sdk/btpowermodel.js)" node tests/bt_power_model_test.mjs; fi
    if have node; then run "archive-vol-test (sdk/archivevol.js)" node tests/archive_vol_test.mjs; fi
    if have node; then run "wayland-table-test (docs/wayland-protocols.json against server/src/wl's globals, generated table up to date)" node tests/wayland_table_test.mjs; else skip "wayland-table-test" "node"; fi
    if have node; then run "wayland-import-test (tools/wayland-app-import.mjs reads wayland.app's bundle as literals, never runs it)" node tests/wayland_import_test.mjs; else skip "wayland-import-test" "node"; fi
    if have node; then run "bt-audio-model-test (sdk/btaudiomodel.js)" node tests/bt_audio_model_test.mjs; fi
    if have node; then run "sound-card-model-test (sdk/soundcardmodel.js, #332)" node tests/sound_card_model_test.mjs; fi
    if have node; then run "sound-repair-test (sdk/soundrepair.js, #332)" node tests/sound_repair_test.mjs; fi
    if have node; then run "sound-pending-test (sdk/sound.js: a refused profile switch leaves nothing waiting)" node tests/sound_pending_test.mjs; fi
    if have node; then run "bt-list-model-test (sdk/btlistmodel.js)" node tests/bt_list_model_test.mjs; fi
    if have node; then run "kbinhibit-model-test (sdk/kbinhibitmodel.js)" node tests/kbinhibit_model_test.mjs; fi
    if have node; then run "grab-name-test (sdk/switchermodel.js grabNameWithSources, #529)" node tests/grab_name_test.mjs; fi
    if have node; then run "windowbuttons-test (sdk/windowbuttons.js)" node tests/windowbuttons_test.mjs; fi
    if have node; then run "moddrag-model-test (sdk/moddragmodel.js, sdk/windowbuttons.js size and tiling, #151, #219)" node tests/moddrag_model_test.mjs; fi
    if have node; then run "maximize-menu-model-test (sdk/maximizemenumodel.js: the tiling menu on the maximize button, 0.8.10)" node tests/maximize_menu_model_test.mjs; fi
    if have node; then run "themes-moved-test (sdk/themesmovedmodel.js: Celeste left LordOS in 0.8.9.6.3)" node tests/themes_moved_test.mjs; fi
    if have node && [ -d ../node_modules/esbuild ]; then run "theme-wallpaper-test (theme.json wallpaper.id: each theme's own default picture, sdk/wallpapers.js)" node tests/theme_wallpaper_test.mjs; else skip "theme-wallpaper-test" "node and the repository's node_modules (npm install)"; fi
    if have node; then run "login-model-test (sdk/loginmodel.js)" node tests/login_model_test.mjs; fi
    if have node; then run "pwext-match-test (assets/browser/passwords/match.js: which login belongs to which page)" node tests/pwext_match_test.mjs; fi
    if have node; then run "pwext-detect-test (assets/browser/passwords/detect.js over fixture pages; permissions, forbidden calls, texts)" node tests/pwext_detect_test.mjs; fi
    if have node; then run "pwext-background-test (assets/browser/passwords/background.js against a stand-in for LordOS)" node tests/pwext_background_test.mjs; fi
    if have node; then run "pwext-approval-test (an approval covers only what was on the screen, over random events)" node tests/pwext_approval_test.mjs; fi
    if have node; then run "diskplaces-test (sdk/diskplaces.js, #122)" node tests/diskplaces_test.mjs; fi
    if have node; then run "diskicon-test (sdk/diskicon.js and the desktop's place icons, #410)" node tests/diskicon_test.mjs; fi
    if have node; then run "disks-resize-test (apps/disks/resizemodel.js: free space in place, sizes, the pending list, the dry run's lines, the report; 0.8.10)" node tests/disks_resize_test.mjs; fi
    if have node; then run "jsx-undeclared-test (every JSX component is declared, #174)" node tests/jsx_undeclared_test.mjs; fi
    if have node; then run "greeter-inbox-test (themes/greeter/inbox.js, #172)" node tests/greeter_inbox_test.mjs; fi
    if have node; then run "greeter-language-test (themes/greeter/language.js: the login screen follows the computer's language, #341)" node tests/greeter_language_test.mjs; fi
    if have node; then run "greeter-popup-test (themes/greeter/popup.js: the language list fits the display and scrolls, #337)" node tests/greeter_popup_test.mjs; fi
    if have node; then run "lang-picker-test (sdk/langpickermodel.js: the language lists' search by native, English and local name or code; keys; 0.8.10)" node tests/lang_picker_test.mjs; fi
    # Settings → Flatpak with 200 000 files to measure: never on the main thread (the 2 s freeze of 2026-11-23)
    sh tests/settings_nofreeze.sh >"$T/out" 2>&1
    case $? in
        0) ok "settings-nofreeze (tests/settings_nofreeze.sh, headless lord-server: Settings → Flatpak)" ;;
        77) skip "settings-nofreeze" "build/lord-server, node and the default theme (make, npm run build)" ;;
        *) bad "settings-nofreeze (tests/settings_nofreeze.sh, headless lord-server: Settings → Flatpak)" ;;
    esac
    # Files → Get Info on a folder of 100 000 files: its size never on the main thread (2026-11-23)
    sh tests/files_info_nofreeze.sh >"$T/out" 2>&1
    case $? in
        0) ok "files-info-nofreeze (tests/files_info_nofreeze.sh, headless lord-server: Files → Get Info)" ;;
        77) skip "files-info-nofreeze" "build/lord-server, node and the default theme (make, npm run build)" ;;
        *) bad "files-info-nofreeze (tests/files_info_nofreeze.sh, headless lord-server: Files → Get Info)" ;;
    esac
    # the end of a session: exit 0, saved clean, and the JavaScript heap not freed object by object (#500)
    sh tests/exit_speed.sh >"$T/out" 2>&1
    case $? in
        0) ok "exit-speed (tests/exit_speed.sh, headless lord-server: SIGTERM, #500)" ;;
        77) skip "exit-speed" "build/lord-server and the default theme (make, npm run build)" ;;
        *) bad "exit-speed (tests/exit_speed.sh, headless lord-server: SIGTERM, #500)" ;;
    esac
    # a popup opened again on the same wl_surface, as GTK 4's popovers, against a headless lord-server (#159)
    sh tests/popup_headless.sh >"$T/out" 2>&1
    case $? in
        0) ok "popup-reopen (tests/popup_client.c, headless lord-server, #159)" ;;
        77) skip "popup-reopen" "build/lord-server and the default theme (make, npm run build)" ;;
        *) bad "popup-reopen (tests/popup_client.c, headless lord-server, #159)" ;;
    esac
    # the keyboard back at once after a window closes, a menu opened then kept, a late older copy dropped (toolkit audit)
    sh tests/popup_headless.sh focusback-client >"$T/out" 2>&1
    case $? in
        0) ok "focus-back (tests/focusback_client.c, headless lord-server: keyboard, menu, clipboard)" ;;
        77) skip "focus-back" "build/lord-server and the default theme (make, npm run build)" ;;
        *) bad "focus-back (tests/focusback_client.c, headless lord-server: keyboard, menu, clipboard)" ;;
    esac
    # Android's Settings → Connected devices opens LordOS's Bluetooth page, only after a click there (src/droid/droidlink.h)
    sh tests/droidlink_headless.sh >"$T/out" 2>&1
    case $? in
        0) ok "droidlink (src/droid/droidlink.h, headless lord-server)" ;;
        77) skip "droidlink" "build/lord-server-test and the default theme (make, npm run build)" ;;
        *) bad "droidlink (src/droid/droidlink.h, headless lord-server)"; cat "$T/out" ;;
    esac
    # files Android apps share with LordOS: told once by name with Show in Files, never the old ones or temporaries
    sh tests/android_received_headless.sh >"$T/out" 2>&1
    case $? in
        0) ok "android-received (sdk/androidreceived.js, headless lord-server)" ;;
        77) skip "android-received" "build/lord-server and the default theme (make, npm run build)" ;;
        *) bad "android-received (sdk/androidreceived.js, headless lord-server)"; cat "$T/out" ;;
    esac
    # (#219) Move and resize with: Off (the default) takes no press; ❖ + drag moves and resizes a Wayland and an X11 window
    sh tests/moddrag_headless.sh >"$T/out" 2>&1
    case $? in
        0) ok "moddrag (tests/moddrag_client.c, moddrag_x11.c, headless lord-server-test: off, move, resize, lock, shortcuts)" ;;
        77) skip "moddrag" "build/lord-server-test and the default theme (make, npm run build)" ;;
        *) bad "moddrag (tests/moddrag_client.c, moddrag_x11.c, headless lord-server-test)"; cat "$T/out" ;;
    esac
    # (0.8.10) a window's input region smaller than its box (Waydroid's display-sized windows, shaped clients): the UI's hit
    # test lets a click outside the region through to the window under it, inside it stays the window's
    sh tests/hitregion_headless.sh >"$T/out" 2>&1
    case $? in
        0) ok "hitregion (tests/hitregion_client.c, headless lord-server-test: input region, subsurface, window below; own and theme frame)" ;;
        77) skip "hitregion" "build/lord-server-test, build/hitregion-client and the default theme (make, npm run build)" ;;
        *) bad "hitregion (tests/hitregion_client.c, headless lord-server-test)"; cat "$T/out" ;;
    esac
    # a client that goes on committing while lord-server is stopped for 2 s, four times, and reads its answers late: it
    # stays connected (libwayland's 4096-byte buffer per client closed it); one that never reads is closed at our limit
    sh tests/wlstall_headless.sh >"$T/out" 2>&1
    case $? in
        0) sh tests/wlstall_headless.sh flood >"$T/out" 2>&1
           case $? in
               0) ok "wlstall (tests/wlstall_client.c, headless lord-server stopped for 2 s four times: 8 busy windows stay connected; a client that sends and never reads is closed at the limit)" ;;
               77) skip "wlstall" "build/lord-server, build/wlstall-client and the default theme (make, npm run build)" ;;
               *) bad "wlstall flood (tests/wlstall_client.c, headless lord-server)"; cat "$T/out" ;;
           esac ;;
        77) skip "wlstall" "build/lord-server, build/wlstall-client and the default theme (make, npm run build)" ;;
        *) bad "wlstall (tests/wlstall_client.c, headless lord-server)"; cat "$T/out" ;;
    esac
    # Android's composer across desktop style switches (QA N-9): 8 windows commit with frame callbacks and presentation
    # feedback and read nothing for 6 s from each switch on; their frame answers wait until the client reads
    # (back-pressure, src/wl/wl.c) instead of filling lord-server's buffer for it, which closed the client; and one that
    # never reads, with only those answers waiting, is still closed at the limit (FRAME_HOLD_MAX)
    sh tests/wlburst_headless.sh >"$T/out" 2>&1
    case $? in
        0) sh tests/wlburst_headless.sh hold >"$T/out" 2>&1
           case $? in
               0) ok "wlburst (tests/wlburst_client.c, headless lord-server-test: Flow -> Classic -> Flow under 8 windows that commit and read late stay connected; a client that never reads is closed at the limit)" ;;
               77) skip "wlburst" "build/lord-server-test, build/wlburst-client and the default and classic themes (make, npm run build)" ;;
               *) bad "wlburst hold (tests/wlburst_client.c, headless lord-server-test)"; cat "$T/out" ;;
           esac ;;
        77) skip "wlburst" "build/lord-server-test, build/wlburst-client and the default and classic themes (make, npm run build)" ;;
        *) bad "wlburst (tests/wlburst_client.c, headless lord-server-test)"; cat "$T/out" ;;
    esac
    # one client can't take lord-server's open files: files no request takes, dmabuf planes, keymaps, format tables and
    # selections never read; every time a second client opens a window, and a client that is not flooding stays
    sh tests/wlfds_headless.sh >"$T/out" 2>&1
    case $? in
        0) ok "wlfds (tests/wlfds_client.c, headless lord-server with 4096 open files allowed: eight floods of files, a window opens after each)" ;;
        77) skip "wlfds" "build/lord-server, build/wlfds-client, the default theme (make, npm run build) and a limit of open files that can be lowered" ;;
        *) bad "wlfds (tests/wlfds_client.c, headless lord-server)"; cat "$T/out" ;;
    esac
    # (0.8.10) a Linux window full screen on one of three displays: a click into a window on another display takes the keys
    sh tests/fskbd_headless.sh >"$T/out" 2>&1
    case $? in
        0) ok "fskbd (tests/fskbd_client.c, headless lord-server-test with three displays: full screen and the keyboard)" ;;
        77) skip "fskbd" "build/lord-server-test, build/fskbd-client and the default theme (make, npm run build)" ;;
        *) bad "fskbd (tests/fskbd_client.c, headless lord-server-test with three displays)"; cat "$T/out" ;;
    esac
    # (#484) an arrow held down in a Linux window repeats to the end, and a maximized window ends above the Dock
    sh tests/keyhold_headless.sh >"$T/out" 2>&1
    case $? in
        0) ok "keyhold (tests/keyhold_client.c, headless lord-server-test: an arrow held down as a browser lives it)" ;;
        77) skip "keyhold" "build/lord-server-test, build/keyhold-client and the default theme (make, npm run build)" ;;
        *) bad "keyhold (tests/keyhold_client.c, headless lord-server-test)"; cat "$T/out" ;;
    esac
    # (E-1) the emoji panel over an isolated app's window holds the keys: the app gets nothing typed into the panel
    sh tests/emojikbd_headless.sh >"$T/out" 2>&1
    case $? in
        0) ok "emojikbd (tests/emojikbd_client.c, headless lord-server-test: the emoji and clipboard panels over an isolated app take the keys, and their pick lands as Ctrl+V)" ;;
        77) skip "emojikbd" "build/lord-server-test, build/emojikbd-client and the default theme (make, npm run build)" ;;
        *) bad "emojikbd (tests/emojikbd_client.c, headless lord-server-test)"; cat "$T/out" ;;
    esac
    # Machines: lord.vm.list's cache and lord-server's events for the shell over a throwaway library (no machine runs)
    sh tests/vm_list_headless.sh >"$T/out" 2>&1
    case $? in
        0) ok "vm-list-cache (tests/vm_list_headless.sh: cached under 1 ms or as fast as its parse, a change seen, state events for a start and a lord-vm gone)" ;;
        77) skip "vm-list-cache" "build/lord-server and OVMF (make, ovmf)" ;;
        *) bad "vm-list-cache (tests/vm_list_headless.sh)"; cat "$T/out" ;;
    esac
    # the maintainer's rule (2026-11-26): an idle desktop with machines and none running makes no lord.vm call
    sh tests/vm_idle_headless.sh >"$T/out" 2>&1
    case $? in
        0) ok "vm-idle (tests/vm_idle_headless.sh: Lord Flow idle with 14 machines, none running: no lord.vm call, no stall line)" ;;
        77) skip "vm-idle" "build/lord-server and the default theme (make, npm run build)" ;;
        *) bad "vm-idle (tests/vm_idle_headless.sh)"; cat "$T/out" ;;
    esac
    # (#232) a fullscreen window's desync subsurface (Firefox's page) repaints its own box, checked against a full repaint
    sh tests/fsub_headless.sh >"$T/out" 2>&1
    case $? in
        0) ok "fsub (tests/fsub_client.c, headless lord-server-test: a fullscreen window's subsurface repaints its box, #232)" ;;
        77) skip "fsub" "build/lord-server-test, build/fsub-client and the default theme (make, npm run build)" ;;
        *) bad "fsub (tests/fsub_client.c, headless lord-server-test, #232)"; cat "$T/out" ;;
    esac
    # (#398) a GPU app's buffers (Chromium's ABGR8888, the driver's layout) on the CPU path: read back and released, not
    # refused ("could not import") nor held unshown
    sh tests/gpudmabuf_headless.sh >"$T/out" 2>&1
    case $? in
        0) ok "gpudmabuf (tests/gpudmabuf_client.c, headless lord-server-test on the CPU path: GBM ABGR8888 buffers shown and released, #398)" ;;
        77) skip "gpudmabuf" "a render node with GBM, build/lord-server-test and the default theme (make, npm run build)"; tail -2 "$T/out" ;;
        *) bad "gpudmabuf (tests/gpudmabuf_client.c, headless lord-server-test, #398)"; cat "$T/out" ;;
    esac
    # (#209) an X11 app's menus: an override-redirect and a POPUP_MENU window shown where X put them, clicked, hidden
    sh tests/xpopup_headless.sh >"$T/out" 2>&1
    case $? in
        0) ok "xpopup (tests/xpopup_x11.c, headless lord-server-test + Xwayland: X11 menus shown, clicked, hidden, #209)" ;;
        77) skip "xpopup" "build/lord-server-test, build/xpopup-x11 (libxcb1-dev), Xwayland and the default theme (make, npm run build)" ;;
        *) bad "xpopup (tests/xpopup_x11.c, headless lord-server-test + Xwayland, #209)"; cat "$T/out" ;;
    esac
    # a Whonix group's members (docs/VIRTUALIZATION.md 19.5): each one's QEMU and passt arguments against Whonix's own
    # libvirt XML of the pinned release; started paused from two empty disks, nothing boots
    bash tests/vm_whonix_xml_test.sh >"$T/out" 2>&1
    case $? in
        0) ok "vm-whonix-xml (tests/vm_whonix_xml_test.sh: the members' QEMU arguments against Whonix's XML)" ;;
        77) skip "vm-whonix-xml" "KVM, QEMU, qemu-img, passt, unshare and python3" ;;
        *) bad "vm-whonix-xml (tests/vm_whonix_xml_test.sh)"; cat "$T/out" ;;
    esac
    # Machines' settings → QEMU arguments as a table (docs/VIRTUALIZATION.md 12): a throwaway machine per row, started
    # paused (nothing boots), its logged command line checked for what each setting adds and must not
    python3 -I tests/vm_qemu_args_test.py >"$T/out" 2>&1
    case $? in
        0) ok "vm-qemu-args (tests/vm_qemu_args_test.py: $(grep -c '^ok:' "$T/out") rows of settings against QEMU's arguments)" ;;
        77) skip "vm-qemu-args" "KVM, QEMU, qemu-img, passt, unshare, python3 and the tree outside the home folder" ;;
        *) bad "vm-qemu-args (tests/vm_qemu_args_test.py)"; cat "$T/out" ;;
    esac
    # protected windows (docs/PRIVACY.md): drawn on the display, the protected fill in a screenshot, the remote desktop's
    # and recording's frame, the Screenshot portal's still and a window shared alone; the other window captured as shown
    sh tests/protected_headless.sh >"$T/out" 2>&1
    case $? in
        0) ok "protected-windows (tests/protected_headless.sh, headless lord-server-test: output, screenshot, mirror, portal, window share)" ;;
        77) skip "protected-windows" "build/lord-server-test, python3 and node with esbuild (make, npm install)" ;;
        *) bad "protected-windows (tests/protected_headless.sh, headless lord-server-test)"; cat "$T/out" ;;
    esac
    # lordos-testbench --globals: every global of LordOS's protocol table offered at its version (an ordinary client with
    # the fake headset plugged in, and the Xwayland-like connection for xwayland_shell_v1)
    sh tests/testbench_globals_headless.sh >"$T/out" 2>&1
    case $? in
        0) ok "testbench-globals (tests/testbench_globals_headless.sh, headless lord-server-test: $(sed -n 's/^together: //p' "$T/out"))" ;;
        77) skip "testbench-globals" "build/lord-server-test, build/lordos-testbench, the default theme and python3" ;;
        *) bad "testbench-globals (tests/testbench_globals_headless.sh, headless lord-server-test)" ;;
    esac
    # (ws170 QA BUG-24) the test bench's clipboard and primary-selection checks while another client holds both selections
    sh tests/testbench_selection_headless.sh >"$T/out" 2>&1
    case $? in
        0) ok "testbench-selection (tests/testbench_selection_headless.sh: its own text back with another client's selection there)" ;;
        77) skip "testbench-selection" "build/lord-server-test, build/lordos-testbench, the default theme and python3" ;;
        *) bad "testbench-selection (tests/testbench_selection_headless.sh)"; cat "$T/out" ;;
    esac
    # Workspaces: a window launched from a display's bar lands on that display, in that activity and its slot, even
    # after a profile picker and with another activity in view; a dialog told its parent late goes over it; the bar
    # marks a minimized window (themes/workspaces/model/launches.js; left to right and right to left)
    for lp in en ar; do
        mkdir -p -m 700 "$T/launchplace"; LAUNCHPLACE_LANG=$lp LAUNCHPLACE_DIR="$T/launchplace" sh tests/launchplace_headless.sh >"$T/out" 2>&1
        case $? in
            0) ok "launch-placement-$lp (tests/launchplace_headless.sh, headless lord-server-test, a fake Chrome with a profile picker)" ;;
            77) skip "launch-placement-$lp" "build/lord-server-test, build/launchplace-client, python3 with PIL and node with esbuild" ;;
            *) bad "launch-placement-$lp (tests/launchplace_headless.sh)"; cat "$T/out" ;;
        esac
    done
    # Android on the graphics card (src/wl/droidbuf.h, docs/ANDROID-GPU.md)
    sh tests/droidbuf_headless.sh >"$T/out" 2>&1
    case $? in
        0) ok "droidbuf (tests/droidbuf_headless.sh: an Android layer that can't be shown never ends its composer's connection)" ;;
        77) skip "droidbuf" "build/lord-server-test, build/droidbuf-client and the default theme (make, npm run build)" ;;
        *) bad "droidbuf (tests/droidbuf_headless.sh)"; cat "$T/out" ;;
    esac
    # the clipboard rule for Android (src/wl/wl.c X29, docs/ANDROID.md): a set_selection from a lordos.android client is
    # taken only while its window has the keyboard; an ordinary client's is taken without focus
    sh tests/droidclip_headless.sh >"$T/out" 2>&1
    case $? in
        0) ok "droid-clipboard (tests/droidclip_headless.sh: an Android selection needs the keyboard, an ordinary one does not)" ;;
        77) skip "droid-clipboard" "build/lord-server-test, build/droidclip-client and the default theme (make, npm run build)" ;;
        *) bad "droid-clipboard (tests/droidclip_headless.sh)"; cat "$T/out" ;;
    esac
    # a new window's place and size (an Android app's own size, unless the person placed it; ordinary Linux apps as
    # before) and its configure at once with nothing painted (sdk/windowmemory.js, wl.c wl_sync_sizes)
    sh tests/droidplace_headless.sh >"$T/out" 2>&1
    case $? in
        0) ok "droid-placement (tests/droidplace_headless.sh, headless lord-server-test nobody watches, a fake Android app window)" ;;
        77) skip "droid-placement" "build/lord-server-test, build/droidplace-client, python3 and node with esbuild" ;;
        *) bad "droid-placement (tests/droidplace_headless.sh)"; cat "$T/out" ;;
    esac
    # which app drew each layer of an Android window, from the composer to what an agent's input is judged by
    sh tests/droidlayers_headless.sh >"$T/out" 2>&1
    case $? in
        0) ok "droid-layers (tests/droidlayers_headless.sh, headless lord-server-test, a stand-in for Android's composer)" ;;
        77) skip "droid-layers" "build/lord-server-test, build/droidlayers-client and the default theme" ;;
        *) bad "droid-layers (tests/droidlayers_headless.sh)"; cat "$T/out" ;;
    esac
    # Android's composer as LordOS sees it (QA Round 10): after a theme switch Settings keeps the front and the keyboard
    # over Android windows that ask to be raised when they get the keyboard (TS-1), and the first clicks on a window that
    # just opened reach it (CI-1)
    sh tests/droidact_headless.sh >"$T/out" 2>&1
    case $? in
        0) ok "droid-activation (tests/droidact_headless.sh, headless lord-server-test: Flow -> Classic under four raising Android-like windows; first clicks on a new one)" ;;
        77) skip "droid-activation" "build/lord-server-test, build/droidact-client, the default theme and node with esbuild" ;;
        *) bad "droid-activation (tests/droidact_headless.sh)"; cat "$T/out" ;;
    esac
    # launching an app that already runs (a browser's single instance) shows its window, even on a desktop not in view,
    # and a copy running with no window shows a new one (the 2026-11-23 Google Chrome case)
    sh tests/handoff_headless.sh >"$T/out" 2>&1
    case $? in
        0) ok "handoff (tests/handoff_client.c, headless lord-server: relaunch of a running app, Flow and Workspaces)" ;;
        77) skip "handoff" "build/lord-server, build/handoff-client and the default theme (make, npm run build)" ;;
        *) bad "handoff (tests/handoff_client.c, headless lord-server: relaunch of a running app)"; cat "$T/out" ;;
    esac
    # surfaces made children of themselves or of their descendants: refused, lord-server goes on
    sh tests/popup_headless.sh cycle-client >"$T/out" 2>&1
    case $? in
        0) ok "surface-cycles (tests/cycle_client.c, headless lord-server)" ;;
        77) skip "surface-cycles" "build/lord-server and the default theme (make, npm run build)" ;;
        *) bad "surface-cycles (tests/cycle_client.c, headless lord-server)"; cat "$T/out" ;;
    esac
    # hostile clients: random misuse of the requests whose misuse is a protocol error; lord-server answers every one,
    # a well-behaved window beside them is never disconnected and still gets its frames
    sh tests/popup_headless.sh wlfuzz-client >"$T/out" 2>&1
    case $? in
        0) ok "wayland-fuzz (tests/wlfuzz_client.c, headless lord-server)" ;;
        77) skip "wayland-fuzz" "build/lord-server and the default theme (make, npm run build)" ;;
        *) bad "wayland-fuzz (tests/wlfuzz_client.c, headless lord-server)"; cat "$T/out" ;;
    esac
    # a theme switch where the new theme and the running one both fail: the recovery screen, never no JS at all; and
    # one after a package update under the session: the running theme comes back, a changed unsigned manifest is never taken
    sh tests/theme_switch_headless.sh >"$T/out" 2>&1
    case $? in
        0) ok "theme-switch-fails (tests/theme_switch_headless.sh, headless lord-server)" ;;
        77) skip "theme-switch-fails" "build/lord-server (make)" ;;
        *) bad "theme-switch-fails (tests/theme_switch_headless.sh, headless lord-server)"; cat "$T/out" ;;
    esac
    # what starts with the session (Open at Login, the machines) starts once: not at a theme switch, a language change or
    # after a crash, again after a log out (QA 0.8.10.3 R3)
    TMPDIR=$T sh tests/loginonce_headless.sh >"$T/out" 2>&1
    case $? in
        0) ok "loginonce-headless (tests/loginonce_headless.sh, headless lord-server)" ;;
        77) skip "loginonce-headless" "build/lord-server (make), node with esbuild (npm install)" ;;
        *) bad "loginonce-headless (tests/loginonce_headless.sh, headless lord-server)"; cat "$T/out" ;;
    esac
    # a task the watchdog stopped in a timer, a render, a commit's mutations, a layout and a passive effect: the shell
    # draws on (2026-12-06, the clock frozen after a memory stall)
    sh tests/watchdog_repaint_headless.sh >"$T/out" 2>&1
    case $? in
        0) ok "watchdog-repaint (tests/watchdog_repaint_headless.sh, headless lord-server-test)" ;;
        77) skip "watchdog-repaint" "build/lord-server-test, python3 and node with esbuild (make build/lord-server-test, npm install)" ;;
        *) bad "watchdog-repaint (tests/watchdog_repaint_headless.sh, headless lord-server-test)"; cat "$T/out" ;;
    esac
    # (0.8.9.6.3) lordos-themes installed, missing, refused, not installed, built for another lordos: Flow always starts
    sh tests/themes_split_headless.sh >"$T/out" 2>&1
    case $? in
        0) ok "themes-split (tests/themes_split_headless.sh, headless lord-server, the lordos-themes package)" ;;
        77) skip "themes-split" "build/lord-server (make)" ;;
        *) bad "themes-split (tests/themes_split_headless.sh, headless lord-server)"; cat "$T/out" ;;
    esac
    run "apt-index-test (tools/release/apt-index.py: nothing in an architecture's index that it can't install, #674)" sh tests/apt_index_test.sh
    # (0.8.9.6.3) lordos and lordos-themes built from this tree: no file in both, the control fields, dpkg's upgrade
    sh tests/mkdeb_themes_test.sh >"$T/out" 2>&1
    case $? in
        0) ok "mkdeb-themes (tests/mkdeb_themes_test.sh: lordos and lordos-themes, no overlap, dpkg upgrade)" ;;
        77) skip "mkdeb-themes" "dpkg-deb, build/lord-server and npm run build" ;;
        *) bad "mkdeb-themes (tests/mkdeb_themes_test.sh)"; cat "$T/out" ;;
    esac
    # (0.8.9.6.3) the optional apps' packages, lordos-machines and lordos-databases, built from this tree with lordos: no file
    # in two packages, the control fields, dpkg's upgrade from a lordos that had them, --check-code, the maintainer scripts
    sh tests/mkdeb_optional_test.sh >"$T/out" 2>&1
    case $? in
        0) ok "mkdeb-optional (tests/mkdeb_optional_test.sh: lordos, lordos-machines, lordos-databases, no overlap, dpkg upgrade)" ;;
        77) skip "mkdeb-optional" "dpkg-deb, build/lord-server, the Machines helpers and npm run build" ;;
        *) bad "mkdeb-optional (tests/mkdeb_optional_test.sh)"; cat "$T/out" ;;
    esac
    # a quiet desktop stays quiet in every desktop and after five switches: a window's spinning title draws only that
    # window, never every window, widget, bar and Dock icon (BUG-9 of the 0.8.9.6.2 QA)
    sh tests/idle_rerender_headless.sh >"$T/out" 2>&1
    case $? in
        0) ok "idle-rerender (tests/idle_rerender_headless.sh, headless lord-server, five desktops)" ;;
        77) skip "idle-rerender" "build/lord-server, node and esbuild (make, npm install)" ;;
        *) bad "idle-rerender (tests/idle_rerender_headless.sh, headless lord-server, five desktops)"; cat "$T/out" ;;
    esac
    # a text React takes out by itself goes from lord-server too: its live node count stays the same over 500 cycles
    sh tests/text_node_leak_headless.sh >"$T/out" 2>&1
    case $? in
        0) ok "text-node-leak (tests/text_node_leak_headless.sh, headless lord-server, lord.stats().nodes over 500 text cycles and 100 cut transitions)" ;;
        77) skip "text-node-leak" "build/lord-server, node and esbuild (make, npm install)" ;;
        *) bad "text-node-leak (tests/text_node_leak_headless.sh, headless lord-server)"; cat "$T/out" ;;
    esac
    # explicit sync's kernel side (src/wl/syncobj.c) on this machine's render node
    ./build/syncobj-kernel-test >"$T/out" 2>&1
    case $? in
        0) ok "syncobj-kernel-test (src/wl/syncobj.c: import, eventfd, release at once and with a dmabuf's fences)" ;;
        77) skip "syncobj-kernel-test" "a render node with timeline syncobjs and SYNCOBJ_EVENTFD (Linux 6.6)" ;;
        *) bad "syncobj-kernel-test (src/wl/syncobj.c)" ;;
    esac
    # explicit sync (linux-drm-syncobj-v1): timelines and udmabufs through the kernel, against a headless lord-server
    sh tests/syncobj_headless.sh >"$T/out" 2>&1
    case $? in
        0) ok "syncobj (tests/syncobj_client.c, headless lord-server: wait, order, freeze, limit, fair, errors)" ;;
        77) skip "syncobj" "a render node with timeline syncobjs, /dev/udmabuf (group kvm), build/lord-server and the default theme" ;;
        *) bad "syncobj (tests/syncobj_client.c, headless lord-server: wait, order, freeze, limit, fair, errors)" ;;
    esac
    # frames, titles and damage of a Linux window, against a headless lord-server (docs/WAYLAND.md)
    sh tests/wlperf_headless.sh >"$T/out" 2>&1
    case $? in
        0) ok "wlperf (tests/wlperf_client.c, headless lord-server: titles, frames, protocols, transform, fixes, subsurface, damage)" ;;
        77) skip "wlperf" "build/lord-server and the default theme (make, npm run build)" ;;
        *) bad "wlperf (tests/wlperf_client.c, headless lord-server: titles, frames, protocols, transform, fixes, subsurface, damage)" ;;
    esac
    # color-management-v1 and color-representation-v1, against a headless lord-server (docs/WAYLAND.md, "Colour management")
    sh tests/color_headless.sh >"$T/out" 2>&1
    case $? in
        0) ok "color (tests/color_client.c, headless lord-server: what is advertised, errors, linear light on screen)" ;;
        77) skip "color" "build/lord-server, build/color-client and the default theme (make, npm run build)" ;;
        *) bad "color (tests/color_client.c, headless lord-server: what is advertised, errors, linear light on screen)" ;;
    esac
    # fifo-v1, commit-timing-v1, tearing-control-v1, content-type-v1 against a headless lord-server, vkcube's FIFO if
    # installed (docs/WAYLAND.md, "Frame timing")
    sh tests/wltiming_headless.sh >"$T/out" 2>&1
    case $? in
        0) ok "wltiming (tests/wltiming_client.c, headless lord-server: fifo, commit timing and a blocked loop found late, errors, vkcube)$(sed -n 's/^skipped: this computer has no/; a control skipped: this computer has no/p' "$T/out" | head -1)" ;;
        77) skip "wltiming" "build/lord-server and the default theme (make, npm run build)" ;;
        *) bad "wltiming (tests/wltiming_client.c, headless lord-server: fifo, commit timing, errors, vkcube)" ;;
    esac
    # the shell extras: tab tear-off errors, window tags, the bell, blur behind windows, session management, against a
    # headless lord-server (tests/shellx_headless.sh; the pointer-driven tear-off with SHELLX_DRAG=1, as root)
    if have node; then run "shellx-model-test (sdk/shellxmodel.js)" node tests/shellx_model_test.mjs; fi
    sh tests/shellx_headless.sh >"$T/out" 2>&1
    case $? in
        0) ok "shellx (tests/shellx_client.c, headless lord-server: globals, tag, bell, blur, session)" ;;
        77) skip "shellx" "build/lord-server, build/shellx-client and the default theme (make, npm run build)" ;;
        *) bad "shellx (tests/shellx_client.c, headless lord-server: globals, tag, bell, blur, session)" ;;
    esac
    # a session starts with the desktop its own home chose, never the one of the account running the tests
    sh tests/theme_home_headless.sh >"$T/out" 2>&1
    case $? in
        0) ok "theme-home (tests/theme_home_headless.sh, headless lord-server: the desktop of its own home)" ;;
        77) skip "theme-home" "build/lord-server and the themes' bundles (make, npm run build)" ;;
        *) bad "theme-home (tests/theme_home_headless.sh, headless lord-server: the desktop of its own home)" ;;
    esac
    # apps mode's guest side: lord-server's window endpoint, directly and through lordos-guest (tests/guestwin_client.c)
    sh tests/guestwin_headless.sh >"$T/out" 2>&1
    case $? in
        0) ok "guestwin (tests/guestwin_client.c, headless lord-server and lordos-guest, apps mode)" ;;
        77) skip "guestwin" "build/lord-server, build/lordos-guest and the default theme (make, npm run build)" ;;
        *) bad "guestwin (tests/guestwin_client.c, headless lord-server and lordos-guest, apps mode)" ;;
    esac
    # the machines command's session channel: start, open and poweroff of a throwaway machine through a headless
    # lord-server's Machines app, and the requests the channel refuses (tests/machinescli_headless.sh)
    sh tests/machinescli_headless.sh >"$T/out" 2>&1
    case $? in
        0) ok "machines-cli (tests/machinescli_headless.sh, headless lord-server, a throwaway machine)" ;;
        77) skip "machines-cli" "build/lord-server, build/machines, build/lord-vm, KVM, QEMU and the default theme (make, npm run build)" ;;
        *) bad "machines-cli (tests/machinescli_headless.sh, headless lord-server, a throwaway machine)" ;;
    esac
    # a machine group (Whonix) through a headless lord-server: start order, the link, Tor only through the gateway, no
    # network with the gateway off, relinked after its restart (tests/vm_group_link.sh; its disks are WHONIX_GW and
    # WHONIX_WS, docs/VIRTUALIZATION.md 19.0, and several minutes)
    bash tests/vm_group_link.sh >"$T/out" 2>&1
    case $? in
        0) ok "vm-group-link (tests/vm_group_link.sh, headless lord-server, a Whonix group)" ;;
        77) skip "vm-group-link" "WHONIX_GW and WHONIX_WS (Whonix's disks with a serial shell), KVM, QEMU, unshare and the default theme" ;;
        *) bad "vm-group-link (tests/vm_group_link.sh, headless lord-server, a Whonix group)"; tail -20 "$T/out" ;;
    esac
    # machines shell and console against a stand-in lord-vm (tests/machines_shell_test.sh)
    bash tests/machines_shell_test.sh >"$T/out" 2>&1
    case $? in
        0) ok "machines-shell (tests/machines_shell_test.sh, machines shell and console against a stand-in lord-vm)" ;;
        77) skip "machines-shell" "build/machines, cc and python3" ;;
        *) bad "machines-shell (tests/machines_shell_test.sh, machines shell and console against a stand-in lord-vm)"; tail -20 "$T/out" ;;
    esac
    # machines exec, cp, logs and mcp against a real running Linux machine with automation on (tests/vm_exec_e2e.sh;
    # VM_EXEC_NAME and VM_EXEC_USER, in a private HOME and namespaces)
    bash tests/vm_exec_e2e.sh >"$T/out" 2>&1
    case $? in
        0) ok "vm-exec-e2e (tests/vm_exec_e2e.sh, machines exec, cp, logs and mcp in a real guest)" ;;
        77) skip "vm-exec-e2e" "VM_EXEC_NAME and VM_EXEC_USER (a running Linux machine with automation on), build/machines and python3" ;;
        *) bad "vm-exec-e2e (tests/vm_exec_e2e.sh, machines exec, cp, logs and mcp in a real guest)"; tail -20 "$T/out" ;;
    esac
    # a machine group's Delete, Rename and Repair, and a base made again from the verified archive, on throwaway groups
    # made from a fixture archive (tests/vm_group_manage.sh; docs/VIRTUALIZATION.md 19.7-19.9)
    bash tests/vm_group_manage.sh >"$T/out" 2>&1
    case $? in
        0) ok "vm-group-manage (tests/vm_group_manage.sh, lord-vm --group-delete/rename/repair/fresh on throwaway groups)" ;;
        77) skip "vm-group-manage" "build/lord-vm-testpaths, build/lord-vmunpack, build/machines, qemu-img, qemu-io, xz, tar, python3 and /dev/kvm" ;;
        *) bad "vm-group-manage (tests/vm_group_manage.sh, lord-vm --group-delete/rename/repair/fresh on throwaway groups)"; tail -20 "$T/out" ;;
    esac
    # the same through Machines' own calls in a headless lord-server, in its own namespaces (lord.vm.groups,
    # groupRenamePlan, groupRename, groupRepair, groupDelete; tests/machines_group_manage_headless.sh)
    bash tests/machines_group_manage_headless.sh >"$T/out" 2>&1
    case $? in
        0) ok "machines-group-manage (tests/machines_group_manage_headless.sh, headless lord-server, throwaway groups)" ;;
        77) skip "machines-group-manage" "build/lord-server, lord-vm, lord-vm-testpaths, lord-vmunpack, the default theme, /dev/kvm, unshare and an installed catalog and image store to mount over" ;;
        *) bad "machines-group-manage (tests/machines_group_manage_headless.sh, headless lord-server, throwaway groups)"; tail -20 "$T/out" ;;
    esac
    # Machines' storage under real QEMU/KVM (tests/vm_storage_test.sh): encrypted machines, both disposable sessions,
    # snapshot, clone, Export (.lordvm and OVA), the import of an export (tampered and hostile), raw disks
    bash tests/vm_storage_test.sh >"$T/out" 2>&1
    case $? in
        0) ok "vm-storage (tests/vm_storage_test.sh, encryption, disposable sessions, Export, raw disks)" ;;
        77) skip "vm-storage" "build/lord-vm, KVM, QEMU (qemu-img, qemu-io), swtpm, OVMF and python3" ;;
        *) bad "vm-storage (tests/vm_storage_test.sh, encryption, disposable sessions, Export, raw disks)"; tail -20 "$T/out" ;;
    esac
    # snapshots' kept settings (put back, a disk added refused, a running machine's hardware) and Reclaim space's
    # compression (tests/vm_snap_store_test.sh), real lord-vm, qemu-img and QEMU/KVM
    bash tests/vm_snap_store_test.sh >"$T/out" 2>&1
    case $? in
        0) ok "vm-snap-store (tests/vm_snap_store_test.sh, snapshots' settings, compression)" ;;
        77) skip "vm-snap-store" "build/lord-vm, KVM, QEMU (qemu-img, qemu-io), OVMF and python3" ;;
        *) bad "vm-snap-store (tests/vm_snap_store_test.sh, snapshots' settings, compression)"; tail -20 "$T/out" ;;
    esac
    # lordos-guest's clipboard tool (xclip, wl-clipboard, none: the hello says "noclip"), stub tools and a socket port
    sh tests/guest_clip_test.sh >"$T/out" 2>&1
    case $? in
        0) ok "guest-clip (tests/guest_clip_test.sh, lordos-guest's clipboard tools)" ;;
        77) skip "guest-clip" "build/lordos-guest and python3" ;;
        *) bad "guest-clip (tests/guest_clip_test.sh, lordos-guest's clipboard tools)" ;;
    esac
    # lordos-guest --stopping: the guest's shutdown hook says power off or restart, waits for lord-vm's echo (QEMU issue 4918)
    sh tests/guest_stop_test.sh >"$T/out" 2>&1
    case $? in
        0) ok "guest-stop (tests/guest_stop_test.sh, lordos-guest's shutdown notice)" ;;
        77) skip "guest-stop" "build/lordos-guest and python3" ;;
        *) bad "guest-stop (tests/guest_stop_test.sh, lordos-guest's shutdown notice)" ;;
    esac
    # lordos-guest 8: the agent's shell (pty, size, exit status, flow control, the host's close) and links and
    # notifications for the host through its local socket (6.12, 6.18)
    sh tests/guest_shell_test.sh >"$T/out" 2>&1
    case $? in
        0) ok "guest-shell (tests/guest_shell_test.sh, lordos-guest's agent shell, links and notifications)" ;;
        77) skip "guest-shell" "build/lordos-guest and python3" ;;
        *) bad "guest-shell (tests/guest_shell_test.sh, lordos-guest's agent shell, links and notifications)" ;;
    esac
    # lordos-guest 9: "Send to LordOS" (6.21): the offer, flow control (it stops at the window), a resume after a lost
    # connection, a prefix that differs, "not now" and "off"
    sh tests/guest_send_test.sh >"$T/out" 2>&1
    case $? in
        0) ok "guest-send (tests/guest_send_test.sh, lordos-guest's Send to LordOS)" ;;
        77) skip "guest-send" "build/lordos-guest and python3" ;;
        *) bad "guest-send (tests/guest_send_test.sh, lordos-guest's Send to LordOS)" ;;
    esac
    # lordos-guest's performance profile on private buses: the real dconf-service, stand-ins for power-profiles-daemon
    # and the portal (tests/guest_perf_mock.py)
    sh tests/guest_perf_test.sh >"$T/out" 2>&1
    case $? in
        0) ok "guest-perf (tests/guest_perf_test.sh, lordos-guest's performance profile over D-Bus)" ;;
        77) skip "guest-perf" "build/lordos-guest, python3 with gi, dbus-daemon, dconf-service and gsettings" ;;
        *) bad "guest-perf (tests/guest_perf_test.sh, lordos-guest's performance profile over D-Bus)" ;;
    esac
    # a getter that destroys the node lord.setProp / lord.setStyle are writing (Claude Security, 0.8.9)
    sh tests/js_getter_destroy.sh >"$T/out" 2>&1
    case $? in
        0) ok "js-getter-destroy (tests/js_getter_destroy.js, headless lord-server)" ;;
        77) skip "js-getter-destroy" "build/lord-server (make)" ;;
        *) bad "js-getter-destroy (tests/js_getter_destroy.js, headless lord-server)" ;;
    esac
    if have node; then run "hwkeys-test (sdk/hwkeymodel.js)" node ../tests/hwkeys_test.mjs; fi
    if have node; then run "fwrule-input-test (sdk/fwrule.js)" node tests/fwrule_input_test.mjs
    else skip "fwrule-input-test" "node"; fi
    # which installed kernels Cleaner may offer (sdk/oldkernels.js)
    if have node; then run "oldkernels-test (sdk/oldkernels.js)" node tests/oldkernels_test.mjs
    else skip "oldkernels-test" "node"; fi
    # the Dock's pinned-list model (sdk/dockmodel.js)
    if have node; then run "files-model-test (apps/files)" node tests/files_model_test.mjs; fi
    if have node; then run "files-remote-test (apps/files/remotedirs.js)" node tests/files_remote_test.mjs; fi
    if have node; then run "i18n-plural-test (sdk/i18n.js t plural)" node tests/i18n_plural_test.mjs; fi
    if have node; then run "files-live-test (apps/files/livewatchmodel.js)" node tests/files_live_test.mjs; fi
    if have node; then run "textfield-model-test (sdk/textfieldmodel.js)" node tests/textfield_model_test.mjs; fi
    if have node; then run "textfield-defer-test (sdk/textfieldmodel.js: a search field whose list is drawn later, S-2)" node tests/textfield_defer_test.mjs; fi
    # a field's caret by grapheme cluster and on screen in mixed directions (sdk/textfieldmodel.js, lord.text.carets)
    if have node; then run "textfield-cluster-test (sdk/textfieldmodel.js)" node tests/textfield_cluster_test.mjs
    else skip "textfield-cluster-test" "node"; fi
    # a password field's eye and its Caps Lock hint, shown and hidden (sdk/passwordfieldmodel.js)
    if have node; then run "password-field-test (sdk/passwordfieldmodel.js)" node tests/password_field_test.mjs
    else skip "password-field-test" "node"; fi
    # (E-1) the emoji and clipboard panels over a password field typed outside JavaScript: the pick is copied and said,
    # the field has the keys back for the person's own Ctrl+V
    if have node && [ -d ../node_modules/esbuild ]; then run "panel-secret-scene (sdk/emoji.jsx, sdk/clipboard.js over sdk/passwordfield.jsx)" node tests/textfield_menu_test.mjs panel_secret_scene.mjs
    else skip "panel-secret-scene" "node and node_modules (npm install)"; fi
    # the password fields typed outside JavaScript (docs/TEXT-INPUT-SECRET.md): Users, the keyring's prompt, Backups
    if have node && [ -d ../node_modules/esbuild ]; then run "secret-fields-scene (sdk/passwordfield.jsx, apps/settings/Users.jsx, sdk/vault.js KeyringPrompt, apps/backup)" node tests/textfield_menu_test.mjs secret_fields_scene.mjs
    else skip "secret-fields-scene" "node and npm install"; fi
    # stage 1 (docs/TEXT-INPUT-SECRET.md): the login screen, the Store's rescue, Settings → Sharing, a machine's recovery key, the installer
    if have node && [ -d ../node_modules/esbuild ]; then
        run "greeter-secret-scene (themes/greeter: the login screen's password as a secret field, and as an ordinary one)" node tests/textfield_menu_test.mjs greeter_secret_scene.mjs
        run "secret-fields-s1-scene (apps/store/rescue.js, apps/settings/Sharing.jsx, apps/machines/vmkey.jsx)" node tests/textfield_menu_test.mjs secret_fields_s1_scene.mjs
        run "installer-secret-scene (apps/installer: the account's password as secret fields)" node tests/textfield_menu_test.mjs installer_secret_scene.mjs
        run "stream-address-scene (apps/player/streams.jsx, sdk/streamfields.jsx: Address, User, Password)" node tests/textfield_menu_test.mjs stream_address_scene.mjs
        run "app-secret-scene (apps/passwords, apps/mail: secret fields in the isolated system apps)" node tests/textfield_menu_test.mjs app_secret_scene.mjs
        run "secret-fields-s3-scene (Settings → Network, Files → Network, the Player's stream: sources, kept passwords, fill)" node tests/textfield_menu_test.mjs secret_fields_s3_scene.mjs
        run "cloud-secret-scene (apps/settings/Cloud.jsx: a provider's secret fields, rclone's question, an encrypted folder's passphrase)" node tests/textfield_menu_test.mjs cloud_secret_scene.mjs
        run "pdf-secret-scene (apps/pdf: a protected document's password, kept for that file)" node tests/textfield_menu_test.mjs pdf_secret_scene.mjs
        run "imager-secret-scene (apps/imager: the card's password and the Wi-Fi password, derived at Next)" node tests/textfield_menu_test.mjs imager_secret_scene.mjs
        run "login-secret-scene (sdk/loginsecret.js, apps/databases: a kept password is one target's; the sheet's is wiped)" node tests/textfield_menu_test.mjs login_secret_scene.mjs
        run "vpn-secret-lines-test (apps/settings/vpnform.js: a secret's place in the lines; the fixture build/secuse-test reads)" node tests/vpn_secret_lines_test.mjs
        run "hands-confirm-scene (sdk/hands.jsx HandsConfirm: the password prompt closing by itself is said)" node tests/textfield_menu_test.mjs hands_confirm_scene.mjs
    else skip "greeter-secret-scene, secret-fields-s1-scene, installer-secret-scene, stream-address-scene" "node and npm install"; fi
    if have node; then run "textarea-model-test (sdk/textareamodel.js)" node tests/textarea_model_test.mjs; fi
    if have node; then run "filekinds-test (sdk/filekinds.js)" node tests/filekinds_test.mjs; fi
    if have node; then run "thumb-cache-test (sdk/thumbcache.js)" node tests/thumb_cache_test.mjs; fi
    # Cloud without a screen: status glyphs, space, providers, menus, sidebar, menu bar, notifications, the mock's shape (sdk/cloudmodel.js)
    if have node; then run "cloud-model-test (sdk/cloudmodel.js)" node tests/cloud_model_test.mjs
    else skip "cloud-model-test" "node"; fi
    # a browser sign-in against a stand-in rclone: a second account, a drive that can't be opened, none (#87)
    if have python3 && [ -x build/cloud-harness ]; then run "cloud-signin-fake (src/cloud, OneDrive's drive choice, turning accounts off)" sh tests/cloud_signin_fake.sh build
    else skip "cloud-signin-fake" "python3 and build/cloud-harness"; fi
    # encrypted folders (#265) against rclone's own WebDAV server: names and contents encrypted, the kit read by a plain rclone
    if have python3 && have fusermount3 && [ -x build/cloud-harness ] && [ -x /usr/lib/lordos/rclone/rclone ]; then
        run "cloud-crypt-integration (src/cloud, encrypted folders and their recovery kit)" sh tests/cloud_crypt_integration.sh build /usr/lib/lordos/rclone/rclone
    else skip "cloud-crypt-integration" "python3, fusermount3, build/cloud-harness and lordos-rclone"; fi
    if have node; then run "mail-foldertree-test (apps/mail)" node tests/mail_foldertree_test.mjs; fi
    if have node; then run "mail-auth-model-test (sdk/mailauthmodel.js)" node tests/mail_auth_model_test.mjs; fi
    if have node; then run "mail-oauth-model-test (sdk/mailoauthmodel.js)" node tests/mail_oauth_model_test.mjs; fi
    if have node; then run "mail-guide-model-test (sdk/mailguidemodel.js)" node tests/mail_guide_model_test.mjs; fi
    if have node; then run "mail-name-model-test (sdk/mailnamemodel.js)" node tests/mail_name_model_test.mjs; fi
    if have node; then run "mail-services-model-test (sdk/mailservicesmodel.js, #241)" node tests/mail_services_model_test.mjs; fi
    if have node; then run "mail-care-model-test (apps/mail/caremodel.js, #449)" node tests/mail_care_model_test.mjs; fi
    if have node; then run "mail-rich-model-test (apps/mail/richmodel.js)" node tests/mail_rich_model_test.mjs; fi
    if have node; then run "mail-ribbon-options-test (apps/mail/ribbon/optionsmodel.js, the compose ribbon's options)" node tests/mail_ribbon_options_test.mjs; fi
    if have node; then run "mail-richdoc-test (apps/mail/richdoc.js)" node tests/mail_richdoc_test.mjs; fi
    if have node; then run "mail-draw-model-test (apps/mail/drawmodel.js, the Draw tab)" node tests/mail_draw_model_test.mjs; fi
    if have node; then run "mail-a11y-model-test (apps/mail/a11ymodel.js, emlmodel.js: the accessibility checker and the draft as a file)" node tests/mail_a11y_model_test.mjs; fi
    if have node; then run "mail-draft-model-test (apps/mail/draftmodel.js, a draft never loses text)" node tests/mail_draft_model_test.mjs; fi
    if have node; then run "mail-quote-model-test (apps/mail/quotemodel.js, a reply keeps the original's look)" node tests/mail_quote_model_test.mjs; fi
    if have node; then run "appearance-model-test (sdk/appearancemodel.js, an app in a mode of its own)" node tests/appearance_model_test.mjs; fi
    if have node && [ -d ../node_modules/esbuild ]; then run "flow-tokens-test (themes/default/tokens.js, Transparency off is solid: issue #313)" node tests/flow_tokens_test.mjs
    else skip "flow-tokens-test" "node and the repository's node_modules (npm install)"; fi
    if have node; then run "mail-autocorrect-test (apps/mail/autocorrect.js)" node tests/mail_autocorrect_test.mjs; fi
    if have node; then run "mail-sig-model-test (apps/mail/sigmodel.js, schedulemodel.js)" node tests/mail_sig_model_test.mjs; fi
    if have node; then run "mail-ribbon-insert-test (apps/mail/quickpartsmodel.js, emojimodel.js: quick parts, emoji, the table grid)" node tests/mail_ribbon_insert_test.mjs; fi
    if have node; then run "mail-sigalma-test (apps/mail/sigalmamodel.js, Create with Alma)" node tests/mail_sigalma_test.mjs; fi
    # Mail roadmap stage 1: profiles, the folder pane, the list's sections and Mail's view file
    if have node; then run "mail-profiles-model-test (sdk/mailprofilesmodel.js)" node tests/mail_profiles_model_test.mjs; fi
    if have node; then run "mail-pane-model-test (apps/mail/panemodel.js)" node tests/mail_pane_model_test.mjs; fi
    if have node; then run "mail-labels-model-test (apps/mail/labelsmodel.js: labels, the message menu, Alma's closed-list answer, spoken alerts)" node tests/mail_labels_model_test.mjs; fi
    if have node; then run "mail-recipient-model-test (apps/mail/recipientmodel.js: the typed address wins, a name that looks like an address is never shown)" node tests/mail_recipient_model_test.mjs; fi
    if have node; then run "mail-action-model-test (apps/mail/actionmodel.js: the message that takes the place of one that leaves, a refusal's words)" node tests/mail_action_model_test.mjs; fi
    if have node; then run "mail-save-model-test (apps/mail/savemodel.js: a refused or failed save of the accounts file is said, the form keeps what was typed)" node tests/mail_save_model_test.mjs; fi
    if have node; then run "mail-list-model-test (apps/mail/listmodel.js)" node tests/mail_list_model_test.mjs; fi
    if have node; then run "mail-prefs-model-test (apps/mail/prefsmodel.js)" node tests/mail_prefs_model_test.mjs; fi
    if have node; then run "mail-ribbon-model-test (apps/mail/ribbon/ribbonmodel.js: the compose ribbon's layouts, overflow and options)" node tests/mail_ribbon_model_test.mjs; fi
    if have node; then run "mail-layout-model-test (apps/mail/layoutmodel.js: the panes' sizes, the layouts, the grid)" node tests/mail_layout_model_test.mjs; fi
    if have node; then run "mail-safety-model-test (apps/mail/safetymodel.js, scam warnings)" node tests/mail_safety_model_test.mjs; fi
    if have node; then run "mail-crypto-model-test (apps/mail/cryptomodel.js, signing and encrypting)" node tests/mail_crypto_model_test.mjs; fi
    if have node; then run "mail-alma-model-test (apps/mail/almamodel.js, Alma in Mail)" node tests/mail_alma_model_test.mjs; fi
    if have node; then run "mail-alma-command-test (apps/mail/commandmodel.js, the Alma command panel)" node tests/mail_alma_command_test.mjs; fi
    if have node; then run "mail-rules-model-test (apps/mail/rulesmodel.js, sdk/mailfocusmodel.js: rules, unsubscribe and focus mode)" node tests/mail_rules_model_test.mjs; fi
    if have node; then run "mail-tools-model-test (apps/mail/toolsmodel.js, Mail stage 7: screener, receipts, snooze, quick steps, palette)" node tests/mail_tools_model_test.mjs; fi
    if have node; then run "mail-merge-model-test (apps/mail/mergemodel.js, the ribbon's mail merge: CSV, placeholders, copies, the run)" node tests/mail_merge_model_test.mjs; fi
    if have node; then run "mail-safety-data-test (server/src/mail/safety_data.h up to date)" node ../tools/gen-mail-safety.mjs --check; fi
    # (0.8.10) the HTML table model over the synthetic newsletters of tests/mail_html/ (needs build/mail-test)
    if have node; then run "mail-html-layout-test (apps/mail/htmllayout.js)" node tests/mail_html_layout_test.mjs; fi
    if have node; then run "balance-model-test (apps/settings/balance.js)" node tests/balance_model_test.mjs; fi
    # the lock around a system sleep (sdk/idlemodel.js, issue #36)
    if have node; then run "idle-model-test (sdk/idlemodel.js)" node tests/idle_model_test.mjs
    else skip "idle-model-test (sdk/idlemodel.js)" node; fi
    if have node; then run "vm-model-test (apps/machines/model.js)" node tests/vm_model_test.mjs; fi
    if have node; then run "databases-model-test (apps/databases/model.js)" node tests/databases_model_test.mjs; fi
    if have node; then run "databases-plist-test (apps/databases/plist.js)" node tests/databases_plist_test.mjs; fi
    # where the reading-aloud player goes and how its wave moves (docs/VOICE.md)
    if have node; then run "voiceplayer-model-test (sdk/voiceplayermodel.js)" node tests/voiceplayer_model_test.mjs; fi
    if have node; then run "voicecatalog-test (sdk/voicecatalog.js)" node tests/voicecatalog_test.mjs; fi
    if have node; then
        run "usehistory-test (what Search remembers, the switch for recent apps; #638)" node tests/usehistory_test.mjs
        run "firewallnotice-test (firewall rules saved and not in force; #636)" node tests/firewallnotice_test.mjs
    fi
    run "rpi-kernel-check-test (a release image for the Raspberry Pi 5 needs LordOS's kernel; #636)" sh tests/rpi_kernel_check_test.sh
    if have node; then run "voicerec-model-test (sdk/voicerecmodel.js)" node tests/voicerec_model_test.mjs; fi
    if have node; then run "vm-catalog-test (apps/machines/catalog.js)" node tests/vm_catalog_test.mjs; fi
    if have node; then run "vm-windows-test (apps/machines/windows.js)" node tests/vm_windows_test.mjs; fi
    if have node; then run "vm-capture-test (apps/machines/capture.js, Capture mouse)" node tests/vm_capture_test.mjs; fi
    if have node; then run "vm-alldisplays-test (apps/machines/alldisplays.js, All Displays)" node tests/vm_alldisplays_test.mjs; fi
    # Machines: crafted images the import must refuse (needs qemu-img and this computer's qemu-system)
    if have qemu-img && { have qemu-system-x86_64 || have qemu-system-aarch64; } && [ -x build/lord-vm ]; then run "vm-import-test" sh tests/vm_import_test.sh build
    else skip "vm-import-test" "qemu-img, qemu-system"; fi
    # Machines: renaming a throwaway machine (folder, transfer folder, snapshot, app.json; refusals; running with KVM)
    sh tests/vm_rename.sh >"$T/out" 2>&1
    case $? in
        0) ok "vm-rename (tests/vm_rename.sh, lord-vm --rename and machines rename on throwaway machines)" ;;
        77) skip "vm-rename" "build/lord-vm, build/machines, qemu-img and python3" ;;
        *) bad "vm-rename (tests/vm_rename.sh, lord-vm --rename and machines rename on throwaway machines)" ;;
    esac
    if have node; then run "screenshots-model-test (apps/screenshots)" node tests/screenshots_model_test.mjs; fi
    # the Screenshots toolbar (❖⇧5): options kept and read back, modes, keys, Save to, the remembered selection's handles
    if have node; then run "screenshots-toolbar-model-test (apps/screenshots/toolbarmodel.js)" node tests/screenshots_toolbar_model_test.mjs; fi
    # Settings → Privacy's rows: a built-in app that declares a permission is listed before it asked (GitHub #219)
    if have node; then run "privacy-model-test (apps/settings/privacymodel.js)" node tests/privacy_model_test.mjs; fi
    if have node; then run "lang-model-test (apps/settings/langmodel.js: Preferred languages' count, places and buttons; the new texts in every language)" node tests/lang_model_test.mjs; fi
    # the clipboard history panels: keys, scrolling to the selection only, a pointer at rest never takes it (GitHub #203, #204)
    if have node; then run "clipboard-panel-model-test (sdk/clipboardpanelmodel.js)" node tests/clipboard_panel_model_test.mjs; fi
    # the clipboard's Snippets: add, edit, rename, delete, reorder, search, the file and its limits (GitHub #205)
    if have node; then run "snippets-model-test (sdk/snippetsmodel.js)" node tests/snippets_model_test.mjs; fi
    if have node; then run "imageedit-model-test (sdk/imageeditmodel.js)" node tests/imageedit_model_test.mjs; fi
    if have node; then run "osk-model-test (sdk/oskmodel.js)" node tests/osk_model_test.mjs
    else skip "osk-model-test (sdk/oskmodel.js)" node; fi
    if have node; then run "motion-model-test (sdk/motionmodel.js)" node tests/motion_model_test.mjs; else skip "motion-model-test" node; fi
    if have node; then run "wallpaper-model-test (sdk/wallpapermodel.js)" node tests/wallpaper_model_test.mjs; else skip "wallpaper-model-test" node; fi
    run "wallpaper-admin-test (wallpaper-get keeps a picture as .jpg and a video as .mp4, wallpaper-remove, still cat:<id>, the shipped catalog)" build/wallpaper-admin-test
    if have node; then run "wallpaper-gallery-test (sdk/wallpapergallery.js, Settings → Wallpaper)" node tests/wallpaper_gallery_test.mjs; else skip "wallpaper-gallery-test" node; fi
    if have node; then run "ai-store-test (sdk/aistore.js, Settings → Artificial intelligence)" node tests/ai_store_test.mjs; else skip "ai-store-test" node; fi
    if have node; then run "upscale-model-test (sdk/upscalemodel.js, Files' ✨ Alma and Quick actions menu)" node tests/upscale_model_test.mjs; else skip "upscale-model-test" node; fi
    if have node; then run "settings-search-test (apps/settings/searchmodel.js: AI by its functions, every page by its row labels, in every language)" node tests/settings_search_test.mjs; else skip "settings-search-test" node; fi
    if have node; then run "settings-menu-test (apps/settings/menumodel.js: the menus' rows, icons and names in every language, and every link to one)" node tests/settings_menu_test.mjs; fi
    if have node; then run "hands-page-model-test (apps/settings/handspagemodel.js: Hands' pages, the page a link opens, the page a search opens, in every language)" node tests/hands_page_model_test.mjs; fi
    if have node; then run "hands-skills-model-test (apps/settings/handspagemodel.js: Skills → Installed and Available: the apps listed, titles, sentences, the declaration and the export name, in every language)" node tests/hands_skills_model_test.mjs; fi
    if have node; then run "locale-dates-test (no toLocaleString() without a locale in apps, sdk, themes)" node tests/locale_dates_test.mjs; else skip "locale-dates-test" node; fi
    if have node; then run "admin-sync-test (sdk/adminsyncmodel.js: a mirrored setting's admin action once per choice, no retry storm)" node tests/admin_sync_test.mjs; else skip "admin-sync-test" node; fi
    if have node; then run "spell-model-test (sdk/spellmodel.js, the spell checker's words, lines and menu)" node tests/spell_model_test.mjs; else skip "spell-model-test" node; fi
    if have node; then run "writing-model-test (sdk/writingmodel.js, ✨ AI on selected text)" node tests/writing_model_test.mjs; else skip "writing-model-test" node; fi
    if have node; then run "display-apps-model-test (sdk/displayappsmodel.js)" node tests/display_apps_model_test.mjs; else skip "display-apps-model-test" node; fi
    if have node; then run "slideshow-model-test (sdk/slideshowmodel.js)" node tests/slideshow_model_test.mjs; else skip "slideshow-model-test" node; fi
    if have node; then run "widget-grid-test (sdk/widgetgrid.js)" node tests/widget_grid_test.mjs; else skip "widget-grid-test" node; fi
    if have node; then run "timer-widget-test (sdk/timerwidgetmodel.js, every language)" node tests/timer_widget_test.mjs; else skip "timer-widget-test" node; fi
    if have node; then run "poll-same-test (sdk/samevalue.js)" node tests/poll_same_test.mjs; else skip "poll-same-test" node; fi
    # LordOS Studio (docs/CAMERA-STUDIO-PLAN.md): our own inference against ONNX Runtime's stored outputs and the loader's
    # fuzz; the frame pipeline on fixed frames (CPU, and GPU when a render node opens); the popover's plain logic
    run "studio-nn-test (segmenter and BlazeFace against ONNX Runtime, the .lnn loader's fuzz)" build/studio-nn-test
    run "studio-test (matte, guided filter, blur, picture, mirror; CPU and GPU agree)" build/studio-test
    run "studio-hub-test (the loopback: what it shows, its readers, the cards, YUYV; phase 3's settings and names)" build/studio-hub-test
    # phase 3: each look against the reference frames (Face Light, colour match, filters, green screen, video, Auto
    # Framing, Retouch; CPU and GPU agree), the background catalog's closed actions and the shipped catalog, the voice drop-in
    run "studio-fx-test (phase 3's effects on fixed frames)" build/studio-fx-test
    run "studio-bg-admin-test (studio-bg-get, studio-bg-remove, the catalog)" build/studio-bg-admin-test
    run "mok-admin-test (dkms-mok-enroll with fake firmware variables and a fake mokutil)" build/mok-admin-test
    if have node; then run "studio-voice-test (the lordos-voice.conf drop-in, Mic Mode)" node tests/studio_voice_test.mjs; else skip "studio-voice-test" node; fi
    run "voice-idle-test (the microphone opens only while something records; a private PipeWire)" bash tests/voice_idle_test.sh
    # phase 2's package, built and inspected (never installed; the device itself is checked on a VM)
    if have dpkg && have bash; then run "dkms-try-test (packaging/dkms: a driver that doesn't build never stops an update)" sh tests/dkms_try_test.sh; else skip "dkms-try-test" "dpkg, bash"; fi
    if have dpkg-deb; then run "studio-package-test (lordos-studio-camera)" sh tests/studio_package_test.sh; else skip "studio-package-test" dpkg-deb; fi
    # the drivers for Intel Macs: packages built and inspected, the module compiled when the headers are there (never loaded)
    if have dpkg-deb && have patch; then run "mac-drivers-test (lordos-mac-*)" sh tests/mac_drivers_test.sh; else skip "mac-drivers-test" "dpkg-deb and patch"; fi
    if have bwrap && have pipewire && have wireplumber && have pw-cat && have pw-dump && have pw-link && have dbus-run-session; then run "mac-audio12-profile-test (12-inch MacBooks' speaker filter)" python3 tests/mac_audio12_profile_test.py; else skip "mac-audio12-profile-test" "bwrap, pipewire, its tools, wireplumber and dbus-run-session"; fi
    run "mac-camera-file-test (Apple's file for the camera, made up)" sh tests/mac_camera_file_test.sh
    if have node; then run "studio-model-test (sdk/studiomodel.js)" node tests/studio_model_test.mjs; else skip "studio-model-test" node; fi
    # the background catalog at 4K: every entry, license, size, hash and resolution (the publish folder with LORDOS_STUDIO_STAGE)
    if have node; then run "studio-catalog-test (assets/studio/backgrounds.json, tools/studio/bg-sources.json)" node tests/studio_catalog_test.mjs; else skip "studio-catalog-test" node; fi
    if have node; then run "widget-feed-test (sdk/widgetfeedmodel.js)" node tests/widget_feed_test.mjs; else skip "widget-feed-test" node; fi
    if have node; then run "devices-model-test (sdk/devicesmodel.js)" node tests/devices_model_test.mjs; else skip "devices-model-test" node; fi
    if have node; then run "battery-policy-test (sdk/batterypolicy.js)" node tests/battery_policy_test.mjs; else skip "battery-policy-test" node; fi
    if have node; then run "sentinela-model-test (sdk/sentinelamodel.js, sdk/llmcatalog.js)" node tests/sentinela_model_test.mjs; else skip "sentinela-model-test" node; fi
    if have node; then run "sentinela-vm-test (sdk/sentinelavm.js: the machine rules)" node tests/sentinela_vm_test.mjs; else skip "sentinela-vm-test" node; fi
    # (0.8.9.6) Investigate with Alma: the facts, the strict answer, the evidence, a translation fenced as data
    if have node; then run "sentinela-investigate-test (sdk/sentinelamodel.js: Investigate and Translate with Alma)" node --no-warnings tests/sentinela_investigate_test.mjs; else skip "sentinela-investigate-test" node; fi
    # (0.8.9.6) Get Info's description: the sources' order, the language and the fallback to English
    if have node; then run "describe-model-test (sdk/describemodel.js)" node --no-warnings tests/describe_model_test.mjs; else skip "describe-model-test" node; fi
    if have node; then run "avatar-model-test (apps/settings/avatarmodel.js)" node tests/avatar_model_test.mjs; else skip "avatar-model-test" node; fi
    if have node; then run "weather-model-test (sdk/weathermodel.js)" node tests/weather_model_test.mjs; else skip "weather-model-test" node; fi
    if have node; then run "vpn-model-test (sdk/vpnmodel.js)" node tests/vpn_model_test.mjs; else skip "vpn-model-test" node; fi
    if have node; then run "claude-widget-model-test (sdk/claudewidgetmodel.js)" node tests/claude_widget_model_test.mjs; else skip "claude-widget-model-test" node; fi
    if have node; then run "stream-model-test (sdk/streammodel.js)" node tests/stream_model_test.mjs; else skip "stream-model-test" node; fi
    # (0.8.8.8, #112) Flow's minimize effect: which windows start it, none with Reduce motion
    if have node; then run "minimize-model-test (themes/default/minimize.js)" node tests/minimize_model_test.mjs; else skip "minimize-model-test" node; fi
    if have node; then run "fileshare-model-test (sdk/filesharemodel.js)" node tests/fileshare_model_test.mjs; else skip "fileshare-model-test" "node"; fi
    if have node; then run "share-model-test (sdk/sharemodel.js)" node tests/share_model_test.mjs
    else skip "share-model-test" "node"; fi
    if have node; then run "gtk-defaults-test (assets/gtk, #52)" node tests/gtk_defaults_test.mjs; fi
    if have node; then run "dock-model-test (sdk/dockmodel.js)" node tests/dock_model_test.mjs
    else skip "dock-model-test" "node"; fi
    if have node; then run "launching-model-test (sdk/launchingmodel.js, #484)" node tests/launching_model_test.mjs
    else skip "launching-model-test" "node"; fi
    if have node; then run "login-items-model-test (Settings → Session's Open at Login, #500)" node tests/login_items_model_test.mjs
    else skip "login-items-model-test" "node"; fi
    if have node; then run "machines-meta-keys-test (apps/machines/meta.js reads back every key it writes, #267)" node tests/machines_meta_keys_test.mjs; fi
    # (#267) app.json's cache: a copy older than the file (same mtime, another copy of meta.js) never written back
    if have node; then
        node tests/machines_meta_cache_test.mjs >"$T/out" 2>&1
        case $? in
            0) ok "machines-meta-cache-test (apps/machines/meta.js: whole-second mtimes, a second copy writing, #267)" ;;
            77) skip "machines-meta-cache-test" "node_modules (npm install)" ;;
            *) bad "machines-meta-cache-test (apps/machines/meta.js, #267)"; cat "$T/out" ;;
        esac
    fi
    # (#267) Configure → Startup and shutdown's switches go both ways in a headless lord-server, app.json each time
    sh tests/machines_cfg_toggles_headless.sh >"$T/out" 2>&1
    case $? in
        0) ok "machines-cfg-toggles (tests/machines_cfg_toggles_headless.sh: close on stop, pause while away, keep awake, #267)" ;;
        77) skip "machines-cfg-toggles" "build/lord-server and the default theme (make, npm run build)" ;;
        *) bad "machines-cfg-toggles (tests/machines_cfg_toggles_headless.sh, #267)"; cat "$T/out" ;;
    esac
    # (0.8.8.8) deactivated LordOS apps: the core list, the setting, launcher/search, default apps, Open With, VMs, mail pauses
    if have node; then run "apps-off-model-test (sdk/appsoffmodel.js)" node tests/apps_off_model_test.mjs
    else skip "apps-off-model-test" "node"; fi
    # (0.8.8.8) web apps: the window's app id and its process, the Dock's profiles menu, the Store's address sheet,
    # LordOS's catalog (assets/webapps), Settings' rows (sdk/webappsmodel.js, docs/WEBAPPS.md)
    if have node; then run "webapps-model-test (sdk/webappsmodel.js)" node tests/webapps_model_test.mjs
    if have node; then run "flathub-model-test (sdk/flathubmodel.js)" node tests/flathub_model_test.mjs; fi
    else skip "webapps-model-test" "node"; fi
    # (0.8.8.8) web apps follow the desktop's light or dark mode: the matchMedia script lord-web adds (src/web/webscheme.js)
    if have node; then run "webscheme-test (src/web/webscheme.js)" node tests/webscheme_test.mjs
    else skip "webscheme-test" "node"; fi
    # (0.8.8.8) Settings → Notifications → Sound: Default, None or one of LordOS's sounds (sdk/notifytones.js)
    if have node; then run "notify-tones-test (sdk/notifytones.js)" node tests/notify_tones_test.mjs
    else skip "notify-tones-test" "node"; fi
    # Settings → Notifications → All apps at once (apps/settings/notifyallmodel.js, GitHub #690)
    if have node; then run "notify-all-test (apps/settings/notifyallmodel.js)" node tests/notify_all_test.mjs
    else skip "notify-all-test" "node"; fi
    # glibc region names: what the installer and Settings send for every UTF-8 region (sdk/localename.js)
    if have node; then run "localename-test (sdk/localename.js)" node tests/localename_test.mjs
    else skip "localename-test" "node"; fi
    # the computer's locale means the same language everywhere: new accounts, the desktop, the live system, the Pi
    if have node; then run "locale-language-test (users/homedirs.c, sdk/localename.js, lordos-live-prep, firstboot)" node tests/locale_language_test.mjs
    else skip "locale-language-test" "node"; fi
    # Settings → Keyboard → Add: a layout by its language or country in the interface's language, accents or not
    if have node; then run "kb-search-test (apps/settings/kbsearchmodel.js)" node tests/kb_search_test.mjs
    else skip "kb-search-test" "node"; fi
    # the order texts are looked up in: es-ES → es → the other preferred languages → English (sdk/langchain.js, #405)
    if have node; then run "lang-chain-test (sdk/langchain.js)" node tests/lang_chain_test.mjs
    else skip "lang-chain-test" "node"; fi
    # Spanish (Spain): vos → tú conversion and the check that no vos form is left in es-ES (tools/es-es, #405)
    if have node; then run "es-es-test (tools/es-es/convert.mjs, tools/voseo-check.mjs)" node tests/es_es_test.mjs
    else skip "es-es-test" "node"; fi
    # plural rules against CLDR and every bundled language's meta.json and format.json (sdk/plurals.js)
    if have node; then run "locales-test (sdk/plurals.js, assets/locales)" node tests/locales_test.mjs
    else skip "locales-test" "node"; fi
    # a region's clock, date order and separators from glibc, and the session's region (sdk/regionformat.js, #45)
    if have node; then run "regionformat-test (sdk/regionformat.js)" node tests/regionformat_test.mjs
    else skip "regionformat-test" "node"; fi
    # Desktops: what shows and who has the keyboard (sdk/desktopmodel.js)
    if have node; then run "desktop-model-test (sdk/desktopmodel.js)" node tests/desktop_model_test.mjs
    else skip "desktop-model-test" "node"; fi
    # (0.8.10) full screen in its own desktop: transient desktops, never counted, named or saved by position
    if have node; then run "fullscreen-desktops-test (sdk/desktopmodel.js transient desktops, sdk/menubarmodel.js fullscreenBars)" node tests/fullscreen_desktops_test.mjs
    else skip "fullscreen-desktops-test" "node"; fi
    # the CPU path's 2D desktop cube: both faces, the fit, right to left, frame pacing (sdk/cubeflatmodel.js)
    if have node; then run "cube-flat-model-test (sdk/cubeflatmodel.js)" node tests/cube_flat_model_test.mjs
    else skip "cube-flat-model-test" "node"; fi
    # the desktop cube's rules: faces, right to left, settling, which effect a switch uses (sdk/cubemodel.js)
    if have node; then run "cube-model-test (sdk/cubemodel.js)" node tests/cube_model_test.mjs
    else skip "cube-model-test" "node"; fi
    # (0.8.8.8) a Linux app's dialog kept with its window: over it, moved with it, a modal one above it (sdk/dialogmodel.js)
    if have node; then run "dialog-model-test (sdk/dialogmodel.js)" node tests/dialog_model_test.mjs
    else skip "dialog-model-test" "node"; fi
    # session restore's data rules (sdk/sessionmodel.js)
    if have node; then run "session-model-test (sdk/sessionmodel.js)" node tests/session_model_test.mjs
    else skip "session-model-test" "node"; fi
    # (0.8.9.6.2) the recently changed files from a walk on lord-server's workers, never on the interface's thread
    if have node; then run "fs-recent-cache-test (sdk/fs.js recentCached)" node tests/fs_recent_cache_test.mjs
    else skip "fs-recent-cache-test" "node"; fi
    # (0.8.9.6.2) the crown menu's update count is read off the shell's first render, then at most once a minute
    if have node; then run "lazy-count-test (sdk/lazycount.js)" node tests/lazy_count_test.mjs
    else skip "lazy-count-test" "node"; fi
    # window snapping geometry (sdk/snap.js): zones without gaps or overlaps, drop zones, Super+arrows
    if have node; then run "snap-test (sdk/snap.js)" node tests/snap_test.mjs
    else skip "snap-test" "node"; fi
    # Settings → Network → Wi-Fi's lists: the connected network first, saved ones in range (GitHub #167)
    if have node; then run "wifi-model-test (apps/settings/wifimodel.js)" node tests/wifi_model_test.mjs
    else skip "wifi-model-test" "node"; fi
    # smartctl's JSON → the Disks/Monitor SMART model (sdk/smartparse.js), with real smartctl output
    if have node; then run "smart-parse-test (sdk/smartparse.js)" node tests/smart_parse_test.mjs
    else skip "smart-parse-test" "node"; fi
    # the Store's "Suggested for your computer" rules (assets/store/suggestions.json)
    if have node; then run "suggest-engine-test (sdk/suggestengine.js)" node tests/suggest_engine_test.mjs
    else skip "suggest-engine-test" "node"; fi
    if have node; then run "driver-kernels-test (sdk/driverkernelsmodel.js: a DKMS driver missing on a kernel)" node tests/driver_kernels_test.mjs; fi
    if have node; then run "macwifi-model-test (sdk/macwifimodel.js: when Broadcom's driver is offered)" node tests/macwifi_model_test.mjs; fi
    # the LordOS Imager's shared logic (apps/imager/core) and its first-run files checked by the C parser
    if have node; then run "imager-core-test (apps/imager/core)" node tests/imager_core_test.mjs
    else skip "imager-core-test" "node"; fi
    # the desktop Imager's window: apps/imager against desktop/imager/web/sdk.jsx, as build-web.mjs builds it
    if have node && [ -d ../node_modules/esbuild ]; then run "imager-desktop-test (apps/imager over desktop/imager/web)" node tests/imager_desktop_test.mjs
    else skip "imager-desktop-test" "node and the repository's node_modules (npm install)"; fi
    # the overlay scroll bar's model (sdk/scrollbar.js): geometry, thumb hit-test and drag, fade timing
    if have node; then run "scrollbar-model-test (sdk/scrollbar.js)" node tests/scrollbar_model_test.mjs
    else skip "scrollbar-model-test" "node"; fi
    # (0.8.5) Monitor → Network's model (sdk/netmodel.js): search tokens, filters, the tree, sorting
    if have node; then run "netmodel-test (sdk/netmodel.js)" node tests/netmodel_test.mjs
    else skip "netmodel-test" "node"; fi
    # Settings → Network → VPN's form data (apps/settings/vpnform.js): PEM blocks, edit form, import lines
    if have node; then run "vpnform-test (apps/settings/vpnform.js)" node tests/vpnform_test.mjs
    else skip "vpnform-test" "node"; fi
    # (0.8.7) Monitor → Voltage's model (apps/monitor/voltmodel.js): the rpi-pmic line, states, sources, the trace
    if have node; then run "voltage-model-test (apps/monitor/voltmodel.js)" node tests/voltage_model_test.mjs
    else skip "voltage-model-test" "node"; fi
    # (0.8.8.6) Monitor → GPU's model (apps/monitor/gpumodel.js): engine shares, clients, APIs, AI engines, the Overview
    if have node; then run "gpu-model-test (apps/monitor/gpumodel.js)" node tests/gpu_model_test.mjs
    else skip "gpu-model-test" "node"; fi
    if have node; then run "nv-report-test (apps/monitor/nvreport.js, Monitor → GPU's NVIDIA failure and report)" node tests/nv_report_test.mjs
    else skip "nv-report-test" "node"; fi
    # (0.8.5) System Information's model (apps/sysinfo/model.js): GPU layers, CPU reasons, Compatibility
    if have node; then run "sysinfo-model-test (apps/sysinfo/model.js)" node tests/sysinfo_model_test.mjs
    else skip "sysinfo-model-test" "node"; fi
    # (0.8.8.6) Passwords in the Terminal: the prompt's host and the entries offered (apps/terminal/secret.js)
    if have node; then run "terminal-secret-test (apps/terminal/secret.js)" node tests/terminal_secret_test.mjs
    else skip "terminal-secret-test" "node"; fi
    # (0.8.8.6) files into the Terminal as quoted paths: drops from Files and the clipboard's image (apps/terminal/paths.js)
    if have node; then run "terminal-paths-test (apps/terminal/paths.js)" node tests/terminal_paths_test.mjs
    else skip "terminal-paths-test" "node"; fi
    # (0.8.8.8) the file name under the pointer in ls output, for ❖ + click downloads (apps/terminal/lsnames.js)
    if have node; then run "terminal-lsnames-test (apps/terminal/lsnames.js)" node tests/terminal_lsnames_test.mjs
    else skip "terminal-lsnames-test" "node"; fi
    if have node; then run "utf8-test (sdk/utf8.js; no TextEncoder/TextDecoder in desktop code)" node tests/utf8_test.mjs
    else skip "utf8-test" "node"; fi
    # (0.8.8.8) the primary selection of the text fields: what a selection publishes, where a middle click pastes (sdk/primarymodel.js)
    if have node; then run "primary-model-test (sdk/primarymodel.js)" node tests/primary_model_test.mjs
    else skip "primary-model-test" "node"; fi
    # (0.8.8.8) Now Playing and the media keys with the Linux players (MPRIS): which one the keys reach (sdk/mprismodel.js)
    if have node; then run "mpris-model-test (sdk/mprismodel.js)" node tests/mpris_model_test.mjs
    else skip "mpris-model-test" "node"; fi
    # (0.8.8.8) a forward whose fixed local port is taken: told once, moved to a free port (apps/terminal/fwdports.js)
    if have node; then run "terminal-fwdports-test (apps/terminal/fwdports.js)" node tests/terminal_fwdports_test.mjs
    else skip "terminal-fwdports-test" "node"; fi
    # what a paste in Files copies: its own cut or copy, or the files a Linux app copied (apps/files/clipfiles.js)
    if have node; then run "files-clipfiles-test (apps/files/clipfiles.js)" node tests/files_clipfiles_test.mjs
    else skip "files-clipfiles-test" "node"; fi
    # a paste of many items: the copies past lord-server's job slots wait their turn (apps/files/jobqueue.js, GitHub #104)
    if have node; then run "files-jobqueue-test (apps/files/jobqueue.js)" node tests/files_jobqueue_test.mjs
    else skip "files-jobqueue-test" "node"; fi
    # a drag on the same disk moves, onto another one copies (sdk/dragmodel.js); what a copy's bar and its errors say (sdk/jobbar.js)
    if have node; then run "drag-model-test (sdk/dragmodel.js)" node tests/drag_model_test.mjs
    else skip "drag-model-test" "node"; fi
    if have node; then run "jobbar-test (sdk/jobbar.js)" node tests/jobbar_test.mjs
    else skip "jobbar-test" "node"; fi
    # Files' search on this computer as the hits come, cancelled by a new text (sdk/fs.js searchStream, apps/files/localsearch.js)
    if have node; then run "files-search-test (sdk/fs.js searchStream, apps/files/localsearch.js)" node tests/files_search_test.mjs
    else skip "files-search-test" "node"; fi
    # a name already taken where items go: the answers offered and what each does (apps/files/conflicts.js, #263)
    if have node; then run "files-conflicts-test (apps/files/conflicts.js, #263)" node tests/files_conflicts_test.mjs
    else skip "files-conflicts-test" "node"; fi
    # the column view: what is picked in a deeper column is selected, Select All takes its column (apps/files/colview.js, GitHub #100, #170)
    if have node; then run "files-colview-test (apps/files/colview.js)" node tests/files_colview_test.mjs
    else skip "files-colview-test" "node"; fi
    # what the arrows, Shift, Home, End and Shift + click select over the rows shown, an unfolded folder's too (apps/files/selmodel.js, GitHub #600)
    if have node; then run "files-selection-test (apps/files/selmodel.js)" node tests/files_selection_test.mjs
    else skip "files-selection-test" "node"; fi
    # Files' Refresh: what it asks for, a Cloud account's folders of the provider first, and when it is done (apps/files/refresh.js, GitHub #602)
    if have node; then run "files-refresh-test (apps/files/refresh.js)" node tests/files_refresh_test.mjs
    else skip "files-refresh-test" "node"; fi
    # the rubber band: the rectangle, which cards and rows it touches, Shift and Ctrl, autoscroll, right to left, one update per frame (apps/files/marquee.js, GitHub #233)
    if have node; then run "files-marquee-test (apps/files/marquee.js)" node tests/files_marquee_test.mjs
    else skip "files-marquee-test" "node"; fi
    # the slow second click that renames in place: double click, too late, drag, moved pointer, modifiers, selection, focus (sdk/slowclick.js)
    if have node; then run "slowclick-test (sdk/slowclick.js)" node tests/slowclick_test.mjs
    else skip "slowclick-test" "node"; fi
    # the desktop icons' model: grid, flow in LTR and RTL, obstacles, arrangements, overflow tile, displays, keys,
    # .desktop matching, safe names, XDG_DESKTOP_DIR and the folder's rules, launchers and caps (sdk/deskiconsmodel.js)
    if have node; then run "desk-icons-model-test (sdk/deskiconsmodel.js)" node tests/desk_icons_model_test.mjs
    else skip "desk-icons-model-test" "node"; fi
    # color tags and comments: the last tag and an emptied comment are removed (apps/files/tags.js, GitHub #181)
    if have node; then run "files-tags-test (apps/files/tags.js)" node tests/files_tags_test.mjs
    else skip "files-tags-test" "node"; fi
    # the free names of copies, duplicates and new folders fit 255 bytes (apps/files/names.js, GitHub #102)
    if have node; then run "files-names-test (apps/files/names.js)" node tests/files_names_test.mjs
    else skip "files-names-test" "node"; fi
    # menus from the keyboard: arrows, type-ahead, the submenu's side and the safe triangle (sdk/menunav.js)
    if have node; then run "menu-nav-test (sdk/menunav.js)" node tests/menu_nav_test.mjs
    else skip "menu-nav-test" "node"; fi
    # which confirmation dialog takes the keys; Enter never presses a destructive button (sdk/dialogkeys.js)
    if have node; then run "dialog-keys-test (sdk/dialogkeys.js)" node tests/dialog_keys_test.mjs
    else skip "dialog-keys-test" "node"; fi
    # (0.8.8.8) keyboard focus: the Tab order over the tree, skipping, focus-visible, the keys of sliders, menus and scroll views (sdk/focusmodel.js)
    if have node; then run "focus-model-test (sdk/focusmodel.js)" node tests/focus_model_test.mjs
    else skip "focus-model-test" "node"; fi
    # (0.8.8.8) List and Table selection: Shift ranges, Ctrl toggles, the page keys, Ctrl+A and type-to-find (sdk/listmodel.js)
    if have node; then run "list-model-test (sdk/listmodel.js)" node tests/list_model_test.mjs
    else skip "list-model-test" "node"; fi
    # (0.8.8.8) the keys of Tabs, radio groups and a Dropdown, the wheel on sliders, tooltips and progress (sdk/controlmodel.js)
    if have node; then run "control-model-test (sdk/controlmodel.js)" node tests/control_model_test.mjs
    else skip "control-model-test" "node"; fi
    # (0.8.8.8) files dragged from Files onto Notes, Photos, Player and PDF Viewer: which ones each takes (sdk/filedrop.js)
    if have node; then run "filedrop-test (sdk/filedrop.js)" node tests/filedrop_test.mjs
    else skip "filedrop-test" "node"; fi
    # (0.8.8.8) a Linux app's OpenURI request: web addresses, files, and asking when the app is not in front (sdk/portalopenmodel.js)
    if have node; then run "portal-open-model-test (sdk/portalopenmodel.js)" node tests/portal_open_model_test.mjs
    else skip "portal-open-model-test" "node"; fi
    # the FileChooser portal's dialog: the app's glob filters (Chromium's "*.[pP][dD][fF]") and where it goes (sdk/portalfilemodel.js)
    if have node; then run "portal-file-model-test (sdk/portalfilemodel.js)" node tests/portal_file_model_test.mjs
    else skip "portal-file-model-test" "node"; fi
    # a Chromium-family browser's profiles from its own Local State (untrusted) and the profile an activity or display picks
    if have node; then run "browser-profiles-test (sdk/browserprofilemodel.js)" node tests/browser_profiles_test.mjs
    else skip "browser-profiles-test" "node"; fi
    # (0.8.8.8) a Linux app's global shortcuts: the sheet's rows, the combination a key names, what is refused (sdk/globalshortcutsmodel.js)
    if have node; then run "global-shortcuts-model-test (sdk/globalshortcutsmodel.js)" node tests/global_shortcuts_model_test.mjs
    else skip "global-shortcuts-model-test" "node"; fi
    # (#310) the person's app shortcuts: which combinations, what a stored list may hold, which app a binding means now, the wiring (sdk/appshortcutsmodel.js)
    if have node; then run "app-shortcuts-model-test (sdk/appshortcutsmodel.js)" node tests/app_shortcuts_model_test.mjs
    else skip "app-shortcuts-model-test" "node"; fi
    # (0.8.8.8) a Linux app's ScreenCast chooser: what is offered, one or several, what lord-server gets (sdk/screencastmodel.js)
    if have node; then run "screencast-model-test (sdk/screencastmodel.js)" node tests/screencast_model_test.mjs
    else skip "screencast-model-test" "node"; fi
    # (in development) the capture indicator by the clock: its glyph, one row per app, what Stop and Turn off do (sdk/capturemodel.js)
    if have node; then run "capture-model-test (sdk/capturemodel.js)" node tests/capture_model_test.mjs
    else skip "capture-model-test" "node"; fi
    # (0.8.8.8) Linux apps' tray icons: which show, a dbusmenu layout as the SDK's menu, where it opens (sdk/traymodel.js)
    if have node; then run "tray-model-test (sdk/traymodel.js)" node tests/tray_model_test.mjs
    else skip "tray-model-test" "node"; fi
    # (0.8.9.6.2) style packs and app skins: the checks, the switches per part, Files' view model (docs/THEMES-GUIDE.md)
    if have node; then run "appskin-test (sdk/appskinmodel.js, apps/files/skinmodel.js, apps/settings/skinmodel.js)" node tests/appskin_test.mjs; fi
    # (0.8.8.8) SVG icons of Linux apps: PNG as it is, SVG at the size shown, symbolic ones in the bar's color (sdk/iconsrc.js)
    if have node; then run "iconsrc-test (sdk/iconsrc.js)" node tests/iconsrc_test.mjs
    else skip "iconsrc-test" "node"; fi
    # (0.8.8.8) a trigger tried on a sample line, for its sheet in Settings (apps/terminal/triggers.js)
    if have node; then run "terminal-triggers-test (apps/terminal/triggers.js)" node tests/terminal_triggers_test.mjs
    else skip "terminal-triggers-test" "node"; fi
    # (0.8.8.8) "Send text at start" runs its last line too; the tags as one field (apps/terminal/profilefields.js)
    if have node; then run "terminal-profilefields-test (apps/terminal/profilefields.js)" node tests/terminal_profilefields_test.mjs
    else skip "terminal-profilefields-test" "node"; fi
    # Preferences: profiles as a file (export all, by tag, selected; import with its checks) and the ssh form over a command
    if have node; then run "terminal-profilexport-test (apps/terminal/profilexport.js)" node tests/terminal_profilexport_test.mjs; fi
    if have node; then run "terminal-sshform-test (apps/terminal/sshform.js)" node tests/terminal_sshform_test.mjs; fi
    # (0.8.10) Duplicate Connection / Duplicate Tab: the tab menu for ssh, local and dead-master tabs (apps/terminal/dupmodel.js)
    if have node; then run "terminal-dup-test (apps/terminal/dupmodel.js)" node tests/terminal_dup_test.mjs
    else skip "terminal-dup-test" "node"; fi
    # (0.8.8.6) Monitor → Memory: the processes grouped by app (apps/monitor/memtop.js)
    if have node; then run "monitor-memtop-test (apps/monitor/memtop.js)" node tests/monitor_memtop_test.mjs
    else skip "monitor-memtop-test" "node"; fi
    # (0.8.10) Monitor's charts: the QuickJS-friendly drawArea draws the same pixels as the per-pixel one (apps/monitor/draw.js)
    if have node; then run "monitor-draw-test (apps/monitor/draw.js)" node tests/monitor_draw_test.mjs
    else skip "monitor-draw-test" "node"; fi
    # (0.8.9.6) Monitor → Processes: Grouped, the steady list, who started it and the origin badges (apps/monitor/procgroupmodel.js)
    if have node; then run "monitor-procgroup-test (apps/monitor/procgroupmodel.js, seal.js)" node tests/monitor_procgroup_test.mjs
    else skip "monitor-procgroup-test" "node"; fi
    # (0.8.10) Monitor → Processes kept from one list to the next: the same groups, rows and statistics as before
    # (apps/monitor/procgroupmodel.js groupTracker, topProcs, holdTop; procstatsmodel.js; sightmodel.js)
    if have node; then run "monitor-tracker-test (apps/monitor/procgroupmodel.js, procstatsmodel.js, sightmodel.js)" node tests/monitor_tracker_test.mjs
    else skip "monitor-tracker-test" "node"; fi
    # (Machines to 100 %) a running machine's own disk and network numbers on its row (apps/monitor/vmiomodel.js)
    if have node; then run "monitor-vmio-test (apps/monitor/vmiomodel.js)" node tests/monitor_vmio_test.mjs
    else skip "monitor-vmio-test" "node"; fi
    # (0.8.6) LordBench's model (apps/sysinfo/perf.js): references, verdicts, comparisons
    if have node; then run "sysinfo-perf-test (apps/sysinfo/perf.js)" node tests/sysinfo_perf_test.mjs
    else skip "sysinfo-perf-test" "node"; fi
    # (0.8.7) community hardware reports: the schema, Share on GitHub (apps/sysinfo/share.js), the workflow's
    # checks (tools/hwreport/lib.mjs), the catalogue and its snapshot, the Compatibility panel's community data
    if have node; then run "hwreport-test (tools/hwreport, apps/sysinfo/share.js)" node tests/hwreport_test.mjs
    else skip "hwreport-test" "node"; fi
    # (0.8.7) Store → Updates' names for LordOS's data packages (apps/store/syspkg.js): lordos-hwdata as a dated list
    if have node; then run "store-syspkg-test (apps/store/syspkg.js)" node tests/store_syspkg_test.mjs
    else skip "store-syspkg-test" "node"; fi
    # (0.8.8.4, #37) the Store's search (apps/store/search.js): words in any order, joined or apart, accents, keywords
    if have node; then run "store-search-test (apps/store/search.js)" node tests/store_search_test.mjs
    else skip "store-search-test" "node"; fi
    # (after 0.8.9.5) the Store's installed apps by package system (apps/store/installedmodel.js): the filters, the systems
    if have node; then run "store-installed-test (apps/store/installedmodel.js)" node tests/store_installed_test.mjs
    else skip "store-installed-test" "node"; fi
    # (after 0.8.9.5) Store → Apps LordOS, LordOS's own store (apps/store/lordosmodel.js, assets/store/lordos-apps.json)
    if have node; then run "optional-apps-test (sdk/optionalappsmodel.js, the optional apps' manifests, cards and packages)" node tests/optional_apps_test.mjs
    else skip "optional-apps-test" "node"; fi
    if have node; then run "store-lordos-test (apps/store/lordosmodel.js)" node tests/store_lordos_test.mjs
    else skip "store-lordos-test" "node"; fi
    if have node; then run "pim-locked-test (sdk/pimlockmodel.js: Calendar and Reminders with the keyring locked, QA RC2-03)" node tests/pim_locked_test.mjs
    else skip "pim-locked-test" "node"; fi
    # (0.8.7) what the live ISO opens by itself, the "Check this computer" boot entry and the menu's height
    if have node; then run "livestart-test (sdk/livestart.js, the ISO's boot menu)" node tests/livestart_test.mjs
    else skip "livestart-test" "node"; fi
    # (0.8.5) Settings → Displays' arrangement (sdk/displaylayout.js): numbers, magnetic snap, valid drops
    if have node; then run "display-layout-test (sdk/displaylayout.js)" node tests/display_layout_test.mjs
    else skip "display-layout-test" "node"; fi
    # (0.8.6) runtime/index.js's skip of unchanged styles sends the same lord.* calls as without it
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "runtime-props-test (runtime/index.js)" node tests/runtime_props_test.mjs
        # (#234) a mouse's back and forward buttons: a navigate event for the native window under the pointer
        run "navbuttons-test (runtime/events.js, sdk/navmodel.js)" node tests/navbuttons_test.mjs
    else skip "runtime-props-test" "node and the repository's node_modules (npm install)"; fi
    # (0.8.8.3, #20) ScrollView's resetKey: a new page starts at the top, the same one keeps its place
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "scrollview-reset-test (sdk/components.jsx)" node tests/scrollview_reset_test.mjs
    else skip "scrollview-reset-test" "node and the repository's node_modules (npm install)"; fi
    # (0.8.8.6) ❖⇧4 over a sheet: the selection is in the capture layer, above every other, and a press on it closes nothing
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "capture-layer-test (sdk/components.jsx, sdk/layers.js)" node tests/capture_layer_test.mjs
    else skip "capture-layer-test" "node and the repository's node_modules (npm install)"; fi
    # (0.8.8.8) only the theme's ThemeProvider tells Linux apps (the portal) and isolated apps the desktop's colors, so a
    # nested one (Notes' light paper) can't flip the color scheme back and forth (Chrome's profile picker flickered)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "theme-portal-scene (sdk/theme.js ThemeProvider)" node tests/textfield_menu_test.mjs theme_portal_scene.mjs
    else skip "theme-portal-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.8.8) text fields: a right click keeps the caret and opens Undo…Select All, Ctrl+Z/Ctrl+Shift+Z, a triple click
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "textfield-menu-test (sdk/components.jsx TextInput, TextArea)" node tests/textfield_menu_test.mjs
    else skip "textfield-menu-test" "node and the repository's node_modules (npm install)"; fi
    # (#238) Notes' storage over a real temporary home: the format, titles, geometry, attachments (odd names, links,
    # folders, a huge file) and what a link or image may reach (file://, javascript:, absolute paths, ..); writes stay in ~/Notes
    # (0.8.9.6.2) Notes' pure logic: the rescan merge, the widget catalog's pick list, placing a note on a display, import
    if have node; then run "notes-model-test (apps/notes/notesmodel.js)" node tests/notes_model_test.mjs; else skip "notes-model-test" node; fi
    # (0.8.9.6.2) Notes' editor rows: wrapped as drawn (no row wider than the editor), the caret and clicks, the line cache
    if have node; then run "notes-wrap-test (apps/notes/wrapmodel.js)" node tests/notes_wrap_test.mjs; else skip "notes-wrap-test" node; fi
    if have node && [ -d ../node_modules/esbuild ]; then run "notes-store-test (apps/notes/store.js, links.js)" node tests/notes_store_test.mjs
    else skip "notes-store-test" "node and the repository's node_modules (npm install)"; fi
    if have node; then run "sysopen-untrusted-test (sdk/runscode.js: attachments that would run never reach a Linux app)" node tests/sysopen_untrusted_test.mjs; else skip "sysopen-untrusted-test" node; fi
    if have node && [ -d ../node_modules/esbuild ]; then run "defaults-opener-test (sdk/defaults.js, sysopen.js: an archive or other application/ type is never the PDF viewer's)" node tests/defaults_opener_test.mjs
    else skip "defaults-opener-test" "node and the repository's node_modules (npm install)"; fi
    # (0.8.8.8, #117) Notes: Edit and Format menus and the editor's right-click menu send the editor's own keys
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "notes-editor-scene (apps/notes/NoteEditor.jsx, editmenu.js)" node tests/textfield_menu_test.mjs notes_editor_scene.mjs
        # (QA Round 12, NC-1) the clipboard panel's full view over Notes: a click on a row selects it, Paste pastes at the
        # caret and what is typed next goes after it, not to the end of the note's first line
        run "notes-clip-scene (sdk/clipboard.js full panel over apps/notes/NoteEditor.jsx)" node tests/textfield_menu_test.mjs notes_clip_scene.mjs
        # (#169) Notes' reading view keeps a paragraph's line breaks, as the editor shows them (sdk/markdown.jsx breaks)
        run "notes-breaks-scene (sdk/markdown.jsx breaks, apps/notes)" node tests/textfield_menu_test.mjs notes_breaks_scene.mjs
        # (#166) Screenshots' markup editor: New Screenshot and Ctrl+N bring the capture panel back, the editor staying open
        run "screenshots-newcapture-scene (apps/screenshots/editor.jsx)" node tests/textfield_menu_test.mjs screenshots_newcapture_scene.mjs
        # (#252) Screenshots with several displays: Print Screen copies the main display's capture, a thumbnail per display
        # inside it, the markup editor inside one display (side by side, main listed second; another above-left at 200 %)
        run "screenshots-displays-scene (apps/screenshots/index.jsx)" node tests/textfield_menu_test.mjs screenshots_displays_scene.mjs
        # (ws170 QA BUG-31) a web app's right-click menu closes with its app's last window (lord-web keeps running)
        run "webapp-menu-orphan-scene (sdk/hardware.jsx WebAppMenu)" node tests/textfield_menu_test.mjs webapp_menu_orphan_scene.mjs
        # (ws170 QA BUG-28) the selection's overlays closed from elsewhere end it: Space, C and T reach a field again
        run "screenshots-overlay-close-scene (apps/screenshots/index.jsx)" node tests/textfield_menu_test.mjs screenshots_overlay_close_scene.mjs
        # the Screenshots toolbar: modes, the primary button, the Options menu and its choices saved in settings
        run "screenshots-toolbar-scene (apps/screenshots/toolbar.jsx)" node tests/textfield_menu_test.mjs screenshots_toolbar_scene.mjs
        run "display-off-scene (apps/settings/Displays.jsx, sdk/hardware.jsx setDisplayOn: one display off, 15 s to keep it, #406)" node tests/textfield_menu_test.mjs display_off_scene.mjs
        run "screenshots-keys-scene (apps/screenshots/index.jsx: whose keys while the toolbar shows, #554)" node tests/textfield_menu_test.mjs screenshots_keys_scene.mjs
        # (#200) Backups: Choose… for the destination (no Cloud folder) and the exclusions (inside home), typing still works
        run "backup-pickers-scene (apps/backup/index.jsx, FilePicker cloud={false})" node tests/textfield_menu_test.mjs backup_pickers_scene.mjs
        # (Mail roadmap stage 1) Mail's window over a made-up lord-maild, its Settings window, and the 10,000-message list
        run "mail-window-scene (apps/mail/Main.jsx, Settings.jsx)" node tests/textfield_menu_test.mjs mail_window_scene.mjs
        run "mail-layout-scene (apps/mail/layoutmodel.js, Splitter.jsx, Grid.jsx: resizable panes, the hidden folder pane, the grid)" node tests/textfield_menu_test.mjs mail_layout_scene.mjs
        run "mail-fluid-scene (apps/mail/Main.jsx, actionmodel.js: delete, archive and the marks shown before the server answers, a refusal put back and said)" node tests/textfield_menu_test.mjs mail_fluid_scene.mjs
        run "mail-list10k-scene (apps/mail/List.jsx)" node tests/textfield_menu_test.mjs mail_list10k_scene.mjs
        # (0.8.10) a menu button at the bottom of an isolated app's window (Mail's "…" under the rail) opens upward
        run "menu-flip-scene (sdk/controls.jsx MenuButton)" node tests/textfield_menu_test.mjs menu_flip_scene.mjs
        # (Mail roadmap stage 2) compose: rich text, Undo send, schedule send, the Scheduled folder, signatures, templates, spelling
        run "mail-compose-scene (apps/mail/Compose.jsx, RichEditor.jsx, Scheduled.jsx, SettingsWrite.jsx)" node tests/textfield_menu_test.mjs mail_compose_scene.mjs
        # (0.8.10) the compose ribbon: the one-row bar, the classic ribbon with tabs and groups, Markdown mode, the options
        run "mail-ribbon-scene (apps/mail/ribbon/Ribbon.jsx, core.jsx, Compose.jsx)" node tests/textfield_menu_test.mjs mail_ribbon_scene.mjs
        # (0.8.9.6.4~ws196) a second press in Mail's body took the keys from it: Backspace, Delete and typing over a selection
        run "mail-editor-keys-scene (sdk/components.jsx keepTextFocus, apps/mail/RichEditor.jsx, BodyEditor.jsx)" node tests/textfield_menu_test.mjs mail_editor_keys_scene.mjs
        # (the compose ribbon) tables in Mail's rich text editor, the new formats, the format painter and a picture's description
        run "mail-editor-table-scene (apps/mail/RichEditor.jsx, richdoc.js)" node tests/textfield_menu_test.mjs mail_editor_table_scene.mjs
        # a draft never loses text: the copy on this computer, the server, a failed save, closing, what Mail offers when it opens
        run "mail-draft-scene (apps/mail/Compose.jsx, Recovered.jsx, draftstore.js)" node tests/textfield_menu_test.mjs mail_draft_scene.mjs
        run "mail-draw-scene (apps/mail/DrawCanvas.jsx, ribbon/draw.jsx: the drawing canvas)" node tests/textfield_menu_test.mjs mail_draw_scene.mjs
        run "mail-merge-scene (apps/mail/MailMerge.jsx, ribbon/merge.jsx: the mail merge sheet)" node tests/textfield_menu_test.mjs mail_merge_scene.mjs
        # (#231) Backups' restore browser: a file's icon isn't an empty check box, a long name ends with … on Restore
        run "backup-restore-scene (apps/backup/index.jsx, sdk Button)" node tests/textfield_menu_test.mjs backup_restore_scene.mjs
        # an app of its own process that can't open (the session's runtime folder is gone) says why, and never runs in the desktop instead
        run "isolated-launch-scene (sdk/isolatedlaunch.js)" node tests/textfield_menu_test.mjs isolated_launch_scene.mjs
    else skip "notes-editor-scene" "node and the repository's node_modules (npm install)"; fi
    # a password TextInput: the eye shows it and keeps the focus, copies nothing, hides on blur; ⇪ follows Caps Lock
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "password-field-scene (sdk/components.jsx TextInput secure)" node tests/textfield_menu_test.mjs password_field_scene.mjs
    else skip "password-field-scene" "node and the repository's node_modules (npm install)"; fi
    # (#205) the clipboard's Snippets tab: search, paste, From clipboard, Save as snippet, reorder, delete, no password kept
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "clipboard-snippets-scene (sdk/clipboard.js FullPanel, sdk/snippetsmodel.js)" node tests/textfield_menu_test.mjs clipboard_snippets_scene.mjs
    else skip "clipboard-snippets-scene" "node and the repository's node_modules (npm install)"; fi
    # every password surface LordOS draws is protected (black in captures): password fields, the keyring and polkit prompts
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "password-protect-scene (TextInput secure, KeyringPrompt, PolkitPrompt)" node tests/textfield_menu_test.mjs password_protect_scene.mjs
    else skip "password-protect-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.5, docs/MAIN-THREAD.md) <Toggle pending> and <Button pending> answer the press before the action, flip back on a
    # failure; useTrackedSettings renders only for the keys read; ThemeProvider keeps equal tokens; sortByName's order
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "pending-scene (sdk/components.jsx Toggle/Button pending, sdk/settings.js, sdk/theme.js, sdk/collate.js)" node tests/textfield_menu_test.mjs pending_scene.mjs
    else skip "pending-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.8.8) the ScreenCast chooser: the app's name, the pictures, Share only with a pick, Cancel, the app closing it (sdk/screencast.jsx)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "screencast-scene (sdk/screencast.jsx)" node tests/textfield_menu_test.mjs screencast_scene.mjs
    else skip "screencast-scene" "node and the repository's node_modules (npm install)"; fi
    # LordOS Studio's ways in: the capture panel's Mic Mode entry with the microphone only (no preview), Video effects
    # with the camera, the LordOS Studio app's window and its launcher listing (sdk/capturestatus.jsx, sdk/studio.jsx)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "capture-studio-scene (sdk/capturestatus.jsx, sdk/studio.jsx, apps/studio)" node tests/textfield_menu_test.mjs capture_studio_scene.mjs
    else skip "capture-studio-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.10) the capture pill over a Linux app's own full screen: 3 s when a capture starts or the full screen begins,
    # back at the top edge, gone otherwise (direct scanout); a LordOS full screen keeps it (sdk/capturestatus.jsx CaptureCorner)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "capture-fspill-scene (sdk/capturestatus.jsx CaptureCorner over a Linux full screen)" node tests/textfield_menu_test.mjs capture_fspill_scene.mjs
    else skip "capture-fspill-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.8.8) the Store's "Add from an address" sheet: https only, the origin lord-web read, Install sends no URL
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "webapps-sheet-scene (apps/store/addweb.js)" node tests/textfield_menu_test.mjs webapps_sheet_scene.mjs
    else skip "webapps-sheet-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.8.8) Get of a web app without lordos-web: the engine's plan and sizes, the package job, then the app with no click
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "webapps-get-scene (apps/store/getweb.js)" node tests/textfield_menu_test.mjs webapps_get_scene.mjs
    else skip "webapps-get-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.6.2) Settings → Web apps → Refresh icon: busy, then the icon or the reason, one closed log line per failure
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "webapps-icon-settings-scene (apps/settings/WebApps.jsx)" node tests/textfield_menu_test.mjs webapps_icon_settings_scene.mjs
        run "webapps-restart-settings-scene (Restart, Force Quit, Restart web apps engine)" node tests/textfield_menu_test.mjs webapps_restart_settings_scene.mjs
        run "window-sheet-scene (sdk/layers.js WindowSheet: an app's sheet stays in its window)" node tests/textfield_menu_test.mjs window_sheet_scene.mjs
    else skip "webapps-icon-settings-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.8.9) the trademark notice of the Store's Web apps section and of each web app's page
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "store-trademark-scene (apps/store/trademark.js)" node tests/textfield_menu_test.mjs store_trademark_scene.mjs
        run "battery-settings-scene (apps/settings/Battery.jsx)" node tests/textfield_menu_test.mjs battery_settings_scene.mjs
        # Sentinela (docs/SENTINELA.md): a rule's desktop notification with the closed actions, and its Settings page
        run "sentinela-notify-scene (sdk/sentinela.js)" node tests/textfield_menu_test.mjs sentinela_notify_scene.mjs
        # (QA of 0.8.9.6.2) a banner whose time is up stays in the centre with its buttons and its icon
        run "notify-expiry-scene (sdk/notify.js)" node tests/textfield_menu_test.mjs notify_expiry_scene.mjs
        # (GitHub #690) an alarm that rings always has its Stop on the screen, also with Clock's notifications denied or quiet
        run "alarms-ring-scene (sdk/alarms.js)" node tests/textfield_menu_test.mjs alarms_ring_scene.mjs
        run "sentinela-settings-scene (apps/settings/Sentinela.jsx)" node tests/textfield_menu_test.mjs sentinela_settings_scene.mjs
    else skip "store-trademark-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.5) the Store's long lists load their next page near the end of the scroll
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "store-endless-scene (apps/store/endless.js)" node tests/textfield_menu_test.mjs store_endless_scene.mjs
    else skip "store-endless-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.5) a Store card's one-line texts end in an ellipsis, never cut through a letter
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "store-card-scene (apps/store/ui.js)" node tests/textfield_menu_test.mjs store_card_scene.mjs
    else skip "store-card-scene" "node and the repository's node_modules (npm install)"; fi
    # (after 0.8.9.5) an origin's second column: Installed first, then its categories; the general Installed page's filters
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "store-origin-scene (apps/store/origincol.js)" node tests/textfield_menu_test.mjs store_origin_scene.mjs
    else skip "store-origin-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.8.8) Tab between the SDK's controls, the focus ring, Space and Enter, the arrows, a press that ends the focus (sdk/focus.js)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "focus-scene-test (sdk/focus.js, sdk/components.jsx, sdk/controls.jsx)" node tests/focus_scene_test.mjs
    else skip "focus-scene-test" "node and the repository's node_modules (npm install)"; fi
    # (0.8.8.8) the List, the Table, Tabs, Dropdown, RadioGroup, a Popover's focus and the wheel on a Slider, from the keys
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "list-scene (sdk/lists.jsx, sdk/controls.jsx)" node tests/focus_scene_test.mjs list_scene.mjs
    else skip "list-scene" "node and the repository's node_modules (npm install)"; fi
    # (security scan 0.8.9.6.3, F1/F2) in a lent window, an agent's keys never change a final Segmented, Settings pop-up,
    # Dropdown or menu item (the mark on the focusable node; a list opened by the person's pointer never chooses its key)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "launch-gate-scene (sdk/windows.js agentLaunchRefused: a person-only app never opens from an agent's input)" node tests/focus_scene_test.mjs launch_gate_scene.mjs
        run "hands-final-keys-scene (sdk/components.jsx Segmented, sdk/controls.jsx, apps/settings/ui.jsx PopUp, sdk/focus.js agentRefused)" node tests/focus_scene_test.mjs hands_final_keys_scene.mjs
        run "hands-scope-scene (sdk/handsscope.js: a person-only surface's sheets, dialogs and lists are person-only too; QA 2026-12-13)" node tests/focus_scene_test.mjs hands_scope_scene.mjs
        run "modal-sheet-scene (QA Round 15 ED-1: a window's sheet keeps Tab; nothing behind it takes Space or Enter)" node tests/focus_scene_test.mjs modal_sheet_scene.mjs
    else skip "hands-final-keys-scene" "node and the repository's node_modules (npm install)"; fi
    # (security) a key typed while another window, a full-screen window's neighbour or a system prompt has the keyboard
    # never reaches a virtual machine's guest (wm.hasKeyboard, AppHost, apps/machines/model.js guestKeys)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "vm-keys-scene (sdk/components.jsx AppHost, sdk/windows.js hasKeyboard, apps/machines guestKeys)" node tests/focus_scene_test.mjs vm_keys_scene.mjs
    else skip "vm-keys-scene" "node and the repository's node_modules (npm install)"; fi
    # (ws170 QA MEJORA-1) a TextInput's first selection (Files' rename: the name without its extension)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "textinput-select-scene (sdk/components.jsx TextInput select, apps/files/names.js renameSelection)" node tests/focus_scene_test.mjs textinput_select_scene.mjs
    else skip "textinput-select-scene" "node and the repository's node_modules (npm install)"; fi
    # (ws170 QA BUG-20) an input method's commit and the key that ended the syllable, in one turn, both reach a field
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "ime-commit-scene (sdk/components.jsx TextInput: 가 then Space is \"가 \")" node tests/focus_scene_test.mjs ime_commit_scene.mjs
    else skip "ime-commit-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.8.8) menus from the keyboard in both themes: arrows, type-ahead, submenus, the hover pause, F10 and ⌥ alone
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "menu-keys-test (themes/default Menu, themes/classic Menu, sdk/shortcuts.js)" node tests/menu_keys_test.mjs
    else skip "menu-keys-test" "node and the repository's node_modules (npm install)"; fi
    # (0.8.8.6, #48) Classic's power menu: a click on Lock Screen or Switch User reaches the session
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "classic-startmenu-power-test (themes/classic StartMenu)" node tests/classic_startmenu_power_test.mjs
    else skip "classic-startmenu-power-test" "node and the repository's node_modules (npm install)"; fi
    # (#210) Classic's start menu by category: the groups and counts, mouse and keyboard, RTL, the remembered view
    if have node; then run "app-groups-model-test (sdk/appgroupsmodel.js)" node tests/app_groups_model_test.mjs; fi
    if have node; then run "android-model-test (sdk/androidmodel.js, Android apps: launcher, icons, titles, loading, Store)" node tests/android_model_test.mjs; fi
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "classic-startmenu-categories-scene (themes/classic StartMenu, sdk/appgroupsmodel.js)" node tests/classic_startmenu_power_test.mjs classic_startmenu_categories_scene.mjs
    else skip "classic-startmenu-categories-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.6.3) Classic's start menu shows the person's photo from Settings → Users (useSelfAccount), else initials
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "classic-startmenu-photo-scene (themes/classic StartMenu, sdk/system.js useSelfAccount)" node tests/classic_startmenu_power_test.mjs classic_startmenu_photo_scene.mjs
    else skip "classic-startmenu-photo-scene" "node and the repository's node_modules (npm install)"; fi
    # (#159) a mouse's back and forward buttons go to the Linux app, never to the desktop's own press handlers
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "side-buttons-test (runtime/events.js)" node tests/side_buttons_test.mjs
    else skip "side-buttons-test" "node and the repository's node_modules (npm install)"; fi
    # (0.8.8.6, #58) what the bar shows: Flow's Control Center tiles, the output list, the clock's calendar
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "menubar-test (themes/default ControlCenter, NotificationCenter, MenuBars on every display, sdk/soundoutputs.js)" node tests/menubar_test.mjs
        run "menubar-displays-scene (themes/default MenuBar on every display, its drawn magnifier, #589)" node tests/menubar_test.mjs menubar_displays_scene.mjs
    else skip "menubar-test" "node and the repository's node_modules (npm install)"; fi
    # (0.8.10) full screen in its own desktop over the real SDK stores: the strip, the count, names, restore positions,
    # the Overview, the Window menu, ❖⌃F, Esc, every way out, the setting off
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "fullscreen-desktops-scene (sdk/windows.js transientDesktops, sdk/desktops.js, sdk/overview.jsx, sdk/windowmenu.js)" node tests/menubar_test.mjs fullscreen_desktops_scene.mjs
        # (phase C) a Linux window's own full screen in a desktop of its own: wayland.js's events, parking, away, the ×
        run "fullscreen-linux-scene (sdk/wayland.js fullscreen, sdk/windows.js linuxFullscreenDesktop)" node tests/menubar_test.mjs fullscreen_linux_scene.mjs
    else skip "fullscreen-desktops-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.8.8, #99) Files' column view: a tagged item shows its tag dots after the name, as the list view does;
    # (#133) every column down the chain is drawn, none dropped to make room
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "files-colview-scene (apps/files/views.jsx ColumnView)" node tests/menubar_test.mjs files_colview_scene.mjs
    else skip "files-colview-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.6) Monitor → Processes grouped: the groups, a hover summary, Quit All on a snapshot, a child's Quit, the badges,
    # the chain and the held order
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "monitor-grouped-scene (apps/monitor/Processes.jsx)" node tests/menubar_test.mjs monitor_grouped_scene.mjs
    else skip "monitor-grouped-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.6) Monitor → Processes: opening a group of 300 programs draws only the rows in sight, a few per pass, within
    # a frame (the desktop froze for a second), and a redraw keeps the rows whose values didn't change
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "monitor-freeze-scene (sdk/lists.jsx Table sight, apps/monitor/Processes.jsx)" node tests/menubar_test.mjs monitor_freeze_scene.mjs
    else skip "monitor-freeze-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.10.5) what LordOS notes down by itself as windows open and move (their places, the session's list) draws nothing:
    # each window opened drew the whole desktop again twice, a late frame for the new window on a busy computer
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "settings-quiet-scene (sdk/settings.js useSettings, useTrackedSettings)" node tests/menubar_test.mjs settings_quiet_scene.mjs
    else skip "settings-quiet-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.10.5) what one refresh of Monitor changes, tab by tab: only the texts whose number changed and the charts'
    # pictures (the whole tab was drawn again four times a second), and nothing while it is minimized
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "monitor-refresh-scene (apps/monitor/live.js, Chart.jsx, sdk/lists.jsx cells)" node tests/menubar_test.mjs monitor_refresh_scene.mjs
    else skip "monitor-refresh-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.6) Get Info's Description and Investigate with Alma: only on the click, the closed actions, Blocklist asks first
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "monitor-describe-scene (apps/monitor/Describe.jsx)" node tests/menubar_test.mjs monitor_describe_scene.mjs
    else skip "monitor-describe-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.6.2) Files with every region a theme may draw replaced by a stub: the actions go through Files' own checks
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "files-skin-scene (apps/files regions, sdk/appskins.jsx)" node tests/menubar_test.mjs files_skin_scene.mjs
    else skip "files-skin-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.6.2) Settings with its sidebar and home page replaced by stubs: each page stays Settings' own
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "settings-skin-scene (apps/settings regions, sdk/appskins.jsx)" node tests/menubar_test.mjs settings_skin_scene.mjs
        run "appearance-bar-scene (apps/settings/Appearance.jsx: the picked style and Apply under the page)" node tests/menubar_test.mjs appearance_bar_scene.mjs
        # (GitHub #690) what would silence LordOS's own warnings is the person's to press, and the page says which ones
        run "notify-final-scene (apps/settings/Notifications.jsx)" node tests/menubar_test.mjs notify_final_scene.mjs
        run "appearance-unsaved-scene (QA Round 12 TL-1: Apply asks before a switch would lose unsaved work; Switch anyway is the person's)" node tests/menubar_test.mjs appearance_unsaved_scene.mjs
    else skip "settings-skin-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.6.2) the Terminal with its tab bar, status bar and context menu stubbed: no skin action types into a session
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "terminal-skin-scene (apps/terminal regions, sdk/appskins.jsx)" node tests/menubar_test.mjs terminal_skin_scene.mjs
        run "terminal-prefs-scene (apps/terminal/Preferences.jsx: Other Actions, the Form | Command switch)" node tests/textfield_menu_test.mjs terminal_prefs_scene.mjs
    else skip "terminal-skin-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.6.2) the Text Editor with its toolbar, tabs, status bar and context menu stubbed: the text is never a skin's
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "editor-skin-scene (apps/editor regions, sdk/appskins.jsx)" node tests/menubar_test.mjs editor_skin_scene.mjs
    else skip "editor-skin-scene" "node and the repository's node_modules (npm install)"; fi
    # (QA Round 15, TL-1 check) the Text Editor's unsaved text across a live change of language (LocaleRoot remounts)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "editor-locale-scene (sdk/index.js carryAcrossRemount: unsaved text kept across a language change)" node tests/menubar_test.mjs editor_locale_scene.mjs
    else skip "editor-locale-scene" "node and the repository's node_modules (npm install)"; fi
    # (TL-1 follow-up) the other apps' unsaved work across a live change of language and a theme switch: PDF annotations,
    # a Photos edit, a contact, an event and a compose window (isolated apps: runtime/app-host.js), a Databases form
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "pdf-carry-model-test (apps/pdf/carrymodel.js: order, password fields never through the file)" node tests/pdf_carry_model_test.mjs
        run "pdf-carry-scene (apps/pdf/carrymodel.js: annotations kept across a language change and a theme switch; closing asks)" node tests/menubar_test.mjs pdf_carry_scene.mjs
        run "photos-carry-scene (apps/photos/carrymodel.js: an edit kept across a language change and a theme switch, also minimized; closing asks)" node tests/menubar_test.mjs photos_carry_scene.mjs
        run "pim-carry-scene calendar (apps/calendar: an event being edited kept across a language change)" env PIM_APP=calendar node tests/menubar_test.mjs pim_carry_scene.mjs
        run "pim-carry-scene contacts (apps/contacts: a contact being edited kept across a language change)" env PIM_APP=contacts node tests/menubar_test.mjs pim_carry_scene.mjs
        # QA 0.8.10.2 RC2 Low findings: About's Android credit, Disk Formats' Store pages, Calendar/Reminders with the keyring locked
        run "rc2-low-scene (RC2-01 About Android credit, RC2-02 Disk Formats name/size/text, RC2-03 PIM keyring locked note)" node tests/menubar_test.mjs rc2_low_scene.mjs
        run "mail-compose-carry-scene (apps/mail/Compose.jsx: a compose window's text kept across a language change)" node tests/textfield_menu_test.mjs mail_compose_carry_scene.mjs
        run "databases-carry-scene (apps/databases/connect.jsx: a connection form's edits kept across a language change)" node tests/menubar_test.mjs databases_carry_scene.mjs
    else skip "pdf-carry-scene, photos-carry-scene, pim-carry-scene, mail-compose-carry-scene, databases-carry-scene" "node and the repository's node_modules (npm install)"; fi
    # (QA Round 15, SH-3) a share to Android the person started wakes a paused Android and never starts a stopped one
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "android-share-wake-scene (sdk/androidsharepick.jsx, sdk/androidshare.js: the share keeps Android awake)" node tests/menubar_test.mjs android_share_wake_scene.mjs
        run "android-offer-scene (sdk/androidsys.js, apps/settings/Android.jsx: Android offered only where it is, RC1-01)" node tests/menubar_test.mjs android_offer_scene.mjs
        run "android-entries-scene (sdk/androidwatch.js: Settings, the launcher, the Dock and the Store follow Android's entries, R5)" node tests/menubar_test.mjs android_entries_scene.mjs
    else skip "android-share-wake-scene, android-offer-scene, android-entries-scene" "node and the repository's node_modules (npm install)"; fi
    # (Claude Security F1, 2026-12-21) Settings → Android's microphone is the person's at every Hands level, full included
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "android-mic-hands-scene (apps/settings/Android.jsx, sdk/androidsys.js setAndroidMic: never an agent's, nothing saved)" node tests/menubar_test.mjs android_mic_hands_scene.mjs
        run "android-volume-hands-scene (apps/settings/Android.jsx, sdk/androidsys.js setAndroidVolume: never an agent's, root's record)" node tests/menubar_test.mjs android_volume_hands_scene.mjs
        run "android-adb-hands-scene (Settings > Android > Debugging (adb): the person's only, with the password)" node tests/menubar_test.mjs android_adb_hands_scene.mjs
        # the computer's camera for Android apps (X23, docs/ANDROID-CAMERA.md): the same rule, the lend and the indicator
        run "android-camera-scene (apps/settings/Android.jsx, sdk/androidcam.js: never an agent's, lent and returned, the indicator)" node tests/menubar_test.mjs android_camera_scene.mjs
        # (0.8.10.3) removing Android leaves ~/Android (it holds the protected From LordOS): never moved, and the question says so
        run "android-remove-scene (apps/settings/Android.jsx: ~/Android stays, nothing shown or logged as an error)" node tests/menubar_test.mjs android_remove_scene.mjs
        # Android on the graphics card, and once without it when it doesn't finish starting (docs/ANDROID-GPU.md)
        run "android-net-scene (sdk/androidsys.js, apps/settings/Android.jsx: no network is said once, with what to do)" node tests/menubar_test.mjs android_net_scene.mjs
        run "android-gpu-scene (sdk/androidsys.js, apps/settings/Android.jsx: the card, the way back, what is remembered)" node tests/menubar_test.mjs android_gpu_scene.mjs
        run "mail-accounts-esc-scene (apps/mail/Setup.jsx: Escape closes the accounts sheet)" node tests/menubar_test.mjs mail_accounts_esc_scene.mjs
    else skip "android-mic-hands-scene, android-volume-hands-scene, android-remove-scene, android-gpu-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.6.2) the Store with its pages' list and toolbar stubbed: only listed pages open, installs stay the Store's
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "store-skin-scene (apps/store regions, sdk/appskins.jsx)" node tests/menubar_test.mjs store_skin_scene.mjs
    else skip "store-skin-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.10.3, #498) a package job's progress lines redraw the Store's progress box, not the whole Store
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "store-progress-scene (apps/store/debian.js: a progress line doesn't redraw the Store, #498)" node tests/menubar_test.mjs store_progress_scene.mjs
        run "store-held-scene (apps/store/debian.js: an update that can't be installed yet isn't counted or offered, and a line says why, #674)" node tests/menubar_test.mjs store_held_scene.mjs
        run "power-updating-scene (sdk/power.jsx: Restart and Shut Down while updates are installed)" node tests/menubar_test.mjs power_updating_scene.mjs
    else skip "store-progress-scene, store-held-scene, power-updating-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.6.2) Notes with every region a theme may draw stubbed (tests/app_skin_helpers.js)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "notes-skin-scene (apps/notes regions)" node tests/menubar_test.mjs notes_skin_scene.mjs
    else skip "notes-skin-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.6.2) Calculator with every region a theme may draw stubbed (tests/app_skin_helpers.js)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "calculator-skin-scene (apps/calculator regions)" node tests/menubar_test.mjs calculator_skin_scene.mjs
    else skip "calculator-skin-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.6.2) Photos with every region a theme may draw stubbed (tests/app_skin_helpers.js)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "photos-skin-scene (apps/photos regions)" node tests/menubar_test.mjs photos_skin_scene.mjs
    else skip "photos-skin-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.6.2) Player with every region a theme may draw stubbed (tests/app_skin_helpers.js)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "player-skin-scene (apps/player regions)" node tests/menubar_test.mjs player_skin_scene.mjs
    else skip "player-skin-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.6.2) Monitor with every region a theme may draw stubbed (tests/app_skin_helpers.js)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "monitor-skin-scene (apps/monitor regions)" node tests/menubar_test.mjs monitor_skin_scene.mjs
    else skip "monitor-skin-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.6.2) Clock with every region a theme may draw stubbed (tests/app_skin_helpers.js)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "clock-skin-scene (apps/clock regions)" node tests/menubar_test.mjs clock_skin_scene.mjs
    else skip "clock-skin-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.6.2) Screenshots with every region a theme may draw stubbed (tests/app_skin_helpers.js)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "screenshots-skin-scene (apps/screenshots regions)" node tests/menubar_test.mjs screenshots_skin_scene.mjs
    else skip "screenshots-skin-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.6.2) Disks with every region a theme may draw stubbed (tests/app_skin_helpers.js)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "disks-skin-scene (apps/disks regions)" node tests/menubar_test.mjs disks_skin_scene.mjs
    else skip "disks-skin-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.6.2) About with every region a theme may draw stubbed (tests/app_skin_helpers.js)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "about-skin-scene (apps/about regions)" node tests/menubar_test.mjs about_skin_scene.mjs
    else skip "about-skin-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.6.2) Help with every region a theme may draw stubbed (tests/app_skin_helpers.js)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "help-skin-scene (apps/help regions)" node tests/menubar_test.mjs help_skin_scene.mjs
    else skip "help-skin-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.6.2) Characters with every region a theme may draw stubbed (tests/app_skin_helpers.js)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "characters-skin-scene (apps/characters regions)" node tests/menubar_test.mjs characters_skin_scene.mjs
    else skip "characters-skin-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.6.2) Fonts with every region a theme may draw stubbed (tests/app_skin_helpers.js)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "fonts-skin-scene (apps/fonts regions)" node tests/menubar_test.mjs fonts_skin_scene.mjs
    else skip "fonts-skin-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.6.2) Logs with every region a theme may draw stubbed (tests/app_skin_helpers.js)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "logs-skin-scene (apps/logs regions)" node tests/menubar_test.mjs logs_skin_scene.mjs
    else skip "logs-skin-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.6.2) System Information with every region a theme may draw stubbed (tests/app_skin_helpers.js)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "sysinfo-skin-scene (apps/sysinfo regions)" node tests/menubar_test.mjs sysinfo_skin_scene.mjs
    else skip "sysinfo-skin-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.6.2) Backups with every region a theme may draw stubbed (tests/app_skin_helpers.js)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "backup-skin-scene (apps/backup regions)" node tests/menubar_test.mjs backup_skin_scene.mjs
    else skip "backup-skin-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.6.2) PDF Viewer with every region a theme may draw stubbed (tests/app_skin_helpers.js)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "pdf-skin-scene (apps/pdf regions)" node tests/menubar_test.mjs pdf_skin_scene.mjs
    else skip "pdf-skin-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.6.2) Force Quit with every region a theme may draw stubbed (tests/app_skin_helpers.js)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "forcequit-skin-scene (apps/forcequit regions)" node tests/menubar_test.mjs forcequit_skin_scene.mjs
    else skip "forcequit-skin-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.6.2) About App with every region a theme may draw stubbed (tests/app_skin_helpers.js)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "appabout-skin-scene (apps/appabout regions)" node tests/menubar_test.mjs appabout_skin_scene.mjs
    else skip "appabout-skin-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.6.2) Scanner with every region a theme may draw stubbed (tests/app_skin_helpers.js)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "scanner-skin-scene (apps/scanner regions)" node tests/menubar_test.mjs scanner_skin_scene.mjs
    else skip "scanner-skin-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.6.2) Voice Recorder with every region a theme may draw stubbed (tests/app_skin_helpers.js)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "recorder-skin-scene (apps/recorder regions)" node tests/menubar_test.mjs recorder_skin_scene.mjs
    else skip "recorder-skin-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.10.5) Voice Recorder's microphone: its settings window, the source a recording asks for, the one in use
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "recorder-mic-scene (apps/recorder/Settings.jsx, micmodel.js)" node tests/menubar_test.mjs recorder_mic_scene.mjs
    else skip "recorder-mic-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.10.6) the microphone and the camera in every app's settings window: what a person chooses, what an agent can't
    if have node; then run "source-model-test (sdk/sourcemodel.js)" node tests/source_model_test.mjs; fi
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "source-settings-scene (sdk/sourcepicker.jsx in Recorder, Camera, Screenshots, Studio, Personal Voice; Hands refused)" node tests/menubar_test.mjs source_settings_scene.mjs
    else skip "source-settings-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.6.2) Camera with every region a theme may draw stubbed (tests/app_skin_helpers.js)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "camera-skin-scene (apps/camera regions)" node tests/menubar_test.mjs camera_skin_scene.mjs
    else skip "camera-skin-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.6.2) LordOS Imager with every region a theme may draw stubbed (tests/app_skin_helpers.js)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "imager-skin-scene (apps/imager regions)" node tests/menubar_test.mjs imager_skin_scene.mjs
    else skip "imager-skin-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.6.2) Install LordOS with every region a theme may draw stubbed (tests/app_skin_helpers.js)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "installer-skin-scene (apps/installer regions)" node tests/menubar_test.mjs installer_skin_scene.mjs
    else skip "installer-skin-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.6.2) Databases with every region a theme may draw stubbed (tests/app_skin_helpers.js)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "databases-skin-scene (apps/databases regions)" node tests/menubar_test.mjs databases_skin_scene.mjs
    else skip "databases-skin-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.6.2) Machines with every region a theme may draw stubbed (tests/app_skin_helpers.js)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "machines-skin-scene (apps/machines regions)" node tests/menubar_test.mjs machines_skin_scene.mjs
    else skip "machines-skin-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.6.2) Cleaner with every region a theme may draw stubbed (tests/app_skin_helpers.js)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "cleaner-skin-scene (apps/cleaner regions)" node tests/menubar_test.mjs cleaner_skin_scene.mjs
    else skip "cleaner-skin-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.6.2) LordOS Studio with every region a theme may draw stubbed (tests/app_skin_helpers.js)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "studio-skin-scene (apps/studio regions)" node tests/menubar_test.mjs studio_skin_scene.mjs
    else skip "studio-skin-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.6.2) Remote Desk with every region a theme may draw stubbed (tests/app_skin_helpers.js)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "remote-desk-skin-scene (apps/remote-desk regions)" node tests/menubar_test.mjs remote-desk_skin_scene.mjs
    else skip "remote-desk-skin-scene" "node and the repository's node_modules (npm install)"; fi
    # (#218) Files: dragging in a folder of 2000 files draws only the ghost and the drop highlights, never the whole window
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "files-drag-scene (apps/files/dnd.jsx)" node tests/menubar_test.mjs files_drag_scene.mjs
    else skip "files-drag-scene" "node and the repository's node_modules (npm install)"; fi
    # (#303) Files' sidebar: Home among the Favorites, the sections' order, Remove from Sidebar, dragging to reorder,
    # the Trash's quick menu counted on the workers
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "files-sidebar-scene (apps/files/index.jsx sidebar, sidebarmodel.js, sdk/trashmenumodel.js)" node tests/menubar_test.mjs files_sidebar_scene.mjs
    else skip "files-sidebar-scene" "node and the repository's node_modules (npm install)"; fi
    # safes (docs/ENCRYPTED-DISKS.md): nothing of them without lord.safe; over the stand-in, the natives' contract, the
    # sheets with secret fields only, Passwords' list, and an AI agent's input refused
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "safes-files-scene (sdk/safe.js, safesheets.jsx, apps/files, apps/passwords/Safes.jsx)" node tests/menubar_test.mjs safes_files_scene.mjs
    else skip "safes-files-scene" "node and the repository's node_modules (npm install)"; fi
    # (#407 point 2) Files: each tab finds its list where it was left; another folder opens at the top
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "files-tabscroll-scene (apps/files/index.jsx, scrollmemo.js, sdk ScrollView resetTo)" node tests/menubar_test.mjs files_tabscroll_scene.mjs
    else skip "files-tabscroll-scene" "node and the repository's node_modules (npm install)"; fi
    # (#263) Files: a name already taken where an item is dragged asks; Replace trashes the one there first, Escape cancels
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "files-conflict-scene (apps/files/conflicts.js, dialogs.jsx)" node tests/menubar_test.mjs files_conflict_scene.mjs
    else skip "files-conflict-scene" "node and the repository's node_modules (npm install)"; fi
    # the same in Files itself, told by what Delete sends to the Trash, in the four views, by keyboard and mouse (GitHub #600)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "files-selection-scene (apps/files/selmodel.js, #600)" node tests/menubar_test.mjs files_selection_scene.mjs
    else skip "files-selection-scene" "node and the repository's node_modules (npm install)"; fi
    # Files' Refresh in Files itself: the button, Ctrl+R and F5, the selection kept, a Cloud account asked once (GitHub #602)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "files-refresh-scene (apps/files/refresh.js, #602)" node tests/menubar_test.mjs files_refresh_scene.mjs
    else skip "files-refresh-scene" "node and the repository's node_modules (npm install)"; fi
    # a Cloud folder no longer kept: its copies are offered to be freed, never freed by themselves (GitHub #598)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "files-unkeep-scene (apps/files/cloud.jsx, #598)" node tests/menubar_test.mjs files_unkeep_scene.mjs
    else skip "files-unkeep-scene" "node and the repository's node_modules (npm install)"; fi
    # Files' split view: F3, Tab between the panes, a folder opened in one pane only, F5/F6 into the other pane's folder
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "files-split-scene (apps/files/splitmodel.js, splitpane.jsx)" node tests/menubar_test.mjs files_split_scene.mjs
    else skip "files-split-scene" "node and the repository's node_modules (npm install)"; fi
    # Files looks at the disks every 4 s: their free bytes moving draws nothing, a disk that comes or goes shows
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "files-volumes-scene (apps/files/index.jsx, sidebarmodel.js sameVolumes)" node tests/menubar_test.mjs files_volumes_scene.mjs
    else skip "files-volumes-scene" "node and the repository's node_modules (npm install)"; fi
    # (#407 point 2 with #506) Files' split view: each pane keeps its scroll through F3 and Tab (scrollmemo.js OTHER)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "files-splitscroll-scene (apps/files/index.jsx, splitpane.jsx, scrollmemo.js swapScroll/copyScroll)" node tests/menubar_test.mjs files_splitscroll_scene.mjs
    else skip "files-splitscroll-scene" "node and the repository's node_modules (npm install)"; fi
    # Files' Undo and Redo: Move to Trash comes back from the Trash, a move goes back, a taken name refuses the undo
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "files-undo-scene (apps/files/undo.js, sdk/fileundomodel.js)" node tests/menubar_test.mjs files_undo_scene.mjs
    else skip "files-undo-scene" "node and the repository's node_modules (npm install)"; fi
    # Files' drag onto another disk, the bar of a copy with its cancel, and what failed (2026-12-24)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "files-copyjobs-scene (apps/files/index.jsx, sdk/fileops.js)" node tests/menubar_test.mjs files_copyjobs_scene.mjs
    else skip "files-copyjobs-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.8.6) Classic's taskbar on every display: three monitors, panels on the clicked bar's display, one timer
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "classic-taskbar-test (themes/classic on every display, sdk/dock.js drop targets)" node tests/classic_taskbar_test.mjs
    else skip "classic-taskbar-test" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9) Workspaces: three monitors, tiling per display, Save layout, a monitor unplugged and back, the styles
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "workspaces-test (themes/workspaces on three displays)" node tests/workspaces_test.mjs
    else skip "workspaces-test" "node and the repository's node_modules (npm install)"; fi
    # a Dock, a menu bar or a taskbar that hides never shows on the monitor beside its own: every theme, a monitor past each
    # edge, each way of hiding, every frame of the slide
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        for th in default classic luna cube workspaces; do
            run "bars-own-display-scene-$th (sdk/barreveal.js, sdk/fullscreenedge.jsx over themes/$th)" node tests/workspaces_test.mjs bars_own_display_scene.mjs "$th"
        done
    else skip "bars-own-display-scene" "node and the repository's node_modules (npm install)"; fi
    if have node; then run "workspaces-model-test (themes/workspaces/model, tokens.js, sdk/thememeta.js)" node tests/workspaces_model_test.mjs; fi
    # (0.8.9) the first-start desktop chooser: who sees it, the random order, the steps across the live theme switch,
    # and the whole wizard drawn over each theme (sdk/firststart.jsx)
    if have node; then run "firststart-model-test (sdk/firststartmodel.js)" node tests/firststart_model_test.mjs; fi
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        for th in default classic workspaces; do
            run "firststart-scene-$th (sdk/firststart.jsx over themes/$th)" node tests/workspaces_test.mjs firststart_scene.mjs "$th"
        done
    else skip "firststart-scene" "node and the repository's node_modules (npm install)"; fi
    # (ws170 QA BUG-21) Settings → Keyboard's list: a modifier pressed alone is labelled so ("❖ alone · F4", not "❖ · F4")
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        for th in default classic; do
            run "shortcuts-list-scene-$th (sdk/shortcuts.js shortcutList over themes/$th)" node tests/workspaces_test.mjs shortcuts_list_scene.mjs "$th"
        done
    else skip "shortcuts-list-scene" "node and the repository's node_modules (npm install)"; fi
    # (QA 2026-12-14, K-1) Alt+F4 closes the window in front in every theme: the window menu's Close showed it everywhere,
    # only Classic and Luna had the key (sdk/shortcuts.js BASE closeWindow; lord-server's half is build/keygrab-test)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        for th in default classic workspaces cube luna; do
            run "close-key-scene-$th (sdk/shortcuts.js closeWindow over themes/$th)" node tests/workspaces_test.mjs close_key_scene.mjs "$th"
        done
    else skip "close-key-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.10.3) a Machines guest's apps mode: every theme draws only its windows, and its desktop comes back afterwards
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        for th in default classic workspaces cube luna; do
            run "guest-apps-scene-$th (sdk/guestwin.js guestAppsMode over themes/$th)" node tests/workspaces_test.mjs guest_apps_scene.mjs "$th"
        done
    else skip "guest-apps-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.10.3, GitHub #478) the wallpaper slideshow in Flow: theme.json declares it and the desktop draws it
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "flow-slideshow-scene (sdk/slideshow.jsx over themes/default)" node tests/workspaces_test.mjs flow_slideshow_scene.mjs default
    else skip "flow-slideshow-scene" "node and the repository's node_modules (npm install)"; fi
    # (#310) the person's app shortcuts through the real dispatcher and window manager: a pressed combination opens its app,
    # a theme's key wins, an app that is gone opens nothing, an AI agent's key runs none
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "app-shortcuts-scene (sdk/appshortcuts.js over sdk/shortcuts.js and the window manager)" node tests/workspaces_test.mjs app_shortcuts_scene.mjs default
    else skip "app-shortcuts-scene" "node and the repository's node_modules (npm install)"; fi
    # the desktop cube with a community theme that lists it (since 2026-12-06): the facade's cube names, no cube without
    # the person's press (the stub keeps gate.c's rule), select switches, Esc and an agent leave the desktop as it was
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "cube-community-scene (sdk/cube.js through the community facade, lord.cube stub with the gate)" node tests/workspaces_test.mjs cube_community_scene.mjs default
        run "cube-trigger-scene (runtime/index.js: <View cubeTrigger> reaches lord.setProp)" node tests/workspaces_test.mjs cube_trigger_scene.mjs default
    else skip "cube-community-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.9.6.3) Machines and Databases as optional apps: missing, out of the launcher and offered from the Store; installed
    # during the session, back (sdk/optionalapps.js)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        for th in default classic workspaces; do
            run "optional-apps-scene-$th (sdk/optionalapps.js over themes/$th)" node tests/workspaces_test.mjs optional_apps_scene.mjs "$th"
        done
    else skip "optional-apps-scene" "node and the repository's node_modules (npm install)"; fi
    # (ws170 QA BUG-28) the menu bar's search gets every key typed in it, and lists the recent files with nothing typed
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        for th in default classic; do
            run "spotlight-keys-scene-$th (sdk/spotlight.js over themes/$th)" node tests/workspaces_test.mjs spotlight_keys_scene.mjs "$th"
        done
    else skip "spotlight-keys-scene" "node and the repository's node_modules (npm install)"; fi
    # (QA round 14 SR-1) an app found by its localized name and the catalogs' words, in the system search and the launchers' grids
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        for th in default classic workspaces; do
            run "app-search-scene-$th (sdk/apps.js appSearch over themes/$th)" node tests/workspaces_test.mjs app_search_scene.mjs "$th"
        done
    else skip "app-search-scene" "node and the repository's node_modules (npm install)"; fi
    # (ws170 QA BUG-11) the shell's glyph-only buttons (Flow's Dock and menu bar, Workspaces' column) have accessible names
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        for th in default workspaces; do
            run "hands-names-scene-$th (accessible names over themes/$th)" node tests/workspaces_test.mjs hands_names_scene.mjs "$th"
        done
    else skip "hands-names-scene" "node and the repository's node_modules (npm install)"; fi
    # (QA ws226) every native app an agent may open, mounted over a stub: no control without a name (F8, F10, F11 and their
    # class); and the hand-made editors are text areas that take set_value through their own edit path (F3)
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        run "hands-app-names-scene (apps/*: every control of an app's main window has a name; never Camera, Studio, Recorder or a person-only app)" node tests/menubar_test.mjs hands_app_names_scene.mjs
        run "hands-editors-scene (apps/notes/NoteEditor.jsx, apps/editor/EditorView.jsx, apps/mail/BodyEditor.jsx, RichEditor.jsx: textarea, value, set_value, Undo)" node tests/menubar_test.mjs hands_editors_scene.mjs
        run "hands-android-ask-scene (sdk/hands.jsx HandsApprove: the prompt for an Android app at approve and at full)" node tests/menubar_test.mjs hands_android_ask_scene.mjs
    else skip "hands-app-names-scene" "node and the repository's node_modules (npm install)"; fi
    # Hands' "pass the turn" (Handoff): the banner's Your turn card, handsDeny, the agent's words cut, Done and Stop
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        for th in default classic; do
            run "hands-turn-scene-$th (sdk/hands.jsx HandsBanner's turn over themes/$th)" node tests/workspaces_test.mjs hands_turn_scene.mjs "$th"
        done
    else skip "hands-turn-scene" "node and the repository's node_modules (npm install)"; fi
    # (2026-12-04) the banner's states: whole, the idle pill, paused with Resume, the notice hidden; Alma's panel paused
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        for th in default classic workspaces; do
            run "hands-banner-scene-$th (sdk/hands.jsx HandsBanner's sizes and the paused notice, sdk/almapanel.jsx, over themes/$th)" node tests/workspaces_test.mjs hands_banner_scene.mjs "$th"
        done
    else skip "hands-banner-scene" "node and the repository's node_modules (npm install)"; fi
    # always on top in every theme: drawing order apart from the keyboard, the window menu's item, skip pager
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        for th in default classic workspaces; do
            run "always-on-top-scene-$th (sdk/desktopmodel.js stackOrder over themes/$th)" node tests/workspaces_test.mjs always_on_top_scene.mjs "$th"
        done
    else skip "always-on-top-scene" "node and the repository's node_modules (npm install)"; fi
    # (#151, #219) title bar sizes, ❖ + drag anywhere in a window, the Window menu's tiling switch, in every theme
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        for th in default classic workspaces; do
            run "window-requests-scene-$th (sdk/moddrag.js, sdk/windowbuttons.js over themes/$th)" node tests/workspaces_test.mjs window_requests_scene.mjs "$th"
        done
    else skip "window-requests-scene" "node and the repository's node_modules (npm install)"; fi
    # (QA 2026-12-13, N-2) an app that takes a size of its own (an Android app at its display's size) stays in the work area
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        for th in default classic workspaces; do
            run "own-size-scene-$th (sdk/desktopmodel.js ownSizeFrame, sdk/wayland.js over themes/$th)" node tests/workspaces_test.mjs own_size_scene.mjs "$th"
        done
    else skip "own-size-scene" "node and the repository's node_modules (npm install)"; fi
    # (QA 0.8.10.2 RC1-04, RC1-06) an isolated app window keeps its own title across a change of language, and a minimized
    # connected window stays minimized across a theme switch
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        for th in default classic workspaces; do
            run "surface-carry-scene-$th (sdk/wayland.js titles, sdk/themestack.js themeMinimized over themes/$th)" node tests/workspaces_test.mjs surface_carry_scene.mjs "$th"
        done
    else skip "surface-carry-scene" "node and the repository's node_modules (npm install)"; fi
    # (QA 2026-12-13, O-2) a new window is never put exactly on one that shows: Android/Linux windows and LordOS's own apps
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        for th in default classic workspaces; do
            run "cascade-scene-$th (sdk/desktopmodel.js cascadeSpot, sdk/wayland.js and sdk/windows.js over themes/$th)" node tests/workspaces_test.mjs cascade_scene.mjs "$th"
        done
    else skip "cascade-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.10) the Small button size, Title bar height and the tiling menu on the maximize button, in every official theme
    if have node && [ -d ../node_modules/esbuild ] && [ -d ../node_modules/react-reconciler ]; then
        for th in default classic workspaces luna; do
            run "window-buttons-scene-$th (sdk/windowbuttons.js, sdk/windowshell.jsx, sdk/maximizemenu.jsx over themes/$th)" node tests/workspaces_test.mjs window_buttons_scene.mjs "$th"
        done
    else skip "window-buttons-scene" "node and the repository's node_modules (npm install)"; fi
    # (0.8.8.8, #111) how many app buttons fit on a Classic taskbar, and how big
    if have node; then run "classic-taskbarfit-test (themes/classic/taskbarfit.js)" node tests/classic_taskbarfit_test.mjs; fi
    # (0.8.8.6) the Terminal's key mappings: iTerm2's keypad, "\n", settings migration 2
    if have node && [ -d ../node_modules/esbuild ]; then
        run "terminal-keymap-test (apps/terminal, sdk/settings.js)" node tests/terminal_keymap_test.mjs
    else skip "terminal-keymap-test" "node and the repository's node_modules (npm install)"; fi
    # (0.8.8.7) the Terminal's own configuration file: the move out of settings.json, a chosen place, read-only
    if have node && [ -d ../node_modules/esbuild ]; then
        run "terminal-config-test (apps/terminal/config.js)" node tests/terminal_config_test.mjs
    else skip "terminal-config-test" "node and the repository's node_modules (npm install)"; fi
    # (0.8.8.6, #55) the keyboard of a user who never chose one: the computer's, settings migration 4
    if have node && [ -d ../node_modules/esbuild ]; then
        run "keyboard-default-test (sdk/keyboard.js, sdk/settings.js)" node tests/keyboard_default_test.mjs
    else skip "keyboard-default-test" "node and the repository's node_modules (npm install)"; fi
    # (0.8.8.8) web apps (docs/WEBAPPS.md): lord-web's probe on a page served by the test itself, headless, with
    # WebKit's sandbox; the answer, the icon step and a throwaway profile that leaves nothing
    if [ -x build/lord-web ] && have python3 && have bwrap && have xdg-dbus-proxy; then
        run "web-probe-test (lord-web --probe)" python3 -I tests/web_probe_test.py build/lord-web
    else skip "web-probe-test" "wpe-webkit-2.0 (build/lord-web), bubblewrap, xdg-dbus-proxy and python3"; fi
    # (in development) lord-web's view backend alone (src/web/webback.h, legacy or WPEPlatform, the one mk/web.mk built):
    # a local page's pixels, a click, keys and the wheel reaching its listeners, a resize, scale 2, hidden and shown
    if [ -x build/web-backend-test ] && have bwrap && have xdg-dbus-proxy; then
        run "web-backend-test ($(cat build/gen/web_backend 2>/dev/null) backend)" build/web-backend-test
    else skip "web-backend-test" "wpe-webkit-2.0 (build/web-backend-test), bubblewrap and xdg-dbus-proxy"; fi
    # the context menu's spelling suggestions from WebKit (docs/WEBAPPS.md, "Spelling"), WPEPlatform only
    if [ -x build/web-menu-check ] && have bwrap && have xdg-dbus-proxy && ls /usr/share/hunspell/*.dic >/dev/null 2>&1; then
        run "web-menu-check (spelling suggestions in the context menu)" build/web-menu-check
    else skip "web-menu-check" "WPEPlatform (build/web-menu-check), bubblewrap, xdg-dbus-proxy and a hunspell dictionary"; fi
    if [ -x build/web-ai-replace-check ] && have bwrap && have xdg-dbus-proxy; then
        run "web-ai-replace-check (✨ AI's Replace in a textarea, a contenteditable box and a Lexical-like editor)" build/web-ai-replace-check
    else skip "web-ai-replace-check" "WPEPlatform (build/web-ai-replace-check), bubblewrap and xdg-dbus-proxy"; fi
    # (in development, docs/WEBAPPS.md "Calls") a Chrome profile's Client Hints and navigator.userAgentData against
    # Chrome's own, SharedArrayBuffer only when cross-origin isolated, the call log; with an engine that has WebRTC, two
    # peer connections in one page exchanging audio and video (Opus with VP8, then H.264). WPEPlatform only
    if [ -x build/webcalls-check ] && have python3 && have bwrap && have xdg-dbus-proxy; then
        run "webcalls-check (Client Hints, userAgentData, call log, WebRTC loopback)" python3 -I tests/webcalls_check.py build/webcalls-check
    else skip "webcalls-check" "WPEPlatform (build/webcalls-check), bubblewrap, xdg-dbus-proxy and python3"; fi
    if [ -x build/webhang-check ] && have bwrap && have xdg-dbus-proxy; then
        for m in fine hang urgent; do run "webhang-check $m (a page that stops answering gets a new web process)" build/webhang-check $m; done
    else skip "webhang-check" "WPEPlatform (build/webhang-check), bubblewrap and xdg-dbus-proxy"; fi
    if [ -x build/webidle-check ] && have bwrap && have xdg-dbus-proxy; then
        for m in off on; do run "webidle-check $m (Free memory when hidden: the page's web process ended out of sight, loaded again when shown)" build/webidle-check $m; done
    else skip "webidle-check" "WPEPlatform (build/webidle-check), bubblewrap and xdg-dbus-proxy"; fi
    # (+4.4) WebKit's release of a web process whose pages are all hidden: only on an engine that has the patch (about
    # 12 minutes; make build/webrelease-check first)
    if [ -x build/webrelease-check ] && have bwrap && dpkg --compare-versions "$(dpkg-query -W -f '${Version}' libwpewebkit-2.0-1 2>/dev/null)" ge '2.54.3-1~lordos13+4.4' 2>/dev/null; then
        for m in plain capture audio; do run "webrelease-check $m (a hidden page's web process released once, not while capturing or playing)" build/webrelease-check $m --expect-release; done
    else skip "webrelease-check" "build/webrelease-check, bubblewrap and WPE WebKit 2.54.3 +4.4 or later"; fi
    # (0.8.8.6) Claude Code in the Terminal's footer: the status line bridge and the footer's model
    run "claude-bridge-test (lord-claude-status)" sh tests/claude_bridge_test.sh
    if have node; then run "terminal-claude-test (apps/terminal/claude.js)" node tests/terminal_claude_test.mjs
    else skip "terminal-claude-test" "node"; fi
}

full() {
    echo "== slow and environment-dependent suites (tests/run_suites.sh full)"
    # a snapshot QEMU hangs over or never begins: it ends by itself, the machine as it was, its data hashed; and 30 rounds
    # of the conditions that hung it (tests/vm_snap_hang_test.sh; SNAP_CYCLES for more)
    bash tests/vm_snap_hang_test.sh >"$T/out" 2>&1
    case $? in
        0) ok "vm-snap-hang (tests/vm_snap_hang_test.sh, a snapshot QEMU hangs over)" ;;
        77) skip "vm-snap-hang" "build/lord-vm-testpaths, KVM, QEMU (qemu-img, qemu-io), OVMF and python3" ;;
        *) bad "vm-snap-hang (tests/vm_snap_hang_test.sh, a snapshot QEMU hangs over)"; tail -20 "$T/out" ;;
    esac
    # (docs/WEBAPPS.md "Cameras") a web app's camera inside WebKit's sandbox: every capture device listed, each opened for
    # a few frames, and the capture indicator's "camera-use" while it is held. Opens this computer's real cameras for a
    # few seconds, so only here; without a camera it says so
    if [ -x build/webcalls-check ] && [ -x build/camuse-check ] && have python3 && have bwrap && have xdg-dbus-proxy; then
        run "webcam-check (a web app's camera in WebKit's sandbox, the capture indicator)" python3 -I tests/webcam_check.py build/webcalls-check build/camuse-check
    else skip "webcam-check" "WPEPlatform (build/webcalls-check), build/camuse-check, bubblewrap, xdg-dbus-proxy and python3"; fi
    # media helper: a generated WAV (one second of a 440 Hz tone), probe, waveform and its confinement
    if [ -x build/lord-media ] && have python3; then
        python3 -I - "$T/tone.wav" <<'EOF'
import math, struct, sys, wave
w = wave.open(sys.argv[1], 'wb'); w.setnchannels(1); w.setsampwidth(2); w.setframerate(8000)
w.writeframes(b''.join(struct.pack('<h', int(12000 * math.sin(2 * math.pi * 440 * i / 8000))) for i in range(8000)))
EOF
        run "media-test probe" build/media-test probe "$T/tone.wav"
        run "media-test wave" build/media-test wave "$T/tone.wav" 50
        run "media-test sandbox" build/media-test sandbox "$T/tone.wav"
    else skip "media-test" "build/lord-media (FFmpeg -dev packages) and python3"; fi
    # LordOS Studio's helper without a camera: the pipeline inside its sandbox (GPU too), a non-camera fd, another job
    # and a damaged model refused
    if [ -x build/lord-studio ] && [ -x build/studio-helper-test ]; then run "studio-helper-test (lord-studio)" build/studio-helper-test build/lord-studio
    else skip "studio-helper-test" "build/lord-studio (FFmpeg -dev packages)"; fi
    # (0.8.8.8) SVG icons through lord-media (MW_SVG, helper/lm_svg.c): a valid icon, a symbolic one recolored, then
    # malformed markup, huge numbers, deep nesting (also behind a comment) and a file over 1 MB, which must be
    # refused, not crash it
    if [ -x build/lord-media ] && have python3; then
        python3 -I - "$T" <<'EOF'
import os, sys
d = sys.argv[1]
def put(name, text):
    with open(os.path.join(d, name), 'w') as f: f.write(text)
icon = ('<svg width="16" height="16" viewBox="0 0 16 16" xmlns="http://www.w3.org/2000/svg">'
        '<path d="m 7 1 l -3.2 3.6 h -1 c -1.1 0 -2 0.8 -2 2 v 2 c 0 1.1 0.9 2 2 2 h 1 l 3.2 3.6 z" fill="#2e3436"/>'
        '<rect x="10" y="3" width="2" height="10" fill="#2e3436"/></svg>')
put('icon.svg', icon)
put('bad.svg', '<svg width="16" height="16"><path d="M 0 0 L 16')
put('huge.svg', '<svg width="16" height="16"><path d="M 1e38 1e38 L -1e38 0 L 0 1e999 Z"/></svg>')
put('deep.svg', '<svg width="16" height="16">' + '<g>' * 100000 + '<rect width="16" height="16"/></svg>')
# the same nesting where an XML reader sees a comment: nanosvg ends the tag at the first '>' and parses it all
put('hidden.svg', '<svg width="16" height="16"><!-- > ' + '<g>' * 100000 + ' --><rect width="16" height="16"/></svg>')
put('big.svg', '<svg width="16" height="16"><!--' + 'x' * (1 << 20) + '--><rect width="16" height="16"/></svg>')
EOF
        run "media-test svg (an icon)" build/media-test svg "$T/icon.svg" 48 - ok
        run "media-test svg (symbolic, recolored)" build/media-test svg "$T/icon.svg" 24 ff8000 ok
        run "media-test svg (malformed)" build/media-test svg "$T/bad.svg" 32 - fail
        run "media-test svg (huge numbers)" build/media-test svg "$T/huge.svg" 32 - fail
        run "media-test svg (deep nesting)" build/media-test svg "$T/deep.svg" 32 - fail
        run "media-test svg (nesting behind a comment)" build/media-test svg "$T/hidden.svg" 32 - fail
        run "media-test svg (over 1 MB)" build/media-test svg "$T/big.svg" 32 - fail
    else skip "media-test svg" "build/lord-media (FFmpeg -dev packages) and python3"; fi
    # the remote desktop's live encoder (#94): libx264, then VA-API with its first keyframe checked and, with a
    # build whose check always fails, the way out to libx264 (only where a card encodes H.264). Every render node
    # goes in, as lord-server sends them: the first one is not always the card that encodes (an Intel iGPU
    # without its VA driver next to an AMD card)
    if [ -x build/lord-media ] && [ -x build/lmstream-test ]; then
        run "lmstream-test (libx264)" build/lmstream-test build/lord-media
        nodes=$(ls /dev/dri/renderD* 2>/dev/null | head -3)
        if [ -n "$nodes" ] && [ -x build/lord-media-encfail ]; then
            # shellcheck disable=SC2086
            run "lmstream-test (VA-API)" build/lmstream-test build/lord-media $nodes
            # shellcheck disable=SC2086
            run "lmstream-test (VA-API fails the check)" build/lmstream-test build/lord-media-encfail $nodes
        else skip "lmstream-test (VA-API)" "a render node"; fi
    else skip "lmstream-test" "build/lord-media (FFmpeg -dev packages)"; fi
    # document helper: malicious archives and the confinement
    if [ -x build/lord-doc ] && [ -x build/doc-test ] && have python3; then run "doc_evil.sh (lord-doc)" sh tests/doc_evil.sh
    else skip "doc_evil.sh" "build/lord-doc (Poppler and libarchive -dev packages) and python3"; fi
    # text to speech (lord-tts, say): needs a voice model (docs/VOICE.md)
    if [ -x build/lord-tts ] && [ -x build/lord-say ] && [ -x build/doc-test ] && have python3 && { [ -f "$HOME/.local/share/lordos/voice/models/es/standard.gguf" ] || [ -f /usr/share/lordos/voice/models/es/standard.gguf ]; }; then
        run "tts_test.sh (lord-tts, say)" sh tests/tts_test.sh
    else skip "tts_test.sh" "build/lord-tts and a voice model (Settings -> AI -> Voice)"; fi
    # text recognition helper: reading, bad requests and the confinement
    if [ -x build/lord-ocr ] && [ -x build/doc-test ] && [ -r /usr/share/tesseract-ocr/5/tessdata/spa.traineddata ]; then run "ocr_test.sh (lord-ocr)" sh tests/ocr_test.sh
    else skip "ocr_test.sh" "build/lord-ocr (libtesseract-dev) and tesseract-ocr-spa"; fi
    # sandbox: Landlock and seccomp of the running kernel
    if [ -r /sys/kernel/security/lsm ] && grep -q landlock /sys/kernel/security/lsm; then
        run "sandbox-test (app)" build/sandbox-test
        run "sandbox-test (app, net)" build/sandbox-test net
        run "sandbox-test (helper)" build/sandbox-test helper
    else skip "sandbox-test" "a kernel with Landlock enabled (run it in the VM)"; fi
    # shaping against HarfBuzz, with the system's Noto fonts and the bundled ones
    if have python3 && python3 -c 'import uharfbuzz' 2>/dev/null; then
        mkdir -p "$T/fonts"
        find /usr/share/fonts ../assets/fonts -name '*.tt[fc]' 2>/dev/null | while IFS= read -r f; do
            ln -sf "$(cd "$(dirname "$f")" && pwd)/$(basename "$f")" "$T/fonts/$(basename "$f")"; done
        run "hb_compare.py (HarfBuzz)" python3 tests/hb_compare.py "$T/fonts" build/shape-test
    else skip "hb_compare.py" "python3 with uharfbuzz (pip install uharfbuzz) and fonts-noto-core/fonts-noto-cjk"; fi
    # a save on a disk that takes three seconds, and a log out with a file being written (about a minute)
    SCENE_PRELOAD=build/slowdisk-preload.so SCENE_END=40 sh tests/app_scene_headless.sh fs_slowsave_scene "$T/scene" default en dark restart >"$T/out" 2>&1
    case $? in
        0) ok "fs-slowsave-scene (tests/fs_slowsave_scene, headless lord-server)" ;;
        77) skip "fs-slowsave-scene" "build/lord-server and themes/default/theme.bundle.js (make, npm run build)" ;;
        *) bad "fs-slowsave-scene (tests/fs_slowsave_scene, headless lord-server)" ;;
    esac
    # a disk that never finishes: the log out ends all the same, and the next sign-in says that a file wasn't saved
    SLOW_DISK_MS=300000 SCENE_PRELOAD=build/slowdisk-preload.so SCENE_END=75 sh tests/app_scene_headless.sh fs_unsaved_scene "$T/scene" default en dark restart >"$T/out" 2>&1
    case $? in
        0) ok "fs-unsaved-scene (tests/fs_unsaved_scene, headless lord-server)" ;;
        77) skip "fs-unsaved-scene" "build/lord-server and themes/default/theme.bundle.js (make, npm run build)" ;;
        *) bad "fs-unsaved-scene (tests/fs_unsaved_scene, headless lord-server)" ;;
    esac
    # what apps export and record to a disk that takes its time to make a file too (about two minutes)
    SCENE_SERVER=build/lord-server-test SLOW_DISK_MAKE=1 SCENE_PRELOAD=build/slowdisk-preload.so SCENE_END=150 sh tests/app_scene_headless.sh fs_export_scene "$T/scene" default en dark restart >"$T/out" 2>&1
    case $? in
        0) ok "fs-export-scene (tests/fs_export_scene, headless lord-server)" ;;
        77) skip "fs-export-scene" "build/lord-server and themes/default/theme.bundle.js (make, npm run build)" ;;
        *) bad "fs-export-scene (tests/fs_export_scene, headless lord-server)" ;;
    esac
    # Files' slow second click that renames in place (sdk/slowclick.js), driven as a mouse in a headless lord-server, in
    # every desktop: the icon, list and column views, and the clicks that must not rename (about a minute each)
    for th in default classic workspaces; do
        SCENE_TIMEOUT=300 sh tests/app_scene_headless.sh files_slowrename_scene "$T/scene" "$th" >"$T/out" 2>&1
        case $? in
            0) ok "files-slowrename-scene $th (tests/files_slowrename_scene, headless lord-server)" ;;
            77) skip "files-slowrename-scene $th" "build/lord-server and themes/$th/theme.bundle.js (make, npm run build)" ;;
            *) bad "files-slowrename-scene $th (tests/files_slowrename_scene, headless lord-server)" ;;
        esac
    done
    # (0.8.10.x) Files on a folder past its 50 000-entry ceiling: listed off the thread, the notice shown, the list, icon
    # and column views drawn and scrolled with no stall past the watchdog, a closed window's memory given back; a folder
    # of exactly 5000 is whole, a Trash past 5000 says its list is cut (about four minutes)
    rm -f "$T/scene"/files_bigdir_scene-*server.log; BIGDIR_N=60000 SCENE_LOG=1 SCENE_TIMEOUT=300 sh tests/app_scene_headless.sh files_bigdir_scene "$T/scene" default >"$T/out" 2>&1
    case $? in
        0) if grep -aq "main loop has not been back" "$T/scene"/*server.log 2>/dev/null; then bad "files-bigdir-scene (a stall past 2 s)"
           else ok "files-bigdir-scene (tests/files_bigdir_scene, headless lord-server)"; fi ;;
        77) skip "files-bigdir-scene" "build/lord-server and themes/default/theme.bundle.js (make, npm run build)" ;;
        *) bad "files-bigdir-scene (tests/files_bigdir_scene, headless lord-server)" ;;
    esac
    # (0.8.10.3, #410) Home, the Trash and made-up disks on the desktop, each with its own picture; and right to left
    for v in "default en" "luna ar"; do
        SCENE_TIMEOUT=75 SCENE_SIZE=1280x900 sh tests/app_scene_headless.sh desk_places_scene "$T/scene" $v >"$T/out" 2>&1
        case $? in
            0) ok "desk-places-scene $v (tests/desk_places_scene, headless lord-server)" ;;
            77) skip "desk-places-scene $v" "build/lord-server and the theme bundles (make, npm run build)" ;;
            *) bad "desk-places-scene $v (tests/desk_places_scene, headless lord-server)" ;;
        esac
    done
    # (0.8.9.6.1) Files' rename field takes the name's place without moving the icon grid, in every desktop and view
    for th in default classic workspaces; do
        SCENE_TIMEOUT=100 sh tests/app_scene_headless.sh files_renamelayout_scene "$T/scene" "$th" >"$T/out" 2>&1
        case $? in
            0) ok "files-renamelayout-scene $th (tests/files_renamelayout_scene, headless lord-server)" ;;
            77) skip "files-renamelayout-scene $th" "build/lord-server and themes/$th/theme.bundle.js (make, npm run build)" ;;
            *) bad "files-renamelayout-scene $th (tests/files_renamelayout_scene, headless lord-server)" ;;
        esac
    done
    # (#484, #600) the arrows, Home, End and typing keep their item in sight in Files' list, icons and columns
    SCENE_TIMEOUT=160 sh tests/app_scene_headless.sh files_keyscroll_scene "$T/scene" default >"$T/out" 2>&1
    case $? in
        0) ok "files-keyscroll-scene (tests/files_keyscroll_scene, headless lord-server)" ;;
        77) skip "files-keyscroll-scene" "build/lord-server and themes/default/theme.bundle.js (make, npm run build)" ;;
        *) bad "files-keyscroll-scene (tests/files_keyscroll_scene, headless lord-server)" ;;
    esac
    # Broadcom's Wi-Fi driver on a made-up Mac: the question ("no" by default, closed to an AI agent), the card by kernel, the ends
    for c in "default en dark" "classic ar light"; do
        # with the hooks: the button pressed by a remote viewer (refused) and at this computer
        hk=; [ -x build/lord-server-test ] && hk=./build/lord-server-test
        SCENE_SERVER=${hk:-./build/lord-server} SCENE_ARGS=${hk:+--test-hooks} SCENE_TIMEOUT=110 sh tests/app_scene_headless.sh mac_wifi_scene "$T/scene" $c >"$T/out" 2>&1
        case $? in
            0) ok "mac-wifi-scene $c (tests/mac_wifi_scene, headless lord-server)" ;;
            77) skip "mac-wifi-scene $c" "build/lord-server and themes/${c%% *}/theme.bundle.js (make, npm run build)" ;;
            *) bad "mac-wifi-scene $c (tests/mac_wifi_scene, headless lord-server)"; grep missing "$T/out" ;;
        esac
    done
    # Luna, the demo of app skins and style packs: Files, Settings and its parts, Terminal, Text Editor, Store. Its last step looks
    # for this computer's own names (disks too) on screen: it guards screenshots meant to be published, so it doesn't count here
    SCENE_TIMEOUT=260 sh tests/app_scene_headless.sh luna_scene "$T/scene" luna en light >"$T/out" 2>&1; rc=$?
    if [ $rc = 77 ]; then skip "luna-scene" "build/lord-server and themes/luna/theme.bundle.js (make, npm run build)"
    elif [ $rc -le 1 ] && grep -q "^ *done$" "$T/out" && ! grep " missing" "$T/out" | grep -qv "privacy:"; then ok "luna-scene (tests/luna_scene, headless lord-server)"
    else bad "luna-scene (tests/luna_scene, headless lord-server)"; cat "$T/out"; fi
    # (0.8.9.6.2) About's list of facts: no label cut at its start ("Pausas de más de 50 ms"), in the long languages and
    # right to left, at About's own size and in a narrow window
    for lg in es de ar fi; do
        SCENE_TIMEOUT=40 sh tests/app_scene_headless.sh about_labels_scene "$T/scene" default "$lg" >"$T/out" 2>&1
        case $? in
            0) ok "about-labels-scene $lg (tests/about_labels_scene, headless lord-server)" ;;
            77) skip "about-labels-scene $lg" "build/lord-server and themes/default/theme.bundle.js (make, npm run build)" ;;
            *) bad "about-labels-scene $lg (tests/about_labels_scene, headless lord-server)" ;;
        esac
    done
    # (0.8.10, GitHub #313, #311, #314) Flow's menu bar and Dock follow Settings → Desktop & Dock's options: nothing
    # changes by default; Bar opacity (clear, the usual look under a window, solid with Transparency off), the search
    # button hidden, the items in the person's order with the clock last, minimized windows in the Dock's own section
    for c in "en dark" "ar light"; do
        lg=${c% *} md=${c#* }
        SCENE_TIMEOUT=80 sh tests/app_scene_headless.sh bar_dock_options_scene "$T/scene" default "$lg" "$md" >"$T/out" 2>&1
        case $? in
            0) ok "bar-dock-options-scene $lg $md (tests/bar_dock_options_scene, headless lord-server)" ;;
            77) skip "bar-dock-options-scene $lg $md" "build/lord-server and themes/default/theme.bundle.js (make, npm run build)" ;;
            *) bad "bar-dock-options-scene $lg $md (tests/bar_dock_options_scene, headless lord-server)" ;;
        esac
    done
    # (GitHub #427) Desktop & Dock → Minimize on click over a real Linux window (build/deco-client): off nothing changes,
    # on a click minimizes the app in front and the next brings it back; a real press on Flow's Dock item, the SDK's
    # dockActivate (what their taskbars call) in Classic and Luna
    for th in default classic luna; do
        [ -x build/deco-client ] || { skip "dock-click-scene $th" "build/deco-client (make build/deco-client)"; continue; }
        SCENE_TIMEOUT=60 sh tests/app_scene_headless.sh dock_click_scene "$T/scene" "$th" en >"$T/out" 2>&1
        case $? in
            0) ok "dock-click-scene $th (tests/dock_click_scene, headless lord-server + deco-client)" ;;
            77) skip "dock-click-scene $th" "build/lord-server, build/deco-client and themes/$th/theme.bundle.js (make, npm run build)" ;;
            *) bad "dock-click-scene $th (tests/dock_click_scene, headless lord-server + deco-client)" ;;
        esac
    done
    # (#484) a Linux app that takes seconds to show its window is in the Dock or the taskbar at once, under a turning ring
    for th in default classic luna cube; do
        [ -x build/deco-client ] || { skip "dock-opening-scene $th" "build/deco-client (make build/deco-client)"; continue; }
        SCENE_TIMEOUT=150 sh tests/app_scene_headless.sh dock_opening_scene "$T/scene" "$th" en >"$T/out" 2>&1
        case $? in
            0) ok "dock-opening-scene $th (tests/dock_opening_scene, headless lord-server + deco-client)" ;;
            77) skip "dock-opening-scene $th" "build/lord-server and themes/$th/theme.bundle.js (make, npm run build)" ;;
            *) bad "dock-opening-scene $th (tests/dock_opening_scene, headless lord-server + deco-client)" ;;
        esac
    done
    # a long name over an app near the end of a full Dock isn't cut by the display's side
    if [ -x build/lord-server-test ] && have python3; then
        SCENE_SERVER=build/lord-server-test SCENE_ARGS=--test-hooks SCENE_TIMEOUT=110 \
            sh tests/app_scene_headless.sh dock_tooltip_scene "$T/scene" default es >"$T/out" 2>&1
        case $? in
            0) ok "dock-tooltip-scene (tests/dock_tooltip_scene, headless lord-server-test)" ;;
            77) skip "dock-tooltip-scene" "build/lord-server and themes/default/theme.bundle.js (make, npm run build)" ;;
            *) bad "dock-tooltip-scene (tests/dock_tooltip_scene, headless lord-server-test)" ;;
        esac
    else skip "dock-tooltip-scene" "build/lord-server-test (make build/lord-server-test) and python3"; fi
    # Cube's shell, and its reef that gives way to a window over it
    SCENE_TIMEOUT=110 sh tests/app_scene_headless.sh cube_shell_scene "$T/scene" cube en >"$T/out" 2>&1
    case $? in
        0) ok "cube-shell-scene (tests/cube_shell_scene, headless lord-server)" ;;
        77) skip "cube-shell-scene" "build/lord-server and themes/cube/theme.bundle.js (make, npm run build)" ;;
        *) bad "cube-shell-scene (tests/cube_shell_scene, headless lord-server)" ;;
    esac
    # Flow's Dock with a monitor beside it, full screen and sliding: the other monitor's picture doesn't change by a pixel, and
    # clicks go through the Dock's layer (the test hooks' real pointer and picture)
    if [ -x build/lord-server-test ] && have python3; then
        SCENE_SERVER=build/lord-server-test SCENE_ARGS=--test-hooks SCENE_SIZE=2560x800 SCENE_TIMEOUT=170 \
            sh tests/app_scene_headless.sh dock_other_display_scene "$T/scene" default es >"$T/out" 2>&1
        case $? in
            0) ok "dock-other-display-scene (tests/dock_other_display_scene, headless lord-server-test)" ;;
            77) skip "dock-other-display-scene" "build/lord-server and themes/default/theme.bundle.js (make, npm run build)" ;;
            *) bad "dock-other-display-scene (tests/dock_other_display_scene, headless lord-server-test)"; cat "$T/out" ;;
        esac
    else skip "dock-other-display-scene" "build/lord-server-test (make build/lord-server-test) and python3"; fi
    # (0.8.10.3, GitHub #481) the optional Style colours: the accent border on the active window (a LordOS window and two
    # Linux windows, client.sh), a colour of one's own, the widgets' colour; none of it in a theme that doesn't list them
    for c in "default en dark" "classic ar light" "workspaces en dark"; do
        th=${c%% *} rest=${c#* } lg=${rest% *} md=${rest#* }
        [ -x build/deco-client ] || { skip "style-colors-scene $th $lg $md" "build/deco-client (make build/deco-client)"; continue; }
        SCENE_TIMEOUT=170 sh tests/app_scene_headless.sh style_colors_scene "$T/scene" "$th" "$lg" "$md" >"$T/out" 2>&1
        case $? in
            0) ok "style-colors-scene $th $lg $md (tests/style_colors_scene, headless lord-server)" ;;
            77) skip "style-colors-scene $th $lg $md" "build/lord-server and themes/$th/theme.bundle.js (make, npm run build)" ;;
            *) bad "style-colors-scene $th $lg $md (tests/style_colors_scene, headless lord-server)" ;;
        esac
    done
    # (0.8.9.6.1) Workspaces' top band: the activity strip never over the status cluster (Arabic at 1600 px, German
    # on a narrow screen), the accent under the activity in view
    for c in "ar 1600x900" "de 1024x768" "en 1280x800"; do
        lg=${c% *} sz=${c#* }
        SCENE_TIMEOUT=40 SCENE_SIZE=$sz sh tests/app_scene_headless.sh ws_topbar_scene "$T/scene" workspaces "$lg" >"$T/out" 2>&1
        case $? in
            0) ok "ws-topbar-scene $lg $sz (tests/ws_topbar_scene, headless lord-server)" ;;
            77) skip "ws-topbar-scene $lg $sz" "build/lord-server and themes/workspaces/theme.bundle.js (make, npm run build)" ;;
            *) bad "ws-topbar-scene $lg $sz (tests/ws_topbar_scene, headless lord-server)" ;;
        esac
    done
}

case $mode in
    quick) quick ;;
    full) full ;;
    *) echo "usage: sh tests/run_suites.sh [full]" >&2; exit 2 ;;
esac
# Calendar's events with guests under an AI agent's input (mail/mailkeys.h mail_agent_mark; the real lord-maild, a local
# calendar in a temporary home, no network)
if ! have python3; then skip "mail guests scenario" "python3"
elif [ ! -x build/maild-cli ] || [ ! -x build/lord-maild ]; then skip "mail guests scenario" "build/maild-cli and build/lord-maild (make build/maild-cli)"
else run "mail guests scenario (events with guests are the person's)" python3 -I tests/mail_fixture/guests_scenario.py; fi

# a calendar's requests only reach calendars and an address book's only address books (mail/pim.c coll_of; the real
# lord-maild, local collections in a temporary home, no network)
if ! have python3; then skip "mail kinds scenario" "python3"
elif [ ! -x build/maild-cli ] || [ ! -x build/lord-maild ]; then skip "mail kinds scenario" "build/maild-cli and build/lord-maild (make build/maild-cli)"
else run "mail kinds scenario (each request reaches its own kind of collection)" python3 -I tests/mail_fixture/kinds_scenario.py; fi

# (QA Round 15, HC-1 sweep) a mail delete that removes for good (in the Trash) is the person's: an AI agent's is refused by
# lord-maild (maild.c), one elsewhere still goes to the Trash (the real lord-maild against fake_mail_servers.py on 127.0.0.1)
if ! have python3; then skip "mail trash scenario" "python3"
elif [ ! -x build/maild-cli ] || [ ! -x build/lord-maild ]; then skip "mail trash scenario" "build/maild-cli and build/lord-maild (make build/maild-cli)"
else run "mail trash scenario (deleting for good is the person's)" python3 -I tests/mail_fixture/trash_scenario.py; fi
# (GitHub #449) Inbox Care by account, a sender's mail to that account's Trash and back, and what each account takes on the
# disk (the real lord-maild against two fake_mail_servers.py on 127.0.0.1)
if ! have python3; then skip "mail care scenario" "python3"
elif [ ! -x build/maild-cli ] || [ ! -x build/lord-maild ]; then skip "mail care scenario" "build/maild-cli and build/lord-maild (make build/maild-cli)"
else run "mail care scenario (one account's newsletter, to the Trash and back)" python3 -I tests/mail_fixture/care_scenario.py; fi
# (issue #503) local calendars and reminders survive a restart when the cache key comes after lord-maild started (pim.c
# pim_cache_unlocked; the real lord-maild, maild-cli playing a keyring that opens late, a temporary home, no network)
if ! have python3; then skip "pim persist scenario" "python3"
elif [ ! -x build/maild-cli ] || [ ! -x build/lord-maild ]; then skip "pim persist scenario" "build/maild-cli and build/lord-maild (make build/maild-cli)"
else run "pim persist scenario (local calendars survive a late cache key)" python3 -I tests/mail_fixture/pim_persist_scenario.py; fi
# safes: the test vectors of a password and a security key together are what the reference programs give (build/both-test holds our code to them)
if python3 -c 'import argon2, cryptography' >/dev/null 2>&1; then
    if python3 tests/both_vectors.py --check tests/both_vectors.json >"$T/out" 2>&1; then ok "both-vectors (tests/both_vectors.py)"; else bad "both-vectors (tests/both_vectors.py)"; fi
else skip "both-vectors" "python3-argon2 and python3-cryptography"; fi

# safes: LordOS's LUKS2 headers against Debian's cryptsetup, both ways (files only, no root), and the same library under
# lord-vault's sandbox (build/luks2-test and build/luks2-fuzz run inside their own rules)
sh tests/luks2_cryptsetup.sh >"$T/out" 2>&1
case $? in
    0) ok "luks2-cryptsetup (tests/luks2_cryptsetup.sh)" ;;
    77) skip "luks2-cryptsetup" "cryptsetup (cryptsetup-bin)" ;;
    *) bad "luks2-cryptsetup (tests/luks2_cryptsetup.sh)" ;;
esac
# several vaults at once with the real lord-vault, and what another vault's process can reach (docs/PASSWORDS-VAULTS.md 10 and 11); and an item from one
# to another, with either process killed at 40 moments of it (by hand, with a thousand)
for t in build/vaults-e2e build/probe/vaults-e2e "build/probe/vmove-e2e 40"; do
    timeout -k 5 600 $t >"$T/out" 2>&1
    case $? in
        0) ok "$t" ;;
        77) skip "$t" "build/lord-vault" ;;
        *) bad "$t"; tail -20 "$T/out" ;;
    esac
done
# a safe's requests against the real lord-vault, with the software security key (the pretend root and kernel: build/safe-admin-test
# and build/safe-srv-test, in their own rules; the real ones: tests/safe_e2e.sh, in a virtual machine)
timeout -k 5 300 build/safe-vault-e2e >"$T/out" 2>&1
case $? in
    0) ok "safe-vault-e2e" ;;
    77) skip "safe-vault-e2e" "build/lord-vault" ;;
    *) bad "safe-vault-e2e"; tail -20 "$T/out" ;;
esac
# and on a disk that fails: each write and each sync of each change of its ways (about a minute and a half)
timeout -k 5 600 build/failing/safe-vault-fail >"$T/out" 2>&1
case $? in
    0) ok "safe-vault-fail" ;;
    77) skip "safe-vault-fail" "build/failing/lord-vault" ;;
    *) bad "safe-vault-fail"; grep FAIL "$T/out" | head -20; tail -6 "$T/out" ;;
esac
if have node; then
    node tests/safe_native_test.mjs >"$T/out" 2>&1
    case $? in
        0) ok "safe-native-test (sdk/safenative.js and lord-server's lord.safe)" ;;
        77) skip "safe-native-test" "sdk/safenative.js (the screens of safes)" ;;
        *) bad "safe-native-test (sdk/safenative.js and lord-server's lord.safe)"; tail -20 "$T/out" ;;
    esac
fi
build/luks2-sandbox-test >"$T/out" 2>&1
case $? in
    0) ok "luks2-sandbox-test" ;;
    77) skip "luks2-sandbox-test" "seccomp" ;;
    *) bad "luks2-sandbox-test" ;;
esac
# the KDBX writer and KeePassXC on each other's files (src/vault/kdbxw.c; docs/PASSWORDS-KDBX.md)
if ! have keepassxc-cli; then skip "kdbxw-cli" "keepassxc-cli"
elif [ ! -x build/kdbxw-tool ]; then skip "kdbxw-cli" "build/kdbxw-tool"
else run "kdbxw-cli (KeePassXC opens and changes our files, and we its own)" sh tests/kdbxw_cli.sh; fi
if ! have keepassxc-cli; then skip "kdbxmerge-cli" "keepassxc-cli"
elif [ ! -x build/kdbxmerge-test ]; then skip "kdbxmerge-cli" "build/kdbxmerge-test"
else run "kdbxmerge-cli (one file changed by LordOS and by KeePassXC, joined)" sh tests/kdbxmerge_cli.sh; fi
printf '== %d passed, %d failed, %d skipped\n' "$pass" "$fails" "$skips"
[ "$fails" -eq 0 ] || { echo "failed: $failed"; exit 1; }
