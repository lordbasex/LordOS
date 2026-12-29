# lord-open (src/cli/lordopen.c, docs/WAYLAND.md "Opening files from Linux apps"): what LordOS's
# /usr/share/applications/lordos-<app>.desktop entries run, so a Linux app's "open this file" (GLib's default
# handler, xdg-open) reaches the session's portal (OpenURI.OpenFile with an O_PATH fd) and opens in LordOS's own
# apps. libc only, no privilege. Installed as /usr/lib/lordos/bin/lord-open (tools/iso/mkdeb.sh).
LORD_OPEN_SRC := src/cli/lordopen.c src/vault/dbus.c
all: build/lord-open
build/lord-open: $(LORD_OPEN_SRC) src/vault/dbus.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=gnu11 -o $@ $(LORD_OPEN_SRC)

# OpenURI.OpenFile, org.freedesktop.FileManager1 and lord-open over a private session bus (tests/run_suites.sh; it
# starts its own, tests/privbus.h)
test: build/portal-open-test
build/portal-open-test: build/lord-open tests/portal_open_test.c tests/privbus.h src/ui/portal.c src/ui/portal.h src/ui/webask.h src/ui/gshort.c src/ui/gshort.h src/wl/keygrab.c src/vault/dbus.c src/hw/jbuf.c src/sec/json.c src/ui/portalcheck.c src/fsops.c src/cast/castsm.c src/cast/castsm.h src/fplend.h src/bgsave.c src/bgsave.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -std=gnu11 -o $@ tests/portal_open_test.c src/ui/portal.c src/ui/gshort.c src/wl/keygrab.c src/vault/dbus.c src/hw/jbuf.c src/sec/json.c src/ui/portalcheck.c src/fsops.c src/cast/castsm.c src/bgsave.c -lpthread
