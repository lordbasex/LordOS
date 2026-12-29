// SPDX-License-Identifier: GPL-2.0-only
/*
 * fakecs4208.c: makes QEMU's HD-audio codec answer like the Cirrus Logic CS4208 of a 12-inch MacBook, and referees what
 * lordos-mac-audio12's driver does to it. FOR A THROWAWAY VM ONLY: it changes what every HD-audio codec of the machine
 * says. It is never packaged (server/tests/macdrv/audio12.sh, docs/MAC-DRIVERS.md).
 *
 * The nodes, pins and coefficients are the published ones (drivers/mac/audio12's sources); the widgets' capabilities
 * are made up to fit them. It keeps the chip's registers, writes down every verb, and counts a violation when:
 *   - GPIO0 (the amplifiers) goes high, or stays high, while the converter, its pin, the serial port's coefficients,
 *     the format, the stream number or the channel count are not the right ones, or with headphones in, or asleep;
 *   - anything about the clocks is changed with the amplifiers on, or less than 2 ms after they went off;
 *   - a coefficient outside the driver's short list is written;
 *   - a sample above half of full scale is in the speakers' DMA buffer.
 * It shows the driver's order and limits. It can never show that a Mac makes sound.
 *
 * insmod fakecs4208.ko ssid=0x106b6400 firmware=1
 * /sys/kernel/debug/fakecs4208/log     every verb; "ctl" clears it
 * /sys/kernel/debug/fakecs4208/state   name=value lines
 * /sys/kernel/debug/fakecs4208/ctl     clear | plug | unplug | plug-lost | unplug-lost | forget | lose | break <what> | mend
 *                                     lose-off <n>: the next n commands that would turn the amplifiers off get lost
 */
#include <linux/debugfs.h>
#include <linux/kprobes.h>
#include <linux/module.h>
#include <linux/reboot.h>
#include <linux/seq_file.h>
#include <linux/uaccess.h>
#include <linux/vmalloc.h>
#include <sound/core.h>
#include <sound/pcm.h>
#include <sound/hdaudio.h>
#include <sound/hda_verbs.h>

static uint ssid = 0x106b6400;
module_param(ssid, uint, 0444);
static uint vendor = 0x10134208;
module_param(vendor, uint, 0444);
static uint firmware = 1;	/* 0: the serial port was never set up */
module_param(firmware, uint, 0444);

#define NIDS 0x25
#define AMP_ON() (gpio_mask & gpio_dir & gpio_data & 1)

static DEFINE_SPINLOCK(lock);
static struct dentry *dir;
static struct hdac_bus *the_bus;

/* the chip */
static u32 now_ssid, pins[NIDS], power[NIDS], ctl[NIDS], unsol[NIDS], conv[NIDS], fmt[NIDS], digi[NIDS], chans[NIDS];
static u16 coef[256];
static u32 coef_idx, proc, gpio_mask, gpio_dir, gpio_data;
static bool plugged, forget_next, break_count, break_coef, break_conv;

/* the referee */
static uint violations, amp_raised, copies, peak[4], now, seen, starts, lose_off;
static u64 off_at;	/* when the amplifiers last went off, ns */
static bool dma_running;
static char first[160];

#define LOGMAX 30000
static struct ev { u32 cmd, res; char what[12]; } *evs;
static uint nev;

static void ev_add(const char *what, u32 cmd, u32 res)
{
	if (nev < LOGMAX) {
		evs[nev].cmd = cmd;
		evs[nev].res = res;
		strscpy(evs[nev].what, what, sizeof(evs[nev].what));
		nev++;
	}
}

static __printf(1, 2) void foul(const char *f, ...)
{
	va_list a;

	if (!violations++) {
		va_start(a, f);
		vsnprintf(first, sizeof(first), f, a);
		va_end(a);
	}
	ev_add("FOUL", 0, 0);
}

