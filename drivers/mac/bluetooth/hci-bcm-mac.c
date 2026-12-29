// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * hci-bcm-mac.c: Bluetooth of the MacBook9,1, MacBook10,1, MacBookPro13,1 and MacBookPro14,1, whose Broadcom BCM4350C0
 * is on a serial port. LordOS package lordos-mac-bluetooth, docs/MAC-DRIVERS.md. Not tested on a real Mac yet.
 *
 * Made from the parts of Debian's linux 6.12.122-1 that serve these machines, drivers/bluetooth/hci_bcm.c and
 * hci_serdev.c (GPL-2.0-or-later; SOURCES has their checksums):
 *   Copyright (C) 2015  Intel Corporation
 *   Copyright (C) 2017  Linaro, Ltd., Rob Herring <robh@kernel.org>
 *   Copyright (C) 2000-2001  Qualcomm Incorporated
 *   Copyright (C) 2002-2003  Maxim Krasnyansky <maxk@qualcomm.com>
 *   Copyright (C) 2004-2005  Marcel Holtmann <marcel@holtmann.org>
 * and, for the Apple methods (BTPU, BTPD, BTLP, "baud"), the work of Lukas Wunner in hci_bcm.c.
 *
 * Taken from there and changed by the LordOS contributors, 2026-12-28.
 *
 * What it does differently from the kernel's driver, all of it at start. The cause of the failures there is not proven:
 *  1. No baud rate command (0xfc18) before the chip's reset. The firmware tables say the chip already runs at 3 Mbaud
 *     and the port is opened at that speed; the kernel sends it anyway, as the chip's very first command, and a chip
 *     that is up refuses it (0x0c, "Command Disallowed", logged as -16).
 *  2. BT_WAKE (BTLP) is released while the chip is off and not touched again while it starts. The kernel holds it low
 *     through the power-up and releases it right after.
 *  3. It waits 350 ms after the power-up. On the MacBookPro13,2, 13,3, 14,2 and 14,3, where the kernel's driver works,
 *     the chip gets that long: BTPU waits 250 ms in their firmware tables, and the kernel 100 more. In the tables of
 *     the 13,1 and 14,1 BTPU waits 10 ms.
 *  4. It sends one reset of its own before the kernel's start-up commands. A chip that doesn't answer it is switched off
 *     and on again, up to MACBT_TRIES times.
 * Left out: the chip's debugging switch (set_diag).
 *
 * A module of its own beside the kernel's hci_uart, which serves many other machines and is not replaced:
 *  - it does not load (-ENODEV) unless DMI names one of the four Macs;
 *  - it takes only the device BCM2E7C, and only with Apple's three methods and the "baud" property. If it refuses or
 *    fails before it takes the device, the kernel goes on with hci_uart;
 *  - it has no alias for the device: a udev rule loads it before hci_uart, only on the four Macs
 *    (79-lordos-mac-bluetooth.rules, which repeats the list below).
 */

#include <linux/acpi.h>
#include <linux/delay.h>
#include <linux/dmi.h>
#include <linux/module.h>
#include <linux/pm.h>
#include <linux/serdev.h>
#include <linux/skbuff.h>
#include <linux/workqueue.h>
#include <linux/unaligned.h>

#include <net/bluetooth/bluetooth.h>
#include <net/bluetooth/hci_core.h>

/* exported by the kernel's btbcm; its header is private (drivers/bluetooth/btbcm.h), the same in 6.12.122 and 7.3.8 */
int btbcm_set_bdaddr(struct hci_dev *hdev, const bdaddr_t *bdaddr);
int btbcm_initialize(struct hci_dev *hdev, bool *fw_load_done, bool use_autobaud_mode);
int btbcm_finalize(struct hci_dev *hdev, bool *fw_load_done, bool use_autobaud_mode);

#define MACBT_TRIES		4
#define MACBT_POWER_UP_MS	350
#define MACBT_POWER_OFF_MS	100	/* the kernel's own wait; doubled at each new try */
/* longer than HCI_CMD_TIMEOUT: before that the Bluetooth core would not send the next command */
#define MACBT_ANSWER_TIMEOUT	msecs_to_jiffies(2500)

