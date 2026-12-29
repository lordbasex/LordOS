/* dkmsinfo.h — on which of the installed kernels Debian's DKMS drivers work that LordOS leads people to: Broadcom's Wi-Fi
 * (broadcom-sta), LordOS Studio's camera (v4l2loopback) and Apple disks (linux-apfs-rw). A newer kernel can be one such
 * a driver doesn't build on; it is then left out there (packaging/dkms, docs/PACKAGES.md), the update goes on, and the
 * desktop says what stops working (sdk/driverkernels.js). Reads only world-readable folders, as the session's user. */
#ifndef LORD_HW_DKMSINFO_H
#define LORD_HW_DKMSINFO_H

/* The facts as JSON (malloc'd), or NULL on out-of-memory:
 *   { running: "6.12.122+deb13-amd64", kernels: [oldest … newest, the installed ones],
 *     drivers: [{ id: "v4l2loopback", built: [the kernels it is installed for], why: { "<each other kernel>": "build" |
 *                 "no" | "again" | "" } }] }
 * why comes from dkms-try's notes (packaging/dkms/dkms-try): with "build" and "no" there is no driver for that kernel;
 * with "again" its build was cut short (a full disk) and is tried again; "" nobody has tried.
 * drivers has only the ones DKMS knows here. running is "" when uname fails. root: "" or a fake tree, where the running
 * kernel is the text of <root>/proc/sys/kernel/osrelease (the real one is read from there too). */
char *dkmsinfo_json(const char *root);

#endif
