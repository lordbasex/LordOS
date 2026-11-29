#!/bin/sh
# mkdeb.sh — builds lordos_<version>_<arch>.deb from the already compiled tree.
# Usage: tools/iso/mkdeb.sh <output.deb>     (from the repository root; needs dpkg-deb)
#        DEBUG_SYMBOLS=1 tools/iso/mkdeb.sh ...   also keeps lord-server's and lord-sessiond's symbols in <output>.debug/
#
# Contents:
#   /usr/lib/lordos/bin/lord-sessiond     sessions, login screen and remote desktop (root)
#   /usr/lib/lordos/bin/lord-netperm      per-app network permissions with cgroup BPF (root, own service)
#   /usr/lib/lordos/bin/lord-netd         system networking (root; launched and watched by lord-sessiond)
#   /usr/lib/lordos/bin/lord-fand         fan control by temperature (root, own service, enabled)
#   /usr/lib/lordos/bin/lord-autoinstall  the live ISO's unattended install (root, lordos-autoinstall.service; docs/UNATTENDED.md)
#   /usr/lib/lordos/bin/lord-browser-prefs  the Chromium-based browsers' initial preferences (root, run only by
#                                         migration 009; no arguments; docs/PACKAGES.md "Browser defaults")
#   /usr/lib/lordos/bin/lord-pkexec       /usr/bin/pkexec on LordOS, no privilege (docs/PRIVACY.md); the real one
#                                         is diverted to /usr/bin/pkexec.distrib by postinst
#   /usr/lib/lordos/bin/lord-server       each session's server (looks for ../themes and ../assets)
#   /usr/bin/lordos-sysreport             System Information's report and LordBench as a command (user;
#                                         docs/BENCHMARK.md): a link to /usr/lib/lordos/bin/lordos-sysreport,
#                                         which starts the lord-bench and lord-media next to it
#   /usr/bin/lordos-fetch                 the crown and a summary of the computer (a link to the same binary)
#   /usr/lib/lordos/fallback-bin/{fastfetch,neofetch}  lordos-fetch under those names until the real package is
#                                         installed; /etc/profile.d/lordos-fallback.sh puts the folder last in PATH
#   /usr/bin/machines                     Machines from the terminal (docs/VIRTUALIZATION.md "From the terminal"): a link to
#                                         /usr/lib/lordos/bin/machines, which runs the lord-vm next to it; its bash completion
#                                         in /usr/share/bash-completion/completions/machines
#   /usr/bin/lordvm                       the same program (docs/VIRTUALIZATION.md 6.15: lordvm exec, cp, logs, mcp, apply)
#   /usr/bin/lumo                         ✨ AI Writing from the terminal (docs/AI.md "Writing from the terminal"; awaiting the
#                                         maintainer's approval): a link to /usr/lib/lordos/bin/lumo, which asks the
#                                         session's lord-server over the session bus (org.lordos.Writing1)
#   /usr/bin/lordos-mcp                   Hands (docs/HANDS.md; approved by the maintainer on 2026-11-26): the MCP server that lets
#                                         an AI agent (Claude Code, Lumo) use the desktop through org.lordos.Hands1; a link to
#                                         /usr/lib/lordos/bin/lordos-mcp, next to lord-server for its --headless QA desktop
#   /usr/bin/lordos-issue                 what a bug report needs, ready to paste (CONTRIBUTING.md)
#   /usr/lib/lordos/lordos-dm-check       another display manager enabled next to lordos.service (#187): postinst warns
#   /usr/bin/lordos-testbench             the visual test bench (a Wayland client; docs/PAPER-VALIDATION.md), and
#   /usr/share/applications/lordos-testbench.desktop   its launcher entry
#   /usr/share/applications/lordos-toolkit-audit.desktop   lordos-testbench --toolkits in a Terminal window
#   /usr/lib/lordos/toolkit-audit/        the harnesses of `lordos-testbench --toolkits` (tools/toolkit-audit/*.py, not
#                                         the *_test.py: small Python 3 windows per toolkit; each runs only if that
#                                         toolkit's bindings are already installed, so no GTK, Qt or binding is a dependency)
#   /usr/lib/lordos/themes/<theme>/       theme.json, theme.bundle.js and their resources: Flow (default) and the
#                                         login screen (greeter). Since 0.8.9.6.3 Classic, Workspaces and Luna (the ids
#                                         in tools/iso/lordos-themes.ids) are the lordos-themes package
#                                         (tools/iso/mkdeb-themes.sh), which this one Recommends
#   /usr/lib/lordos/firmware/lordos-gvt-gop.rom  the GVT-g GOP option ROM Machines gives a vGPU (amd64; firmware/gvt-gop)
#   /usr/lib/lordos/assets/               fonts, texts (locales), icons, shell integration, cloud/providers.json (the
#                                         Cloud providers verified on LordOS: without it every one read "not verified", #195)
#   /usr/lib/lordos/code-manifest.json    SHA-256 of every bundle LordOS runs as its own code, and
#   /usr/lib/lordos/code-manifest.sig     its Ed25519 signature (release key; docs/SIGNING.md)
#   /usr/lib/lordos/lordos-live-prep      live preparation (grub language, folders)
#   /usr/lib/systemd/system/lordos.service  lord-sessiond on tty1
#   /usr/lib/systemd/system/lordos-text-login.service  a login prompt on tty1 in text mode (docs/SESSIONS.md)
#   /etc/grub.d/11_lordos_text            the boot menu's "LordOS (text mode)" entry
#   /usr/bin/startlordos                  the desktop from a text console, as startx
#   /usr/lib/lordos/lordos-splash         boot splash hand-off (Plymouth → LordOS, docs/SESSIONS.md)
#   /usr/share/backgrounds/lordos/        the wallpapers (<category>/lordos-<name>.jpg, thumbs/), linked
#                                         from /usr/lib/lordos/assets/wallpapers
#   /usr/share/plymouth/themes/lordos/    the boot splash theme (selected by the ISO, the Raspberry Pi
#                                         image or install.sh; the package never selects it)
#   /usr/share/grub/themes/lordos/        the boot menu theme (the ISO's disk installer and install.sh; unused on a Pi)
#   /usr/share/doc/lordos/                README, copyright, changelog, OFL-Noto.txt
#   /usr/share/glib-2.0/schemas/90_lordos.gschema.override, /etc/gtk-{3,4}.0/settings.ini
#                                         GTK's window-button layout where the session can't give its own (#52)
#   /usr/share/fonts/truetype/lordos/     Inter and JetBrains Mono again, where fontconfig and Flatpak apps see them
#   (not here: /usr/lib/lordos/assets/hwreport/, the signed tested-hardware snapshot, is the lordos-hwdata
#   package from tools/iso/mkdeb-hwdata.sh, which this one Depends on; docs/BENCHMARK.md)
#   /usr/lib/lordos/apt/lordos.sources    the signed LordOS repository on lordos.org (updates from the
#                                         Store and apt; docs/UPDATES.md): postinst copies it to
#                                         /etc/apt/sources.list.d/ when missing, postrm removes it
#   /usr/share/keyrings/lordos-archive-keyring.gpg   the key that signs that repository
#   /usr/lib/lordos/migrate, migrations/  version-to-version system migrations, run by postinst
#   /etc/kernel/postinst.d/zz-lordos-reboot-required  "restart required" after a kernel update
#   /etc/logrotate.d/lordos              rotation of /var/log/lordos (server/src/lordlog.h); logrotate is a Recommends
#   /etc/systemd/system/flatpak-system-helper.service, /etc/systemd/user/flatpak-portal.service,
#   /etc/systemd/user/flatpak-session-helper.service
#                                         links to /dev/null: Flatpak's root helper, sub-sandbox portal and session
#                                         helper masked (docs/FLATPAK.md, E5 and E5b)
#   /usr/lib/modules-load.d/lordos-drivetemp.conf    SATA disk temperatures (drivetemp) at boot
#   /usr/lib/systemd/system/smartmontools.service.d/lordos.conf  Debian's smartd stays off
#   /usr/lib/systemd/user/gnome-keyring-daemon.service.d/lordos.conf  gnome-keyring without the Secret Service
#   /usr/lib/systemd/logind.conf.d/lordos-machines.conf  a shutdown waits up to 45 s for Machines to save running machines
#   /usr/lib/tmpfiles.d/lordos-thp.conf  shared memory gets transparent huge pages where it asks for them (shmem_enabled
#                                         advise): a machine with a shared folder gets 2 MB pages (docs/VIRTUALIZATION.md 3.7.2)
#   /usr/lib/systemd/user/lordos-guest.service (+ default.target.wants), /usr/lib/udev/rules.d/71-lordos-guest.rules
#                                         LordOS as a Machines guest: lordos-guest for the signed-in person, only where the
#                                         machine's agent port org.lordos.agent exists (docs/VIRTUALIZATION.md 7.2); the
#                                         port is the guest's administrators' (sudo) too (LordOS's sessions aren't
#                                         logind seats, 6.17; never video: F9, F13)
#   /usr/lib/lordos/guest/lordos-guest-tools-<arch>.iso  the LordOS Guest Tools disc Machines puts in a Linux machine
#                                         without qemu-guest-agent (docs/VIRTUALIZATION.md 6.17); its SHA-256 is lord-vm's
#   /usr/share/applications/lordos-send-to-host.desktop, /usr/share/kio/servicemenus/lordos-send-to-host.desktop
#                                         "Send to LordOS" in the file managers of a LordOS machine (docs/VIRTUALIZATION.md 6.21)
#   /usr/lib/systemd/system-shutdown/lordos-guest  systemd-shutdown's hook: in a Machines guest, tells Machines whether
#                                         it powers off or restarts (lordos-guest --stopping; "Graphics 3D"); elsewhere
#                                         it ends at once
#   /usr/lib/systemd/system-sleep/lordos-lid-wake  systemd-sleep's hook (root, pre/post only): on a laptop that goes
#                                         to sleep with the lid open, the lid's ACPI wake source is off until it
#                                         wakes (GitHub #172; src/hw/lidwake.h, docs/SETTINGS.md)
#   /usr/share/chromium/extensions/lordos-video/  LordOS's own browser extension for smooth video without
#                                         hardware decoding (Debian's chromium loads every folder there;
#                                         docs/VIDEO.md). Its settings are written at login by the
#                                         admin action video-optimize, not shipped (postrm removes them)
set -eu
OUT=${1:?uso: mkdeb.sh salida.deb}
ROOT=$(pwd)
VERSION=$(sed -n 's/.*"version": *"\([^"]*\)".*/\1/p' package.json | head -1)
[ -x server/build/lord-server ] || { echo "missing server/build/lord-server (make -C server)" >&2; exit 1; }
# the conformance tool's test hooks live only in build/lord-server-test (-DLORD_TEST_HOOKS): never in a package
if grep -q -a 'lordos-test-hooks' server/build/lord-server; then echo "server/build/lord-server holds the test hooks (a lord-server-test build?): refusing" >&2; exit 1; fi
[ -x server/build/lord-netperm ] || { echo "missing server/build/lord-netperm (make -C server; clang for BPF)" >&2; exit 1; }
# Without clang, make builds lord-netperm with no BPF programs: the firewall then enforces no rule at all, and only
# Monitor → Firewall says so. 0.8.8.6 to 0.8.9.2 shipped like that. No ALLOW_MISSING for this one.
if grep -q fw.bpfNotBuilt server/build/lord-netperm; then
    echo "server/build/lord-netperm was built without BPF, so the firewall would enforce nothing: install clang, then make -C server" >&2
    exit 1
