/* uevent_test.c — uevent_parse (src/hw/uevent.c) on synthetic kernel datagrams: the subsystems, udev's own messages,
 * and drm uevents of a card lord-server doesn't drive (an Intel iGPU sending hotplugs as a GVT-g machine starts);
 * and uevent_displays, what each asks of the displays: a drm uevent probes the monitors, a backlight change only
 * sends the list again, the lid and the battery touch nothing. */
#include "hw/uevent.h"

#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static int fails, total;
#define CHECK(c, ...) do { total++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)

/* "a|b|c" → "a\0b\0c\0", as the kernel sends it */
static int parse(const char *text) {
    char buf[1024];
    size_t n = strlen(text);
    if (n >= sizeof buf) return -1;
    for (size_t i = 0; i < n; i++) buf[i] = text[i] == '|' ? 0 : text[i];
    buf[n] = 0;
    return uevent_parse(buf, (int)n + 1);
}

#define AMD_HP "change@/devices/pci0000:00/0000:00:01.0/0000:01:00.0/drm/card1|ACTION=change|DEVPATH=/devices/pci0000:00/0000:00:01.0/0000:01:00.0/drm/card1|SUBSYSTEM=drm|HOTPLUG=1|DEVNAME=dri/card1|DEVTYPE=drm_minor|SEQNUM=5001|MAJOR=226|MINOR=1"
#define INTEL_HP "change@/devices/pci0000:00/0000:00:02.0/drm/card0|ACTION=change|DEVPATH=/devices/pci0000:00/0000:00:02.0/drm/card0|SUBSYSTEM=drm|HOTPLUG=1|DEVNAME=dri/card0|DEVTYPE=drm_minor|SEQNUM=5002|MAJOR=226|MINOR=0"
#define INTEL_CONN "change@/devices/pci0000:00/0000:00:02.0/drm/card0/card0-HDMI-A-1|ACTION=change|DEVPATH=/devices/pci0000:00/0000:00:02.0/drm/card0/card0-HDMI-A-1|SUBSYSTEM=drm|SEQNUM=5003"
#define AMD_CONN "change@/devices/pci0000:00/0000:00:01.0/0000:01:00.0/drm/card1/card1-DP-2|ACTION=change|DEVPATH=/devices/pci0000:00/0000:00:01.0/0000:01:00.0/drm/card1/card1-DP-2|SUBSYSTEM=drm|SEQNUM=5004"
#define HDR_ONLY "change@/devices/pci0000:00/0000:00:02.0/drm/card0|ACTION=change|SUBSYSTEM=drm|HOTPLUG=1|SEQNUM=5005"
#define RENDER "add@/devices/pci0000:00/0000:00:02.0/drm/renderD128|ACTION=add|DEVPATH=/devices/pci0000:00/0000:00:02.0/drm/renderD128|SUBSYSTEM=drm|DEVNAME=dri/renderD128|SEQNUM=5006"
#define NOCARD "change@/devices/virtual/drm/ttm|ACTION=change|DEVPATH=/devices/virtual/drm/ttm|SUBSYSTEM=drm|SEQNUM=5007"
#define CARD10 "change@/devices/platform/x/drm/card10|ACTION=change|DEVPATH=/devices/platform/x/drm/card10|SUBSYSTEM=drm|HOTPLUG=1|DEVNAME=dri/card10|SEQNUM=5008"
#define LOOKALIKE "change@/devices/platform/x/drm/card1x|ACTION=change|DEVPATH=/devices/platform/x/drm/card1x|SUBSYSTEM=drm|SEQNUM=5009"

