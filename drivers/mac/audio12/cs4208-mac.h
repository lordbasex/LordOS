/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * cs4208-mac.h: the parts of cs4208-mac.c that need no hardware: which Mac, which coefficients, and the samples'
 * arithmetic. server/tests/mac_audio12_test.c compiles this same file in user space and checks it.
 *
 * With values from Shih-Yuan Lee's patch for the MacBook8,1 (upstream/), changed by the LordOS contributors, 2026-12-28 and
 * 2026-12-29.
 * Where each fact comes from is in SOURCES, one by one for the MacBook9,1 and 10,1. LordOS has not tested any of it on a
 * real Mac yet.
 */
#ifndef CS4208_MAC_H
#define CS4208_MAC_H

#define CS4208_VENDOR_ID	0x10134208
#define CS4208_AFG		0x01
#define CS4208_SPK_CVT		0x0a	/* digital converter that feeds the speakers */
#define CS4208_NID_HEADPHONES	0x10
#define CS4208_SPK_PIN		0x1d
#define CS4208_VENDOR_NID	0x24

#define CS4208_SPK_CHANNELS	4
#define CS4208_SPK_RATE		44100
#define CS4208_SPK_FORMAT	0x4013	/* 44.1 kHz, 16 bit, 4 channels: the only one ever sent */
#define CS4208_SPK_GPIO		0x01	/* GPIO0: 1 = amplifiers on */

struct cs4208_coef {
	u8 idx;
	u16 val;
	u16 unset;	/* what it reads when no firmware has set it up */
};

/* The speakers' serial port: clocks, slot format, slots of the 4 channels, clock edges. */
#define CS4208_PORT_COEFS	5

/* Lee's series on the MacBook8,1; on a 9,1 and a 10,1 their firmware leaves the same (SOURCES, 4 and 6). */
static const struct cs4208_coef cs4208_port_coefs[CS4208_PORT_COEFS] = {
	{ 0x00, 0x00c4, 0x0000 },	/* clock master and frame */
	{ 0x03, 0x0baa, 0xfbaa },	/* slot format */
	{ 0x04, 0x0c04, 0x9f9f },	/* channel 0 in slot 4, channel 1 in slot 12 */
	{ 0x05, 0x1000, 0x9f9f },	/* channel 2 in slot 0, channel 3 in slot 16 */
	{ 0x36, 0x0034, 0x0014 },	/* clock edges */
};

struct cs4208_mac {
	const char *product;	/* DMI product name */
	u32 ssid;		/* codec subsystem id */
	/*
	 * THE SWITCH for a Mac's speakers. Off on the 9,1 and 10,1: their amplifiers are not the 8,1's and have registers,
	 * which the firmware may set at start. Nobody has published what GPIO0 does to those registers (SOURCES, 12 and 13), and
	 * turning it off and on could bring the amplifiers back at another gain, so that the cap below would no longer mean
	 * half of their power. Everything else for those speakers is written, and tested on the imitation chip, for when
	 * somebody knows.
	 */
	bool speakers;
	bool port_known;	/* cs4208_port_coefs is right for it; otherwise only what its firmware left is */
	bool clear_1f;		/* write 0 to coefficient 0x1f, as Lee's series does on the 8,1 */
	u16 jack_33, jack_34;	/* headphone jack sensing */
	bool mirror;		/* channels 2 and 3 repeat 0 and 1; otherwise they are silent */
	bool poll_jack;		/* the headphone jack's events get lost while playing */
};

static const struct cs4208_mac cs4208_macs[] = {
	{ .product = "MacBook8,1", .ssid = 0x106b6400, .speakers = true, .port_known = true, .clear_1f = true,
	  .jack_33 = 0x0821, .jack_34 = 0x3b21 },
	{ .product = "MacBook9,1", .ssid = 0x106b6500, .port_known = true,
	  .jack_33 = 0x0001, .jack_34 = 0x1c01, .mirror = true },
	{ .product = "MacBook10,1", .ssid = 0x106b6600, .port_known = true,
	  .jack_33 = 0x0001, .jack_34 = 0x1c01, .mirror = true, .poll_jack = true },
};

/*
 * The Mac this codec belongs to, or NULL for a codec that isn't ours. The codec's own id decides. After deep sleep it
 * can be lost (the codec then says its vendor id), and only then the product name does.
 */
static inline const struct cs4208_mac *cs4208_mac_find(u32 vendor_id, u32 ssid, const char *product)
{
	unsigned int i;

	if (vendor_id != CS4208_VENDOR_ID || !product)
		return NULL;
	for (i = 0; i < ARRAY_SIZE(cs4208_macs); i++) {
		if (ssid == cs4208_macs[i].ssid)
			return &cs4208_macs[i];
		if (ssid == CS4208_VENDOR_ID && !strcmp(product, cs4208_macs[i].product))
			return &cs4208_macs[i];
	}
	return NULL;
}