fi
[ -x server/build/lord-netd ] || { echo "missing server/build/lord-netd (make -C server)" >&2; exit 1; }
[ -x server/build/lord-fand ] || { echo "missing server/build/lord-fand (make -C server)" >&2; exit 1; }
[ -x server/build/lord-browser-prefs ] || { echo "missing server/build/lord-browser-prefs (make -C server)" >&2; exit 1; }
[ -x server/build/lordos-lid-wake ] || { echo "missing server/build/lordos-lid-wake (make -C server)" >&2; exit 1; }
[ -x server/build/lordos-sysreport ] || { echo "missing server/build/lordos-sysreport (make -C server)" >&2; exit 1; }
[ -x server/build/machines ] || { echo "missing server/build/machines (make -C server)" >&2; exit 1; }
[ -x server/build/lumo ] || { echo "missing server/build/lumo (make -C server)" >&2; exit 1; }
[ -x server/build/lordos-mcp ] || { echo "missing server/build/lordos-mcp (make -C server)" >&2; exit 1; }
[ -x server/build/lord-sessiond ] || { echo "missing server/build/lord-sessiond (make -C server, with libssl-dev, libsrtp2-dev and libusrsctp-dev)" >&2; exit 1; }
# The helpers make builds only when their -dev packages are installed (docs/VM-SETUP.md). A package without one of
# them loses a feature with no error anywhere (0.8.8.6 shipped without lord-media: Screenshots saved and copied
# nothing), so each one is required here. ALLOW_MISSING="lord-tts …" leaves out the ones named, on purpose.
missing=""
for h in lord-media:"libavcodec-dev libavformat-dev libavutil-dev libswscale-dev libswresample-dev libva-dev" \
         lord-stream:"libavcodec-dev libavformat-dev" lord-studio:"libavcodec-dev libavformat-dev" \
         lord-doc:"libpoppler-glib-dev libarchive-dev" lord-ocr:"libtesseract-dev" lord-tts:"tools/tts/fetch-audiocpp.sh" \
         lord-upscale:"tools/upscale/fetch-ncnn.sh" \
         lord-screencast:"libpipewire-0.3-dev" \
         lord-vmdisplay:"libsystemd-dev" lord-vault:"" lord-maild:"" lord-bench:"" lord-clean:"" lord-lan:"" lord-fetch:"" lord-hidpp:"" lord-nvgpu:"" lord-spell:"" lord-appstream:"" \
         lord-tls:"" lord-sql:"" lord-sftp:"" lord-vm:"" lord-vmunpack:"" lord-pgpv:"" lord-llm:"" lordos-guest:"" lord-themec:""; do
    b=${h%%:*}; need=${h#*:}
    [ -x "server/build/$b" ] && continue
    case " ${ALLOW_MISSING:-} " in *" $b "*) echo "mkdeb: leaving out $b (ALLOW_MISSING)" >&2; continue ;; esac
    missing="$missing\n  server/build/$b${need:+  (needs $need)}"
done
[ -z "$missing" ] || { printf "missing helpers, the package would ship without them:$missing\nmake -C server after installing what they need, or ALLOW_MISSING=\"name …\" to leave one out on purpose\n" >&2; exit 1; }
# Every program server/Makefile and server/mk/*.mk build must be installed below or named here as not shipped (tests,
# development tools, lord-web in its own package): 0.8.9.6.2's ws171 left lord-themec out, and Settings → Appearance →
# Install from a file failed on every installed system. A new helper fails the package until it has a line.
NOT_SHIPPED=" bpf2c clip-offers gpu-contention lan-list lan-scan lbcorpus lock-seat lord-llm-abi5 lord-llm-norule lord-media-encfail
 lord-media-hwfall lordos-fetch lordos-guest-asan lordvm-dev lord-web mkguestiso seat-cycle softfido upscale-run vm-link-tool
 vm-net-cli-dummy wl-globals moddrag-x11 xpopup-x11 "