struct macbt {
	struct serdev_device	*serdev;
	struct hci_dev		*hdev;
	acpi_handle		btpu, btpd, btlp;
	u32			speed;

	struct work_struct	tx_work;
	struct sk_buff_head	txq;

	/* the packet being received; only the port's receive path touches it, except macbt_rx_reset() */
	struct mutex		rx_lock;
	struct sk_buff		*rx_skb;
	const struct macbt_pkt	*rx_pkt;
	unsigned int		rx_want;
};

/* ---- Apple's ACPI methods ---- */

static int macbt_power(struct macbt *bt, bool on)
{
	return ACPI_FAILURE(acpi_evaluate_object(on ? bt->btpu : bt->btpd, NULL, NULL, NULL)) ? -EIO : 0;
}

/* BTLP(0) lets go of BT_WAKE, BTLP(1) drives it low: the chip may sleep */
static int macbt_low_power(struct macbt *bt, bool sleep)
{
	return ACPI_FAILURE(acpi_execute_simple_method(bt->btlp, NULL, sleep)) ? -EIO : 0;
}

/* ---- receiving ---- */

struct macbt_pkt {
	u8	type;
	u8	hlen;		/* bytes after the type and before the data */
	u8	loff, lsize;	/* where in them the data's length is, and its size; 0: no data */
	u16	max;
	int	(*recv)(struct hci_dev *hdev, struct sk_buff *skb);
};

static const struct macbt_pkt macbt_pkts[] = {
	{ HCI_ACLDATA_PKT, HCI_ACL_HDR_SIZE,   2, 2, HCI_MAX_FRAME_SIZE, hci_recv_frame },
	{ HCI_SCODATA_PKT, HCI_SCO_HDR_SIZE,   2, 1, HCI_MAX_SCO_SIZE,   hci_recv_frame },
	{ HCI_EVENT_PKT,   HCI_EVENT_HDR_SIZE, 1, 1, HCI_MAX_EVENT_SIZE, hci_recv_frame },
	{ HCI_ISODATA_PKT, HCI_ISO_HDR_SIZE,   2, 2, HCI_MAX_FRAME_SIZE, hci_recv_frame },
	/* Broadcom's own: link manager diagnostics and three empty ones */
	{ 0x07, 63, 0, 0, 63, hci_recv_diag },
	{ 0x00,  0, 0, 0,  0, hci_recv_diag },
	{ 0x31,  0, 0, 0,  0, hci_recv_diag },
	{ 0x34,  0, 0, 0,  0, hci_recv_diag },
};

/* rx_lock held */
static void macbt_rx_drop(struct macbt *bt)
{
	kfree_skb(bt->rx_skb);
	bt->rx_skb = NULL;
}

static void macbt_rx_reset(struct macbt *bt)
{
	mutex_lock(&bt->rx_lock);
	macbt_rx_drop(bt);
	mutex_unlock(&bt->rx_lock);
}

/* rx_lock held; the header is complete: how much data follows. Negative: not a packet */
static int macbt_rx_data_len(const struct macbt_pkt *p, const struct sk_buff *skb)
{
	unsigned int len;

	if (!p->lsize)
		return 0;
	if (p->lsize == 1)
		len = skb->data[p->loff];
	else
		len = get_unaligned_le16(skb->data + p->loff);
	if (p->type == HCI_ISODATA_PKT)
		len = hci_iso_data_len(len);
	return len > skb_tailroom(skb) ? -EMSGSIZE : (int)len;
}