/* no firmware has set the serial port up, or not all of it, or the chip doesn't answer */
static inline bool cs4208_port_is_lost(const u16 *coef)
{
	unsigned int i;

	for (i = 0; i < CS4208_PORT_COEFS; i++)
		if (coef[i] == cs4208_port_coefs[i].unset || coef[i] == 0xffff)
			return true;
	return false;
}

/*
 * Samples. The path to the speakers has no volume of its own: full scale is full power, and on the 8,1 more than the
 * amplifiers can give without distorting. So every sample passes through cs4208_spk_frame() before the sound card can
 * read it, and nothing that comes out is above CS4208_SPK_CAP, half of full scale (6 dB less), whatever goes in and
 * whatever the volume control says. Before that a high-pass takes out what these speakers can't play and would only move
 * and heat them: 12 dB per octave under 180 Hz (50 Hz comes out 22 dB lower), and a steady level (DC) altogether. The
 * desktop has a steeper one of its own; this one is there when that isn't.
 */
#define CS4208_SPK_CAP		0x4000
#define CS4208_SPK_VOL_MAX	60	/* 1 dB each; 0 is silence, 60 is the cap */
#define CS4208_SPK_VOL_START	40	/* 20 dB under the cap */
#define CS4208_SPK_RAMP		19	/* silence to the cap in 20 ms */

/* The high-pass: 2nd order, Butterworth, 180 Hz at 44.1 kHz; b = B, -2 B, B; of 2^28. Checked by the test. */
#define CS4208_HP_B		263611458
#define CS4208_HP_A1		527136218
#define CS4208_HP_A2		258874158
#define CS4208_HP_TOP		(1 << 30)	/* of the output kept, 20.12: 8 times full scale; it can't get past 3 */

static const u16 cs4208_spk_gain[CS4208_SPK_VOL_MAX + 1] = {
	0, 18, 21, 23, 26, 29, 33, 37, 41, 46,
	52, 58, 65, 73, 82, 92, 103, 116, 130, 146,
	164, 184, 206, 231, 260, 291, 327, 367, 412, 462,
	518, 581, 652, 732, 821, 921, 1034, 1160, 1301, 1460,
	1638, 1838, 2063, 2314, 2597, 2914, 3269, 3668, 4115, 4618,
	5181, 5813, 6523, 7318, 8211, 9213, 10338, 11599, 13014, 14602,
	16384,
};

struct cs4208_spk_dsp {
	u32 gain;		/* 0 to CS4208_SPK_CAP, moves towards the target a step per frame */
	s16 x[2][2];		/* the last two inputs of left and right, */
	s32 y[2][2];		/* and outputs of the high-pass, 20.12 */
};

/* No sum here can overflow, whatever the state holds: 2^57 and twice 2^60 at most. */
static inline s16 cs4208_spk_sample(struct cs4208_spk_dsp *d, int ch, s16 in)
{
	s16 *x = d->x[ch];
	s32 *y = d->y[ch];
	s64 sum;
	s32 v;

	sum = (s64)CS4208_HP_B * ((s32)in - 2 * x[0] + x[1]) * 4096 +
	      (s64)CS4208_HP_A1 * y[0] - (s64)CS4208_HP_A2 * y[1];
	sum = (sum + (1 << 27)) >> 28;
	v = clamp_t(s64, sum, -CS4208_HP_TOP, CS4208_HP_TOP);
	x[1] = x[0];
	x[0] = in;
	y[1] = y[0];
	y[0] = v;
	v = clamp(v / 4096, -32768, 32767);
	v = v * (s32)d->gain / 32768;
	return clamp(v, -CS4208_SPK_CAP, CS4208_SPK_CAP);
}

/* one frame, in place: channels 0 and 1 are left and right, 2 and 3 are the driver's */
static inline void cs4208_spk_frame(struct cs4208_spk_dsp *d, u32 target, bool mirror, s16 *f)
{
	target = min_t(u32, target, CS4208_SPK_CAP);
	d->gain = min_t(u32, d->gain, CS4208_SPK_CAP);
	if (d->gain < target)
		d->gain = min_t(u32, d->gain + CS4208_SPK_RAMP, target);
	else if (d->gain > target)
		d->gain = max_t(s32, (s32)d->gain - CS4208_SPK_RAMP, (s32)target);
	f[0] = cs4208_spk_sample(d, 0, f[0]);
	f[1] = cs4208_spk_sample(d, 1, f[1]);
	f[2] = mirror ? f[0] : 0;
	f[3] = mirror ? f[1] : 0;
}

#endif
