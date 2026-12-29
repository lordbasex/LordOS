# Settings' hardware pages (src/hw, docs/SETTINGS.md): displays (EDID, modes, Night Light),
# Bluetooth (BlueZ over our own D-Bus client), battery and power, date and time, default apps.
# Objects are added to lord-server as extra prerequisites ($^ in its link rule takes them).
HW_SRC := src/hw/tabletpower.c src/hw/edid.c src/hw/modes.c src/hw/night.c src/hw/mimeapps.c src/hw/power.c src/hw/jbuf.c src/hw/display.c src/hw/accel.c \
          src/hw/uevent.c src/hw/sysbus.c src/hw/bt.c src/hw/ppd.c src/hw/hw.c src/hw/hw_admin.c src/sec/memguard.c src/hw/battery_admin.c src/hw/batthist.c src/bench/boottest.c src/hw/defaults.c src/hw/notifyd.c src/hw/mpris.c src/hw/mprismeta.c src/hw/gtkact.c src/hw/hwscan.c src/hw/dkmsinfo.c src/hw/macwifi.c src/hw/brframe.c src/hw/pkagent.c src/hw/pkfield.c src/hw/pkclient.c src/hw/sleeplock.c src/hw/resumewatch.c src/hw/lockstate.c src/hw/logindlock.c src/hw/lid.c src/hw/camuse.c src/ui/js_hw.c \
          src/sysreport/sysreport.c src/sysreport/sysreport_out.c src/sysreport/periph.c src/sysreport/ids.c src/sysreport/smbios.c src/sysreport/facts.c src/sysreport/hwsnap.c src/sysreport/gpureport.c src/hw/rpifw.c \
          src/ui/js_fan.c src/fan/fancurve.c