/* as the kernel sends them on a laptop with an HDMI monitor (udevadm monitor --kernel --property) */
#define BL_CHANGE "change@/devices/pci0000:00/0000:00:02.0/drm/card1/card1-eDP-1/intel_backlight|ACTION=change|DEVPATH=/devices/pci0000:00/0000:00:02.0/drm/card1/card1-eDP-1/intel_backlight|SUBSYSTEM=backlight|SOURCE=sysfs|SEQNUM=6101"
#define BL_HOTKEY "change@/devices/pci0000:00/0000:00:02.0/drm/card1/card1-eDP-1/intel_backlight|ACTION=change|DEVPATH=/devices/pci0000:00/0000:00:02.0/drm/card1/card1-eDP-1/intel_backlight|SUBSYSTEM=backlight|SOURCE=hotkey|SEQNUM=6102"
#define BL_ACPI "change@/devices/pci0000:00/0000:00:08.1/0000:05:00.0/backlight/amdgpu_bl1|ACTION=change|DEVPATH=/devices/pci0000:00/0000:00:08.1/0000:05:00.0/backlight/amdgpu_bl1|SUBSYSTEM=backlight|SOURCE=sysfs|SEQNUM=6103"
#define DRM_HOTPLUG "change@/devices/pci0000:00/0000:00:02.0/drm/card1|ACTION=change|DEVPATH=/devices/pci0000:00/0000:00:02.0/drm/card1|SUBSYSTEM=drm|HOTPLUG=1|CONNECTOR=263|DEVNAME=dri/card1|DEVTYPE=drm_minor|SEQNUM=6104|MAJOR=226|MINOR=1"
#define DRM_HOTPLUG_ALL "change@/devices/pci0000:00/0000:00:02.0/drm/card1|ACTION=change|DEVPATH=/devices/pci0000:00/0000:00:02.0/drm/card1|SUBSYSTEM=drm|HOTPLUG=1|DEVNAME=dri/card1|DEVTYPE=drm_minor|SEQNUM=6105|MAJOR=226|MINOR=1"
#define DRM_CHANGE "change@/devices/pci0000:00/0000:00:02.0/drm/card1|ACTION=change|DEVPATH=/devices/pci0000:00/0000:00:02.0/drm/card1|SUBSYSTEM=drm|DEVNAME=dri/card1|DEVTYPE=drm_minor|SEQNUM=6106|MAJOR=226|MINOR=1"
#define DRM_CONN_ADD "add@/devices/pci0000:00/0000:00:02.0/drm/card1/card1-DP-3|ACTION=add|DEVPATH=/devices/pci0000:00/0000:00:02.0/drm/card1/card1-DP-3|SUBSYSTEM=drm|DEVTYPE=drm_connector|SEQNUM=6107"
#define DRM_LEASE "change@/devices/pci0000:00/0000:00:02.0/drm/card1|ACTION=change|DEVPATH=/devices/pci0000:00/0000:00:02.0/drm/card1|SUBSYSTEM=drm|LEASE=1|DEVNAME=dri/card1|DEVTYPE=drm_minor|SEQNUM=6108|MAJOR=226|MINOR=1"
#define DRM_CUT "change@/devices/pci0000:00/0000:00:02.0/drm/card1|ACTION=change"
#define DRM_CUT_CONN "change@/devices/pci0000:00/0000:00:02.0/drm/card1/card1-HDMI-A-1"
#define LID_BUTTON "change@/devices/LNXSYSTM:00/LNXSYBUS:00/PNP0C0D:00|ACTION=change|DEVPATH=/devices/LNXSYSTM:00/LNXSYBUS:00/PNP0C0D:00|SUBSYSTEM=acpi|MODALIAS=acpi:PNP0C0D:|DRIVER=button|SEQNUM=6109"
#define LID_INPUT "change@/devices/LNXSYSTM:00/LNXSYBUS:00/PNP0C0D:00/input/input0|ACTION=change|DEVPATH=/devices/LNXSYSTM:00/LNXSYBUS:00/PNP0C0D:00/input/input0|SUBSYSTEM=input|PRODUCT=19/0/5/0|NAME=\"Lid Switch\"|SW=1|SEQNUM=6110"
#define BATTERY "change@/devices/LNXSYSTM:00/LNXSYBUS:00/PNP0C0A:00/power_supply/BAT0|ACTION=change|DEVPATH=/devices/LNXSYSTM:00/LNXSYBUS:00/PNP0C0A:00/power_supply/BAT0|SUBSYSTEM=power_supply|POWER_SUPPLY_NAME=BAT0|POWER_SUPPLY_TYPE=Battery|POWER_SUPPLY_STATUS=Discharging|POWER_SUPPLY_CAPACITY=71|SEQNUM=6111"
#define CHARGER "change@/devices/LNXSYSTM:00/LNXSYBUS:00/ACPI0003:00/power_supply/AC|ACTION=change|DEVPATH=/devices/LNXSYSTM:00/LNXSYBUS:00/ACPI0003:00/power_supply/AC|SUBSYSTEM=power_supply|POWER_SUPPLY_NAME=AC|POWER_SUPPLY_TYPE=Mains|POWER_SUPPLY_ONLINE=1|SEQNUM=6112"
#define USB_ADD "add@/devices/pci0000:00/0000:00:14.0/usb1/1-3|ACTION=add|DEVPATH=/devices/pci0000:00/0000:00:14.0/usb1/1-3|SUBSYSTEM=usb|DEVTYPE=usb_device|SEQNUM=6113"

