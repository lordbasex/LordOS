// SPDX-License-Identifier: GPL-2.0-only
/*
 * hid-touchbar-mac.c: the Touch Bar of the 2016-2017 MacBook Pros with a T1 chip (MacBookPro13,2, 13,3, 14,2, 14,3):
 * Escape, F1-F12, brightness, keyboard light, player and volume keys. LordOS package lordos-mac-touchbar.
 *
 * The T1 draws the bar itself and shows up as USB 05ac:8600 ("iBridge"). One of its interfaces is a boot keyboard with
 * one extra output field, the "mode", which picks what is drawn: Escape alone, Escape and F1-F12, Escape and the
 * special keys, or nothing. In every mode it reports Escape and F1-F12; what a key means is for the host to say. So
 * this driver does three things: it sets the mode, it follows the Fn key, and it renames F1-F12 while the special keys
 * are drawn. It creates no devices, changes no USB configuration and leaves the T1's other interfaces (camera, light
 * sensor) to the kernel's own drivers.
 *
 * It does nothing on any other computer: the module doesn't load (-ENODEV) unless DMI names one of those four Macs,
 * and there it drives only an interface with that mode field; anything else with the same USB id stays a plain keyboard.
 *
 * Based on Debian's linux 7.3.8, drivers/hid/hid-appletb-kbd.c, the driver for Macs with a T2 chip:
 *   Copyright (c) 2017-2018 Ronald Tschalär
 *   Copyright (c) 2022-2023 Kerem Karabay <kekrby@gmail.com>
 *   Copyright (c) 2024-2025 Aditya Garg <gargaditya08@live.com>
 * Taken from there and changed by the LordOS contributors, 2026-12-28.
 * The vendor form of the mode request and the T1's ACPI method are from apple-ib-drv (GPL-2.0):
 *   Copyright (c) 2017-2018 Ronald Tschalär
 */

#define pr_fmt(fmt) KBUILD_MODNAME ": " fmt

#include <linux/acpi.h>
#include <linux/bitmap.h>
#include <linux/delay.h>
#include <linux/dmi.h>
#include <linux/hid.h>
#include <linux/input.h>
#include <linux/jiffies.h>
#include <linux/module.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/suspend.h>
#include <linux/usb.h>
#include <linux/workqueue.h>

#define USB_ID_APPLE		0x05ac
#define USB_ID_APPLE_T1		0x8600

#define USAGE_MODE		0x00ff0004

#define MODE_FN			1	/* Escape, F1-F12 */
#define MODE_SPECIAL		2	/* Escape, brightness, keyboard light, player, volume */
#define MODE_OFF		3	/* dark, and no touch is reported */
#define MODE_UNKNOWN		0xff	/* nothing sent yet, or the T1 may have forgotten it */

#define BAR_KEYS		13	/* Escape, F1-F12 */
#define SEND_TRIES		5
#define WAKE_SETTLE_MS		1000

static bool fkeys_first;
module_param(fkeys_first, bool, 0644);
MODULE_PARM_DESC(fkeys_first, "Show F1-F12, and the special keys while Fn is held (default: the other way round)");

static unsigned int idle_off = 300;
module_param(idle_off, uint, 0644);
MODULE_PARM_DESC(idle_off, "Turn the bar off after this many seconds without a key or a touch; a key or the trackpad turns it on again (0: never; default 300)");

static bool wake_after_sleep = true;
module_param(wake_after_sleep, bool, 0644);
MODULE_PARM_DESC(wake_after_sleep, "After suspend to RAM, tell the T1 through ACPI that the computer is awake; without it the bar stays dark until a restart (default: on)");

static int request;
module_param(request, int, 0444);
MODULE_PARM_DESC(request, "How to ask for a mode (0: what is known for the model, 1: vendor request, 2: HID's own; default 0)");

struct touchbar {
	struct hid_device *hdev;
	unsigned int report_id;		/* of the mode field */
	bool vendor_request;		/* only the work item and, with it stopped, suspend and remove */
	int pointer[2];			/* where the trackpad was at the last look; only the work item */
	unsigned int failed;		/* requests refused in a row */

	struct input_handler handler;
	struct input_handle kbd_handle;
	struct input_handle tpd_handle;
	struct delayed_work work;	/* the only one that talks to the T1 while the bar is in use */