unlisted=""
for b in $(grep -ohE '^build/[A-Za-z0-9_.-]+:' server/Makefile server/mk/*.mk | sed 's|^build/||; s|:$||' |
           grep -vE 'test|check|bench$|cli$|fuzz|harness|dump|demo|probe|fake|scene|walk|e2e|-client$|\.o$' | sort -u); do
    case " $(echo $NOT_SHIPPED) " in *" $b "*) continue ;; esac
    grep -q "server/build/$b\b\|for b in .*\b$b\b" "$ROOT/tools/iso/mkdeb.sh" || unlisted="$unlisted $b"
done
[ -z "$unlisted" ] || { echo "mkdeb: built by server/ but neither packaged nor listed as not shipped:$unlisted" >&2; exit 1; }
[ -f themes/greeter/theme.bundle.js ] || { echo "missing the login screen (npm run build)" >&2; exit 1; }
for t in themes/*/theme.bundle.js; do [ -f "$t" ] || { echo "built themes missing (npm run build)" >&2; exit 1; }; done

PKG=$(mktemp -d)
trap 'rm -rf "$PKG"' EXIT
L="$PKG/usr/lib/lordos"
install -d "$L/bin" "$L/themes" "$L/assets" "$PKG/usr/lib/systemd/system" "$PKG/usr/share/doc/lordos" "$PKG/DEBIAN"
install -m 755 server/build/lord-server "$L/bin/lord-server"
install -m 755 server/build/lord-sessiond "$L/bin/lord-sessiond"
install -m 755 server/build/lord-netd "$L/bin/lord-netd"
install -m 755 server/build/lord-netperm "$L/bin/lord-netperm"
install -m 755 server/build/lord-fand "$L/bin/lord-fand"
# /usr/bin/pkexec on LordOS: postinst diverts the real one and links this (docs/PRIVACY.md, "Authentication for Linux apps")
install -m 755 server/build/lord-pkexec "$L/bin/lord-pkexec"
# the live ISO's unattended install (docs/UNATTENDED.md); its unit is enabled only on the ISO (tools/iso/build.sh)
install -m 755 server/build/lord-autoinstall "$L/bin/lord-autoinstall"
# migration 009's tool (src/pkg/browserprefs_tool.c): browserprefs.c and the JSON reader only, no arguments
install -m 755 server/build/lord-browser-prefs "$L/bin/lord-browser-prefs"
# systemd-sleep runs every program in this folder as root with pre|post and the kind of sleep; this one only
# turns an open lid's ACPI wake source off before sleep and back on after (#172; src/hw/lidwake_tool.c)
install -d "$PKG/usr/lib/systemd/system-sleep"
install -m 755 server/build/lordos-lid-wake "$PKG/usr/lib/systemd/system-sleep/lordos-lid-wake"
# strip for the package's architecture: the host's strip can't read another architecture's binaries
# (an aarch64 server/build packaged on x86-64 by tools/rpi/build-img.sh), and its errors are ignored below
STRIP=strip
if [ "${DEB_ARCH:-}" = arm64 ] && [ "$(dpkg --print-architecture)" != arm64 ]; then
    STRIP=aarch64-linux-gnu-strip
    command -v "$STRIP" > /dev/null || { echo "missing $STRIP (binutils-aarch64-linux-gnu)" >&2; exit 1; }
fi
# the LordOS Imager's first-run file applier (Raspberry Pi image, rpi/firstboot; docs/IMAGER.md)
install -m 755 server/build/lordos-firstrun "$L/bin/lordos-firstrun"
# System Information's report and LordBench for a terminal, SSH or CI; lord-server never runs it. In the
# LordOS folder because `bench` only starts the lord-bench next to its own binary (/proc/self/exe)
install -d "$PKG/usr/bin"
install -m 755 server/build/lordos-sysreport "$L/bin/lordos-sysreport"
"$STRIP" --strip-unneeded "$L/bin/lordos-sysreport" 2>/dev/null || true
ln -s ../lib/lordos/bin/lordos-sysreport "$PKG/usr/bin/lordos-sysreport"
ln -s ../lib/lordos/bin/lordos-sysreport "$PKG/usr/bin/lordos-fetch"
# `fastfetch` and `neofetch` run lordos-fetch until the real package is installed: the folder is the last one in
# PATH (profile.d below and lord-sessiond's session PATH), so the real /usr/bin/fastfetch comes first
install -D -m 755 packaging/fallback-bin/fastfetch "$L/fallback-bin/fastfetch"
ln -s fastfetch "$L/fallback-bin/neofetch"
install -D -m 644 packaging/profile.d/lordos-fallback.sh "$PKG/etc/profile.d/lordos-fallback.sh"
install -m 755 packaging/bin/lordos-issue "$PKG/usr/bin/lordos-issue"
install -m 755 packaging/bin/lordos-dm-check "$L/lordos-dm-check"
# Machines from the terminal: in the LordOS folder because it runs the lord-vm next to its own binary (/proc/self/exe)
# and reads its texts from ../assets
install -m 755 server/build/machines "$L/bin/machines"
"$STRIP" --strip-unneeded "$L/bin/machines" 2>/dev/null || true
ln -s ../lib/lordos/bin/machines "$PKG/usr/bin/machines"
ln -s ../lib/lordos/bin/machines "$PKG/usr/bin/lordvm"
install -d "$PKG/usr/share/bash-completion/completions"
install -m 644 packaging/bash-completion/machines "$PKG/usr/share/bash-completion/completions/machines"
ln -s machines "$PKG/usr/share/bash-completion/completions/lordvm"
# ✨ AI Writing from the terminal: in the LordOS folder because it reads its texts from ../assets (lumo.json)
install -m 755 server/build/lumo "$L/bin/lumo"
"$STRIP" --strip-unneeded "$L/bin/lumo" 2>/dev/null || true
ln -s ../lib/lordos/bin/lumo "$PKG/usr/bin/lumo"
# Hands: next to lord-server, which its --headless QA desktop starts (with ../themes and ../assets)
install -m 755 server/build/lordos-mcp "$L/bin/lordos-mcp"
"$STRIP" --strip-unneeded "$L/bin/lordos-mcp" 2>/dev/null || true
ln -s ../lib/lordos/bin/lordos-mcp "$PKG/usr/bin/lordos-mcp"
# the visual test bench: a plain Wayland client, launched like any Linux app
[ -x server/build/lordos-testbench ] && {
    install -m 755 server/build/lordos-testbench "$PKG/usr/bin/lordos-testbench"
    "$STRIP" --strip-unneeded "$PKG/usr/bin/lordos-testbench" 2>/dev/null || true
    install -d "$PKG/usr/share/applications"
    install -m 644 packaging/desktop/lordos-testbench.desktop "$PKG/usr/share/applications/lordos-testbench.desktop"
    # lordos-testbench --toolkits in a Terminal window (docs/TOOLKIT-AUDIT.md): System Information's hardware report
    # opens it when "Include framework compatibility" is ticked and the saved result is older than a day
    install -m 644 packaging/desktop/lordos-toolkit-audit.desktop "$PKG/usr/share/applications/lordos-toolkit-audit.desktop"
}
# isolated PDF and archive helper (optional: make skips it without libpoppler-glib-dev/libarchive-dev);
# lord-server only launches the lord-doc in its own folder
[ -x server/build/lord-doc ] && install -m 755 server/build/lord-doc "$L/bin/lord-doc"
# Claude Code's status line bridge for the Terminal's status bar (docs/TERMINAL.md); Claude Code runs it, not lord-server
install -m 755 server/build/lord-claude-status "$L/bin/lord-claude-status"
# text to speech (docs/VOICE.md): `say` (lord-say, no libraries) and its sandboxed engine lord-tts, the only one that
# links audio.cpp/ggml, with those libraries in lib/tts (ggml loads its CPU and Vulkan backends from there). Optional:
# make skips lord-tts without tools/tts/fetch-audiocpp.sh's source; no voice model is installed (Settings -> AI -> Voice)
install -m 755 server/build/lord-say "$L/bin/lord-say"
if [ -x server/build/lord-tts ]; then
    install -m 755 server/build/lord-tts "$L/bin/lord-tts"
    mkdir -p "$L/lib/tts"
    cp -P server/build/lib/tts/*.so* "$L/lib/tts/"
    for f in "$L"/lib/tts/*.so*; do [ -L "$f" ] || { chmod 644 "$f"; "$STRIP" --strip-unneeded "$f" 2>/dev/null || true; }; done
    # audio.cpp's description of Kyutai's HD model folders (server/mk/tts.mk; lord-tts reads it, docs/VOICE.md)
    install -m 644 server/build/lib/tts/pocket_tts_dir.json "$L/lib/tts/pocket_tts_dir.json"
fi
# Sentinela's launcher (docs/SENTINELA.md): lord-server starts only the lord-llm next to it, which runs LordOS's
# llama-server (the llama.cpp package, installed from Settings with a model) in its sandbox; libc only
install -m 755 server/build/lord-llm "$L/bin/lord-llm"
# isolated text recognition helper, Screenshots' "copy the text" (optional: make skips it without libtesseract-dev)
[ -x server/build/lord-ocr ] && install -m 755 server/build/lord-ocr "$L/bin/lord-ocr"
# lord-upscale (approved 2026-11-28; docs/AI.md "Image"): Real-ESRGAN in its sandbox, the only binary that links ncnn
# (statically, tools/upscale/fetch-ncnn.sh's pinned release). No model ships here: lordos-ai-esrgan-x4 and
# lordos-ai-esrgan-x4-anime install them (Settings -> AI -> Image, the Store; tools/upscale/build-model-debs.sh)
[ -x server/build/lord-upscale ] && install -m 755 server/build/lord-upscale "$L/bin/lord-upscale"
[ -x "$L/bin/lord-upscale" ] && { "$STRIP" --strip-unneeded "$L/bin/lord-upscale" 2>/dev/null || true; }
# DEBUG_SYMBOLS=1 (test packages): the symbols of lord-server and lord-sessiond, kept next to the package as
# <output>.debug/<name>.debug (objcopy --only-keep-debug; never inside the .deb). A crash report's
# "lord-server(+0x2c45e7)" (src/wdog.h) or the kernel's "segfault ... in lord-server[2c45e7,...]" then resolves with
#   addr2line -f -i -e <output>.debug/lord-server.debug 0x2c45e7
# (the stripped binary keeps its GNU build id, the same as the .debug file's)
if [ "${DEBUG_SYMBOLS:-0}" = 1 ]; then
    DBG="${OUT%.deb}.debug"
    OBJCOPY="${STRIP%strip}objcopy"
    mkdir -p "$DBG"
    for b in lord-server lord-sessiond; do
        "$OBJCOPY" --only-keep-debug "$L/bin/$b" "$DBG/$b.debug" || { echo "could not keep the symbols of $b" >&2; exit 1; }
    done
    echo "symbols: $DBG"
fi
"$STRIP" --strip-unneeded "$L/bin/lord-server" "$L/bin/lord-sessiond" "$L/bin/lord-netd" "$L/bin/lord-netperm" "$L/bin/lord-fand" "$L/bin/lord-pkexec" "$L/bin/lord-autoinstall" "$L/bin/lord-browser-prefs" "$L/bin/lordos-firstrun" "$PKG/usr/lib/systemd/system-sleep/lordos-lid-wake" 2>/dev/null || true
[ -x "$L/bin/lord-doc" ] && { "$STRIP" --strip-unneeded "$L/bin/lord-doc" 2>/dev/null || true; }
[ -x "$L/bin/lord-ocr" ] && { "$STRIP" --strip-unneeded "$L/bin/lord-ocr" 2>/dev/null || true; }
"$STRIP" --strip-unneeded "$L/bin/lord-claude-status" "$L/bin/lord-say" "$L/bin/lord-llm" 2>/dev/null || true
[ -x "$L/bin/lord-tts" ] && { "$STRIP" --strip-unneeded "$L/bin/lord-tts" 2>/dev/null || true; }
# lord-server only launches the lord-media in its own folder (media: video, photos, camera, recorder)
[ -x server/build/lord-media ] && install -m 755 server/build/lord-media "$L/bin/lord-media"
[ -x "$L/bin/lord-media" ] && { "$STRIP" --strip-unneeded "$L/bin/lord-media" 2>/dev/null || true; }
# lord-stream (0.8.8.10): lord-media's player with internet sockets only, for cameras and IPTV (docs/MEDIA.md "Network streams")
[ -x server/build/lord-stream ] && install -m 755 server/build/lord-stream "$L/bin/lord-stream"
[ -x "$L/bin/lord-stream" ] && { "$STRIP" --strip-unneeded "$L/bin/lord-stream" 2>/dev/null || true; }
# lord-studio (LordOS Studio, docs/CAMERA-STUDIO-PLAN.md): lord-media's camera with the effects; its models are in
# assets/studio/models (SHA-256 pinned in server/src/media/studio/models.h), Google's Apache-2.0 notice in the docs
[ -x server/build/lord-studio ] && install -m 755 server/build/lord-studio "$L/bin/lord-studio"
[ -x "$L/bin/lord-studio" ] && { "$STRIP" --strip-unneeded "$L/bin/lord-studio" 2>/dev/null || true; }
# lord-vault: Passwords and the system keyring (docs/PASSWORDS.md); lord-server only launches the one in its own folder
[ -x server/build/lord-vault ] && install -m 755 server/build/lord-vault "$L/bin/lord-vault"
[ -x "$L/bin/lord-vault" ] && { "$STRIP" --strip-unneeded "$L/bin/lord-vault" 2>/dev/null || true; }
# lord-maild: IMAP/SMTP/CalDAV/CardDAV with TLS for Mail (docs/MAIL.md); lord-server only launches the one in its own folder
[ -x server/build/lord-maild ] && install -m 755 server/build/lord-maild "$L/bin/lord-maild"
[ -x "$L/bin/lord-maild" ] && { "$STRIP" --strip-unneeded "$L/bin/lord-maild" 2>/dev/null || true; }
# lord-bench (0.8.6): LordBench's sandboxed workloads (docs/BENCHMARK.md); lord-server only launches the one in its own folder
[ -x server/build/lord-bench ] && install -m 755 server/build/lord-bench "$L/bin/lord-bench"
[ -x "$L/bin/lord-bench" ] && { "$STRIP" --strip-unneeded "$L/bin/lord-bench" 2>/dev/null || true; }
# lord-clean (0.8.7): Cleaner's sandboxed read-only scanner (docs/CLEANER-ARCHITECTURE.md); lord-server only launches the one in its own folder
[ -x server/build/lord-clean ] && install -m 755 server/build/lord-clean "$L/bin/lord-clean"
[ -x "$L/bin/lord-clean" ] && { "$STRIP" --strip-unneeded "$L/bin/lord-clean" 2>/dev/null || true; }
# lord-lan (0.8.7): reads what the local network answers for Files → Network, sandboxed (docs/FILES.md, "Network")
[ -x server/build/lord-lan ] && install -m 755 server/build/lord-lan "$L/bin/lord-lan"
[ -x "$L/bin/lord-lan" ] && { "$STRIP" --strip-unneeded "$L/bin/lord-lan" 2>/dev/null || true; }
# lord-hidpp (0.8.8.10): the battery of Logitech devices; setgid lordos-hidpp, set by postinst (dpkg-statoverride)
[ -x server/build/lord-hidpp ] && install -m 755 server/build/lord-hidpp "$L/bin/lord-hidpp"
[ -x "$L/bin/lord-hidpp" ] && { "$STRIP" --strip-unneeded "$L/bin/lord-hidpp" 2>/dev/null || true; }
# lord-appstream (Flatpak phase 1, E7): reads Flathub's catalog in its sandbox; only the C library (docs/FLATPAK.md)
[ -x server/build/lord-appstream ] && install -m 755 server/build/lord-appstream "$L/bin/lord-appstream"
[ -x "$L/bin/lord-appstream" ] && { "$STRIP" --strip-unneeded "$L/bin/lord-appstream" 2>/dev/null || true; }
# lord-themec (0.8.9.6.2): a community theme's .zip checked and built in the helpers' sandbox; lord-server starts only the
# one next to it (ui/js_theme.c helper_path; AGENTS.md "lord-themec")
install -m 755 server/build/lord-themec "$L/bin/lord-themec"
"$STRIP" --strip-unneeded "$L/bin/lord-themec" 2>/dev/null || true
# lord-rdesk (0.8.7): one RDP or VNC connection, sandboxed (docs/FILES.md, "Remote desktop")
install -m 755 server/build/lord-rdesk "$L/bin/lord-rdesk"
"$STRIP" --strip-unneeded "$L/bin/lord-rdesk" 2>/dev/null || true
# Machines (0.8.9, alpha internals): lord-vm supervises one machine, lord-vmdisplay carries its picture and input
# (docs/VIRTUALIZATION.md, "Phase 1 implementation"). QEMU and passt aren't dependencies: Machines asks for them.
for b in lord-vm lord-vmdisplay; do
    [ -x "server/build/$b" ] && install -m 755 "server/build/$b" "$L/bin/$b"
    [ -x "$L/bin/$b" ] && { "$STRIP" --strip-unneeded "$L/bin/$b" 2>/dev/null || true; }
done
# lord-vm-usb.so: preloaded by lord-vm into the QEMU of a machine with USB devices on, so that its libusb looks for no
# device of its own (docs/VIRTUALIZATION.md 6.6; AGENTS.md "Machines' USB devices"); root's, 644, at this fixed path only
if [ -f server/build/lord-vm-usb.so ]; then
    install -D -m 644 server/build/lord-vm-usb.so "$L/lib/lord-vm-usb.so"
    "$STRIP" --strip-unneeded "$L/lib/lord-vm-usb.so" 2>/dev/null || true
fi
# lordos-venus-shim.so: preloaded by lord-vm into the QEMU of a machine with Vulkan (venus), so virglrenderer takes the
# render server's connection lord-vm made instead of forking one (docs/VIRTUALIZATION.md 3.3, 6.10); root's, 644, fixed path
if [ -f server/build/lordos-venus-shim.so ]; then
    install -D -m 644 server/build/lordos-venus-shim.so "$L/lib/lordos-venus-shim.so"
    "$STRIP" --strip-unneeded "$L/lib/lordos-venus-shim.so" 2>/dev/null || true
fi
# lordos-guest (0.8.9 beta): the clipboard helper Machines copies into a guest of this architecture (Install Agent)
if [ -x server/build/lordos-guest ]; then
    install -d "$L/guest"
    install -m 755 server/build/lordos-guest "$L/guest/lordos-guest-${DEB_ARCH:-$(dpkg --print-architecture)}"
    "$STRIP" --strip-unneeded "$L/guest/lordos-guest-${DEB_ARCH:-$(dpkg --print-architecture)}" 2>/dev/null || true
    # and for LordOS itself as a Machines guest: lordos-guest.service (a user unit, on by default) runs it only where the
    # machine's guest agent port exists (docs/VIRTUALIZATION.md 7.2), so a LordOS machine has its agent from the first boot
    ln -sfn "lordos-guest-${DEB_ARCH:-$(dpkg --print-architecture)}" "$L/guest/lordos-guest"
    install -D -m 644 packaging/systemd/lordos-guest.service "$PKG/usr/lib/systemd/user/lordos-guest.service"
    install -d "$PKG/usr/lib/systemd/user/default.target.wants"
    ln -sfn ../lordos-guest.service "$PKG/usr/lib/systemd/user/default.target.wants/lordos-guest.service"
    install -D -m 644 packaging/udev/71-lordos-guest.rules "$PKG/usr/lib/udev/rules.d/71-lordos-guest.rules"
    install -D -m 755 packaging/systemd/lordos-guest-shutdown "$PKG/usr/lib/systemd/system-shutdown/lordos-guest"
    # "Send to LordOS" (docs/VIRTUALIZATION.md 6.21): Open With for every file, and Dolphin's service menu; the helper by
    # its packaged path, which isn't in PATH
    install -d "$PKG/usr/share/applications" "$PKG/usr/share/kio/servicemenus"
    sed 's|^Exec=lordos-guest |Exec=/usr/lib/lordos/guest/lordos-guest |' tools/guest/lordos-send-to-host.desktop >"$PKG/usr/share/applications/lordos-send-to-host.desktop"
    chmod 644 "$PKG/usr/share/applications/lordos-send-to-host.desktop"
    sed 's|^Exec=lordos-guest |Exec=/usr/lib/lordos/guest/lordos-guest |' tools/guest/lordos-send-to-host-kde.desktop >"$PKG/usr/share/kio/servicemenus/lordos-send-to-host.desktop"
    chmod 755 "$PKG/usr/share/kio/servicemenus/lordos-send-to-host.desktop"
fi
# the LordOS Guest Tools disc (docs/VIRTUALIZATION.md 6.17): a read-only ISO with lordos-guest, install.sh and its
# checksum, which Machines puts in the CD drive of a Linux machine without qemu-guest-agent. lord-vm attaches it only if
# its SHA-256 is the one compiled into it (the same make built both), so it's copied as it is: never stripped or changed
if [ -f server/build/lordos-guest-tools.iso ]; then
    install -D -m 644 server/build/lordos-guest-tools.iso "$L/guest/lordos-guest-tools-${DEB_ARCH:-$(dpkg --print-architecture)}.iso"
else
    case " ${ALLOW_MISSING:-} " in *" lordos-guest-tools.iso "*) echo "mkdeb: leaving out lordos-guest-tools.iso (ALLOW_MISSING)" >&2 ;;
    *) echo "missing server/build/lordos-guest-tools.iso (make -C server)" >&2; exit 1 ;; esac
fi
# lordos-guest-win.exe: the LordOS guest tools Machines installs into a Windows guest (x86-64), cross-built with mingw-w64
# on the build machine (server/mk/vm.mk); an amd64 package without it can't give Windows guests their clipboard, display
# size or apps mode, so it's required there (ALLOW_MISSING="lordos-guest-win.exe" to leave it out on purpose)
if [ -f server/build/lordos-guest-win.exe ]; then
    install -d "$L/guest/windows"
    install -m 644 server/build/lordos-guest-win.exe "$L/guest/windows/lordos-guest-win.exe"
elif [ "${DEB_ARCH:-$(dpkg --print-architecture)}" = amd64 ]; then
    case " ${ALLOW_MISSING:-} " in *" lordos-guest-win.exe "*) echo "mkdeb: leaving out lordos-guest-win.exe (ALLOW_MISSING)" >&2 ;;
    *) echo "missing server/build/lordos-guest-win.exe (make -C server, with gcc-mingw-w64-x86-64-posix)" >&2; exit 1 ;; esac
fi
# lordos-gvt-gop.rom: LordOS's own UEFI GOP option ROM for Intel GVT-g vGPUs (firmware/gvt-gop, MIT), which lord-vm gives
# QEMU for a machine with a graphics card (docs/MACHINES-GPU.md, Mode A). Building it needs EDK2 (a download and a few
# minutes), so the package takes the reproducible build committed in firmware/gvt-gop/prebuilt, checked against its
# SHA256SUMS; tools/firmware/build-gvt-gop.sh makes the same bytes (firmware/gvt-gop/README.md, "Prebuilt")
if [ "${DEB_ARCH:-$(dpkg --print-architecture)}" = amd64 ]; then
    (cd firmware/gvt-gop/prebuilt && sha256sum -c --quiet SHA256SUMS) || { echo "firmware/gvt-gop/prebuilt: the ROM doesn't match its SHA256SUMS" >&2; exit 1; }
    install -d "$L/firmware"
    install -m 644 firmware/gvt-gop/prebuilt/lordos-gvt-gop.rom "$L/firmware/lordos-gvt-gop.rom"
fi
# lord-sql (0.8.8.7): the Databases app's MySQL / MariaDB client, sandboxed (docs/DATABASES.md)
[ -x server/build/lord-sql ] && install -m 755 server/build/lord-sql "$L/bin/lord-sql"
[ -x "$L/bin/lord-sql" ] && { "$STRIP" --strip-unneeded "$L/bin/lord-sql" 2>/dev/null || true; }
# lord-pgpv (0.8.9, approved 2026-11-22): checks the OpenPGP signature of a system the person added to Machines, in its
# sandbox, on memfds lord-server hands it (docs/VIRTUALIZATION.md 5.6.1)
[ -x server/build/lord-pgpv ] && install -m 755 server/build/lord-pgpv "$L/bin/lord-pgpv"
[ -x "$L/bin/lord-pgpv" ] && { "$STRIP" --strip-unneeded "$L/bin/lord-pgpv" 2>/dev/null || true; }
# lord-nvgpu (approved 2026-11-24): Monitor → GPU's NVIDIA numbers, the only program that loads NVML, sandboxed;
# lord-server starts it next to itself only while the GPU view is on screen (docs/MONITOR.md, "NVIDIA")
[ -x server/build/lord-nvgpu ] && install -m 755 server/build/lord-nvgpu "$L/bin/lord-nvgpu"
[ -x "$L/bin/lord-nvgpu" ] && { "$STRIP" --strip-unneeded "$L/bin/lord-nvgpu" 2>/dev/null || true; }
# lord-spell (approved 2026-11-26): the spell checker, the only program that loads Hunspell (dlopen'd from the system's
# library folders), sandboxed; lord-server starts it next to itself with the dictionaries as descriptors (docs/SPELLING.md)
[ -x server/build/lord-spell ] && install -m 755 server/build/lord-spell "$L/bin/lord-spell"
[ -x "$L/bin/lord-spell" ] && { "$STRIP" --strip-unneeded "$L/bin/lord-spell" 2>/dev/null || true; }
# lord-vmunpack (0.8.9, approved 2026-11-23): unpacks a machine group's verified archive (Whonix's KVM disks) in its
# sandbox, from descriptors lord-vm hands it (docs/VIRTUALIZATION.md 19.6); next to lord-vm, which starts it
[ -x server/build/lord-vmunpack ] && install -m 755 server/build/lord-vmunpack "$L/bin/lord-vmunpack"
[ -x "$L/bin/lord-vmunpack" ] && { "$STRIP" --strip-unneeded "$L/bin/lord-vmunpack" 2>/dev/null || true; }
# lord-sftp (0.8.8.7): the Terminal's Files mode, SFTP over the tab's own ssh session, sandboxed (docs/TERMINAL.md)
[ -x server/build/lord-sftp ] && install -m 755 server/build/lord-sftp "$L/bin/lord-sftp"
[ -x "$L/bin/lord-sftp" ] && { "$STRIP" --strip-unneeded "$L/bin/lord-sftp" 2>/dev/null || true; }
# lord-screencast (0.8.8.8): a screen or a window shared with a Linux app (the ScreenCast portal), sandboxed, the only
# binary that links libpipewire-0.3 (docs/WAYLAND.md "Sharing a screen or a window"); lord-server only starts this one
[ -x server/build/lord-screencast ] && install -m 755 server/build/lord-screencast "$L/bin/lord-screencast"
[ -x "$L/bin/lord-screencast" ] && { "$STRIP" --strip-unneeded "$L/bin/lord-screencast" 2>/dev/null || true; }
# lord-fetch (0.8.5): downloads the subscribed blocklists over HTTPS, sandboxed (docs/FIREWALL.md, "Blocklists")
[ -x server/build/lord-fetch ] && install -m 755 server/build/lord-fetch "$L/bin/lord-fetch"
[ -x "$L/bin/lord-fetch" ] && { "$STRIP" --strip-unneeded "$L/bin/lord-fetch" 2>/dev/null || true; }
# the app catalog (0.8.5, apt/): Store → Artificial Intelligence; pkg-source-add reads it as root
install -d "$L/apt/keys"
install -m 644 apt/catalog.json "$L/apt/catalog.json"
for k in apt/keys/*.asc; do install -m 644 "$k" "$L/apt/keys/"; done
# lord-tls (0.8.5): HTTPS for the package engine's downloads, sandboxed (docs/PACKAGES.md, "HTTPS")
[ -x server/build/lord-tls ] && install -m 755 server/build/lord-tls "$L/bin/lord-tls"
[ -x "$L/bin/lord-tls" ] && { "$STRIP" --strip-unneeded "$L/bin/lord-tls" 2>/dev/null || true; }
# FIDO2 security keys reachable by the session user (lord-sessiond sessions have no logind seat)
install -d "$PKG/usr/lib/udev/rules.d"
install -m 644 packaging/udev/71-lordos-fido.rules "$PKG/usr/lib/udev/rules.d/71-lordos-fido.rules"
install -m 644 packaging/udev/72-lordos-hidpp.rules "$PKG/usr/lib/udev/rules.d/72-lordos-hidpp.rules"
# (0.8.9.6.3) the themes of lordos-themes (tools/iso/mkdeb-themes.sh, its own signed manifest in code-manifest.d) are
# never in this package: the two file sets don't overlap (server/tests/mkdeb_themes_test.sh)
THEMES_PKG_IDS=" $(grep -v '^#' tools/iso/lordos-themes.ids | tr -s ' \n' ' ') "
for d in themes/*/; do
    n=$(basename "$d")
    [ -f "$d/theme.bundle.js" ] || continue
    case "$THEMES_PKG_IDS" in *" $n "*) continue ;; esac
    install -d "$L/themes/$n"
    install -m 644 "$d/theme.json" "$d/theme.bundle.js" "$L/themes/$n/"
    [ -d "$d/assets" ] && cp -r "$d/assets" "$L/themes/$n/"