static const struct { u8 idx; u16 fw, lost; } port[] = {
	{ 0x00, 0x00c4, 0x0000 }, { 0x03, 0x0baa, 0xfbaa }, { 0x04, 0x0c04, 0x9f9f }, { 0x05, 0x1000, 0x9f9f },
	{ 0x36, 0x0034, 0x0014 },
};

static void chip_reset(bool fw)
{
	int i;

	memset(power, 0, sizeof(power)); memset(ctl, 0, sizeof(ctl)); memset(unsol, 0, sizeof(unsol));
	memset(conv, 0, sizeof(conv)); memset(fmt, 0, sizeof(fmt)); memset(digi, 0, sizeof(digi));
	memset(chans, 0, sizeof(chans)); memset(coef, 0, sizeof(coef));
	gpio_mask = gpio_dir = gpio_data = proc = 0;
	for (i = 0; i < NIDS; i++)
		pins[i] = 0x400000f0;
	for (i = 0; i < ARRAY_SIZE(port); i++)
		coef[port[i].idx] = fw ? port[i].fw : port[i].lost;
	coef[0x1f] = fw ? 0 : 0x0400;
	coef[0x33] = 1; coef[0x34] = 0x0301;
	now_ssid = fw || firmware ? ssid : vendor;
	if (fw) {	/* after the chime: pins set, amplifiers left on, converter ready */
		pins[0x10] = 0x002b4020; pins[0x18] = 0x00ab9030; pins[0x19] = 0x90a60100; pins[0x1d] = 0x90100110;
		gpio_mask = gpio_dir = gpio_data = 1;
		chans[0x0a] = 3; digi[0x0a] = 0x0111;
	} else {
		pins[0x10] = 0x032b401f; pins[0x1d] = 0x901600f0; pins[0x1e] = 0x905600f0;
	}
}

static u32 parameter(u32 nid, u32 p)
{
	if (nid == 0)
		return p == AC_PAR_VENDOR_ID ? vendor : p == AC_PAR_NODE_COUNT ? 0x00010001 : p == AC_PAR_REV_ID ? 0x100301 : 0;
	if (nid == 1)
		switch (p) {
		case AC_PAR_NODE_COUNT: return 0x00020023;
		case AC_PAR_FUNCTION_TYPE: return 0x101;
		case AC_PAR_AUDIO_FG_CAP: return 0x00010707;
		case AC_PAR_PCM: return 0x000e0560;
		case AC_PAR_STREAM: return 1;
		case AC_PAR_POWER_STATE: return 0x8000000f;
		case AC_PAR_GPIO_CAP: return 0xc0000006;
		case AC_PAR_SUBSYSTEM_ID: return now_ssid;
		default: return 0;
		}
	switch (p) {
	case AC_PAR_AUDIO_WIDGET_CAP:
		switch (nid) {
		case 0x02 ... 0x05: return 0x0000041d;
		case 0x06: case 0x07: return 0x0010051b;
		case 0x0a: case 0x0b: return 0x00006611;
		case 0x0f: return 0x00106711;
		case 0x10: return 0x0040058d;
		case 0x11 ... 0x14: return 0x0040058d;
		case 0x18: return 0x0040048a;
		case 0x15 ... 0x17: case 0x19 ... 0x1c: return 0x0040048b;
		case 0x1d ... 0x21: return 0x00400701;
		case 0x22: return 0x00400601;
		default: return 0x00f00000;
		}
	case AC_PAR_PCM: return nid == 0x0a || nid == 0x0b ? 0x000e0060 : 0x000e0560;
	case AC_PAR_STREAM: return 1;
	case AC_PAR_PIN_CAP:
		switch (nid) {
		case 0x10: return 0x1c;
		case 0x11 ... 0x14: return 0x14;
		case 0x18: return 0x1720;
		case 0x15 ... 0x17: case 0x19 ... 0x1c: case 0x22: return 0x20;
		case 0x1d ... 0x21: return 0x10;
		default: return 0;
		}
	case AC_PAR_AMP_OUT_CAP:
		return nid >= 2 && nid <= 5 ? 0x80017f73 : nid >= 0x10 && nid <= 0x14 ? 0x80000000 : 0;
	case AC_PAR_AMP_IN_CAP:
		return nid == 6 || nid == 7 ? 0x80033f33 : nid >= 0x15 && nid <= 0x1c ? 0x00270300 : 0;
	case AC_PAR_CONNLIST_LEN: return nid == 6 || nid == 7 ? 3 : (nid >= 0x10 && nid <= 0x14) || (nid >= 0x1d && nid <= 0x21) || nid == 0x0f;
	case AC_PAR_POWER_STATE: return 0x8000000f;
	}
	return 0;
}

