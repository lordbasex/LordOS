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
#define clamp_t(t, v, lo, hi) ((t)clamp((t)(v), (t)(lo), (t)(hi)))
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
	int i, j, k, p, worst = 0, others, bad = 0;
	double got, want, w, n, h[4000], x1, x2, y1, y2, sum;
	s32 top;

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
	for (i = 0; i < 5; i++) {
		static const u16 unset[] = { 0, 0xfbaa, 0x9f9f, 0x9f9f, 0x0014 };

		coefs[i] = unset[i];
		bad += !cs4208_port_is_lost(coefs);
		coefs[i] = 0xffff;
		bad += !cs4208_port_is_lost(coefs);
		coefs[i] = cs4208_port_coefs[i].val;
	}
	check("any one of the five not set up, or not answering, is lost", !bad && !cs4208_port_is_lost(coefs));
	for (i = 0, k = 0; i < (int)ARRAY_SIZE(cs4208_macs); i++)
		k += cs4208_macs[i].speakers != !strcmp(cs4208_macs[i].product, "MacBook8,1");
	check("only the 8,1's speakers are switched on", k == 0);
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

	puts("the high-pass:");
	w = tan(M_PI * 180 / 44100);
	n = 268435456 / (1 + sqrt(2) * w + w * w);
	check("its numbers are those of 180 Hz, Butterworth", CS4208_HP_B == lrint(n) &&
	      CS4208_HP_A1 == lrint(2 * (1 - w * w) * n) && CS4208_HP_A2 == lrint((1 - sqrt(2) * w + w * w) * n));
	/* what it answers to one sample; the sum of the sizes is the most it can ever give, for full scale in */
	x1 = x2 = y1 = y2 = sum = 0;
	for (i = 0; i < (int)ARRAY_SIZE(h); i++) {
		h[i] = (CS4208_HP_B * ((i == 0) - 2 * x1 + x2) + CS4208_HP_A1 * y1 - (double)CS4208_HP_A2 * y2) / 268435456;
		x2 = x1; x1 = i == 0; y2 = y1; y1 = h[i]; sum += fabs(h[i]);
	}
	/* that input: full scale, with the signs of the answer backwards */
	memset(&d, 0, sizeof(d));
	for (k = 0; k < 2; k++) {	/* first to let the volume rise */
		for (i = p = top = 0; i < (int)ARRAY_SIZE(h); i++) {
			s16 f[4] = { h[ARRAY_SIZE(h) - 1 - i] > 0 ? 32767 : -32768, h[ARRAY_SIZE(h) - 1 - i] > 0 ? -32768 : 32767 };

			cs4208_spk_frame(&d, CS4208_SPK_CAP, false, f);
			p = max_t(int, p, max_t(int, abs(f[0]), abs(f[1])));
			top = max_t(s32, top, max_t(s32, abs(d.y[0][0]), abs(d.y[1][0])));
		}
	}
	printf("       its worst input: %.2f times full scale expected, %.2f reached inside, %d comes out\n", sum, top / 4096.0 / 32768, p);
	check("that input overshoots inside, as it should", top / 4096.0 / 32768 > sum * 0.98 && top / 4096.0 / 32768 < 3);
	check("and still comes out at the cap, not one more", p == CS4208_SPK_CAP);
	for (i = 0; i < 4; i++) {	/* 25, 50, 180 and 1000 Hz at a tenth of full scale: nothing is cut by the cap */
		static const int hz[] = { 25, 50, 180, 1000 };

		memset(&d, 0, sizeof(d));
		for (j = p = 0; j < 88200; j++) {
			s16 f[4] = { lrint(3276 * sin(2 * M_PI * hz[i] * j / 44100)) };

			cs4208_spk_frame(&d, CS4208_SPK_CAP, false, f);
			if (j > 44100)
				p = max_t(int, p, abs(f[0]));
		}
		got = 20 * log10(p / 1638.0);
		want = -10 * log10(1 + pow(180.0 / hz[i], 4));
		printf("       %d Hz: %.1f dB\n", hz[i], got);
		bad += fabs(got - want) > (i ? 0.2 : 0.6);	/* at 25 Hz so little is left that rounding shows */
	}
	check("25, 50, 180 and 1000 Hz come out as low as they should", !bad);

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
	for (i = 0; i < 1000; i++) {	/* anything at all in the state, the extremes first */
		static const s32 ends[] = { INT32_MIN, INT32_MAX, -1, 0 };

		for (k = 0; k < (int)sizeof(d); k++)
			((u8 *)&d)[k] = rand();
		if (i < 256)
			for (k = 0; k < 4; k++) {
				d.y[k / 2][k % 2] = ends[i >> (2 * k) & 3];
				d.x[k / 2][k % 2] = i >> k & 1 ? -32768 : 32767;
			}
		bad += peak(&d, 0x7fffffff, true, 200, noise, &others) > CS4208_SPK_CAP || others;
		bad += peak(&d, 0xffffffff, true, 8820, silence, &others) > CS4208_SPK_CAP || others;
		bad += peak(&d, CS4208_SPK_CAP, true, 200, silence, &others) != 0;
	}
	check("garbage in the state is still cut, and is gone after 0.2 s of silence", !bad);
	memset(&d, 0, sizeof(d));
	peak(&d, CS4208_SPK_CAP, false, 44100, dc, &others);
	p = peak(&d, CS4208_SPK_CAP, false, 100, dc, &others);
	check("a steady level is gone after a second", p == 0);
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
