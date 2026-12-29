// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * cs4208-mac.c: sound for the 12-inch MacBooks, MacBook8,1, MacBook9,1 and MacBook10,1, whose HD-audio codec is a
 * Cirrus Logic CS4208. LordOS package lordos-mac-audio12, docs/MAC-DRIVERS.md. NOT TESTED ON A REAL MAC BY LORDOS YET.
 *
 * Copyright (c) 2009 Takashi Iwai <tiwai@suse.de>		(Debian's cs420x.c, where the CS4208 half comes from)
 * Copyright (c) 2026 Shih-Yuan Lee <fourdollars@debian.org>	(the MacBook8,1's speakers: upstream/, Signed-off-by there)
 * Copyright (c) 2026 LordOS contributors			(the other two models and everything marked "LordOS")
 * Taken from there and changed by the LordOS contributors, 2026-12-28 and 2026-12-29.
 *
 * The speakers hang from digital converter 0x0a through pin 0x1d, four channels at 44.1 kHz and 16 bit, and are silent
 * until the converter's channel count register says 3 (four channels). GPIO0 turns the amplifiers on. That, the pin
 * table and the MacBook8,1's coefficients are from Lee's patch. What LordOS changed, always towards less risk for the
 * speakers:
 *  - Only the MacBook8,1's speakers are used. On the other two they stay off (struct cs4208_mac, speakers: why, and the
 *    switch); headphones and the internal microphone work.
 *  - Lee keeps the amplifiers on whenever no headphones are in. Here they are on only while a stream is prepared, the
 *    converter answered with four channels and the serial port's registers read back right. They are off at probe,
 *    unload, suspend, resume, shutdown and after any error, and go off before anything about the clocks changes. Bit
 *    clock and frame clock come from the one register (coefficient 0x00), which is never written with them on. "Off" is
 *    read back, and repeated if the chip didn't take it.
 *  - No sample reaches the sound card above half of full scale (6 dB less), and programs can't get around it: the
 *    speakers' device has no mmap, and its copy function is this driver's (cs_spk_copy()).
 *  - The volume starts 20 dB under that cap, and a high-pass takes out what is under 180 Hz.
 *  - No IEC958 (S/PDIF) controls are made for the converter: they could switch it off, change its format word or send
 *    the headphones' stream to it.
 * Never written: the amplifiers' own registers (I2C, coefficients 0x14 to 0x17), the hidden bank behind coefficient
 * 0x40, and any register whose meaning isn't known. No register list recorded from macOS is used.
 *
 * Other machines: the module doesn't load (-ENODEV) unless DMI names one of the three Macs; it takes only a CS4208
 * with one of their ids, before writing anything; nothing loads it by the codec's id. Debian's driver stays and serves
 * the rest.
 */

#include <linux/delay.h>
#include <linux/dmi.h>
#include <linux/init.h>
#include <linux/math64.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/pm_runtime.h>
#include <linux/slab.h>
#include <linux/uio.h>
#include <linux/version.h>
#include <sound/core.h>
#include <sound/pcm_params.h>
#include <sound/tlv.h>
#include <sound/hda_codec.h>
#include "hda_local.h"
#include "hda_auto_parser.h"
#include "hda_jack.h"
#include "hda_generic.h"
#include "cs4208-mac.h"

#define NEW_HDA_OPS	(LINUX_VERSION_CODE >= KERNEL_VERSION(6, 17, 0))	/* 7.3; otherwise 6.12 */

#define PLAY_SPEAKERS	0x01	/* cs_spec.playing: who needs the jack polled */
#define PLAY_ANALOG	0x02

struct cs_spec {
	struct hda_gen_spec gen;	/* first: the generic parser's functions expect it at codec->spec */

	const struct cs4208_mac *mac;
	u16 port[CS4208_PORT_COEFS];	/* what the serial port must hold */
	bool have_speakers;

	/* The amplifiers. amp_mutex is always taken with the codec already powered up: resume runs cs_init(). */
	struct mutex amp_mutex;
	bool amp_on;			/* what GPIO0 was last seen to be */
	bool stream_ready;		/* the converter is set up and checked */
	bool spk_muted;			/* "Internal Speaker Playback Switch" */
	bool spk_blocked;		/* muted or headphones in: only silence goes into the buffer */

	/* The samples' way to the DMA buffer. */
	struct snd_pcm_ops spk_ops;	/* the controller's, with our copy function */
	const struct snd_pcm_ops *orig_ops;
	struct cs4208_spk_dsp dsp;
	unsigned int spk_vol;		/* index of cs4208_spk_gain */
	struct snd_kcontrol *ctls[2];

	unsigned int playing;
	bool polling;			/* the jack, by us */
};

static int cs_coef_get(struct hda_codec *codec, unsigned int idx)
{
	snd_hda_codec_write(codec, CS4208_VENDOR_NID, 0, AC_VERB_SET_COEF_INDEX, idx);
	return snd_hda_codec_read(codec, CS4208_VENDOR_NID, 0, AC_VERB_GET_PROC_COEF, 0);
}

static void cs_coef_set(struct hda_codec *codec, unsigned int idx, unsigned int val)
{
	snd_hda_codec_write(codec, CS4208_VENDOR_NID, 0, AC_VERB_SET_COEF_INDEX, idx);
	snd_hda_codec_write(codec, CS4208_VENDOR_NID, 0, AC_VERB_SET_PROC_COEF, val);
}

/*
 * Amplifiers
 */

/* From Lee's cs4208_mb81_hp_pin() and cs4208_mb81_hp_present(). A jack that can't be detected never mutes. */
static hda_nid_t cs_hp_pin(struct hda_codec *codec)
{
	struct cs_spec *spec = codec->spec;
	const struct auto_pin_cfg *cfg = &spec->gen.autocfg;

	if (cfg->hp_outs)
		return cfg->hp_pins[0];
	if (cfg->line_outs && cfg->line_out_type == AUTO_PIN_HP_OUT)
		return cfg->line_out_pins[0];
	return 0;
}

static bool cs_hp_present(struct hda_codec *codec)
{
	hda_nid_t hp_pin = cs_hp_pin(codec);

	return hp_pin && is_jack_detectable(codec, hp_pin) &&
	       snd_hda_jack_detect_state(codec, hp_pin) == HDA_JACK_PRESENT;
}

/*
 * LordOS: off, whatever the pin was, and sure of it. The level goes first, so that making it an output can't raise it, and
 * once more at the end. A command can get lost, so it is read back and repeated. After a real change it waits until the
 * amplifiers have stopped: the caller changes the clocks next. False: they are still on, or the chip doesn't answer.
 */
static bool cs_amp_off(struct hda_codec *codec)
{
	struct cs_spec *spec = codec->spec;
	int i;

	for (i = 0; i < 3; i++) {
		snd_hda_codec_write(codec, CS4208_AFG, 0, AC_VERB_SET_GPIO_DATA, 0);
		snd_hda_codec_write(codec, CS4208_AFG, 0, AC_VERB_SET_GPIO_DIRECTION, CS4208_SPK_GPIO);
		snd_hda_codec_write(codec, CS4208_AFG, 0, AC_VERB_SET_GPIO_MASK, CS4208_SPK_GPIO);
		snd_hda_codec_write(codec, CS4208_AFG, 0, AC_VERB_SET_GPIO_DATA, 0);
		if (snd_hda_codec_read(codec, CS4208_AFG, 0, AC_VERB_GET_GPIO_DATA, 0) & CS4208_SPK_GPIO)
			continue;
		if (i)
			codec_warn(codec, "lordos-mac-audio12: the speakers' amplifiers took %d tries to turn off\n", i + 1);
		if (spec->amp_on)
			usleep_range(2000, 3000);
		spec->amp_on = false;
		return true;
	}
	codec_err(codec, "lordos-mac-audio12: the speakers' amplifiers don't turn off; turn the Mac off if you hear anything\n");
	return false;
}

/*
 * The only function that can turn the amplifiers on. @ready: NULL, or whether the converter is set up from now on.
 * False: they had to go off and didn't.
 */
static bool cs_amp_update(struct hda_codec *codec, const bool *ready)
{
	struct cs_spec *spec = codec->spec;
	bool ok = true;

	/*
	 * Power first, then the mutex: a verb that wakes the codec up while the mutex is held would run cs_init(),
	 * which takes it too (Lee).
	 */
	snd_hda_power_up_pm(codec);
	mutex_lock(&spec->amp_mutex);
	if (ready)
		spec->stream_ready = *ready;
	WRITE_ONCE(spec->spk_blocked, spec->spk_muted || cs_hp_present(codec));
	if (spec->stream_ready && !spec->spk_blocked) {
		snd_hda_codec_write(codec, CS4208_AFG, 0, AC_VERB_SET_GPIO_DATA, CS4208_SPK_GPIO);
		spec->amp_on = true;
	} else {
		ok = cs_amp_off(codec);
	}
	mutex_unlock(&spec->amp_mutex);
	snd_hda_power_down_pm(codec);
	return ok;
}

static bool cs_amp_stream(struct hda_codec *codec, bool ready)
{
	return cs_amp_update(codec, &ready);
}

static void cs_automute(struct hda_codec *codec)
{
	snd_hda_gen_update_outputs(codec);
	cs_amp_update(codec, NULL);
}

static void cs_hp_cb(struct hda_codec *codec, struct hda_jack_callback *cb)
{
	cs_automute(codec);
}

/*
 * The MacBook10,1 loses headphone events while it plays (SOURCES, 10), and that would leave the speakers on
 * with headphones in, or the other way round. So the jack is also read once a second, only while something plays.
 * Every caller holds the bus's prepare_mutex.
 */
static void cs_set_playing(struct hda_codec *codec, unsigned int who, bool on)
{
	struct cs_spec *spec = codec->spec;

	spec->playing = on ? spec->playing | who : spec->playing & ~who;
	if (!spec->mac->poll_jack)
		return;
	if (spec->playing && !spec->polling && !codec->jackpoll_interval) {
		spec->polling = true;
		codec->jackpoll_interval = HZ;
		schedule_delayed_work(&codec->jackpoll_work, HZ);
	} else if (!spec->playing && spec->polling) {
		spec->polling = false;
		codec->jackpoll_interval = 0;	/* the work ends by itself */
	}
}

static void cs_analog_hook(struct hda_pcm_stream *hinfo, struct hda_codec *codec,
			   struct snd_pcm_substream *substream, int action)
{
	if (action == HDA_GEN_PCM_ACT_PREPARE || action == HDA_GEN_PCM_ACT_CLEANUP)
		cs_set_playing(codec, PLAY_ANALOG, action == HDA_GEN_PCM_ACT_PREPARE);
}

/*
 * Coefficients
 */

static void cs_port_write(struct hda_codec *codec)
{
	struct cs_spec *spec = codec->spec;
	int i;

	for (i = 0; i < CS4208_PORT_COEFS; i++)
		cs_coef_set(codec, cs4208_port_coefs[i].idx, spec->port[i]);
	if (spec->mac->clear_1f)
		cs_coef_set(codec, 0x1f, 0x0000);
}

static bool cs_port_ok(struct hda_codec *codec)
{
	struct cs_spec *spec = codec->spec;
	int i, v;

	for (i = 0; i < CS4208_PORT_COEFS; i++) {
		v = cs_coef_get(codec, cs4208_port_coefs[i].idx);
		if (v != spec->port[i]) {
			codec_warn(codec, "lordos-mac-audio12: coefficient 0x%02x reads 0x%04x, not 0x%04x\n",
				   cs4208_port_coefs[i].idx, v, spec->port[i]);
			return false;
		}
	}
	return true;
}

/*
 * LordOS: what the serial port must hold from now on. What the firmware left is read once, before anything is written,
 * and logged. The three Macs' values are known (SOURCES, 4 and 6), and a difference is logged too. For one without known
 * values, and with the firmware's gone or half there (a new probe after deep sleep), the speakers would stay off instead of
 * running on a guess.
 */
static bool cs_port_load(struct hda_codec *codec)
{
	struct cs_spec *spec = codec->spec;
	int i;

	for (i = 0; i < CS4208_PORT_COEFS; i++)
		spec->port[i] = cs_coef_get(codec, cs4208_port_coefs[i].idx);
	codec_info(codec, "lordos-mac-audio12: firmware's serial port %04x %04x %04x %04x %04x, status %04x\n",
		   spec->port[0], spec->port[1], spec->port[2], spec->port[3], spec->port[4],
		   cs_coef_get(codec, 0x1f));
	if (!spec->mac->port_known) {
		if (!cs4208_port_is_lost(spec->port))
			return true;
		if (spec->mac->speakers)
			codec_warn(codec, "lordos-mac-audio12: the firmware's setup of the speakers is gone, they stay off until a restart\n");
		return false;
	}
	for (i = 0; i < CS4208_PORT_COEFS; i++) {
		if (spec->port[i] != cs4208_port_coefs[i].val)
			codec_info(codec, "lordos-mac-audio12: coefficient 0x%02x is 0x%04x, 0x%04x is what this Mac needs\n",
				   cs4208_port_coefs[i].idx, spec->port[i], cs4208_port_coefs[i].val);
		spec->port[i] = cs4208_port_coefs[i].val;
	}
	return true;
}

/* Also what a resume runs. Everything about the clocks is written with the amplifiers off. */
static int cs_init(struct hda_codec *codec)
{
	struct cs_spec *spec = codec->spec;
	bool off;

	if (!spec)	/* a late wake-up while the driver is being removed, see cs_remove() */
		return 0;

	snd_hda_codec_write(codec, CS4208_AFG, 0, AC_VERB_SET_POWER_STATE, AC_PWRST_D0);
	mutex_lock(&spec->amp_mutex);
	spec->stream_ready = false;
	off = cs_amp_off(codec);
	mutex_unlock(&spec->amp_mutex);

	snd_hda_codec_write(codec, CS4208_VENDOR_NID, 0, AC_VERB_SET_PROC_STATE, 0x01);
	if (spec->have_speakers && off)		/* if they aren't off, the next start of a stream tries again */
		cs_port_write(codec);
	cs_coef_set(codec, 0x33, spec->mac->jack_33);
	cs_coef_set(codec, 0x34, spec->mac->jack_34);

	return snd_hda_gen_init(codec);
}

/*
 * The speakers' PCM (hw:x,1)
 */

/* From Lee's cs4208_mb81_dig_playback. */
static const struct hda_pcm_stream cs_spk_playback = {
	.channels_min = CS4208_SPK_CHANNELS,
	.channels_max = CS4208_SPK_CHANNELS,
	.rates = SNDRV_PCM_RATE_44100,
	.formats = SNDRV_PCM_FMTBIT_S16_LE,
	.maxbps = 16,
};

/*
 * Stereo on all three. On the 8,1 channels 2 and 3 play nowhere (Lee). On the 10,1, and as far as is known on the 9,1,
 * they are a second pair of speakers: the driver repeats left and right there (struct cs4208_mac, mirror).
 */
static const struct snd_pcm_chmap_elem cs_spk_chmaps[] = {
	{ .channels = CS4208_SPK_CHANNELS,
	  .map = { SNDRV_CHMAP_FL, SNDRV_CHMAP_FR, SNDRV_CHMAP_NA, SNDRV_CHMAP_NA } },
	{ }
};

/*
 * LordOS: the only way samples get into the DMA buffer. They are scaled in a small buffer of ours first, so the sound
 * card never sees them as they came.
 */
static int cs_spk_copy(struct snd_pcm_substream *substream, int channel, unsigned long pos,
		       struct iov_iter *iter, unsigned long bytes)
{
	struct cs_spec *spec = container_of(substream->ops, struct cs_spec, spk_ops);
	struct snd_pcm_runtime *runtime = substream->runtime;
	u32 target = cs4208_spk_gain[min_t(unsigned int, READ_ONCE(spec->spk_vol), CS4208_SPK_VOL_MAX)];
	s16 frames[32][CS4208_SPK_CHANNELS];
	unsigned long n;
	unsigned int i;

	/* so that what waits in the buffer when the sound comes back is silence, and then it rises in 20 ms */
	if (READ_ONCE(spec->spk_blocked))
		target = 0;
	if (bytes % sizeof(frames[0]) || pos % sizeof(frames[0]) ||
	    pos > runtime->dma_bytes || bytes > runtime->dma_bytes - pos)
		return -EINVAL;
	while (bytes) {
		n = min_t(unsigned long, bytes, sizeof(frames));
		if (copy_from_iter(frames, n, iter) != n)
			return -EFAULT;
		for (i = 0; i < n / sizeof(frames[0]); i++)
			cs4208_spk_frame(&spec->dsp, target, spec->mac->mirror, frames[i]);
		memcpy(runtime->dma_area + pos, frames, n);
		pos += n;
		bytes -= n;
	}
	return 0;
}

static int cs_spk_open(struct hda_pcm_stream *hinfo, struct hda_codec *codec, struct snd_pcm_substream *substream)
{
	struct cs_spec *spec = codec->spec;

	if (substream->ops != &spec->spk_ops)	/* without our copy function there is no cap */
		return -ENODEV;
	/* programs must write through the copy function, never into the buffer the card reads */
	substream->runtime->hw.info &= ~(SNDRV_PCM_INFO_MMAP | SNDRV_PCM_INFO_MMAP_VALID);
	return 0;
}

static int cs_spk_close(struct hda_pcm_stream *hinfo, struct hda_codec *codec, struct snd_pcm_substream *substream)
{
	cs_amp_stream(codec, false);
	return 0;
}

static int cs_spk_cleanup(struct hda_pcm_stream *hinfo, struct hda_codec *codec, struct snd_pcm_substream *substream)
{
	cs_amp_stream(codec, false);
	/*
	 * Now, not later as the core does by default: the controller gives this stream's number to the next program,
	 * and its sound would come here too.
	 */
	__snd_hda_codec_cleanup_stream(codec, CS4208_SPK_CVT, 1);
	cs_set_playing(codec, PLAY_SPEAKERS, false);
	return 0;
}

static int cs_spk_prepare(struct hda_pcm_stream *hinfo, struct hda_codec *codec, unsigned int stream_tag,
			  unsigned int format, struct snd_pcm_substream *substream)
{
	struct cs_spec *spec = codec->spec;
	struct snd_pcm_runtime *runtime = substream->runtime;
	unsigned int conv, fmt, count;

	if (!cs_amp_stream(codec, false))
		return -EIO;		/* nothing about the clocks is touched with them on */

	if (hinfo->nid != CS4208_SPK_CVT || substream->ops != &spec->spk_ops || format != CS4208_SPK_FORMAT ||
	    runtime->channels != CS4208_SPK_CHANNELS || runtime->rate != CS4208_SPK_RATE ||
	    runtime->format != SNDRV_PCM_FORMAT_S16_LE)
		return -EINVAL;

	/* the core clears the buffer only for devices without a copy function */
	memset(runtime->dma_area, 0, runtime->dma_bytes);
	memset(&spec->dsp, 0, sizeof(spec->dsp));

	if (!cs_port_ok(codec)) {
		cs_port_write(codec);
		if (!cs_port_ok(codec))
			goto error;
	}

	/* enabled, copyright bit; category 1: what Apple's firmware leaves (Lee) */
	snd_hda_codec_write(codec, CS4208_SPK_CVT, 0, AC_VERB_SET_DIGI_CONVERT_1, AC_DIG1_ENABLE | AC_DIG1_COPYRIGHT);
	snd_hda_codec_write(codec, CS4208_SPK_CVT, 0, AC_VERB_SET_DIGI_CONVERT_2, 0x01);
	snd_hda_codec_setup_stream(codec, CS4208_SPK_CVT, stream_tag, 0, format);
	/* without this the speakers are silent; no cache keeps it, so every time (Lee) */
	snd_hda_codec_write(codec, CS4208_SPK_CVT, 0, AC_VERB_SET_CVT_CHAN_COUNT, CS4208_SPK_CHANNELS - 1);

	conv = snd_hda_codec_read(codec, CS4208_SPK_CVT, 0, AC_VERB_GET_CONV, 0);
	fmt = snd_hda_codec_read(codec, CS4208_SPK_CVT, 0, AC_VERB_GET_STREAM_FORMAT, 0);
	count = snd_hda_codec_read(codec, CS4208_SPK_CVT, 0, AC_VERB_GET_CVT_CHAN_COUNT, 0);
	if (conv != stream_tag << 4 || fmt != format || count != CS4208_SPK_CHANNELS - 1) {
		codec_err(codec, "lordos-mac-audio12: the speakers' converter reads stream 0x%x, format 0x%x, channels 0x%x\n",
			  conv, fmt, count);
		goto error;
	}

	cs_set_playing(codec, PLAY_SPEAKERS, true);
	msleep(20);			/* the clocks run before the amplifiers wake up */
	/* an event of the headphones that got lost must not leave them on: look again, and tell the desktop */
	snd_hda_jack_set_dirty_all(codec);
	snd_hda_jack_poll_all(codec);
	cs_amp_stream(codec, true);
	msleep(12);			/* and they are awake (7 ms) before the first sample */
	return 0;

error:
	codec_err(codec, "lordos-mac-audio12: the speakers stay off\n");
	__snd_hda_codec_cleanup_stream(codec, CS4208_SPK_CVT, 1);
	cs_set_playing(codec, PLAY_SPEAKERS, false);
	return -EIO;
}

static int cs_build_pcms(struct hda_codec *codec)
{
	struct cs_spec *spec = codec->spec;
	struct hda_pcm_stream *s;
	int err;

	err = snd_hda_gen_build_pcms(codec);
	if (err < 0)
		return err;
	if (spec->have_speakers && spec->gen.pcm_rec[1] && spec->gen.multiout.dig_out_nid == CS4208_SPK_CVT) {
		s = &spec->gen.pcm_rec[1]->stream[SNDRV_PCM_STREAM_PLAYBACK];
		s->chmap = cs_spk_chmaps;
		s->ops.open = cs_spk_open;
		s->ops.close = cs_spk_close;
		s->ops.prepare = cs_spk_prepare;
		s->ops.cleanup = cs_spk_cleanup;
	} else {
		spec->have_speakers = false;
	}
	/*
	 * LordOS: from here on the generic parser doesn't know the converter. It makes no IEC958 controls and never
	 * copies the headphones' stream to it. (Lee clears the sharing flag after the controls exist, which 6.12
	 * can't do safely.)
	 */
	spec->gen.multiout.dig_out_nid = 0;
	return 0;
}

/*
 * "Internal Speaker Playback Volume" and "... Switch". 0 dB is the cap, not full scale: a sound server that saw -6 dB
 * as the maximum would raise the samples by 6 dB to make up for it. Not plain "Speaker": the first time a card is seen
 * Debian's alsactl puts the controls with that name, and others it knows, at 0 dB (/usr/share/alsa/init/default), and
 * these must start low.
 */
static const DECLARE_TLV_DB_MINMAX_MUTE(cs_spk_tlv, -CS4208_SPK_VOL_MAX * 100, 0);

static int cs_spk_vol_info(struct snd_kcontrol *kcontrol, struct snd_ctl_elem_info *uinfo)
{
	uinfo->type = SNDRV_CTL_ELEM_TYPE_INTEGER;
	uinfo->count = 1;
	uinfo->value.integer.min = 0;
	uinfo->value.integer.max = CS4208_SPK_VOL_MAX;
	return 0;
}

static int cs_spk_vol_get(struct snd_kcontrol *kcontrol, struct snd_ctl_elem_value *u)
{
	struct hda_codec *codec = snd_kcontrol_chip(kcontrol);
	struct cs_spec *spec = codec->spec;

	u->value.integer.value[0] = READ_ONCE(spec->spk_vol);
	return 0;
}

static int cs_spk_vol_put(struct snd_kcontrol *kcontrol, struct snd_ctl_elem_value *u)
{
	struct hda_codec *codec = snd_kcontrol_chip(kcontrol);
	struct cs_spec *spec = codec->spec;
	long v = u->value.integer.value[0];

	if (v < 0 || v > CS4208_SPK_VOL_MAX)
		return -EINVAL;
	return xchg(&spec->spk_vol, (unsigned int)v) != v;
}

static int cs_spk_sw_get(struct snd_kcontrol *kcontrol, struct snd_ctl_elem_value *u)
{
	struct hda_codec *codec = snd_kcontrol_chip(kcontrol);
	struct cs_spec *spec = codec->spec;

	u->value.integer.value[0] = !READ_ONCE(spec->spk_muted);
	return 0;
}

static int cs_spk_sw_put(struct snd_kcontrol *kcontrol, struct snd_ctl_elem_value *u)
{
	struct hda_codec *codec = snd_kcontrol_chip(kcontrol);
	struct cs_spec *spec = codec->spec;
	bool muted = !u->value.integer.value[0];

	if (xchg(&spec->spk_muted, muted) == muted)
		return 0;
	cs_amp_update(codec, NULL);
	return 1;
}

static const struct snd_kcontrol_new cs_spk_ctls[] = {
	{
		.iface = SNDRV_CTL_ELEM_IFACE_MIXER,
		.name = "Internal Speaker Playback Volume",
		.access = SNDRV_CTL_ELEM_ACCESS_READWRITE | SNDRV_CTL_ELEM_ACCESS_TLV_READ,
		.info = cs_spk_vol_info,
		.get = cs_spk_vol_get,
		.put = cs_spk_vol_put,
		.tlv.p = cs_spk_tlv,
	}, {
		.iface = SNDRV_CTL_ELEM_IFACE_MIXER,
		.name = "Internal Speaker Playback Switch",
		.info = snd_ctl_boolean_mono_info,
		.get = cs_spk_sw_get,
		.put = cs_spk_sw_put,
	},
};

static struct snd_pcm_substream *cs_spk_substream(struct cs_spec *spec)
{
	struct hda_pcm *info = spec->gen.pcm_rec[1];

	return info && info->pcm ? info->pcm->streams[SNDRV_PCM_STREAM_PLAYBACK].substream : NULL;
}

static int cs_build_controls(struct hda_codec *codec)
{
	struct cs_spec *spec = codec->spec;
	struct snd_pcm_substream *substream;
	struct snd_kcontrol *kctl;
	int err, i;

	err = snd_hda_gen_build_controls(codec);
	if (err < 0 || !spec->have_speakers)
		return err;

	/*
	 * LordOS: put our copy function in the speakers' device. It has just been made and nobody can open it before
	 * the card is registered. If this can't be done the device refuses to open (cs_spk_open()).
	 */
	substream = cs_spk_substream(spec);
	if (!substream || substream->next || !substream->ops) {
		codec_err(codec, "lordos-mac-audio12: no device for the speakers, they stay off\n");
		return 0;
	}
	spec->orig_ops = substream->ops;
	spec->spk_ops = *substream->ops;
	spec->spk_ops.copy = cs_spk_copy;
	substream->ops = &spec->spk_ops;

	/* not through snd_hda_ctl_add(): these go away in cs_remove(), before the memory they use */
	for (i = 0; i < ARRAY_SIZE(cs_spk_ctls); i++) {
		kctl = snd_ctl_new1(&cs_spk_ctls[i], codec);
		if (!kctl)
			return -ENOMEM;
		err = snd_ctl_add(codec->card, kctl);
		if (err < 0)
			return err;
		spec->ctls[i] = kctl;
	}
	return 0;
}

/*
 * Probe, suspend, removal
 */

/* From Lee's cs4208_fixup_mb81(): 0x1d is a digital output fixed inside the Mac. Pins the same on the three Macs. */
static const struct hda_pintbl cs_pincfgs[] = {
	{ 0x10, 0x002b4020 }, /* Headphone */
	{ 0x11, 0x400000f0 },
	{ 0x12, 0x400000f0 },
	{ 0x13, 0x400000f0 },
	{ 0x14, 0x400000f0 },
	{ 0x15, 0x400000f0 },
	{ 0x16, 0x400000f0 },
	{ 0x17, 0x400000f0 },
	{ 0x18, 0x00ab9030 }, /* Headset Mic */
	{ 0x19, 0x90a60100 }, /* Internal Mic */
	{ 0x1a, 0x400000f0 },
	{ 0x1b, 0x400000f0 },
	{ 0x1c, 0x400000f0 },
	{ 0x1d, 0x904600f0 }, /* Internal TDM speaker digital out */
	{ 0x1e, 0x400000f0 },
	{ 0x1f, 0x400000f0 },
	{ 0x20, 0x400000f0 },
	{ 0x21, 0x400000f0 },
	{ 0x22, 0x400000f0 },
	{ }
};

static const struct hda_pintbl cs_pincfgs_no_speakers[] = {
	{ CS4208_SPK_PIN, 0x400000f0 },
	{ }
};

/* From Debian's cs420x.c: correct the 0dB offset of input pins */
static void cs4208_fix_amp_caps(struct hda_codec *codec, hda_nid_t adc)
{
	unsigned int caps;

	caps = query_amp_caps(codec, adc, HDA_INPUT);
	caps &= ~(AC_AMPCAP_OFFSET);
	caps |= 0x02;
	snd_hda_override_amp_caps(codec, adc, HDA_INPUT, caps);
}

/* From Debian's cs420x.c */
static int cs_parse_auto_config(struct hda_codec *codec)
{
	struct cs_spec *spec = codec->spec;
	int err;
	int i;

	err = snd_hda_parse_pin_defcfg(codec, &spec->gen.autocfg, NULL, 0);
	if (err < 0)
		return err;

	err = snd_hda_gen_parse_auto_config(codec, &spec->gen.autocfg);
	if (err < 0)
		return err;

	/* keep the ADCs powered up when it's dynamically switchable */
	if (spec->gen.dyn_adc_switch) {
		unsigned int done = 0;

		for (i = 0; i < spec->gen.input_mux.num_items; i++) {
			int idx = spec->gen.dyn_adc_idx[i];

			if (done & (1 << idx))
				continue;
			snd_hda_gen_fix_pin_power(codec,
						  spec->gen.adc_nids[idx]);
			done |= 1 << idx;
		}
	}

	return 0;
}

static void cs_free_spec(struct hda_codec *codec)
{
	struct cs_spec *spec = codec->spec;

	mutex_destroy(&spec->amp_mutex);
#if NEW_HDA_OPS
	snd_hda_gen_remove(codec);
#else
	snd_hda_gen_free(codec);
#endif
}

/* The core calls this before it takes the streams away and puts the codec to sleep, also when the Mac is turned off. */
static int cs_suspend(struct hda_codec *codec)
{
	struct cs_spec *spec = codec->spec;

	if (!spec)	/* see cs_remove() */
		return 0;
	mutex_lock(&spec->amp_mutex);
	spec->stream_ready = false;
	cs_amp_off(codec);
	mutex_unlock(&spec->amp_mutex);
	return 0;
}

static void cs_remove(struct hda_codec *codec)
{
	struct cs_spec *spec = codec->spec;
	struct snd_pcm_substream *substream;
	int i;

	if (!spec)
		return;
	/*
	 * LordOS: the core lets the codec sleep and wake until after this function. Hold it awake while the memory
	 * goes away, and let go only then: a sleep or a wake from now on finds no spec and does nothing.
	 */
	snd_hda_power_up(codec);
	mutex_lock(&spec->amp_mutex);
	spec->stream_ready = false;
	cs_amp_off(codec);
	mutex_unlock(&spec->amp_mutex);

	/* no more headphone events (7.3's core has already seen to it, 6.12's has not) */
	snd_hda_codec_write(codec, CS4208_NID_HEADPHONES, 0, AC_VERB_SET_UNSOLICITED_ENABLE, 0);
	if (spec->polling)
		codec->jackpoll_interval = 0;
	cancel_delayed_work_sync(&codec->jackpoll_work);
	flush_work(&codec->bus->core.unsol_work);

	for (i = 0; i < ARRAY_SIZE(spec->ctls); i++)
		if (spec->ctls[i])
			snd_ctl_remove(codec->card, spec->ctls[i]);
	substream = spec->orig_ops ? cs_spk_substream(spec) : NULL;
	if (substream && substream->ops == &spec->spk_ops)
		substream->ops = spec->orig_ops;
	cs_free_spec(codec);
	pm_runtime_put_noidle(hda_codec_dev(codec));
}

static const struct hda_codec_ops cs_codec_ops;

#if NEW_HDA_OPS
static int cs_probe(struct hda_codec *codec, const struct hda_device_id *id)
#else
static int cs_probe(struct hda_codec *codec)
#endif
{
	const char *product = dmi_get_system_info(DMI_PRODUCT_NAME);
	const struct cs4208_mac *mac;
	struct hda_jack_callback *cb;
	struct cs_spec *spec;
	hda_nid_t hp_pin;
	bool off;
	int err;

	mac = cs4208_mac_find(codec->core.vendor_id, codec->core.subsystem_id, product);
	if (!mac) {
		codec_info(codec, "lordos-mac-audio12: sound chip with id 0x%08x is not one of this driver's, left to the kernel's own\n",
			   codec->core.subsystem_id);
		return -ENODEV;
	}
	if (strcmp(mac->product, product))
		codec_info(codec, "lordos-mac-audio12: this %s has the sound chip of a %s, used as such\n", product, mac->product);

	spec = kzalloc(sizeof(*spec), GFP_KERNEL);
	if (!spec)
		return -ENOMEM;
	mutex_init(&spec->amp_mutex);
	spec->mac = mac;
	spec->spk_vol = CS4208_SPK_VOL_START;
	codec->spec = spec;
	codec->power_save_node = 1;
	/*
	 * LordOS: let go of a stream when it ends. The core would leave the headphones' converter on its old number until
	 * after the speakers have started with the same one, and on a MacBook10,1 that kept them silent (SOURCES, 11).
	 */
	codec->no_sticky_stream = 1;
	snd_hda_gen_spec_init(&spec->gen);
#if !NEW_HDA_OPS
	codec->patch_ops = cs_codec_ops;
#endif

	/* the firmware may have left the amplifiers on after its chime */
	spec->amp_on = true;
	off = cs_amp_off(codec);
	snd_hda_codec_write(codec, CS4208_VENDOR_NID, 0, AC_VERB_SET_PROC_STATE, 0x01);
	spec->have_speakers = cs_port_load(codec) && off && mac->speakers;

	spec->gen.automute_hook = cs_automute;
	spec->gen.pcm_playback_hook = cs_analog_hook;
	spec->gen.stream_digital_playback = &cs_spk_playback;
	/* exclude NID 0x10 (HP) from output volumes due to different steps */
	spec->gen.out_vol_mask = 1ULL << CS4208_NID_HEADPHONES;

	snd_hda_apply_pincfgs(codec, cs_pincfgs);
	if (!spec->have_speakers)
		snd_hda_apply_pincfgs(codec, cs_pincfgs_no_speakers);
	snd_hda_override_wcaps(codec, 0x18, get_wcaps(codec, 0x18) | AC_WCAP_STEREO);
	cs4208_fix_amp_caps(codec, 0x18);
	cs4208_fix_amp_caps(codec, 0x1b);
	cs4208_fix_amp_caps(codec, 0x1c);

	err = cs_parse_auto_config(codec);
	if (err < 0) {
		cs_free_spec(codec);
		return err;
	}

	hp_pin = cs_hp_pin(codec);
	if (hp_pin && is_jack_detectable(codec, hp_pin)) {
		cb = snd_hda_jack_detect_enable_callback(codec, hp_pin, cs_hp_cb);
		if (IS_ERR(cb))
			codec_warn(codec, "Failed to register HP jack callback: %pe\n", cb);
	}
	codec_info(codec, "lordos-mac-audio12: %s, speakers %s; not tested on a real Mac by LordOS yet\n", mac->product,
		   spec->have_speakers ? "at most at half of full scale" :
		   mac->speakers ? "off" : "off: how this model's amplifiers behave isn't known (docs/MAC-DRIVERS.md)");
	return 0;
}

static const struct hda_codec_ops cs_codec_ops = {
#if NEW_HDA_OPS
	.probe = cs_probe,
	.remove = cs_remove,
#else
	.free = cs_remove,
#endif
	.build_controls = cs_build_controls,
	.build_pcms = cs_build_pcms,
	.init = cs_init,
	.suspend = cs_suspend,
	.unsol_event = snd_hda_jack_unsol_event,
	.stream_pm = snd_hda_gen_stream_pm,
};

/* Not exported to modprobe: 70-lordos-mac-audio12.rules loads the module on these Macs, never the codec's id. */
static const struct hda_device_id cs4208_mac_ids[] = {
#if NEW_HDA_OPS
	HDA_CODEC_ID(CS4208_VENDOR_ID, "CS4208"),
#else
	HDA_CODEC_ENTRY(CS4208_VENDOR_ID, "CS4208", cs_probe),
#endif
	{}
};

static struct hda_codec_driver cs4208_mac_driver = {
	.id = cs4208_mac_ids,
#if NEW_HDA_OPS
	.ops = &cs_codec_ops,
#endif
};

#define MAC(name) { .matches = { DMI_EXACT_MATCH(DMI_SYS_VENDOR, "Apple Inc."), DMI_EXACT_MATCH(DMI_PRODUCT_NAME, name) } }
static const struct dmi_system_id cs4208_mac_dmi[] = {
	MAC("MacBook8,1"), MAC("MacBook9,1"), MAC("MacBook10,1"),
	{}
};

static int __init cs4208_mac_init(void)
{
	if (!dmi_check_system(cs4208_mac_dmi))
		return -ENODEV;
	return hda_codec_driver_register(&cs4208_mac_driver);
}
module_init(cs4208_mac_init);

static void __exit cs4208_mac_exit(void)
{
	hda_codec_driver_unregister(&cs4208_mac_driver);
}
module_exit(cs4208_mac_exit);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Cirrus Logic CS4208 sound of the 12-inch MacBooks (LordOS)");
MODULE_AUTHOR("Takashi Iwai, Shih-Yuan Lee, LordOS");
