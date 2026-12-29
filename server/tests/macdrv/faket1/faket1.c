// SPDX-License-Identifier: GPL-2.0-only
/*
 * faket1.c: FOR A THROWAWAY VM ONLY, never packaged (server/tests/macdrv/vm.sh, docs/MAC-DRIVERS.md). A USB gadget (on dummy_hcd) that behaves like the T1's two HID interfaces, as far
 * as public notes say. The report descriptors are RECONSTRUCTED from the published usages, report ids and offsets: the
 * real 83 and 634 byte descriptors are not published. It answers in the kernel, so it also works while tasks are frozen.
 *   debugfs faket1/key     write: raw bytes of an input report of the keyboard interface
 *   debugfs faket1/log     read: one line per mode/display request: <ms> <v|c|d> <value>; write: clear
 *   debugfs faket1/plug    write 0/1
 *   debugfs faket1/pending read: input reports the host hasn't fetched yet
 */
#include <linux/module.h>
#include <linux/debugfs.h>
#include <linux/hid.h>
#include <linux/slab.h>
#include <linux/usb/composite.h>
#include <linux/unaligned.h>
#include <linux/platform_device.h>

static int variant; module_param(variant, int, 0644); /* 0 T1; 1 no mode field; 2 mode as 16 bit; 3 mode after another field; 4 no report id; 5 broken descriptor */
static int pid = 0x8600; module_param(pid, int, 0444);
static bool nosensor; module_param(nosensor, bool, 0444); /* leave out the light sensor's interface: its driver has a locking bug of its own, and lockdep stops looking after the first */
static int stall_vendor; module_param(stall_vendor, int, 0644); /* -1 always, n: the next n */
static int stall_class; module_param(stall_class, int, 0644);

static const u8 kbd0[] = {
	0x05,1, 0x09,6, 0xa1,1, 0x85,1,
	0x05,7, 0x19,0xe0, 0x29,0xe7, 0x15,0, 0x25,1, 0x75,1, 0x95,8, 0x81,2,
	0x95,1, 0x75,8, 0x81,1,
	0x95,6, 0x75,8, 0x15,0, 0x26,0xff,0, 0x05,7, 0x19,0, 0x2a,0xff,0, 0x81,0,
	0x85,2, 0x06,0xff,0, 0x09,4, 0x15,0, 0x26,0xff,0, 0x75,8, 0x95,1, 0x91,2,
	0xc0 };
static const u8 kbd1[] = {
	0x05,1, 0x09,6, 0xa1,1, 0x85,1,
	0x05,7, 0x19,0xe0, 0x29,0xe7, 0x15,0, 0x25,1, 0x75,1, 0x95,8, 0x81,2,
	0x95,1, 0x75,8, 0x81,1,
	0x95,6, 0x75,8, 0x15,0, 0x26,0xff,0, 0x05,7, 0x19,0, 0x2a,0xff,0, 0x81,0, 0xc0 };
static const u8 kbd2[] = {
	0x05,1, 0x09,6, 0xa1,1, 0x85,1,
	0x05,7, 0x19,0, 0x2a,0xff,0, 0x15,0, 0x26,0xff,0, 0x95,8, 0x75,8, 0x81,0,
	0x85,2, 0x06,0xff,0, 0x09,4, 0x15,0, 0x26,0xff,0, 0x75,16, 0x95,1, 0x91,2, 0xc0 };
static const u8 kbd3[] = {
	0x05,1, 0x09,6, 0xa1,1, 0x85,1,
	0x05,7, 0x19,0, 0x2a,0xff,0, 0x15,0, 0x26,0xff,0, 0x95,8, 0x75,8, 0x81,0,
	0x85,2, 0x06,0xff,0, 0x09,5, 0x15,0, 0x26,0xff,0, 0x75,8, 0x95,1, 0x91,2, 0x09,4, 0x91,2, 0xc0 };
static const u8 kbd4[] = {
	0x05,1, 0x09,6, 0xa1,1,
	0x05,7, 0x19,0, 0x2a,0xff,0, 0x15,0, 0x26,0xff,0, 0x95,8, 0x75,8, 0x81,0,
	0x06,0xff,0, 0x09,4, 0x15,0, 0x26,0xff,0, 0x75,8, 0x95,1, 0x91,2, 0xc0 };
static const u8 kbd5[] = { 0x05,1, 0x09,6, 0xa1,1, 0x85,1, 0xa1,1, 0x91,2, 0x75,0xff };
static const struct { const u8 *d; u16 n; } kbds[] = {
	{ kbd0, sizeof kbd0 }, { kbd1, sizeof kbd1 }, { kbd2, sizeof kbd2 }, { kbd3, sizeof kbd3 }, { kbd4, sizeof kbd4 }, { kbd5, sizeof kbd5 } };

