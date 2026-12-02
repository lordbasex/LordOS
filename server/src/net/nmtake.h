/* nmtake.h — taking one interface from NetworkManager for net-manage (issue #325; the widening of the root action
 * approved by the maintainer on 2026-12-02; docs/NETWORK.md "Coexistence").
 *
 * The only file this writes is
 *
 *     /etc/NetworkManager/conf.d/00-lordos-<if>.conf
 *
 * with a fixed text (nm_conf_body) that tells NetworkManager to leave that one interface alone. <if> is a name
 * valid_ifname accepts (letters, digits, - _ . ; under 16 bytes; never "." or ".."), so it can't leave the folder or add
 * a line. The folders are opened one by one without following a link and must be the caller's own (root's) and
 * writable by nobody else; the file is made beside itself (O_EXCL, O_NOFOLLOW) and renamed in. A file of that name
 * that isn't exactly ours is never overwritten nor removed.
 *
 * Every function takes a root to work under ("" on the real system): tests/net_test.c "nmtake" gives a folder of
 * fixtures. The owner the folders must have is the caller's effective uid: root in the helper, the tester in a test. */
#pragma once
#include <stddef.h>

#define NM_NMCLI     "/usr/bin/nmcli"
#define NM_CONF_DIR  "/etc/NetworkManager/conf.d"

enum {
    NM_OK = 0,
    NM_E_NAME = -1,         /* not an interface name */
    NM_E_DIR = -2,          /* /etc/NetworkManager or conf.d is missing, a link, not ours or writable by others */
    NM_E_FOREIGN = -3,      /* a file of that name is there and isn't ours (or isn't a regular file) */
    NM_E_IO = -4,
};

/* the file's path under root for ifname: 0, or NM_E_NAME */
int nm_conf_path(const char *root, const char *ifname, char *out, size_t n);
/* the file's whole text for ifname: its length, or NM_E_NAME */
int nm_conf_body(const char *ifname, char *out, size_t n);
/* 1 our file is there, 0 no file, NM_E_FOREIGN something else has that name, or another NM_E_* */
int nm_conf_ours(const char *root, const char *ifname);
/* writes it (nothing to do when ours is already there): NM_OK or NM_E_* */
int nm_conf_write(const char *root, const char *ifname);
/* removes it only when it is ours: 1 removed, 0 there was none, or NM_E_* (a foreign file stays) */
int nm_conf_remove(const char *root, const char *ifname);
/* NetworkManager's tool and its configuration folder are there under root */
int nm_installed(const char *root);
