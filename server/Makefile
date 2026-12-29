# lord-server — libc + kernel headers + libxkbcommon + libwayland-server + vendored QuickJS and stb.
# No libdrm, libinput, X11 or WebKit; the Wayland compositor (src/wl) and the terminal (src/term) are our own.
CC      ?= cc
CFLAGS  ?= -O2 -g
# a test never reaches the desktop it is run on (tests/privbus.h): nothing that make starts is told where it is
unexport DBUS_SESSION_BUS_ADDRESS DBUS_STARTER_ADDRESS DBUS_STARTER_BUS_TYPE WAYLAND_DISPLAY WAYLAND_SOCKET DISPLAY PIPEWIRE_REMOTE
WARN    := -Wall -Wextra
CPPFLAGS += -D_GNU_SOURCE -Isrc -Ibuild/gen -isystem ../third_party/quickjs -isystem ../third_party/stb
LDLIBS  += -lm -lpthread -lxkbcommon -lwayland-server -lwayland-client -lcrypt

# Architecture: x86_64 (PC) or aarch64 (Raspberry Pi 5/4 and other ARM64, see docs/RASPBERRY.md). Never
# -march=native: the .deb has to run on any CPU of the architecture. On aarch64 NEON is
# part of ARMv8-A (no -mfpu needed) and canvas.c's NEON loops are used (NEON=0 turns them off;
# tests/canvas_test.c compares them with the C ones).
ARCH ?= $(shell $(CC) -dumpmachine 2>/dev/null | cut -d- -f1)
ifeq ($(ARCH),aarch64)
NEON ?= 1
ifeq ($(NEON),1)
CPPFLAGS += -DLORD_NEON
endif
endif

# Wayland protocols: wayland-scanner generates the code from the wayland-protocols XML files.
WLPROTO := /usr/share/wayland-protocols
WL_XML  := $(WLPROTO)/stable/xdg-shell/xdg-shell.xml $(WLPROTO)/unstable/xdg-decoration/xdg-decoration-unstable-v1.xml
WL_GEN  := build/gen/xdg-shell-protocol.h build/gen/xdg-decoration-unstable-v1-protocol.h
WL_OBJ  := build/gen/xdg-shell-protocol.o build/gen/xdg-decoration-unstable-v1-protocol.o
# dmabuf, presentation, viewporter and mouse for games (M7/GPU): they also work on the CPU path
WL_MORE := stable/linux-dmabuf/linux-dmabuf-v1 stable/presentation-time/presentation-time stable/viewporter/viewporter \
           unstable/relative-pointer/relative-pointer-unstable-v1 unstable/pointer-constraints/pointer-constraints-unstable-v1 \
           unstable/pointer-gestures/pointer-gestures-unstable-v1 \
           staging/cursor-shape/cursor-shape-v1 stable/tablet/tablet-v2 \
           staging/fractional-scale/fractional-scale-v1 unstable/xdg-output/xdg-output-unstable-v1 \
           unstable/primary-selection/primary-selection-unstable-v1 unstable/idle-inhibit/idle-inhibit-unstable-v1 \
           unstable/text-input/text-input-unstable-v3 staging/xdg-activation/xdg-activation-v1 \
           unstable/xdg-foreign/xdg-foreign-unstable-v2 staging/xdg-dialog/xdg-dialog-v1 \
           staging/security-context/security-context-v1 \
           unstable/keyboard-shortcuts-inhibit/keyboard-shortcuts-inhibit-unstable-v1 \
           staging/single-pixel-buffer/single-pixel-buffer-v1 staging/alpha-modifier/alpha-modifier-v1 \
           staging/ext-idle-notify/ext-idle-notify-v1 staging/xdg-toplevel-icon/xdg-toplevel-icon-v1 \
           staging/linux-drm-syncobj/linux-drm-syncobj-v1 \
           staging/drm-lease/drm-lease-v1
# color-management-v1 and color-representation-v1 (src/wl/wlcolor.c, docs/WAYLAND.md "Colour management")
WL_MORE += staging/color-management/color-management-v1 staging/color-representation/color-representation-v1
# frame timing and presentation hints (src/wl/timing.c, docs/WAYLAND.md "Frame timing")
WL_MORE += staging/fifo/fifo-v1 staging/commit-timing/commit-timing-v1 staging/tearing-control/tearing-control-v1 \
           staging/content-type/content-type-v1
# shell extras (src/wl/wlshell.h, docs/WAYLAND.md "Shell extras"): tab tear-off, window tags, the bell
WL_MORE += staging/xdg-toplevel-drag/xdg-toplevel-drag-v1 staging/xdg-toplevel-tag/xdg-toplevel-tag-v1 staging/xdg-system-bell/xdg-system-bell-v1
# Xwayland's windows matched to their surfaces by serial (src/wl/xwshell.c), offered to Xwayland only
WL_MORE += staging/xwayland-shell/xwayland-shell-v1
WL_GEN  += $(foreach p,$(WL_MORE),build/gen/$(notdir $(p))-protocol.h)
WL_OBJ  += $(foreach p,$(WL_MORE),build/gen/$(notdir $(p))-protocol.o)
# Newer than Debian 13's wayland-protocols (1.44): the XML is kept in protocols/, unmodified (THIRD_PARTY.md):
# pointer-warp from 1.45, ext-background-effect and xdg-session-management from 1.50
# lordos-layer-source is LordOS's own: Android's composer says which app drew each layer (src/wl/droidlayers.h)
WL_LOCAL := pointer-warp-v1 ext-background-effect-v1 xdg-session-management-v1 lordos-layer-source-v1
WL_GEN  += $(foreach p,$(WL_LOCAL),build/gen/$(p)-protocol.h)
WL_OBJ  += $(foreach p,$(WL_LOCAL),build/gen/$(p)-protocol.o)

# GPU compositing (src/gpu): Mesa (GBM + EGL + GLES2) if its -dev packages are present; otherwise (or with
# GPU=0) it's built without GPU and lord-server always composites on the CPU. See docs/GPU.md.
GPU ?= $(shell pkg-config --exists gbm egl glesv2 2>/dev/null && echo 1 || echo 0)
ifeq ($(GPU),1)
CPPFLAGS += -DLORD_GPU $(shell pkg-config --cflags gbm egl glesv2)
LDLIBS   += $(shell pkg-config --libs gbm egl glesv2)
endif

# Wayland client headers for app mode (see CLIENT_PROTO; the server defines the interfaces)
APP_CLIENT_HDR := build/gen/client/xdg-shell-client-protocol.h build/gen/client/xdg-decoration-unstable-v1-client-protocol.h \
                  build/gen/client/pointer-gestures-unstable-v1-client-protocol.h
QJS_DIR := ../third_party/quickjs
QJS_OBJ := $(patsubst %,build/qjs/%.o,quickjs libregexp libunicode cutils dtoa)

# .lpk app isolation, permissions and signing (src/sec, see docs/PRIVACY.md and docs/SIGNING.md)
# Monitor: metrics, connections and the country of an IP (src/monitor, see docs/MONITOR.md)
MON_SRC := src/monitor/mon.c src/monitor/disktemp.c src/monitor/voltage.c src/monitor/gpustat.c src/monitor/nvgpu.c src/monitor/nethist.c src/monitor/netrec.c src/monitor/conn.c src/monitor/procctl.c src/monitor/proc_admin.c src/monitor/exeown.c src/monitor/describe.c src/monitor/mmdb.c src/monitor/map.c src/ui/js_monitor.c
# Media (src/media, docs/MEDIA.md): only the lord-server side. Only lord-media links FFmpeg.
MEDIA_SRC := src/media/cubebg.c src/media/mstudio.c src/media/mstudiohub.c src/media/mdroidcam.c src/media/droidcamhub.c src/ui/js_studio.c src/media/media.c src/media/svgicon.c src/media/droidicon.c src/media/droidiconchk.c src/media/hwdec.c src/media/mview.c src/media/mviews.c src/media/mambient.c src/media/mloop.c src/media/nv12.c src/media/capture.c src/media/annot.c src/media/imgops.c src/media/maudio.c src/media/mpulse.c src/media/proto.c src/media/mstream.c src/media/mcursor.c src/ui/js_media.c
SEC_SRC := src/sec/capgate.c src/sec/json.c src/sec/sign.c src/sec/pkgstate.c src/sec/perms.c src/sec/cgroup.c src/sec/sandbox.c src/sec/brokersrv.c src/sec/brokercam.c src/sec/brokerkr.c src/sec/brokermail.c src/sec/restrict.c src/sec/appid.c src/sec/launchid.c src/sec/castperm.c src/sec/viewerinput.c src/sec/pwguard.c src/sec/alsacap.c src/sec/codesig.c src/sec/pkgapp.c src/sec/statusitem.c src/sec/brokerclip.c src/sec/brokerspell.c src/sec/brokervoice.c
# App mode: lord-server --app <id> runs an .lpk app as an isolated Wayland client (src/app)
APP_SRC := src/app/appclient.c src/app/appspawn.c src/app/companion.c src/app/probe.c src/ui/js_broker.c src/ui/js_brokercam.c src/ui/js_brokermail.c src/ui/js_brokerspell.c src/ui/js_brokervoice.c src/app/apphost_bc.c
SRC := src/users/verify_limit.c src/secret/secfield.c src/secret/secuse.c src/secret/seccheck.c src/secret/secuse_app.c src/secret/secstrength.c src/secret/seckeep.c src/secret/secvault.c src/ui/js_secsrc.c src/sec/brokersecret.c src/ui/js_brokersecret.c src/ui/js_secfield.c src/hw/wallpaper_admin.c src/hw/wallpaper_find.c src/hw/studio_bg_admin.c src/hw/studio_bg_find.c src/hw/mok_admin.c src/hw/wallpaper_image.c src/main.c src/fpipe.c src/kms.c src/gpu/gpu.c src/gpu/gscissor.c src/input.c src/canvas.c src/par.c src/wdog.c src/nofile.c src/wl/wlfds.c src/admin.c src/install/install.c src/install/t1mac.c src/install/freepart.c src/install/freespace.c src/install/manual.c src/install/manualpart.c src/apps.c src/fpak.c src/fpakrun.c src/fpakas.c src/fpspawn.c src/fpspawner.c src/fplend.c src/fpfolders.c src/fplent.c src/ui/js_flatpak.c src/ui/js_android.c src/iconfind.c src/lpk.c src/fsops.c src/fsasync.c src/fswatch.c src/bgsave.c src/startwarm.c src/remote/mirror.c src/remote/share.c src/remote/sharewire.c src/remote/sharegrant.c src/remote/sgrant_admin.c src/ui/js_share.c src/remote/remote_admin.c src/remote/ipnet.c src/remote/rtcwire.c src/remote/ssh_admin.c src/remote/ssh_root.c src/users/users_admin.c src/users/admin_rescue.c src/users/admingroups.c src/users/homedirs.c src/keyboard.c src/keylag.c src/ime.c src/imelearn.c src/wl/wl.c src/wl/wlreclaim.c src/wl/rcplan.c src/wl/syncobj.c src/wl/keygrab.c src/wl/kbinhibit.c src/wl/timing.c src/wl/xdgact.c src/wl/urilist.c src/wl/dndgate.c src/droid/droidshare.c src/droid/droidagent.c src/droid/pads.c src/wl/secctx.c src/wl/x11wire.c src/wl/xwm.c src/wl/xwscale.c src/wl/xauth.c src/wl/xwayland.c src/wl/drmlease.c src/wl/drmlcore.c src/osk.c \
       src/ui/wave.c src/sound/spectrum.c src/ui/node.c src/ui/style.c src/ui/layout.c src/ui/transform.c src/ui/text.c src/ui/image.c \
       src/ui/paint.c src/ui/js.c src/ui/logclean.c src/ui/js_sys.c src/ui/js_term.c src/ui/js_wasm.c src/wasm/wasm.c src/wasm/wasm_run.c src/ui/js_sound.c src/ui/js_net.c src/sound/snd.c src/sound/sndcard.c src/sound/pulse.c src/ui/otf.c src/ui/fonts.c \
       src/ui/unicode.c src/ui/bidi.c src/ui/shape.c src/ui/shape_indic.c src/ui/shape_syl.c src/ui/shape_khmer.c src/ui/shape_myanmar.c src/ui/shape_use.c src/ui/thbrk.c src/ui/textlayout.c src/ui/caret.c src/ui/grapheme.c \
       src/term/vt.c src/term/pty.c src/term/term.c src/term/termapp.c src/term/termdup.c src/term/pastefilter.c src/term/termfill.c src/term/tsecret.c src/term/tcapture.c src/term/term_paint.c src/term/hold.c \
       src/net/netcache.c src/net/nl.c src/net/crypto.c src/net/state.c src/net/sys.c src/net/dhcp.c src/net/wifi.c src/net/wg.c src/net/ovpn.c src/net/vpn.c src/net/forti.c src/net/vici.c src/net/ipsec.c src/net/vpnproc.c src/net/actions.c src/net/ifwatch.c src/net/wake.c src/net/nmtake.c src/net/ifdtake.c \
       src/pkg/crypto.c src/pkg/pgp.c src/pkg/xz.c src/pkg/deb.c src/pkg/idx.c src/pkg/pin.c src/pkg/status.c src/pkg/resolve.c src/pkg/match.c src/pkg/http.c src/pkg/pubhost.c src/pkg/pkg.c src/pkg/browserprefs.c src/pkg/sources_admin.c src/ui/js_pkg.c src/ui/js_sec.c \
       $(SEC_SRC) $(APP_SRC) $(MON_SRC) $(MEDIA_SRC)
# Documents and printing (M9): lord-doc helper sessions and our own IPP/mDNS/eSCL client
# (src/doc, src/print; see docs/DOCUMENTS.md and docs/PRINTING.md). No Poppler or libarchive here.
DOC_SRC := src/doc/doc.c src/doc/wire.c src/ui/js_doc.c src/print/ipp.c src/print/phttp.c src/print/mdns.c src/print/cups.c \
           src/print/escl.c src/print/print.c src/ui/js_print.c