/* the light sensor and the display page, in the order the 14,3's log names the collections */
static const u8 sens[] = {
	0x05,0x20, 0x09,0x41, 0xa1,1, 0x85,1,
	0x15,0, 0x25,5, 0x75,8, 0x95,1,
	0x0a,0x16,3, 0xa1,2, 0x1a,0x40,8, 0x2a,0x45,8, 0xb1,0, 0xc0,
	0x25,3, 0x0a,0x09,3, 0xa1,2, 0x1a,0x30,8, 0x2a,0x32,8, 0xb1,0, 0xc0,
	0x25,6, 0x0a,0x19,3, 0xa1,2, 0x1a,0x50,8, 0x2a,0x55,8, 0xb1,0, 0xc0,
	0x0a,0x0e,3, 0x15,0, 0x27,0xff,0xff,0xff,0x7f, 0x75,32, 0x95,1, 0xb1,2,
	0x15,0, 0x25,7, 0x75,8, 0x95,1,
	0x0a,0x01,2, 0xa1,2, 0x1a,0,8, 0x2a,6,8, 0x81,0, 0xc0,
	0x0a,0x02,2, 0xa1,2, 0x1a,0x10,8, 0x2a,0x15,8, 0x81,0, 0xc0,
	0x0a,0xd1,4, 0x15,0, 0x27,0xff,0xff,0xff,0x7f, 0x75,32, 0x95,1, 0x81,2,
	0xc0,
	0x06,0x12,0xff, 0x09,1, 0xa1,1, 0x85,2, 0x15,0, 0x26,0xff,0, 0x75,8, 0x95,1,
	0x09,0x20, 0xb1,2, 0x09,0x21, 0xb1,2, 0x95,8, 0x09,0x22, 0xb1,2,
	0x85,3, 0x09,0x51, 0x75,64, 0x95,1, 0x81,2,
	0xc0 };

struct t1f { struct usb_function f; struct usb_ep *ep; bool sensor, dummy; };
static struct t1f fn[4];
static struct usb_configuration cfg;
static struct usb_composite_dev *the_cdev;
static struct dentry *dir;
static bool configured;
static u32 lux = 21;

static DEFINE_SPINLOCK(loglock);
static struct { u32 ms; char what; u8 val; } lg[4096];
static int nlg;
static void note(char what, u8 val)
{
	unsigned long fl;
	spin_lock_irqsave(&loglock, fl);
	if (nlg < 4096) { lg[nlg].ms = jiffies_to_msecs(jiffies); lg[nlg].what = what; lg[nlg++].val = val; }
	spin_unlock_irqrestore(&loglock, fl);
}

static struct usb_interface_descriptor idesc[4];
static struct usb_endpoint_descriptor edesc[4];
static struct t1_hid_desc { u8 l, t; __le16 v; u8 c, n, t1; __le16 rl; } __packed hdesc[4];
static struct usb_descriptor_header *hs[4][4];

static void ep0_done(struct usb_ep *ep, struct usb_request *req)
{
	u32 what = (u32)(uintptr_t)req->context;
	if (!req->status && what)
		note(what & 0xff, ((u8 *)req->buf)[what >> 8]);
}

static bool stalls(int *n) { if (*n < 0) return true; if (*n > 0) { (*n)--; return true; } return false; }

