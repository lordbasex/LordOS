/*
 * mac_audio12_test.c — the parts of lordos-mac-audio12 that need no hardware (drivers/mac/audio12/cs4208-mac.h, the very
 * file the driver is built from): which Mac, which coefficients, and that no sample can come out above half of full scale.
 *   cc -O2 -Wall -Wextra -o build/mac-audio12-test tests/mac_audio12_test.c -lm && build/mac-audio12-test    (from server/)
 */
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef int16_t s16; typedef int32_t s32; typedef int64_t s64;
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define min_t(t, a, b) ((t)(a) < (t)(b) ? (t)(a) : (t)(b))
#define max_t(t, a, b) ((t)(a) > (t)(b) ? (t)(a) : (t)(b))
#define clamp(v, lo, hi) ((v) < (lo) ? (lo) : (v) > (hi) ? (hi) : (v))
static inline s64 div_s64(s64 a, s32 b) { return a / b; }
#include "../../drivers/mac/audio12/cs4208-mac.h"

static int fails;
static void check(const char *what, bool ok)
{
	printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok)
		fails++;
}

static const char *mac(u32 vendor, u32 ssid, const char *product)
{
	const struct cs4208_mac *m = cs4208_mac_find(vendor, ssid, product);

	return m ? m->product : "none";
}

/* the largest sample that comes out of @n frames; @make gives channel c of frame i */
static int peak(struct cs4208_spk_dsp *d, u32 gain, bool mirror, int n, s16 (*make)(int i, int c), int *others)
{
	int i, c, p = 0;
	s16 f[4];

	*others = 0;
	for (i = 0; i < n; i++) {
		for (c = 0; c < 4; c++)
			f[c] = make(i, c);
		cs4208_spk_frame(d, gain, mirror, f);
		for (c = 0; c < 4; c++)
			p = max_t(int, p, abs(f[c]));
		if (mirror ? f[2] != f[0] || f[3] != f[1] : f[2] || f[3])
			(*others)++;
	}
	return p;
}

static s16 square(int i, int c) { (void)c; return i / 50 % 2 ? 32767 : -32768; }
static s16 nyquist(int i, int c) { (void)c; return i % 2 ? 32767 : -32768; }
static s16 noise(int i, int c) { (void)i; (void)c; return rand(); }
static s16 dc(int i, int c) { (void)i; (void)c; return 32767; }
static s16 silence(int i, int c) { (void)i; (void)c; return 0; }
static s16 steps(int i, int c) { (void)c; return i / 4000 % 3 == 0 ? -32768 : i / 4000 % 3 == 1 ? 32767 : 0; }
static s16 sine1k(int i, int c) { (void)c; return lrint(32767 * sin(2 * M_PI * 1000 * i / 44100)); }