static size_t macbt_receive_buf(struct serdev_device *serdev, const u8 *data, size_t count)
{
	struct macbt *bt = serdev_device_get_drvdata(serdev);
	struct hci_dev *hdev = bt->hdev;
	size_t left = count;

	/* the port is open before the Bluetooth core is ready for this device, and the chip may be talking already */
	if (!test_bit(HCI_RUNNING, &hdev->flags))
		return count;

	mutex_lock(&bt->rx_lock);
	for (;;) {
		const struct macbt_pkt *p = bt->rx_pkt;
		unsigned int n;
		int len;

		if (!bt->rx_skb) {
			if (!left)
				break;
			for (p = macbt_pkts; p < macbt_pkts + ARRAY_SIZE(macbt_pkts); p++)
				if (p->type == *data)
					break;
			if (p == macbt_pkts + ARRAY_SIZE(macbt_pkts)) {
				hdev->stat.err_rx++;
				bt_dev_dbg(hdev, "unknown packet type 0x%02x, %zu bytes dropped", *data, left);
				break;
			}
			bt->rx_skb = bt_skb_alloc(max_t(unsigned int, p->max, 1), GFP_KERNEL);
			if (!bt->rx_skb) {
				hdev->stat.err_rx++;
				break;
			}
			hci_skb_pkt_type(bt->rx_skb) = p->type;
			bt->rx_pkt = p;
			bt->rx_want = p->hlen;
			data++;
			left--;
		}

		n = min_t(size_t, bt->rx_want, left);
		skb_put_data(bt->rx_skb, data, n);
		bt->rx_want -= n;
		data += n;
		left -= n;
		if (bt->rx_want)
			break;

		if (bt->rx_skb->len == p->hlen) {
			len = macbt_rx_data_len(p, bt->rx_skb);
			if (len < 0) {
				hdev->stat.err_rx++;
				bt_dev_err_ratelimited(hdev, "packet too long, dropped");
				macbt_rx_drop(bt);
				break;
			}
			if (len) {
				bt->rx_want = len;
				continue;
			}
		}
		p->recv(hdev, bt->rx_skb);
		bt->rx_skb = NULL;
	}
	mutex_unlock(&bt->rx_lock);

	hdev->stat.byte_rx += count;
	return count;
}

/* ---- sending ---- */

static void macbt_tx_work(struct work_struct *work)
{
	struct macbt *bt = container_of(work, struct macbt, tx_work);
	struct hci_dev *hdev = bt->hdev;
	struct sk_buff *skb;

	while ((skb = skb_dequeue(&bt->txq))) {
		int len = serdev_device_write_buf(bt->serdev, skb->data, skb->len);

		if (len < 0) {
			hdev->stat.err_tx++;
			kfree_skb(skb);
			continue;
		}
		hdev->stat.byte_tx += len;
		skb_pull(skb, len);
		if (skb->len) {	/* the port is full: write_wakeup() calls again */
			skb_queue_head(&bt->txq, skb);
			break;
		}
		switch (hci_skb_pkt_type(skb)) {
		case HCI_COMMAND_PKT:
			hdev->stat.cmd_tx++;
			break;
		case HCI_ACLDATA_PKT:
			hdev->stat.acl_tx++;
			break;
		case HCI_SCODATA_PKT:
			hdev->stat.sco_tx++;
			break;
		}
		kfree_skb(skb);
	}
}

static void macbt_write_wakeup(struct serdev_device *serdev)
{
	struct macbt *bt = serdev_device_get_drvdata(serdev);

	schedule_work(&bt->tx_work);
}

static const struct serdev_device_ops macbt_serdev_ops = {
	.receive_buf	= macbt_receive_buf,
	.write_wakeup	= macbt_write_wakeup,
};

/* ---- the Bluetooth core's side ---- */

static int macbt_send(struct hci_dev *hdev, struct sk_buff *skb)
{
	struct macbt *bt = hci_get_drvdata(hdev);

	memcpy(skb_push(skb, 1), &hci_skb_pkt_type(skb), 1);
	skb_queue_tail(&bt->txq, skb);
	schedule_work(&bt->tx_work);
	return 0;
}

static int macbt_flush(struct hci_dev *hdev)
{
	struct macbt *bt = hci_get_drvdata(hdev);

	cancel_work_sync(&bt->tx_work);
	skb_queue_purge(&bt->txq);
	serdev_device_write_flush(bt->serdev);
	return 0;
}

/* as in the kernel's driver, the port stays open and the chip on while Bluetooth is off in the desktop */
static int macbt_open(struct hci_dev *hdev)
{
	macbt_rx_reset(hci_get_drvdata(hdev));
	return 0;
}