static int t1_setup(struct usb_function *f, const struct usb_ctrlrequest *c)
{
	struct t1f *t = container_of(f, struct t1f, f);
	struct usb_composite_dev *cdev = f->config->cdev;
	struct usb_request *req = cdev->req;
	u16 v = le16_to_cpu(c->wValue), len = le16_to_cpu(c->wLength);
	const u8 *d; int n = -1; u8 *b = req->buf;

	req->context = NULL;
	if (c->bRequestType == 0x81 && c->bRequest == USB_REQ_GET_DESCRIPTOR && (v >> 8) == 0x22) {
		if (t->sensor) { d = sens; n = sizeof sens; } else { d = kbds[variant].d; n = kbds[variant].n; }
		memcpy(b, d, n);
	} else if (c->bRequestType == 0x81 && c->bRequest == USB_REQ_GET_DESCRIPTOR && (v >> 8) == 0x21) {
		n = sizeof hdesc[0]; memcpy(b, &hdesc[t - fn], n);
	} else if (c->bRequestType == 0xa1 && c->bRequest == HID_REQ_GET_REPORT) {
		memset(b, 0, 64); b[0] = v & 0xff; n = min_t(int, len, 64);
		if (t->sensor && v == 0x0101) { b[1] = 1; b[2] = 1; put_unaligned_le32(lux, b + 3); n = 7; }
		if (t->sensor && v == 0x0302) { b[1] = 5; b[2] = 1; n = 11; }
	} else if (c->bRequestType == 0x21 && c->bRequest == HID_REQ_SET_REPORT) {
		if (!t->sensor) {
			if (v != 0x0202 || len != 2) return -EOPNOTSUPP;
			if (stalls(&stall_class)) { note('x', 0); return -EOPNOTSUPP; }
			req->context = (void *)(uintptr_t)(1 << 8 | 'c');
		} else if (v == 0x0302) req->context = (void *)(uintptr_t)(2 << 8 | 'd');
		n = len;
	} else if (c->bRequestType == 0x21) {			/* SET_IDLE, SET_PROTOCOL */
		n = 0;
	} else if (c->bRequestType == 0x41 && c->bRequest == HID_REQ_SET_REPORT && !t->sensor) {
		if (v != 0x0202 || len != 1) return -EOPNOTSUPP;
		if (stalls(&stall_vendor)) { note('X', 0); return -EOPNOTSUPP; }
		req->context = (void *)(uintptr_t)(0 << 8 | 'v'); n = 1;
	}
	if (n < 0) return -EOPNOTSUPP;
	req->length = min_t(int, n, len); req->zero = 0; req->complete = ep0_done;
	return usb_ep_queue(cdev->gadget->ep0, req, GFP_ATOMIC);
}

static int t1_bind(struct usb_configuration *c, struct usb_function *f)
{
	struct t1f *t = container_of(f, struct t1f, f);
	int i = t - fn, id = usb_interface_id(c, f), k = 0;

	if (id < 0) return id;
	idesc[i] = (struct usb_interface_descriptor){ .bLength = 9, .bDescriptorType = USB_DT_INTERFACE, .bInterfaceNumber = id,
		.bNumEndpoints = !t->dummy, .bInterfaceClass = t->dummy ? 0xff : 3, .bInterfaceSubClass = i == 2, .bInterfaceProtocol = !t->dummy };
	hs[i][k++] = (void *)&idesc[i];
	if (!t->dummy) {
		hdesc[i] = (struct t1_hid_desc){ 9, 0x21, cpu_to_le16(0x101), 0, 1, 0x22,
			cpu_to_le16(t->sensor ? sizeof sens : kbds[variant].n) };
		hs[i][k++] = (void *)&hdesc[i];
		edesc[i] = (struct usb_endpoint_descriptor){ .bLength = 7, .bDescriptorType = USB_DT_ENDPOINT, .bEndpointAddress = USB_DIR_IN,
			.bmAttributes = USB_ENDPOINT_XFER_INT, .wMaxPacketSize = cpu_to_le16(64), .bInterval = 7 };
		t->ep = usb_ep_autoconfig(c->cdev->gadget, &edesc[i]);
		if (!t->ep) return -ENODEV;
		hs[i][k++] = (void *)&edesc[i];
	}
	hs[i][k] = NULL;
	return usb_assign_descriptors(f, hs[i], hs[i], NULL, NULL);
}
static void t1_unbind(struct usb_configuration *c, struct usb_function *f) { usb_free_all_descriptors(f); }
static int t1_alt(struct usb_function *f, unsigned int intf, unsigned int alt)
{
	struct t1f *t = container_of(f, struct t1f, f);
	if (t->dummy) return 0;
	if (t->ep->enabled) usb_ep_disable(t->ep);
	config_ep_by_speed(f->config->cdev->gadget, f, t->ep);
	configured = true;
	return usb_ep_enable(t->ep);
}
static void t1_disable(struct usb_function *f)
{
	struct t1f *t = container_of(f, struct t1f, f);
	configured = false;
	if (!t->dummy && t->ep->enabled) usb_ep_disable(t->ep);
}

static struct usb_string strs[] = { { .s = "Apple Inc." }, { .s = "iBridge" }, {} };
static struct usb_gadget_strings tab = { .language = 0x409, .strings = strs };
static struct usb_gadget_strings *tabs[] = { &tab, NULL };
static struct usb_device_descriptor ddesc = { .bLength = 18, .bDescriptorType = USB_DT_DEVICE, .bcdUSB = cpu_to_le16(0x200),
	.idVendor = cpu_to_le16(0x05ac), .bcdDevice = cpu_to_le16(0x101), .bNumConfigurations = 1 };