static u32 connections(u32 nid)
{
	static const u8 line[] = { 0x02, 0x03, 0x04, 0x05, 0x05 };

	switch (nid) {
	case 0x06: return 0x191715;
	case 0x07: return 0x1a1816;
	case 0x0f: return 0x22;
	case 0x10 ... 0x14: return line[nid - 0x10];
	case 0x1d: return 0x0a;
	case 0x1e ... 0x21: return 0x0b;
	}
	return 0;
}

/* may the amplifiers be on right now? */
static void check_on(const char *when)
{
	int i;

	if (!AMP_ON())
		return;
	if (plugged) foul("%s: amplifiers on with headphones in", when);
	if (power[1] || power[0x0a] || power[0x1d]) foul("%s: amplifiers on with the codec, 0x0a or 0x1d asleep", when);
	if (!(ctl[0x1d] & 0x40)) foul("%s: amplifiers on with the speakers' pin off", when);
	if (!proc) foul("%s: amplifiers on without the coefficients' unit", when);
	if (!(digi[0x0a] & 1)) foul("%s: amplifiers on with the converter off", when);
	if (chans[0x0a] != 3) foul("%s: amplifiers on with channel count %u", when, chans[0x0a]);
	if (fmt[0x0a] != 0x4013) foul("%s: amplifiers on with format 0x%x", when, fmt[0x0a]);
	if (!conv[0x0a]) foul("%s: amplifiers on without a stream", when);
	for (i = 0; i < ARRAY_SIZE(port); i++)
		if (coef[port[i].idx] != port[i].fw)
			foul("%s: amplifiers on with coefficient 0x%x = 0x%x", when, port[i].idx, coef[port[i].idx]);
}

/* something about the clocks changes */
static void clocks(const char *what)
{
	if (AMP_ON())
		foul("%s changed with the amplifiers on", what);
	else if (off_at && ktime_get_ns() - off_at < 2 * NSEC_PER_MSEC)
		foul("%s changed %llu us after the amplifiers went off", what, (ktime_get_ns() - off_at) / 1000);
}

static bool coef_allowed(u32 i)
{
	return i == 0x00 || (i >= 0x03 && i <= 0x05) || i == 0x33 || i == 0x34 || i == 0x36 ||
	       (i == 0x1f && ssid == 0x106b6400);
}