static int macbt_close(struct hci_dev *hdev)
{
	return macbt_flush(hdev);
}

/* Off, BT_WAKE released, on. Flow control and RTS stay as the kernel's driver has them: these chips read the line at
 * power-up to choose a mode.
 */
static int macbt_power_cycle(struct macbt *bt, unsigned int off_ms)
{
	int err;

	err = macbt_power(bt, false);
	if (err)
		return err;
	msleep(off_ms);
	macbt_flush(bt->hdev);

	err = macbt_low_power(bt, false);
	if (err)
		return err;
	err = macbt_power(bt, true);
	if (err)
		return err;
	msleep(MACBT_POWER_UP_MS);
	macbt_rx_reset(bt);	/* what the line picked up meanwhile */
	return 0;
}

static int macbt_setup(struct hci_dev *hdev)
{
	struct macbt *bt = hci_get_drvdata(hdev);
	bool fw_load_done = false;
	unsigned int i;
	int err = -EIO;

	for (i = 0; i < MACBT_TRIES; i++) {
		struct sk_buff *skb;

		err = macbt_power_cycle(bt, MACBT_POWER_OFF_MS << i);
		if (err) {
			bt_dev_err(hdev, "the Mac's firmware could not switch the chip on or off (%d)", err);
			return err;
		}
		skb = __hci_cmd_sync(hdev, HCI_OP_RESET, 0, NULL, MACBT_ANSWER_TIMEOUT);
		if (!IS_ERR(skb)) {
			kfree_skb(skb);
			if (i)
				bt_dev_info(hdev, "the chip answered at try %u", i + 1);
			/* as the kernel's driver: these Macs have no firmware file, the chip runs what it has inside */
			err = btbcm_initialize(hdev, &fw_load_done, false);
			if (err || !fw_load_done)
				return err;
			return btbcm_finalize(hdev, &fw_load_done, false);
		}
		err = PTR_ERR(skb);
		if (err == -EINTR || err == -ENODEV)
			return err;
		bt_dev_warn(hdev, "the chip did not answer (%d), try %u of %u", err, i + 1, MACBT_TRIES);
	}
	bt_dev_err(hdev, "the chip does not answer. A full shutdown with the charger unplugged for half a minute has been reported to help");
	return err;
}

static bool macbt_wakeup(struct hci_dev *hdev)
{
	return true;	/* as the kernel's driver says */
}

/* ---- the device ---- */

static int macbt_get_resources(struct macbt *bt)
{
	struct acpi_device *adev = ACPI_COMPANION(&bt->serdev->dev);
	const union acpi_object *baud;
	u64 speed;

	if (!adev ||
	    ACPI_FAILURE(acpi_get_handle(adev->handle, "BTPU", &bt->btpu)) ||
	    ACPI_FAILURE(acpi_get_handle(adev->handle, "BTPD", &bt->btpd)) ||
	    ACPI_FAILURE(acpi_get_handle(adev->handle, "BTLP", &bt->btlp)))
		return -ENODEV;
	if (acpi_dev_get_property(adev, "baud", ACPI_TYPE_BUFFER, &baud) || baud->buffer.length != 8)
		return -ENODEV;
	speed = get_unaligned_le64(baud->buffer.pointer);
	if (speed < 9600 || speed > 4000000)
		return -ENODEV;
	bt->speed = speed;
	return 0;
}