	spinlock_t lock;		/* protects what follows; taken inside input_dev.event_lock */
	struct input_dev *kbd;
	struct input_dev *tpd;
	unsigned long last_used;	/* jiffies */
	bool stopped;
	u8 mode;
	u16 down;			/* bar keys held, by slot */
	u16 renamed;			/* those of them that went out as a special key */
};

/* The firmware woke the computer and the T1 wasn't told yet. Not in struct touchbar: the T1 may come back as a new device. */
static bool t1_must_wake;

static const u16 special_keys[BAR_KEYS] = {
	0,				/* Escape is always Escape */
	KEY_BRIGHTNESSDOWN, KEY_BRIGHTNESSUP,
	0, 0,				/* F3 and F4 aren't drawn in this mode */
	KEY_KBDILLUMDOWN, KEY_KBDILLUMUP,
	KEY_PREVIOUSSONG, KEY_PLAYPAUSE, KEY_NEXTSONG,
	KEY_MUTE, KEY_VOLUMEDOWN, KEY_VOLUMEUP,
};

static int key_to_slot(unsigned int code)
{
	switch (code) {
	case KEY_ESC:
		return 0;
	case KEY_F1 ... KEY_F10:
		return code - KEY_F1 + 1;
	case KEY_F11 ... KEY_F12:
		return code - KEY_F11 + 11;
	default:
		return -1;
	}
}

/* ---- talking to the T1 ---- */

/*
 * Two forms of the request are known to work, each on the models named in touchbar_macs: a vendor request with the bare
 * value, and HID's own SET_REPORT. The T1 may stall either for a moment, so a stall is tried again.
 */
static int send_mode(struct touchbar *tb, bool vendor, u8 mode)
{
	struct usb_interface *intf = to_usb_interface(tb->hdev->dev.parent);
	struct usb_device *udev = interface_to_usbdev(intf);
	int try, ret = -ENOMEM;
	u8 *buf;

	buf = kmalloc(2, GFP_NOIO);
	if (!buf)
		return -ENOMEM;

	for (try = 0; try < SEND_TRIES; try++) {
		if (vendor) {
			buf[0] = mode;
			ret = usb_control_msg(udev, usb_sndctrlpipe(udev, 0), HID_REQ_SET_REPORT,
					      USB_DIR_OUT | USB_TYPE_VENDOR | USB_RECIP_INTERFACE,
					      (HID_OUTPUT_REPORT + 1) << 8 | tb->report_id,
					      intf->cur_altsetting->desc.bInterfaceNumber, buf, 1, 2000);
		} else {
			buf[0] = tb->report_id;
			buf[1] = mode;
			ret = hid_hw_raw_request(tb->hdev, tb->report_id, buf, 2, HID_OUTPUT_REPORT,
						 HID_REQ_SET_REPORT);
		}
		if (ret != -EPIPE)
			break;
		usleep_range(1000 << try, 3000 << try);
	}
	kfree(buf);

	return ret < 0 ? ret : 0;
}

static int set_mode(struct touchbar *tb, u8 mode)
{
	int ret;

	ret = send_mode(tb, tb->vendor_request, mode);
	if (ret == -EPIPE) {
		ret = send_mode(tb, !tb->vendor_request, mode);
		if (!ret)
			tb->vendor_request = !tb->vendor_request;
	}

	return ret;
}

/*
 * After suspend to RAM the T1 takes the mode and draws nothing until this ACPI method runs. Never call it at any other
 * moment: at boot it is reported to freeze a MacBookPro14,3.
 */
static void wake_t1(struct touchbar *tb)
{
	struct acpi_device *adev = acpi_dev_get_first_match_dev("APP7777", NULL, -1);
	acpi_status status;

	if (!adev) {
		hid_warn(tb->hdev, "no ACPI device for the T1: the bar may stay dark after sleep\n");
		return;
	}
	status = acpi_execute_simple_method(adev->handle, "SOCW", 1);
	if (ACPI_FAILURE(status))
		hid_warn(tb->hdev, "waking the T1 failed (%s)\n", acpi_format_exception(status));
	acpi_dev_put(adev);
}

/* ---- what the bar should show ---- */