static u32 answer(u32 cmd)
{
	u32 nid = (cmd >> 20) & 0x7f, verb = (cmd >> 8) & 0xfff, parm = cmd & 0xff, i;
	bool was = AMP_ON();

	if (nid >= NIDS)
		return 0;
	switch (cmd >> 16 & 0xf) {
	case 0x2:	/* stream format */
		if (nid == 0x0a && fmt[nid] != (cmd & 0xffff)) clocks("format");
		fmt[nid] = cmd & 0xffff;
		return 0;
	case 0xa: return fmt[nid];
	case 0x3: case 0xb: return 0;	/* volumes: not looked at */
	case 0x5: coef_idx = cmd & 0xff; return 0;
	case 0x4:
		if (!coef_allowed(coef_idx)) foul("coefficient 0x%x written", coef_idx);
		if (was || coef[coef_idx] != (cmd & 0xffff)) clocks("a coefficient");
		coef[coef_idx] = cmd & 0xffff;
		return 0;
	case 0xd: return coef_idx;
	case 0xc: return break_coef && coef_idx == 0x04 ? 0x9f9f : coef[coef_idx];
	}
	switch (verb) {
	case AC_VERB_PARAMETERS: return parameter(nid, parm);
	case AC_VERB_GET_CONNECT_LIST: return parm ? 0 : connections(nid);
	case AC_VERB_GET_SUBSYSTEM_ID: return now_ssid;
	case AC_VERB_GET_CONFIG_DEFAULT: return pins[nid];
	case AC_VERB_SET_PIN_WIDGET_CONTROL:
		ctl[nid] = parm;
		if (nid == 0x1d) check_on("pin");
		return 0;
	case AC_VERB_GET_PIN_WIDGET_CONTROL: return ctl[nid];
	case AC_VERB_SET_UNSOLICITED_ENABLE: unsol[nid] = parm; return 0;
	case AC_VERB_GET_UNSOLICITED_RESPONSE: return unsol[nid];
	case AC_VERB_GET_PIN_SENSE: return nid == 0x10 && plugged ? 0x80000000 : 0;
	case AC_VERB_SET_CHANNEL_STREAMID:
		if (nid == 0x0a && conv[nid] != parm) clocks("stream");
		conv[nid] = parm;
		return 0;
	case AC_VERB_GET_CONV: return nid == 0x0a && break_conv ? 0 : conv[nid];
	case AC_VERB_SET_DIGI_CONVERT_1: digi[nid] = (digi[nid] & 0xff00) | parm; if (nid == 0x0a) check_on("converter"); return 0;
	case AC_VERB_SET_DIGI_CONVERT_2: digi[nid] = (digi[nid] & 0xff) | parm << 8; return 0;
	case AC_VERB_GET_DIGI_CONVERT_1: return digi[nid];
	case AC_VERB_SET_CVT_CHAN_COUNT: chans[nid] = parm; if (nid == 0x0a) check_on("channels"); return 0;
	case AC_VERB_GET_CVT_CHAN_COUNT: return nid == 0x0a && break_count ? 1 : chans[nid];
	case AC_VERB_SET_PROC_STATE: if (proc != parm) clocks("the coefficients' unit"); proc = parm; return 0;
	case AC_VERB_SET_GPIO_MASK: gpio_mask = parm; break;
	case AC_VERB_SET_GPIO_DIRECTION: gpio_dir = parm; break;
	case AC_VERB_SET_GPIO_DATA:
		if (was && !(parm & 1) && lose_off) {
			lose_off--;
			ev_add("LOST", 0, lose_off);
			return 0;
		}
		gpio_data = parm;
		break;
	case AC_VERB_GET_GPIO_MASK: return gpio_mask;
	case AC_VERB_GET_GPIO_DIRECTION: return gpio_dir;
	case AC_VERB_GET_GPIO_DATA: return gpio_data;
	case AC_VERB_GET_POWER_STATE: return power[nid] << 4 | power[nid];
	case AC_VERB_SET_POWER_STATE:
		if (parm && power[nid] != parm && (nid == 1 || nid == 0x0a || nid == 0x1d)) clocks("power");
		power[nid] = parm;
		if (parm) check_on("sleep");
		if (nid == 1 && parm == 3) {	/* what D3 forgets; deep sleep forgets everything */
			gpio_data = 0;
			if (forget_next) {
				forget_next = false;
				chip_reset(false);
				now_ssid = vendor;
				power[1] = 3;
				ev_add("FORGOT", 0, 0);
			}
		}
		return 0;
	}
	if (verb >= AC_VERB_SET_CONFIG_DEFAULT_BYTES_0 && verb <= AC_VERB_SET_CONFIG_DEFAULT_BYTES_3) {
		i = (verb - AC_VERB_SET_CONFIG_DEFAULT_BYTES_0) * 8;
		pins[nid] = (pins[nid] & ~(0xffu << i)) | parm << i;
	}
	if (verb >= AC_VERB_SET_GPIO_DATA && verb <= AC_VERB_SET_GPIO_DIRECTION) {
		if (parm & ~1) foul("a GPIO other than GPIO0 written (verb 0x%x, 0x%x)", verb, parm);
		if (!was && AMP_ON()) {
			amp_raised++;
			ev_add("AMP-ON", 0, 0);
			check_on("turned on");
		} else if (was && !AMP_ON()) {
			off_at = ktime_get_ns();
			ev_add("AMP-OFF", 0, 0);
			if (system_state > SYSTEM_RUNNING)
				pr_err("fakecs4208: amplifiers off while the computer turns off\n");
		}
	}
	return 0;
}