HW_HDR := $(wildcard src/hw/*.h) src/apps.h $(wildcard src/sysreport/*.h) $(wildcard src/fan/*.h) src/ui/js_hw.h src/ui/js_fan.h src/kms.h src/vault/dbus.h
HW_OBJ := $(HW_SRC:src/%.c=build/obj/%.o)
$(HW_OBJ): $(HW_HDR)
build/lord-server: $(HW_OBJ)
# pure parts: EDID, mode selection, gamma/temperature/sun math, mimeapps.list and globs2, power_supply,
# and the admin actions' validators
test: build/settings-hw-test
build/settings-hw-test: tests/settings_hw_test.c src/hw/rpifw.c src/hw/edid.c src/hw/modes.c src/hw/night.c src/hw/mimeapps.c src/hw/power.c src/hw/hw_admin.c src/sec/memguard.c src/hw/battery_admin.c src/hw/tabletpower.c src/bench/boottest.c src/hw/hwscan.c src/sysreport/smbios.c src/hw/jbuf.c src/sec/json.c $(HW_HDR) src/bench/boottest.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/settings_hw_test.c src/hw/rpifw.c src/hw/edid.c src/hw/modes.c src/hw/night.c src/hw/mimeapps.c src/hw/power.c src/hw/hw_admin.c src/sec/memguard.c src/hw/battery_admin.c src/hw/tabletpower.c src/bench/boottest.c src/hw/hwscan.c src/sysreport/smbios.c src/hw/jbuf.c src/sec/json.c -lm
	./$@ || { rm -f $@; exit 1; }
# the guided Secure Boot enrolment of DKMS's key, dkms-mok-enroll (hw/mok_admin.c), with fake firmware variables, a fake
# key and a fake mokutil under build/mok-test (tests/run_suites.sh runs it from server/)
test: build/mok-admin-test
build/mok-admin-test: tests/mok_admin_test.c src/hw/mok_admin.c src/hw/mok_admin.h src/admin.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -D'MOK_EFIVARS="build/mok-test/efivars"' -D'MOK_DKMS_DIR="build/mok-test/dkms"' \
	    -D'MOK_UTIL="build/mok-test/mokutil"' -D'MOK_OWNER_OK(st)=((st).st_uid == getuid())' \
	    -o $@ tests/mok_admin_test.c src/hw/mok_admin.c
# kernel uevents (hw/uevent.c): subsystems, and drm uevents of a card lord-server doesn't drive ignored
test: build/uevent-test
build/uevent-test: tests/uevent_test.c src/hw/uevent.c src/hw/uevent.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/uevent_test.c src/hw/uevent.c
	./$@ || { rm -f $@; exit 1; }
# BlueZ parsing (GetManagedObjects, PropertiesChanged, Battery1, paths, state JSON) without a bus
test: build/bt-test
BT_TEST_SRC := tests/bt_test.c src/hw/bt.c src/hw/sysbus.c src/hw/jbuf.c src/vault/dbus.c src/sec/json.c
build/bt-test: $(BT_TEST_SRC) $(HW_HDR)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ $(BT_TEST_SRC)
	./$@ || { rm -f $@; exit 1; }
# the Linux players' MPRIS properties (src/hw/mprismeta.c: GetAll, Metadata, clamps, cover art, names) without a bus
test: build/mpris-test
MPRIS_TEST_SRC := tests/mpris_test.c src/hw/mprismeta.c src/vault/dbus.c
build/mpris-test: $(MPRIS_TEST_SRC) $(HW_HDR)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ $(MPRIS_TEST_SRC) -lm
	./$@ || { rm -f $@; exit 1; }
# the lock before sleep (#36): logind's PrepareForSleep and the delay inhibitor's fd, with the bus,
# the display and the theme replaced by the test (tests/sleeplock_test.c)
test: build/sleeplock-test
SLEEPLOCK_TEST_SRC := tests/sleeplock_test.c src/hw/sleeplock.c src/hw/resumewatch.c src/vault/dbus.c
build/sleeplock-test: $(SLEEPLOCK_TEST_SRC) $(HW_HDR)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ $(SLEEPLOCK_TEST_SRC) -Wl,--wrap=clock_gettime
	./$@ || { rm -f $@; exit 1; }
# logind's Lock and LockedHint (hw/lockstate.c, the rules; hw/logindlock.c, the bus side): the own
# session or any of the user's, Unlock refused, the hint following the lock, with the bus and the theme
# replaced by the test (tests/logindlock_test.c)
test: build/logindlock-test
LOGINDLOCK_TEST_SRC := tests/logindlock_test.c src/hw/lockstate.c src/hw/logindlock.c src/vault/dbus.c
build/logindlock-test: $(LOGINDLOCK_TEST_SRC) $(HW_HDR)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ $(LOGINDLOCK_TEST_SRC)
	./$@ || { rm -f $@; exit 1; }
# the lid closed on an external display (#97): logind's LidClosed (hw/lid.c) and the built-in panel
# leaving display_plan (hw/display.c), with the bus and the card replaced by the test (tests/lid_test.c)
test: build/lid-test
LID_TEST_SRC := tests/lid_test.c src/hw/lid.c src/hw/display.c src/hw/accel.c src/hw/edid.c src/hw/modes.c src/hw/night.c \
                src/hw/jbuf.c src/sec/json.c src/outputs.c src/vault/dbus.c src/remote/greeterscale.c
build/lid-test: $(LID_TEST_SRC) $(HW_HDR) src/outputs.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ $(LID_TEST_SRC) -lm -lpthread
	./$@ || { rm -f $@; exit 1; }
# hardware facts for the Store's suggestions (hwscan.c) over fake sysfs/DMI/PCI/USB/kmsg trees;
# `build/hwscan-test dump [root]` prints the facts JSON of a tree (or of this machine)
test: build/macwifi-test
build/macwifi-test: tests/macwifi_test.c src/hw/macwifi.c src/hw/macwifi.h src/hw/jbuf.c src/sec/json.c ../assets/store/mac-wifi.json
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/macwifi_test.c src/hw/macwifi.c src/hw/jbuf.c src/sec/json.c
	./$@ || { rm -f $@; exit 1; }
# the root action mac-wifi-driver, in a made-up system (the test includes src/pkg/pkg.c)
test: build/macwifi-act-test
build/macwifi-act-test: tests/macwifi_act_test.c $(PKG_SRC) src/sec/cgroup.c build/obj/ui/stb.o src/admin.h src/hw/macwifi.h $(wildcard src/pkg/*.h)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/macwifi_act_test.c $(filter-out src/pkg/pkg.c,$(PKG_SRC)) src/sec/cgroup.c build/obj/ui/stb.o -lm
	./$@ || { rm -f $@; exit 1; }
test: build/dkmsinfo-test
build/dkmsinfo-test: tests/dkmsinfo_test.c src/hw/dkmsinfo.c src/hw/dkmsinfo.h src/hw/jbuf.c src/sec/json.c
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/dkmsinfo_test.c src/hw/dkmsinfo.c src/hw/jbuf.c src/sec/json.c
	./$@ || { rm -f $@; exit 1; }
test: build/hwscan-test
build/hwscan-test: tests/hwscan_test.c src/hw/hwscan.c src/hw/jbuf.c src/sec/json.c $(HW_HDR)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/hwscan_test.c src/hw/hwscan.c src/hw/jbuf.c src/sec/json.c
	./$@ || { rm -f $@; exit 1; }
# Settings → Appearance → "Browsers: tabs in the title bar" (brframe.c): Chromium's Preferences edit
# (malformed JSON, missing keys, theme extensions, idempotence), Firefox's user.js line and tidy,
# running browsers, missing and hostile profile folders, over fake homes
test: build/brframe-test
build/brframe-test: tests/brframe_test.c src/hw/brframe.c src/hw/jbuf.c src/sec/json.c $(HW_HDR)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/brframe_test.c src/hw/brframe.c src/hw/jbuf.c src/sec/json.c
	./$@ || { rm -f $@; exit 1; }
# the polkit agent (docs/PRIVACY.md, "Authentication for Linux apps"): its pure parts, and the pkexec front
test: build/pkfield-test
build/pkfield-test: tests/pkfield_test.c src/hw/pkfield.c src/hw/pkfield.h src/hw/pkexecargs.c src/hw/pkexecargs.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/pkfield_test.c src/hw/pkfield.c src/hw/pkexecargs.c
	./$@ || { rm -f $@; exit 1; }
# and its whole flow on a private bus against a stand-in for polkitd (registering, refusals, the prompt, Esc and Cancel,
# only polkitd may ask, only a registered process is answered); skipped without dbus-daemon or python3-gi
PKFLOW_SRC := tests/pkagent_flow_test.c src/hw/pkagent.c src/hw/pkfield.c src/hw/pkclient.c src/hw/sysbus.c src/vault/dbus.c \
              src/hw/jbuf.c src/sec/appid.c src/fw/rules.c src/fw/fwmap.c src/sec/json.c
test: build/pkagent-flow-test
build/pkagent-flow-test: $(PKFLOW_SRC) tests/pkagent_flow_test.sh tests/pkagent_mock_polkit.py $(HW_HDR) src/sec/appid.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) -O1 -g $(WARN) -std=c11 -DPKAGENT_TEST -fsanitize=address,undefined -fno-sanitize-recover=all \
	    -fno-omit-frame-pointer -o $@ $(PKFLOW_SRC)
	./tests/pkagent_flow_test.sh || { rm -f $@; exit 1; }
all: build/lord-pkexec
build/lord-pkexec: src/hw/lord_pkexec.c src/hw/pkclient.c src/hw/pkclient.h src/hw/pkexecargs.c src/hw/pkexecargs.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ src/hw/lord_pkexec.c src/hw/pkclient.c src/hw/pkexecargs.c
	chmod g-w $@
# automatic rotation (accel.c, issue #60): the mount matrix, the orientation with hysteresis, the
# debounce, and finding the screen's accelerometer in a fake sysfs/udev tree; `build/accel-test --live`
# reads this machine's
test: build/accel-test
build/accel-test: tests/accel_test.c src/hw/accel.c src/hw/accel.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/accel_test.c src/hw/accel.c -lm -lpthread
	./$@ || { rm -f $@; exit 1; }

# Settings → Battery's history (hw/batthist.c): ticks, saving and loading, the JSON
test: build/batthist-test
build/batthist-test: tests/batthist_test.c src/hw/batthist.c src/hw/batthist.h src/hw/power.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/batthist_test.c src/hw/batthist.c
	./$@ || (rm -f $@; exit 1)
# the closed tables behind a GTK app's menus in LordOS's menu bar (src/hw/gtkmenu.h): object paths, actions, shortcuts
test: build/gtkmenu-test build/gtkact-test
build/gtkmenu-test: tests/gtkmenu_test.c src/hw/gtkmenu.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/gtkmenu_test.c
	./$@ || { rm -f $@; exit 1; }
# an application action over D-Bus against a fake session bus (src/hw/gtkact.c): owner and pid checks, forged answers,
# the window gone or its process changed in between, the rate limit
build/gtkact-test: tests/gtkact_test.c src/hw/gtkact.c src/vault/dbus.c src/hw/gtkact.h src/hw/gtkmenu.h src/vault/dbus.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=c11 -o $@ tests/gtkact_test.c src/hw/gtkact.c src/vault/dbus.c
	./$@ || { rm -f $@; exit 1; }