SRC += $(DOC_SRC)
# (0.8.9.6.2) community themes: the per-user folder and the theme realm (docs/THEMES-GUIDE.md, "Community themes")
SRC += src/ui/themestore.c src/ui/js_theme.c
# (0.8.9.6.3) the desktop styles catalog: checked in C (ui/themecat.c), fetched and kept by fetch/tcsvc.c through lord-fetch
SRC += src/ui/themecat.c src/fetch/tcsvc.c src/fetch/themesget.c
# Per-app firewall (src/fw, docs/FIREWALL.md): rules, decision and names learned from DNS
FW_SRC := src/fw/rules.c src/fw/dnsmap.c src/fw/fwmap.c src/fw/fwlists.c src/fw/fwsub.c src/ui/js_fw.c src/sec/netconn.c src/media/streamurl.c src/fetch/weather.c src/fetch/wxsvc.c src/fetch/fetchspawn.c src/fetch/flathub.c src/fetch/fhsvc.c src/fetch/geocities.c src/ui/js_weather.c
SRC += $(FW_SRC)
# Apps mode's guest side (ui/js_guestwin.c): this lord-server's windows for lordos-guest, inside a Machines guest
SRC += src/ui/js_guestwin.c
# Files' search by name in slices on fsasync.c's workers (src/fssearch.c: lord.fs.searchAsync)
SRC += src/fssearch.c
# What starts with the session starts once (src/loginonce.c: lord.login)
SRC += src/loginonce.c src/ui/js_login.c
# The machines command's session channel (ui/js_vmcli.c, vm/vmcli.c): start and open a machine as the Machines app does
SRC += src/ui/js_vmcli.c src/vm/vmcli.c
# Machines' pictures the desktop's GPU can't import (an Intel GVT-g machine's Y-tiled dmabufs): read on their own render node
SRC += src/gpu/dmaread.c
SRC += src/remote/greeterscale.c
SRC += src/wl/wlcolor.c src/wl/colorconv.c
# the installer's Windows warnings (src/install/winprobe.c): before OBJ is computed, or lord-server misses it
SRC += src/install/winprobe.c
# GRUB's firmware package on installed systems (0.8.10: src/pkg/grubmeta.c; the installer and the engine's upgrade)
SRC += src/pkg/grubmeta.c
# LordOS's marked copy of GRUB on a shared EFI partition's removable path (src/pkg/efifallback.h, 2026-12-21)
SRC += src/pkg/efifallback.c
# Shell extras (src/wl/wlshell.h): xdg-toplevel-drag, xdg-toplevel-tag, xdg-system-bell, xdg-session-management,
# ext-background-effect, one file each
SRC += src/wl/wlshell.c src/wl/tldrag.c src/wl/tltag.c src/wl/sysbell.c src/wl/xsession.c src/wl/xsstore.c src/wl/bgeffect.c src/wl/droidlayers.c
SRC += src/wl/xwshell.c
# (0.8.9.6.3) a session never ends without a word: every thread gets an alternate signal stack for the crash report
# (thrstack.c, through --wrap=pthread_create), and a signal's sender is logged (sigwho.c)
SRC += src/thrstack.c src/sigwho.c
build/lord-server build/lord-server-test: LDFLAGS += -Wl,--wrap=pthread_create
OBJ := $(SRC:src/%.c=build/obj/%.o)
HDR := $(wildcard src/*.h src/gpu/*.h src/ui/*.h src/term/*.h src/wl/*.h src/wasm/*.h src/sound/*.h src/pkg/*.h src/net/*.h src/install/*.h src/remote/*.h src/users/*.h src/sec/*.h src/monitor/*.h src/media/*.h src/app/*.h src/doc/*.h src/print/*.h src/fetch/*.h) $(WL_GEN) $(APP_CLIENT_HDR)
HDR += $(wildcard src/fw/*.h)
# every other folder too: a struct changed in a header (vault/dbus.h, hw/*.h) must rebuild each object that uses it
HDR += $(wildcard src/*/*.h)
# Touchpad and touchscreens: our own driver (src/tp, no libinput), gestures and touches for the
# Wayland apps (src/wl/wl_input.c) and lord.input (src/ui/js_input.c). See docs/TRACKPAD.md.
TP_SRC := src/tp/tp.c src/tp/tp_route.c src/wl/wl_input.c src/wl/wl_textinput.c src/wl/tiutf8.c src/ui/js_input.c
SRC += $(TP_SRC)
# Graphics tablets from evdev (src/tablet.c, no libinput or libwacom) for the apps by tablet-v2 (src/wl/wl_tablet.c),
# and pointer-warp-v1 (src/wl/wl_warp.c). See docs/WAYLAND.md, "Graphics tablets" and "Pointer warp".
SRC += src/tablet.c src/wl/wl_tablet.c src/wl/wl_warp.c
# Window management: dragging in C, a layer for the window being moved and our own cursors (docs/WINDOWS.md).
# cursor-shape-v1 needs the tablet-v2 interfaces (they're only linked, not advertised).
# GTK/GNOME/Qt apps: our own org.freedesktop.portal.Settings (src/ui/portal.c) with the D-Bus client from
# Passwords (src/vault/dbus.c, docs/PASSWORDS.md).
WM_SRC := src/cursor.c src/shake.c src/pointerlock.c src/ui/grab.c src/ui/js_wm.c src/ui/portal.c src/ui/portalshot.c src/ui/portalcheck.c src/ui/gshort.c src/vault/dbus.c
# the tray of Linux apps: org.kde.StatusNotifierWatcher and dbusmenu (src/ui/sni.c, docs/WAYLAND.md "Tray icons")
WM_SRC += src/ui/sni.c src/ui/snimodel.c
SRC += $(WM_SRC)
# Clock and Help (docs/SYSTEM.md): time zones with our own TZif reader, and the help articles
CLOCK_SRC := src/ui/tzif.c src/ui/js_help.c
# reading text aloud: lord-server starts lord-say (mk/tts.mk builds it and lord-tts)
CLOCK_SRC += src/tts/speak.c src/ui/js_voice.c src/ui/ticket.c
SRC += $(CLOCK_SRC)
# Logs (docs/SYSTEM.md): our own systemd journal reader, the logs-system action and lord.logs
LOGS_SRC := src/logs/journal.c src/logs/logs_admin.c src/ui/js_logs.c src/lordlog.c
SRC += $(LOGS_SRC)
HDR += $(wildcard src/logs/*.h)
# Backups (docs/SYSTEM.md): hard-linked snapshots in a low-priority thread
BACKUP_SRC := src/backup/engine.c src/backup/crypt.c src/backup/backup.c src/ui/js_backup.c src/backup/bkcli.c src/backup/bkclisrv.c src/backup/jobs.c src/backup/samedisk.c
SRC += $(BACKUP_SRC)
HDR += $(wildcard src/backup/*.h)
# optional encryption uses Monocypher (vendored in third_party/monocypher; the object comes from mk/vault.mk)
build/obj/backup/%.o: CPPFLAGS += -isystem ../third_party/monocypher
# Disks (docs/SYSTEM.md): disks, partitions and mounts without root, our own SMART and the disk-* actions
DISK_SRC := src/disk/disk.c src/disk/diskuse.c src/disk/smart.c src/disk/smartctl.c src/disk/disk_admin.c src/disk/smartctl_admin.c src/ui/js_disk.c \
            src/disk/resize.c src/disk/fstool.c src/disk/resize_admin.c src/disk/safe_admin.c src/disk/safe_end.c src/disk/safe_room.c src/disk/safe_grow.c src/install/winprobe.c
SRC += $(DISK_SRC)
# Safes (docs/ENCRYPTED-DISKS.md part A): lord-server's side, its natives and the Passwords app's two calls
SRC += src/safe/safe.c src/safe/safewait.c src/safe/safegrow.c src/safe/safecopy.c src/safe/saferescue.c src/safe/safelist.c src/safe/safeconf.c src/ui/js_safe.c src/ui/js_brokersafe.c src/sec/brokersafe.c src/sec/brokervaults.c
HDR += $(wildcard src/safe/*.h)
HDR += $(wildcard src/disk/*.h)
# LordOS Imager (docs/IMAGER.md): the imager-* actions (verified image → removable disk, downloads
# as the user) and lordos-firstrun, the Raspberry Pi first-run file applier (src/firstrun)
IMAGER_SRC := src/imager/imgverify.c src/imager/imager_admin.c src/ui/js_imager.c
SRC += $(IMAGER_SRC)
HDR += $(wildcard src/imager/*.h)
FIRSTRUN_SRC := src/firstrun/firstrun.c src/firstrun/firstrun_apply.c src/users/homedirs.c src/users/admingroups.c
ALL += build/lordos-firstrun
build/lordos-firstrun: $(FIRSTRUN_SRC) src/firstrun/firstrun.h src/users/homedirs.h src/users/admingroups.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ $(FIRSTRUN_SRC)
	chmod g-w $@
test: build/firstrun-test build/firstrun-fuzz build/imager-test
build/firstrun-test: tests/firstrun_test.c src/firstrun/firstrun.c src/firstrun/firstrun.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/firstrun_test.c src/firstrun/firstrun.c
	./$@ || { rm -f $@; exit 1; }
build/firstrun-fuzz: tests/firstrun_test.c src/firstrun/firstrun.c src/firstrun/firstrun.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) -O1 -g $(WARN) -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer \
	    -o $@ tests/firstrun_test.c src/firstrun/firstrun.c
	./$@ 300000 || { rm -f $@; exit 1; }
# moving wallpapers' rules (docs/MOVING-WALLPAPERS.md): loop cache budget and recording, pause/stop, covered views,
# NV12 rings and zero-copy frame descriptions (with a fuzz), the NV12 matrices
test: build/mloop-test
build/mloop-test: tests/mloop_test.c src/media/mloop.c src/media/mloop.h src/media/nv12.c src/media/nv12.h src/media/proto.c src/media/proto.h src/ui/rectsub.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) -O1 -g $(WARN) -std=gnu11 -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer \
	    -o $@ tests/mloop_test.c src/media/mloop.c src/media/nv12.c src/media/proto.c -lm
	./$@ || { rm -f $@; exit 1; }
# (#287) dpkg's output read until dpkg exits, not until a process a maintainer script left behind closes the pipe
test: build/runlines-test
build/runlines-test: tests/runlines_test.c src/pkg/runlines.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) -O1 -g $(WARN) -std=gnu11 -fsanitize=address,undefined -fno-sanitize-recover=all -o $@ tests/runlines_test.c
	./$@ || { rm -f $@; exit 1; }
# (#291) the modifiers a display's GBM surface is asked for when the implicit layout is refused (src/gpu/gsurfmods.h)
test: build/gsurfmods-test
build/gsurfmods-test: tests/gsurfmods_test.c src/gpu/gsurfmods.h src/kms.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) -O1 -g $(WARN) -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=all -o $@ tests/gsurfmods_test.c
	./$@ || { rm -f $@; exit 1; }
# moving wallpapers measured on the GPU with no screen (tests/motion_bench.c; docs/MOVING-WALLPAPERS.md): not in make test
build/motion-bench: tests/motion_bench.c src/gpu/gpu.c src/gpu/gscissor.c src/kms.c src/canvas.c src/par.c src/media/nv12.c src/media/proto.c src/media/mloop.c src/gpu/gpu.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=gnu11 -o $@ tests/motion_bench.c src/gpu/gpu.c src/gpu/gscissor.c src/kms.c src/canvas.c src/par.c \
	    src/media/nv12.c src/media/proto.c src/media/mloop.c $(LDLIBS)
# how a media node draws its picture (src/media/mview.c), the rest of media stubbed
test: build/mview-test
build/mview-test: tests/mview_test.c src/media/mview.c src/canvas.c src/media/media_int.h src/canvas.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) -O1 -g $(WARN) -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer \
	    -o $@ tests/mview_test.c src/canvas.c -lm
	./$@ || { rm -f $@; exit 1; }
# a Machines guest's pointer made ready for the host's cursor (src/media/mcursor.c)
test: build/mcursor-test
build/mcursor-test: tests/mcursor_test.c src/media/mcursor.c src/media/mcursor.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) -O1 -g $(WARN) -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer \
	    -o $@ tests/mcursor_test.c src/media/mcursor.c -lm
	./$@ || { rm -f $@; exit 1; }
build/imager-test: tests/imager_test.c src/imager/imgverify.c src/imager/imgverify.h src/pkg/crypto.c
	@mkdir -p build
	$(CC) $(CPPFLAGS) -O1 -g $(WARN) -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer \
	    -o $@ tests/imager_test.c src/imager/imgverify.c src/pkg/crypto.c
	./$@ || { rm -f $@; exit 1; }
OBJ := $(SRC:src/%.c=build/obj/%.o)
HDR += $(wildcard src/tp/*.h)

.PHONY: all clean test test-full drag-golden
# lord-sessiond: sessions, login screen and remote desktop (docs/SESSIONS.md). It's the
# only one that links OpenSSL (TLS), and with it libsrtp2 and usrsctp (the remote desktop's WebRTC);
# without libssl-dev, only lord-server is built.
SESSIOND ?= $(shell pkg-config --exists openssl 2>/dev/null && echo 1 || echo 0)
ALL += build/lord-server
ifeq ($(SESSIOND),1)
ALL += build/lord-sessiond
endif
# lord-media: the media helper (docs/MEDIA.md). It's the only one that links FFmpeg (and libva);
# lord-server never does. If FFmpeg's -dev packages are missing, everything else is built without it.
MEDIA ?= $(shell pkg-config --exists libavcodec libavformat libavutil libswscale libswresample 2>/dev/null && echo 1 || echo 0)
ifeq ($(MEDIA),1)
ALL += build/lord-media build/lord-stream
endif
# lord-doc: the document helper (docs/DOCUMENTS.md). It's the only one that links Poppler and
# libarchive (and cairo, FreeType and fontconfig, which come with Poppler); lord-server never does.
DOCHELPER ?= $(shell pkg-config --exists poppler-glib libarchive cairo-pdf cairo-ft freetype2 fontconfig 2>/dev/null && echo 1 || echo 0)
ifeq ($(DOCHELPER),1)
ALL += build/lord-doc
endif
# lord-ocr: the text in a picture (Screenshots), lord-doc's helper loop with Tesseract only (src/doc/h_ocr.c). It's the
# only one that links libtesseract (and Leptonica, libarchive, libcurl and libgomp, which come with it).
OCRHELPER ?= $(shell pkg-config --exists tesseract 2>/dev/null && echo 1 || echo 0)
ifeq ($(OCRHELPER),1)
ALL += build/lord-ocr
endif
# lord-claude-status: Claude Code's status line command when the Terminal is connected to it (src/term/claudebridge.c):
# keeps Claude Code's status JSON for the Terminal's footer and runs the user's own status line. No libraries.
ALL += build/lord-claude-status
# lord-netperm (src/netperm, docs/FIREWALL.md step 2): the root service that applies per-app network
# permissions with cgroup BPF programs. The programs are compiled with clang -target bpf (BPF=1,
# if clang is available) and go inside the binary (build/bpf2c → build/gen/np_bpf.h). Without clang it still
# builds and the service warns that it has no BPF. No libbpf or bcc.
.DEFAULT_GOAL := all
BPF ?= $(shell command -v clang >/dev/null 2>&1 && echo 1 || echo 0)
NP_SRC := src/netperm/netperm.c src/netperm/bpfsys.c src/netperm/npcompile.c src/netperm/npdns.c src/netperm/npdiag.c src/netperm/nplocal.c \
          src/fw/rules.c src/fw/dnsmap.c src/fw/fwmap.c src/fw/fwlists.c src/sec/json.c
ALL += build/lord-netperm
ifeq ($(BPF),1)
NP_GEN := build/gen/np_bpf.h
NP_CPP := -DNP_HAVE_BPF
else
$(warning clang not found: lord-netperm builds without BPF and the firewall enforces nothing; tools/iso/mkdeb.sh refuses to package it)
endif
build/bpf2c: src/netperm/bpf2c.c
	@mkdir -p build
	$(CC) $(CFLAGS) $(WARN) -std=c11 -o $@ $<
build/np.bpf.o: src/netperm/np.bpf.c src/netperm/np_shared.h
	@mkdir -p build
	clang -target bpf -O2 -Wall -Wextra -Isrc -I/usr/include/$(shell $(CC) -dumpmachine) -c -o $@ $<
build/gen/np_bpf.h: build/np.bpf.o build/bpf2c
	@mkdir -p build/gen
	build/bpf2c $< $@
build/lord-netperm: $(NP_SRC) $(wildcard src/netperm/*.h) $(wildcard src/fw/*.h) src/sec/json.h $(NP_GEN)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(NP_CPP) $(CFLAGS) $(WARN) -std=c11 -o $@ $(NP_SRC)
	chmod g-w $@
# tests/npverify_test.c: the BTF reader, and (as root) every program through the kernel verifier
ifeq ($(BPF),1)
test: build/npverify-test
build/npverify-test: tests/npverify_test.c src/netperm/bpfsys.c $(wildcard src/netperm/*.h) $(NP_GEN)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/npverify_test.c src/netperm/bpfsys.c
	./$@ || { rm -f $@; exit 1; }
# tests/np_torgw_test.c (Whonix groups): the Tor gateway's built-in restriction in the real kernel, as root, on a
# throwaway cgroup of its own (never lordos.service or user@); without root it says it skipped. `run` holds the policy
# around a command (tests/vm_gateway_fw.sh).
test: build/np-torgw-test
build/np-torgw-test: tests/np_torgw_test.c src/netperm/bpfsys.c src/netperm/npcompile.c src/netperm/npdns.c src/netperm/nplocal.c src/fw/rules.c src/fw/dnsmap.c src/fw/fwmap.c src/sec/json.c $(wildcard src/netperm/*.h) $(wildcard src/fw/*.h) $(NP_GEN)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/np_torgw_test.c src/netperm/bpfsys.c src/netperm/npcompile.c src/netperm/npdns.c src/netperm/nplocal.c src/fw/rules.c src/fw/dnsmap.c src/fw/fwmap.c src/sec/json.c
	./$@ || { rm -f $@; exit 1; }
# tests/np_slice_test.c (docs/VIRTUALIZATION.md 3.7): a machine's scope one level down in the machines' slice is decided
# by its own entry (NP_A_SLICE), and by the slice's while it isn't registered; as root, on a throwaway cgroup
test: build/np-slice-test
build/np-slice-test: tests/np_slice_test.c src/netperm/bpfsys.c src/netperm/npcompile.c src/netperm/npdns.c src/fw/rules.c src/fw/dnsmap.c src/fw/fwmap.c src/sec/json.c $(wildcard src/netperm/*.h) $(wildcard src/fw/*.h) $(NP_GEN)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/np_slice_test.c src/netperm/bpfsys.c src/netperm/npcompile.c src/netperm/npdns.c src/fw/rules.c src/fw/dnsmap.c src/fw/fwmap.c src/sec/json.c
	./$@ || { rm -f $@; exit 1; }
endif
test: build/npcompile-test
build/npcompile-test: tests/npcompile_test.c src/netperm/npcompile.c src/netperm/npdns.c src/fw/rules.c src/fw/dnsmap.c src/fw/fwmap.c src/sec/json.c $(wildcard src/netperm/*.h) $(wildcard src/fw/*.h)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/npcompile_test.c src/netperm/npcompile.c src/netperm/npdns.c src/fw/rules.c src/fw/dnsmap.c src/fw/fwmap.c src/sec/json.c
	./$@ || { rm -f $@; exit 1; }
# lord-fand (src/fan, docs/FANS.md): the root service that drives the fans by temperature. libc
# only; it executes nothing and has no network. Who may change the fans: the shared administrator
# list (src/users/admingroups.c). tests/fan_test.c: curves, fan.json, requests and a
# fake sysfs (run by tests/run_suites.sh).
FAN_SRC := src/fan/fancurve.c src/fan/fanhw.c src/sec/json.c
ALL += build/lord-fand
build/lord-fand: src/fan/fand.c $(FAN_SRC) $(wildcard src/fan/*.h) src/sec/json.h src/lordlog.c src/lordlog.h src/users/admingroups.c src/users/admingroups.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ src/fan/fand.c $(FAN_SRC) src/lordlog.c src/users/admingroups.c
	chmod g-w $@
# lordos.service restarts with live sessions on systemd 258+: controllers off and limits back (src/sec/cgroup.c, #140)
# tests/cgslice_test.c (docs/VIRTUALIZATION.md 3.7): lord-sessiond's placement of a machine's scope into the machines'
# slice, on a throwaway tree of the real cgroupfs; as root (without root it says it skipped)
test: build/cgslice-test
build/cgslice-test: tests/cgslice_test.c src/sec/cgroup.c src/sec/cgroup.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -D_GNU_SOURCE '-DCG_NETPERM_PROCS="/run/lordos-slicetest/netperm.procs"' -o $@ tests/cgslice_test.c src/sec/cgroup.c
	./$@ || { rm -f $@; exit 1; }
# "reclaim <scope>" on cgroup.sock (src/sec/cgroup.c): the rules; as root, lord-sessiond's own code on a throwaway tree of
# the real cgroupfs with honest and hostile requests (sudo build/cgreclaim-test)
test: build/cgreclaim-test
build/cgreclaim-test: tests/cgreclaim_test.c src/sec/cgroup.c src/sec/cgroup.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -D_GNU_SOURCE '-DCG_PROC_SWAPS="/run/lordos-reclaimtest/swaps"' '-DCG_ZSWAP_ENABLED="/run/lordos-reclaimtest/zswap"' \
	    -o $@ tests/cgreclaim_test.c src/sec/cgroup.c
	./$@ || { rm -f $@; exit 1; }
# where a long-hidden app's scope is due for a reclaim (src/wl/rcplan.c)
test: build/rcplan-test
build/rcplan-test: tests/rcplan_test.c src/wl/rcplan.c src/wl/rcplan.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) -O1 -g $(WARN) -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=all -o $@ tests/rcplan_test.c src/wl/rcplan.c
	./$@ || { rm -f $@; exit 1; }
# the memory pressure guard's rules (src/sec/memguard.h, docs/SESSIONS.md "Memory pressure guard"): scopes, timing, the
# victim on a stand-in session, the notes, the switch file
test: build/memguard-test
build/memguard-test: tests/memguard_test.c src/sec/memguard.c src/sec/memguard.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -D_GNU_SOURCE -o $@ tests/memguard_test.c src/sec/memguard.c
	./$@ || { rm -f $@; exit 1; }
# the desktop's memory protection (src/sec/cgroup.h, docs/SESSIONS.md "Memory"): app limits, memory.low, OOM score
test: build/cgmem-test
build/cgmem-test: tests/cgmem_test.c src/sec/cgroup.c src/sec/cgroup.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -D_GNU_SOURCE -o $@ tests/cgmem_test.c src/sec/cgroup.c -lpthread
	./$@ || { rm -f $@; exit 1; }
test: build/cgroup-restart-test
build/cgroup-restart-test: tests/cgroup_restart_test.c src/sec/cgroup.c src/sec/cgroup.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -D_GNU_SOURCE -o $@ tests/cgroup_restart_test.c src/sec/cgroup.c
	./$@ || { rm -f $@; exit 1; }
# lord-sessiond's cgroup placement child and the shared state it reads (QA B-1: it was forked before rd_shared existed)
test: build/cgsup-test
build/cgsup-test: tests/cgsup_test.c src/remote/cgsup.c src/remote/sessiond.h src/sec/cgroup.c src/sec/cgroup.h src/sec/memguard.c src/sec/memguard.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -D_GNU_SOURCE -o $@ tests/cgsup_test.c src/remote/cgsup.c src/sec/cgroup.c src/sec/memguard.c -lpthread
	./$@ || { rm -f $@; exit 1; }
# color-management-v1's conversion: matrices and every converted pixel against a reference (src/wl/colorconv.c)
test: build/colorconv-test
build/colorconv-test: tests/colorconv_test.c src/wl/colorconv.c src/wl/colorconv.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/colorconv_test.c src/wl/colorconv.c -lm
	./$@ || { rm -f $@; exit 1; }
# the toolkit variables Linux apps get: Wayland first, X11 as the fallback (src/wl/toolkitenv.h, #76, #96)
test: build/toolkitenv-test
build/toolkitenv-test: tests/toolkitenv_test.c src/wl/toolkitenv.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -Isrc -o $@ tests/toolkitenv_test.c
	./$@ || { rm -f $@; exit 1; }
# which GTK a client draws with, from its process's maps (src/wl/tkdetect.h): Flow's lights over libadwaita windows
test: build/tkdetect-test
build/tkdetect-test: tests/tkdetect_test.c src/wl/tkdetect.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -Isrc -fsanitize=address,undefined -o $@ tests/tkdetect_test.c
	./$@ || { rm -f $@; exit 1; }
# XSETTINGS for GTK 3 on X11: the property the X window manager serves (src/wl/xsettings.h, docs/TOOLKIT-AUDIT.md)
test: build/xsettings-test
build/xsettings-test: tests/xsettings_test.c src/wl/xsettings.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -Isrc -fsanitize=address,undefined -o $@ tests/xsettings_test.c
	./$@ || { rm -f $@; exit 1; }
test: build/ptrlock-test
build/ptrlock-test: tests/ptrlock_test.c src/wl/ptrlock.h src/testbench/lockkey.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -Isrc -o $@ tests/ptrlock_test.c
	./$@ || { rm -f $@; exit 1; }
# "install in free space" (src/install/freespace.c): pure decisions, hostile sgdisk output and hostile
# GPTs; install-plan-test: the plan's mode, the field that decides whether a disk gets erased.
# freepart-cli runs the real partitioning step on a loop device (root; not part of `test`, never installed).
test: build/freespace-test build/install-plan-test
build/freespace-test: tests/freespace_test.c src/install/freespace.c src/install/freespace.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/freespace_test.c src/install/freespace.c
INSTALL_DISK_SRC := src/hw/tabletpower.c src/install/t1mac.c src/install/freepart.c src/install/freespace.c src/install/manual.c src/install/manualpart.c
INSTALL_DISK_HDR := src/hw/tabletpower.h src/install/t1mac.h src/install/install.h src/install/freepart.h src/install/freespace.h src/install/manual.h src/install/manualpart.h
# Windows, BitLocker, hibernation and dirty NTFS before touching a disk (src/install/winprobe.c, warnings W1-W4):
# fixed-offset signatures and blkid as root, the rest only through the kernel's read-only probe mount (#122)
WINPROBE_SRC := src/install/winprobe.c src/disk/diskuse.c src/disk/disk.c
INSTALL_DISK_SRC += $(WINPROBE_SRC)
INSTALL_DISK_SRC += src/pkg/grubmeta.c
INSTALL_DISK_HDR += src/pkg/grubmeta.h
INSTALL_DISK_SRC += src/pkg/efifallback.c src/pkg/crypto.c
INSTALL_DISK_HDR += src/pkg/efifallback.h src/pkg/crypto.h
# a Mac whose Wi-Fi needs Broadcom's own driver: the live session's yes goes to the new system (install.c mac_wifi_carry)
INSTALL_DISK_SRC += src/hw/macwifi.c src/hw/jbuf.c src/sec/json.c
INSTALL_DISK_HDR += src/hw/macwifi.h
# the removable-path copy (src/pkg/efifallback.c): absent -> written, another system's -> untouched, ours -> refreshed
test: build/efifallback-test
build/efifallback-test: tests/efifallback_test.c src/pkg/efifallback.c src/pkg/crypto.c src/pkg/efifallback.h src/pkg/crypto.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/efifallback_test.c src/pkg/efifallback.c src/pkg/crypto.c
	./$@ || { rm -f $@; exit 1; }
test: build/grubmeta-test
build/grubmeta-test: tests/grubmeta_test.c src/pkg/grubmeta.c src/pkg/grubmeta.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/grubmeta_test.c src/pkg/grubmeta.c
	./$@
INSTALL_DISK_HDR += src/install/winprobe.h src/disk/disk.h
test: build/winprobe-test
build/winprobe-test: tests/winprobe_test.c $(WINPROBE_SRC) src/install/winprobe.h src/disk/disk.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/winprobe_test.c $(WINPROBE_SRC)
	./$@ || { rm -f $@; exit 1; }
build/install-plan-test: tests/install_plan_test.c tests/fake_dmi.h src/install/install.c $(INSTALL_DISK_SRC) src/users/homedirs.c $(INSTALL_DISK_HDR)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -DFP_TEST -o $@ tests/install_plan_test.c $(INSTALL_DISK_SRC) src/users/homedirs.c -lcrypt
# Broadcom's Wi-Fi driver in the new system (install.c mac_wifi_carry), over a made-up live system and disk
test: build/macwifi-carry-test
build/macwifi-carry-test: tests/macwifi_carry_test.c src/install/install.c $(INSTALL_DISK_SRC) src/users/homedirs.c $(INSTALL_DISK_HDR)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/macwifi_carry_test.c $(INSTALL_DISK_SRC) src/users/homedirs.c -lcrypt
	./$@ || { rm -f $@; exit 1; }
# Legacy BIOS on a shared disk (AGENTS.md, exception E1): sector 0 and bios_grub saved, checked, restored and proven, on an image file
test: build/biosboot-test
build/biosboot-test: tests/biosboot_test.c src/install/freepart.c src/install/freespace.c src/install/freepart.h src/install/freespace.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -DFP_TEST -o $@ tests/biosboot_test.c src/install/freepart.c src/install/freespace.c
	./$@ || { rm -f $@; exit 1; }
# manual partitioning (src/install/manual.c): the plan's fields, its rules and the proof of the table
test: build/manual-test
build/manual-test: tests/manual_test.c src/install/manual.c src/install/freespace.c src/install/manual.h src/install/freespace.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/manual_test.c src/install/manual.c src/install/freespace.c
	./$@ || { rm -f $@; exit 1; }
# the unattended install (src/install/autoinstall.c, docs/UNATTENDED.md): lordos-auto.conf's reader and checks
test: build/autoinstall-test
AUTOINSTALL_SRC := src/install/autoinstall.c src/install/install.c $(INSTALL_DISK_SRC) src/users/homedirs.c
build/autoinstall-test: tests/autoinstall_test.c tests/fake_dmi.h $(AUTOINSTALL_SRC) $(INSTALL_DISK_HDR)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/autoinstall_test.c src/install/install.c $(INSTALL_DISK_SRC) src/users/homedirs.c -lcrypt
	./$@ || { rm -f $@; exit 1; }
ALL += build/lord-autoinstall
build/lord-autoinstall: $(AUTOINSTALL_SRC) $(INSTALL_DISK_HDR) src/admin.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ $(AUTOINSTALL_SRC) -lcrypt
	chmod g-w $@
build/freepart-cli: tests/freepart_cli.c src/install/freepart.c src/install/freespace.c src/install/freepart.h src/install/freespace.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -DFP_TEST -o $@ tests/freepart_cli.c src/install/freepart.c src/install/freespace.c
# the whole install-run as a command, for a throwaway VM booted from the live ISO (root; never installed)
build/install-run-cli: tests/install_run_cli.c src/install/install.c $(INSTALL_DISK_SRC) src/users/homedirs.c $(INSTALL_DISK_HDR)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/install_run_cli.c $(INSTALL_DISK_SRC) src/users/homedirs.c -lcrypt
# the real steps of manual partitioning on a loop device (root; not part of `test`, never installed;
# tests/manualpart_loop.sh)
build/manualpart-cli: tests/manualpart_cli.c $(INSTALL_DISK_SRC) $(INSTALL_DISK_HDR)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -DFP_TEST -o $@ tests/manualpart_cli.c $(INSTALL_DISK_SRC)
test: build/fan-test build/spectrum-test
# the sound wave widget: spectrum bands and the lines drawn from them
build/spectrum-test: tests/spectrum_test.c src/sound/spectrum.c src/ui/wave.c src/sound/spectrum.h src/ui/wave.h src/ui/ui.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/spectrum_test.c src/sound/spectrum.c src/ui/wave.c -lm
build/fan-test: tests/fan_test.c $(FAN_SRC) $(wildcard src/fan/*.h) src/sec/json.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/fan_test.c $(FAN_SRC)
all: $(ALL)

# Headless tests: terminal emulator (tests/vt_dump.c), OpenType shaping against
# HarfBuzz (tests/shape_test.c), bidi against BidiCharacterTest.txt (tests/bidi_test.c) and
# input methods (tests/ime_test.c); Thai line breaking (tests/thbrk_test.c, against libthai
# with tests/thbrk_compare.sh).
#
# Most suites run inside their own build rule (`./$@ || ...`). The ones below are only built here; once
# every prerequisite of `test` is done, tests/run_suites.sh runs them (a few seconds) and fails if any
# fails; a suite whose tool or data isn't installed says "skipped: needs X". `make test-full` adds the
# helpers (lord-media, lord-doc), the sandbox (Landlock kernel) and the HarfBuzz comparison.
test: build/lord-claude-status build/popup-client build/focusback-client build/wlperf-client build/syncobj-client build/wltiming-client build/syncobj-kernel-test build/guestwin-client build/lordos-guest build/vt-dump build/vt-ring-test build/vt-keys-test build/shake-test build/term-secret-test build/term-guest-test build/term-capture-test build/shape-test build/bidi-test build/ime-test build/thbrk-test build/sound-test build/wasm-test build/net-test build/wasm-js-test build/pkg-test build/pkg-asan-test build/browserprefs-test build/lord-browser-prefs build/fsops-test build/droidshare-test build/portal-check-test build/fsasync-test build/fssave-test build/fssave-tsan build/speaksave-test build/slowdisk-preload.so build/fssearch-test build/netcache-test build/bgsave-test build/fswatch-test build/loginonce-test build/sign-test build/mmdb-test build/canvas-test build/arcpath-test build/ipp-test build/tp-test build/media-test build/imgops-test
	@sh tests/run_suites.sh
test-full: test build/sandbox-test build/doc-test $(filter build/lord-media build/lord-doc build/lord-ocr build/lord-tts,$(ALL))
	@sh tests/run_suites.sh full
SHAPE_SRC := src/ui/otf.c src/ui/shape.c src/ui/shape_indic.c src/ui/shape_syl.c src/ui/shape_khmer.c src/ui/shape_myanmar.c src/ui/shape_use.c src/ui/unicode.c
build/shape-test: tests/shape_test.c $(SHAPE_SRC) $(HDR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/shape_test.c $(SHAPE_SRC)
WASM_SRC := src/wasm/wasm.c src/wasm/wasm_run.c
build/wasm-js-test: tests/wasm_js_test.c src/ui/js_wasm.c src/ui/js_wasm.h $(WASM_SRC) src/wasm/wasm.h $(QJS_OBJ)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/wasm_js_test.c src/ui/js_wasm.c $(WASM_SRC) $(QJS_OBJ) -lm -lpthread
build/wasm-test: tests/wasm_test.c $(WASM_SRC) src/wasm/wasm.h src/wasm/wasm_int.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/wasm_test.c $(WASM_SRC) -lm
PKG_SRC := src/pkg/crypto.c src/pkg/pgp.c src/pkg/xz.c src/pkg/deb.c src/pkg/idx.c src/pkg/pin.c src/pkg/status.c src/pkg/resolve.c src/pkg/match.c src/pkg/http.c src/pkg/pubhost.c src/pkg/pkg.c src/pkg/browserprefs.c src/pkg/sources_admin.c src/sec/json.c
PKG_SRC += src/pkg/grubmeta.c src/pkg/efifallback.c src/hw/macwifi.c src/hw/jbuf.c
build/pkg-test: tests/pkg_test.c $(PKG_SRC) src/sec/cgroup.c build/obj/ui/stb.o src/admin.h $(wildcard src/pkg/*.h)
	@mkdir -p build
	$(CC) $(CPPFLAGS) -DPLAN_STACK_TEST $(CFLAGS) $(WARN) -std=c11 -o $@ tests/pkg_test.c $(PKG_SRC) src/sec/cgroup.c build/obj/ui/stb.o -lm
# (#462) the same tests under AddressSanitizer: the index builder once read freed memory (idx.c, Provides)
build/pkg-asan-test: tests/pkg_test.c $(PKG_SRC) src/sec/cgroup.c build/obj/ui/stb.o src/admin.h $(wildcard src/pkg/*.h)
	@mkdir -p build
	$(CC) $(CPPFLAGS) -DPLAN_STACK_TEST $(CFLAGS) -fsanitize=address $(WARN) -std=c11 -o $@ tests/pkg_test.c $(PKG_SRC) src/sec/cgroup.c build/obj/ui/stb.o -lm
# (0.8.8.9) LordOS's initial preferences for the Chromium-based browsers from the Store (src/pkg/browserprefs.c).
# lord-browser-prefs: the root tool only migration 009 runs, built from browserprefs.c and json.c alone (libc)
all: build/lord-browser-prefs
build/lord-browser-prefs: src/pkg/browserprefs_tool.c src/pkg/browserprefs.c src/pkg/browserprefs.h src/sec/json.c src/sec/json.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ src/pkg/browserprefs_tool.c src/pkg/browserprefs.c src/sec/json.c -lm
	chmod g-w $@
# lordos-lid-wake (src/hw/lidwake_tool.c, GitHub #172): the systemd-sleep hook that keeps an open lid from waking
# a laptop right after it sleeps (/usr/lib/systemd/system-sleep/, root, libc only). Its parsing and decisions are
# the pure src/hw/lidwake.h, tested by tests/lidwake_test.c.
all: build/lordos-lid-wake
build/lordos-lid-wake: src/hw/lidwake_tool.c src/hw/lidwake.h src/hw/chassis.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ src/hw/lidwake_tool.c
	chmod g-w $@
test: build/lidwake-test
build/lidwake-test: tests/lidwake_test.c src/hw/lidwake.h src/hw/chassis.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/lidwake_test.c
	./$@ || { rm -f $@; exit 1; }
build/browserprefs-test: tests/browserprefs_test.c src/pkg/browserprefs.c src/pkg/browserprefs.h src/sec/json.c src/sec/json.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/browserprefs_test.c src/pkg/browserprefs.c src/sec/json.c -lm
PKG_READ_SRC :=src/pkg/deb.c src/pkg/idx.c src/pkg/pin.c src/pkg/status.c src/pkg/resolve.c src/pkg/match.c src/pkg/crypto.c
build/pkg-js-test: tests/pkg_js_test.c src/ui/js_pkg.c $(PKG_READ_SRC) $(QJS_OBJ) $(wildcard src/pkg/*.h)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/pkg_js_test.c src/ui/js_pkg.c $(PKG_READ_SRC) $(QJS_OBJ) -lm -lpthread
build/thbrk-test: tests/thbrk_test.c src/ui/thbrk.c src/ui/thbrk.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/thbrk_test.c src/ui/thbrk.c
# package signing: SHA-256 (NIST), Ed25519 (RFC 8032), JSON, contenido.json and catalog
build/pkgstate-test: tests/pkgstate_test.c src/sec/pkgstate.c src/sec/sign.c src/sec/json.c src/lpk.c src/pkg/crypto.c build/obj/ui/stb.o $(wildcard src/sec/*.h)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -DLORD_SIGN_TEST -o $@ tests/pkgstate_test.c src/sec/pkgstate.c src/sec/sign.c src/sec/json.c src/lpk.c src/pkg/crypto.c build/obj/ui/stb.o -lm
build/sandbox-test: tests/sandbox_test.c src/sec/sandbox.c src/sec/cgroup.c src/sec/sandbox.h src/sec/cgroup.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -D_GNU_SOURCE -o $@ tests/sandbox_test.c src/sec/sandbox.c src/sec/cgroup.c -lpthread
build/sign-test: tests/sign_test.c src/sec/json.c src/sec/sign.c src/lpk.c src/pkg/crypto.c build/obj/ui/stb.o $(wildcard src/sec/*.h) src/lpk.h src/pkg/crypto.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -DLORD_SIGN_TEST -o $@ tests/sign_test.c src/sec/json.c src/sec/sign.c src/lpk.c src/pkg/crypto.c build/obj/ui/stb.o -lm
# Verified system code: manifest parser, signature, per-file check, reading under the root (docs/SIGNING.md)
test: build/codesig-test
build/codesig-test: tests/codesig_test.c src/sec/codesig.c src/sec/json.c src/pkg/crypto.c src/sec/codesig.h src/sec/json.h src/pkg/crypto.h build/gen/codesig_build.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -DLORD_CODESIG_TEST -o $@ tests/codesig_test.c src/sec/codesig.c src/sec/json.c src/pkg/crypto.c -lpthread
	./$@ ../tools/release/lordos-release.pub.pem || { rm -f $@; exit 1; }
# (0.8.9.6.3) the code manifests' parser, core and package ones, under random and mutated input (ASan, UBSan)
test: build/codesig-fuzz
build/codesig-fuzz: tests/codesig_fuzz.c src/sec/codesig.c src/sec/json.c src/pkg/crypto.c src/sec/codesig.h src/sec/json.h src/pkg/crypto.h build/gen/codesig_build.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) -O1 -g $(WARN) -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer \
	    -o $@ tests/codesig_fuzz.c src/sec/codesig.c src/sec/json.c src/pkg/crypto.c -lpthread
	./$@ || { rm -f $@; exit 1; }
# Clock time zones: TZif and POSIX rules against glibc (docs/SYSTEM.md)
# tests/xwm_test.c: the X11 wire helpers of the window manager (src/wl/x11wire.c, docs/WAYLAND.md)
test: build/startlogin-test
build/startlogin-test: tests/startlogin_test.c src/remote/startlogin.h
	@mkdir -p build
	$(CC) $(CFLAGS) -o $@ tests/startlogin_test.c
	./$@

# Graphics tablets from evdev: which devices are pens and pads, and the frames of synthetic event sequences (src/tablet.c)
test: build/tablet-test
build/tablet-test: tests/tablet_test.c src/tablet.c src/tablet.h src/inputkind.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) -O1 -g $(WARN) -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer \
	    -o $@ tests/tablet_test.c src/tablet.c -lm
	./$@ || { rm -f $@; exit 1; }
# tablet-v2 and pointer-warp-v1 on the wire: libwayland clients against src/wl/wl_tablet.c and src/wl/wl_warp.c
# (tests/wltablet_test.c, the compositor side in tests/wltablet_srv.c)
test: build/wltablet-test
WLTAB_GEN := build/gen/tablet-v2-protocol.h build/gen/tablet-v2-protocol.c build/gen/pointer-warp-v1-protocol.h \
             build/gen/pointer-warp-v1-protocol.c build/gen/client/tablet-v2-client-protocol.h \
             build/gen/client/pointer-warp-v1-client-protocol.h
build/wltablet-test: tests/wltablet_test.c tests/wltablet_srv.c tests/wltablet_srv.h src/tablet.c src/tablet.h src/inputkind.h src/wl/wl_tablet.c \
                     src/wl/wl_tablet.h src/wl/wl_warp.c src/wl/wl_warp.h src/wl/pwarp.h $(WLTAB_GEN)
	@mkdir -p build
	$(CC) $(CPPFLAGS) -Ibuild/gen/client -O1 -g $(WARN) -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=all \
	    -fno-omit-frame-pointer -o $@ tests/wltablet_test.c tests/wltablet_srv.c src/tablet.c src/wl/wl_tablet.c src/wl/wl_warp.c \
	    build/gen/tablet-v2-protocol.c build/gen/pointer-warp-v1-protocol.c -lwayland-server -lwayland-client -lm
	./$@ || { rm -f $@; exit 1; }

test: build/inputkind-test
build/inputkind-test: tests/inputkind_test.c src/inputkind.h
	@mkdir -p build
	$(CC) $(CFLAGS) -o $@ tests/inputkind_test.c
	./$@
# the software vblank (headless, flips that complete at once): a grid, never two frames closer than a refresh (src/softpace.h)
test: build/softpace-test
build/softpace-test: tests/softpace_test.c src/softpace.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -Isrc -o $@ tests/softpace_test.c
	./$@ || { rm -f $@; exit 1; }
# the log's line when the main thread stays busy (src/busywatch.h)
test: build/busywatch-test
build/busywatch-test: tests/busywatch_test.c src/busywatch.h
	mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -Isrc -o $@ tests/busywatch_test.c
	./$@ || { rm -f $@; exit 1; }

# a Linux program's permission to share the screen, and how far a no goes (sec/castperm.h)
test: build/castperm-test
CASTPERM_PKG := src/pkg/status.c src/pkg/deb.c src/pkg/idx.c src/pkg/pin.c src/pkg/crypto.c src/pkg/xz.c build/obj/ui/stb.o
build/castperm-test: tests/castperm_test.c src/sec/castperm.c src/sec/castperm.h src/sec/launchid.c src/sec/launchid.h src/sec/perms.c src/sec/json.c $(CASTPERM_PKG) src/pkg/status.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) -DDPKG_INFO='"build/castperm-info"' $(CFLAGS) $(WARN) -std=c11 -o $@ tests/castperm_test.c src/sec/castperm.c src/sec/launchid.c src/sec/perms.c src/sec/json.c $(CASTPERM_PKG) -lm
	./$@ < /dev/zero || { rm -f $@; exit 1; }

# the process lord-server started for an app, and what may be recorded (sec/launchid.h): real processes and files of root's
test: build/launchid-test
build/launchid-test: tests/launchid_test.c src/sec/launchid.c src/sec/launchid.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/launchid_test.c src/sec/launchid.c
	./$@ || { rm -f $@; exit 1; }

# whose a click is, the person's or a viewer's from another place (sec/viewerinput.h)
test: build/viewerinput-test
build/viewerinput-test: tests/viewerinput_test.c src/sec/viewerinput.c src/sec/viewerinput.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/viewerinput_test.c src/sec/viewerinput.c
	./$@ || { rm -f $@; exit 1; }

# the frame callbacks of minimized windows and windows on a hidden desktop: once a second (src/wl/framegate.h)
test: build/framegate-test
build/framegate-test: tests/framegate_test.c src/wl/framegate.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -Isrc -o $@ tests/framegate_test.c
	./$@ || { rm -f $@; exit 1; }
# fifo-v1 and commit-timing-v1: when a held content update may apply (src/wl/wltiming.h, docs/WAYLAND.md "Frame timing")
test: build/wltiming-test
build/wltiming-test: tests/wltiming_test.c src/wl/wltiming.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -Isrc -o $@ tests/wltiming_test.c
	./$@ || { rm -f $@; exit 1; }
# a Linux window's display for its frame callbacks, presentation and new content (src/wl/outpick.h, docs/WAYLAND.md)
test: build/outpick-test
build/outpick-test: tests/outpick_test.c src/wl/outpick.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -Isrc -o $@ tests/outpick_test.c
	./$@ || { rm -f $@; exit 1; }
# a Linux window's buffer transform and damage in buffer pixels (src/wl/buftf.h, docs/WAYLAND.md)
test: build/buftf-test
build/buftf-test: tests/buftf_test.c src/wl/buftf.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -Isrc -o $@ tests/buftf_test.c
	./$@ || { rm -f $@; exit 1; }
# drm-lease-v1, only non-desktop connectors and only with the "vr" permission: the state machine against a fake DRM layer
# (src/wl/drmlcore.c, docs/WAYLAND.md "DRM leases")
test: build/drmlease-test
build/drmlease-test: tests/drmlease_test.c src/wl/drmlcore.c src/wl/drmlcore.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -Isrc -o $@ tests/drmlease_test.c src/wl/drmlcore.c
	./$@ || { rm -f $@; exit 1; }
# the same, end to end: drmlease.c's protocol, the gate in secctx.c's filter, two clients over socketpairs, the card's
# kernel part faked
test: build/drmlease-e2e-test
build/drmlease-e2e-test: tests/drmlease_e2e_test.c src/wl/drmlease.c src/wl/drmlease.h src/wl/drmlcore.c src/wl/drmlcore.h \
                         src/wl/secctx.c src/wl/secctx.h build/gen/client/drm-lease-v1-client-protocol.h $(WL_GEN)
	@mkdir -p build
	$(CC) $(CPPFLAGS) -DDRMLEASE_TEST $(CFLAGS) $(WARN) -std=c11 -o $@ tests/drmlease_e2e_test.c src/wl/drmlease.c src/wl/drmlcore.c \
	    src/wl/secctx.c build/gen/drm-lease-v1-protocol.c build/gen/security-context-v1-protocol.c -lwayland-server -lwayland-client
	./$@ || { rm -f $@; exit 1; }
# ext-idle-notify with the person's permission (src/wl/idlenotify.h, docs/WAYLAND.md "Idle notifications")
test: build/idlenotify-test
build/idlenotify-test: tests/idlenotify_test.c src/wl/idlenotify.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -Isrc -o $@ tests/idlenotify_test.c
	./$@ || { rm -f $@; exit 1; }
# an app's own window icon, copied and size-limited (src/wl/wlicon.h, docs/WAYLAND.md "Window icons")
test: build/wlicon-test
build/wlicon-test: tests/wlicon_test.c src/wl/wlicon.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -Isrc -o $@ tests/wlicon_test.c
	./$@ || { rm -f $@; exit 1; }
# the repeat of a held key in an isolated app (src/app/keyrepeat.h; the compositor sends its clients no repeats)
test: build/keyrepeat-test
build/keyrepeat-test: tests/keyrepeat_test.c src/app/keyrepeat.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -Isrc -o $@ tests/keyrepeat_test.c
	./$@ || { rm -f $@; exit 1; }
test: build/xdgact-test
build/xdgact-test: tests/xdgact_test.c src/wl/xdgact.c src/wl/xdgact.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/xdgact_test.c src/wl/xdgact.c
	./$@ || { rm -f $@; exit 1; }
# file lists as text/uri-list and gnome-copied-files and back, for the clipboard and drag and drop with Linux apps (src/wl/urilist.c)
test: build/urilist-test
build/urilist-test: tests/urilist_test.c src/wl/urilist.c src/wl/urilist.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/urilist_test.c src/wl/urilist.c
	./$@ || { rm -f $@; exit 1; }
# what a paste may type into the Terminal: no control but tab and line ends (src/term/pastefilter.c)
test: build/pastefilter-test
build/pastefilter-test: tests/pastefilter_test.c src/term/pastefilter.c src/term/pastefilter.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/pastefilter_test.c src/term/pastefilter.c
	./$@ || { rm -f $@; exit 1; }
# who may drop files on LordOS: a sandboxed client's root, and a drop claimed only at its release (src/wl/dndgate.c)
test: build/dndgate-test
build/dndgate-test: tests/dndgate_test.c src/wl/dndgate.c src/wl/dndgate.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/dndgate_test.c src/wl/dndgate.c
	./$@ || { rm -f $@; exit 1; }
# a sandbox's own Wayland socket: the string bounds, the hidden globals and the protocol end to end, a forked
# client against a server in the test (src/wl/secctx.c)
test: build/secctx-test
build/secctx-test: tests/secctx_test.c tests/secctx_test_client.c tests/secctx_test.h src/wl/secctx.c src/wl/secctx.h \
                   build/gen/security-context-v1-protocol.h build/gen/client/security-context-v1-client-protocol.h build/gen/client/security-context-v1-protocol.c
	@mkdir -p build
	$(CC) $(CPPFLAGS) -Ibuild/gen/client -O1 -g $(WARN) -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer \
	    -o $@ tests/secctx_test.c tests/secctx_test_client.c src/wl/secctx.c build/gen/client/security-context-v1-protocol.c -lwayland-server -lwayland-client
	./$@ || { rm -f $@; exit 1; }
# the size of an X pixel for X11 apps on HiDPI displays: the scale, logical ↔ X pixels, Xft.dpi (src/wl/xwscale.c)
test: build/xwscale-test
build/xwscale-test: tests/xwscale_test.c src/wl/xwscale.c src/wl/xwscale.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/xwscale_test.c src/wl/xwscale.c
	./$@ || { rm -f $@; exit 1; }
# the session's X cookie for Xwayland's -auth (src/wl/xauth.c, GitHub #107): the Xauthority format, 0600, O_EXCL,
# no link followed, and DISPLAY and XAUTHORITY both removed for isolated and restricted apps
test: build/xauth-test
build/xauth-test: tests/xauth_test.c src/wl/xauth.c src/wl/xauth.h src/apps.c src/app/appspawn.c src/wl/xwayland.c
	@mkdir -p build
	$(CC) $(CPPFLAGS) -O1 -g $(WARN) -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer \
	    -o $@ tests/xauth_test.c src/wl/xauth.c
	./$@ || { rm -f $@; exit 1; }
test: build/textinput-test
build/textinput-test: tests/textinput_test.c src/wl/tiutf8.c src/wl/tiutf8.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/textinput_test.c src/wl/tiutf8.c
	./$@ || { rm -f $@; exit 1; }
test: build/keygrab-test
build/keygrab-test: tests/keygrab_test.c src/wl/keygrab.c src/wl/keygrab.h src/inputkind.h
	@mkdir -p build
	$(CC) $(CFLAGS) -o $@ tests/keygrab_test.c src/wl/keygrab.c
	./$@
# keyboard-shortcuts-inhibit: who is asked, what holds, which keys the app gets and ❖Esc (src/wl/kbinhibit.c)
test: build/kbinhibit-test
build/kbinhibit-test: tests/kbinhibit_test.c src/wl/kbinhibit.c src/wl/kbinhibit.h src/wl/keygrab.c src/wl/keygrab.h src/wl/dndgate.c src/wl/dndgate.h src/sec/appid.c src/fw/rules.c src/fw/fwmap.c src/sec/json.c
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/kbinhibit_test.c src/wl/kbinhibit.c src/wl/keygrab.c src/wl/dndgate.c src/sec/appid.c src/fw/rules.c src/fw/fwmap.c src/sec/json.c
	./$@ || { rm -f $@; exit 1; }
# the global shortcuts portal's rules without a bus (src/ui/gshort.c): triggers, the kept combinations, a session's states, the store
test: build/gshort-test
build/gshort-test: tests/gshort_test.c src/ui/gshort.c src/ui/gshort.h src/wl/keygrab.c src/wl/keygrab.h src/hw/jbuf.c src/sec/json.c
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/gshort_test.c src/ui/gshort.c src/wl/keygrab.c src/hw/jbuf.c src/sec/json.c
	./$@ || { rm -f $@; exit 1; }
# the same portal over a private session bus, a second connection as the app (tests/run_suites.sh; it starts its own, tests/privbus.h)
# the ScreenCast restore token, the Screenshot portal and the FileChooser's lending to Flatpak apps over a private bus
# (tests/run_suites.sh; it starts its own, tests/privbus.h)
test: build/portal-cast-test
build/portal-cast-test: tests/portal_cast_test.c tests/privbus.h src/ui/portal.c src/ui/portal.h src/ui/webask.h src/ui/gshort.c src/ui/gshort.h src/wl/keygrab.c src/vault/dbus.c src/hw/jbuf.c src/sec/json.c src/ui/portalcheck.c src/fsops.c src/cast/castsm.c src/cast/castsm.h src/fplend.h src/bgsave.c src/bgsave.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -Wl,--wrap=csm_insist_closed -Wl,--wrap=csm_insist_wait -o $@ tests/portal_cast_test.c src/ui/portal.c src/ui/gshort.c src/wl/keygrab.c src/vault/dbus.c src/hw/jbuf.c src/sec/json.c src/ui/portalcheck.c src/fsops.c src/cast/castsm.c src/bgsave.c -lpthread

# the same requests with the real identity and permission (sec/launchid.c, sec/castperm.c) and real processes that ask
test: build/portal-id-test
build/portal-id-test: tests/portal_id_test.c tests/portal_cast_test.c tests/privbus.h src/ui/portal.c src/ui/portal.h src/ui/gshort.c src/wl/keygrab.c src/vault/dbus.c src/hw/jbuf.c src/sec/json.c src/ui/portalcheck.c src/fsops.c src/cast/castsm.c src/cast/castsm.h src/bgsave.c src/sec/castperm.c src/sec/castperm.h src/sec/launchid.c src/sec/launchid.h src/sec/perms.c $(CASTPERM_PKG)
	@mkdir -p build
	$(CC) $(CPPFLAGS) -DDPKG_INFO='"build/portal-id-info"' $(CFLAGS) $(WARN) -std=c11 -Wl,--wrap=csm_insist_closed -Wl,--wrap=csm_insist_wait -o $@ tests/portal_id_test.c src/ui/portal.c src/ui/gshort.c src/wl/keygrab.c src/vault/dbus.c src/hw/jbuf.c src/sec/json.c src/ui/portalcheck.c src/fsops.c src/cast/castsm.c src/bgsave.c src/sec/castperm.c src/sec/launchid.c src/sec/perms.c $(CASTPERM_PKG) -lm -lpthread

# the same requests with the session's own lock, console and monitor code (remote/mirror.c)
test: build/portal-away-test
build/portal-away-test: tests/portal_away_test.c tests/portal_away_stubs.c tests/portal_cast_test.c tests/privbus.h src/ui/portal.h src/cast/castsm.h src/remote/mirror.h src/remote/share.h src/ui/portal.c src/ui/gshort.c src/wl/keygrab.c src/vault/dbus.c src/hw/jbuf.c src/sec/json.c src/ui/portalcheck.c src/fsops.c src/cast/castsm.c src/bgsave.c src/remote/mirror.c src/remote/sharewire.c
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -Wl,--wrap=csm_insist_closed -Wl,--wrap=csm_insist_wait -Wl,--wrap=getsockopt -o $@ tests/portal_away_test.c tests/portal_away_stubs.c src/ui/portal.c src/ui/gshort.c src/wl/keygrab.c src/vault/dbus.c src/hw/jbuf.c src/sec/json.c src/ui/portalcheck.c src/fsops.c src/cast/castsm.c src/bgsave.c src/remote/mirror.c src/remote/sharewire.c -lm -lpthread

# the GTK theme the settings portal names from the style's button look and the mode, and its fallbacks (src/ui/gtktheme.h)
test: build/gtktheme-test
build/gtktheme-test: tests/gtktheme_test.c src/ui/gtktheme.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/gtktheme_test.c
	./$@ || { rm -f $@; exit 1; }
test: build/portal-gs-test
build/portal-gs-test: tests/portal_gs_test.c tests/privbus.h src/ui/portal.c src/ui/portal.h src/ui/gtktheme.h src/ui/webask.h src/ui/gshort.c src/ui/gshort.h src/wl/keygrab.c src/vault/dbus.c src/hw/jbuf.c src/sec/json.c src/ui/portalcheck.c src/fsops.c src/cast/castsm.c src/cast/castsm.h src/bgsave.c src/bgsave.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/portal_gs_test.c src/ui/portal.c src/ui/gshort.c src/wl/keygrab.c src/vault/dbus.c src/hw/jbuf.c src/sec/json.c src/ui/portalcheck.c src/fsops.c src/cast/castsm.c src/bgsave.c -lpthread
test: build/wlregion-test
build/wlregion-test: tests/wlregion_test.c src/wl/wlregion.h
	@mkdir -p build
	$(CC) $(CFLAGS) $(WARN) -std=c11 -Isrc -o $@ tests/wlregion_test.c
	./$@
# the seat's buttons for drag and drop: a drag ends at its button's release (src/wl/seatbtn.h, issues #176 and #177)
test: build/seatbtn-test
build/seatbtn-test: tests/seatbtn_test.c src/wl/seatbtn.h
	@mkdir -p build
	$(CC) $(CFLAGS) $(WARN) -std=c11 -Isrc -o $@ tests/seatbtn_test.c
	./$@
# who has the keyboard while a Linux window is fullscreen on one of several displays (src/wl/fsfocus.h, issue #175)
test: build/fsfocus-test
build/fsfocus-test: tests/fsfocus_test.c src/wl/fsfocus.h
	@mkdir -p build
	$(CC) $(CFLAGS) $(WARN) -std=c11 -Isrc -o $@ tests/fsfocus_test.c
	./$@

test: build/xwm-test
build/xwm-test: tests/xwm_test.c src/wl/x11wire.c src/wl/x11wire.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/xwm_test.c src/wl/x11wire.c
	./$@ || { rm -f $@; exit 1; }
# tests/nofile_test.c: lord-server's open files' limit raised, and the usual one back in an app's child after its clean-up (#251)
test: build/nofile-test
build/nofile-test: tests/nofile_test.c src/nofile.c src/nofile.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) -O1 -g $(WARN) -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer \
	    -o $@ tests/nofile_test.c src/nofile.c
	./$@ || { rm -f $@; exit 1; }
# tests/kms_recover_test.c: a page flip that never completes is dropped and the next frame is a full modeset (BUG-B)
test: build/kms-recover-test
build/kms-recover-test: tests/kms_recover_test.c src/kms.c src/kms.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) -O1 -g $(WARN) -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer \
	    -DKMS_TEST -o $@ tests/kms_recover_test.c src/kms.c -lpthread
	./$@ || { rm -f $@; exit 1; }
# tests/sigwho_test.c: the sender of a signal, for the log (src/sigwho.c): names, cleaning, the line, a real /proc read
test: build/sigwho-test
build/sigwho-test: tests/sigwho_test.c src/sigwho.c src/sigwho.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/sigwho_test.c src/sigwho.c
	./$@ || { rm -f $@; exit 1; }
# tests/droidicon_test.c: Android app icons' plain checks (src/media/droidiconchk.c: packages, the export gate, a sync's caps)
test: build/droidicon-test
build/droidicon-test: tests/droidicon_test.c src/media/droidiconchk.c src/media/droidiconchk.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/droidicon_test.c src/media/droidiconchk.c
	./$@ || { rm -f $@; exit 1; }
# tests/svgicon_test.c: an SVG icon with no answer from lord-media is asked for again, within limits; a refused one isn't
# (src/media/svgicon.c over the real image cache, a made-up media_job and a made-up clock)
test: build/svgicon-test
build/svgicon-test: tests/svgicon_test.c src/media/svgicon.c src/media/svgicon.h src/ui/image.c src/ui/ui.h src/ui/pngcheck.h build/obj/ui/stb.o
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/svgicon_test.c src/media/svgicon.c src/ui/image.c build/obj/ui/stb.o -lm -lpthread
	./$@ || { rm -f $@; exit 1; }
# tests/thrstack_test.c: a worker thread that overflows its stack still runs the SA_ONSTACK crash handler (src/thrstack.c)
test: build/thrstack-test
build/thrstack-test: tests/thrstack_test.c src/thrstack.c
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -Wl,--wrap=pthread_create -o $@ tests/thrstack_test.c src/thrstack.c -lpthread
	./$@ || { rm -f $@; exit 1; }
# tests/wdog_test.c: the compositor's watchdog (src/wdog.c): stalls seen, priority dropped, endless JS stopped
test: build/wdog-test
build/wdog-test: tests/wdog_test.c src/wdog.c src/wdog.h src/par.c src/par.h $(QJS_OBJ)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/wdog_test.c src/wdog.c src/par.c $(QJS_OBJ) -lm -lpthread
	./$@ || { rm -f $@; exit 1; }
# tests/par_test.c: the pixel loops' thread pool (src/par.c): every row of every job once, par_rows always back
test: build/par-test
build/par-test: tests/par_test.c src/par.c src/par.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/par_test.c src/par.c -lpthread
	./$@ || { rm -f $@; exit 1; }
# a community theme's text on its way to the session log (src/ui/logclean.c; security scan 0.8.9.6.2, F8)
test: build/logclean-test
build/logclean-test: tests/logclean_test.c src/ui/logclean.c src/ui/logclean.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=gnu11 -Isrc -o $@ tests/logclean_test.c src/ui/logclean.c
	./$@ || { rm -f $@; exit 1; }
# tests/timer_order_test.c: the JS timers (src/ui/js_prelude.h) against the prelude they replaced
test: build/timer-order-test
build/timer-order-test: tests/timer_order_test.c src/ui/js_prelude.h src/ui/stoporigin.h $(QJS_OBJ)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/timer_order_test.c $(QJS_OBJ) -lm -lpthread
	./$@ || { rm -f $@; exit 1; }
# tests/console_fmt_test.c: console.error never prints an empty value (src/ui/js_prelude.h, runtime/rootguard.js)
test: build/console-fmt-test
build/console-fmt-test: tests/console_fmt_test.c src/ui/js_prelude.h ../runtime/rootguard.js $(QJS_OBJ)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/console_fmt_test.c $(QJS_OBJ) -lm -lpthread
	./$@ || { rm -f $@; exit 1; }
test: build/tzif-test
build/tzif-test: tests/tzif_test.c src/ui/tzif.c src/ui/tzif.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/tzif_test.c src/ui/tzif.c
	./$@ || { rm -f $@; exit 1; }
# remote desktop security (docs/REMOTE.md, "Security analysis (0.8.3)"): the strict HTTP, form,
# cookie, WebSocket and JSON parsers, addresses and networks, the failed-login lockout and the
# connection rate; then the same parsers under ASan+UBSan with many random and mutated inputs
REMOTE_SEC_SRC := src/remote/rsec.c src/remote/ipnet.c src/remote/lockout.c src/remote/rtcwire.c
test: build/remote-sec-test build/remote-fuzz
build/remote-sec-test: tests/remote_sec_test.c $(REMOTE_SEC_SRC) src/remote/rsec.h src/remote/ipnet.h src/remote/lockout.h src/remote/rtcwire.h tests/rtc_offer_chrome.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/remote_sec_test.c $(REMOTE_SEC_SRC)
	./$@ || { rm -f $@; exit 1; }
build/remote-fuzz: tests/remote_fuzz.c $(REMOTE_SEC_SRC) src/remote/rsec.h src/remote/ipnet.h src/remote/lockout.h src/remote/rtcwire.h tests/rtc_offer_chrome.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) -Itests -O1 -g $(WARN) -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer \
	    -o $@ tests/remote_fuzz.c $(REMOTE_SEC_SRC)
	./$@ 100000 || { rm -f $@; exit 1; }
# the screen-sharing API (docs/SCREEN-SHARING.md): the wire format, the grants' file and the rate limits; then
# the same parsers under ASan+UBSan with random and mutated inputs. tests/share_e2e.sh runs a real session.
SHARE_SEC_SRC := src/remote/sharewire.c src/remote/sharegrant.c src/sec/json.c
SHARE_SEC_HDR := src/remote/sharewire.h src/remote/sharegrant.h src/remote/proto.h src/sec/json.h
test: build/share-test build/share-fuzz
build/share-test: tests/share_test.c $(SHARE_SEC_SRC) $(SHARE_SEC_HDR)
	@mkdir -p build
	$(CC) $(CPPFLAGS) -Isrc $(CFLAGS) $(WARN) -std=c11 -o $@ tests/share_test.c $(SHARE_SEC_SRC)
	./$@ || { rm -f $@; exit 1; }
build/share-fuzz: tests/share_fuzz.c $(SHARE_SEC_SRC) $(SHARE_SEC_HDR)
	@mkdir -p build
	$(CC) $(CPPFLAGS) -Isrc -O1 -g $(WARN) -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer \
	    -o $@ tests/share_fuzz.c $(SHARE_SEC_SRC)
	./$@ 200000 || { rm -f $@; exit 1; }
# Packaged apps: the check on an unpacked folder, a status item's description (docs/GO-LINK.md)
test: build/pkgapp-test
PKGAPP_TEST_SRC := src/sec/pkgapp.c src/sec/sign.c src/sec/statusitem.c src/sec/json.c src/lpk.c src/pkg/crypto.c
build/pkgapp-test: tests/pkgapp_test.c $(PKGAPP_TEST_SRC) build/obj/ui/stb.o $(wildcard src/sec/*.h) src/lpk.h src/pkg/crypto.h
	$(CC) $(CPPFLAGS) -Isrc $(CFLAGS) $(WARN) -std=c11 -DLORD_SIGN_TEST -o $@ tests/pkgapp_test.c $(PKGAPP_TEST_SRC) build/obj/ui/stb.o -lm
	./$@
# not part of any install: lord-server taking its official key and third app root from the environment, for
# tests/companion_e2e.sh. Only sign.c and pkgapp.c differ.
build/obj-pkgtest/%.o: src/sec/%.c $(HDR)
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -DLORD_PKGAPP_TEST -c -o $@ $<

# not part of make test: drives a real session on a test machine (tests/share_e2e.sh)
build/share-client: tests/share_client.c src/remote/sharewire.c $(SHARE_SEC_HDR)
	@mkdir -p build
	$(CC) $(CPPFLAGS) -Isrc $(CFLAGS) $(WARN) -std=c11 -o $@ tests/share_client.c src/remote/sharewire.c
# journal reader (Logs): normal and compact synthetic files, LZ4 and XZ, broken and
# truncated files; `build/journal-test dump <file>` dumps JSON to compare with journalctl
test: build/journal-test
build/journal-test: tests/journal_test.c src/logs/journal.c src/logs/journal.h src/pkg/xz.c build/obj/ui/stb.o
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/journal_test.c src/logs/journal.c src/pkg/xz.c build/obj/ui/stb.o -lm
	./$@ || { rm -f $@; exit 1; }
# per-app firewall: rules (precedence, networks, JSON) and DNS names (broken packets, LRU)
test: build/fw-rules-test build/dnsmap-test build/broker-restrict-test
# the firewall's non-network restrictions in the real broker code (docs/FIREWALL.md); open() is
# wrapped so a fake /dev/video9 can be opened
BROKER_RESTRICT_SRC := src/sec/brokersrv.c src/sec/brokervaults.c src/sec/capgate.c src/sec/brokerhands.c src/hands/handsapp.c src/hands/handsev.c src/sec/brokerclip.c src/sec/brokercam.c src/sec/restrict.c src/sec/perms.c src/sec/json.c \
                       src/fw/rules.c src/fw/fwmap.c src/media/proto.c src/fsops.c src/vault/vplace.c src/vault/vlist.c src/vault/vwire.c src/pkg/crypto.c
build/broker-restrict-test: tests/broker_restrict_test.c $(BROKER_RESTRICT_SRC) $(wildcard src/sec/*.h src/fw/*.h src/media/*.h)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/broker_restrict_test.c $(BROKER_RESTRICT_SRC) -Wl,--wrap=open
	./$@ || { rm -f $@; exit 1; }
# a QA desktop (--hands-qa) has no camera and no microphone (sec/capgate.h): the gate, and that it is the only way in
test: build/capgate-test
build/capgate-test: tests/capgate_test.c src/sec/capgate.c src/sec/capgate.h $(SRC)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -Isrc -o $@ tests/capgate_test.c src/sec/capgate.c -Wl,--wrap=open
	./$@ || { rm -f $@; exit 1; }
# the built-in permission that starts allowed (Screenshots' screen, GitHub #219): only that one, never the broker's, a saved deny wins
test: build/perms-default-test
build/perms-default-test: tests/perms_default_test.c src/sec/perms.c src/sec/json.c src/sec/perms.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/perms_default_test.c src/sec/perms.c src/sec/json.c
	./$@ || { rm -f $@; exit 1; }
# an isolated app's own copy on the clipboard: status, a secret's countdown, Keep (src/sec/brokerclip.c)
test: build/brokerclip-test
build/brokerclip-test: tests/brokerclip_test.c src/sec/brokerclip.c src/sec/brokerclip.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/brokerclip_test.c src/sec/brokerclip.c -lm
	./$@ || { rm -f $@; exit 1; }
# the spell checker and Writing for the isolated system apps (src/sec/brokerspell.c): system apps only, each connection's
# own jobs, the closed verbs, the caps, Hands on the person's dictionary (the services are fakes in the test)
test: build/brokerspell-test
build/brokerspell-test: tests/brokerspell_test.c src/sec/brokerspell.c src/sec/json.c src/sec/broker.h src/sec/broker_int.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/brokerspell_test.c src/sec/brokerspell.c src/sec/json.c
	./$@ || { rm -f $@; exit 1; }
# reading aloud and dictation for the isolated system apps (src/sec/brokervoice.c): system apps only, each connection's own
# reading and dictation, strict payloads, the microphone permission, restrictions and Hands (the services are fakes)
test: build/brokervoice-test
build/brokervoice-test: tests/brokervoice_test.c src/sec/brokervoice.c src/sec/broker.h src/sec/broker_int.h src/stt/dictate.h src/stt/sttproto.c src/stt/sttproto.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=gnu11 -fsanitize=address,undefined -fno-sanitize-recover=undefined -o $@ tests/brokervoice_test.c src/sec/brokervoice.c src/stt/sttproto.c -lm
	./$@ || { rm -f $@; exit 1; }
# lord-maild for the isolated system apps (src/sec/brokermail.c): who may ask what, files, Mail-only verbs
test: build/brokermail-test
build/brokermail-test: tests/brokermail_test.c src/sec/brokermail.c src/sec/json.c src/mail/mailgate.c src/mail/unsubgate.c src/mail/unsub.c src/mail/mailx.c src/secret/secuse_app.c $(wildcard src/sec/*.h src/mail/*.h src/secret/secuse_app.h)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/brokermail_test.c src/sec/brokermail.c src/sec/json.c src/mail/mailgate.c src/mail/unsubgate.c src/mail/unsub.c src/mail/mailx.c src/secret/secuse_app.c -lpthread
	./$@ || { rm -f $@; exit 1; }
# tests/launch_cli.c: the real Linux app launcher outside the desktop, for tests/fwlinux/files.sh
# (built by `make test`, run by that script in the VM)
LAUNCH_CLI_SRC := src/lordlog.c src/apps.c src/hw/pkclient.c src/fpak.c src/fpfolders.c src/fpspawner.c src/iconfind.c src/term/termapp.c src/wl/xdgact.c src/fsops.c src/hw/defaults.c src/hw/mimeapps.c src/sec/cgroup.c src/sec/sandbox.c \
                  src/sec/restrict.c src/fw/rules.c src/fw/fwmap.c src/sec/json.c
test: build/launch-cli
build/launch-cli: tests/launch_cli.c $(LAUNCH_CLI_SRC) src/apps.h $(wildcard src/sec/*.h src/fw/*.h src/hw/*.h)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/launch_cli.c $(LAUNCH_CLI_SRC)
# tests/fpspawn_cli.c: a Flatpak app with lord-server's Spawn portal and the app's Spawn helper, for
# tests/fwflatpak/spawn.sh in a session (built by `make test`, run by that script)
test: build/fpspawn-cli
build/fpspawn-cli: tests/fpspawn_cli.c tests/privbus.h $(LAUNCH_CLI_SRC) src/fpspawn.c src/vault/dbus.c src/sec/appid.c src/apps.h src/fpspawn.h src/fpspawner.h $(wildcard src/sec/*.h src/fw/*.h src/hw/*.h)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/fpspawn_cli.c $(LAUNCH_CLI_SRC) src/fpspawn.c src/vault/dbus.c src/sec/appid.c
# tests/apps_actions_test.c: desktop actions (Actions= and [Desktop Action …]) in the real launcher
test: build/apps-actions-test
build/apps-actions-test: tests/apps_actions_test.c $(LAUNCH_CLI_SRC) src/apps.h $(wildcard src/sec/*.h src/fw/*.h src/hw/*.h)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/apps_actions_test.c $(LAUNCH_CLI_SRC)
	./$@ || { rm -f $@; exit 1; }
# tests/apps_profile_test.c: lord.apps.launchProfile (approved 2026-11-24): the browser table, its system .desktop, the
# profile folder its own Local State lists (hostile files refused), the one argv element built in C
test: build/apps-profile-test
build/apps-profile-test: tests/apps_profile_test.c $(LAUNCH_CLI_SRC) src/apps.h $(wildcard src/sec/*.h src/fw/*.h src/hw/*.h)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/apps_profile_test.c $(LAUNCH_CLI_SRC)
	./$@ || { rm -f $@; exit 1; }
# tests/iconfind_test.c: where an icon name's file is (src/iconfind.c): PNG, then SVG, then symbolic, over a made-up tree
test: build/iconfind-test
build/iconfind-test: tests/iconfind_test.c src/iconfind.c src/iconfind.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/iconfind_test.c src/iconfind.c
	./$@ || { rm -f $@; exit 1; }
# tests/apps_term_test.c: terminal apps (Terminal=true) in the launcher and their one-shot slots (term/termapp.c); under
# AddressSanitizer: it once used the list of the launcher after it was freed, a crash only at some speeds
test: build/apps-term-test
build/apps-term-test: tests/apps_term_test.c $(LAUNCH_CLI_SRC) src/apps.h src/term/termapp.h $(wildcard src/sec/*.h src/fw/*.h src/hw/*.h)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -fsanitize=address -fno-omit-frame-pointer $(WARN) -std=c11 -o $@ tests/apps_term_test.c $(LAUNCH_CLI_SRC)
	./$@ || { rm -f $@; exit 1; }
# tests/defaults_test.c: the default app for a MIME type (user choice, system default, first
# declaring app) and launchWith('') over a fake XDG tree
test: build/defaults-test
build/defaults-test: tests/defaults_test.c $(LAUNCH_CLI_SRC) src/apps.h $(wildcard src/sec/*.h src/fw/*.h src/hw/*.h)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/defaults_test.c $(LAUNCH_CLI_SRC)
	./$@ || { rm -f $@; exit 1; }
# tests/notifyd_cli.c: the real notification server on a private bus, for tests/fwlinux/notify.sh
NOTIFYD_CLI_SRC := src/hw/notifyd.c src/wl/xdgact.c src/sec/appid.c src/hw/jbuf.c src/vault/dbus.c src/sec/restrict.c src/fw/rules.c src/fw/fwmap.c src/sec/json.c
test: build/notifyd-cli build/notifyd-test
build/notifyd-test: tests/notifyd_test.c $(NOTIFYD_CLI_SRC) $(wildcard src/hw/*.h src/sec/*.h src/fw/*.h src/vault/*.h)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/notifyd_test.c $(NOTIFYD_CLI_SRC)
	./$@ || { rm -f $@; exit 1; }
build/notifyd-cli: tests/notifyd_cli.c tests/privbus.h $(NOTIFYD_CLI_SRC) $(wildcard src/hw/*.h src/sec/*.h src/fw/*.h src/vault/*.h)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/notifyd_cli.c $(NOTIFYD_CLI_SRC)
# tests/pwguard_cli.c: the PipeWire guard against the session's PipeWire, for tests/fwlinux/mic.sh;
# tests/pwguard_test.c: its POD reader and node classes
PWGUARD_SRC := src/sec/pwguard.c src/sec/alsacap.c src/sec/appid.c src/sec/restrict.c src/fw/rules.c src/fw/fwmap.c src/sec/json.c
test: build/pwguard-cli build/pwguard-test
build/pwguard-cli: tests/pwguard_cli.c $(PWGUARD_SRC) $(wildcard src/sec/*.h src/fw/*.h)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/pwguard_cli.c $(PWGUARD_SRC)
build/pwguard-test: tests/pwguard_test.c tests/pwguard_fake.h $(PWGUARD_SRC) $(wildcard src/sec/*.h src/fw/*.h)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/pwguard_test.c $(PWGUARD_SRC)
	./$@ || { rm -f $@; exit 1; }
# tests/wl_globals.c: the compositor's globals as a client sees them (tests/fwlinux/screen.sh)
build/wl-globals: tests/wl_globals.c
	@mkdir -p build
	$(CC) $(CFLAGS) $(WARN) -std=c11 -o $@ $< -lwayland-client
# Wayland and Xwayland conformance, point by point, scored 0–100 % per protocol (tools/wl-conformance.mjs, docs/WAYLAND.md,
# "Conformance"): a headless lord-server, build/wl-conformance-client and build/x11-conformance-client (built by the tool).
# Needs the theme bundle (npm run build). WLCONF_ARGS=--record writes docs/wayland-conformance.json. It runs
# build/lord-server-test (the test hooks, below), never the installed lord-server.
wl-conformance: build/lord-server-test build/wl-globals
	node ../tools/wl-conformance.mjs $(WLCONF_ARGS)
.PHONY: wl-conformance
build/fw-rules-test: tests/fw_rules_test.c src/fw/rules.c src/fw/fwmap.c src/sec/json.c $(wildcard src/fw/*.h) src/sec/json.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/fw_rules_test.c src/fw/rules.c src/fw/fwmap.c src/sec/json.c
	./$@ || { rm -f $@; exit 1; }
# subscribed blocklists (0.8.5): raw parsers, the set, the compiled file, fuzzing (docs/FIREWALL.md, "Blocklists")
test: build/fwlists-test
build/fwlists-test: tests/fwlists_test.c src/fw/fwlists.c src/fw/rules.c src/fw/fwmap.c src/sec/json.c $(wildcard src/fw/*.h) src/sec/json.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/fwlists_test.c src/fw/fwlists.c src/fw/rules.c src/fw/fwmap.c src/sec/json.c
	./$@ || { rm -f $@; exit 1; }
build/fwlists-test-asan: tests/fwlists_test.c src/fw/fwlists.c src/fw/rules.c src/fw/fwmap.c src/sec/json.c $(wildcard src/fw/*.h)
	@mkdir -p build
	$(CC) $(CPPFLAGS) -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined $(WARN) -std=c11 -o $@ tests/fwlists_test.c src/fw/fwlists.c src/fw/rules.c src/fw/fwmap.c src/sec/json.c
	./$@
# the destinations a user types in the rule sheet (tests/fw_dest_cases.txt), through the store's
# parser; tests/fwrule_input_test.mjs checks the same file against sdk/fwrule.js (run_suites.sh)
test: build/fwdest-test
build/fwdest-test: tests/fwdest_test.c tests/fw_dest_cases.txt tests/fw_domain_cases.txt src/fw/rules.c src/fw/fwmap.c src/sec/json.c $(wildcard src/fw/*.h) src/sec/json.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/fwdest_test.c src/fw/rules.c src/fw/fwmap.c src/sec/json.c
	./$@ || { rm -f $@; exit 1; }
build/dnsmap-test: tests/dnsmap_test.c src/fw/dnsmap.c src/fw/rules.c src/fw/fwmap.c src/sec/json.c $(wildcard src/fw/*.h) src/sec/json.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/dnsmap_test.c src/fw/dnsmap.c src/fw/rules.c src/fw/fwmap.c src/sec/json.c
	./$@ || { rm -f $@; exit 1; }
# backup engine: snapshots, hard links, restore, retention, interruptions, exclusions, encryption
build/lord-server: build/obj/vault/monocypher.o
test: build/backup-test
build/backup-test: tests/backup_test.c src/backup/engine.c src/share/shserved.c src/backup/crypt.c src/fsops.c src/backup/engine.h src/backup/crypt.h src/fsops.h build/obj/vault/monocypher.o
	@mkdir -p build
	$(CC) $(CPPFLAGS) -isystem ../third_party/monocypher $(CFLAGS) $(WARN) -std=c11 -o $@ tests/backup_test.c src/backup/engine.c src/share/shserved.c src/backup/crypt.c src/fsops.c build/obj/vault/monocypher.o -lpthread
	./$@ || { rm -f $@; exit 1; }
# Monitor's MaxMind DB reader (country of an IP): known lookups and broken files
build/mmdb-test: tests/mmdb_test.c src/monitor/mmdb.c src/monitor/mmdb.h src/pkg/xz.c build/obj/ui/stb.o
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/mmdb_test.c src/monitor/mmdb.c src/pkg/xz.c build/obj/ui/stb.o -lm
# drawing time of the Monitor's vector map (not a test: it measures; see docs/MONITOR.md)
build/map-bench: tests/map_bench.c src/monitor/map.c src/monitor/map.h src/monitor/mon.c src/monitor/disktemp.c src/monitor/voltage.c src/monitor/gpustat.c src/monitor/nvgpu.c src/sysreport/ids.c src/hw/rpifw.c src/monitor/conn.c src/monitor/procctl.c src/monitor/mmdb.c src/pkg/xz.c build/obj/ui/stb.o
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/map_bench.c src/monitor/map.c src/monitor/mon.c src/monitor/disktemp.c src/monitor/voltage.c src/monitor/gpustat.c src/monitor/nvgpu.c src/sysreport/ids.c src/hw/rpifw.c src/monitor/conn.c src/monitor/procctl.c src/monitor/mmdb.c src/pkg/xz.c src/fw/rules.c src/fw/fwmap.c src/sec/json.c src/sec/cgroup.c build/obj/ui/stb.o -lm -lpthread
# Monitor process actions (src/monitor/procctl.c): the protected list, stat parsing, a signal that
# refuses a stale start time (PID reuse), TERM/KILL on a child, and the Get Info JSON
test: build/procctl-test
# one reading of Monitor → Network's sockets (tests/conn_dump.c), for checking conn.c by hand
build/conn-dump: tests/conn_dump.c src/monitor/conn.c src/monitor/mon.c src/monitor/disktemp.c src/monitor/voltage.c src/monitor/gpustat.c src/monitor/nvgpu.c src/sysreport/ids.c src/hw/rpifw.c src/monitor/mmdb.c src/pkg/xz.c build/obj/ui/stb.o
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/conn_dump.c src/monitor/mon.c src/monitor/disktemp.c src/monitor/voltage.c src/monitor/gpustat.c src/monitor/nvgpu.c src/sysreport/ids.c src/hw/rpifw.c src/monitor/conn.c src/monitor/procctl.c src/monitor/mmdb.c src/pkg/xz.c src/fw/rules.c src/fw/fwmap.c src/sec/json.c src/sec/cgroup.c build/obj/ui/stb.o -lm -lpthread
build/procctl-test: tests/procctl_test.c src/monitor/procctl.c src/monitor/procctl.h src/monitor/exeown.c src/monitor/exeown.h src/monitor/mon.c src/monitor/disktemp.c src/monitor/voltage.c src/monitor/gpustat.c src/monitor/nvgpu.c src/sysreport/ids.c src/hw/rpifw.c src/monitor/conn.c src/monitor/mmdb.c src/pkg/xz.c build/obj/ui/stb.o
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/procctl_test.c src/monitor/procctl.c src/monitor/exeown.c src/monitor/mon.c src/monitor/disktemp.c src/monitor/voltage.c src/monitor/gpustat.c src/monitor/nvgpu.c src/sysreport/ids.c src/hw/rpifw.c src/monitor/conn.c src/monitor/mmdb.c src/pkg/xz.c src/fw/rules.c src/fw/fwmap.c src/sec/json.c src/sec/cgroup.c build/obj/ui/stb.o -lm -lpthread
	./$@ || { rm -f $@; exit 1; }
# (0.8.9.6) Monitor → Get Info's description (src/monitor/describe.c): Debian's Description-md5, a package's description
# and its translation, manual pages' NAME, a unit's Description=
test: build/describe-test
build/describe-test: tests/describe_test.c src/monitor/describe.c src/monitor/describe.h src/pkg/xz.c src/sec/json.c build/obj/ui/stb.o
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=gnu11 -fsanitize=address,undefined -fno-sanitize-recover=undefined -o $@ tests/describe_test.c src/monitor/describe.c src/pkg/xz.c src/sec/json.c build/obj/ui/stb.o -lm -lpthread
	./$@ || { rm -f $@; exit 1; }
# the same from the command line, for tests/describe_coverage.mjs (a test tool, never installed)
build/describe-cli: tests/describe_cli.c src/monitor/describe.c src/monitor/describe.h src/monitor/exeown.c src/pkg/xz.c src/sec/json.c build/obj/ui/stb.o
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=gnu11 -o $@ tests/describe_cli.c src/monitor/describe.c src/monitor/exeown.c src/pkg/xz.c src/sec/json.c build/obj/ui/stb.o -lm -lpthread
# Monitor → Voltage (src/monitor/voltage.c): hwmon, batteries and adapters on fake sysfs trees, hostile values
test: build/voltage-test
build/voltage-test: tests/voltage_test.c src/monitor/voltage.c src/monitor/voltage.h src/hw/rpifw.c src/hw/rpifw.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -D_GNU_SOURCE -o $@ tests/voltage_test.c src/monitor/voltage.c src/hw/rpifw.c
	./$@ || { rm -f $@; exit 1; }
# Monitor → GPU (src/monitor/gpustat.c): fdinfo, pp_dpm, lord-say's note and maps lines; cards, clients and the
# installed APIs on a fake tree; hostile values
test: build/gpustat-test
build/gpustat-test: tests/gpustat_test.c src/monitor/gpustat.c src/monitor/gpustat.h src/sysreport/ids.c src/sec/json.c
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -D_GNU_SOURCE -o $@ tests/gpustat_test.c src/monitor/gpustat.c src/sysreport/ids.c src/sec/json.c
	./$@ || { rm -f $@; exit 1; }
# the Monitor's traffic history file: totals, 7-day/30-day rotation, cut and damaged files, Clear
test: build/nethist-test
build/nethist-test: tests/nethist_test.c src/monitor/nethist.c src/monitor/nethist.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/nethist_test.c src/monitor/nethist.c -lm
	./$@ || { rm -f $@; exit 1; }
# canvas.c rows: SIMD (NEON on aarch64) against C, bit for bit, and how long each one takes
# UI engine (docs/DESIGN.md "Engine notes"): ellipsis in LTR/RTL/Arabic/Thai/emoji, per-side borders,
# per-corner radii, logical edges, transforms and hit testing, and the dragged window's frames against
# the golden hashes in tests/drag_golden_{cpu,gpu}.txt; `build/engine-test bench-slideshow` times the wallpaper
# slideshow's transition on 1920x1080; `build/engine-test bench` times a 2000-row
# list and a window drag on one and two displays
ENGINE_SRC := src/gpu/gscissor.c src/gpu/gcontend.c src/ui/wave.c src/sound/spectrum.c src/ui/node.c src/ui/style.c src/ui/layout.c src/ui/transform.c src/ui/text.c src/ui/textlayout.c src/ui/caret.c src/ui/grapheme.c src/ui/image.c \
              src/ui/paint.c src/ui/otf.c src/ui/fonts.c src/ui/unicode.c src/ui/bidi.c src/ui/shape.c src/ui/shape_indic.c \
              src/ui/shape_syl.c src/ui/shape_khmer.c src/ui/shape_myanmar.c src/ui/shape_use.c src/ui/thbrk.c src/canvas.c
test: build/engine-test
# the terminal's damage (term.c term_damage): a real session fed like a TUI and at random, every frame painted in part
# equal to a full repaint, and only the cells that changed repainted
test: build/term-damage-test
build/term-damage-test: tests/term_damage_test.c $(ENGINE_SRC) src/term/term.c src/term/term_paint.c src/term/hold.c src/term/pty.c src/term/pastefilter.c src/term/tcapture.c src/term/tsecret.c src/sec/cgroup.c build/obj/term/vt.o build/obj/ui/stb.o $(HDR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/term_damage_test.c $(ENGINE_SRC) src/term/term.c src/term/term_paint.c src/term/hold.c src/term/pty.c src/term/pastefilter.c src/term/tcapture.c src/term/tsecret.c src/sec/cgroup.c build/obj/term/vt.o build/obj/ui/stb.o -lm -lpthread
# what the second part of Noto's symbols draws, and that nothing changes without it (fonts_pick is wrapped to hide fonts)
test: build/symbols-font-test
build/symbols-font-test: tests/symbols_font_test.c src/ui/textlayout.c src/term/term_paint.c $(filter-out src/ui/textlayout.c,$(ENGINE_SRC)) src/term/term.c src/term/hold.c src/term/pty.c src/term/pastefilter.c src/term/tcapture.c src/term/tsecret.c src/sec/cgroup.c build/obj/term/vt.o build/obj/ui/stb.o $(HDR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -Wl,--wrap=fonts_pick -o $@ tests/symbols_font_test.c $(filter-out src/ui/textlayout.c,$(ENGINE_SRC)) src/term/term.c src/term/hold.c src/term/pty.c src/term/pastefilter.c src/term/tcapture.c src/term/tsecret.c src/sec/cgroup.c build/obj/term/vt.o build/obj/ui/stb.o -lm -lpthread
build/engine-test: tests/engine_test.c $(ENGINE_SRC) src/hands/handscur.c src/outputs.c src/bench/lbinput.c src/media/mviews.c build/obj/ui/stb.o $(HDR) tests/drag_golden_cpu.txt tests/drag_golden_gpu.txt
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/engine_test.c $(ENGINE_SRC) src/hands/handscur.c src/outputs.c src/bench/lbinput.c src/media/mviews.c build/obj/ui/stb.o -lm -lpthread
	./$@ || { rm -f $@; exit 1; }
# the frame pipeline's decisions (src/fpipe.c, docs/GPU.md "The frame pipeline"): LORD_PIPELINE, the auto
# mode, what a display does next, when input waits, and a display on a vblank grid with and without it
test: build/fpipe-test
build/fpipe-test: tests/fpipe_test.c src/fpipe.c src/fpipe.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/fpipe_test.c src/fpipe.c
	./$@ || { rm -f $@; exit 1; }
# test_drag_exact's golden hashes for this architecture: only on the reference code (001633b plus
# step 9, the corners' restore on the drag layer and main's blur-margin repaint), never to make a changed frame pass
# (tests/engine_test.c, "The dragged window, pixel for pixel")
drag-golden: tests/engine_test.c $(ENGINE_SRC) src/hands/handscur.c src/outputs.c src/bench/lbinput.c src/media/mviews.c build/obj/ui/stb.o $(HDR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o build/engine-golden tests/engine_test.c $(ENGINE_SRC) src/hands/handscur.c src/outputs.c src/bench/lbinput.c src/media/mviews.c build/obj/ui/stb.o -lm -lpthread
	./build/engine-golden drag-golden
build/canvas-test: tests/canvas_test.c src/canvas.c src/canvas.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -DLORD_CANVAS_TEST -o $@ tests/canvas_test.c src/canvas.c -lm
# the tray host's readers without a bus (src/ui/snimodel.c): the registered service, IconPixmap at the bar's size, texts,
# a dbusmenu layout within its depth and item caps
test: build/sni-test
build/sni-test: tests/sni_test.c src/ui/snimodel.c src/ui/snimodel.h src/vault/dbus.c src/vault/dbus.h src/hw/jbuf.c src/hw/jbuf.h src/sec/json.c
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/sni_test.c src/ui/snimodel.c src/vault/dbus.c src/hw/jbuf.c src/sec/json.c
	./$@ || { rm -f $@; exit 1; }
# the OpenURI portal's checks without a bus (src/ui/portalcheck.c): web addresses, local files, a file swapped after the check
build/portal-check-test: tests/portal_check_test.c src/ui/portalcheck.c src/ui/portalcheck.h src/fsops.c src/fsops.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/portal_check_test.c src/ui/portalcheck.c src/fsops.c -lpthread
# LordOS's log files (src/lordlog.c): names, folders against symlink tricks, the cap, the line format, lord-log
test: build/lordlog-test
build/lordlog-test: tests/lordlog_test.c src/lordlog.c src/lordlog.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) -O1 -g $(WARN) -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer \
	    -o $@ tests/lordlog_test.c src/lordlog.c
	./$@ || { rm -f $@; exit 1; }
build/fsops-test: tests/fsops_test.c src/fsops.c src/fsops.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -DFSOPS_TEST -o $@ tests/fsops_test.c src/fsops.c -lpthread
# lord.fs's Async calls (Files on Cloud and network folders): a slow file system never holds the caller (0.8.8.7)
# settings.json and the clipboard's stores saved off the interface's thread (GitHub #250)
build/bgsave-test: tests/bgsave_test.c src/bgsave.c src/bgsave.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -DBGSAVE_TEST -o $@ tests/bgsave_test.c src/bgsave.c -lpthread
# the font catalog's cache and its first scan off the interface's thread (QA 0.8.10~ws229, src/ui/fonts.c)
test: build/fonts-cache-test
build/fonts-cache-test: tests/fonts_cache_test.c src/ui/fonts.c src/ui/fonts.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -DFONTS_TEST -o $@ tests/fonts_cache_test.c src/ui/fonts.c -lpthread
# lord.net.interfaces()/routes() off the interface's thread (issue #369): a hung Wi-Fi driver never freezes input
build/netcache-test: tests/netcache_test.c src/net/netcache.c src/net/netcache.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/netcache_test.c src/net/netcache.c -lpthread
build/fsasync-test: tests/fsasync_test.c src/fsasync.c src/fsasync.h src/fsops.c src/fsops.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -DFSASYNC_TEST -o $@ tests/fsasync_test.c src/fsasync.c src/fsops.c -lpthread
# saving a file on a worker (docs/FILES.md "Saving"): a slow disk, a folder that changes under it, the end of the session. By hand with
# build/fssave-tsan too (run_suites.sh runs both)
FSSAVE_SRC := tests/fssave_test.c src/fsasync.c src/fsops.c
build/fssave-test: $(FSSAVE_SRC) src/fsasync.h src/fsops.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) -O1 -g $(WARN) -std=c11 -DFSASYNC_TEST -DFSOPS_TEST_WRITE -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -o $@ $(FSSAVE_SRC) -lpthread
build/fssave-tsan: $(FSSAVE_SRC) src/fsasync.h src/fsops.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) -O1 -g $(WARN) -std=c11 -DFSASYNC_TEST -DFSOPS_TEST_WRITE -fsanitize=thread -o $@ $(FSSAVE_SRC) -lpthread
# saving speech as a sound file: its name, over another, a failure, stopped halfway
build/speaksave-test: tests/speaksave_test.c src/tts/speak.c src/tts/speak.h src/fsasync.c src/fsasync.h src/fsops.c
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/speaksave_test.c src/tts/speak.c src/fsasync.c src/fsops.c -lpthread
# the Trash emptied while things are sent to it and put back, and a file that takes another's name (fsops.c, fsasync.c)
test: build/trash-race-test
build/trash-race-test: tests/trash_race_test.c src/fsasync.c src/fsasync.h src/fsops.c src/fsops.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) -O1 -g $(WARN) -std=c11 -DFSASYNC_TEST -DFSOPS_TEST -fsanitize=address,undefined -fno-sanitize-recover=all -o $@ tests/trash_race_test.c src/fsasync.c src/fsops.c -lpthread
	./$@ || { rm -f $@; exit 1; }
build/slowdisk-preload.so: tests/slowdisk_preload.c
	@mkdir -p build
	$(CC) -O1 $(WARN) -std=c11 -shared -fPIC -o $@ $< -ldl
# files from LordOS to Android apps (S1, S2, S4, S6): the drop gate, the checks, the name cleaner (fuzzed), the copy, the clean-up
build/droidshare-test: tests/droidshare_test.c src/droid/droidshare.c src/droid/droidshare.h src/fsops.c src/fsops.h src/sec/json.c src/sec/json.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -DDROIDSHARE_TEST -o $@ tests/droidshare_test.c src/droid/droidshare.c src/fsops.c src/sec/json.c -lpthread
# Android's Settings → Connected devices opens LordOS's Bluetooth page: every limit refuses (src/droid/droidlink.h)
test: build/droidlink-test
build/droidlink-test: tests/droidlink_test.c src/droid/droidlink.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/droidlink_test.c
	./$@ || { rm -f $@; exit 1; }
# lord.fs.watch / unwatch (desktop icons, Files): coalesced, name-free folder changes, the limit and the refusals
build/loginonce-test: tests/loginonce_test.c src/loginonce.c src/loginonce.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/loginonce_test.c src/loginonce.c
build/fswatch-test: tests/fswatch_test.c src/fswatch.c src/fswatch.h src/fsops.c src/fsops.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -DFSWATCH_TEST -o $@ tests/fswatch_test.c src/fswatch.c src/fsops.c -lpthread
# touchpad driver (src/tp): gestures of the simulated touchpad (../tests/touchpad-sim) → what's recognized
build/tp-test: tests/tp_test.c src/tp/tp.c src/tp/tp.h ../tests/touchpad-sim/gestures.c ../tests/touchpad-sim/gestures.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/tp_test.c src/tp/tp.c ../tests/touchpad-sim/gestures.c -lm
# the on-screen keyboard: devices, allowed keys, the queue and XKB labels; the lock lights (input.c)
test: build/osk-test
build/osk-test: tests/osk_test.c src/osk.c src/osk.h src/keyboard.c src/keyboard.h src/input.c src/input.h src/tp/tp.c src/tp/tp.h src/tablet.c src/tablet.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=gnu11 -o $@ tests/osk_test.c src/osk.c src/keyboard.c src/input.c src/tp/tp.c src/tablet.c -lxkbcommon -lm
	./$@ || (rm -f $@; exit 1)

# tests/fssearch_test.c: lord.fs.searchAsync (src/fssearch.c) in slices on fsasync.c's workers, its limits and cancel
build/fssearch-test: tests/fssearch_test.c src/fssearch.c src/fssearch.h src/fsasync.c src/fsasync.h src/fsops.c src/fsops.h src/doc/wire.c
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -DFSASYNC_TEST -DFSSEARCH_TEST -o $@ tests/fssearch_test.c src/fssearch.c src/fsasync.c src/fsops.c src/doc/wire.c -lpthread

# a keyboard's and a mouse's keys after the kernel's queue overflowed (SYN_DROPPED): only releases made up (input.c)
test: build/input-resync-test
build/input-resync-test: tests/input_resync_test.c src/osk.c src/osk.h src/keyboard.c src/keyboard.h src/input.c src/input.h src/inputkind.h src/tp/tp.c src/tp/tp.h src/tablet.c src/tablet.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=gnu11 -o $@ tests/input_resync_test.c src/osk.c src/keyboard.c src/input.c src/tp/tp.c src/tablet.c -lxkbcommon -lm
	./$@ || (rm -f $@; exit 1)

# the same on a real uinput keyboard, where EVIOCGKEY answers; "skipped: needs /dev/uinput" without a writable one
test: build/input-uinput-test
build/input-uinput-test: tests/input_uinput_test.c src/osk.c src/osk.h src/keyboard.c src/keyboard.h src/input.c src/input.h src/inputkind.h src/tp/tp.c src/tp/tp.h src/tablet.c src/tablet.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=gnu11 -o $@ tests/input_uinput_test.c src/osk.c src/keyboard.c src/input.c src/tp/tp.c src/tablet.c -lxkbcommon -lm
	./$@ || (rm -f $@; exit 1)

build/ime-test: tests/ime_test.c src/ime.c src/ime.h src/imelearn.c src/imelearn.h src/bgsave.c src/bgsave.h src/keyboard.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/ime_test.c src/ime.c src/imelearn.c src/bgsave.c -lpthread
build/bidi-test: tests/bidi_test.c src/ui/bidi.c src/ui/unicode.c src/ui/grapheme.c src/ui/caret.c $(HDR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/bidi_test.c src/ui/bidi.c src/ui/unicode.c src/ui/grapheme.c src/ui/caret.c
build/sound-test: tests/sound_test.c src/sound/pulse.c src/sound/sndcard.c src/sound/pulse.h src/sound/sndcard.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/sound_test.c src/sound/pulse.c src/sound/sndcard.c
# which microphone a recording opens (snd_mic_source) and the level meter's stream, against a pretend sound server
# (tests/pulse_fake.h); build/pulse-fake is that server alone, for tests/mic_source_headless.sh
MIC_SOURCE_SRC := src/sound/snd.c src/sound/spectrum.c src/sec/capgate.c src/sound/sndcard.c src/sound/pulse.c src/media/maudio.c src/media/mpulse.c
build/mic-source-test: tests/mic_source_test.c tests/pulse_fake.h $(MIC_SOURCE_SRC) src/sound/snd.h src/sound/pulse.h src/media/media_int.h src/media/mpulse.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/mic_source_test.c $(MIC_SOURCE_SRC) -lm
build/pulse-fake: tests/pulse_fake.c tests/pulse_fake.h src/sound/pulse.c src/sound/pulse.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/pulse_fake.c src/sound/pulse.c
test: build/mic-source-test build/pulse-fake
build/sound-cli: tests/sound_cli.c src/sound/snd.c src/sound/spectrum.c src/sec/capgate.c src/sound/sndcard.c src/sound/pulse.c src/sound/snd.h src/sound/pulse.h src/sound/sndcard.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/sound_cli.c src/sound/snd.c src/sound/spectrum.c src/sec/capgate.c src/sound/sndcard.c src/sound/pulse.c -lm
NET_SRC := src/net/nl.c src/net/crypto.c src/net/state.c src/net/sys.c src/net/dhcp.c src/net/wifi.c src/net/wg.c src/net/ovpn.c src/net/vpn.c src/net/forti.c src/net/vici.c src/net/ipsec.c src/net/vpnproc.c src/net/actions.c src/net/ifwatch.c src/net/wake.c src/net/nmtake.c src/net/ifdtake.c
build/net-test: tests/net_test.c $(NET_SRC) $(PKG_SRC) src/sec/cgroup.c build/obj/ui/stb.o src/net/net.h src/net/netpriv.h src/net/vpn.h src/net/ifwatch.h src/net/wake.h src/net/nmtake.h src/net/ifdtake.h src/admin.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/net_test.c $(NET_SRC) $(PKG_SRC) src/sec/cgroup.c build/obj/ui/stb.o -lm
# openfortivpn's output (certificate block, errors, single sign-on) and the sign-in reply: tests/forti_test.c
test: build/forti-test
build/forti-test: tests/forti_test.c src/net/forti.c src/net/forti.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/forti_test.c src/net/forti.c
	./$@ || { rm -f $@; exit 1; }
# Test Wayland app with dmabuf (udmabuf): see docs/GPU.md. Needs libwayland-client.
CLIENT_PROTO := stable/xdg-shell/xdg-shell unstable/xdg-decoration/xdg-decoration-unstable-v1 stable/linux-dmabuf/linux-dmabuf-v1 stable/presentation-time/presentation-time \
                unstable/relative-pointer/relative-pointer-unstable-v1 unstable/pointer-constraints/pointer-constraints-unstable-v1 \
                unstable/pointer-gestures/pointer-gestures-unstable-v1 unstable/primary-selection/primary-selection-unstable-v1 \
                stable/viewporter/viewporter staging/fractional-scale/fractional-scale-v1 unstable/xdg-output/xdg-output-unstable-v1 \
                stable/tablet/tablet-v2 staging/cursor-shape/cursor-shape-v1 unstable/idle-inhibit/idle-inhibit-unstable-v1 \
                unstable/xdg-foreign/xdg-foreign-unstable-v2 staging/xdg-dialog/xdg-dialog-v1 unstable/text-input/text-input-unstable-v3 \
                staging/security-context/security-context-v1 \
                unstable/keyboard-shortcuts-inhibit/keyboard-shortcuts-inhibit-unstable-v1 \
                staging/single-pixel-buffer/single-pixel-buffer-v1 staging/alpha-modifier/alpha-modifier-v1 \
                staging/ext-idle-notify/ext-idle-notify-v1 staging/xdg-toplevel-icon/xdg-toplevel-icon-v1 \
                staging/linux-drm-syncobj/linux-drm-syncobj-v1 \
                staging/drm-lease/drm-lease-v1
CLIENT_PROTO += staging/fifo/fifo-v1 staging/commit-timing/commit-timing-v1 staging/tearing-control/tearing-control-v1 \
                staging/content-type/content-type-v1
CLIENT_GEN := $(foreach p,$(CLIENT_PROTO),build/gen/client/$(notdir $(p))-client-protocol.h build/gen/client/$(notdir $(p))-protocol.c)
define wl_client_proto
build/gen/client/$(notdir $(1))-client-protocol.h: $(WLPROTO)/$(1).xml
	@mkdir -p build/gen/client
	wayland-scanner client-header $$< $$@
build/gen/client/$(notdir $(1))-protocol.c: $(WLPROTO)/$(1).xml
	@mkdir -p build/gen/client
	wayland-scanner private-code $$< $$@
endef
$(foreach p,$(CLIENT_PROTO),$(eval $(call wl_client_proto,$(p))))
# fifo-v1, commit-timing-v1 and the rest of build/wltiming-test's protocols against a headless lord-server: tests/wltiming_client.c,
# run by tests/wltiming_headless.sh (run_suites.sh). Here, after CLIENT_GEN: a rule reads its prerequisites where it stands
build/wltiming-client: tests/wltiming_client.c $(CLIENT_GEN)
	$(CC) $(CFLAGS) -D_GNU_SOURCE -Ibuild/gen $(WARN) -std=c11 -o $@ tests/wltiming_client.c $(filter %.c,$(CLIENT_GEN)) -lwayland-client -lm
build/dmabuf-client: tests/dmabuf_client.c $(CLIENT_GEN)
	$(CC) $(CFLAGS) -D_GNU_SOURCE -Ibuild/gen $(WARN) -std=c11 -o $@ tests/dmabuf_client.c $(filter %.c,$(CLIENT_GEN)) -lwayland-client
# Who draws the frame: xdg-decoration and KDE's server-decoration modes, also switched live
# (tests/deco_client.c; run inside a session: WAYLAND_DISPLAY=wayland-0 build/deco-client). Built by `make test` since
# 0.8.10.3: tests/style_colors_scene opens two Linux windows with it (#481)
test: build/deco-client
build/deco-client: tests/deco_client.c $(CLIENT_GEN)
	$(CC) $(CFLAGS) -D_GNU_SOURCE -Ibuild/gen $(WARN) -std=c11 -o $@ tests/deco_client.c $(filter %.c,$(CLIENT_GEN)) -lwayland-client
# (GitHub #427) tests/dock_click_scene's Linux window
test: build/deco-client
# A dialog over another process's window: xdg-foreign-v2 and xdg-dialog-v1
# (tests/dialog_client.c; run inside a session: WAYLAND_DISPLAY=wayland-0 build/dialog-client)
build/dialog-client: tests/dialog_client.c $(CLIENT_GEN)
	$(CC) $(CFLAGS) -D_GNU_SOURCE -Ibuild/gen $(WARN) -std=c11 -o $@ tests/dialog_client.c $(filter %.c,$(CLIENT_GEN)) -lwayland-client
# A popup opened again on the same wl_surface, as GTK 4's popovers (GitHub #159): every opening gets its configure
# (tests/popup_client.c; inside a session: WAYLAND_DISPLAY=wayland-0 build/popup-client; tests/run_suites.sh runs it
# against a headless lord-server)
# Apps mode's guest side (tests/guestwin_client.c): lord-server's window endpoint and lordos-guest's relay, run by
# tests/guestwin_headless.sh against a headless lord-server
build/guestwin-client: tests/guestwin_client.c src/vm/vmagent.c src/vm/vmagent.h
	$(CC) $(CFLAGS) $(WARN) -std=gnu11 -o $@ tests/guestwin_client.c src/vm/vmagent.c
# Frames, titles and damage (tests/wlperf_client.c, docs/WAYLAND.md "Frames, titles and damage"): run by
# tests/wlperf_headless.sh against a headless lord-server
build/wlperf-client: tests/wlperf_client.c $(CLIENT_GEN)
	$(CC) $(CFLAGS) -D_GNU_SOURCE -Ibuild/gen $(WARN) -std=c11 -o $@ tests/wlperf_client.c $(filter %.c,$(CLIENT_GEN)) -lwayland-client
test: build/color-client
# color-management-v1 and color-representation-v1 (tests/color_client.c, docs/WAYLAND.md "Colour management"): run
# by tests/color_headless.sh against a headless lord-server
COLOR_PROTO := staging/color-management/color-management-v1 staging/color-representation/color-representation-v1
$(foreach p,$(COLOR_PROTO),$(eval $(call wl_client_proto,$(p))))
COLOR_GEN := $(foreach p,$(COLOR_PROTO),build/gen/client/$(notdir $(p))-client-protocol.h build/gen/client/$(notdir $(p))-protocol.c)
build/color-client: tests/color_client.c $(CLIENT_GEN) $(COLOR_GEN)
	$(CC) $(CFLAGS) -D_GNU_SOURCE -Ibuild/gen $(WARN) -std=c11 -o $@ tests/color_client.c $(filter %.c,$(CLIENT_GEN) $(COLOR_GEN)) -lwayland-client
# Explicit sync (linux-drm-syncobj-v1, src/wl/syncobj.h, docs/SYNCOBJ-PLAN.md): tests/syncobj_client.c, run by
# tests/syncobj_headless.sh against a headless lord-server; the pure part in tests/syncobj_test.c
build/syncobj-client: tests/syncobj_client.c $(CLIENT_GEN)
	$(CC) $(CFLAGS) -D_GNU_SOURCE -Ibuild/gen $(WARN) -std=c11 -o $@ tests/syncobj_client.c $(filter %.c,$(CLIENT_GEN)) -lwayland-client
test: build/syncobj-test
build/syncobj-test: tests/syncobj_test.c src/wl/syncobj.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -Isrc -o $@ tests/syncobj_test.c
	./$@ || { rm -f $@; exit 1; }
# the kernel side on this machine's render node (run by tests/run_suites.sh; exit 77 without timeline syncobjs)
build/syncobj-kernel-test: tests/syncobj_kernel_test.c src/wl/syncobj.c src/wl/syncobj.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -Isrc -o $@ tests/syncobj_kernel_test.c src/wl/syncobj.c
# The shell extras (tests/shellx_client.c, src/wl/wlshell.h): run by tests/shellx_headless.sh against a headless lord-server;
# their pure parts (the bell's limit, blur regions, the session store and its file) in tests/shellx_units_test.c
test: build/shellx-client build/shellx-units-test
build/shellx-units-test: tests/shellx_units_test.c src/wl/xsstore.c src/wl/xsstore.h src/wl/bgregion.h src/wl/bellgate.h src/wl/wlregion.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/shellx_units_test.c src/wl/xsstore.c
	./$@ || { rm -f $@; exit 1; }
SHELLX_PROTO := staging/xdg-toplevel-drag/xdg-toplevel-drag-v1 staging/xdg-toplevel-tag/xdg-toplevel-tag-v1 staging/xdg-system-bell/xdg-system-bell-v1
$(foreach p,$(SHELLX_PROTO),$(eval $(call wl_client_proto,$(p))))
SHELLX_GEN := $(foreach p,$(notdir $(SHELLX_PROTO)) $(WL_LOCAL),build/gen/client/$(p)-client-protocol.h build/gen/client/$(p)-protocol.c)
build/shellx-client: tests/shellx_client.c $(CLIENT_GEN) $(SHELLX_GEN)
	$(CC) $(CFLAGS) -D_GNU_SOURCE -Ibuild/gen $(WARN) -std=c11 -o $@ tests/shellx_client.c $(filter build/gen/client/xdg-shell-protocol.c,$(CLIENT_GEN)) $(filter %.c,$(SHELLX_GEN)) -lwayland-client
build/popup-client: tests/popup_client.c $(CLIENT_GEN)
	$(CC) $(CFLAGS) -D_GNU_SOURCE -Ibuild/gen $(WARN) -std=c11 -o $@ tests/popup_client.c $(filter %.c,$(CLIENT_GEN)) -lwayland-client
# The keyboard back at once after a window closes, a menu opened then kept, a late read of an older copy dropped
# (tests/focusback_client.c, docs/TOOLKIT-AUDIT.md; tests/run_suites.sh runs it against a headless lord-server)
build/focusback-client: tests/focusback_client.c $(CLIENT_GEN)
	$(CC) $(CFLAGS) -D_GNU_SOURCE -Ibuild/gen $(WARN) -std=c11 -o $@ tests/focusback_client.c $(filter %.c,$(CLIENT_GEN)) -lwayland-client
# ❖ + drag anywhere in a Linux window (GitHub #219): a Wayland app and an X11 app (Xwayland) against build/lord-server-test's
# test hooks (tests/moddrag_headless.sh, run by tests/run_suites.sh); the X client only where libxcb's headers are
build/moddrag-client: tests/moddrag_client.c $(CLIENT_GEN)
	$(CC) $(CFLAGS) -D_GNU_SOURCE -Ibuild/gen $(WARN) -std=c11 -o $@ tests/moddrag_client.c $(filter %.c,$(CLIENT_GEN)) -lwayland-client
build/moddrag-x11: tests/moddrag_x11.c
	$(CC) $(CFLAGS) -D_GNU_SOURCE $(WARN) -std=c11 -o $@ tests/moddrag_x11.c -lxcb
# a fullscreen window drawn in a desync subsurface, as Firefox (GitHub #232; tests/fsub_headless.sh)
build/fsub-client: tests/fsub_client.c $(CLIENT_GEN)
	$(CC) $(CFLAGS) -D_GNU_SOURCE -Ibuild/gen $(WARN) -std=c11 -o $@ tests/fsub_client.c $(filter %.c,$(CLIENT_GEN)) -lwayland-client
test: build/fsub-client
# a GPU app's buffers (GBM, ABGR8888, the driver's layout) on the CPU path, read back on a render node (GitHub #398;
# tests/gpudmabuf_headless.sh)
ifeq ($(GPU),1)
build/gpudmabuf-client: tests/gpudmabuf_client.c $(CLIENT_GEN)
	$(CC) $(CFLAGS) -D_GNU_SOURCE -Ibuild/gen $(WARN) -std=c11 -o $@ tests/gpudmabuf_client.c $(filter %.c,$(CLIENT_GEN)) -lwayland-client $(shell pkg-config --libs gbm)
test: build/gpudmabuf-client
endif
# an X11 app's menus (override-redirect and POPUP_MENU windows) shown, clicked and hidden (GitHub #209; tests/xpopup_headless.sh)
build/xpopup-x11: tests/xpopup_x11.c
	$(CC) $(CFLAGS) -D_GNU_SOURCE $(WARN) -std=c11 -o $@ tests/xpopup_x11.c -lxcb
# full screen on one display, the keyboard on another (0.8.10; tests/fskbd_headless.sh, run by tests/run_suites.sh)
build/fskbd-client: tests/fskbd_client.c $(CLIENT_GEN)
	$(CC) $(CFLAGS) -D_GNU_SOURCE -Ibuild/gen $(WARN) -std=c11 -o $@ tests/fskbd_client.c $(filter %.c,$(CLIENT_GEN)) -lwayland-client
# an arrow held down in a Linux window, as a browser lives it (#484; tests/keyhold_headless.sh, run by tests/run_suites.sh)
build/keyhold-client: tests/keyhold_client.c $(CLIENT_GEN)
	$(CC) $(CFLAGS) -D_GNU_SOURCE -Ibuild/gen $(WARN) -std=c11 -o $@ tests/keyhold_client.c $(filter %.c,$(CLIENT_GEN)) -lwayland-client
build/fskbd-x11: tests/fskbd_x11.c
	$(CC) $(CFLAGS) -D_GNU_SOURCE $(WARN) -std=c11 -o $@ tests/fskbd_x11.c -lxcb
# a large transparent window with a small input region over another: clicks outside the region reach the window under it
# (the UI's hit test follows input regions: src/ui/paint.c hit(), src/wl/wl.c node_surface_takes; tests/hitregion_headless.sh)
build/hitregion-client: tests/hitregion_client.c $(CLIENT_GEN)
	$(CC) $(CFLAGS) -D_GNU_SOURCE -Ibuild/gen $(WARN) -std=c11 -o $@ tests/hitregion_client.c $(filter %.c,$(CLIENT_GEN)) -lwayland-client
test: build/fskbd-client build/keyhold-client build/hitregion-client
# the emoji panel over an isolated LordOS app takes the keys, and the app gets none of them (E-1; tests/emojikbd_headless.sh)
build/emojikbd-client: tests/emojikbd_client.c $(CLIENT_GEN)
	$(CC) $(CFLAGS) -D_GNU_SOURCE -Ibuild/gen $(WARN) -std=c11 -o $@ tests/emojikbd_client.c $(filter %.c,$(CLIENT_GEN)) -lwayland-client
test: build/emojikbd-client
# a busy client across a lord-server that is stopped for 2 s: libwayland's buffer for one client (WL_CLIENT_BUFFER_MAX in
# src/wl/wl.c; tests/wlstall_headless.sh stops and continues only the headless lord-server it starts)
build/wlstall-client: tests/wlstall_client.c $(CLIENT_GEN)
	$(CC) $(CFLAGS) -D_GNU_SOURCE -Ibuild/gen $(WARN) -std=c11 -o $@ tests/wlstall_client.c build/gen/client/xdg-shell-protocol.c -lwayland-client
test: build/wlstall-client
# Android's composer across a desktop style switch: a client whose events wait is not read until it reads them (QA N-9;
# src/wl/wlfds.h "back-pressure", tests/wlburst_headless.sh with its own headless build/lord-server-test)
build/wlburst-client: tests/wlburst_client.c $(CLIENT_GEN)
	$(CC) $(CFLAGS) -D_GNU_SOURCE -Ibuild/gen $(WARN) -std=c11 -o $@ tests/wlburst_client.c build/gen/client/xdg-shell-protocol.c build/gen/client/presentation-time-protocol.c -lwayland-client
test: build/wlburst-client
# a client that tries to take lord-server's open files (src/wl/wlfds.h; tests/wlfds_headless.sh, a headless lord-server
# of its own with a low limit of open files)
build/wlfds-client: tests/wlfds_client.c tests/inflight.h $(CLIENT_GEN) build/gen/client/linux-dmabuf-v1-client-protocol.h build/gen/client/linux-dmabuf-v1-protocol.c
	$(CC) $(CFLAGS) -D_GNU_SOURCE -Ibuild/gen $(WARN) -std=c11 -o $@ tests/wlfds_client.c build/gen/client/xdg-shell-protocol.c build/gen/client/linux-dmabuf-v1-protocol.c -lwayland-client
test: build/wlfds-client
# a client's dmabuf planes counted until lord-server frees the buffer, in process (src/wl/wlfds.c; ASan + UBSan)
build/wlfds-test: tests/wlfds_test.c src/wl/wlfds.c src/wl/wlfds.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -D_GNU_SOURCE -fsanitize=address,undefined -fno-sanitize-recover=all -o $@ tests/wlfds_test.c src/wl/wlfds.c -lwayland-server -lpthread
	./$@ || { rm -f $@; exit 1; }
test: build/wlfds-test
# the share of each client in the selection reads and clipboard writes that wait (src/wl/fifoshare.h)
build/fifoshare-test: tests/fifoshare_test.c src/wl/fifoshare.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=all -o $@ tests/fifoshare_test.c
	./$@ || { rm -f $@; exit 1; }
test: build/fifoshare-test
test: build/moddrag-client build/lord-server-test
ifneq ($(wildcard /usr/include/xcb/xcb.h),)
test: build/moddrag-x11 build/xpopup-x11 build/fskbd-x11
endif
# An app that runs once, as a browser (tests/handoff_headless.sh, run by tests/run_suites.sh): a later launch hands over to
# the copy running, which brings its window forward with a token of its own (xdgact.h xact_take_launch)
build/handoff-client: tests/handoff_client.c tests/inflight.h $(CLIENT_GEN) build/gen/client/xdg-activation-v1-client-protocol.h build/gen/client/xdg-activation-v1-protocol.c
	$(CC) $(CFLAGS) -D_GNU_SOURCE -Ibuild/gen $(WARN) -std=c11 -o $@ tests/handoff_client.c $(filter build/gen/client/xdg-shell-protocol.c,$(CLIENT_GEN)) build/gen/client/xdg-activation-v1-protocol.c -lwayland-client
test: build/handoff-client
# Android's composer as LordOS sees it (tests/droidact_headless.sh, run by tests/run_suites.sh): windows that ask to be raised
# when they get the keyboard or are configured again across a theme switch (QA Round 10 TS-1), and the first clicks on a
# window that just opened (CI-1)
build/droidact-client: tests/droidact_client.c $(CLIENT_GEN) build/gen/client/xdg-activation-v1-client-protocol.h build/gen/client/xdg-activation-v1-protocol.c
	$(CC) $(CFLAGS) -D_GNU_SOURCE -Ibuild/gen $(WARN) -std=c11 -o $@ tests/droidact_client.c $(filter %.c,$(CLIENT_GEN)) build/gen/client/xdg-activation-v1-protocol.c -lwayland-client
test: build/droidact-client
# Subsurface order and viewport crop/scale shown in pixels, for tools/wl-proof.mjs's screenshots (docs/wayland-proofs/)
build/wlproof-client: tests/wlproof_client.c $(CLIENT_GEN)
	$(CC) $(CFLAGS) -D_GNU_SOURCE -Ibuild/gen $(WARN) -std=c11 -o $@ tests/wlproof_client.c $(filter %.c,$(CLIENT_GEN)) -lwayland-client
# Surfaces made children of themselves or of their own descendants (subsurfaces, popups) are refused with the
# protocol's error and lord-server goes on (tests/cycle_client.c; tests/run_suites.sh runs it against a headless
# lord-server: tests/popup_headless.sh cycle-client)
test: build/cycle-client build/wlfuzz-client
# Hostile clients: random misuse of what is a protocol error, a witness window beside them (tests/wlfuzz_client.c;
# tests/run_suites.sh runs it against a headless lord-server: tests/popup_headless.sh wlfuzz-client)
# (xdg-activation's client code is mk/web.mk's WEB_PROTO)
build/wlfuzz-client: tests/wlfuzz_client.c $(CLIENT_GEN) build/gen/client/xdg-activation-v1-client-protocol.h build/gen/client/xdg-activation-v1-protocol.c
	$(CC) $(CFLAGS) -D_GNU_SOURCE -Ibuild/gen $(WARN) -std=c11 -o $@ tests/wlfuzz_client.c $(filter %.c,$(CLIENT_GEN)) build/gen/client/xdg-activation-v1-protocol.c -lwayland-client
build/cycle-client: tests/cycle_client.c $(CLIENT_GEN)
	$(CC) $(CFLAGS) -D_GNU_SOURCE -Ibuild/gen $(WARN) -std=c11 -o $@ tests/cycle_client.c $(filter %.c,$(CLIENT_GEN)) -lwayland-client
# Drag and drop: start_drag's serial, offers, actions, drop and finish, a source or icon destroyed mid-drag
# (tests/dnd_client.c; run inside a session: WAYLAND_DISPLAY=wayland-0 build/dnd-client, then press twice in its window)
build/dnd-client: tests/dnd_client.c $(CLIENT_GEN)
	$(CC) $(CFLAGS) -D_GNU_SOURCE -Ibuild/gen $(WARN) -std=c11 -o $@ tests/dnd_client.c $(filter %.c,$(CLIENT_GEN)) -lwayland-client
# Two wl_seat bindings in one client, as Firefox has: each wl_pointer and wl_keyboard gets every event once, a pointer made
# while over the window gets its enter (tests/seat2_client.c; run inside a session, then click twice and type a letter)
build/seat2-client: tests/seat2_client.c $(CLIENT_GEN)
	$(CC) $(CFLAGS) -D_GNU_SOURCE -Ibuild/gen $(WARN) -std=c11 -o $@ tests/seat2_client.c $(filter %.c,$(CLIENT_GEN)) -lwayland-client
# Files on the clipboard: an app's text/uri-list and gnome-copied-files, checked and offered back
# (tests/clipfiles_client.c; run inside a session: WAYLAND_DISPLAY=wayland-0 build/clipfiles-client)
build/clipfiles-client: tests/clipfiles_client.c $(CLIENT_GEN)
	$(CC) $(CFLAGS) -D_GNU_SOURCE -Ibuild/gen $(WARN) -std=c11 -o $@ tests/clipfiles_client.c $(filter %.c,$(CLIENT_GEN)) -lwayland-client
# LordOS's input method inside a Linux app: zwp_text_input_v3 enable, preedit, commit and done serials
# (tests/textinput_client.c; run inside a session: WAYLAND_DISPLAY=wayland-0 build/textinput-client)
build/textinput-client: tests/textinput_client.c src/wl/tiutf8.c src/wl/tiutf8.h $(CLIENT_GEN)
	$(CC) $(CFLAGS) -D_GNU_SOURCE -Ibuild/gen $(WARN) -std=c11 -o $@ tests/textinput_client.c src/wl/tiutf8.c $(filter %.c,$(CLIENT_GEN)) -lwayland-client

# Clipboard and primary-selection offers bound to their selection (tests/xwayland/clip_offers.sh, docs/WAYLAND.md)
build/clip-offers: tests/clip_offers.c $(CLIENT_GEN)
	$(CC) $(CFLAGS) -D_GNU_SOURCE -Ibuild/gen $(WARN) -std=c11 -o $@ tests/clip_offers.c $(filter %.c,$(CLIENT_GEN)) -lwayland-client
# The primary selection: set_selection needs a serial of the app's own, the offer gives the text, a replaced source
# is cancelled (tests/primary_client.c; run inside a session: WAYLAND_DISPLAY=wayland-0 build/primary-client)
build/primary-client: tests/primary_client.c $(CLIENT_GEN)
	$(CC) $(CFLAGS) -D_GNU_SOURCE -Ibuild/gen $(WARN) -std=c11 -o $@ tests/primary_client.c $(filter %.c,$(CLIENT_GEN)) -lwayland-client
# Keyboard shortcuts inhibitors: one per surface (a second is a protocol error), one on a destroyed surface's
# successor, active once allowed (tests/kbinhibit_client.c; run inside a session: WAYLAND_DISPLAY=wayland-0 build/kbinhibit-client)
build/kbinhibit-client: tests/kbinhibit_client.c $(CLIENT_GEN)
	$(CC) $(CFLAGS) -D_GNU_SOURCE -Ibuild/gen $(WARN) -std=c11 -o $@ tests/kbinhibit_client.c $(filter %.c,$(CLIENT_GEN)) -lwayland-client
# off/on-monitor cycles against one session (tests/gpu_cycle.sh, docs/GPU.md); a test tool, never installed
build/seat-cycle: tests/seat_cycle.c
	@mkdir -p build
	$(CC) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/seat_cycle.c
# a lock as lord-sessiond takes it, and the login screen shown after it (tests/lock_e2e.sh, issue #36); never installed
build/lock-seat: tests/lock_seat.c
	@mkdir -p build
	$(CC) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/lock_seat.c

# the second EGL reader (src/gpu/dmaread.c): an Intel Y-tiled and a linear dmabuf made on the Intel render node,
# read back on it while another context is current; "skipped: needs an Intel render node" without one
ifeq ($(GPU),1)
test: build/dmaread-test
build/dmaread-test: tests/dmaread_test.c src/gpu/dmaread.c src/gpu/dmaread.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/dmaread_test.c src/gpu/dmaread.c $(shell pkg-config --libs gbm egl glesv2)
	./$@ || { rm -f $@; exit 1; }
endif
# which rows each linear copy of a vGPU's picture lacks (src/gpu/gband.h, ui/js_vm.c gout): a model of both copies
# over random bands, attaches, re-imports and dmabuf changes; no GPU needed
test: build/gband-test
build/gband-test: tests/gband_test.c src/gpu/gband.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -fsanitize=address,undefined -fno-sanitize-recover=undefined $(WARN) -std=c11 -o $@ tests/gband_test.c
	./$@ || { rm -f $@; exit 1; }
# what slows the GPU under CPU load (tests/gpu_contention.c, docs/GPU.md): a test tool, never installed
GC_PKGS := gbm egl glesv2
build/gpu-contention: tests/gpu_contention.c src/gpu/gcontend.c src/gpu/gcontend.h
	@mkdir -p build
	$(CC) $(CFLAGS) $(WARN) -std=gnu11 -D_GNU_SOURCE $(shell pkg-config --cflags $(GC_PKGS)) -Isrc -o $@ tests/gpu_contention.c src/gpu/gcontend.c $(shell pkg-config --libs $(GC_PKGS)) -lpthread

# the player's way out of a failing hardware decoder (src/media/helper/lm_hwfall.h)
test: build/hwfall-test
build/hwfall-test: tests/hwfall_test.c src/media/helper/lm_hwfall.h
	$(CC) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/hwfall_test.c
	./$@ || { rm -f $@; exit 1; }
# how much decoded audio the player has queued, counted exactly (src/media/helper/lm_aqlevel.h)
test: build/aqlevel-test
build/aqlevel-test: tests/aqlevel_test.c src/media/helper/lm_aqlevel.h
	$(CC) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/aqlevel_test.c
	./$@ || { rm -f $@; exit 1; }

MEDIA_PKGS := libavcodec libavformat libavutil libswscale libswresample
MEDIA_VA := $(shell pkg-config --exists libva libva-drm 2>/dev/null && echo 1 || echo 0)
ifeq ($(MEDIA_VA),1)
MEDIA_PKGS += libva libva-drm
MEDIA_CPPFLAGS := -DLM_VAAPI
endif
# SVG icons (helper/lm_svg.c): nanosvg, vendored unmodified; only lord-media compiles it (docs/ARCHITECTURE.md)
MEDIA_CPPFLAGS += -isystem ../third_party/nanosvg
LM_SRC := $(wildcard src/media/helper/*.c) src/media/proto.c src/sec/sandbox.c src/sec/cgroup.c
# the camera for Android apps (helper/lm_droidcam.c, docs/ANDROID-CAMERA.md): lord-media only
LM_DROIDCAM_SRC := src/media/droidcamhub.c src/media/studio/stout.c
build/lord-media: $(LM_SRC) $(LM_DROIDCAM_SRC) src/media/droidcamhub.h src/media/studio/stout.h $(wildcard src/media/helper/*.h) src/media/proto.h src/media/aring.h src/sec/sandbox.h src/sec/cgroup.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(MEDIA_CPPFLAGS) -DLM_DROIDCAM $(shell pkg-config --cflags $(MEDIA_PKGS)) $(CFLAGS) $(WARN) -std=c11 -o $@ $(LM_SRC) $(LM_DROIDCAM_SRC) \
	    $(shell pkg-config --libs $(MEDIA_PKGS)) -lpthread -lm
	chmod g-w $@
# lord-stream (0.8.8.10; cameras and IPTV, docs/MEDIA.md "Network streams"): lord-media's player built with LM_NET, the
# only helper with internet sockets (sandbox network=1, firewall scope lordos-net-streams). Network players and M3U
# lists only; lord-media itself keeps no network at all.
LS_SRC := $(LM_SRC) src/media/stream/ls_m3u.c src/media/streamurl.c
build/lord-stream: $(LS_SRC) $(wildcard src/media/helper/*.h) src/media/proto.h src/media/aring.h src/media/streamurl.h src/sec/sandbox.h src/sec/cgroup.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(MEDIA_CPPFLAGS) -DLM_NET $(shell pkg-config --cflags $(MEDIA_PKGS)) $(CFLAGS) $(WARN) -std=c11 -o $@ $(LS_SRC) \
	    $(shell pkg-config --libs $(MEDIA_PKGS)) -lpthread -lm
	chmod g-w $@
# lord-stream end to end against a test server (a tool, never installed): build/lordstream-e2e build/lord-stream play URL
build/lordstream-e2e: tests/lordstream_e2e.c src/media/proto.c src/media/proto.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/lordstream_e2e.c src/media/proto.c
# the addresses lord-stream may open and the M3U lists it reads (src/media/streamurl.c)
test: build/streamurl-test
build/streamurl-test: tests/streamurl_test.c src/media/streamurl.c src/media/streamurl.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/streamurl_test.c src/media/streamurl.c
	./$@ || { rm -f $@; exit 1; }
# lord-media with a decoder that fails after 30 frames (HWFALL=2: frames that can't be read back), to run the way
# out of it where there is no hardware (LM_HWFALL_TEST, docs/MEDIA.md); a test tool, never installed
HWFALL ?= 1
build/lord-media-hwfall: $(LM_SRC) $(wildcard src/media/helper/*.h) src/media/proto.h src/media/aring.h src/sec/sandbox.h src/sec/cgroup.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(MEDIA_CPPFLAGS) -DLM_HWFALL_TEST=$(HWFALL) $(shell pkg-config --cflags $(MEDIA_PKGS)) $(CFLAGS) $(WARN) -std=c11 -o $@ $(LM_SRC) \
	    $(shell pkg-config --libs $(MEDIA_PKGS)) -lpthread -lm
	chmod g-w $@
# the remote desktop's check of a hardware encoder's first H.264 keyframe (src/media/helper/lm_encheck.h, #94);
# in test-full when FFmpeg's -dev packages are there; ENCHECK_VAAPI=/dev/dri/renderD128 also checks that card
ifeq ($(MEDIA),1)
test-full: build/encheck-test build/lmstream-test build/lord-media-encfail
endif
build/encheck-test: tests/encheck_test.c src/media/helper/lm_encheck.c src/media/helper/lm_encheck.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(MEDIA_CPPFLAGS) $(shell pkg-config --cflags $(MEDIA_PKGS)) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/encheck_test.c src/media/helper/lm_encheck.c \
	    $(shell pkg-config --libs $(MEDIA_PKGS))
	./$@ || { rm -f $@; exit 1; }
# the live encoder end to end: build/lmstream-test build/lord-media [/dev/dri/renderD128]; with
# build/lord-media-encfail (every VA-API keyframe fails the check) the stream must still start, from libx264
build/lmstream-test: tests/lmstream_test.c src/media/proto.c src/media/proto.h src/media/helper/lm_encheck.c src/media/helper/lm_encheck.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(shell pkg-config --cflags $(MEDIA_PKGS)) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/lmstream_test.c src/media/proto.c \
	    src/media/helper/lm_encheck.c $(shell pkg-config --libs $(MEDIA_PKGS))
build/lord-media-encfail: $(LM_SRC) $(wildcard src/media/helper/*.h) src/media/proto.h src/media/aring.h src/sec/sandbox.h src/sec/cgroup.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(MEDIA_CPPFLAGS) -DLM_ENCHECK_FAIL_TEST $(shell pkg-config --cflags $(MEDIA_PKGS)) $(CFLAGS) $(WARN) -std=c11 -o $@ $(LM_SRC) \
	    $(shell pkg-config --libs $(MEDIA_PKGS)) -lpthread -lm
	chmod g-w $@
# the image editor's pixel operations (crop, resize, turns, redaction; src/media/imgops.c)
build/imgops-test: tests/imgops_test.c src/media/imgops.c src/media/imgops.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/imgops_test.c src/media/imgops.c -lm
# SVG icons' limits around nanosvg (src/media/helper/lm_svg.c) without FFmpeg: valid, symbolic, malformed, huge numbers,
# deep nesting (also hidden from a separate scan in quotes or comments), too large; build/media-test svg runs the same
# files through lord-media in test-full
test: build/svgrast-test
build/svgrast-test: tests/svgrast_test.c src/media/helper/lm_svg.c src/media/helper/lm_svg.h ../third_party/nanosvg/nanosvg.h ../third_party/nanosvg/nanosvgrast.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) -isystem ../third_party/nanosvg $(CFLAGS) $(WARN) -std=c11 -o $@ tests/svgrast_test.c src/media/helper/lm_svg.c -lm
	./$@ || { rm -f $@; exit 1; }
MEDIA_TEST_SRC := tests/media_test.c src/media/proto.c src/media/maudio.c src/sec/capgate.c src/media/mpulse.c src/sound/pulse.c
build/media-test: $(MEDIA_TEST_SRC) src/media/proto.h src/media/aring.h src/media/media_int.h src/media/mpulse.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ $(MEDIA_TEST_SRC) -lm

build/vt-dump: tests/vt_dump.c build/obj/term/vt.o build/obj/ui/stb.o
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ $^ $(LDLIBS)

# a Machines guest's terminal stream (term_create_fd) never acts on this computer: no clipboard (OSC 52), tmux control
# mode, links or host-side events (docs/VIRTUALIZATION.md 6.18)
TERM_GUEST_OBJ := build/obj/term/term.o build/obj/term/vt.o build/obj/ui/stb.o build/obj/term/hold.o build/obj/term/pastefilter.o \
	build/obj/term/pty.o build/obj/term/tcapture.o build/obj/term/tsecret.o build/obj/term/termfill.o
build/term-guest-test: tests/term_guest_test.c tests/term_guest_stubs.c src/sec/json.c $(TERM_GUEST_OBJ)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=gnu11 -o $@ tests/term_guest_test.c tests/term_guest_stubs.c src/sec/json.c $(TERM_GUEST_OBJ) $(LDLIBS) -lm
	./$@ || { rm -f $@; exit 1; }

build/term-secret-test: tests/term_secret_test.c src/term/tsecret.c src/term/tcapture.c build/obj/term/vt.o build/obj/ui/stb.o
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/term_secret_test.c src/term/tsecret.c src/term/tcapture.c build/obj/term/vt.o build/obj/ui/stb.o $(LDLIBS)
	./$@ || { rm -f $@; exit 1; }

# what Claude Code needs to draw where it is: the parser cut anywhere, the grid at every scale, the pty's size,
# one lord-server per held session (tests/term_resize_test.c)
test: build/term-resize-test
build/term-resize-test: tests/term_resize_test.c src/term/hold.c src/term/pty.c src/term/term.h build/obj/term/vt.o build/obj/ui/stb.o build/gen/lord_version.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/term_resize_test.c src/term/hold.c src/term/pty.c build/obj/term/vt.o build/obj/ui/stb.o $(LDLIBS)
	./$@ || { rm -f $@; exit 1; }

build/term-capture-test: tests/term_capture_test.c src/term/tcapture.c src/term/tcapture.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/term_capture_test.c src/term/tcapture.c
	./$@ || { rm -f $@; exit 1; }

# the pointer's size at each display scale, the size setting and shake to find it (src/cursor.c)
test: build/cursor-test
build/cursor-test: tests/cursor_test.c src/cursor.c src/cursor.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) -O1 -g $(WARN) -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer \
	    -o $@ tests/cursor_test.c src/cursor.c -lm
	./$@ || { rm -f $@; exit 1; }

# the pointer lock of LordOS's own windows (src/pointerlock.c; Machines' "Capture mouse"). Wayland clients' is src/wl/ptrlock.h
test: build/pointerlock-test
build/pointerlock-test: tests/pointerlock_test.c src/pointerlock.c src/pointerlock.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) -O1 -g $(WARN) -std=c11 -D_GNU_SOURCE -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer \
	    -o $@ tests/pointerlock_test.c src/pointerlock.c -lm
	./$@ || { rm -f $@; exit 1; }

build/shake-test: tests/shake_test.c src/shake.c src/shake.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/shake_test.c src/shake.c -lm
	./$@ || { rm -f $@; exit 1; }

build/vt-ring-test: tests/vt_ring_test.c build/obj/term/vt.o build/obj/ui/stb.o
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ $^ $(LDLIBS)
	./$@ || { rm -f $@; exit 1; }

build/vt-keys-test: tests/vt_keys_test.c build/obj/term/vt.o build/obj/ui/stb.o
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ $^ $(LDLIBS)
	./$@ || { rm -f $@; exit 1; }

build/gen/%-protocol.h: $(WLPROTO)/stable/xdg-shell/%.xml
	@mkdir -p build/gen
	wayland-scanner server-header $< $@
build/gen/%-protocol.c: $(WLPROTO)/stable/xdg-shell/%.xml
	@mkdir -p build/gen
	wayland-scanner private-code $< $@
build/gen/xdg-decoration-unstable-v1-protocol.h: $(WLPROTO)/unstable/xdg-decoration/xdg-decoration-unstable-v1.xml
	@mkdir -p build/gen
	wayland-scanner server-header $< $@
build/gen/xdg-decoration-unstable-v1-protocol.c: $(WLPROTO)/unstable/xdg-decoration/xdg-decoration-unstable-v1.xml
	@mkdir -p build/gen
	wayland-scanner private-code $< $@
define wl_proto
build/gen/$(notdir $(1))-protocol.h: $(WLPROTO)/$(1).xml
	@mkdir -p build/gen
	wayland-scanner server-header $$< $$@
build/gen/$(notdir $(1))-protocol.c: $(WLPROTO)/$(1).xml
	@mkdir -p build/gen
	wayland-scanner private-code $$< $$@
endef
$(foreach p,$(WL_MORE),$(eval $(call wl_proto,$(p))))
define wl_local_proto
build/gen/$(1)-protocol.h: protocols/$(1).xml
	@mkdir -p build/gen
	wayland-scanner server-header $$< $$@
build/gen/$(1)-protocol.c: protocols/$(1).xml
	@mkdir -p build/gen
	wayland-scanner private-code $$< $$@
build/gen/client/$(1)-client-protocol.h: protocols/$(1).xml
	@mkdir -p build/gen/client
	wayland-scanner client-header $$< $$@
build/gen/client/$(1)-protocol.c: protocols/$(1).xml
	@mkdir -p build/gen/client
	wayland-scanner private-code $$< $$@
endef
$(foreach p,$(WL_LOCAL),$(eval $(call wl_local_proto,$(p))))

build/gen/%.o: build/gen/%.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -w -c -o $@ $<

build/lord-server: $(OBJ) build/obj/ui/stb.o $(QJS_OBJ) $(WL_OBJ)
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)
	@printf '%s\n' $^ > build/lord-server.objs
	chmod g-w $@

# The conformance tool's server (tools/wl-conformance.mjs, tools/wl-proof.mjs; docs/WAYLAND.md "Conformance"): the same
# objects as lord-server, but main.c, ui/js.c, wl/wl.c, wl/drmlease.c and llm/engine.c built again with -DLORD_TEST_HOOKS, plus testhooks.c
# (src/testhooks.h: --test-hooks, a socket for a synthetic pointer, a fake tablet, a fake VR headset and an Xwayland-like
# connection). A test tool only: never installed (tools/iso/mkdeb.sh packs build/lord-server, and refuses one that
# holds the hooks). The installed lord-server has no --test-hooks flag, no socket and none of that code.
# (llm/engine.c: the made-up model of tests/hands_e2e.py 19, LORD_TEST_AGENT_MODEL: only in this binary.)
TESTHOOK_SWAP := build/obj/main.o build/obj/ui/js.o build/obj/wl/wl.o build/obj/wl/drmlease.o build/obj/llm/engine.o
TESTHOOK_OBJ := build/obj-testhooks/main.o build/obj-testhooks/ui/js.o build/obj-testhooks/wl/wl.o build/obj-testhooks/wl/drmlease.o build/obj-testhooks/llm/engine.o build/obj-testhooks/testhooks.o
build/obj-testhooks/%.o: src/%.c $(HDR)
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) -DLORD_TEST_HOOKS $(CFLAGS) $(WARN) -std=c11 -c -o $@ $<
build/obj-testhooks/main.o: build/gen/lord_version.h
build/lord-server-test: build/lord-server $(TESTHOOK_OBJ)
	$(CC) $(LDFLAGS) -o $@ $(TESTHOOK_OBJ) $(filter-out $(TESTHOOK_SWAP),$(shell cat build/lord-server.objs)) $(LDLIBS)
all: build/lord-server-test

ifeq ($(GPU),1)
# An app's window lets nothing of what is behind it show between its frame and its content (GitHub #691): the real wl.c,
# ui/paint.c and gpu.c, composed offscreen on a render node (tests/run_suites.sh runs it on each one). wl.c and gpu.c are
# included by the test; the rest is lord-server's objects, with main.c's main() under another name.
build/obj-winhole/main.o: src/main.c build/gen/lord_version.h $(HDR)
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) -Dmain=lord_server_main $(CFLAGS) $(WARN) -std=c11 -c -o $@ $<
build/winhole-test: tests/winhole_test.c tests/winhole_gpu.c tests/winhole.h src/wl/wl.c src/gpu/gpu.c build/obj-winhole/main.o build/lord-server
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=gnu11 $(LDFLAGS) -Wl,--wrap=pthread_create -o $@ tests/winhole_test.c tests/winhole_gpu.c build/obj-winhole/main.o \
	    $(filter-out build/obj/main.o build/obj/wl/wl.o build/obj/gpu/gpu.o,$(shell cat build/lord-server.objs)) $(LDLIBS)
all: build/winhole-test
endif

SESSIOND_OBJ := build/obj/remote/sessiond.o build/obj/remote/sess.o build/obj/remote/monitor.o build/obj/remote/blackfb.o build/obj/remote/conn.o \
                build/obj/remote/enc.o build/obj/remote/pages.o build/obj/sec/cgroup.o build/obj/sec/memguard.o build/obj/remote/netsup.o build/obj/remote/cgsup.o \
                build/obj/remote/rsec.o build/obj/remote/ipnet.o build/obj/remote/lockout.o build/obj/remote/rtcwire.o build/obj/remote/rtc.o \
                build/obj/bench/boottest.o build/obj/lordlog.o build/obj/users/admingroups.o \
                build/obj/remote/greeterscale.o build/obj/outputs.o build/obj/sigwho.o build/obj/hw/resumewatch.o build/obj/disk/safe_end.o build/obj/remote/safesup.o build/obj/remote/adopt.o
# The remote desktop shows the screen only over WebRTC (docs/REMOTE.md, "Video (WebRTC)"): our own peer in
# the bridge, on Debian's libsrtp2 and usrsctp (and OpenSSL's DTLS). lord-sessiond can't be built without
# them (libsrtp2-dev, libusrsctp-dev).
ifeq ($(SESSIOND),1)
ifneq ($(shell pkg-config --exists libsrtp2 usrsctp 2>/dev/null && echo 1),1)
$(error lord-sessiond needs libsrtp2 and usrsctp for the remote desktop: apt-get install libsrtp2-dev libusrsctp-dev (or SESSIOND=0))
endif
SESSIOND_LIBS := $(shell pkg-config --libs libsrtp2 usrsctp)
build/obj/remote/rtc.o: CPPFLAGS += $(shell pkg-config --cflags libsrtp2 usrsctp)
endif
build/obj/remote/pages.o: src/remote/login.html src/remote/client.html
	@mkdir -p $(dir $@)
	$(LD) -r -b binary -z noexecstack -o $@ src/remote/login.html src/remote/client.html
# #242: the login screen's scale. lord-sessiond (root) parses the session's request with these: strict shapes, the
# scale only from out_scale_valid; the fuzz part throws random and mutated messages, files and environments at them.
test: build/greeterscale-test
build/greeterscale-test: tests/greeterscale_test.c src/remote/greeterscale.c src/remote/greeterscale.h src/outputs.c src/outputs.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -fsanitize=address,undefined -fno-sanitize-recover=undefined $(WARN) -std=c11 -o $@ tests/greeterscale_test.c src/remote/greeterscale.c src/outputs.c -lm
	./$@ || { rm -f $@; exit 1; }
# Root over SSH (advanced, src/remote/ssh_root.c): public key lines and fingerprints.
test: build/ssh-root-test
build/ssh-root-test: tests/ssh_root_test.c src/remote/ssh_root.c src/remote/ssh_root.h src/pkg/crypto.c
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/ssh_root_test.c src/remote/ssh_root.c src/pkg/crypto.c
	./$@ || { rm -f $@; exit 1; }
# the hand-off's black frame is cleared before it is shown: radeon's dumb buffers come from VRAM as they
# were (src/remote/blackfb.c, GitHub #94); ioctl and mmap are wrapped by a fake card
test: build/blackfb-test
build/blackfb-test: tests/blackfb_test.c src/remote/blackfb.c src/remote/blackfb.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/blackfb_test.c src/remote/blackfb.c -Wl,--wrap=ioctl -Wl,--wrap=mmap -Wl,--wrap=munmap
	./$@ || { rm -f $@; exit 1; }
build/lord-sessiond: $(SESSIOND_OBJ)
	$(CC) $(LDFLAGS) -o $@ $^ $(shell pkg-config --libs openssl) $(SESSIOND_LIBS) -lcrypt -lpthread -lm
	chmod g-w $@

# Version, channel and build of LordOS, shown in About and Settings → General (lord.version and
# lord.system.info()). Version and channel come from ../package.json ("version" and "lordos": {"channel"}),
# the only place to set them; the build is the date (SOURCE_DATE_EPOCH if set) and the git commit, or
# LORD_BUILD=... The header is rewritten only when its contents change.
LORD_VERSION := $(shell sed -n 's/.*"version": *"\([^"]*\)".*/\1/p' ../package.json 2>/dev/null | head -1 | tr -cd 'A-Za-z0-9.+~-')
LORD_CHANNEL := $(shell sed -n 's/.*"channel": *"\([^"]*\)".*/\1/p' ../package.json 2>/dev/null | head -1 | tr -cd 'a-z0-9-')
LORD_BUILD ?= $(shell d=$$(date -u -d "@$${SOURCE_DATE_EPOCH:-$$(date +%s)}" +%Y%m%d 2>/dev/null || date -u +%Y%m%d); \
                      c=$$(git -C .. rev-parse --short=8 HEAD 2>/dev/null); echo "$$d$${c:+.$$c}")
# lordos-fetch's "UI engine" line (About shows the same): React's version as package.json pins it, QuickJS's from its VERSION
LORD_REACT_VERSION := $(shell sed -n 's/.*"react": *"[^0-9]*\([^"]*\)".*/\1/p' ../package.json 2>/dev/null | head -1 | tr -cd 'A-Za-z0-9.+~-')
LORD_QJS_VERSION := $(shell head -1 ../third_party/quickjs/VERSION 2>/dev/null | tr -cd 'A-Za-z0-9.+~-')
build/gen/lord_version.h: FORCE
	@mkdir -p build/gen
	@printf '#define LORD_VERSION "%s"\n#define LORD_CHANNEL "%s"\n#define LORD_BUILD "%s"\n#define LORD_REACT_VERSION "%s"\n#define LORD_QJS_VERSION "%s"\n' \
	    '$(or $(LORD_VERSION),0.0.0)' '$(LORD_CHANNEL)' '$(shell printf %s '$(LORD_BUILD)' | tr -cd 'A-Za-z0-9.+~-')' \
	    '$(LORD_REACT_VERSION)' '$(LORD_QJS_VERSION)' > $@.new
	@if cmp -s $@.new $@; then rm -f $@.new; else mv $@.new $@; fi
build/obj/main.o build/obj/ui/js.o build/obj/ui/js_sys.o build/obj/ui/js_hw.o build/obj/term/pty.o build/obj/remote/sessiond.o: build/gen/lord_version.h
# Verified system code (src/sec/codesig.c, docs/SIGNING.md "Verified system code"). RELEASE=1: a
# release build, which only runs a manifest signed with the LordOS release key (no development mode).
# CODE_PUBKEY=<64 hex>: a TEST build that trusts a throwaway key instead of the release key (VM tests
# only; never for a release, and refused together with RELEASE=1).
RELEASE ?= 0
CODE_PUBKEY ?=
ifneq ($(and $(filter 1,$(RELEASE)),$(CODE_PUBKEY)),)
$(error CODE_PUBKEY is for test builds only, not with RELEASE=1)
endif
build/gen/codesig_build.h: FORCE
	@mkdir -p build/gen
	@{ [ '$(RELEASE)' = 1 ] && echo '#define LORD_CODE_RELEASE 1'; 	   k=$$(printf %s '$(CODE_PUBKEY)' | tr -cd '0-9a-f'); [ -n "$$k" ] && printf '#define LORD_CODE_PUBKEY_HEX "%s"\n' "$$k"; true; } > $@.new
	@if cmp -s $@.new $@; then rm -f $@.new; else mv $@.new $@; fi
build/obj/sec/codesig.o: build/gen/codesig_build.h
.PHONY: FORCE
FORCE:

# the action table is built from each module's list: a new action must reach admin.c
build/obj/admin.o: $(wildcard src/*/*_admin.h)

build/obj/%.o: src/%.c $(HDR)
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -c -o $@ $<

# The CPU path's pixel loops (blur, rounded rectangles, blending) vectorize at -O3: the backdrop blur
# 9.6 → 5.3 ms and rounded rectangles 1.45× faster on x86-64, same pixels (a later -O3 wins over -O2)
build/obj/canvas.o: CFLAGS += -O3

# Third-party code: compiled as is, without our warnings.
build/obj/ui/stb.o: src/ui/stb.c
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) -w -c -o $@ $<

build/qjs/%.o: $(QJS_DIR)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -D_GNU_SOURCE -DCONFIG_VERSION=\"$$(cat $(QJS_DIR)/VERSION)\" -fwrapv -ffp-contract=off -w -c -o $@ $<

clean:
	rm -rf build

# ---- documents (M9) ----
LD_SRC := src/doc/helper.c src/doc/h_pdf.c src/doc/h_arc.c src/doc/h_font.c src/doc/h_make.c src/doc/wire.c src/doc/arcpath.c \
          src/sec/json.c src/sec/sandbox.c src/sec/cgroup.c
LD_PKGS := poppler-glib libarchive cairo-pdf cairo-ft freetype2 fontconfig
build/obj/doc/h_stb.o: src/doc/h_stb.c
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) -w -c -o $@ $<
build/lord-doc: $(LD_SRC) build/obj/doc/h_stb.o $(wildcard src/doc/*.h) src/sec/sandbox.h src/sec/cgroup.h src/sec/json.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 $(shell pkg-config --cflags $(LD_PKGS)) -o $@ $(LD_SRC) build/obj/doc/h_stb.o $(shell pkg-config --libs $(LD_PKGS)) -lm
	chmod g-w $@
build/lord-claude-status: src/term/claudebridge.c src/sec/json.c src/sec/json.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ src/term/claudebridge.c src/sec/json.c
	chmod g-w $@
LO_SRC := src/doc/helper.c src/doc/h_ocr.c src/doc/wire.c src/sec/json.c src/sec/sandbox.c src/sec/cgroup.c
build/lord-ocr: $(LO_SRC) $(wildcard src/doc/*.h) src/sec/sandbox.h src/sec/cgroup.h src/sec/json.h
	$(CC) $(CPPFLAGS) -DLORD_HELPER_OCR $(CFLAGS) $(WARN) -std=c11 $(shell pkg-config --cflags tesseract) -o $@ $(LO_SRC) $(shell pkg-config --libs tesseract) -lm
	chmod g-w $@
# rules for extracting without leaving the folder (tests/arcpath_test.c)
build/arcpath-test: tests/arcpath_test.c src/doc/arcpath.c src/doc/arcpath.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/arcpath_test.c src/doc/arcpath.c
# IPP encoder/decoder, mDNS and page ranges (tests/ipp_test.c)
# (0.8.5) the components' network connectors (src/sec/netconn.c) and what they need, for the tests
NETCONN_SRC := src/sec/netconn.c src/sec/cgroup.c src/fw/rules.c src/fw/fwmap.c
# the connectors: requests, sockets, the real connector process and its fail-closed start
test: build/netconn-test
build/netconn-test: tests/netconn_test.c $(NETCONN_SRC) src/sec/json.c src/sec/netconn.h src/sec/cgroup.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/netconn_test.c $(NETCONN_SRC) src/sec/json.c -lpthread
	./$@ || { rm -f $@; exit 1; }
build/ipp-test: tests/ipp_test.c src/print/ipp.c src/print/mdns.c src/print/cups.c src/print/phttp.c src/doc/wire.c src/sec/json.c $(NETCONN_SRC) $(wildcard src/print/*.h)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/ipp_test.c src/print/ipp.c src/print/mdns.c src/print/cups.c src/print/phttp.c src/doc/wire.c src/sec/json.c $(NETCONN_SRC) -lpthread
# lord-doc end to end: malicious archives, PDF and the lockdown (needs build/lord-doc)
build/doc-test: tests/doc_test.c src/doc/wire.c src/sec/json.c $(wildcard src/doc/*.h)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/doc_test.c src/doc/wire.c src/sec/json.c

# Passwords and the system keyring (docs/PASSWORDS.md): rules in mk/vault*.mk
include $(sort $(wildcard mk/*.mk))
# after the includes: everything build/lord-server links
PKGTEST_OBJ := $(filter-out build/obj/sec/sign.o build/obj/sec/pkgapp.o,$(sort $(OBJ) build/obj/ui/stb.o $(QJS_OBJ) $(WL_OBJ) build/obj/vault/monocypher.o \
               $(CLEAN_SRV_OBJ) $(LB_SRV_OBJ) $(LAN_SRV_OBJ) $(VM_SRV_OBJ) $(HW_OBJ) $(VC_OBJ) $(MAILC_OBJ) build/obj/outputs.o))
build/lord-server-pkgtest: $(PKGTEST_OBJ) build/obj-pkgtest/sign.o build/obj-pkgtest/pkgapp.o
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)

# lord-netd (docs/NETWORK.md, "The network belongs to the system"): admin.c with LORD_NETD (net-* actions
# only) plus networking and the package engine (net-vpn-enable). libc only; lord-sessiond runs it.
all: build/lord-netd
# net/sleepbus.c listens for logind's PrepareForSleep with our own D-Bus client (vault/dbus.c, libc only).
NETD_OBJ := build/obj/netd/admin.o build/obj/netd/netd.o build/obj/users/admingroups.o $(NET_SRC:src/%.c=build/obj/%.o) $(PKG_SRC:src/%.c=build/obj/%.o) build/obj/sec/cgroup.o build/obj/ui/stb.o \
            build/obj/net/sleepbus.o build/obj/vault/dbus.o build/obj/lordlog.o
build/obj/netd/admin.o: src/admin.c $(HDR)
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) -DLORD_NETD $(CFLAGS) $(WARN) -std=c11 -c -o $@ $<
build/obj/netd/netd.o: src/net/netd.c src/admin.h
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -c -o $@ $<
build/lord-netd: $(NETD_OBJ)
	$(CC) $(LDFLAGS) -o $@ $^ -lm -lpthread
	chmod g-w $@

# SMART parsers (ATA and NVMe) of the Disks app: hand-built data, healthy/warning/failing
test: build/smart-test
build/smart-test: tests/smart_test.c src/disk/smart.c src/disk/disk.h src/admin.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/smart_test.c src/disk/smart.c
	./$@ || { rm -f $@; exit 1; }
# smart-* actions (smartmontools): which device names are accepted, JSON compaction and LOG pieces;
# disk temperatures (src/monitor/disktemp.c) on fake sysfs trees: NVMe, multipath NVMe, drivetemp,
# a card and a virtual disk without a sensor, and chips that must be ignored
test: build/smartctl-test build/disktemp-test
build/smartctl-test: tests/smartctl_test.c src/disk/smartctl.c src/disk/disk.h src/admin.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/smartctl_test.c src/disk/smartctl.c
	./$@ || { rm -f $@; exit 1; }
build/disktemp-test: tests/disktemp_test.c src/monitor/disktemp.c src/monitor/disktemp.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -D_GNU_SOURCE -o $@ tests/disktemp_test.c src/monitor/disktemp.c
	./$@ || { rm -f $@; exit 1; }
# which partitions disk-mount may mount (src/disk/diskuse.c, #122): in use (mounted, held, swap, btrfs),
# the system disk's reserved table entries (GPT and MBR), and Windows' hibernation file, on a fake tree
test: build/disk-test
build/disk-test: tests/disk_test.c src/disk/diskuse.c src/disk/disk.c src/disk/disk.h src/admin.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/disk_test.c src/disk/diskuse.c src/disk/disk.c
	./$@ || { rm -f $@; exit 1; }
# manual test of the disk-* actions (root and real devices; not part of `test`)
DISKCLI_SRC := tests/disk_cli.c src/disk/disk.c src/disk/diskuse.c src/disk/smart.c src/disk/smartctl.c src/disk/disk_admin.c src/disk/smartctl_admin.c src/pkg/crypto.c \
               src/imager/imgverify.c src/imager/imager_admin.c tests/imager_key.c \
               src/disk/resize.c src/disk/fstool.c src/disk/resize_admin.c src/install/freepart.c src/install/freespace.c src/install/winprobe.c \
               src/sec/sandbox.c src/sec/cgroup.c
# -DRZ_TEST: the resize test hooks (a fake battery, a simulated power cut, the tool without the sandbox to compare);
# disk-cli is a test tool, never installed
build/disk-cli: $(DISKCLI_SRC) src/disk/disk.h src/disk/resize.h src/disk/fstool.h src/imager/imager_admin.h src/sec/sandbox.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -DRZ_TEST -o $@ $(DISKCLI_SRC)
# what a contained file-system tool can and can't do (run by disk-cli fstool-probe in tests/resize_loop.sh; never installed)
build/fstool-probe: tests/fstool_probe.c
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/fstool_probe.c
# Disks' resize (src/disk/resize.c): the decision table, sizes, our GPT single-entry editor and its proof on hostile
# tables (bad CRCs, overlaps, 4K sectors, 128 entries, a neighbour in the way), the tools' answers, the fixed fields
# of ext and NTFS, the battery rule, on a fake sysfs
test: build/resize-test
build/resize-test: tests/resize_test.c src/disk/resize.c src/install/freespace.c src/disk/resize.h src/install/freespace.h src/install/freepart.h src/disk/disk.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/resize_test.c src/disk/resize.c src/install/freespace.c
	./$@ || { rm -f $@; exit 1; }
# the privileged helper's reply lines (src/adminline.h, GitHub #280): a disk with seven partitions is one whole line,
# a longer text is cut but stays one line, a reader drops a line too long for it whole and keeps the next one
test: build/adminline-test
build/adminline-test: tests/adminline_test.c src/adminline.h src/adminwait.h src/admin.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/adminline_test.c
	./$@ || { rm -f $@; exit 1; }
# the interface language for launched Linux apps (src/uilangenv.h, GitHub #262): LANGUAGE and LC_MESSAGES' candidates
test: build/uilangenv-test
build/uilangenv-test: tests/uilangenv_test.c src/uilangenv.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/uilangenv_test.c
	./$@ || { rm -f $@; exit 1; }
# a password field whose text never reaches JavaScript (src/secret/secfield.c): bounds, the wipe on every path, one use
test: build/secfield-test
build/secfield-test: tests/secfield_test.c src/secret/secfield.c src/secret/secfield.h src/hw/pkfield.c src/hw/pkfield.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=undefined -o $@ tests/secfield_test.c src/secret/secfield.c src/hw/pkfield.c
	./$@ || { rm -f $@; exit 1; }
# the requests built in C from a secret field's text (src/secret/secuse.c): the same bytes as before, nothing cut
test: build/secuse-test
build/secuse-test: tests/secuse_test.c src/secret/secuse.c src/secret/secuse.h src/secret/seccheck.c src/secret/seccheck.h src/secret/secuse_app.c src/secret/secuse_app.h src/sec/json.c
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=undefined -o $@ tests/secuse_test.c src/secret/secuse.c src/secret/seccheck.c src/secret/secuse_app.c src/sec/json.c
	./$@ || { rm -f $@; exit 1; }
# a password kept for more than one use (src/secret/seckeep.c) and a field filled by lord-server (secfield_set)
test: build/seckeep-test
build/seckeep-test: tests/seckeep_test.c src/secret/seckeep.c src/secret/seckeep.h src/secret/secfield.c src/secret/secfield.h src/hw/pkfield.c
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=undefined -o $@ tests/seckeep_test.c src/secret/seckeep.c src/secret/secfield.c src/hw/pkfield.c
	./$@ || { rm -f $@; exit 1; }
# secret fields for the isolated system apps (src/sec/brokersecret.c) with the real fields and the real table of verbs
test: build/brokersecret-test
build/brokersecret-test: tests/brokersecret_test.c src/sec/brokersecret.c src/secret/secfield.c src/secret/secfield.h src/secret/secuse_app.c src/secret/secuse_app.h src/secret/seccheck.c src/hw/pkfield.c src/sec/json.c src/sec/broker_int.h src/sec/broker.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -fsanitize=address,undefined -fno-sanitize-recover=undefined -o $@ tests/brokersecret_test.c src/sec/brokersecret.c src/secret/secfield.c src/secret/secuse_app.c src/secret/seccheck.c src/hw/pkfield.c src/sec/json.c
	./$@ || { rm -f $@; exit 1; }
# user-verify's limit on guessing (src/users/verify_limit.c): attempts, the delay, the lockout, its file
test: build/verify-limit-test
build/verify-limit-test: tests/verify_limit_test.c src/users/verify_limit.c src/users/verify_limit.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/verify_limit_test.c src/users/verify_limit.c
	./$@ || { rm -f $@; exit 1; }
# a system with no administrator (src/users/admin_rescue.c): who may become one
test: build/admin-rescue-test
build/admin-rescue-test: tests/admin_rescue_test.c src/users/admin_rescue.c src/users/admin_rescue.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/admin_rescue_test.c src/users/admin_rescue.c
	./$@ || { rm -f $@; exit 1; }
# who is an administrator (src/users/admingroups.c): one closed list (sudo, admin, wheel) for admin.c,
# Settings → Users, the rescue and lordos-firstrun; revoking leaves every group in it
test: build/admin-groups-test
build/admin-groups-test: tests/admin_groups_test.c src/users/admingroups.c src/users/admingroups.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/admin_groups_test.c src/users/admingroups.c
	./$@ || { rm -f $@; exit 1; }
# what Settings → Users writes in a new account's home folder, and who can read it (users/users_admin.c, #638)
test: build/users-home-test
USERS_HOME_SRC := tests/users_home_test.c src/users/verify_limit.c src/users/admin_rescue.c src/users/admingroups.c src/users/homedirs.c
build/users-home-test: $(USERS_HOME_SRC) src/users/users_admin.c src/users/users_admin.h src/users/homedirs.h src/conffile.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ $(USERS_HOME_SRC) -lcrypt
	./$@ || { rm -f $@; exit 1; }

# one value of session.conf, default/locale, default/keyboard (src/conffile.h): comments, duplicates, quotes, links
test: build/conffile-test
build/conffile-test: tests/conffile_test.c src/conffile.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/conffile_test.c
	./$@ || { rm -f $@; exit 1; }
# user folders (src/users/homedirs.c): languages, user-dirs.dirs, no overwriting, no symlinks
test: build/homedirs-test
build/homedirs-test: tests/homedirs_test.c src/users/homedirs.c src/users/homedirs.h src/web/weblangid.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/homedirs_test.c src/users/homedirs.c
	./$@ || { rm -f $@; exit 1; }
# hardware video decoding probe (src/media/hwdec.c, docs/VIDEO.md): virtual GPUs and virtual machines
test: build/hwdec-test
build/hwdec-test: tests/hwdec_test.c src/media/hwdec.c src/sec/capgate.c src/media/hwdec.h src/media/media_int.h src/media/proto.c src/media/proto.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/hwdec_test.c src/media/hwdec.c src/sec/capgate.c src/media/proto.c
	./$@ || { rm -f $@; exit 1; }

build/wallpaper-find-test: tests/wallpaper_find_test.c src/hw/wallpaper_find.c src/sec/json.c src/hw/wallpaper_find.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -o $@ tests/wallpaper_find_test.c src/hw/wallpaper_find.c src/sec/json.c
	./$@

test: build/wallpaper-find-test

# the catalog's closed actions (src/hw/wallpaper_admin.c): wallpaper-get keeps a video as <sha256>.mp4 and a still picture
# as <sha256>.jpg (from the catalog's codec), wallpaper-remove deletes either, wallpaper-login "still cat:<id>"; a fake
# download, a catalog and a store under build/; and the shipped assets/wallpapers/motion.json
build/wallpaper-admin-test: tests/wallpaper_admin_test.c src/hw/wallpaper_admin.c src/hw/wallpaper_find.c src/hw/wallpaper_find.h src/hw/wallpaper_image.c src/sec/json.c src/pkg/crypto.c build/obj/ui/stb.o ../assets/wallpapers/motion.json
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -D'WALLPAPER_CATALOG="build/wallpaper-admin-files/catalog.json"' \
	    -D'WALLPAPER_STORE="build/wallpaper-admin-files/store"' -D'WALLPAPER_OWNER_OK(st)=((st).st_uid == getuid())' \
	    -o $@ tests/wallpaper_admin_test.c src/hw/wallpaper_admin.c src/hw/wallpaper_find.c src/hw/wallpaper_image.c src/sec/json.c src/pkg/crypto.c build/obj/ui/stb.o -lm
	./$@ || { rm -f $@; exit 1; }
test: build/wallpaper-admin-test

# a picture chosen as wallpaper (src/hw/wallpaper_image.c): only real images, no links, EXIF applied, nothing oversized
build/wallpaper-image-test: tests/wallpaper_image_test.c src/hw/wallpaper_image.c src/hw/wallpaper_image.h src/ui/stb.c
	@mkdir -p build
	$(CC) $(CPPFLAGS) -O1 -g -w -std=gnu11 -fsanitize=address,undefined -fno-sanitize=shift -fno-sanitize-recover=all -o $@ tests/wallpaper_image_test.c src/hw/wallpaper_image.c src/ui/stb.c -lm
	ASAN_OPTIONS=detect_leaks=0 ./$@ || { rm -f $@; exit 1; }
test: build/wallpaper-image-test

# the PNG chunk check before every stb_image decode (src/ui/pngcheck.h) and the patched stbi__getn (no memcpy(NULL, src, 0)
# for an empty first IDAT), under UBSan
build/pngcheck-test: tests/pngcheck_test.c src/ui/pngcheck.h src/ui/stb.c ../third_party/stb/stb_image.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) -O1 -g $(WARN) -std=gnu11 -fsanitize=address,undefined -fno-sanitize=shift -fno-sanitize-recover=all -o $@ tests/pngcheck_test.c src/ui/stb.c -lm
	ASAN_OPTIONS=detect_leaks=0 ./$@ || { rm -f $@; exit 1; }
test: build/pngcheck-test

# a Wayland app that behaves like Google Chrome with profiles (a picker, then the browser window, a dialog told its parent
# late), for Workspaces' launch placement: tests/launchplace_headless.sh (tests/launchplace_client.c)
test: build/launchplace-client build/lord-server-test
build/launchplace-client: tests/launchplace_client.c tests/inflight.h $(CLIENT_GEN)
	$(CC) $(CFLAGS) -D_GNU_SOURCE -Ibuild/gen $(WARN) -std=c11 -o $@ tests/launchplace_client.c $(filter %.c,$(CLIENT_GEN)) -lwayland-client

# a Wayland window that maps as an Android app's does (app_id waydroid.<package>, one buffer of its own size, then idle),
# for a new window's placement and its configure's timing: tests/droidplace_headless.sh (tests/droidplace_client.c)
test: build/droidplace-client build/lord-server-test
build/droidplace-client: tests/droidplace_client.c $(CLIENT_GEN)
	$(CC) $(CFLAGS) -D_GNU_SOURCE -Ibuild/gen $(WARN) -std=c11 -o $@ tests/droidplace_client.c $(filter %.c,$(CLIENT_GEN)) -lwayland-client

# (0.8.9.6.2) Community themes (docs/THEMES-GUIDE.md "Community themes"): LordOS's QuickJS patches the guard of every
# lord.* call stands on (a theme's code on the stack, its jobs, its bound and native functions), and the per-user
# themes folder (the helper's answer read strictly, the staging folder, the install record)
# tests/qjs_scale_test.c (#500): LordOS's QuickJS patches for big functions (find_var's index, the frame's table of
# closure references): the same answers as upstream's paths, and 40000 captured variables in well under a second
test: build/qjs-scale-test
build/qjs-scale-test: tests/qjs_scale_test.c $(QJS_OBJ)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/qjs_scale_test.c $(QJS_OBJ) -lm -lpthread
	./$@ || { rm -f $@; exit 1; }

test: build/realm-taint-test build/themestore-test
build/realm-taint-test: tests/realm_taint_test.c $(QJS_OBJ)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/realm_taint_test.c $(QJS_OBJ) -lm -lpthread
	./$@ || { rm -f $@; exit 1; }

# lord-themec: a community theme's .zip checked and built in the helpers' sandbox (src/themec, ui/js_theme.c;
# AGENTS.md "lord-themec"). LordOS's own code and libc only: the zip reader, stb_image's zlib decoder, QuickJS and the
# theme compiler (tools/themec/themec.js) compiled in.
LORD_THEMEC_SRC := src/themec/lordthemec.c src/themec/zipread.c src/themec/stbzlib.c src/sec/sandbox.c src/sec/cgroup.c src/sec/json.c
build/gen/themec_js.h: ../tools/themec/themec.js
	@mkdir -p build/gen
	{ echo '/* generated from tools/themec/themec.js (Makefile) */'; echo 'static const unsigned char themec_js[] = {'; \
	  od -An -v -tx1 $< | sed 's/\([0-9a-f][0-9a-f]\)/0x\1,/g'; echo '0x00 };'; } > $@
build/lord-themec: $(LORD_THEMEC_SRC) src/themec/zipread.h src/sec/sandbox.h build/gen/themec_js.h $(QJS_OBJ)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=gnu11 -o $@ $(LORD_THEMEC_SRC) $(QJS_OBJ) -lm -lpthread
	chmod g-w $@
all: build/lord-themec
build/themestore-test: tests/themestore_test.c src/ui/themestore.c src/ui/themestore.h src/themec/zipread.c src/themec/stbzlib.c src/sec/json.c src/pkg/crypto.c build/lord-themec
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -fsanitize=address,undefined -fno-sanitize-recover=undefined $(WARN) -std=gnu11 -o $@ tests/themestore_test.c src/ui/themestore.c src/themec/zipread.c src/themec/stbzlib.c src/sec/json.c src/pkg/crypto.c
	./$@ build/lord-themec || { rm -f $@; exit 1; }
# a community theme in a headless session: its realm, the guard of every lord.* call, forged elements, the watchdog
test-full: community-theme-headless
community-theme-headless: build/lord-server build/lord-server-test
	tests/community_theme_headless.sh; r=$$?; [ $$r -eq 0 ] || [ $$r -eq 77 ]
.PHONY: community-theme-headless
