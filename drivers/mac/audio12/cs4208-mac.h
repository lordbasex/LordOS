/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * cs4208-mac.h: the parts of cs4208-mac.c that need no hardware: which Mac, which coefficients, and the samples'
 * arithmetic. server/tests/mac_audio12_test.c compiles this same file in user space and checks it.
 *
 * Facts and their sources: the kernel-list series by Shih-Yuan Lee (upstream/), Debian's kernel, and measurements
 * other owners published. LordOS has not tested any of it on a real Mac yet.
 */
#ifndef CS4208_MAC_H
#define CS4208_MAC_H

#define CS4208_VENDOR_ID	0x10134208
#define CS4208_AFG		0x01
#define CS4208_SPK_CVT		0x0a	/* digital converter that feeds the speakers */
#define CS4208_HP_PIN		0x10
#define CS4208_SPK_PIN		0x1d
#define CS4208_VENDOR_NID	0x24

#define CS4208_SPK_CHANNELS	4
#define CS4208_SPK_RATE		44100
#define CS4208_SPK_FORMAT	0x4013	/* 44.1 kHz, 16 bit, 4 channels: the only one ever sent */
#define CS4208_SPK_GPIO		0x01	/* GPIO0: 1 = amplifiers on */

struct cs4208_coef {
	u8 idx;
	u16 val;
};

/* The speakers' serial port: clocks, slot format, slots of the 4 channels, clock edges. */
#define CS4208_PORT_COEFS	5
#define CS4208_PORT_LOST	0x9f9f	/* coefficient 0x04 when no firmware has set it up */

/* Lee's series on the MacBook8,1; the same values were read on a 9,1 after its firmware ran. */
static const struct cs4208_coef cs4208_port_coefs[CS4208_PORT_COEFS] = {
	{ 0x00, 0x00c4 },	/* clock master and frame */
	{ 0x03, 0x0baa },	/* slot format */
	{ 0x04, 0x0c04 },	/* channel 0 in slot 4, channel 1 in slot 12 */
	{ 0x05, 0x1000 },	/* channel 2 in slot 0, channel 3 in slot 16 */
	{ 0x36, 0x0034 },	/* clock edges */
};

struct cs4208_mac {
	const char *product;	/* DMI product name */
	u32 ssid;		/* codec subsystem id */
	bool port_known;	/* cs4208_port_coefs is right for it when the firmware's values are gone */
	bool port_from_firmware;/* use what the firmware left, not cs4208_port_coefs */
	bool clear_1f;		/* write 0 to coefficient 0x1f, as Lee's series does on the 8,1 */
	u16 jack_33, jack_34;	/* headphone jack sensing */
	bool mirror;		/* channels 2 and 3 repeat 0 and 1; otherwise they are silent */
	bool poll_jack;		/* the headphone jack's events get lost while playing */
};

static const struct cs4208_mac cs4208_macs[] = {
	{ .product = "MacBook8,1", .ssid = 0x106b6400, .port_known = true, .clear_1f = true,
	  .jack_33 = 0x0821, .jack_34 = 0x3b21 },
	{ .product = "MacBook9,1", .ssid = 0x106b6500, .port_known = true, .port_from_firmware = true,
	  .jack_33 = 0x0001, .jack_34 = 0x1c01, .mirror = true },
	{ .product = "MacBook10,1", .ssid = 0x106b6600, .port_from_firmware = true,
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

static inline bool cs4208_port_is_lost(const u16 *coef)
{
	return !coef[0] || coef[0] == 0xffff || coef[2] == CS4208_PORT_LOST || coef[2] == 0xffff;
}

/*
 * Samples. The path to the speakers has no volume of its own: full scale is full power, and on the 8,1 more than the
 * amplifiers can give without distorting. So every sample passes through cs4208_spk_frame() before the sound card can
 * read it, and nothing that comes out is above CS4208_SPK_CAP, half of full scale (6 dB less), whatever goes in and
 * whatever the volume control says. A steady level (DC), which heats a speaker without a sound, is filtered out too.
 */
#define CS4208_SPK_CAP		0x4000
#define CS4208_SPK_VOL_MAX	60	/* 1 dB each; 0 is silence, 60 is the cap */
#define CS4208_SPK_VOL_START	40	/* 20 dB under the cap */
#define CS4208_SPK_RAMP		19	/* silence to the cap in 20 ms */
#define CS4208_SPK_DC_K		93	/* high-pass at 20 Hz, of 32768 */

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
	s32 x1[2];		/* last input */
	s32 y1[2];		/* last output of the high-pass, 24.8 */
};

static inline s16 cs4208_spk_sample(struct cs4208_spk_dsp *d, int ch, s16 in)
{
	s32 y = d->y1[ch], v;

	y += ((s32)in - d->x1[ch]) * 256 - (s32)div_s64((s64)y * CS4208_SPK_DC_K, 32768);
	d->x1[ch] = in;
	d->y1[ch] = y;
	v = clamp(y / 256, -32768, 32767);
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
