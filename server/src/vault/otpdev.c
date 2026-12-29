/* otpdev.c — the keyboard interface of a YubiKey (see otpdev.h). */
#include "otpdev.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/hidraw.h>
#include <linux/input.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>

static const char *sysroot = "/sys/class/hidraw", *devroot = "/dev";
void otpdev_roots(const char *sys, const char *dev) { sysroot = sys ? sys : "/sys/class/hidraw"; devroot = dev ? dev : "/dev"; }

/* Yubico's product numbers with the OTP application (docs.yubico.com, yubikit.core PID). The ones without it aren't here: the Security Key and Bio series (FIDO only) and
 * a YubiKey whose OTP was turned off */
int otpdev_id(unsigned vid, unsigned pid) {
    static const uint16_t ids[] = { 0x0010, 0x0110, 0x0111, 0x0114, 0x0116, 0x0401, 0x0403, 0x0405, 0x0407, 0x0410 };
    for (size_t i = 0; vid == 0x1050 && i < sizeof ids / sizeof *ids; i++) if (ids[i] == pid) return 1;
    return 0;
}

int otpdev_desc(const uint8_t *d, size_t n) {
    uint32_t page = 0, usage = 0, size = 0, count = 0, bits = 0;
    int keyboard = 0, others = 0, depth = 0, features = 0;
    for (size_t p = 0; p < n;) {
        uint8_t b = d[p++];
        if (b == 0xfe) return 0;                         /* a long item: no key has one */
        size_t sz = (b & 3) == 3 ? 4 : (b & 3);
        if (p + sz > n) return 0;
        uint32_t v = 0;
        for (size_t i = 0; i < sz; i++) v |= (uint32_t)d[p + i] << (8 * i);
        p += sz;
        switch (b & 0xfc) {
        case 0x04: page = v; break;
        case 0x74: size = v; break;
        case 0x94: count = v; break;
        case 0x84: return 0;                             /* report numbers: it isn't the one */
        case 0xa4: case 0xb4: return 0;                  /* push, pop */
        case 0x08: usage = sz == 4 ? v : page << 16 | v; break;
        case 0xa0:
            if (!depth && v == 1) { if (usage == 0x00010006) keyboard++; else others++; }
            if (++depth > 8) return 0;
            usage = 0;
            break;
        case 0xc0: if (--depth < 0) return 0; usage = 0; break;
        case 0xb0:
            if (size > 64 || count > 64 || !depth) return 0;
            features++;
            bits += size * count;
            usage = 0;
            break;
        case 0x80: case 0x90: usage = 0; break;
        default: break;
        }
    }
    return keyboard == 1 && !others && !depth && features && bits == 64;
}

static int named(const char *s) {
    size_t n = strlen(s);
    return n > 6 && n < 12 && !strncmp(s, "hidraw", 6) && strspn(s + 6, "0123456789") == n - 6;
}
static int slurp(const char *name, const char *what, uint8_t *b, size_t cap) {
    char p[256];
    snprintf(p, sizeof p, "%.180s/%.12s/device/%s", sysroot, name, what);
    int fd = open(p, O_RDONLY | O_CLOEXEC);
    size_t n = 0;
    ssize_t r = 0;
    while (fd >= 0 && n < cap && (r = read(fd, b + n, cap - n)) > 0) n += (size_t)r;
    if (fd >= 0) close(fd);
    return fd < 0 || r < 0 ? -1 : (int)n;
}
int otpdev_find(char name[16], int from) {
    for (int i = from; i < 64; i++) {
        uint8_t d[HID_MAX_DESCRIPTOR_SIZE + 1];
        char *l;
        unsigned bus, vid, pid;
        snprintf(name, 16, "hidraw%d", i % 64);
        int n = slurp(name, "uevent", d, 2047);
        if (n <= 0) continue;
        d[n] = 0;
        l = strstr((char *)d, "HID_ID=");
        if (!l || sscanf(l + 7, "%x:%x:%x", &bus, &vid, &pid) != 3 || bus != BUS_USB || !otpdev_id(vid, pid)) continue;
        if ((n = slurp(name, "report_descriptor", d, sizeof d)) > 0 && otpdev_desc(d, (size_t)n)) return i;
    }
    name[0] = 0;
    return -1;
}

int otpdev_open(const char *name) {
    char p[256];
    struct stat st;
    struct hidraw_devinfo in;
    struct hidraw_report_descriptor r;
    int n = 0;
    if (!named(name)) return -1;
    snprintf(p, sizeof p, "%.180s/%.12s", devroot, name);
    int fd = open(p, O_WRONLY | O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW);
    if (fd < 0) return -1;
    /* what was opened, and not what sysfs said a moment ago */
    if (!fstat(fd, &st) && S_ISCHR(st.st_mode) && !ioctl(fd, HIDIOCGRAWINFO, &in) && in.bustype == BUS_USB && otpdev_id((uint16_t)in.vendor, (uint16_t)in.product) &&
        !ioctl(fd, HIDIOCGRDESCSIZE, &n) && n > 0 && n <= HID_MAX_DESCRIPTOR_SIZE) {
        r.size = (uint32_t)n;
        if (!ioctl(fd, HIDIOCGRDESC, &r) && otpdev_desc(r.value, (size_t)n)) return fd;
    }
    close(fd);
    return -1;
}