static u8 wanted_mode(struct touchbar *tb)
{
	unsigned int idle = min(READ_ONCE(idle_off), 24U * 60 * 60);
	bool fn;

	lockdep_assert_held(&tb->lock);

	/* the key under a finger doesn't change */
	if (tb->down && (tb->mode == MODE_FN || tb->mode == MODE_SPECIAL))
		return tb->mode;
	if (idle && time_after_eq(jiffies, tb->last_used + idle * HZ))
		return MODE_OFF;
	fn = tb->kbd && test_bit(KEY_FN, tb->kbd->key);

	return fn != READ_ONCE(fkeys_first) ? MODE_FN : MODE_SPECIAL;
}

static void work_soon(struct touchbar *tb)
{
	lockdep_assert_held(&tb->lock);
	if (!tb->stopped)
		mod_delayed_work(system_freezable_wq, &tb->work, 0);
}

/* a key or a touch: the mode at once if another one is due, unless the T1 is refusing them (the work item tries again) */
static void used(struct touchbar *tb)
{
	lockdep_assert_held(&tb->lock);
	tb->last_used = jiffies;
	if (!READ_ONCE(tb->failed) && wanted_mode(tb) != tb->mode)
		work_soon(tb);
}

/*
 * A program that takes the keyboard for itself (EVIOCGRAB: the LordOS desktop, keyd) also hides its events from this
 * driver. The keys held can still be read, so while that lasts they are looked at a few times a second.
 */
static bool grabbed(struct input_dev *dev)
{
	return dev && rcu_access_pointer(dev->grab);
}

/* somebody is there: a key or a finger is down now, or the finger was elsewhere at the last look */
static bool in_use(struct touchbar *tb)
{
	bool moved = false;
	int i, v;

	lockdep_assert_held(&tb->lock);
	if (tb->tpd) {
		for (i = 0; i < 2; i++) {
			v = input_abs_get_val(tb->tpd, i ? ABS_Y : ABS_X);
			moved |= v != tb->pointer[i];
			tb->pointer[i] = v;
		}
		moved |= !bitmap_empty(tb->tpd->key, KEY_CNT);
	}

	return moved || (tb->kbd && !bitmap_empty(tb->kbd->key, KEY_CNT));
}

static void touchbar_work(struct work_struct *work)
{
	struct touchbar *tb = container_of(to_delayed_work(work), struct touchbar, work);
	unsigned int next_ms;
	bool look;
	u8 want;
	int ret = 0;

	if (xchg(&t1_must_wake, false)) {
		wake_t1(tb);
		msleep(WAKE_SETTLE_MS);
		spin_lock_irq(&tb->lock);
		tb->mode = MODE_UNKNOWN;
		spin_unlock_irq(&tb->lock);
	}

	spin_lock_irq(&tb->lock);
	look = grabbed(tb->kbd) || grabbed(tb->tpd);
	if (in_use(tb))
		tb->last_used = jiffies;
	want = wanted_mode(tb);
	if (want == tb->mode)
		want = MODE_UNKNOWN;
	spin_unlock_irq(&tb->lock);

	if (want != MODE_UNKNOWN) {
		ret = set_mode(tb, want);
		if (!ret) {
			if (tb->failed)
				hid_info(tb->hdev, "the Touch Bar answers again\n");
			WRITE_ONCE(tb->failed, 0);
		} else {
			WRITE_ONCE(tb->failed, tb->failed + 1);
			if (tb->failed == 1)
				hid_warn(tb->hdev, "could not set the Touch Bar's mode to %u (%d); trying again\n",
					 want, ret);
		}
	}

	spin_lock_irq(&tb->lock);
	if (want != MODE_UNKNOWN && !ret)
		tb->mode = want;
	if (!ret && wanted_mode(tb) != tb->mode)
		next_ms = 0;			/* a key came while the T1 was being told */
	else if (ret)
		next_ms = tb->failed < 6 ? 250U << tb->failed : 60 * MSEC_PER_SEC;
	else if (look)
		next_ms = 100;
	else
		next_ms = MSEC_PER_SEC;		/* for idle_off, a grab and the end of a sleep */
	/* not mod_delayed_work(): an event that came meanwhile has already asked for less */
	if (!tb->stopped)
		queue_delayed_work(system_freezable_wq, &tb->work, msecs_to_jiffies(next_ms));
	spin_unlock_irq(&tb->lock);
}

/* ---- the bar's keys ---- */