/* what one datagram asks of the displays */
static int displays(const char *text) { return uevent_displays(parse(text)); }

static void test_displays(void) {
    uevent_set_card(1);
    /* a brightness step (the slider, a key, another program): the list again, never a probe */
    CHECK(parse(BL_CHANGE) == UEV_BACKLIGHT && displays(BL_CHANGE) == UEV_DISPLAYS_LIST, "backlight change (sysfs): the list only");
    CHECK(displays(BL_HOTKEY) == UEV_DISPLAYS_LIST, "backlight change (hotkey): the list only");
    CHECK(displays(BL_ACPI) == UEV_DISPLAYS_LIST, "a backlight outside the drm folder: the list only");
    uevent_set_card(0);                 /* its path names card1 and another card is driven: still the backlight */
    CHECK(displays(BL_CHANGE) == UEV_DISPLAYS_LIST, "backlight under another card's connector: the list only");
    uevent_set_card(1);

    /* a monitor plugged in or out */
    CHECK(parse(DRM_HOTPLUG) == UEV_DRM && displays(DRM_HOTPLUG) == UEV_DISPLAYS_PROBE, "drm hot-plug of one connector: probe");
    CHECK(displays(DRM_HOTPLUG_ALL) == UEV_DISPLAYS_PROBE, "drm hot-plug that names no connector: probe");
    CHECK(displays(DRM_CONN_ADD) == UEV_DISPLAYS_PROBE, "a connector added (a dock's DP-MST port): probe");
    /* drm uevents that don't say HOTPLUG=1: nothing proves the monitors are the same, so they probe too */
    CHECK(displays(DRM_CHANGE) == UEV_DISPLAYS_PROBE, "drm change without HOTPLUG: probe");
    CHECK(displays(DRM_LEASE) == UEV_DISPLAYS_PROBE, "drm change with a property we don't use: probe");
    CHECK(displays(AMD_CONN) == UEV_DISPLAYS_PROBE, "a connector's own change: probe");
    /* cut short (no SUBSYSTEM), under a drm folder: probe; and still only the card driven */
    CHECK(parse(DRM_CUT) == UEV_DRM && displays(DRM_CUT) == UEV_DISPLAYS_PROBE, "a drm datagram with no subsystem: probe");
    CHECK(displays(DRM_CUT_CONN) == UEV_DISPLAYS_PROBE, "only the header, of a connector: probe");
    uevent_set_card(0);
    CHECK(displays(DRM_CUT) == UEV_DISPLAYS_NONE && displays(DRM_HOTPLUG) == UEV_DISPLAYS_NONE, "another card's: nothing");
    uevent_set_card(-1);
    CHECK(displays(DRM_CUT) == UEV_DISPLAYS_PROBE, "every card accepted: probe");
    CHECK(displays("change@/devices/virtual/drm/ttm") == UEV_DISPLAYS_PROBE, "under a drm folder with no card: probe");
    uevent_set_card(1);

    /* not the displays' business */
    CHECK(parse(LID_BUTTON) == 0 && displays(LID_BUTTON) == UEV_DISPLAYS_NONE, "the lid's ACPI button: nothing (logind tells hw/lid.c)");
    CHECK(displays(LID_INPUT) == UEV_DISPLAYS_NONE, "the lid switch's input device: nothing");
    CHECK(parse(BATTERY) == UEV_POWER && displays(BATTERY) == UEV_DISPLAYS_NONE, "the battery: power, nothing for the displays");
    CHECK(parse(CHARGER) == UEV_POWER && displays(CHARGER) == UEV_DISPLAYS_NONE, "the charger: the same");
    CHECK(displays(USB_ADD) == UEV_DISPLAYS_NONE, "a USB device: nothing");
    CHECK(displays("change@/devices/x|ACTION=change") == UEV_DISPLAYS_NONE, "no subsystem and not under drm: nothing");
    CHECK(displays("libudev|SUBSYSTEM=drm|HOTPLUG=1") == UEV_DISPLAYS_NONE, "udev's own message: nothing");

    /* a batch read in one go (uevent_dispatch ors them): the probe wins, and the list goes with it */
    CHECK(uevent_displays(0) == UEV_DISPLAYS_NONE, "nothing");
    CHECK(uevent_displays(UEV_BACKLIGHT) == UEV_DISPLAYS_LIST, "backlight");
    CHECK(uevent_displays(UEV_BACKLIGHT | UEV_POWER | UEV_VIDEO) == UEV_DISPLAYS_LIST, "backlight with the battery and a camera");
    CHECK(uevent_displays(UEV_DRM | UEV_BACKLIGHT) == UEV_DISPLAYS_PROBE, "a hot-plug and a backlight change together: probe");
    CHECK(uevent_displays(UEV_POWER | UEV_VIDEO) == UEV_DISPLAYS_NONE, "the battery and a camera");
    CHECK(uevent_displays(parse(BL_CHANGE) | parse(BATTERY) | parse(BL_HOTKEY)) == UEV_DISPLAYS_LIST, "the slider while on battery: never a probe");
    uevent_set_card(-1);
}