done
cp -r assets/fonts assets/locales assets/shell assets/icons assets/mascot assets/monitor assets/help assets/fw assets/cleaner assets/machines assets/webapps assets/geo assets/desktops assets/cloud assets/flatpak assets/studio assets/ai "$L/assets/"
# the makers' keys Machines' download catalog pins (assets/machines/systems.json "keys"; docs/VIRTUALIZATION.md 3.9):
# the admin helper checks each checksum list's signature with them before it trusts a hash
install -d "$L/assets/machines/keys"
install -m 644 packaging/keys/machines/*.asc "$L/assets/machines/keys/"
# the wallpaper collection (assets/wallpapers/README.md): once, in the standard place for desktop
# backgrounds; lord-server reaches it as asset:wallpapers/… through the link. Only the JPEGs, the
# thumbnails and the README (index.json is bundled into the SDK at build time); motion.json and the built-in
# moving wallpaper (docs/WALLPAPERS.md).
install -d "$PKG/usr/share/backgrounds/lordos"
( cd assets/wallpapers && find . -name '*.jpg' -o -name README.md -o -name motion.json -o -name '*.mp4' ) | while read -r f; do
    install -D -m 644 "assets/wallpapers/$f" "$PKG/usr/share/backgrounds/lordos/$f"
done
ln -s /usr/share/backgrounds/lordos "$L/assets/wallpapers"
# each isolated app's process (lord-server --app) loads its runtime from here
[ -f assets/app-host.bundle.js ] || { echo "missing assets/app-host.bundle.js (npm run build)" >&2; exit 1; }
install -m 644 assets/app-host.bundle.js "$L/assets/app-host.bundle.js"
# (0.8.9.6.2) the host of a community theme (runtime/theme-host.js, in the code manifest): LordOS's code that runs a
# community theme's restricted realm; without it the code check refuses the package
[ -f assets/theme-host.bundle.js ] || { echo "missing assets/theme-host.bundle.js (npm run build)" >&2; exit 1; }
install -m 644 assets/theme-host.bundle.js "$L/assets/theme-host.bundle.js"
# system apps that run as their own sandboxed process (manifest "process": "isolated"; e.g. Passwords)
[ -d assets/sysapps ] && cp -r assets/sysapps "$L/assets/"
# verified system code (docs/SIGNING.md): the manifest of every bundle above and, for a release, its
# signature made on the maintainer's machine (tools/release/sign-code.sh). lord-server checks the
# staged tree exactly as a session will; a release build (RELEASE=1) needs the signature.
[ -f code-manifest.json ] || { echo "missing code-manifest.json (npm run build writes it)" >&2; exit 1; }
install -m 644 code-manifest.json "$L/code-manifest.json"
[ -f code-manifest.sig ] && install -m 644 code-manifest.sig "$L/code-manifest.sig"
if [ "${REQUIRE_SIGNED_CODE:-0}" = 1 ] && [ ! -f "$L/code-manifest.sig" ]; then
    echo "missing code-manifest.sig: sign the manifest on the maintainer's machine (tools/release/sign-code.sh)" >&2; exit 1
fi
# a release: every app that changed since the previous release has a new version (tools/app-versions.mjs, #91)
if [ "${REQUIRE_SIGNED_CODE:-0}" = 1 ] && [ -d .git ]; then node tools/app-versions.mjs || exit 1; fi
# (0.8.7) the tested-hardware snapshot for System Information's Compatibility panel is not in this package: it
# is lordos-hwdata (tools/iso/mkdeb-hwdata.sh, Depends below), so a newer one can be published between releases
# the check is the same on any architecture: building another architecture's package on this host
# (tools/rpi/build-img.sh on x86-64 with an aarch64 server/build), CODE_CHECK_SERVER names a
# lord-server built for this host from the same tree
"${CODE_CHECK_SERVER:-server/build/lord-server}" --check-code "$L" > "$PKG/code-check.log" 2>&1 || {
    tail -20 "$PKG/code-check.log" >&2; echo "the staged system code does not match code-manifest.json" >&2; exit 1; }
tail -1 "$PKG/code-check.log"; rm -f "$PKG/code-check.log"
install -m 755 tools/iso/rootfs/usr/lib/lordos/lordos-live-prep "$L/lordos-live-prep"
# lordos-testbench --toolkits: one small Python 3 harness per GUI toolkit (docs/TOOLKIT-AUDIT.md). x11.py needs only
# the standard library; the GTK and Qt ones use only bindings that are already installed (python3-gi, PyQt5, PyQt6)
# and report "not installed" otherwise: no Depends, nothing pulled in. New files, no migration.
install -d "$L/toolkit-audit"
for f in tools/toolkit-audit/*.py; do
    case "$f" in *_test.py) continue ;; esac
    install -m 644 "$f" "$L/toolkit-audit/${f##*/}"