static int touchbar_event(struct hid_device *hdev, struct hid_field *field, struct hid_usage *usage, __s32 value)
{
	struct touchbar *tb = hid_get_drvdata(hdev);
	unsigned long flags;
	u16 bit, code = 0;
	int slot;

	if (!tb || (usage->hid & HID_USAGE_PAGE) != HID_UP_KEYBOARD || usage->type != EV_KEY)
		return 0;

	/* the bar has no other key; the T1 is known to report modifiers nobody pressed */
	slot = key_to_slot(usage->code);
	if (slot < 0)
		return 1;
	bit = BIT(slot);

	spin_lock_irqsave(&tb->lock, flags);
	if (value) {
		tb->down |= bit;
		if (tb->mode == MODE_SPECIAL && special_keys[slot])
			tb->renamed |= bit;
		else
			tb->renamed &= ~bit;
	} else {
		tb->down &= ~bit;
	}
	/* let go under the name it was pressed with, whatever is drawn by now */
	if (tb->renamed & bit)
		code = special_keys[slot];
	if (!value)
		tb->renamed &= ~bit;
	used(tb);
	spin_unlock_irqrestore(&tb->lock, flags);

	if (!code)
		return 0;
	input_event(field->hidinput->input, EV_KEY, code, value);

	return 1;
}

static int touchbar_input_configured(struct hid_device *hdev, struct hid_input *hidinput)
{
	int i;

	if (!hid_get_drvdata(hdev))
		return 0;
	/* the letters it announces stay: desktops, LordOS's too, take a device without them for a remote control */
	for (i = 0; i < BAR_KEYS; i++)
		if (special_keys[i])
			input_set_capability(hidinput->input, EV_KEY, special_keys[i]);

	return 0;
}

/* ---- the internal keyboard and trackpad: the Fn key, and whether anybody is there ---- */

static void internal_event(struct input_handle *handle, unsigned int type, unsigned int code, int value)
{
	struct touchbar *tb = handle->private;
	unsigned long flags;

	if (type == EV_SYN)
		return;
	spin_lock_irqsave(&tb->lock, flags);
	used(tb);
	spin_unlock_irqrestore(&tb->lock, flags);
}

static int internal_connect(struct input_handler *handler, struct input_dev *dev, const struct input_device_id *id)
{
	struct touchbar *tb = container_of(handler, struct touchbar, handler);
	bool kbd = test_bit(KEY_FN, dev->keybit);
	struct input_handle *handle = kbd ? &tb->kbd_handle : &tb->tpd_handle;
	int ret;

	if (handle->dev)
		return -EEXIST;

	memset(handle, 0, sizeof(*handle));
	handle->name = kbd ? "touchbar-kbd" : "touchbar-tpd";
	handle->dev = input_get_device(dev);
	handle->handler = handler;
	handle->private = tb;

	ret = input_register_handle(handle);
	if (ret)
		goto put;
	ret = input_open_device(handle);
	if (ret)
		goto unregister;

	spin_lock_irq(&tb->lock);
	*(kbd ? &tb->kbd : &tb->tpd) = dev;
	spin_unlock_irq(&tb->lock);

	return 0;

unregister:
	input_unregister_handle(handle);
put:
	input_put_device(dev);
	handle->dev = NULL;
	return ret;
}

static void internal_disconnect(struct input_handle *handle)
{
	struct touchbar *tb = handle->private;

	spin_lock_irq(&tb->lock);
	*(handle == &tb->kbd_handle ? &tb->kbd : &tb->tpd) = NULL;
	spin_unlock_irq(&tb->lock);

	input_close_device(handle);
	input_unregister_handle(handle);
	input_put_device(handle->dev);
	handle->dev = NULL;
}

/* these Macs have both on SPI (applespi) */
static const struct input_device_id internal_ids[] = {
	{
		.flags = INPUT_DEVICE_ID_MATCH_BUS | INPUT_DEVICE_ID_MATCH_KEYBIT,
		.bustype = BUS_SPI,
		.keybit = { [BIT_WORD(KEY_FN)] = BIT_MASK(KEY_FN) },
	},
	{
		.flags = INPUT_DEVICE_ID_MATCH_BUS | INPUT_DEVICE_ID_MATCH_KEYBIT,
		.bustype = BUS_SPI,
		.keybit = { [BIT_WORD(BTN_TOUCH)] = BIT_MASK(BTN_TOUCH) },
	},
	{}
};

