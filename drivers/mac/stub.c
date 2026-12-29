// SPDX-License-Identifier: GPL-2.0-only
/*
 * stub.c: the empty module that dkms-build.sh puts in the place of a lordos-mac-* driver that can't be built for a
 * kernel. It never stays loaded; Debian's own driver goes on as if the package weren't there.
 */
#include <linux/module.h>
#include <linux/dmi.h>

static int __init stub_init(void)
{
	if (dmi_match(DMI_SYS_VENDOR, "Apple Inc."))
		pr_warn("%s: LordOS's driver is not built for this kernel; update LordOS or start the previous kernel\n", KBUILD_MODNAME);
	return -ENODEV;
}
module_init(stub_init);

MODULE_INFO(lordos_stub, "Y");
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("empty: LordOS's driver is not built for this kernel");