done
# updates in place (docs/UPDATES.md): the repository, its key, the migrations and the restart notice
install -D -m 644 packaging/apt/lordos.sources "$L/apt/lordos.sources"
install -D -m 644 packaging/keys/lordos-archive-keyring.gpg "$PKG/usr/share/keyrings/lordos-archive-keyring.gpg"
install -m 755 packaging/migrations/migrate "$L/migrate"
install -d "$L/migrations"
install -m 644 packaging/migrations/[0-9][0-9][0-9]-*.sh "$L/migrations/"
install -D -m 755 packaging/kernel/zz-lordos-reboot-required "$PKG/etc/kernel/postinst.d/zz-lordos-reboot-required"
# the logs' rotation (server/src/lordlog.h, docs/SYSTEM.md "Log files"); the folders come from migration 007
install -D -m 644 packaging/logrotate/lordos "$PKG/etc/logrotate.d/lordos"
install -D -m 644 tools/iso/rootfs/etc/wireplumber/wireplumber.conf.d/lordos-bluez.conf "$PKG/etc/wireplumber/wireplumber.conf.d/lordos-bluez.conf"
# a Bluetooth headset plays in high fidelity until its microphone is chosen (issue #78, docs/SOUND.md)
install -D -m 644 tools/iso/rootfs/etc/wireplumber/wireplumber.conf.d/lordos-bluez-profiles.conf "$PKG/etc/wireplumber/wireplumber.conf.d/lordos-bluez-profiles.conf"
install -D -m 644 tools/iso/rootfs/etc/wireplumber/wireplumber.conf.d/lordos-volume.conf "$PKG/etc/wireplumber/wireplumber.conf.d/lordos-volume.conf"
install -D -m 644 tools/iso/rootfs/etc/pipewire/pipewire-pulse.conf.d/lordos-no-modules.conf "$PKG/etc/pipewire/pipewire-pulse.conf.d/lordos-no-modules.conf"
# LordOS Studio's Noise Reduction (E-S6, docs/CAMERA-STUDIO-PLAN.md 7): one more microphone from PipeWire's own echo-cancel
# module with WebRTC; static, read by each user's pipewire at its next start
install -D -m 644 tools/iso/rootfs/usr/share/pipewire/pipewire.conf.d/lordos-voice.conf "$PKG/usr/share/pipewire/pipewire.conf.d/lordos-voice.conf"
# in a virtual machine only: more headroom for emulated sound cards (docs/SOUND.md, "Virtual machines")
install -D -m 644 tools/iso/rootfs/etc/wireplumber/wireplumber.conf.d/lordos-vm-audio.conf "$PKG/etc/wireplumber/wireplumber.conf.d/lordos-vm-audio.conf"
# vmwgfx only on VMware itself; elsewhere it removes the firmware framebuffer and fails (docs/ISO.md)
install -D -m 644 tools/iso/rootfs/etc/modprobe.d/lordos-vmwgfx.conf "$PKG/etc/modprobe.d/lordos-vmwgfx.conf"
# SATA disk temperatures for Monitor → Disks: the drivetemp module at boot (docs/MONITOR.md)
install -D -m 644 tools/iso/rootfs/etc/modules-load.d/lordos-drivetemp.conf "$PKG/usr/lib/modules-load.d/lordos-drivetemp.conf"
# Debian's smartd stays off: Disks and the Monitor read SMART on demand (docs/SYSTEM.md, "smartd")
install -D -m 644 packaging/systemd/smartmontools-lordos.conf "$PKG/usr/lib/systemd/system/smartmontools.service.d/lordos.conf"
# gnome-keyring, if an app pulls it in, without its Secret Service: LordOS keeps that name (docs/PASSWORDS.md)
install -D -m 644 packaging/systemd/gnome-keyring-lordos.conf "$PKG/usr/lib/systemd/user/gnome-keyring-daemon.service.d/lordos.conf"
# Machines: a shutdown or restart waits up to 30 s for running machines to be saved (docs/VIRTUALIZATION.md 6.1)
install -D -m 644 packaging/systemd/logind-lordos-machines.conf "$PKG/usr/lib/systemd/logind.conf.d/lordos-machines.conf"
# Machines: shared memory (a machine with a shared folder or the transfer folder) gets 2 MB pages where it asks for them;
# only "advise", so tmpfs and /dev/shm don't change (docs/VIRTUALIZATION.md 3.7.2; migration 011 applies it on upgrade)
install -D -m 644 packaging/systemd/tmpfiles-lordos-thp.conf "$PKG/usr/lib/tmpfiles.d/lordos-thp.conf"
# remote login (SSH) defaults, read only once openssh-server is installed (docs/REMOTE.md)
install -D -m 644 tools/iso/rootfs/etc/ssh/sshd_config.d/10-lordos.conf "$PKG/etc/ssh/sshd_config.d/10-lordos.conf"
# a process may only trace its own descendants: a restricted Linux app must not take over an
# unrestricted process of the same user (lord-server, PipeWire, another app) and act through it
install -d "$PKG/usr/lib/sysctl.d"
printf '%s\n' '# LordOS: ptrace only of descendants (docs/FIREWALL.md, "Linux apps")' 'kernel.yama.ptrace_scope = 1' > "$PKG/usr/lib/sysctl.d/50-lordos-ptrace.conf"
chmod 644 "$PKG/usr/lib/sysctl.d/50-lordos-ptrace.conf"
install -m 644 tools/iso/rootfs/etc/systemd/system/lordos.service "$PKG/usr/lib/systemd/system/lordos.service"
# text mode (docs/SESSIONS.md, "Text mode"): a login prompt on tty1 when lordos.text=1 or /etc/lordos/text-mode,
# the boot menu's "LordOS (text mode)" entry, and startlordos to start the desktop from a console (as startx)
install -m 644 tools/iso/rootfs/etc/systemd/system/lordos-text-login.service "$PKG/usr/lib/systemd/system/lordos-text-login.service"
install -D -m 755 tools/boot/grub/11_lordos_text "$PKG/etc/grub.d/11_lordos_text"
install -D -m 755 packaging/bin/startlordos "$PKG/usr/bin/startlordos"
# smooth video in Chromium without hardware decoding (docs/VIDEO.md); the Firefox manifest stays out
X="$PKG/usr/share/chromium/extensions/lordos-video"
install -d "$X"
(cd assets/browser/video && find . -type f ! -name manifest.firefox.json ! -name '.*' -print) | while read -r f; do
    install -D -m 644 "assets/browser/video/$f" "$X/$f"