/* ---- sleep ---- */

static void touchbar_stop(struct touchbar *tb)
{
	spin_lock_irq(&tb->lock);
	tb->stopped = true;
	spin_unlock_irq(&tb->lock);
	cancel_delayed_work_sync(&tb->work);
}

static int touchbar_suspend(struct hid_device *hdev, pm_message_t message)
{
	struct touchbar *tb = hid_get_drvdata(hdev);

	/* the bar keeps the T1 awake, so an automatic suspend isn't expected; there is nothing to do in one */
	if (!tb || PMSG_IS_AUTO(message))
		return 0;

	touchbar_stop(tb);
	if (message.event == PM_EVENT_SUSPEND)
		set_mode(tb, MODE_OFF);
	spin_lock_irq(&tb->lock);
	tb->mode = MODE_UNKNOWN;
	tb->down = 0;
	tb->renamed = 0;
	spin_unlock_irq(&tb->lock);

	return 0;
}

static int touchbar_resume(struct hid_device *hdev)
{
	struct touchbar *tb = hid_get_drvdata(hdev);

	if (!tb)
		return 0;
	spin_lock_irq(&tb->lock);
	tb->stopped = false;
	tb->failed = 0;
	tb->mode = MODE_UNKNOWN;
	tb->last_used = jiffies;
	work_soon(tb);
	spin_unlock_irq(&tb->lock);

	return 0;
}

/*
 * Only when the firmware really woke the computer: not after s2idle, nor after a sleep that was given up. The next look of
 * touchbar_work(), at most a second later, tells the T1.
 */
static int touchbar_pm_notify(struct notifier_block *nb, unsigned long event, void *unused)
{
	if (event == PM_POST_SUSPEND && pm_resume_via_firmware())
		WRITE_ONCE(t1_must_wake, READ_ONCE(wake_after_sleep));

	return NOTIFY_DONE;
}

static struct notifier_block touchbar_pm_nb = { .notifier_call = touchbar_pm_notify };

/* ---- the four Macs ---- */

#define MAC(name, vendor) { .matches = { DMI_MATCH(DMI_SYS_VENDOR, "Apple Inc."), \
					 DMI_EXACT_MATCH(DMI_PRODUCT_NAME, name) }, \
			    .driver_data = (void *)(vendor) }
/* true: owners report the vendor request working on it; false: HID's own request */
static const struct dmi_system_id touchbar_macs[] = {
	MAC("MacBookPro13,2", true),
	MAC("MacBookPro13,3", true),
	MAC("MacBookPro14,2", false),
	MAC("MacBookPro14,3", true),
	{}
};

static struct hid_field *find_mode_field(struct hid_device *hdev)
{
	struct hid_field *field = hid_find_field(hdev, HID_OUTPUT_REPORT, HID_GD_KEYBOARD, USAGE_MODE);

	if (!field) {
		hid_warn(hdev, "no Touch Bar mode in the T1's keyboard: left as a plain keyboard. Please tell LordOS\n");
		return NULL;
	}
	/* alone in a numbered report, one byte: what send_mode() writes */
	if (!field->report->id || field->report->maxfield != 1 || field->report_offset || field->report_size != 8 ||
	    field->report_count != 1) {
		hid_warn(hdev, "unknown Touch Bar mode (report %u, %u fields, offset %u, %u bits, %u values): left as a plain keyboard. Please tell LordOS\n",
			 field->report->id, field->report->maxfield, field->report_offset, field->report_size,
			 field->report_count);
		return NULL;
	}

	return field;
}

