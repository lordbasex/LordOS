// SPDX-License-Identifier: GPL-2.0-only
/*
 * cs8409-mac.c: sound for the 2016-2019 Macs without a T2 chip whose HD-audio bridge is a Cirrus Logic CS8409
 * (MacBookPro13,x and 14,x, iMac18,x and 19,x). LordOS package lordos-mac-audio, docs/MAC-DRIVERS.md.
 *
 * The driving of the chip is snd_hda_macbookpro's (upstream/, GPL-2.0, https://github.com/davidjo/snd_hda_macbookpro).
 * This file is the part around it, so that it is a module of its own beside Debian's snd-hda-codec-cs8409, which
 * serves Dell laptops and is never replaced:
 *  - the module does not load (-ENODEV) unless DMI names one of the Macs below;
 *  - it takes a CS8409 only when the codec carries one of the Apple subsystem ids upstream knows; any other codec is
 *    refused before anything is written to it, and the kernel goes on with Debian's driver;
 *  - it has no hdaudio alias: a udev rule (lordos-mac-audio.rules) loads it, only on those Macs, before the sound
 *    controller's driver. On any other computer it isn't even tried.
 * Written by the LordOS contributors, 2026-12-28, except
 * cs8409_fix_caps(), from Debian's linux 6.12.122-1, sound/pci/hda/patch_cs8409.c:
 *   Copyright (C) 2021 Cirrus Logic, Inc. and Cirrus Logic International Semiconductor Ltd.
 */

#include <linux/init.h>
#include <linux/slab.h>
#include <linux/module.h>
#include <linux/dmi.h>
#include <sound/core.h>
#include <linux/mutex.h>
#include <linux/iopoll.h>

#include "cs8409-mac.h"

static void cs8409_fix_caps(struct hda_codec *codec, unsigned int nid)
{
	int caps;

	/* CS8409 is simple HDA bridge and intended to be used with a remote
	 * companion codec. Most of input/output PIN(s) have only basic
	 * capabilities. Receive and Transmit NID(s) have only OUTC and INC
	 * capabilities and no presence detect capable (PDC) and call to
	 * snd_hda_gen_build_controls() will mark them as non detectable
	 * phantom jacks. However, a companion codec may be
	 * connected to these pins which supports jack detect
	 * capabilities. We have to override pin capabilities,
	 * otherwise they will not be created as input devices.
	 */
	caps = snd_hdac_read_parm(&codec->core, nid, AC_PAR_PIN_CAP);
	if (caps >= 0)
		snd_hdac_override_parm(&codec->core, nid, AC_PAR_PIN_CAP,
				       (caps | (AC_PINCAP_IMP_SENSE | AC_PINCAP_PRES_DETECT)));

	snd_hda_override_wcaps(codec, nid, (get_wcaps(codec, nid) | AC_WCAP_UNSOL_CAP));
}

#include "cirrus_apple.h"

#define MAC(name) { .matches = { DMI_MATCH(DMI_SYS_VENDOR, "Apple Inc."), DMI_EXACT_MATCH(DMI_PRODUCT_NAME, name) } }
static const struct dmi_system_id cs8409_macs[] = {
	MAC("MacBookPro13,1"), MAC("MacBookPro13,2"), MAC("MacBookPro13,3"),
	MAC("MacBookPro14,1"), MAC("MacBookPro14,2"), MAC("MacBookPro14,3"),
	MAC("iMac18,1"), MAC("iMac18,2"), MAC("iMac18,3"),
	MAC("iMac19,1"), MAC("iMac19,2"),
	{}
};

/* the ids cs8409_apple() has a setup for; it must never see another one */
static bool cs8409_mac_known(u32 subsystem_id)
{
	switch (subsystem_id) {
	case 0x106b3900:
	case 0x106b3300: case 0x106b3600:
	case 0x106b0e00: case 0x106b0f00: case 0x106b1000:
		return true;
	}
	return false;
}

static int cs8409_mac_probe(struct hda_codec *codec, const struct hda_device_id *id)
{
	if (!cs8409_mac_known(codec->core.subsystem_id)) {
		codec_info(codec, "lordos-mac-audio: sound chip with id 0x%08x is not one of this driver's, left to the kernel's own\n",
			   codec->core.subsystem_id);
		return -ENODEV;
	}
	return cs8409_apple(codec);
}

#if LINUX_VERSION_CODE < KERNEL_VERSION(6, 17, 0)
static int cs8409_mac_patch(struct hda_codec *codec)
{
	return cs8409_mac_probe(codec, NULL);
}
#endif

static const struct hda_device_id cs8409_mac_ids[] = {
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 17, 0)
	HDA_CODEC_ID(0x10138409, "CS8409"),
#else
	HDA_CODEC_ENTRY(0x10138409, "CS8409", cs8409_mac_patch),
#endif
	{}
};

static struct hda_codec_driver cs8409_mac_driver = {
	.id = cs8409_mac_ids,
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 17, 0)
	.ops = &cs_8409_apple_ops,
#endif
};

static int __init cs8409_mac_init(void)
{
	if (!dmi_check_system(cs8409_macs))
		return -ENODEV;
	return hda_codec_driver_register(&cs8409_mac_driver);
}
module_init(cs8409_mac_init);

static void __exit cs8409_mac_exit(void)
{
	hda_codec_driver_unregister(&cs8409_mac_driver);
}
module_exit(cs8409_mac_exit);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Cirrus Logic CS8409 sound of 2016-2019 Macs (LordOS)");
MODULE_AUTHOR("davidjo and the snd_hda_macbookpro authors; LordOS");
