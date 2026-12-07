/* ifdtake.h — ifupdown's configuration, read and (for net-manage only) edited for one interface (issue #350).
 *
 * ifupdown keeps its interfaces in /etc/network/interfaces and the files that one pulls in from
 * /etc/network/interfaces.d ("source-directory", or Debian's default "source /etc/network/interfaces.d/" and a star). The Debian
 * installer writes a Wi-Fi card there with its network ("wpa-ssid", "wpa-psk"), and ifup then runs a wpa_supplicant and
 * a DHCP client of its own for it.
 *
 * Handing such an interface to LordOS comments out, in those files only, the lines that configure that one interface:
 * its "iface <if> …" stanza (and those of its aliases, <if>:<n>) with every option line under it, and its name in
 * "auto", "allow-*", "no-auto-down" and "no-scripts" lines. Each commented line starts with a fixed marker
 *
 *     # LordOS (net-manage <if>): <the original line>
 *
 * so giving the interface back (net-unmanage) uncomments exactly those. A line that names other interfaces too
 * ("auto lo eth0 wlan0") is commented whole and written again just below without that name, after the fixed line
 * "# LordOS (net-manage <if>) wrote the next line", which giving it back removes together with that next line. Nothing
 * else is touched: other interfaces' lines, comments, blank lines and the order stay as they were.
 *
 * Refused (IFD_E_COMPLEX, nothing written): a file with a line continuation (a line ending in "\"), and a "mapping" or
 * "rename" line that names the interface. Those the person edits.
 *
 * Every file is opened without following a link, part by part from /etc, and must be a regular file of the caller's
 * (root's) that nobody else can write, in folders that are the caller's and writable by nobody else; it is replaced by a
 * file written beside it (same mode, O_EXCL | O_NOFOLLOW, a dot name that neither "source" with a star nor "source-directory"
 * reads) and renamed in. Before the first change a copy of each file that changes goes to IFD_BACKUP_DIR (0700) as
 * <path with / as _>.<if>.<unix time> (0600: the files hold Wi-Fi passwords). Everything is under a root folder
 * ("" on the system; tests/net_test.c "ifdtake" uses fixtures). */
#ifndef LORD_IFDTAKE_H
#define LORD_IFDTAKE_H

#include <stddef.h>

#define IFD_MAIN       "/etc/network/interfaces"
#define IFD_DIR        "/etc/network/interfaces.d"
#define IFD_BACKUP_DIR "/etc/lordos/net/ifupdown-backup"
#define IFD_MAX_FILES  32
#define IFD_MAX_SIZE   (256 * 1024)
#define IFD_PATH_MAX   160

enum {
    IFD_OK = 0,
    IFD_E_NAME = -1,        /* not an interface name valid_ifname accepts */
    IFD_E_COMPLEX = -2,     /* a line continuation, or a mapping/rename that names it: not edited */
    IFD_E_FILE = -3,        /* a file or folder that is a link, not the caller's, writable by others, or too big */
    IFD_E_IO = -4,          /* reading or writing failed (nothing of ours is left half done) */
    IFD_E_NOMEM = -5,
};

/* The files ifupdown reads, as paths on the system ("/etc/network/…"): IFD_MAIN first, then what it pulls in from
 * IFD_DIR, in order. Only IFD_DIR's files count (source and source-directory pointing elsewhere are not followed). */
int ifd_files(const char *root, char out[][IFD_PATH_MAX], int max);

/* Does this text configure ifname (or one of its aliases)? */
int ifd_text_names(const char *text, const char *ifname);

/* Do the files under root configure ifname? (Read only; a file the caller can't read counts as not naming it.) */
int ifd_names(const char *root, const char *ifname);

/* The text with ifname's lines commented out (above) in *out (malloc), and how many lines changed in *changed (0: none
 * named it; *out is then a copy). IFD_OK, IFD_E_COMPLEX, IFD_E_NAME or IFD_E_NOMEM. Running it again changes nothing. */
int ifd_disable_text(const char *text, const char *ifname, char **out, int *changed);

/* The other way: the marked lines uncommented and the lines we wrote removed. */
int ifd_restore_text(const char *text, const char *ifname, char **out, int *changed);

/* On the files under root. write 0: only checks that every file can be edited and counts (a dry run, nothing written,
 * no backup). Returns the number of files that change (0: none names it) or IFD_E_*. When a later file fails the ones
 * already written are put back as they were. */
int ifd_disable(const char *root, const char *ifname, int write);
int ifd_restore(const char *root, const char *ifname);

/* ifupdown says it brought this interface up: /run/network/ifstate.<if> holds "<if>=…". */
int ifd_state_up(const char *root, const char *ifname);

/* That record emptied, as ifdown leaves it, for an interface whose lines are gone and ifdown can't stop (only that one
 * file, a regular file of the caller's in a folder of the caller's). */
int ifd_state_clear(const char *root, const char *ifname);

#endif
