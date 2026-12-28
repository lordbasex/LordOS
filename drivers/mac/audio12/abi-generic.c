// SPDX-License-Identifier: GPL-2.0-only
/* see drivers/mac/audio/abi-generic.c: the checksums of the kernel's private functions this driver uses, from our headers */
#include <linux/init.h>
#include <linux/slab.h>
#include <linux/export.h>
#include <linux/sort.h>
#include <linux/delay.h>
#include <linux/ctype.h>
#include <linux/string.h>
#include <linux/bitops.h>
#include <linux/module.h>
#include <linux/leds.h>
#include <sound/core.h>
#include <sound/jack.h>
#include <sound/tlv.h>
#include <sound/hda_codec.h>
#include "hda_local.h"
#include "hda_auto_parser.h"
#include "hda_jack.h"
#include "hda_beep.h"
#include "hda_generic.h"

EXPORT_SYMBOL_GPL(snd_hda_gen_build_controls);
EXPORT_SYMBOL_GPL(snd_hda_gen_build_pcms);
EXPORT_SYMBOL_GPL(snd_hda_gen_fix_pin_power);
EXPORT_SYMBOL_GPL(snd_hda_gen_free);
EXPORT_SYMBOL_GPL(snd_hda_gen_init);
EXPORT_SYMBOL_GPL(snd_hda_gen_parse_auto_config);
EXPORT_SYMBOL_GPL(snd_hda_gen_spec_init);
EXPORT_SYMBOL_GPL(snd_hda_gen_stream_pm);
EXPORT_SYMBOL_GPL(snd_hda_gen_update_outputs);
