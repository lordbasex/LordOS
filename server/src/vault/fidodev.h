/* fidodev.h — find and open FIDO2 keys (lord-server side, outside the sandbox).
 *
 * Walks /sys/class/hidraw/hidraw*: a device is FIDO if its HID report descriptor
 * (device/report_descriptor) declares an application collection with Usage Page 0xF1D0 (FIDO
 * Alliance) and Usage 0x01 (CTAPHID). The name and vid:pid come from device/uevent (HID_NAME,
 * HID_ID). lord-server opens the chosen one (after the user's permission) and passes the fd to
 * lord-vault; neither the app nor lord-vault opens /dev. */
#ifndef LORD_VAULT_FIDODEV_H
#define LORD_VAULT_FIDODEV_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    char path[32];          /* "/dev/hidraw3" */
    char name[128];         /* "Yubico YubiKey OTP+FIDO+CCID" */
    unsigned vid, pid;
    char port[48];          /* the USB port it is in, by the kernel's name ("1-4.2"); "" it isn't on USB, or isn't known */
} FidoDev;

/* Up to max keys; returns how many. */
int fidodev_list(FidoDev *out, int max);
/* Opens path (must be /dev/hidrawN and a FIDO key) with O_RDWR|O_CLOEXEC|O_NONBLOCK.
 * fd or -1 (errno). */
int fidodev_open(const char *path);
/* 1 if the HID descriptor declares the FIDO collection (for tests and for fidodev_list). */
int fidodev_desc_is_fido(const uint8_t *desc, size_t len);
/* The USB port of a device, from its real path under /sys/devices; "" when there is none */
void fidodev_port_of(const char *syspath, char *out, size_t n);
/* For tests: another root instead of "/sys/class/hidraw" (NULL restores the default). */
void fidodev_set_sysroot(const char *dir);

#endif
