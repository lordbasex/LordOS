// SPDX-License-Identifier: GPL-2.0-only
/*
 * abi-*.c: is this kernel's private sound interface the one in kernel-6.12/? Never part of the module.
 * The driver calls functions whose structures are only in the kernel's own sources, not in its headers package. Built
 * against other ones it loads and then crashes (snd_hda_macbookpro issue 193). Debian's 6.12 has a checksum of every
 * exported function with all its types (CONFIG_MODVERSIONS) in Module.symvers: the kernel's build computes the same
 * checksum here from our copy of the headers, and build.sh compares the two. The #includes are those of the
 * kernel's file that exports each function (a checksum also depends on which types are visible there).
 */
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

EXPORT_SYMBOL_GPL(snd_hda_activate_path);
EXPORT_SYMBOL_GPL(snd_hda_get_path_from_idx);
EXPORT_SYMBOL_GPL(snd_hda_gen_build_controls);
EXPORT_SYMBOL_GPL(snd_hda_gen_build_pcms);
EXPORT_SYMBOL_GPL(snd_hda_gen_fix_pin_power);
EXPORT_SYMBOL_GPL(snd_hda_gen_free);
EXPORT_SYMBOL_GPL(snd_hda_gen_parse_auto_config);
EXPORT_SYMBOL_GPL(snd_hda_gen_spec_init);