int main(void)
{
	static s16 (*const signals[])(int, int) = { square, nyquist, noise, dc, steps, sine1k };
	struct cs4208_spk_dsp d;
	u16 coefs[5];
	int i, k, p, worst = 0, others, bad = 0;
	double got, want;

	puts("which Mac:");
	check("8,1 by its chip", !strcmp(mac(0x10134208, 0x106b6400, "MacBook8,1"), "MacBook8,1"));
	check("9,1 by its chip", !strcmp(mac(0x10134208, 0x106b6500, "MacBook9,1"), "MacBook9,1"));
	check("10,1 by its chip", !strcmp(mac(0x10134208, 0x106b6600, "MacBook10,1"), "MacBook10,1"));
	check("the chip decides when the two disagree", !strcmp(mac(0x10134208, 0x106b6500, "MacBook8,1"), "MacBook9,1"));
	check("a lost id: the name decides", !strcmp(mac(0x10134208, 0x10134208, "MacBook10,1"), "MacBook10,1"));
	check("a lost id on another Mac: none", !strcmp(mac(0x10134208, 0x10134208, "MacBookPro11,2"), "none"));
	check("no name: none", !strcmp(mac(0x10134208, 0x10134208, NULL), "none"));
	check("another Mac's CS4208: none", !strcmp(mac(0x10134208, 0x106b7b00, "MacBookPro12,1"), "none"));
	check("another Mac's CS4208, whatever the name: none", !strcmp(mac(0x10134208, 0x106b7b00, "MacBook8,1"), "none"));
	check("another chip: none", !strcmp(mac(0x10ec0256, 0x106b6400, "MacBook8,1"), "none"));

	puts("the serial port:");
	for (i = 0; i < 5; i++)
		coefs[i] = cs4208_port_coefs[i].val;
	check("the known values are not taken for lost", !cs4208_port_is_lost(coefs));
	coefs[2] = 0x9f9f;
	check("0x9f9f is lost", cs4208_port_is_lost(coefs));
	coefs[2] = 0x0c04; coefs[0] = 0;
	check("no clock master is lost", cs4208_port_is_lost(coefs));
	coefs[0] = 0xffff;
	check("a chip that doesn't answer is lost", cs4208_port_is_lost(coefs));
	for (i = 0, k = 0; i < (int)ARRAY_SIZE(cs4208_macs); i++)
		k += cs4208_macs[i].clear_1f && strcmp(cs4208_macs[i].product, "MacBook8,1");
	check("coefficient 0x1f is written on the 8,1 only", k == 0);

	puts("the volume table:");
	check("0 is silence, the top is the cap", cs4208_spk_gain[0] == 0 && cs4208_spk_gain[CS4208_SPK_VOL_MAX] == CS4208_SPK_CAP);
	check("the cap is 6 dB under full scale", CS4208_SPK_CAP * 2 == 32768);
	for (i = 1; i <= CS4208_SPK_VOL_MAX; i++) {
		want = CS4208_SPK_CAP * pow(10, (i - CS4208_SPK_VOL_MAX) / 20.0);
		bad += cs4208_spk_gain[i] <= cs4208_spk_gain[i - 1] || fabs(cs4208_spk_gain[i] - want) > 0.51;
	}
	check("1 dB a step, always rising", !bad);
	check("it starts 20 dB under the cap", CS4208_SPK_VOL_MAX - CS4208_SPK_VOL_START == 20);

	puts("samples:");
	for (k = 0; k < (int)ARRAY_SIZE(signals); k++)
		for (i = 0; i <= CS4208_SPK_VOL_MAX; i++) {
			memset(&d, 0, sizeof(d));
			p = peak(&d, cs4208_spk_gain[i], i & 1, 44100, signals[k], &others);
			worst = max_t(int, worst, p);
			bad += others || p > cs4208_spk_gain[i] + 1;
		}
	printf("       worst sample of %d signals at %d volumes: %d\n", (int)ARRAY_SIZE(signals), CS4208_SPK_VOL_MAX + 1, worst);
	check("nothing above half of full scale, nor above its own volume", !bad && worst <= CS4208_SPK_CAP);
	memset(&d, 0, sizeof(d));
	check("an absurd target volume is still cut", peak(&d, 0xffffffff, true, 44100, square, &others) <= CS4208_SPK_CAP && !others);
	memset(&d, 0xff, sizeof(d)); d.gain = 0x7fffffff;
	p = peak(&d, 0x7fffffff, true, 44100, noise, &others);
	check("garbage in the state is still cut", p <= CS4208_SPK_CAP);
	memset(&d, 0, sizeof(d));
	peak(&d, CS4208_SPK_CAP, false, 44100, dc, &others);
	p = peak(&d, CS4208_SPK_CAP, false, 100, dc, &others);
	check("a steady level is gone after a second", p <= 1);
	memset(&d, 0, sizeof(d));
	p = peak(&d, CS4208_SPK_CAP, false, 10, sine1k, &others);
	check("it starts from silence, without a jump", p < 200);
	peak(&d, CS4208_SPK_CAP, false, 44100, sine1k, &others);
	got = 20 * log10(peak(&d, CS4208_SPK_CAP, false, 4410, sine1k, &others) / 32768.0);
	printf("       1 kHz at full scale and full volume comes out at %.2f dB\n", got);
	check("1 kHz loses the 6 dB and nothing else", fabs(got + 6.02) < 0.1);
	peak(&d, CS4208_SPK_CAP, false, 88200, silence, &others);
	check("silence is silence", peak(&d, CS4208_SPK_CAP, false, 100, silence, &others) == 0);

	printf(fails ? "mac-audio12-test: %d failed\n" : "mac-audio12-test: all passed\n", fails);
	return !!fails;
}