static int touchbar_probe(struct hid_device *hdev, const struct hid_device_id *id)
{
	const struct dmi_system_id *mac = dmi_first_match(touchbar_macs);
	struct hid_field *field;
	struct touchbar *tb;
	int ret;

	hid_set_drvdata(hdev, NULL);
	ret = hid_parse(hdev);
	if (ret)
		return ret;

	field = mac && hid_is_usb(hdev) ? find_mode_field(hdev) : NULL;
	if (!field) {
		/* hid-generic leaves the device to us, so serve it as hid-generic would */
		hdev->quirks |= HID_QUIRK_INPUT_PER_APP;
		return hid_hw_start(hdev, HID_CONNECT_DEFAULT);
	}

	tb = devm_kzalloc(&hdev->dev, sizeof(*tb), GFP_KERNEL);
	if (!tb)
		return -ENOMEM;
	tb->hdev = hdev;
	tb->report_id = field->report->id;
	tb->vendor_request = request ? request == 1 : !!mac->driver_data;
	tb->mode = MODE_UNKNOWN;
	tb->last_used = jiffies;
	spin_lock_init(&tb->lock);
	INIT_DELAYED_WORK(&tb->work, touchbar_work);
	hid_set_drvdata(hdev, tb);

	ret = hid_hw_start(hdev, HID_CONNECT_HIDINPUT | HID_CONNECT_HIDRAW);
	if (ret)
		return ret;
	if (!(hdev->claimed & HID_CLAIMED_INPUT)) {	/* it also starts with hidraw alone */
		ret = -ENODEV;
		goto stop;
	}
	ret = hid_hw_open(hdev);
	if (ret)
		goto stop;
	/* an automatically suspended T1 is reported to forget the mode */
	ret = hid_hw_power(hdev, PM_HINT_FULLON);
	if (ret)
		goto close;

	tb->handler.event = internal_event;
	tb->handler.connect = internal_connect;
	tb->handler.disconnect = internal_disconnect;
	tb->handler.name = "touchbar";
	tb->handler.id_table = internal_ids;
	ret = input_register_handler(&tb->handler);
	if (ret)
		goto power;

	spin_lock_irq(&tb->lock);
	work_soon(tb);
	spin_unlock_irq(&tb->lock);
	hid_info(hdev, "Touch Bar of the %s, %s request (LordOS's driver, not tested on a real Mac yet)\n", mac->matches[1].substr,
		 tb->vendor_request ? "vendor" : "HID");

	return 0;

power:
	hid_hw_power(hdev, PM_HINT_NORMAL);
close:
	hid_hw_close(hdev);
stop:
	hid_hw_stop(hdev);
	return ret;
}

static void touchbar_remove(struct hid_device *hdev)
{
	struct touchbar *tb = hid_get_drvdata(hdev);

	if (!tb) {
		hid_hw_stop(hdev);
		return;
	}

	input_unregister_handler(&tb->handler);
	touchbar_stop(tb);
	set_mode(tb, MODE_OFF);		/* dark, as the kernel's own drivers leave it */
	hid_hw_power(hdev, PM_HINT_NORMAL);
	hid_hw_close(hdev);
	hid_hw_stop(hdev);
}

/*
 * The group keeps the interface with the light sensor out: HID core puts that one in HID_GROUP_SENSOR_HUB, so
 * hid-sensor-hub goes on driving it. What loads this module is lordos-mac-touchbar.rules.
 */
static const struct hid_device_id touchbar_ids[] = {
	{ HID_DEVICE(BUS_USB, HID_GROUP_GENERIC, USB_ID_APPLE, USB_ID_APPLE_T1) },
	{}
};

static struct hid_driver touchbar_driver = {
	.name = "hid-touchbar-mac",
	.id_table = touchbar_ids,
	.probe = touchbar_probe,
	.remove = touchbar_remove,
	.event = touchbar_event,
	.input_configured = touchbar_input_configured,
	.suspend = pm_ptr(touchbar_suspend),
	.resume = pm_ptr(touchbar_resume),
	.reset_resume = pm_ptr(touchbar_resume),
};

static int __init touchbar_init(void)
{
	int ret;

	if (!dmi_check_system(touchbar_macs))
		return -ENODEV;
	ret = register_pm_notifier(&touchbar_pm_nb);
	if (ret)
		return ret;
	ret = hid_register_driver(&touchbar_driver);
	if (ret)
		unregister_pm_notifier(&touchbar_pm_nb);

	return ret;
}
module_init(touchbar_init);

static void __exit touchbar_exit(void)
{
	hid_unregister_driver(&touchbar_driver);
	unregister_pm_notifier(&touchbar_pm_nb);
}
module_exit(touchbar_exit);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Touch Bar keys of 2016-2017 MacBook Pros with a T1 chip (LordOS)");
MODULE_AUTHOR("Ronald Tschalär, Kerem Karabay, Aditya Garg; LordOS");