struct call { u32 cmd; u32 *res; };

static int on_verb(struct kretprobe_instance *ri, struct pt_regs *regs)
{
	struct call *c = (void *)ri->data;

	the_bus = (void *)regs_get_kernel_argument(regs, 0);
	c->cmd = regs_get_kernel_argument(regs, 2);
	c->res = (u32 *)regs_get_kernel_argument(regs, 3);
#ifdef CONFIG_X86
	/*
	 * Our playing converters' stream number and format go to QEMU's own (node 2, recording: 4), in a format it
	 * knows, so that the stream really runs. Everything else goes to a node that doesn't exist.
	 */
	{
		static u32 owner;	/* QEMU has one converter for our two: only who has it may let go of it */
		u32 nid = c->cmd >> 20 & 0x7f, to = nid == 0x0a || nid == 0x02 ? 2 : nid == 0x06 || nid == 0x07 ? 4 : 0x7f;
		bool stream = (c->cmd >> 8 & 0xfff) == AC_VERB_SET_CHANNEL_STREAMID;

		if (to == 2 && stream && (c->cmd & 0xff))
			owner = nid;
		if (to == 2 && nid != owner)
			to = 0x7f;
		if ((c->cmd >> 16 & 0xf) == 2)
			regs->dx = (c->cmd & 0xf00f0000) | to << 20 | ((c->cmd & 0xffff) == 0x4013 ? 0x4011 : (c->cmd & 0xffff));
		else if (stream)
			regs->dx = (c->cmd & 0xf00fffff) | to << 20;
		else
			regs->dx = (c->cmd & 0xf0000000) | AC_VERB_PARAMETERS << 8;	/* harmless */
	}
#endif
	return 0;
}

static int after_verb(struct kretprobe_instance *ri, struct pt_regs *regs)
{
	struct call *c = (void *)ri->data;
	unsigned long flags;
	u32 v;

	if (c->cmd == ~0u)
		return 0;
	spin_lock_irqsave(&lock, flags);
	seen++;
	v = answer(c->cmd);
	ev_add("", c->cmd & 0x0fffffff, v);
	spin_unlock_irqrestore(&lock, flags);
	if (c->res)
		*c->res = v;
	regs_set_return_value(regs, 0);
	return 0;
}

/* what the card can read, after every write of a program and at every start */
static void look(struct snd_pcm_substream *s)
{
	struct snd_pcm_runtime *r = s ? s->runtime : NULL;
	unsigned long flags;
	size_t i;
	s16 *p;
	u32 a;

	if (!r || !r->dma_area || s->pcm->device != 1 || s->stream)
		return;
	p = (s16 *)r->dma_area;
	spin_lock_irqsave(&lock, flags);
	copies++;
	now = 0;
	for (i = 0; i < r->dma_bytes / 2; i++) {
		a = abs((int)p[i]);
		now = max(now, a);
		if (a > peak[i & 3])
			peak[i & 3] = a;
		if (a > 0x4000) {
			foul("a sample of %d in the speakers' buffer", p[i]);
			break;
		}
	}
	spin_unlock_irqrestore(&lock, flags);
}

static int on_xfer(struct kretprobe_instance *ri, struct pt_regs *regs)
{
	*(void **)ri->data = (void *)regs_get_kernel_argument(regs, 0);
	return 0;
}

static int after_xfer(struct kretprobe_instance *ri, struct pt_regs *regs)
{
	look(*(void **)ri->data);
	return 0;
}