int main(void) {
    test_displays();
    /* subsystems, every card accepted (the default) */
    CHECK(parse(AMD_HP) == UEV_DRM, "drm");
    CHECK(parse(INTEL_HP) == UEV_DRM, "drm of any card by default");
    CHECK(parse("change@/devices/LNXSYSTM:00/BAT0/power_supply/BAT0|ACTION=change|SUBSYSTEM=power_supply|POWER_SUPPLY_CAPACITY=50") == UEV_POWER, "power_supply");
    CHECK(parse("change@/devices/pci0000:00/0000:00:02.0/drm/card0/card0-eDP-1/intel_backlight|ACTION=change|SUBSYSTEM=backlight") == UEV_BACKLIGHT, "backlight (its path names card0, it still counts)");
    CHECK(parse("add@/devices/pci0000:00/0000:00:14.0/usb1/1-2/1-2:1.0/video4linux/video0|ACTION=add|SUBSYSTEM=video4linux|DEVNAME=video0") == UEV_VIDEO, "video4linux (a webcam plugged in)");
    CHECK(parse("remove@/devices/pci0000:00/0000:00:14.0/usb1/1-4/1-4.2/1-4.2:1.1/0003:1050:0407.0005/hidraw/hidraw7|ACTION=remove|SUBSYSTEM=hidraw|DEVNAME=hidraw7") == UEV_HIDRAW, "hidraw (a security key taken out)");
    CHECK(uevent_displays(UEV_HIDRAW) == UEV_DISPLAYS_NONE, "which isn't the displays' business");
    CHECK(parse("add@/devices/virtual/net/lo|ACTION=add|SUBSYSTEM=net") == 0, "net");
    CHECK(parse("add@/devices/virtual/mdev|ACTION=add|SUBSYSTEM=mdev") == 0, "mdev");
    CHECK(parse("libudev|SUBSYSTEM=drm|DEVNAME=dri/card1") == 0, "udev's own message (no '@')");
    CHECK(parse("change@/devices/x|ACTION=change") == 0, "no subsystem");
    CHECK(uevent_parse("", 0) == 0 && uevent_parse("x", -1) == 0, "empty");

    /* lord-server drives card1 (the AMD card): the Intel card0's drm uevents are ignored */
    uevent_set_card(1);
    CHECK(parse(AMD_HP) == UEV_DRM, "own card's hotplug");
    CHECK(parse(AMD_CONN) == UEV_DRM, "own card's connector");
    CHECK(parse(INTEL_HP) == 0, "another card's hotplug ignored");
    CHECK(parse(INTEL_CONN) == 0, "another card's connector ignored");
    CHECK(parse(HDR_ONLY) == 0, "another card named only in the header ignored");
    CHECK(parse(RENDER) == UEV_DRM, "a render node names no card: counts");
    CHECK(parse(NOCARD) == UEV_DRM, "no card number: counts");
    CHECK(parse(CARD10) == 0, "card10 isn't card1");
    CHECK(parse(LOOKALIKE) == UEV_DRM, "card1x isn't a card: counts");
    /* DEVNAME wins over the path */
    CHECK(parse("change@/devices/p/drm/card0|ACTION=change|DEVPATH=/devices/p/drm/card0|SUBSYSTEM=drm|DEVNAME=dri/card1") == UEV_DRM, "DEVNAME first");
    CHECK(parse("change@/devices/pci0000:00/0000:00:02.0/drm/card0/card0-eDP-1/intel_backlight|ACTION=change|SUBSYSTEM=backlight") == UEV_BACKLIGHT, "backlight isn't filtered");
    CHECK(parse("change@/devices/LNXSYSTM:00/BAT0/power_supply/BAT0|ACTION=change|SUBSYSTEM=power_supply") == UEV_POWER, "power_supply isn't filtered");

    uevent_set_card(10);
    CHECK(parse(CARD10) == UEV_DRM && parse(AMD_HP) == 0, "card10");
    uevent_set_card(-1);
    CHECK(parse(INTEL_HP) == UEV_DRM && parse(AMD_HP) == UEV_DRM, "-1 accepts every card");

    /* a DRM fd's card number (when this computer has one to open) */
    CHECK(uevent_card_of_fd(-1) == -1, "no fd");
    int nul = open("/dev/null", O_RDONLY | O_CLOEXEC);
    CHECK(uevent_card_of_fd(nul) == -1, "/dev/null isn't a card");
    if (nul >= 0) close(nul);
    for (int i = 0; i < 4; i++) {
        char p[32];
        snprintf(p, sizeof p, "/dev/dri/card%d", i);
        int fd = open(p, O_RDONLY | O_CLOEXEC);
        if (fd < 0) continue;
        CHECK(uevent_card_of_fd(fd) == i, "%s: card %d", p, uevent_card_of_fd(fd));
        close(fd);
    }
    int r = open("/dev/dri/renderD128", O_RDONLY | O_CLOEXEC);
    if (r >= 0) { CHECK(uevent_card_of_fd(r) == -1, "a render node isn't a card"); close(r); }

    printf("uevent-test: %d/%d %s\n", total - fails, total, fails ? "FAILED" : "all ok");
    return fails ? 1 : 0;
}