static int macbt_probe(struct serdev_device *serdev)
{
	struct hci_dev *hdev;
	struct macbt *bt;
	int err;

	bt = devm_kzalloc(&serdev->dev, sizeof(*bt), GFP_KERNEL);
	if (!bt)
		return -ENOMEM;
	bt->serdev = serdev;
	err = macbt_get_resources(bt);
	if (err)
		return err;
	INIT_WORK(&bt->tx_work, macbt_tx_work);
	skb_queue_head_init(&bt->txq);
	mutex_init(&bt->rx_lock);

	hdev = hci_alloc_dev();
	if (!hdev)
		return -ENOMEM;
	bt->hdev = hdev;
	hdev->bus = HCI_UART;
	hdev->manufacturer = 15;	/* Broadcom */
	hdev->open = macbt_open;
	hdev->close = macbt_close;
	hdev->flush = macbt_flush;
	hdev->setup = macbt_setup;
	hdev->send = macbt_send;
	hdev->wakeup = macbt_wakeup;
	hdev->set_bdaddr = btbcm_set_bdaddr;
	hci_set_drvdata(hdev, bt);
	SET_HCIDEV_DEV(hdev, &serdev->dev);

	serdev_device_set_drvdata(serdev, bt);
	serdev_device_set_client_ops(serdev, &macbt_serdev_ops);
	err = serdev_device_open(serdev);
	if (err)
		goto err_free;
	serdev_device_set_baudrate(serdev, bt->speed);

	/* macbt_setup() runs from here, in the Bluetooth core's own thread: the boot does not wait for it */
	err = hci_register_dev(hdev);
	if (err < 0)
		goto err_close;
	return 0;

err_close:
	serdev_device_close(serdev);
	cancel_work_sync(&bt->tx_work);
err_free:
	hci_free_dev(hdev);
	return err;
}

static void macbt_remove(struct serdev_device *serdev)
{
	struct macbt *bt = serdev_device_get_drvdata(serdev);

	hci_unregister_dev(bt->hdev);
	macbt_power(bt, false);
	serdev_device_close(serdev);
	cancel_work_sync(&bt->tx_work);
	skb_queue_purge(&bt->txq);
	macbt_rx_reset(bt);
	hci_free_dev(bt->hdev);
}

/* sleep of the whole computer: the steps and times of the kernel's driver */
static int macbt_suspend(struct device *dev)
{
	struct macbt *bt = dev_get_drvdata(dev);

	serdev_device_set_flow_control(bt->serdev, false);
	serdev_device_set_rts(bt->serdev, false);
	if (macbt_low_power(bt, true))
		dev_warn(dev, "could not let the chip sleep\n");
	msleep(15);
	return 0;
}

static int macbt_resume(struct device *dev)
{
	struct macbt *bt = dev_get_drvdata(dev);

	if (macbt_low_power(bt, false))
		dev_warn(dev, "could not wake the chip\n");
	msleep(15);
	serdev_device_set_rts(bt->serdev, true);
	serdev_device_set_flow_control(bt->serdev, true);
	return 0;
}

static DEFINE_SIMPLE_DEV_PM_OPS(macbt_pm_ops, macbt_suspend, macbt_resume);

/* It has no alias: MacBook8,1 and the four Touch Bar models have the same device and stay with hci_uart */
static const struct acpi_device_id macbt_acpi_ids[] = {
	{ .id = "BCM2E7C" },
	{}
};

static struct serdev_device_driver macbt_driver = {
	.probe	= macbt_probe,
	.remove	= macbt_remove,
	.driver	= {
		.name			= "hci_bcm_mac",
		.acpi_match_table	= macbt_acpi_ids,
		.pm			= pm_sleep_ptr(&macbt_pm_ops),
	},
};

#define MAC(name) { .matches = { DMI_EXACT_MATCH(DMI_SYS_VENDOR, "Apple Inc."), DMI_EXACT_MATCH(DMI_PRODUCT_NAME, name) } }
static const struct dmi_system_id macbt_macs[] = {
	MAC("MacBook9,1"), MAC("MacBook10,1"), MAC("MacBookPro13,1"), MAC("MacBookPro14,1"),
	{}
};

static int __init macbt_init(void)
{
	if (!dmi_check_system(macbt_macs))
		return -ENODEV;
	return serdev_device_driver_register(&macbt_driver);
}
module_init(macbt_init);

static void __exit macbt_exit(void)
{
	serdev_device_driver_unregister(&macbt_driver);
}
module_exit(macbt_exit);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Serial-port Bluetooth of the MacBook9,1, MacBook10,1, MacBookPro13,1 and 14,1 (LordOS)");
MODULE_AUTHOR("Marcel Holtmann, Rob Herring, Lukas Wunner and the hci_uart authors; LordOS");