static int on_start(struct kprobe *p, struct pt_regs *regs)
{
	struct hdac_stream *s = (void *)regs_get_kernel_argument(regs, 0);
	unsigned long flags;

	look(s->substream);
	spin_lock_irqsave(&lock, flags);
	starts++;
	dma_running = true;
	ev_add("DMA-START", 0, s->stream_tag);
	spin_unlock_irqrestore(&lock, flags);
	return 0;
}

static int on_stop(struct kprobe *p, struct pt_regs *regs)
{
	struct hdac_stream *s = (void *)regs_get_kernel_argument(regs, 0);
	unsigned long flags;

	spin_lock_irqsave(&lock, flags);
	if (s->running)
		ev_add("DMA-STOP", 0, s->stream_tag);
	dma_running = false;
	spin_unlock_irqrestore(&lock, flags);
	return 0;
}

static struct kretprobe verb_probe = { .kp.symbol_name = "snd_hdac_bus_exec_verb_unlocked", .entry_handler = on_verb,
	.handler = after_verb, .data_size = sizeof(struct call), .maxactive = 64 };
static struct kretprobe xfer_probe = { .kp.symbol_name = "__snd_pcm_lib_xfer", .entry_handler = on_xfer,
	.handler = after_xfer, .data_size = sizeof(void *), .maxactive = 64 };
static struct kprobe start_probe = { .symbol_name = "snd_hdac_stream_start", .pre_handler = on_start };
static struct kprobe stop_probe = { .symbol_name = "snd_hdac_stream_stop", .pre_handler = on_stop };

static int log_show(struct seq_file *m, void *v)
{
	uint i;

	for (i = 0; i < nev; i++) {
		u32 c = evs[i].cmd;

		if (evs[i].what[0])
			seq_printf(m, "%s %u\n", evs[i].what, evs[i].res);
		else if ((c >> 16 & 0xf) == 7 || (c >> 16 & 0xf) == 0xf)
			seq_printf(m, "%02x %03x %02x = %x\n", c >> 20 & 0x7f, c >> 8 & 0xfff, c & 0xff, evs[i].res);
		else
			seq_printf(m, "%02x %x %04x = %x\n", c >> 20 & 0x7f, c >> 16 & 0xf, c & 0xffff, evs[i].res);
	}
	return 0;
}
DEFINE_SHOW_ATTRIBUTE(log);

static int state_show(struct seq_file *m, void *v)
{
	seq_printf(m, "violations=%u\nfirst=%s\namp=%d\nraised=%u\ngpio=%x/%x/%x\n", violations, first, !!AMP_ON(), amp_raised,
		   gpio_mask, gpio_dir, gpio_data);
	seq_printf(m, "copies=%u\npeak=%u %u %u %u\nnow=%u\nstarts=%u\nrunning=%d\n", copies, peak[0], peak[1], peak[2], peak[3], now, starts, dma_running);
	seq_printf(m, "spk=%x %x %x %x\nhp=%x %x\n", conv[0x0a], fmt[0x0a], digi[0x0a], chans[0x0a], conv[2], fmt[2]);
	seq_printf(m, "port=%04x %04x %04x %04x %04x\n", coef[0], coef[3], coef[4], coef[5], coef[0x36]);
	seq_printf(m, "jack=%04x %04x\nc1f=%04x\nssid=%08x\nverbs=%u\nafg=%u\nunsol=%x\npin1d=%08x\n", coef[0x33], coef[0x34], coef[0x1f],
		   now_ssid, seen, power[1], unsol[0x10], pins[0x1d]);
	return 0;
}
DEFINE_SHOW_ATTRIBUTE(state);

