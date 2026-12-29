// SPDX-License-Identifier: GPL-2.0-only
/*
 * fakehda.c: makes QEMU's HD-audio codec answer like a Mac's Cirrus Logic CS8409. FOR A THROWAWAY VM ONLY: it changes
 * what every HD-audio codec of the machine says. It is never packaged (server/tests/macdrv/vm.sh, docs/MAC-DRIVERS.md).
 * QEMU has no CS8409, and without one lordos-mac-audio's driver would load and never run. The answers in
 * cs8409-answers.h are the ones the snd_hda_macbookpro authors recorded on a MacBook Pro (gen.sh takes them out of
 * upstream/). Everything else reads as what was last written, or 0; the amplifiers and the headphone chip behind the
 * CS8409 don't exist, so this shows that the driver's code runs without a crash, not that a Mac makes sound.
 *   insmod fakehda.ko ssid=0x106b3900     then bind the sound card again
 */
#include <linux/module.h>
#include <linux/kprobes.h>
#include <sound/core.h>
#include <sound/hda_verbs.h>

static uint ssid = 0x106b3900;
module_param(ssid, uint, 0444);

static const struct { u8 nid; u16 verb; u8 parm; u32 val; } answers[] = {
#include "cs8409-answers.h"
};

static u32 pins[256], power[256], ctl[256], coef[256], coef_idx, seen;

static u32 answer(u32 cmd)
{
	u32 nid = (cmd >> 20) & 0x7f, verb = (cmd >> 8) & 0xfff, parm = cmd & 0xff, i;

	switch (cmd >> 16 & 0xf) {
	case 0x5: coef_idx = cmd & 0xff; return 0;
	case 0x4: coef[coef_idx++ & 0xff] = cmd & 0xffff; return 0;
	case 0xd: return coef_idx;
	case 0xc:
		i = coef_idx++ & 0xff;
		return i == 0x5c ? coef[i] | 0x18 : coef[i];	/* I2C: the transfer is done */
	}
	if (verb == AC_VERB_PARAMETERS || verb == AC_VERB_GET_CONNECT_LIST) {
		if (nid == 1 && parm == AC_PAR_SUBSYSTEM_ID)
			return ssid;
		for (i = 0; i < ARRAY_SIZE(answers); i++)
			if (answers[i].nid == nid && answers[i].verb == verb && answers[i].parm == parm)
				return answers[i].val;
		return 0;
	}
	switch (verb) {
	case AC_VERB_GET_SUBSYSTEM_ID: return ssid;
	case AC_VERB_GET_CONFIG_DEFAULT: return pins[nid];
	case AC_VERB_SET_POWER_STATE: power[nid] = parm; return 0;
	case AC_VERB_GET_POWER_STATE: return power[nid] << 4 | power[nid];
	case AC_VERB_SET_PIN_WIDGET_CONTROL: ctl[nid] = parm; return 0;
	case AC_VERB_GET_PIN_WIDGET_CONTROL: return ctl[nid];
	}
	if (verb >= AC_VERB_SET_CONFIG_DEFAULT_BYTES_0 && verb <= AC_VERB_SET_CONFIG_DEFAULT_BYTES_3) {
		i = (verb - AC_VERB_SET_CONFIG_DEFAULT_BYTES_0) * 8;
		pins[nid] = (pins[nid] & ~(0xffu << i)) | parm << i;
	}
	return 0;
}

struct call { u32 cmd; u32 *res; };

static int on_entry(struct kretprobe_instance *ri, struct pt_regs *regs)
{
	struct call *c = (void *)ri->data;

	c->cmd = regs_get_kernel_argument(regs, 2);
	c->res = (u32 *)regs_get_kernel_argument(regs, 3);
#ifdef CONFIG_X86
	/* the stream number and format of our ADCs go to QEMU's own (node 4), so that a recording really gets data */
	switch (c->cmd >> 20 & 0x7f) {
	case 0x1a: case 0x22: case 0x23:
		if ((c->cmd >> 16 & 0xf) == 2 || (c->cmd >> 8 & 0xfff) == AC_VERB_SET_CHANNEL_STREAMID)
			regs->dx = (c->cmd & 0xf00fffff) | 4 << 20;
	}
#endif
	return 0;
}

static int on_return(struct kretprobe_instance *ri, struct pt_regs *regs)
{
	struct call *c = (void *)ri->data;
	u32 v;

	if (c->cmd == ~0u)
		return 0;
	seen++;
	v = answer(c->cmd);
	if (c->res)
		*c->res = v;
	regs_set_return_value(regs, 0);
	return 0;
}

static struct kretprobe probe = {
	.kp.symbol_name = "snd_hdac_bus_exec_verb_unlocked",
	.entry_handler = on_entry,
	.handler = on_return,
	.data_size = sizeof(struct call),
	.maxactive = 64,
};

static int __init fakehda_init(void)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(answers); i++)
		if (answers[i].verb == AC_VERB_GET_CONFIG_DEFAULT)
			pins[answers[i].nid] = answers[i].val;
	if (ssid == 0x106b1000 || ssid == 0x106b0f00 || ssid == 0x106b0e00) {
		/* an iMac's connectors, from an iMac18,3's owner (snd_hda_macbookpro issue 232) */
		pins[0x24] = 0x90100110; pins[0x25] = 0x400000f0;
		pins[0x2c] = 0x00214020; pins[0x3c] = 0x00a14030;
		pins[0x44] = 0x00800101; pins[0x45] = 0x90a00140;
	}
	return register_kretprobe(&probe);
}
module_init(fakehda_init);

static void __exit fakehda_exit(void)
{
	unregister_kretprobe(&probe);
	pr_info("fakehda: %u verbs answered, %d missed\n", seen, probe.nmissed);
}
module_exit(fakehda_exit);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("fake CS8409 for LordOS's VM test");
