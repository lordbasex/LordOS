// SPDX-License-Identifier: GPL-2.0-only
/*
 * t1test.c: drives lordos-mac-touchbar's module on a throwaway VM with a fake T1 (faket1.c) and a made-up internal
 * keyboard and trackpad (uinput). Every result starts with "ok" or "FAIL". server/tests/macdrv/touchbar.sh runs it.
 *   t1test <hid-touchbar-mac.ko> <faket1.ko> <group> ...
 * Groups: basic-v basic-c (the form of the request the model takes first) latency stall malformed unplug autosuspend sleep
 * variants impostor fail other alone, and "installed", where the module must come by itself, from the installed package, and the fake T1
 * is there already ("none" for both files).
 * NOSENSOR=1 in the environment: a fake T1 without the light sensor, whose driver in the kernel has a locking bug of its own.
 * The VM needs an ACPI device APP7777 for "sleep" to reach the driver's ACPI call; without it the driver only warns.
 */
#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <linux/input.h>
#include <linux/uhid.h>
#include <linux/uinput.h>
#include <linux/usbdevice_fs.h>

#define FAKE "/sys/kernel/debug/faket1/"
#define NAME "Apple Inc. iBridge"
#define OURS "hid-touchbar-mac"
enum { FN = 1, SPECIAL = 2, OFF = 3 };

static int bad, good;
static const char *driver_ko, *fake_ko;
static int nosensor;
static int kbd = -1, tpd = -1;

static void ok(int c, const char *f, ...)
{
	va_list a;

	printf(c ? "ok   " : "FAIL ");
	va_start(a, f);
	vprintf(f, a);
	va_end(a);
	printf("\n");
	fflush(stdout);
	c ? good++ : bad++;
}

static void ms(int n) { usleep(n * 1000); }

static int rd(const char *p, char *b, int n)
{
	int f = open(p, O_RDONLY), r = -1;

	if (f >= 0) {
		r = read(f, b, n - 1);
		close(f);
	}
	b[r > 0 ? r : 0] = 0;
	while (r > 0 && isspace((unsigned char)b[r - 1]))
		b[--r] = 0;
	return r;
}

static int wrn(const char *p, const void *b, int n)
{
	int f = open(p, O_WRONLY), r;

	if (f < 0)
		return -errno;
	r = write(f, b, n) < 0 ? -errno : 0;
	close(f);
	return r;
}

static int wr(const char *p, const char *s) { return wrn(p, s, strlen(s)); }

static int insmod(const char *ko, const char *arg)
{
	int f = open(ko, O_RDONLY), r = syscall(SYS_finit_module, f, arg, 0) ? -errno : 0;

	close(f);
	return r;
}

static int plug_fake(int variant)
{
	char a[40];

	snprintf(a, sizeof a, "variant=%d nosensor=%d", variant, nosensor);
	return insmod(fake_ko, a);
}

static int rmmod(const char *n) { return syscall(SYS_delete_module, n, O_NONBLOCK) ? -errno : 0; }
static int load(void) { return insmod(driver_ko, ""); }
static int unload(void) { return rmmod("hid_touchbar_mac"); }

static void param(const char *module, const char *name, const char *v)
{
	char p[128];

	snprintf(p, sizeof p, "/sys/module/%s/parameters/%s", module, name);
	wr(p, v);
}