done
find "$PKG/usr/share/chromium" -type d -exec chmod 755 {} +
# boot splash (docs/brand/README.md, "Boot splash"): the Plymouth theme and the hand-off to LordOS
install -m 755 tools/boot/lordos-splash "$L/lordos-splash"
install -m 644 tools/boot/systemd/lordos-splash-quit.service "$PKG/usr/lib/systemd/system/lordos-splash-quit.service"
install -D -m 644 tools/boot/systemd/plymouth-quit.service.d/lordos.conf "$PKG/usr/lib/systemd/system/plymouth-quit.service.d/lordos.conf"
install -d "$PKG/usr/share/plymouth/themes/lordos"
install -m 644 tools/boot/plymouth/lordos/lordos.plymouth tools/boot/plymouth/lordos/lordos.script \
    tools/boot/plymouth/lordos/*.png "$PKG/usr/share/plymouth/themes/lordos/"
# boot menu theme: both architectures, the arm64 ISO and Debian on arm64 boot with GRUB (the same arm64
# package goes on the Raspberry Pi, which boots without GRUB and doesn't use it)
install -d "$PKG/usr/share/grub/themes/lordos"
install -m 644 tools/iso/grub/lordos/theme.txt tools/iso/grub/lordos/*.png tools/iso/grub/lordos/*.pf2 \
    "$PKG/usr/share/grub/themes/lordos/"
# LordOS GTK3 themes (the settings portal picks them by light/dark)
install -d "$PKG/usr/share/themes"
cp -r assets/gtk/LordOS assets/gtk/LordOS-dark "$PKG/usr/share/themes/"
find "$PKG/usr/share/themes" -type d -exec chmod 755 {} +; find "$PKG/usr/share/themes" -type f -exec chmod 644 {} +
# GTK's defaults where the session can't give its own: the window buttons of apps that draw their
# title bar (#52; docs/WAYLAND.md). GLib's dpkg trigger compiles the schema override.
install -D -m 644 assets/gtk/90_lordos.gschema.override "$PKG/usr/share/glib-2.0/schemas/90_lordos.gschema.override"
install -D -m 644 assets/gtk/settings.ini "$PKG/etc/gtk-3.0/settings.ini"
install -D -m 644 assets/gtk/settings.ini "$PKG/etc/gtk-4.0/settings.ini"
# LordOS's interface and monospace fonts where fontconfig sees them, so GTK and Qt apps get the font the settings
# portal names (server/src/ui/portal.c, LORDOS_FONT_DIR; docs/FLATPAK.md, "Fonts"): a Flatpak app's sandbox only sees
# the host's /usr/share/fonts (as /run/host/fonts), never /usr/lib/lordos. Copies, not links: a link would point to
# /usr/lib/lordos, which isn't in the sandbox. fontconfig's dpkg trigger refreshes the cache. New files, no migration.
install -d "$PKG/usr/share/fonts/truetype/lordos"
install -m 644 assets/fonts/Inter-*.ttf assets/fonts/Inter-LICENSE.txt assets/fonts/JetBrainsMono-*.ttf \
    assets/fonts/JetBrainsMono-LICENSE.txt "$PKG/usr/share/fonts/truetype/lordos/"
install -m 644 tools/iso/rootfs/etc/systemd/system/lord-netperm.service "$PKG/usr/lib/systemd/system/lord-netperm.service"
# fans by temperature from the first boot (docs/FANS.md): enabled by postinst, also in a chroot
install -m 644 tools/iso/rootfs/etc/systemd/system/lord-fand.service "$PKG/usr/lib/systemd/system/lord-fand.service"
install -m 644 tools/iso/rootfs/etc/systemd/system/lordos-autoinstall.service "$PKG/usr/lib/systemd/system/lordos-autoinstall.service"
# Flatpak's root helper and its sub-sandbox portal stay masked (docs/FLATPAK.md, E5): harmless while Flatpak isn't
# installed; once the Store's Flathub switch installs it, polkit (on every image since 0.8.8) can't reach the helper's
# actions and apps can't start sub-sandboxes outside their LordOS scope. New files, so no migration.
install -d "$PKG/etc/systemd/system" "$PKG/etc/systemd/user"
ln -sfn /dev/null "$PKG/etc/systemd/system/flatpak-system-helper.service"
ln -sfn /dev/null "$PKG/etc/systemd/user/flatpak-portal.service"
# and its session helper (E5b): outside the launcher's view it would hand `flatpak run` a monitor folder the app can't
# see, and it is the service behind `flatpak-spawn --host`
ln -sfn /dev/null "$PKG/etc/systemd/user/flatpak-session-helper.service"
find "$L" -type d -exec chmod 755 {} +
find "$L/themes" "$L/assets" "$L/migrations" "$L/apt" -type f -exec chmod 644 {} +

D="$PKG/usr/share/doc/lordos"
install -m 644 README.md "$D/README.md"
install -D -m 644 third_party/studio-models/LICENSE "$D/studio-models/LICENSE"
install -m 644 third_party/studio-models/README.md "$D/studio-models/README.md"
cat > "$D/copyright" <<'C'
Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/
Upstream-Name: LordOS
Source: https://github.com/lordbasex/LordOS

Files: *
Copyright: 2026 iPERFEX and the LordOS contributors
License: Expat
 Permission is hereby granted, free of charge, to any person obtaining a copy
 of this software and associated documentation files (the "Software"), to deal
 in the Software without restriction, including without limitation the rights
 to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 copies of the Software, and to permit persons to whom the Software is
 furnished to do so, subject to the following conditions:
 .
 The above copyright notice and this permission notice shall be included in all
 copies or substantial portions of the Software.
 .
 THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 SOFTWARE.

Files: usr/share/backgrounds/lordos/*
Copyright: 2026 iPERFEX
License: Expat
Comment: Created by iPERFEX with an AI image generator; part of the LordOS brand
 assets. The LordOS name, the crown and Lumo shown in them are also covered by the
 LordOS trademark and brand policy (lordos.org).

Files: usr/lib/lordos/assets/fonts/* usr/share/fonts/truetype/lordos/*
License: OFL-1.1
 Inter, JetBrains Mono and Plus Jakarta Sans: SIL Open Font License 1.1 (each
 font's license text ships next to it, *-LICENSE.txt).
 On Debian: /usr/share/common-licenses does not include it; see https://openfontlicense.org

Files: usr/lib/lordos/bin/lord-bench
License: OFL-1.1
 Built into lord-bench for LordBench's shaping workload: subsets of Noto Sans Arabic,
 Devanagari, Thai and CJK SC. SIL Open Font License 1.1, full text and copyright
 notices in usr/share/doc/lordos/OFL-Noto.txt.

Files: usr/lib/lordos/assets/monitor/geoip-country.mmdb.xz
Copyright: db-ip.com
License: CC-BY-4.0
 DB-IP Lite Country (https://db-ip.com), converted by tools/gen-monitor-data.py.
 https://creativecommons.org/licenses/by/4.0/

Files: usr/lib/lordos/assets/monitor/land.bin usr/lib/lordos/assets/locales/*/countries.json
License: public-domain
 Natural Earth (https://www.naturalearthdata.com).

Files: usr/lib/lordos/assets/locales/*/languages.json
Copyright: Unicode, Inc.
License: Unicode-3.0
 Language names from Unicode CLDR (https://cldr.unicode.org) through Node.js's ICU, written by
 tools/gen-language-names.mjs. https://www.unicode.org/license.txt

Files: third_party/quickjs/* third_party/stb/*
License: MIT and public-domain
 QuickJS (MIT) and stb (public domain / MIT), compiled into lord-server.

Files: usr/lib/lordos/assets/geo/cities.tsv
Copyright: GeoNames (https://www.geonames.org)
License: CC-BY-4.0
 The weather widget's offline list of cities, reduced from GeoNames' cities15000 by tools/geo/fetch-cities.sh.

Files: usr/lib/lordos/bin/lord-upscale
Copyright: 2017 Tencent (ncnn); The Khronos Group Inc. and others (glslang)
License: BSD-3-Clause and others
 ncnn (https://github.com/Tencent/ncnn, the release tools/upscale/fetch-ncnn.sh pins) and the glslang it carries
 are linked statically into lord-upscale, unmodified. Their full license texts: usr/share/doc/lordos/ncnn/LICENSE.txt
 (BSD-3-Clause, with the notices of the code ncnn includes) and usr/share/doc/lordos/ncnn/glslang-LICENSE.txt.
C
chmod 644 "$D/copyright"
if [ -x "$L/bin/lord-upscale" ]; then
    install -D -m 644 third_party/ncnn/LICENSE.txt "$D/ncnn/LICENSE.txt"
    install -m 644 third_party/ncnn/glslang/LICENSE.txt "$D/ncnn/glslang-LICENSE.txt"
fi
install -m 644 server/src/bench/fonts/OFL.txt "$D/OFL-Noto.txt"
printf 'lordos (%s) trixie; urgency=medium\n\n  * Package built by tools/iso/mkdeb.sh.\n\n -- LordOS <lord.basex@gmail.com>  %s\n' \
    "$VERSION" "$(date -R)" | gzip -9n > "$D/changelog.gz"
chmod 644 "$D/changelog.gz"

# with the GPU path (make GPU=1), the Mesa libraries are dependencies too
GPUDEPS=""
# readelf (not ldd): also works when building for another architecture (tools/rpi)
if readelf -d "$L/bin/lord-server" 2>/dev/null | grep -q "NEEDED.*libgbm"; then GPUDEPS=", libgbm1, libegl1, libgles2"; fi
# the test bench's 3D view draws through wayland-egl (built only when Mesa's EGL was there)
if readelf -d "$PKG/usr/bin/lordos-testbench" 2>/dev/null | grep -q "NEEDED.*libwayland-egl"; then
    case "$GPUDEPS" in *libegl1*) ;; *) GPUDEPS="$GPUDEPS, libegl1, libgles2" ;; esac
    GPUDEPS="$GPUDEPS, libwayland-egl1"
fi
DOCDEPS=""
if [ -x "$L/bin/lord-doc" ]; then DOCDEPS=", libpoppler-glib8t64, libarchive13t64, libcairo2, libfreetype6, libfontconfig1, poppler-data"; fi
# lord-ocr: the library and English (libtesseract5 brings no language data); the interface's other languages
# (the "fast" data, ~2 MB each) are Recommends
OCRDEPS=""; OCRRECS=""
if [ -x "$L/bin/lord-ocr" ]; then OCRDEPS=", libtesseract5, tesseract-ocr-eng"; OCRRECS=", tesseract-ocr-spa, tesseract-ocr-por, tesseract-ocr-fra, tesseract-ocr-ita"; fi
# the spell checker (docs/SPELLING.md): Hunspell's library for lord-spell and the images' three dictionaries
[ -x "$L/bin/lord-spell" ] && OCRRECS="$OCRRECS, libhunspell-1.7-0, hunspell-en-us, hunspell-es, hunspell-pt-br"
# lord-tts: Vulkan's loader (the GPU is optional, the CPU always works), OpenMP and the C++ runtime
TTSDEPS=""
if [ -x "$L/bin/lord-tts" ]; then TTSDEPS=", libvulkan1, libgomp1, libstdc++6"; fi
# lord-upscale: the C++ runtime (ncnn is linked in, with its own OpenMP); Vulkan's loader is dlopen'd (the processor
# works without it), so it is the same libvulkan1 as lord-tts's
if [ -x "$L/bin/lord-upscale" ]; then case "$TTSDEPS" in *libstdc++6*) ;; *) TTSDEPS="$TTSDEPS, libstdc++6, libvulkan1" ;; esac; fi
CASTDEPS=""
if [ -x "$L/bin/lord-screencast" ]; then CASTDEPS=", libpipewire-0.3-0t64"; fi
MEDIADEPS=""
if [ -x "$L/bin/lord-media" ]; then MEDIADEPS=", libavcodec61, libavformat61, libavutil59, libswscale8, libswresample5, libva2, libva-drm2"; fi
# the remote desktop is WebRTC only (docs/REMOTE.md, "Video (WebRTC)"): lord-sessiond always links libsrtp2 and usrsctp
RTCDEPS=", libsrtp2-1, libusrsctp2"
# the CPU's microcode updates on amd64 (non-free-firmware): a Recommends since 0.8.9.6.1 (a Depends from 0.8.8.6). The
# ISO and Raspberry Pi images enable non-free-firmware, so APT and the Store's update install them there as before; a
# Debian system installed with install.sh whose sources leave that component out still installs and updates lordos,
# only without them (they load on the next boot)
MICROCODERECS=""
[ "${DEB_ARCH:-$(dpkg --print-architecture)}" = amd64 ] && MICROCODERECS=", intel-microcode, amd64-microcode"
if ! objdump -p "$L/bin/lord-sessiond" 2>/dev/null | grep -q "libsrtp2"; then echo "lord-sessiond is not linked with libsrtp2: rebuild it (make -C server)" >&2; exit 1; fi
# the signed tested-hardware snapshot, its own package (tools/iso/mkdeb-hwdata.sh): any version of format 1,
# the first being the snapshot of 2026-10-27 (a format 2 is a Breaks in lordos-hwdata, not a change here)
HWDATADEPS=", lordos-hwdata (>= 2026.10.27)"
# rclone for Cloud and Connect to Server, rclone's signed release binary at /usr/lib/lordos/rclone (tools/iso/mkdeb-rclone.sh, docs/CLOUD.md 3.1);
# Debian's rclone (1.60) is too old for Cloud, and nothing runs /usr/bin/rclone any more
RCLONEDEPS=", lordos-rclone (>= 1.75.2)"
# MediaTek Wi-Fi firmware (MT7921/MT7922, #227): Debian split it out of firmware-misc-nonfree, which only Recommends it,
# so a system installed from an ISO before 0.8.9.6.1 has the driver but not the firmware and no Wi-Fi interface. A
# Recommends (non-free-firmware, like the microcode above): the Store's update
# brings the Recommends a new version adds, and one the sources don't have doesn't stop it (server/src/pkg/resolve.c)
FIRMWARERECS=", firmware-mediatek"
# The toolkit audit's bindings (lordos-testbench --toolkits, docs/TOOLKIT-AUDIT.md) and Qt's platform theme
# (QT_QPA_PLATFORMTHEME=gnome, server/src/wl/toolkitenv.h), the same as the images' PKGS_TOOLKITS: an installed
# system gets them with the Store's update, which installs the Recommends a new version adds
TOOLKITRECS=", python3-gi, gir1.2-gtk-3.0, gir1.2-gtk-4.0, python3-pyqt5, python3-pyqt6, qtwayland5, qt6-wayland, qgnomeplatform-qt5, qgnomeplatform-qt6"
# Intel graphics firmware (i915/xe DMC, GuC, HuC), split out of firmware-misc-nonfree the same way: amd64 only
[ "${DEB_ARCH:-$(dpkg --print-architecture)}" = amd64 ] && FIRMWARERECS="$FIRMWARERECS, firmware-intel-graphics"
SIZE=$(du -sk "$PKG/usr" | awk '{s += $1} END {print s}')
cat > "$PKG/DEBIAN/control" <<C
Package: lordos
Version: $VERSION
Architecture: ${DEB_ARCH:-$(dpkg --print-architecture)}
Maintainer: LordOS <lord.basex@gmail.com>
Installed-Size: $SIZE
Depends: libc6 (>= 2.38), libwayland-server0 (>= 1.22), libwayland-client0 (>= 1.22), libxkbcommon0 (>= 1.5), libcrypt1, libssl3t64 | libssl3, ca-certificates, passwd, procps, xkb-data, libfreerdp3-3, libfreerdp-client3-3, libwinpr3-3, fuse3, openssh-client, openssl, polkitd, pkexec$HWDATADEPS$RCLONEDEPS$GPUDEPS$DOCDEPS$OCRDEPS$TTSDEPS$MEDIADEPS$CASTDEPS$RTCDEPS
Breaks: lordos-web (<< $VERSION), lordos-themes (<< $VERSION)
Recommends: lordos-themes, qemu-guest-agent, pipewire-pulse, wireplumber, logrotate, wpasupplicant, openvpn, fonts-noto-core, fonts-noto-color-emoji, fonts-dejavu-core, locales, tzdata, sudo, cups, cups-client, avahi-daemon, libnss-mdns, mesa-va-drivers, bluez, libspa-0.2-bluetooth, power-profiles-daemon, systemd-timesyncd, shared-mime-info, gsettings-desktop-schemas, xwayland, pci.ids, usb.ids, curl, wget, rsync, screen, htop, vim, mc, tcpdump, bind9-dnsutils, net-tools, fdisk, rfkill, jq, whiptail, zstd$OCRRECS$MICROCODERECS$FIRMWARERECS$TOOLKITRECS
Section: x11
Priority: optional
Protected: yes
Homepage: https://github.com/lordbasex/LordOS
Description: desktop environment for Debian GNU/Linux, built from scratch
 LordOS is a desktop environment for Debian GNU/Linux with its own display
 server and Wayland compositor written in C (DRM/KMS, evdev) and the
 interface in React on its own engine.
 It includes the native apps, the Flow desktop, the login screen and the
 lordos.service service (lord-sessiond) that starts it on tty1. Remote desktop
 (browser, port 5673) ships turned off.
C
# lordos.service is enabled by hand (the ISO does it; on an installed system the user decides).
# lord-fand.service is always enabled (and started on a running system): fans need no choice.
cat > "$PKG/DEBIAN/postinst" <<'C'
#!/bin/sh
set -e
if [ "$1" = configure ] && command -v systemctl >/dev/null 2>&1; then
    systemctl daemon-reload >/dev/null 2>&1 || true
    systemctl enable lord-fand.service >/dev/null 2>&1 || true
    systemctl enable lordos-text-login.service >/dev/null 2>&1 || true     # does nothing unless in text mode
    if [ -d /run/systemd/system ]; then systemctl restart systemd-sysctl.service >/dev/null 2>&1 || true; fi
    if [ -d /run/systemd/system ]; then systemctl restart lord-fand.service >/dev/null 2>&1 || true; fi
fi
# the LordOS repository: added when missing, so an administrator's edit (Enabled: no) is kept; not a
# conffile, so removing the package also removes it and apt keeps working (docs/UPDATES.md)
if [ "$1" = configure ] && [ ! -e /etc/apt/sources.list.d/lordos.sources ] && [ -d /etc/apt/sources.list.d ]; then
    install -m 644 /usr/lib/lordos/apt/lordos.sources /etc/apt/sources.list.d/lordos.sources
fi
# pkexec reaches the session's authentication agent through lord-pkexec (docs/PRIVACY.md, "Authentication
# for Linux apps"); the real one keeps its setuid bit under another name, and its updates land there
if [ "$1" = configure ]; then
    dpkg-divert --package lordos --quiet --rename --divert /usr/bin/pkexec.distrib --add /usr/bin/pkexec
    ln -sfn ../lib/lordos/bin/lord-pkexec /usr/bin/pkexec
fi
# `say` is LordOS's text to speech (docs/VOICE.md); an alternative, so another package's say can sit beside it
if [ "$1" = configure ] && [ -x /usr/lib/lordos/bin/lord-say ]; then
    update-alternatives --quiet --install /usr/bin/say say /usr/lib/lordos/bin/lord-say 50
fi
# lord-hidpp reads Logitech batteries through its own group (docs/DEVICES.md): the group, the setgid bit kept
# across upgrades by dpkg-statoverride, and the udev rule applied to the devices already connected
if [ "$1" = configure ] && [ -e /usr/lib/lordos/bin/lord-hidpp ]; then
    getent group lordos-hidpp >/dev/null 2>&1 || groupadd --system lordos-hidpp
    dpkg-statoverride --list /usr/lib/lordos/bin/lord-hidpp >/dev/null 2>&1 ||
        dpkg-statoverride --update --add root lordos-hidpp 2755 /usr/lib/lordos/bin/lord-hidpp
    if [ -d /run/udev ] && command -v udevadm >/dev/null 2>&1; then
        udevadm control --reload >/dev/null 2>&1 || true
        udevadm trigger --subsystem-match=hidraw --action=change >/dev/null 2>&1 || true
    fi
fi
# the boot menu's "LordOS (text mode)" entry (/etc/grub.d/11_lordos_text): the menu is written again where GRUB is the
# boot loader (not a Raspberry Pi, not a container or an image being built without /boot/grub)
if [ "$1" = configure ] && [ -e /boot/grub/grub.cfg ] && command -v update-grub >/dev/null 2>&1; then
    update-grub >/dev/null 2>&1 || true
fi
# another display manager enabled next to lordos.service (LightDM installed with another desktop, GitHub #187): both
# start at boot and fight for the screen. Said, never changed here: which login screen to keep is the person's choice
# (install.sh asks; lordos-issue shows it too). Printed on the terminal by apt; from the Store, among dpkg's output lines
if [ "$1" = configure ] && [ -x /usr/lib/lordos/lordos-dm-check ]; then
    /usr/lib/lordos/lordos-dm-check --warn >&2 || true
fi
# version-to-version system changes, each applied once (docs/UPDATES.md, "Migrations")
if [ "$1" = configure ] && [ -x /usr/lib/lordos/migrate ]; then
    /usr/lib/lordos/migrate "${2:-}"
fi
# an upgrade replaced the desktop under the running sessions: Store → Updates offers a restart
# (the Debian convention /run/reboot-required; never on a new install or in an image build)
if [ "$1" = configure ] && [ -n "${2:-}" ] && [ -d /run/systemd/system ] &&
   [ "$2" != "$(dpkg-query -W -f '${Version}' lordos 2>/dev/null || true)" ]; then
    if touch /run/reboot-required 2>/dev/null; then
        grep -qsx lordos /run/reboot-required.pkgs || echo lordos >> /run/reboot-required.pkgs 2>/dev/null || true
    fi
fi
# the boot splash lives in the initramfs: when it is the selected theme, rebuild it with the new images
# (initramfs-tools' trigger; the theme is selected by the ISO, the Pi image or install.sh, never here)
if [ "$1" = configure ] && [ -x /usr/sbin/plymouth-set-default-theme ] &&
   [ "$(/usr/sbin/plymouth-set-default-theme 2>/dev/null)" = lordos ] && command -v update-initramfs >/dev/null 2>&1; then
    dpkg-trigger --no-await update-initramfs 2>/dev/null || true
fi
C
chmod 755 "$PKG/DEBIAN/postinst"
# removing the package gives the fans back first (ExecStopPost restores the kernel's control)
cat > "$PKG/DEBIAN/prerm" <<'C'
#!/bin/sh
set -e
if [ "$1" = remove ] && command -v systemctl >/dev/null 2>&1; then
    if [ -d /run/systemd/system ]; then systemctl stop lord-fand.service >/dev/null 2>&1 || true; fi
    systemctl disable lord-fand.service >/dev/null 2>&1 || true
    systemctl disable lordos-text-login.service >/dev/null 2>&1 || true
fi
if [ "$1" = remove ]; then update-alternatives --quiet --remove say /usr/lib/lordos/bin/lord-say 2>/dev/null || true; fi
# the boot splash theme goes away with the package: Plymouth back to its default theme first
if [ "$1" = remove ] && [ -x /usr/sbin/plymouth-set-default-theme ] &&
   [ "$(/usr/sbin/plymouth-set-default-theme 2>/dev/null)" = lordos ]; then
    /usr/sbin/plymouth-set-default-theme --reset >/dev/null 2>&1 || true
    command -v update-initramfs >/dev/null 2>&1 && { dpkg-trigger --no-await update-initramfs 2>/dev/null || true; }
fi
C
chmod 755 "$PKG/DEBIAN/prerm"
# without the package its key is gone: take the repository out of apt's sources too
cat > "$PKG/DEBIAN/postrm" <<'C'
#!/bin/sh
set -e
if [ "$1" = remove ] || [ "$1" = purge ]; then rm -f /etc/apt/sources.list.d/lordos.sources; fi
# the browsers' video settings written by Settings (video-optimize, docs/VIDEO.md)
if [ "$1" = remove ] || [ "$1" = purge ]; then rm -f /etc/chromium/policies/managed/lordos-video.json /etc/firefox-esr/lordos-video.js /etc/chromium/policies/recommended/lordos-session.json /etc/firefox-esr/lordos-session.js; fi
if [ "$1" = purge ]; then rm -rf /var/lib/lordos/migrations /var/log/lordos; fi
# the text mode choice (Settings, boot-text) and the boot menu's entry go with the package
if [ "$1" = remove ] || [ "$1" = purge ]; then rm -f /etc/lordos/text-mode; fi
if [ "$1" = purge ]; then rm -f /etc/grub.d/11_lordos_text; fi
if { [ "$1" = remove ] || [ "$1" = purge ]; } && [ -e /boot/grub/grub.cfg ] && command -v update-grub >/dev/null 2>&1; then
    [ -e /etc/grub.d/11_lordos_text ] && chmod -x /etc/grub.d/11_lordos_text 2>/dev/null || true
    update-grub >/dev/null 2>&1 || true
fi
# lord-hidpp's setgid override goes with the package; its group only on purge
if [ "$1" = remove ] || [ "$1" = purge ]; then dpkg-statoverride --remove /usr/lib/lordos/bin/lord-hidpp >/dev/null 2>&1 || true; fi
if [ "$1" = purge ] && getent group lordos-hidpp >/dev/null 2>&1; then groupdel lordos-hidpp 2>/dev/null || true; fi
# the real pkexec back in its place
if [ "$1" = remove ] || [ "$1" = purge ]; then
    if [ -L /usr/bin/pkexec ]; then rm -f /usr/bin/pkexec; fi
    dpkg-divert --package lordos --quiet --rename --remove /usr/bin/pkexec || true
fi
C
chmod 755 "$PKG/DEBIAN/postrm"
# files under /etc are conffiles (lintian: file-in-etc-not-marked-as-conffile)
( cd "$PKG" && find etc -type f | sed 's|^|/|' ) > "$PKG/DEBIAN/conffiles"
chmod 644 "$PKG/DEBIAN/conffiles"
dpkg-deb --root-owner-group --build "$PKG" "$OUT" >/dev/null
echo "$OUT ($(du -h "$OUT" | cut -f1))"