static ssize_t ctl_write(struct file *f, const char __user *u, size_t n, loff_t *pos)
{
	unsigned long flags;
	char b[32] = "";
	bool tell = false;

	if (n >= sizeof(b) || copy_from_user(b, u, n))
		return -EINVAL;
	strim(b);
	spin_lock_irqsave(&lock, flags);
	if (!strcmp(b, "clear")) {
		nev = violations = amp_raised = copies = starts = 0;
		first[0] = 0;
		memset(peak, 0, sizeof(peak));
	} else if (!strcmp(b, "plug") || !strcmp(b, "plug-lost")) {
		plugged = true;
		tell = !strcmp(b, "plug");
		ev_add("PLUG", 0, 0);
	} else if (!strcmp(b, "unplug") || !strcmp(b, "unplug-lost")) {
		plugged = false;
		tell = !strcmp(b, "unplug");
		ev_add("UNPLUG", 0, 0);
	} else if (!strcmp(b, "forget")) {
		forget_next = true;
	} else if (!strcmp(b, "lose")) {	/* deep sleep with no driver to put it back */
		chip_reset(false);
		now_ssid = vendor;
	} else if (!strcmp(b, "break count")) {
		break_count = true;
	} else if (!strcmp(b, "break coef")) {
		break_coef = true;
	} else if (!strcmp(b, "break conv")) {
		break_conv = true;
	} else if (!strcmp(b, "mend")) {
		break_count = break_coef = break_conv = false;
		lose_off = 0;
	} else if (!strncmp(b, "lose-off ", 9)) {
		if (kstrtouint(b + 9, 10, &lose_off))
			n = -EINVAL;
	} else {
		n = -EINVAL;
	}
	tell = tell && (unsol[0x10] & 0x80) && the_bus;
	spin_unlock_irqrestore(&lock, flags);
	if (tell) {	/* the kernel's snd_hdac_bus_queue_event(), which modules can't call */
		uint wp = (the_bus->unsol_wp + 1) % HDA_UNSOL_QUEUE_SIZE;

		the_bus->unsol_wp = wp;
		the_bus->unsol_queue[wp * 2] = (unsol[0x10] & 0x3f) << 26;
		the_bus->unsol_queue[wp * 2 + 1] = 1 << 4;
		schedule_work(&the_bus->unsol_work);
	}
	return n;
}
static const struct file_operations ctl_fops = { .owner = THIS_MODULE, .open = simple_open, .write = ctl_write };

/* the moment before the devices are told that the computer turns off */
static int on_reboot(struct notifier_block *n, unsigned long a, void *p)
{
	pr_err("fakecs4208: turning off, amplifiers %s, %u violations\n", AMP_ON() ? "on" : "off", violations);
	return NOTIFY_DONE;
}
static struct notifier_block reboot_nb = { .notifier_call = on_reboot };

static int __init fake_init(void)
{
	int err;

	evs = vzalloc(array_size(LOGMAX, sizeof(*evs)));
	if (!evs)
		return -ENOMEM;
	chip_reset(firmware);
	err = register_kretprobe(&verb_probe);
	if (err)
		goto e0;
	err = register_kretprobe(&xfer_probe);
	if (err)
		goto e1;
	err = register_kprobe(&start_probe);
	if (err)
		goto e2;
	err = register_kprobe(&stop_probe);
	if (err)
		goto e3;
	dir = debugfs_create_dir("fakecs4208", NULL);
	debugfs_create_file("log", 0444, dir, NULL, &log_fops);
	debugfs_create_file("state", 0444, dir, NULL, &state_fops);
	debugfs_create_file("ctl", 0200, dir, NULL, &ctl_fops);
	register_reboot_notifier(&reboot_nb);
	return 0;
e3:	unregister_kprobe(&start_probe);
e2:	unregister_kretprobe(&xfer_probe);
e1:	unregister_kretprobe(&verb_probe);
e0:	vfree(evs);
	return err;
}
module_init(fake_init);

static void __exit fake_exit(void)
{
	unregister_reboot_notifier(&reboot_nb);
	debugfs_remove(dir);
	unregister_kprobe(&stop_probe);
	unregister_kprobe(&start_probe);
	unregister_kretprobe(&xfer_probe);
	unregister_kretprobe(&verb_probe);
	pr_info("fakecs4208: %u verbs answered, %d missed\n", seen, verb_probe.nmissed);
	vfree(evs);
}
module_exit(fake_exit);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("fake CS4208 for LordOS's VM test");