static long now(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static const int usages[13] = { 0x29, 0x3a, 0x3b, 0x3c, 0x3d, 0x3e, 0x3f, 0x40, 0x41, 0x42, 0x43, 0x44, 0x45 };

/* ---- the fake T1 ---- */

/* the last mode asked for; how (v: vendor request, c: HID's own) and how many requests were taken and refused */
static int lastmode(char *how, int *count, int *refused)
{
	static char b[1 << 17];
	int f = open(FAKE "log", O_RDONLY), n = 0, r, last = -1, c = 0, x = 0;
	unsigned t, val;
	char h = 0, w;

	if (f < 0)
		return -1;
	while ((r = read(f, b + n, sizeof b - 1 - n)) > 0)
		n += r;
	close(f);
	b[n] = 0;
	for (char *l = strtok(b, "\n"); l; l = strtok(NULL, "\n")) {
		if (sscanf(l, "%u %c %u", &t, &w, &val) != 3)
			continue;
		if (w == 'v' || w == 'c') {
			last = val;
			h = w;
			c++;
		} else if (w == 'x' || w == 'X') {
			x++;
		}
	}
	if (how)
		*how = h;
	if (count)
		*count = c;
	if (refused)
		*refused = x;
	return last;
}

static int requests(void) { int n = 0; lastmode(0, &n, 0); return n; }
static void clearlog(void) { wr(FAKE "log", "0"); }

/* 0, or 1 + the milliseconds it took */
static int waitmode(int m, int t)
{
	for (long from = now(); now() - from < t; ms(10))
		if (lastmode(0, 0, 0) == m)
			return now() - from + 1;
	return lastmode(0, 0, 0) == m ? t : 0;
}

static void plug(int on) { wr(FAKE "plug", on ? "1" : "0"); }
static int report(const void *b, int n) { return wrn(FAKE "key", b, n); }
static int bar(int usage) { unsigned char r[9] = { 1, 0, 0, usage }; return report(r, 9); }

/* until the driver has read every report */
static void settle(void)
{
	char b[20];

	for (int i = 0; i < 6000; i++, ms(10)) {
		rd(FAKE "pending", b, sizeof b);
		if (!atoi(b))
			return;
	}
}

static void usbpath(char *o, int size)
{
	DIR *d = opendir("/sys/bus/usb/devices");
	struct dirent *e;
	char p[300], b[20];

	*o = 0;
	while ((e = readdir(d))) {
		snprintf(p, sizeof p, "/sys/bus/usb/devices/%.200s/idProduct", e->d_name);
		rd(p, b, sizeof b);
		if (!strcmp(b, "8600"))
			snprintf(o, size, "/sys/bus/usb/devices/%.200s", e->d_name);
	}
	closedir(d);
}

/* the driver of the HID device on USB interface n: "none", or "" when there is no device */
static const char *drvof(int n)
{
	static char b[256];
	DIR *d = opendir("/sys/bus/hid/devices");
	struct dirent *e;
	char p[300], l[512], w[20];
	int r;

	b[0] = 0;
	snprintf(w, sizeof w, ":1.%d/", n);
	while (d && (e = readdir(d))) {
		if (!strstr(e->d_name, "05AC:8600"))
			continue;
		snprintf(p, sizeof p, "/sys/bus/hid/devices/%.200s", e->d_name);
		r = readlink(p, l, sizeof l - 1);
		l[r < 0 ? 0 : r] = 0;
		if (!strstr(l, w))
			continue;
		strcat(p, "/driver");
		r = readlink(p, l, sizeof l - 1);
		l[r < 0 ? 0 : r] = 0;
		snprintf(b, sizeof b, "%s", r < 0 ? "none" : strrchr(l, '/') + 1);
	}
	if (d)
		closedir(d);
	return b;
}

static int waitdrv(int n, const char *name)
{
	for (int i = 0; i < 500; i++, ms(10))
		if (!strcmp(drvof(n), name))
			return 1;
	return 0;
}

/* ---- input devices ---- */

static int evopen(const char *name)
{
	char p[40], n[128];
	int f;

	for (int i = 0; i < 64; i++) {
		snprintf(p, sizeof p, "/dev/input/event%d", i);
		f = open(p, O_RDWR | O_NONBLOCK);
		if (f < 0)
			continue;
		n[0] = 0;
		ioctl(f, EVIOCGNAME(sizeof n), n);
		if (!strcmp(n, name))
			return f;
		close(f);
	}
	return -1;
}

static int waitev(const char *name)
{
	int f = -1;

	for (int i = 0; i < 300 && f < 0; i++, ms(10))
		f = evopen(name);
	return f;
}

static void drain(int f)
{
	struct input_event e[64];

	while (read(f, e, sizeof e) > 0)
		;
}

/* the key events of the next t ms, each as code * 10 + value */
static int events(int f, int *o, int max, int t)
{
	long end = now() + t;
	struct input_event e;
	int n = 0;

	while (now() < end) {
		struct pollfd p = { f, POLLIN, 0 };

		if (poll(&p, 1, end - now()) <= 0)
			break;
		while (read(f, &e, sizeof e) == sizeof e)
			if (e.type == EV_KEY && n < max)
				o[n++] = e.code * 10 + e.value;
		if (p.revents & (POLLHUP | POLLERR))
			break;
	}
	return n;
}

/* waits for one key event, and a little longer for one too many */
static int event1(int f, int *o)
{
	struct pollfd p = { f, POLLIN, 0 };
	int n = 0;

	for (long end = now() + 2000; !n && now() < end; ) {
		poll(&p, 1, end - now());
		n = events(f, o, 8, 20);
	}
	return n;
}

/* touches a key of the bar: the code that is pressed and let go, or a negative number for anything else */
static int touch(int f, int usage)
{
	int a[8], b[8], na, nb;

	drain(f);
	bar(usage);
	na = event1(f, a);
	bar(0);
	nb = event1(f, b);
	if (na == 1 && nb == 1 && a[0] / 10 == b[0] / 10 && a[0] % 10 == 1 && b[0] % 10 == 0)
		return a[0] / 10;
	return -(na * 10 + nb) - 1;
}

static const int fkeys[13] = { KEY_ESC, KEY_F1, KEY_F2, KEY_F3, KEY_F4, KEY_F5, KEY_F6, KEY_F7, KEY_F8, KEY_F9,
			       KEY_F10, KEY_F11, KEY_F12 };
static const int special[13] = { KEY_ESC, KEY_BRIGHTNESSDOWN, KEY_BRIGHTNESSUP, KEY_F3, KEY_F4, KEY_KBDILLUMDOWN,
				 KEY_KBDILLUMUP, KEY_PREVIOUSSONG, KEY_PLAYPAUSE, KEY_NEXTSONG, KEY_MUTE,
				 KEY_VOLUMEDOWN, KEY_VOLUMEUP };

static int keys(int f, const int *want)
{
	int wrong = 0;

	for (int i = 0; i < 13; i++) {
		int got = touch(f, usages[i]);

		if (got != want[i]) {
			printf("     usage %#x: got %d, wanted %d\n", usages[i], got, want[i]);
			wrong++;
		}
	}
	return !wrong;
}

/* opens the bar and tries its keys */
static int barkeys(const int *want)
{
	int f = waitev(NAME), r = f >= 0 && keys(f, want);

	close(f);
	return r;
}

static int internal(int keyboard)
{
	struct uinput_setup s = { .id = { .bustype = BUS_SPI, .vendor = keyboard ? 0 : 0x6cb } };
	struct uinput_abs_setup a = { .code = ABS_X, .absinfo = { .maximum = 1000 } };
	int f = open("/dev/uinput", O_RDWR);

	strcpy(s.name, keyboard ? "Apple SPI Keyboard" : "Apple SPI Touchpad");
	ioctl(f, UI_SET_EVBIT, EV_KEY);
	if (keyboard) {
		for (int k = 1; k < 120; k++)
			ioctl(f, UI_SET_KEYBIT, k);
		ioctl(f, UI_SET_KEYBIT, KEY_FN);
	} else {
		ioctl(f, UI_SET_KEYBIT, BTN_TOUCH);
		ioctl(f, UI_SET_KEYBIT, BTN_LEFT);
		ioctl(f, UI_SET_EVBIT, EV_ABS);
		ioctl(f, UI_ABS_SETUP, &a);
		a.code = ABS_Y;
		ioctl(f, UI_ABS_SETUP, &a);
	}
	ioctl(f, UI_DEV_SETUP, &s);
	if (ioctl(f, UI_DEV_CREATE))
		perror("uinput");
	return f;
}

static void send(int f, int type, int code, int v)
{
	struct input_event e[2] = { { .type = type, .code = code, .value = v }, { .type = EV_SYN } };

	if (write(f, e, sizeof e) < 0)
		perror("uinput");
}

static void fn(int v) { send(kbd, EV_KEY, KEY_FN, v); }
static int fnto(int v, int mode, int t) { fn(v); return waitmode(mode, t); }
static int fnworks(void) { clearlog(); return fnto(1, FN, 3000) && fnto(0, SPECIAL, 3000); }

static void start(void)
{
	clearlog();
	load();
	waitmode(SPECIAL, 5000);
}

static void stop(void)
{
	unload();
	waitdrv(2, "hid-generic");
}

/* ---- the groups ---- */

static void t_idle(int bar_fd, int grab_kbd, int grab_tpd)
{
	int t, worst = 0;

	param("hid_touchbar_mac", "idle_off", "2");
	ok(waitmode(OFF, 5000), "off after idle_off seconds, the keyboard taken by a desktop");
	ms(300);
	ok(lastmode(0, 0, 0) == OFF, "and it stays off");
	send(kbd, EV_KEY, KEY_A, 1);
	ms(300);
	send(kbd, EV_KEY, KEY_A, 0);
	ok(waitmode(SPECIAL, 600), "a key turns it on");
	waitmode(OFF, 5000);
	send(tpd, EV_KEY, BTN_TOUCH, 1);
	t = waitmode(SPECIAL, 1000);
	send(tpd, EV_KEY, BTN_TOUCH, 0);
	ok(t, "a finger on the trackpad turns it on");
	waitmode(OFF, 5000);
	send(tpd, EV_ABS, ABS_X, 950 + rand() % 40);
	ok(waitmode(SPECIAL, 600), "a movement on the trackpad turns it on");

	ioctl(grab_kbd, EVIOCGRAB, 0);
	ioctl(grab_tpd, EVIOCGRAB, 0);
	ioctl(bar_fd, EVIOCGRAB, 0);
	ms(1200);
	ok(waitmode(OFF, 5000), "off again, nothing taken");
	send(kbd, EV_KEY, KEY_A, 1);
	t = waitmode(SPECIAL, 1000);
	send(kbd, EV_KEY, KEY_A, 0);
	ok(t && t < 150, "a key turns it on in %d ms", t);
	waitmode(OFF, 5000);
	send(tpd, EV_ABS, ABS_X, 5 + rand() % 900);
	t = waitmode(SPECIAL, 1000);
	ok(t && t < 150, "a movement on the trackpad turns it on in %d ms", t);

	/* the key comes while the driver is still telling the T1 to go off */
	param("hid_touchbar_mac", "idle_off", "1");
	for (int i = 0; i < 15; i++) {
		while (lastmode(0, 0, 0) != OFF)
			usleep(200);
		usleep(i * 50);
		send(kbd, EV_KEY, KEY_A, 1);
		t = waitmode(SPECIAL, 2500);
		send(kbd, EV_KEY, KEY_A, 0);
		worst = !t || worst < 0 ? -1 : t > worst ? t : worst;
	}
	ok(worst > 0 && worst < 400, "15 keys just as it goes off: on again in %d ms at most", worst);

	param("hid_touchbar_mac", "idle_off", "4294967295");
	ms(1500);
	ok(lastmode(0, 0, 0) == SPECIAL, "a huge idle_off doesn't turn it off");
	param("hid_touchbar_mac", "idle_off", "0");
	ms(1500);
	ok(lastmode(0, 0, 0) == SPECIAL, "nor 0");
	param("hid_touchbar_mac", "idle_off", "300");
}

static void t_light(void)
{
	char p[200], b[64];

	if (nosensor)
		return;
	for (int i = 0; i < 9; i++) {
		snprintf(p, sizeof p, "/sys/bus/iio/devices/iio:device%d/name", i);
		if (rd(p, b, sizeof b) <= 0 || strcmp(b, "als"))
			continue;
		snprintf(p, sizeof p, "/sys/bus/iio/devices/iio:device%d/in_illuminance_raw", i);
		rd(p, b, sizeof b);
		ok(atoi(b) == 21, "the light sensor works beside it (reads %s)", b);
		return;
	}
	ok(0, "no light sensor");
}

static void t_basic(char form)
{
	unsigned long k[KEY_CNT / (8 * sizeof(long)) + 1] = { 0 };
	unsigned char mods[9] = { 1, 0xff }, letters[9] = { 1, 0, 0, 4, 5, 6 };
	static const int need[] = { KEY_A, KEY_ENTER, KEY_ESC, KEY_F12, KEY_VOLUMEUP, KEY_BRIGHTNESSDOWN };
	int o[64], f, g, g2, n, r, t, all = 1;
	char how;

	ok(waitdrv(2, "hid-generic"), "without the driver, the keyboard interface is hid-generic's");
	ok(nosensor || waitdrv(3, "hid-sensor-hub"), "without the driver, the light sensor's is hid-sensor-hub's");
	clearlog();
	r = load();
	ok(r == 0, "the driver loads (%d)", r);
	ok(waitdrv(2, OURS), "it takes the keyboard interface at once, without unplugging");
	ok(nosensor || !strcmp(drvof(3), "hid-sensor-hub"), "it leaves the light sensor's alone (%s)", drvof(3));
	ok(waitmode(SPECIAL, 5000), "the bar shows the special keys");
	lastmode(&how, &n, 0);
	ok(how == form && n == 1, "with one request, form %c (%d)", how, n);

	f = waitev(NAME);
	ioctl(f, EVIOCGBIT(EV_KEY, sizeof k), k);
	for (unsigned i = 0; i < sizeof need / sizeof *need; i++)
		all &= k[need[i] / (8 * sizeof(long))] >> (need[i] % (8 * sizeof(long))) & 1;
	ok(all, "it announces letters (lord-server takes it for a keyboard) and the special keys");
	ok(keys(f, special), "Escape and the special keys come out right");
	drain(f);
	report(mods, 9);
	bar(0);
	settle();
	ok(events(f, o, 64, 80) == 0, "modifiers nobody pressed are dropped");
	report(letters, 9);
	bar(0);
	settle();
	ok(events(f, o, 64, 80) == 0, "letters from the bar are dropped");

	t = fnto(1, FN, 1500);
	ok(t && t < 200, "Fn held: F1-F12 after %d ms", t);
	ms(20);
	ok(keys(f, fkeys), "with Fn, Escape and F1-F12 come out right");
	t = fnto(0, SPECIAL, 1500);
	ok(t && t < 200, "Fn let go: special keys after %d ms", t);

	g = evopen("Apple SPI Keyboard");
	g2 = evopen("Apple SPI Touchpad");
	ok(ioctl(g, EVIOCGRAB, 1) == 0, "a desktop takes the keyboard for itself, as lord-server does");
	ms(1200);
	t = fnto(1, FN, 1500);
	ok(t && t < 250, "Fn held: F1-F12 after %d ms", t);
	t = fnto(0, SPECIAL, 1500);
	ok(t && t < 250, "Fn let go: special keys after %d ms", t);
	ioctl(g2, EVIOCGRAB, 1);
	ioctl(f, EVIOCGRAB, 1);
	ms(200);
	ok(keys(f, special), "its keys come out right, taken as well");

	drain(f);
	bar(0x3e);
	ms(60);
	clearlog();
	fn(1);
	ms(400);
	ok(requests() == 0, "the key under a finger doesn't change");
	bar(0);
	ok(waitmode(FN, 500), "it changes when the finger leaves");
	n = events(f, o, 64, 60);
	all = n >= 2;		/* press, repeats while held, let go */
	for (int i = 0; i < n; i++)
		all &= o[i] == KEY_KBDILLUMDOWN * 10 + (i == 0 ? 1 : i == n - 1 ? 0 : 2);
	ok(all, "and it is let go under the name it was pressed with");
	fnto(0, SPECIAL, 1000);

	t_idle(f, g, g2);
	close(g);
	close(g2);

	param("hid_touchbar_mac", "fkeys_first", "1");
	ok(waitmode(FN, 2500), "fkeys_first: F1-F12 first");
	ok(fnto(1, SPECIAL, 1000), "fkeys_first: the special keys with Fn");
	fnto(0, FN, 1000);
	param("hid_touchbar_mac", "fkeys_first", "0");
	waitmode(SPECIAL, 2500);
	ms(300);
	clearlog();
	ms(3000);
	ok(requests() == 0, "nothing is sent while nothing changes");
	t_light();
	close(f);

	clearlog();
	r = unload();
	ok(r == 0, "it unloads (%d)", r);
	ok(lastmode(0, 0, 0) == OFF, "the bar is left dark");
	ok(waitdrv(2, "hid-generic"), "hid-generic has the interface back");
	ok(barkeys(fkeys), "and the bar's keys are F1-F12, as before the driver");
}

/*
 * Fn at 300 random moments, some while the driver is still talking to the T1. A slow answer counts when the VM itself
 * wasn't late: "late" is how much longer than asked for its sleeps took meanwhile.
 */
static void t_latency(void)
{
	int slow = 0, worst = 0, on = 0;
	long from, t, late, s;

	start();
	srand(11);
	for (int i = 0; i < 300; i++) {
		usleep(rand() % (i % 3 ? 5000 : 300000));
		if (i & 1) {	/* the bar was touched just before */
			bar(usages[i % 13]);
			usleep(rand() % 3000);
			bar(0);
		}
		clearlog();
		on = !on;
		from = now();
		fn(on);
		late = 0;
		while (lastmode(0, 0, 0) != (on ? FN : SPECIAL) && now() - from < 3000) {
			s = now();
			usleep(1000);
			if (now() - s - 1 > late)
				late = now() - s - 1;
		}
		t = now() - from;
		if (t > worst)
			worst = t;
		if (t > 60)
			printf("     change %d took %ld ms; the VM was up to %ld ms late\n", i, t, late);
		if (t > 60 && late < t / 3)
			slow++;
	}
	fn(0);
	ok(!slow, "Fn 300 times at random moments: %d slow answers of the driver's (longest %d ms)", slow, worst);
	stop();
}

static void t_stall(void)
{
	const char *first, *other;
	char how, how2;
	int x;

	start();
	lastmode(&how, 0, 0);
	first = how == 'v' ? "stall_vendor" : "stall_class";
	other = how == 'v' ? "stall_class" : "stall_vendor";
	param("faket1", first, "3");
	ok(fnto(1, FN, 1000), "three stalls in a row are tried again");
	fnto(0, SPECIAL, 1000);
	param("faket1", first, "-1");
	ok(fnto(1, FN, 1500), "a T1 that never takes the first form gets the other");
	lastmode(&how2, 0, 0);
	ok(how2 != how, "the other form (%c)", how2);
	fnto(0, SPECIAL, 1000);
	param("faket1", other, "-1");
	clearlog();
	fn(1);
	ms(300);
	for (int i = 0; i < 300; i++, ms(3))
		send(tpd, EV_ABS, ABS_X, i);
	lastmode(0, 0, &x);
	ok(x > 0 && x <= 40, "refused both ways: %d tries, not one per event", x);
	param("faket1", first, "0");
	param("faket1", other, "0");
	ok(waitmode(FN, 20000), "it recovers when the T1 answers");
	fnto(0, SPECIAL, 1000);
	stop();
}

static void t_malformed(void)
{
	static const unsigned char s[][4] = { { 1 }, { 2, 1 }, { 0 }, { 0xff, 1, 1, 1 }, { 1, 0xff, 0xff, 0xff } };
	unsigned char r[64];

	start();
	for (int i = 0; i < 5; i++)
		for (int l = 1; l <= 4; l++, ms(8))
			report(s[i], l);
	memset(r, 0xff, sizeof r);
	r[0] = 1;
	report(r, 9);
	report(r, 64);
	memset(r + 1, 0x29, 63);
	report(r, 64);
	srand(7);
	for (int i = 0; i < 4000; i++) {
		for (int j = 0; j < 64; j++)
			r[j] = rand() % 3 ? usages[rand() % 13] : rand();
		if (rand() % 4)
			r[0] = 1;
		report(r, rand() % 65);
		if (i % 5 == 0)
			ms(1);
		if (i % 50 == 0)
			fn(i / 50 & 1);
	}
	settle();
	fn(0);
	bar(0);
	settle();
	ms(300);
	ok(barkeys(special), "4000 random reports later the bar's keys are right");
	ok(fnworks(), "and Fn works");
	stop();
}

static pid_t busy(int touches)
{
	pid_t p = fork();

	for (int i = 0; !p; i++, usleep(rand() % 3000)) {
		fn(i & 1);
		send(tpd, EV_ABS, ABS_X, i % 1000);
		bar(i & 1 ? touches : 0);
	}
	return p;
}

static void idle(pid_t p)
{
	kill(p, SIGKILL);
	waitpid(p, 0, 0);
	fn(0);
	bar(0);
	settle();
}

static void t_unplug(void)
{
	char u[260], q[330], b[64];
	int f, r, e = 0, bus;
	pid_t p;

	start();
	srand(3);
	p = busy(0x3e);
	for (int i = 0; i < 40; i++) {
		ms(rand() % 200);
		plug(0);
		ms(20 + rand() % 60);
		plug(1);
		if (i % 3)
			ms(rand() % 500);
	}
	idle(p);
	ok(waitdrv(2, OURS), "40 unplugs while Fn and keys go on: it is there again");
	ms(500);
	ok(fnworks(), "and works");
	p = busy(0x29);
	for (int i = 0; i < 25; i++) {
		ms(rand() % 150);
		e += !!unload();
		ms(rand() % 60);
		e += !!load();
	}
	idle(p);
	ok(!e, "25 unloads and loads under the same (%d refused)", e);
	ms(1000);
	ok(fnworks(), "and works");
	for (int i = 0; i < 25; i++, ms(rand() % 130)) {
		ioctl(kbd, UI_DEV_DESTROY);
		close(kbd);
		if (i & 1) {
			ioctl(tpd, UI_DEV_DESTROY);
			close(tpd);
			tpd = internal(0);
		}
		kbd = internal(1);
		fn(i & 1);
	}
	fn(0);
	ms(300);
	ok(fnworks(), "25 times without the internal keyboard and back: Fn works");
	f = internal(1);
	ms(100);
	ok(fnworks(), "a second SPI keyboard is ignored");
	ioctl(f, UI_DEV_DESTROY);
	close(f);

	usbpath(u, sizeof u);
	snprintf(q, sizeof q, "%s/busnum", u);
	rd(q, b, sizeof b);
	bus = atoi(b);
	snprintf(q, sizeof q, "%s/devnum", u);
	rd(q, b, sizeof b);
	snprintf(q, sizeof q, "/dev/bus/usb/%03d/%03d", bus, atoi(b));
	f = open(q, O_RDWR);
	r = ioctl(f, USBDEVFS_RESET, 0);
	close(f);
	ms(800);
	ok(r == 0 && fnworks(), "it works after a USB reset");
	snprintf(q, sizeof q, "%s/bConfigurationValue", u);
	wr(q, "0");
	ms(300);
	ok(!strcmp(drvof(2), ""), "switched off, as usbmuxd's rule leaves it: no bar");
	wr(q, "1");
	ok(waitdrv(2, OURS), "switched on again: the bar is back");
	ms(500);
	ok(fnworks(), "and works");
	stop();
}

static void t_autosuspend(void)
{
	char u[260], p[330], b[64];

	usbpath(u, sizeof u);
	snprintf(p, sizeof p, "%s/power/autosuspend_delay_ms", u);
	wr(p, "0");
	snprintf(p, sizeof p, "%s/power/control", u);
	wr(p, "auto");
	start();
	ms(2500);
	snprintf(p, sizeof p, "%s/power/runtime_status", u);
	rd(p, b, sizeof b);
	ok(!strcmp(b, "active"), "with autosuspend on, the T1 stays awake while the driver has it (%s)", b);
	ok(fnworks(), "and the bar works");
	stop();
	snprintf(p, sizeof p, "%s/power/control", u);
	wr(p, "on");
}

static int nap(const char *how)
{
	int r;

	wr("/sys/power/mem_sleep", how);
	wr("/sys/class/rtc/rtc0/wakealarm", "0");
	wr("/sys/class/rtc/rtc0/wakealarm", "+4");
	printf("SLEEP-NOW\n");
	fflush(stdout);
	ms(200);
	r = wr("/sys/power/state", "mem");
	return r;
}

/* every device suspended and resumed, the computer not */
static void t_pmtest(const char *what)
{
	int r;

	wr("/sys/power/pm_test", "devices");
	clearlog();
	r = wr("/sys/power/state", "mem");
	wr("/sys/power/pm_test", "none");
	ok(r == 0 && waitmode(SPECIAL, 4000), "%s: the bar is back (%d)", what, r);
}

static void t_sleep(void)
{
	int r;

	start();
	t_pmtest("devices suspended and resumed");
	ok(requests() == 2, "it was turned off before (%d requests)", requests());
	ok(barkeys(special), "its keys are right");
	wr("/sys/module/usbcore/parameters/quirks", "05ac:8600:b");
	plug(0);
	ms(300);
	plug(1);
	waitdrv(2, OURS);
	waitmode(SPECIAL, 3000);
	ms(300);
	t_pmtest("the same with a reset on resume");
	ok(barkeys(special), "its keys are right");
	wr("/sys/module/usbcore/parameters/quirks", "");

	clearlog();
	r = nap("s2idle");
	ok(r == 0 && waitmode(SPECIAL, 6000), "suspend to idle: the bar is back (%d)", r);
	for (int i = 0; i < 3; i++) {
		clearlog();
		r = nap("deep");
		ok(r == 0 && waitmode(SPECIAL, 6000), "suspend to RAM: the bar is back (%d)", r);
		ms(2500);
		/* off, on, and on again after the ACPI call, or only after it */
		ok(requests() == 2 || requests() == 3, "off and on (%d requests)", requests());
	}
	ok(barkeys(special), "its keys are right");
	/* the kernel says a sleep ended though it was given up at once: the T1 must be left alone */
	wr("/sys/power/pm_test", "freezer");
	clearlog();
	r = wr("/sys/power/state", "mem");
	wr("/sys/power/pm_test", "none");
	ms(2500);
	ok(r == 0 && requests() == 0, "a sleep given up before it began: nothing is sent (%d requests)", requests());
	param("hid_touchbar_mac", "wake_after_sleep", "0");
	clearlog();
	r = nap("deep");
	ok(r == 0 && waitmode(SPECIAL, 6000), "suspend to RAM with wake_after_sleep=0 (%d)", r);
	ms(2500);
	ok(requests() == 2, "only off and on (%d requests)", requests());
	stop();
}

/* a device that only says it is a T1 */
static void t_impostor(void)
{
	static const unsigned char desc[] = {
		0x05, 1, 0x09, 6, 0xa1, 1, 0x85, 1, 0x05, 7, 0x19, 0, 0x2a, 0xff, 0, 0x15, 0, 0x26, 0xff, 0, 0x95, 8,
		0x75, 8, 0x81, 0, 0x85, 2, 0x06, 0xff, 0, 0x09, 4, 0x15, 0, 0x26, 0xff, 0, 0x75, 8, 0x95, 1, 0x91, 2,
		0xc0 };
	struct uhid_event e = { .type = UHID_CREATE2 };
	int f, g, o[8];

	f = open("/dev/uhid", O_RDWR);
	strcpy((char *)e.u.create2.name, "impostor");
	memcpy(e.u.create2.rd_data, desc, sizeof desc);
	e.u.create2.rd_size = sizeof desc;
	e.u.create2.bus = BUS_USB;
	e.u.create2.vendor = 0x5ac;
	e.u.create2.product = 0x8600;
	if (write(f, &e, sizeof e) < 0)
		perror("uhid");
	g = waitev("impostor");
	ms(3000);
	ok(g >= 0, "a device made up with uhid under the T1's id is a plain keyboard");
	memset(&e, 0, sizeof e);
	e.type = UHID_INPUT2;
	e.u.input2.size = 9;
	e.u.input2.data[0] = 1;
	e.u.input2.data[3] = 0x29;
	if (write(f, &e, sizeof e) < 0)
		perror("uhid");
	ok(events(g, o, 8, 100) == 1 && o[0] == KEY_ESC * 10 + 1, "and types");
	close(g);
	close(f);
	ms(200);
}

/* a T1 that isn't what the driver knows */
static void t_variants(void)
{
	static const char *what[] = { "", "no mode field", "a 16-bit mode", "the mode not first", "no report number",
				      "a broken descriptor" };
	int f, key;

	rmmod("faket1");
	ms(200);
	load();
	for (int v = 1; v <= 5; v++) {
		plug_fake(v);
		ms(1200);
		f = evopen(NAME);
		key = f >= 0 && v == 1 ? touch(f, 0x29) : KEY_ESC;
		ok(requests() == 0 && key == KEY_ESC && (v == 5 || f >= 0),
		   "%s: nothing is sent, it stays a plain keyboard", what[v]);
		close(f);
		fn(1);
		ms(50);
		fn(0);
		if (v == 1) {
			wr("/sys/power/pm_test", "devices");
			wr("/sys/power/state", "mem");
			wr("/sys/power/pm_test", "none");
		}
		if (v & 1) {
			unload();
			load();
		}
		rmmod("faket1");
		ms(200);
	}

	t_impostor();
	ok(unload() == 0, "it unloads");
	plug_fake(0);
	waitdrv(2, "hid-generic");
}

/* the kernel's own drivers alone, to see what they do without ours */
static void t_alone(void)
{
	ok(waitdrv(3, "hid-sensor-hub"), "the light sensor's interface is hid-sensor-hub's");
	t_light();
	plug(0);
	ms(500);
	plug(1);
	ok(waitdrv(3, "hid-sensor-hub"), "and after unplugging it");
	rmmod("faket1");
	ms(500);
	plug_fake(0);
}

/* the n-th memory request of loading fails, for each n */
static void t_fail(void)
{
	int refused = 0, loaded = 0, s, f, r;
	char b[20];
	pid_t p;

	if (access("/proc/self/fail-nth", F_OK)) {
		printf("     skipped: this kernel can't make memory requests fail (CONFIG_FAULT_INJECTION)\n");
		return;
	}
	wr("/sys/kernel/debug/failslab/ignore-gfp-wait", "0");
	wr("/sys/kernel/debug/failslab/verbose", "0");
	for (int i = 1; i <= 220; i++) {
		clearlog();
		p = fork();
		if (!p) {
			f = open("/proc/thread-self/fail-nth", O_WRONLY);
			snprintf(b, sizeof b, "%d", i);
			if (write(f, b, strlen(b)) < 0)
				_exit(2);
			_exit(load() ? 1 : 0);
		}
		waitpid(p, &s, 0);
		if (WEXITSTATUS(s)) {
			refused++;
		} else {
			loaded++;
			/* a volume key reaches the input device, or there is none to reach */
			if (waitmode(SPECIAL, 300))
				bar(0x45);
			bar(0);
			ms(20);
			if (unload())
				printf("     unload %d refused\n", i);
		}
	}
	r = load();
	ok(r == 0 && waitdrv(2, OURS), "a memory failure at each of the first 220 requests of loading (%d refused, "
	   "%d loaded): afterwards it loads", refused, loaded);
	ok(fnworks(), "and works");
	stop();
}

static void t_other(void)
{
	int r;

	waitdrv(2, "hid-generic");
	clearlog();
	r = load();
	ok(r == -ENODEV, "on another computer it doesn't load (%d)", r);
	ok(!strcmp(drvof(2), "hid-generic") && !strcmp(drvof(3), "hid-sensor-hub"), "nothing changes: %s", drvof(2));
	ms(500);
	ok(requests() == 0 && barkeys(fkeys), "nothing is sent, the keys are as they were");
}

/* the module comes from the installed package, through udev */
static void t_installed(void)
{
	ok(waitdrv(2, OURS), "plugging it in loads the driver by itself (%s)", drvof(2));
	ok(waitdrv(3, "hid-sensor-hub"), "the light sensor's interface is the kernel's own driver's (%s)", drvof(3));
	ok(waitmode(SPECIAL, 5000), "the bar shows the special keys");
	ok(barkeys(special), "its keys are right");
	ok(fnworks(), "Fn works");
}

int main(int c, char **v)
{
	int r;

	if (c < 4) {
		fprintf(stderr, "usage: t1test <hid-touchbar-mac.ko> <faket1.ko> <group> ...\n");
		return 2;
	}
	driver_ko = v[1];
	fake_ko = v[2];
	kbd = internal(1);
	tpd = internal(0);
	nosensor = !!getenv("NOSENSOR");
	if (strcmp(fake_ko, "none")) {
		r = plug_fake(0);
		ok(r == 0, "the fake T1 is plugged in (%d)", r);
	}
	ms(1000);
	for (int i = 3; i < c; i++) {
		printf("-- %s\n", v[i]);
		fflush(stdout);
		if (!strcmp(v[i], "basic-v"))
			t_basic('v');
		else if (!strcmp(v[i], "basic-c"))
			t_basic('c');
		else if (!strcmp(v[i], "latency"))
			t_latency();
		else if (!strcmp(v[i], "stall"))
			t_stall();
		else if (!strcmp(v[i], "malformed"))
			t_malformed();
		else if (!strcmp(v[i], "unplug"))
			t_unplug();
		else if (!strcmp(v[i], "autosuspend"))
			t_autosuspend();
		else if (!strcmp(v[i], "sleep"))
			t_sleep();
		else if (!strcmp(v[i], "variants"))
			t_variants();
		else if (!strcmp(v[i], "fail"))
			t_fail();
		else if (!strcmp(v[i], "other"))
			t_other();
		else if (!strcmp(v[i], "impostor"))
			t_impostor();
		else if (!strcmp(v[i], "alone"))
			t_alone();
		else if (!strcmp(v[i], "installed"))
			t_installed();
		else
			ok(0, "no such group: %s", v[i]);
	}
	printf("RESULT %d passed, %d failed\n", good, bad);
	return bad != 0;
}