static int do_config(struct usb_configuration *c)
{
	int i, r;
	for (i = 0; i < 4; i++) {
		memset(&fn[i], 0, sizeof fn[i]);
		fn[i].dummy = i < 2 || (i == 3 && nosensor); fn[i].sensor = i == 3 && !nosensor;
		fn[i].f.name = "t1"; fn[i].f.bind = t1_bind; fn[i].f.unbind = t1_unbind; fn[i].f.set_alt = t1_alt;
		fn[i].f.disable = t1_disable; fn[i].f.setup = t1_setup;
		r = usb_add_function(c, &fn[i].f);
		if (r) return r;
	}
	return 0;
}
static int emu_bind(struct usb_composite_dev *cdev)
{
	int r = usb_string_ids_tab(cdev, strs);
	if (r < 0) return r;
	ddesc.iManufacturer = strs[0].id; ddesc.iProduct = strs[1].id;
	memset(&cfg, 0, sizeof cfg);
	cfg.label = "Default iBridge Interfaces"; cfg.bConfigurationValue = 1; cfg.bmAttributes = USB_CONFIG_ATT_ONE | USB_CONFIG_ATT_SELFPOWER | USB_CONFIG_ATT_WAKEUP;
	the_cdev = cdev;
	return usb_add_config(cdev, &cfg, do_config);
}
static int emu_unbind(struct usb_composite_dev *c) { the_cdev = NULL; return 0; }
static struct usb_composite_driver drv = { .name = "faket1", .dev = &ddesc, .strings = tabs, .max_speed = USB_SPEED_HIGH, .bind = emu_bind, .unbind = emu_unbind };

static atomic_t pending;
static void key_done(struct usb_ep *ep, struct usb_request *req) { atomic_dec(&pending); kfree(req->buf); usb_ep_free_request(ep, req); }
static ssize_t key_write(struct file *fl, const char __user *u, size_t n, loff_t *o)
{
	struct usb_ep *ep = fn[2].ep; struct usb_request *req; int r;
	if (!configured || n > 64) return -ENODEV;
	req = usb_ep_alloc_request(ep, GFP_KERNEL);
	if (!req) return -ENOMEM;
	req->buf = memdup_user(u, n);
	if (IS_ERR(req->buf)) { r = PTR_ERR(req->buf); usb_ep_free_request(ep, req); return r; }
	req->length = n; req->complete = key_done;
	atomic_inc(&pending);
	r = usb_ep_queue(ep, req, GFP_KERNEL);
	if (r) { key_done(ep, req); return r; }
	return n;
}
static const struct file_operations key_fops = { .owner = THIS_MODULE, .write = key_write };
static int log_show(struct seq_file *s, void *x)
{
	int i;
	for (i = 0; i < nlg; i++) seq_printf(s, "%u %c %u\n", lg[i].ms, lg[i].what, lg[i].val);
	return 0;
}
static int log_open(struct inode *i, struct file *f) { return single_open(f, log_show, NULL); }
static ssize_t log_write(struct file *fl, const char __user *u, size_t n, loff_t *o) { nlg = 0; return n; }
static const struct file_operations log_fops = { .owner = THIS_MODULE, .open = log_open, .read = seq_read, .write = log_write, .release = single_release, .llseek = seq_lseek };
static ssize_t plug_write(struct file *fl, const char __user *u, size_t n, loff_t *o)
{
	char c;
	if (get_user(c, u) || !the_cdev) return -EFAULT;
	if (c == '1') usb_gadget_connect(the_cdev->gadget); else usb_gadget_disconnect(the_cdev->gadget);
	return n;
}
static const struct file_operations plug_fops = { .owner = THIS_MODULE, .write = plug_write };

/* the real T1 isn't put to sleep by the computer it is plugged into before that has said its last word */
static void stay_awake(void)
{
	struct device *d = bus_find_device_by_name(&platform_bus_type, NULL, "dummy_udc.0");

	if (d && d->driver) {
		to_platform_driver(d->driver)->suspend = NULL;
		to_platform_driver(d->driver)->resume = NULL;
	}
	put_device(d);
}

static int __init emu_init(void)
{
	int r;
	stay_awake();
	ddesc.idProduct = cpu_to_le16(pid);
	r = usb_composite_probe(&drv);
	if (r) return r;
	dir = debugfs_create_dir("faket1", NULL);
	debugfs_create_file("key", 0200, dir, NULL, &key_fops);
	debugfs_create_file("log", 0600, dir, NULL, &log_fops);
	debugfs_create_file("plug", 0200, dir, NULL, &plug_fops);
	debugfs_create_u32("lux", 0600, dir, &lux);
	debugfs_create_atomic_t("pending", 0400, dir, &pending);
	return 0;
}
module_init(emu_init);
static void __exit emu_exit(void) { debugfs_remove(dir); usb_composite_unregister(&drv); }
module_exit(emu_exit);
MODULE_LICENSE("GPL"); MODULE_DESCRIPTION("fake T1 for a test VM");
