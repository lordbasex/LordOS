# Network and VPN in LordOS

LordOS's networking is its own and runs directly on top of the kernel. It doesn't use NetworkManager, libnl, wg-quick or wireguard-tools, and it uses D-Bus for one thing only: `lord-netd` listens for logind's sleep and wake signal (see "After waking from sleep"). The code is in `server/src/net/` and has two sides:

| Side | What it does | Files |
|---|---|---|
| lord-server (without root) | Reads the state with rtnetlink (interfaces, addresses, routes, counters) and listens for changes. DNS comes from `/run/systemd/resolve/resolv.conf` or `/etc/resolv.conf`. It exposes it to JS as `lord.net`. | `state.c`, `ui/js_net.c` |
| `lord-netd` (root, the system network) | Serves the `net-*` actions of `admin.c`'s closed list and owns the resident processes (DHCP, wpa_supplicant, VPN). `lord-sessiond` starts and supervises it at boot (see "The network belongs to the system"). Without `lord-sessiond`, the session's helper serves them, as before. | `actions.c`, `dhcp.c`, `wifi.c`, `wg.c`, `ovpn.c`, `ipsec.c` + `vici.c`, `vpnproc.c` (PPTP, OpenConnect, Fortinet), `vpn.c` (the common parts), `sys.c` |
| shared | Our own netlink, minimal cryptography (X25519, SHA-1/PBKDF2, base64), utilities | `nl.c`, `crypto.c`, `netpriv.h` |

## The network belongs to the system: `lord-netd` (M9)

Up to M8 the network was brought up by the root helper of the **first session** that logged in
(`/run/lordos/net-owner`). On an installed system that had three problems:

- there was no network before the first login, so the greeter showed the hostname instead of the
  IP and the remote desktop was unreachable;
- if that session logged out, its DHCP client and wpa_supplicant exited with it, and the other
  sessions didn't bring the network back;
- the network depended on who logged in first.

Now the network belongs to the system, like NetworkManager or systemd-networkd:

```
lordos.service
└── lord-sessiond
    └── lord-netd                       the network: DHCP, saved Wi-Fi, configs, DNS, VPN
        ├── if:<if>                     DHCP client (our own code)
        ├── wpa:<if>                    wpa_supplicant
        └── vpn:<name>                  openvpn, charon, pppd…
lord-server --user lord ── lord-admin ──┐  /run/lordos/netd.sock (0600, root only)
lord-server --user ana  ── lord-admin ──┘  net-* actions are forwarded as they are
```

- **What it is.** `lord-netd` is `admin.c` built with `LORD_NETD` (`server/src/net/netd.c` only has
  `main`). Its table has **only** the `net-*` actions, with the same validation, and it runs
  nothing those actions didn't already run. libc only.
- **Its own cgroup leaf** (0.8.5): before its execve, the child moves itself into the root-owned
  `lordos.service/netd` leaf (`cgroup_service_leaf`), next to lord-sessiond's `supervisor` leaf, so
  Monitor → Network can count the network service's own traffic ("Network service", never
  blockable; `FIREWALL.md`, "The essential system services"). A lord-netd adopted from before the
  update stays where it was until it restarts.
- **When it starts.** `lord-sessiond` starts it at boot, before the greeter
  (`server/src/remote/netsup.c`):
  - fixed path `<lord-sessiond's directory>/lord-netd`, root-owned and not writable by others
    (unless `insecure_dev`);
  - no arguments and a minimal environment;
  - in its own session (`setsid`).

  `lord-netd` runs `net-restore` by itself: the configs in `/etc/lordos/net/if`, DHCP on free
  physical NICs, Wi-Fi with the saved networks, and DNS. That is why there is an IP before anyone
  logs in.
- **Interfaces that come later.** A radio whose driver is still loading its firmware at that moment
  isn't there yet, and one udev has yet to rename would be configured under the wrong name. `lord-netd`
  listens to link notifications (`net/ifwatch.c`) and gives each device its saved state once, when udev
  has finished with it (`/run/udev/data/n<index>`, 30 s at most). A device that appears after boot
  waits one more second so the system's network manager goes first, and is left alone if it took it.
  A device is remembered by index, so a later notification never undoes `net-down`. The same path
  serves a USB adapter plugged in later. Turning on an interface saved as `off`, or joining a Wi-Fi
  network on it, changes the saved method to `dhcp`, so it stays on at the next boot.
- **Sessions** bring nothing up. Each session's helper connects to `/run/lordos/netd.sock`
  (`SO_PEERCRED`: uid 0 only), introduces itself with `HELLO <user>` and forwards every `net-*`
  action as it is. `lord-netd` works out again whether that user is an administrator (groups sudo, admin or wheel)
  and applies `A_ANYONE` as before. Replies go back to the helper that asked; events
  (`net dhcp…`, `net wifi…`, `net vpn…`) go to every session. Settings → Network didn't change.
- **A session's `net-restore`** answers `OK net.restoreSystem` ("The network is managed by the system").
- **Wi-Fi and VPN passwords** stay in `/etc/lordos/net/wifi` and `/etc/lordos/net/vpn` (root, 0600).
  They travel over the socket between two root processes and never go back to a session.
- **If `lord-netd` exits,** `lord-sessiond` starts it again: it waits 1, 2, 4… up to 30 s, and goes
  back to 1 s if it had run for more than a minute.
  - Its DHCP client gets `SIGUSR1` (`PR_SET_PDEATHSIG`): it exits **without releasing the address**
    and leaves the lease in `/run/lordos/dhcp/<if>.lease` (0600). The new client confirms it
    (INIT-REBOOT) and connections are not dropped.
  - VPNs that were up are reconnected (`/run/lordos/netd-vpns`).
  - wpa_supplicant does restart: Wi-Fi reassociates within a few seconds.
- **If `lord-sessiond` restarts** (`KillMode=process`), `lord-netd` keeps running and the new
  `lord-sessiond` **adopts** it: it reads `/run/lordos/netd.pid`, checks that it is a root process
  named `lord-netd` and watches it with a `pidfd` in its `poll`, without polling. The lock
  `/run/lordos/netd.lock` (`flock`) prevents two from running.
- **Sessions reconnect:** when `lord-netd` restarts, each session's helper sees it come back with
  inotify on `/run/lordos` (the socket is created under another name and renamed once it listens)
  and reconnects. An action in progress answers `ERR netd.restarted` ("The system network service
  restarted; try again").
- **Without `lord-sessiond`** (a standalone `lord-server`, in development) there is no
  `/run/lordos/netd.enabled`, and the session's helper runs the network itself, as before (with
  `net-owner`). With that mark, a session never brings the network up on its own.
- **Resident processes no longer inherit the helper's descriptors** (`admin_daemon_fork` and
  `A_FORK` actions keep only their pipe): a DHCP client that outlives `lord-netd` doesn't hold its
  lock or socket.

### After waking from sleep (issue #14)

Some Wi-Fi radios lose their association while the computer sleeps and come back with the link
"up": the kernel and wpa_supplicant never notice, there is no carrier change, and nothing reconnects
until the card is turned off and on by hand (reported with the Broadcom BCM43602 of a 2015 laptop, issue #14; [HARDWARE-REPORT.md](HARDWARE-REPORT.md)).
`lord-netd` now does what the person had to do:

- **How it hears the wake.** logind's `PrepareForSleep(b)` signal on the system bus (`true` before
  sleeping, `false` after waking), with LordOS's own D-Bus client (`server/src/vault/dbus.c`, libc
  only) in `net/sleepbus.c`. It is subscribed to that one signal and believes it only from the
  connection that owns `org.freedesktop.login1` (the bus sets the sender). It owns no name, exports
  nothing and calls nothing else. Without a system bus it tries again (5 s, 10 s… up to 80 s), and a
  wake nobody announced is still caught: `CLOCK_BOOTTIME` keeps counting while asleep and
  `CLOCK_MONOTONIC` doesn't, so a jump of more than 3 s between them is a wake (`net_watch_run`).
  Both sources together count as one wake.
- **Wired interfaces.** Each DHCP client (`if:<if>`) gets `SIGUSR2` right away and confirms its lease
  (INIT-REBOOT). The network may be another one now, and the lease's timers, on `CLOCK_MONOTONIC`,
  stood still while asleep: without this a lease that expired during a long sleep was still
  believed valid.
- **Wi-Fi interfaces** (`net/wake.c`, a state machine without system calls, tested with
  `net-test wake`). Those that were connected when the computer went to sleep (or, if that wasn't
  seen in time, those with saved networks) are looked at 3 s after waking, then once per second:
  1. Is it working? wpa_supplicant says `COMPLETED`, there is carrier, an IPv4 address, and the
     gateway (the DHCP lease's or the static config's) answers an ARP request (3 tries, 300 ms each).
     Yes: its DHCP client confirms the lease, and that's all.
  2. Not working 8 s after waking: wpa_supplicant re-associates (`DISCONNECT`, `RECONNECT`) and
     DHCP renews.
  3. Not working 12 s after that: the card off and on, as by hand. Its daemons stop, the link goes
     down, and once they have exited its saved config is applied as at boot (link up,
     wpa_supplicant with the saved networks, DHCP).
  4. Not working 20 s after that: it is logged as `failed` and left alone (no loop).
  An interface turned off meanwhile (`net-down`) is left alone.
- **The log.** Each step goes to `lord-netd`'s log (since 0.8.8.8 `/var/log/lordos/lord-netd.log`, root's, mode
  0640, stamped lines; see `SYSTEM.md`, "Log files"; also still `journalctl -u lordos`, lines starting with
  `lord-netd: after sleep:` and `lord-netd: woke from sleep`) and as a `net wake …` notification
  (below).
- **Tested (build VM, November 4):** `net-test wake` (the state machine: working, late association,
  fixed by re-associating, fixed by the card off and on, nothing helps, turned off meanwhile);
  `sudo net-test arp <if> <src> <gateway>` against a veth peer in a netns (answers; an absent
  address and a downed peer don't); `sudo net-test dhcp <if>` with `SIGUSR2`: `renew`, a REQUEST
  for the same address, ACK, `bound`.
- **Not confirmed on the reported hardware yet:** the logind signal, the checks on a real radio,
  re-association and the card off and on need a computer whose radio loses its association while
  asleep.

### Test (VM 119, October 17)

VM 119 runs `lord-sessiond` installed like the `.deb`; it was not installed from the ISO (see
`VM-SETUP.md`, step 23). `eth0` is managed by systemd-networkd (netplan) and LordOS leaves it
alone, so the test uses a LordOS-managed NIC: the veth `lnt0`, whose peer is in the netns `lnt`
with a `dnsmasq` there (`lordos-test-netns.service`, which starts before `lordos.service`), and
`/etc/lordos/net/if/lnt0.conf` with `method=dhcp`.

| Test | Result |
|---|---|
| Boot, nobody logged in | `lord-netd` started together with the greeter; `lnt0` had `10.77.0.96/24` after **3 s** |
| Remote desktop before login | `curl https://10.77.0.96:5673/` from the netns: **200** |
| `lord` logs in on the monitor, `ana` (created in Settings → Users) over the network | two helpers connected to `netd.sock`; Settings → Network shows `lnt0` "por DHCP" |
| `lord` logs out (it was the "first" session) | `lnt0` keeps its IP |
| `ana` logs out too: no session left | `lnt0` keeps its IP and the remote desktop answers 200 |
| `kill -9` on `lord-netd` | restarted in 1 s, lease `resume`: the address **never dropped** (sampled every 0.5 s) |
| `systemctl restart lordos` | `lord-netd still running (pid …): the network was not interrupted`; killing it afterwards: restarted and resumed the same way |

| | |
|---|---|
| ![greeter](network-login-screen.png) | ![Settings → Network](network-session.png) |
| Greeter right after boot, nobody logged in: the IP at the bottom. On this VM it is `eth0`'s (netplan); `lnt0`'s (lord-netd) was already up, as the log shows | Logged in: `lnt0` "por DHCP", brought up by `lord-netd` |
| ![greeter, no sessions](network-login-screen-no-sessions.png) | |
| Both users logged out: back at the greeter, the network stays up | |

A fix that came out of the test: `systemctl restart lordos` failed with "Failed to spawn executor:
Device or resource busy" while processes were still alive (greeter, sessions and now `lord-netd`):
systemd tries to put the new main process in the service cgroup's root, which has controllers
enabled. `lordos.service` now has `DelegateSubgroup=supervisor`.

## What's there (tested in the VM)

| Feature | How | Status |
|---|---|---|
| Interfaces, addresses, routes, counters, DNS | rtnetlink without root | ✅ |
| Change notifications | rtnetlink groups in lord-server's `poll` → `__lordNet` | ✅ |
| DHCPv4 | Our own client (RFC 2131). Uses AF_PACKET, renews at T1 by unicast and asks again at T2. DHCPRELEASE when stopping. | ✅ against dnsmasq: lease, renewal and release |
| Static IP | address/prefix, gateway and DNS | ✅ |
| DNS | With systemd-resolved: `resolvectl` per interface. Without resolved: `/etc/resolv.conf`. | ✅ resolved |
| Coexistence with systemd-networkd | System interfaces are shown but not touched. `net-manage` hands them to LordOS and `net-unmanage` gives them back. | ✅ with a test interface |
| Coexistence with ifupdown | An interface in `/etc/network/interfaces` (or a file it pulls in from `/etc/network/interfaces.d` with `source` or `source-directory`), or that ifupdown records as up in `/run/network/ifstate.<if>`, is a system interface: lord-netd doesn't start DHCP or wpa_supplicant on it, and the Wi-Fi tab doesn't scan or join with it (issue #350). `net-manage` takes it (since 0.8.10): see "Taking an interface from ifupdown" below. | ✅ unit tests of the files and the state; scene `settings_wifi_held_scene`; on a Debian 13 VM (2026-12-06) with two `mac80211_hwsim` radios, a hostapd WPA2 network and the installer's ifupdown stanza (0600): seen as ifupdown's by the shell and by root, `net-wifi-connect` refused while held, `net-manage` (1.6 s) left only LordOS's wpa_supplicant, which joined and got its address, `net-unmanage` put the file back word for word and ifup rejoined; the lines edited away by hand with ifup's processes still running, and a standalone wpa_supplicant, were both taken over cleanly |
| Another wpa_supplicant or DHCP client | A wpa_supplicant, dhclient or dhcpcd of root's running for an interface that LordOS didn't start (one ifup left behind after its lines were edited by hand, a `wpa_supplicant@<if>.service`) holds it too (`net_proc_holds`; only processes whose real and effective uid are 0 count or take a place in the scan, and if root's ever outnumber its table every interface counts as held; `manager`: `wpa_supplicant`, `dhclient`, `dhcpcd`): LordOS never starts a second one beside it. `net-manage` stops it. | ✅ unit tests |
| Coexistence with NetworkManager | Interfaces with `managed=true` in `/run/NetworkManager/devices/<ifindex>` (read without D-Bus) are system interfaces too: lord-netd doesn't start DHCP or wpa_supplicant on them. `net-manage` takes one from NetworkManager too (since 0.8.9.6.4, issue #325): it writes `/etc/NetworkManager/conf.d/00-lordos-<if>.conf` (`managed=0` for that one interface) and runs `nmcli general reload conf`; see "Taking an interface from NetworkManager" below. | ✅ code; found on a Raspberry Pi OS board (2026-10-18), where lord-netd had started a second DHCP client and wpa_supplicant |
| Wi-Fi WPA2-Personal and open networks | wpa_supplicant (Debian) through its control socket. The PSK is computed with PBKDF2. | ✅ scan, wrong key, connection and DHCP, reconnection on restart, forget (with mac80211_hwsim + hostapd); on real laptops Broadcom BCM43602, Intel 3165 and Intel 8265 ([HARDWARE-REPORT.md](HARDWARE-REPORT.md)) |
| Wi-Fi WPA3 (SAE) | `sae_password` and `key_mgmt WPA-PSK SAE` | ⚠️ untested: the test hostapd is WPA2 |
| Hidden Wi-Fi networks (since 0.8.9.6.3) | `scan_ssid=1` on every network; Settings → Wi-Fi → Join hidden network… sends `net-wifi-connect` with `hidden security=…` | ⚠️ argument parsing and the key for each security tested (`net-test wifi-hidden`, `wifi_model_test.mjs`); not yet joined against a hidden access point |
| WireGuard | Our own generic netlink (`WG_CMD_SET_DEVICE`/`GET_DEVICE`) and our own X25519 keys | ✅ against the official `wg`: split and full tunnel (0.0.0.0/0 with fwmark and rules like wg-quick), DNS, status |
| OpenVPN | Debian's program, with the config filtered by a list of allowed options and the management interface | ✅ against an openvpn 2.6 server: inline certificates, username and password (including the wrong password), pushed routes and DNS |
| IPsec/IKEv2 (included) | strongSwan: Debian's `charon`, one per VPN, driven over VICI with our own client (`vici.c`, without swanctl). XFRM interface `ips-<n>` with `if_id`. | ✅ against a charon 6.0.1 in a netns: EAP-MSCHAPv2 (correct and wrong password), PSK, virtual IP, pushed DNS, split tunnel (host) and full tunnel (netns) |
| IPsec with client certificate (`auth=cert`) | the same, with `load-key` | ⚠️ implemented, untested |
| PPTP (included, **insecure**) | Debian's `pppd` + `pptp` with the pppd config LordOS writes | ✅ against `pptpd` in a netns: MS-CHAPv2, mandatory MPPE 128 negotiated, routes, DNS, wrong password |
| OpenConnect (optional: `net-vpn-enable openconnect`) | Debian's `openconnect` with our own fixed-content script | ✅ AnyConnect against `ocserv` 1.3 in a netns: certificate pin, split routes and DNS/domain sent by the server, wrong password, unknown certificate without pin (fails correctly). Installation with LordOS's package engine was tested too. GlobalProtect and Pulse: ⚠️ no test server |
| Fortinet (optional: `net-vpn-enable fortinet`) | Debian's `openfortivpn` | User name and password, or **single sign-on** (the organization's sign-in page, see "Fortinet with single sign-on"). An untrusted certificate is a prompt (fingerprint, subject, issuer, **Trust**). Tested: installation, generated config, startup, the readable errors, and against a real gateway up to the organization's sign-in page and the certificate prompt. ⚠️ A complete sign-in and the tunnel coming up with single sign-on: not yet (it needs the organization's account) |
| DHCPv6, 802.1X/WPA-Enterprise | — | pending |

## The UI: Settings → Network

It isn't a separate app: it's in Settings, as on popular desktop systems. At the top it has a row with each
connection, Wi-Fi and VPN (`apps/settings/Network.jsx`). Control Center shows the main connection
and whether there are active VPNs, and opens that section; its Wi-Fi tile (and Classic's network glyph) lights
the signal's bars (issue #114).

**Wi-Fi page (0.8.8.10, GitHub #167):** "Available Wi-Fi networks" lists the scan with the network LordOS is connected
to first, whatever its signal, named "<name> — Connected" with its own **Disconnect** button; the others follow by
signal, each with the Control Center's bars (`SignalGlyph`, `wifiBars`) and its level in dBm. The header keeps only the
radio picker (with two or more) and **Scan**. "Saved networks" puts the connected one first, then those in range (with
**Connect**), then the rest ("Not in range"), and **Forget** on each. A `net wifi <if> connected|disconnected` event
moves the mark without scanning again. The order is `apps/settings/wifimodel.js` (tested by
`server/tests/wifi_model_test.mjs`); connecting, disconnecting and forgetting are the existing `net-wifi-*` actions.

**Hidden networks (since 0.8.9.6.3).** A network that doesn't
broadcast its SSID never shows in a scan with its name, so "Available Wi-Fi networks" ends with **Join hidden
network…** (shown whenever the administration helper is there, like the other joins; `net-wifi-connect` stays open to
anyone, as before). It asks for the network name (1–32 bytes in UTF-8, no control
characters), the security (**None**, **WPA2-Personal**, **WPA3-Personal** or **WPA2/WPA3-Personal**, the default) and the
password (the SDK's secure `TextInput`; 8–63 bytes for WPA2 and WPA2/WPA3, 8–128 for WPA3; none for None). Settings
checks it first (`hiddenError` in `wifimodel.js`) and sends the existing `net-wifi-connect` with a fourth line,
`hidden security=<open|wpa2|wpa3|wpa2-wpa3>` (`connectArg`); root checks everything again (below). The backend needed
nothing new to find it: every network LordOS loads into wpa_supplicant has `scan_ssid=1`, so wpa_supplicant probes for it
by name, and a saved hidden network is rejoined at boot and on wake like any other. WPA2 pins `key_mgmt WPA-PSK
WPA-PSK-SHA256`, WPA3 pins `SAE` with `ieee80211w 2` (management frame protection required), WPA2/WPA3 is the mixed
`WPA-PSK WPA-PSK-SHA256 SAE` a network picked from the scan already gets. The pinned security is kept in the `.key`
(`sec=wpa2|wpa3`) so the reload at boot does the same, and the public `.json` gets `"hidden": true` and `"auth"`.
"Saved networks" marks it **hidden**, always offers **Connect** for it (a scan can't say whether it is in range; Connect
sends `hidden` with no password, which joins it with the saved key as for #124) and **Forget** as for any other. Enterprise
(802.1X/EAP) networks are still not supported. The password is never logged: the admin log records only refused action
names, never arguments.

| | |
|---|---|
| ![network](settings-network.png) | ![vpn](vpn-wireguard.png) |
| eth0, managed by systemd-networkd: LordOS shows it and doesn't touch it, unless it's handed to LordOS on purpose | WireGuard imported from `~/Descargas/oficina.conf` and connected: last handshake and traffic. The peer was in a test netns; ping through the tunnel answered and eth0's DNS didn't change |
| ![cc](control-center-network.png) | |
| Control Center: network and active VPNs | |

## Taking an interface from NetworkManager

A computer installed from the ISO has no NetworkManager, and no LordOS package depends on it. It arrives with another
package (`apt install` takes Recommends, and `network-manager` is one for several desktop apps), starts, and takes
every device it sees: the Wi-Fi card LordOS was configuring becomes "managed by the system" and stays so across
restarts (issue #325). Settings → Network says so on that interface's page and offers **Hand over to LordOS**; nothing
is taken without that click.

What `net-manage` does then, as root (`server/src/net/nmtake.c`, `actions.c` `release_networkmanager`; the widening
the maintainer approved on 2026-12-02):

1. The interface name is the one the action already validated (`valid_ifname`: letters, digits, `-`, `_`, `.`; under
   16 bytes; it exists).
2. It writes exactly `/etc/NetworkManager/conf.d/00-lordos-<if>.conf`, with a fixed text:

   ```
   # LordOS manages this interface (net-manage). Remove this file to give it back to NetworkManager.
   [device-lordos-<if>]
   match-device=interface-name:<if>
   managed=0
   ```

   `/etc/NetworkManager` and `conf.d` are opened one after the other without following a link and must be root's and
   writable by nobody else; the file is made beside itself (`O_EXCL`, `O_NOFOLLOW`, 0644) and renamed in. A file of
   that name that isn't exactly this text (or is a link or a folder) is never overwritten: the action fails with
   `sys.writeFailed`. Without `nmcli` or NetworkManager's folder it answers `net.heldNetworkManager` (the manual steps).
3. It runs `/usr/bin/nmcli --wait 5 general reload conf` (fixed arguments, a clean environment) and waits up to three
   seconds for NetworkManager to let go. Only if it still holds the device: `/usr/bin/nmcli --wait 5 device set <if>
   managed no`. No other `nmcli` command exists in LordOS.
4. Still NetworkManager's: the file is removed again, the configuration reloaded, and the answer is `net.stillSystem`.
   Otherwise LordOS configures the interface as in any hand-over (its saved configuration, or DHCP).

`net-unmanage` removes that file only when it is exactly ours and reloads NetworkManager's configuration. A device
that needed step 3's second command comes back to NetworkManager when NetworkManager next starts.

## Taking an interface from ifupdown

The Debian installer configures the network with ifupdown when there is no desktop: a Wi-Fi card goes into
`/etc/network/interfaces` with its network (`wpa-ssid`, `wpa-psk`; the file is then 0600), and ifup runs a
wpa_supplicant and a DHCP client of its own for it. LordOS installed over such a system with `install.sh` sees the card
as the system's (issue #350). Settings → Network → Wi-Fi then shows what the card is doing as the kernel says it (the
network from nl80211, the addresses), never scans or joins with it, and offers **Hand over to LordOS**, as the card's
own tab does.

What `net-manage` does then, as root (`server/src/net/ifdtake.c`, `actions.c` `release_ifupdown`; the widening the
maintainer approved on 2026-12-06):

1. The interface name is the one the action already validated (`valid_ifname`; it exists).
2. It reads `/etc/network/interfaces` and the files it pulls in from `/etc/network/interfaces.d` (`source-directory`,
   `source /etc/network/interfaces.d/*` or one file there; nothing elsewhere is followed) and works out the change. If
   a file can't be edited safely (a line continuation, a `mapping` or `rename` that names the interface, a link, a file
   or folder not root's or writable by others), nothing is touched and the answer is `net.heldIfupdown`, which says to
   comment the lines out by hand.
3. `ifdown --force <if>` (ifupdown's own program at its fixed path, under `timeout 30`), while the lines are still there:
   ifdown needs them to stop the wpa_supplicant and DHCP client it started.
4. In each file that names the interface, and only there, its lines are commented out with a fixed marker:

   ```
   # LordOS (net-manage wlp13s0): allow-hotplug wlp13s0
   # LordOS (net-manage wlp13s0): iface wlp13s0 inet dhcp
   # LordOS (net-manage wlp13s0): 	wpa-ssid Sameer
   ```

   Its `iface` stanzas (and those of its aliases, `<if>:<n>`) with every option line, and its name in `auto`, `allow-*`,
   `no-auto-down` and `no-scripts` lines; a line that also names other interfaces is commented whole and written again
   below `# LordOS (net-manage <if>) wrote the next line` without it. Other interfaces' lines, comments and blank lines
   stay as they were. Before the first change, each file that changes is copied to `/etc/lordos/net/ifupdown-backup/`
   (0700) as `<path with / as _>.<if>.<unix time>`, 0600 (it holds the Wi-Fi password). Each file is replaced by a file
   written beside it with the same mode (a dot name, which neither `source` with a star nor `source-directory` reads)
   and renamed in, after checking it is still the file that was read. If writing fails, `ifup <if>` puts the interface
   back as it was.
5. A record of ifupdown's that still says the interface is up (its lines were already gone, so ifdown couldn't stop it)
   is emptied, as ifdown leaves it (`/run/network/ifstate.<if>` only).
6. A wpa_supplicant, dhclient or dhcpcd of root's still running for that interface is asked to stop (SIGTERM): found by
   the interface's name on the root side, never from a pid the caller gives, and signalled through a pidfd only while it
   is still `/usr/sbin/wpa_supplicant`, `dhclient` or `dhcpcd` (or `/sbin/`). A `wpa_supplicant@<if>.service` unit is
   not disabled: after a restart it would hold the interface again.
7. Then LordOS configures the interface as in any hand-over (its saved configuration, or DHCP with wpa_supplicant). The
   password is not copied out of `/etc/network/interfaces`: Settings asks to choose the network and type it once.

`net-unmanage` uncomments exactly the marked lines (and removes the lines it wrote), then runs `ifup <if>`. The copies in
`ifupdown-backup` stay for the person.

## JS API: `lord.net` (read-only, without root)

| Call | Returns |
|---|---|
| `lord.net.interfaces()` | `[{ name, index, type, kind, up, carrier, operstate, mac, mtu, master, managed, rxBytes, txBytes, rxPackets, txPackets, rxErrors, txErrors, addresses: [{ family: 4\|6, address, prefix, scope: 'global'\|'link'\|'host', dynamic, validLifetime }], config, signal?, ssid? }]`; `signal` (issue #114): a Wi-Fi interface's level in dBm from `/proc/net/wireless`, only when it is a real reading (-110..-1; not associated, absent). The Control Center's Wi-Fi icon and Classic's tray light 4 bars from -55 dBm, 3 to -67, 2 to -78, 1 below (`wifiBars`, `sdk/menubarmodel.js`). `ssid` (issue #192): the network a Wi-Fi interface is joined to, from nl80211's `GET_INTERFACE` (no privilege needed, like `iw dev`), only while associated and only when it is well-formed UTF-8 without control characters (`net_ssid_text`); the Control Center's Wi-Fi tile shows it under its name (`wifiTile`, `wifiTileView`) |
| `lord.net.routes()` | `[{ family, dst: 'default'\|'a.b.c.d/n', gateway, dev, metric, table, protocol: 'kernel'\|'boot'\|'static'\|'dhcp'\|'ra'\|n }]` (without the local table or the fe80::/64 routes) |
| `lord.net.dns()` | `{ source: 'systemd-resolved'\|'resolv.conf', servers: [...], search: [...] }` |
| `lord.net.config(if)` | `{ method, addresses: [], gateway, dns: [] }` or `null` (what LordOS saved) |
| `lord.net.vpnList()` | No secrets. `[{ name, type: 'wireguard', ifname, server, address, fullTunnel, publicKey, peers }` \| `{ name, type: 'openvpn', ifname, server, needsAuth, hasCredentials }` \| `{ name, type: 'ipsec', ifname, server, auth: 'eap'\|'psk'\|'cert', user, fullTunnel, insecure: false }` \| `{ name, type: 'pptp'\|'openconnect'\|'fortinet', ifname, server, user, fullTunnel, insecure }]` (`insecure: true` only for PPTP) |
| `lord.net.vpnTypes()` | `[{ type, available, optional, package, insecure }]` for the six types: `wireguard`, `openvpn`, `ipsec`, `pptp` (included) and `openconnect`, `fortinet` (`optional: true`: if `available` is `false`, the UI shows "Enable" → `net-vpn-enable`). `package`: the Debian packages needed. |
| `lord.net.wifiKnown()` | `[{ ssid, security: 'psk'\|'open', hidden?: true, auth?: 'wpa2'\|'wpa3' }]`; `hidden` and `auth` only for a network joined by name (since 0.8.9.6.3) |
| `lord.net.prepareOvpn(path)` | Text of the `.ovpn` with `ca`/`cert`/`key`/`tls-auth`/`tls-crypt`/`extra-certs` inlined from the same folder. Only accepts files inside `$HOME`; if a file is missing, it throws an error. |
| `globalThis.__lordNet(what)` | Signals that `'link'`, `'addr'` or `'route'` changed. The app asks for the data again. |

Field values:
- `type`: `ethernet`, `wifi`, `wireguard`, `tun`, `bridge`, `loopback`, `other` or the kernel's `kind` (`veth`, `vlan`, `bond`, `dummy`…).
- `managed`:
  - `system`: managed by systemd-networkd, NetworkManager or ifupdown, or a wpa_supplicant or DHCP client of root's runs for it (issue #350). LordOS doesn't touch it. `manager` says which: `networkd`, `networkmanager`, `ifupdown`, `wpa_supplicant`, `dhclient`, `dhcpcd` (`loopback` for `lo`; empty otherwise).
  - `lordos`: it has a LordOS configuration, or it is a LordOS VPN.
  - `none`: free.
- Counters: `interfaces()` does a fresh dump on every call, so for live traffic it is enough to call it every one or two seconds.

## Actions (`admin.run('net-…', arg)`)

The argument can have several lines (`\n`). "Anyone" means you don't need to be an administrator, as in NetworkManager.
Replies are code lines, never prose (`server/src/admin.h`, `errcode.h`): `OK <code> key=value…` or
`ERR <code> …`, which the UI translates with `t('status.<code>')` and `t('errors.<code>')`; a few
replies carry only data (a count, a public key).

| Action | Argument | Who | Response |
|---|---|---|---|
| `net-restore` | — | anyone | With `lord-netd`, it runs it by itself at boot; the one each session sends answers `OK net.restoreSystem`. Without `lord-netd` (development) the first session applies it, noted in `/run/lordos/net-owner` while alive. It applies the configs in `/etc/lordos/net/if`, and free physical interfaces without a config go through DHCP (with Wi-Fi: wpa_supplicant plus the saved networks). `OK net.restored count=<n>` |
| `net-up` / `net-down` | `if` | admin | `net-down` also stops its DHCP/wpa |
| `net-config` | `if\nmethod=dhcp\|static\|off\naddress=ip/n\n…gateway=ip\ndns=ip…` | admin | Saves and applies. Rejects system interfaces. |
| `net-manage` / `net-unmanage` | `if` | admin | From systemd-networkd: writes and deletes `/etc/systemd/network/00-lordos-<if>.network` (`Unmanaged=yes`) and runs `networkctl reload`. From NetworkManager: writes and deletes `/etc/NetworkManager/conf.d/00-lordos-<if>.conf` and runs `nmcli --wait 5 general reload conf` (and, only if the device is still NetworkManager's, `nmcli --wait 5 device set <if> managed no`). From ifupdown (since 0.8.10, issue #350): `ifdown --force <if>`, then its lines commented out with a marker after a 0600 copy in `/etc/lordos/net/ifupdown-backup` ("Taking an interface from ifupdown"); `net-unmanage` uncomments them and runs `ifup <if>`. Files it can't edit safely: `net.heldIfupdown`, nothing touched. A wpa_supplicant or DHCP client of root's for that interface: stopped. A Wi-Fi card answers `OK net.managedWifi`. |
| `net-wifi-scan` | `if` | anyone | One `LOG` per network with `{ ssid, bssid, freq, signal, security: open\|wep\|wpa\|wpa2\|wpa2/wpa3\|wpa3\|enterprise, known, current }`, then `OK <n>` (≈3–10 s). `current` (0.8.8.10, GitHub #167): the network the interface is joined to, from wpa_supplicant's `STATUS` (`wpa_state=COMPLETED` and its `ssid=`, `wifi_status_ssid`, tested by `net-test wifi-status`); one the scan missed is listed anyway with `SIGNAL_POLL`'s level. Read only: the same action, no new argument |
| `net-wifi-connect` | `if\nssid\npassword` (empty if open)`[\noptions]` | anyone | `OK wifi.connecting ssid=<ssid>`. The optional fourth line (since 0.8.9.6.3; `wifi_parse_opts`, `net-test wifi-hidden`) is space-separated words from a closed list, each at most once and at most 63 bytes in all: `hidden` (saved with `"hidden": true`) and `security=open\|wpa2\|wpa3\|wpa2-wpa3` (the password must fit it, `wifi_key_mgmt`/`wifi_pass_ok`: none for open, 8–63 bytes for wpa2 and wpa2-wpa3, 8–128 for wpa3; wpa2 and wpa3 are pinned in the `.key` as `sec=`); anything else is `admin.invalidArgument`. `security=open` with no password saves the network again as open (the person chose None) instead of keeping a saved key. The result arrives as an EVENT. An empty password for a network saved with a password or a derived key joins it with the saved one and leaves its files as they are (a click on a saved network in Settings; GitHub #124, 0.8.8.8). A network an earlier version had already saved again as open can't be repaired that way, so Settings asks for the password when a network saved as open shows up as secured in the scan, and joining with it saves it again. |
| `net-wifi-disconnect` | `if` | anyone | |
| `net-wifi-forget` | `ssid` | admin | |
| `net-vpn-import` | `type\nname\nconfig`, type `wireguard\|openvpn\|ipsec\|pptp\|openconnect\|fortinet` | admin | WireGuard: `OK <public key>`; with `PrivateKey = generate` it creates it. The others: `OK vpn.imported`. For OpenVPN, first `lord.net.prepareOvpn`. The formats are below. If the program is missing: `ERR vpn.missingProgram type=<type> package=<package>` |
| `net-vpn-enable` | `openconnect\|fortinet` | admin | Installs `openconnect` or `openfortivpn` with LordOS's package engine (the same as `pkg-install`): `LOG progress …` and the package engine's `OK`. If it was already there: `OK vpn.alreadyInstalled`. |
| `net-vpn-credentials` | `name\nuser\npassword` | admin | OpenVPN only. Stored with mode 0600. |
| `net-vpn-trust` | `name\nsha256[\nhost]` | admin | Fortinet: the certificate the person accepted (64 hex digits, `:` allowed) becomes that server's trusted certificate (`trusted-cert=host@hex`), replacing an earlier one for the same server; without `host`, the untagged ones. `OK vpn.trusted`. Settings then calls `net-vpn-up` again. |
| `net-vpn-config` | `name` | admin | IPsec, PPTP, OpenConnect, Fortinet: `LOG {name, type, values: {key: value}, secrets: ["password"…], files: ["cert", "key"…], trustedServers: [host…]}` — the saved settings without passwords, keys or PEM contents (to fill Settings' **Edit…** form), then `OK 1`. WireGuard / OpenVPN: `ERR vpn.editFromFile`. |
| `net-vpn-edit` | `type\nname\nconfig` | admin | The same as `net-vpn-import` over an existing VPN of that type, while it's off (`ERR vpn.editWhileOn`). A `password`, `psk`, `key-password` or PEM left out keeps the saved one (a new `key` drops the old `key-password`); the certificates trusted from the prompt are kept. Two extra lines: `forget-certs=1` drops those, `remove-client-cert=1` drops the client certificate and its key password. |
| `net-vpn-up` / `net-vpn-down` | `name` | anyone | WireGuard: `OK vpn.connected`. The others: `OK vpn.connecting` and then an EVENT. |
| `net-vpn-delete` | `name` | admin | |
| `net-vpn-status` | `name` or empty | anyone | One `LOG` per VPN and then `OK <n>`:<br>`{ name, type:'wireguard', ifname, active, peers: [{ publicKey, endpoint, lastHandshake (unix), rxBytes, txBytes }] }`<br>`{ name, type:'openvpn', ifname, running, active }`<br>`{ name, type:'ipsec'\|'pptp'\|'openconnect'\|'fortinet', ifname, running, active, address }` |

VPN names accept `[A-Za-z0-9_-]`, up to 24 characters. The interface, lowercased and trimmed to 15 characters, is `wg-`, `ovpn-`, `ips-`, `ppp-`, `oc-` or `fvpn-` + the name.

For every type other than WireGuard, `net-vpn-up` answers `OK vpn.connecting` and the result arrives as an EVENT. Only one IPsec can be connected at a time, because charon uses `/run/charon.pid`; the second one answers `ERR vpn.ipsecBusy` ("Another IPsec VPN is already connected").

### Import formats (IPsec, PPTP, OpenConnect, Fortinet)

They go in the third field of `net-vpn-import`, with one `key=value` line per row.
- Empty lines and lines starting with `#` are ignored.
- An unknown key rejects the file.
- No value can contain control characters and the maximum length is 255.
- A PEM value (`-----BEGIN …`) continues on the following lines up to its `-----END …-----`.

**`ipsec`** (IKEv2):

| Key | |
|---|---|
| `server` | required: name or IP |
| `remote_id` | server identity. If missing, `server` is used. |
| `auth` | `eap` (username and password with EAP-MSCHAPv2, the typical case for providers), `psk` or `cert` |
| `user`, `password` | for `eap` |
| `psk`, `local_id` | for `psk`: the key has at least 8 characters; `local_id` is optional |
| `cert`, `key` | PEM, for `cert`. `local_id` is optional. |
| `ca` | PEM, optional. If missing, the authorities in `/etc/ssl/certs` apply. |
| `ike`, `esp` | proposals, optional (e.g. `aes256-sha256-modp2048`) |
| `routes` | `10.0.0.0/8,192.168.1.0/24`: split tunnel. If missing, all traffic goes through it. |

It always requests a virtual IP (`vips`).

**`pptp`**: `server` (name or IPv4), `user`, `password`, `mppe` (`required`, which is the default, `optional` or `off`) and `routes` (optional; if missing, all traffic goes through it).

**`openconnect`**:

| Key | |
|---|---|
| `server` | `host[:port][/path]` |
| `protocol` | `anyconnect` (default), `gp`, `pulse` or `fortinet` |
| `user`, `password` | |
| `usergroup` | optional (`--authgroup`) |
| `servercert` | optional: `pin-sha256:…` or the fingerprint in hex |

Routes and DNS are sent by the server. If it sends no routes, all traffic goes through it.

**`fortinet`**: `host`, `port` (443 by default), `alt-hosts` (more servers, `host[:port]` separated by commas, up to 4), `auth` (`password`, the default, or `sso`), `user` and `password` (only with `auth=password`), `trusted-cert` (sha256 fingerprints, 64 hex digits, with or without `:`, separated by commas, each one either for any server or `host@hex` for one server; there can be several `trusted-cert` lines; saved in lowercase, which is what openfortivpn compares), `sso-port` (only with `auth=sso`, 8020 by default), `cert` and `key` (a client certificate and its private key, PEM; both or neither), `key-password` (the key's pass phrase), `description` (free text shown under the name) and `routes` (optional; if missing, all traffic goes through it).

### Fortinet: more servers, client certificate, description

Settings' Fortinet form follows what the vendor's own client offers, as far as openfortivpn
1.23.1 (Debian 13) can do it:

| Option | In LordOS |
|---|---|
| Connection name, description | **Name** and **Description** (`description`, shown under the name in the VPN row). |
| Several remote gateways | **More servers** (`+ Add server`, one `host` or `host:port` per row, up to 4 after the main one). `forti_run` tries them in order: an unreachable server, a name that doesn't resolve or a failed TLS handshake moves on to the next; a certificate to trust, a refused sign-in or a tunnel that came up stops there. `net vpn <name> gateway <host:port>` says which one answered, and the row shows "via …" while connected. A certificate trusted from the prompt is saved for that server only (`trusted-cert=host@hex`; `net-vpn-trust name\nsha256\nhost`). Edit… lists the servers with a trusted certificate and can **Forget** them. |
| Custom port | **Port** (and `host:port` for the other servers). |
| Single sign-on | **Authentication → Single sign-on** (see below). |
| "Use external browser as user agent" | The only way LordOS can do it: the SDK has no web view, so the page always opens in the default browser. The form shows it as a fixed line ("Sign-in page opens in: Default browser"), not as a choice. |
| Auto-login with the identity provider from the OS account | Not applicable: LordOS accounts aren't directory accounts. The browser keeps the identity provider's session, so after the first sign-in the page usually goes straight through (or only asks for the authenticator approval), which is the same effect. |
| Client certificate | **Client certificate → Choose…**: the system file dialog; one PEM file with both, or the certificate and the key separately (`.pem`, `.crt`, `.cer`, `.key`). Settings takes the first `CERTIFICATE` block and the first private-key block (RSA, EC, PKCS#8, encrypted or not) and sends them to lord-netd, which keeps root-only copies (`/etc/lordos/net/vpn/<n>.cert.pem` and `.key.pem`, 0600) and passes them to openfortivpn as `user-cert` / `user-key` in its 0600 config. The key's pass phrase (**Key password**) goes into that same 0600 config as `pem-passphrase`, never on the command line. **PKCS#12 (`.p12`, `.pfx`) is not supported**: lord-netd has no PKCS#12 decoder (it needs ASN.1 plus RC2/3DES/AES and PBKDF), and adding one means a crypto library in the root network service; Settings says to export the certificate and key as PEM. A smartcard (`pkcs11:`) isn't offered either. A key that can't be loaded (wrong pass phrase, key of another certificate) is `vpn.fortiClientCert`. |
| Dual-stack IPv4/IPv6 | **Not offered**: openfortivpn 1.23.1 only brings up IPv4 inside the tunnel (it has no IPv6 address or route handling), so a switch would do nothing. |

### Fortinet with single sign-on

Some gateways don't take a user name and password: they send the person to the organization's
sign-in page (an identity provider over SAML, often with an authenticator-app approval). With
`auth=sso`, `forti_run` (`vpnproc.c`) does this:

1. **Certificate check first.** A short `openfortivpn --cookie-on-stdin` run with a placeholder
   cookie (never a user name or password) that is stopped as soon as it prints "Connected to
   gateway." — TLS is up and the certificate was accepted. If the certificate can't be verified,
   the person is asked now (see below), not after signing in. An unreachable gateway is reported
   here too.
2. **The sign-in page.** lord-netd listens on `127.0.0.1:<sso-port>` (loopback only) and sends
   `net vpn <name> sso https://<host>:<port>/remote/saml/start?redirect=1`. The Settings that asked
   to connect opens that address in the default browser (`openUrl`, the `x-scheme-handler/https`
   app) and shows "Waiting for you to sign in on the organization's page…" with the time left,
   **Open sign-in page** and **Cancel** (`net-vpn-down`). Other sessions show the same state
   without opening the browser. The wait lasts 5 minutes (`vpn.fortiSsoTimeout`).
3. **The return.** After the sign-in, the gateway redirects the browser to
   `http://127.0.0.1:<sso-port>/?id=<id>`. The port is set on the gateway (its "SAML redirect port",
   8020 unless the organization changed it), which is why it isn't a random free port. LordOS
   answers with a short "Signed in" page, checks the id (letters, digits and `-`, like
   openfortivpn), closes its listener, starts `openfortivpn --saml-login=<sso-port>` and, as soon as
   it says "Listening for SAML login", hands it the same request. openfortivpn exchanges the id for
   the session cookie and brings the tunnel up as usual ("Tunnel is up and running" → `connected`).

Why LordOS listens itself instead of leaving it to `--saml-login`: openfortivpn 1.23 waits only
5 × 10 s for the browser, too little for a person typing a password and approving on a phone.

The per-app firewall doesn't get in the way: lord-netd is a system service, not an app, and the
browser's connection to `127.0.0.1` is loopback, which the firewall never filters — except for an
app given the "no LAN" rule, which also covers `127.0.0.1` (docs/FIREWALL.md); a browser with that
rule can't complete the sign-in.

### Fortinet: certificates and errors

openfortivpn accepts a gateway whose certificate chains to a known authority and matches the host
name, or whose sha256 fingerprint is in `trusted-cert`. A gateway that sends its certificate without
the intermediate one fails that check on Linux even when other systems accept it (they fetch the
missing intermediate from the address in the certificate). openfortivpn then prints the certificate's
subject, issuer and fingerprint; `forti.c` reads that block and lord-netd sends
`net vpn <name> untrusted-cert {"sha256", "subject", "issuer", "changed"}`. Settings shows "This
server's certificate couldn't be verified", the fingerprint as `AB:CD:…`, who it was issued to and by,
and that the server may be sending an incomplete certificate chain. **Trust** (administrators) is
`net-vpn-trust` and connects again. If a trusted fingerprint was already saved and the server now
shows another one, `changed` is true and Settings says the certificate changed (like Remote Desk).
A renewed certificate means trusting it again.

Completing the chain automatically (downloading the intermediate from the certificate's address and
passing it as `--ca-file`) was left out: lord-netd is libc-only, with no TLS or X.509 code of its own,
and doing it would mean linking a TLS library into the root network service or running another tool
to read the server's certificate. The fingerprint is openfortivpn's own mechanism.

openfortivpn's other common failures become readable messages (`forti.c`, tested by
`tests/forti_test.c`): wrong user name or password (`auth-failed`; with single sign-on, `vpn.fortiSsoRefused`: the gateway didn't accept the sign-in), gateway unreachable
(`vpn.fortiUnreachable`), name that doesn't resolve (`vpn.serverUnresolved`), TLS failure
(`vpn.fortiTlsFailed`), signed in but no tunnel for this account (`vpn.fortiNoTunnel`), sign-in page
that didn't return (`vpn.fortiSsoFailed`), sign-in port in use (`vpn.fortiSsoPortBusy`), and any other
line as `vpn.fortiFailed detail=<text>`.

**Full tunnel.** The system's default route is never touched. It's done like OpenVPN's `redirect-gateway def1`:
- `0.0.0.0/1` and `128.0.0.0/1` through the tunnel;
- a `/32` route to the server through where it went before.

All three use protocol 76 (`RTPROT_LORDOS`): they're deleted on disconnect, and `net-restore` deletes any left over from an interruption.

### Notifications (`admin.onEvent`, text)

```
net dhcp <if> started | stopped | bound <ip>/<n> <gw|-> <seconds> | renew | no-carrier | nak | expired | reboot-timeout | error <reason>
net wifi <if> connected <ssid> | disconnected | wrong-key | no-sae | scan-results
net link restored <count>      (interfaces that appeared after boot and were brought up)
net wake <if> renew | ok | skipped | reassociate <why> | reset <why> | recovered-reassociate <why> | recovered-reset <why> | failed <why>
                               (after waking from sleep; why: not-associated | no-carrier | no-address | gateway-unreachable)
net vpn <name> connecting | connected [ip] | reconnecting | disconnected | need-auth | auth-failed | state <state> | error [reason] | log <openvpn error line>
               | sso <sign-in page URL> | untrusted-cert {"sha256","subject","issuer","changed","gateway"} | gateway <host:port>     (Fortinet)
daemon <process> <line>        (wpa_supplicant output: "wpa:<if>")
daemon <process> exit <code>   (end of "if:<if>", "wpa:<if>", "vpn:<name>")
```

## Security

- **Nothing from the user goes to a shell or as a free-form argument.**
  - IPs, prefixes, interface names, SSIDs and keys are validated in `actions.c`.
  - Programs have fixed paths: `/usr/sbin/wpa_supplicant`, `/usr/sbin/openvpn`, `/usr/lib/ipsec/charon`, `/usr/sbin/pppd`, `/usr/sbin/pptp`, `/usr/sbin/openconnect`, `/usr/bin/openfortivpn`, `/usr/bin/resolvectl`, `/usr/bin/networkctl`, `/usr/bin/nmcli` (two fixed command lines, only in `net-manage` / `net-unmanage`) and ifupdown's `ifdown --force <if>` / `ifup <if>` (`/usr/sbin` or `/sbin`, under `/usr/bin/timeout 30`; only in `net-manage` / `net-unmanage`).
  - No password goes on the command line. They go over VICI (IPsec), in 0600 files (pppd, openfortivpn) or through stdin (openconnect).
- **wpa_supplicant.**
  - We write its config and it only has the control socket.
  - Networks are loaded through that socket: the SSID goes in hex and the WPA2 key as an already computed PSK.
  - The WPA3 password travels in quotes and is rejected if it contains control characters.
- **WireGuard.**
  - `PostUp`/`PreUp`/`PostDown`/`PreDown`/`SaveConfig`/`Table`/`FwMark` are ignored with a warning: LordOS doesn't run commands.
  - An unknown key rejects the file.
- **OpenVPN.**
  - Only the client options in `ovpn.c`'s `allowed` list pass.
  - `up`, `down`, `script-security`, `plugin`, `route-up`, `config`, `cd`, `setenv`, `management`, `log`, `<connection>`, `auth-user-pass file`, certificates as files, etc. reject the file (tested).
  - LordOS adds `script-security 1` (only openvpn's own programs, such as `ip`), its own management interface and `verb 3`.
  - DNS servers pushed by the server are read from the `PUSH_REPLY` and applied by LordOS, because OpenVPN doesn't apply them without scripts.
- **IPsec.**
  - Each VPN has its own `charon` with a generated `strongswan.conf`. The file goes in `/etc/strongswan.d/lordos/<n>.conf` (0600) and the VICI socket in `/run/charon.lordos-<n>.vici`.
  - Those paths are the ones Debian's AppArmor profile allows for charon: with others, charon doesn't start ("invalid configuration"). The system's `strongswan.conf` doesn't include that folder.
  - charon loads only the plugins LordOS names: no `updown` (scripts) or `stroke`.
  - Keys, passwords and certificates travel over VICI with our own client. swanctl isn't used because its AppArmor profile only lets it talk to `/run/charon.vici`.
  - The DNS pushed by the server is taken from charon's log. The `resolve` plugin points to `resolvconf` at `/nonexistent`, so it touches nothing.
  - It uses random ports (`port = 0`), so it doesn't clash with a system strongSwan.
- **PPTP** is insecure: MS-CHAPv2 is broken and MPPE is RC4. It's there because old networks ask for it, and `vpnList`/`vpnTypes` mark it with `insecure: true`.
  - LordOS writes the pppd config. The `pty` is the only command: `/usr/sbin/pptp <already resolved IP> --nolaunchpppd`.
  - `ip-up`/`ip-down` point to a file that doesn't exist, and there is no way to add `plugin`, `connect` or any other option.
  - Only MS-CHAPv2 is accepted: PAP, CHAP, MS-CHAP and EAP are rejected.
- **OpenConnect.**
  - Its `--script` is `/etc/lordos/net/oc-script`, with fixed content. It only records in `/run/lordos/oc/<if>.connect` the variables the server sends (address, routes, DNS), and LordOS validates and applies them. vpnc-script isn't used.
  - The server certificate is validated against the system CAs or the `servercert` (pin) from the import.
- **Fortinet.** openfortivpn runs with `set-routes = 0`, `set-dns = 0` and `pppd-use-peerdns = 0`: LordOS sets routes and DNS. With `set-routes` it would change the system's default route. The pppd that openfortivpn launches does run the system's `/etc/ppp/ip-up.d` scripts; they don't belong to the user.
- **Secrets.**
  - They go in `/etc/lordos/net/vpn/<n>.conf|.ovpn|.auth|.ipsec|.pptp|.openconnect|.fortinet|.<ca|cert|key>.pem` and `/etc/lordos/net/wifi/<ssid-hex>.key`, root 0600.
  - Also in the generated configs: `/etc/lordos/net/ppp/<n>.options` and `/etc/lordos/net/fortinet/<n>.conf`, 0600.
  - The UI only sees the public `.json` files (0644). No action returns a private key; the public one, yes.
- **DNS.** It is only changed on LordOS interfaces (never on `managed: system` ones) and only from the system's network namespace (`sys.c`).
  - Why the namespace matters: `resolvectl` talks to the system's systemd-resolved with the interface number from its own namespace. Launched from another netns, that number may be eth0's.
  - This happened in a test: the tunnel's DNS ended up on eth0 and the VM was left without name resolution until running `resolvectl revert eth0`.
  - When a VPN goes down its DNS is reverted with `resolvectl revert`, while the interface still exists.

## Resident processes

They are children of `lord-netd` (or, without it, of the session's helper), which starts them with `admin_daemon_*`:

| Process | What it is |
|---|---|
| `if:<if>` | DHCP client. On Wi-Fi it also translates wpa_supplicant's notifications. `SIGUSR2`: confirm the lease now (after waking from sleep). |
| `wpa:<if>` | wpa_supplicant. Leaves a pidfile in `/run/lordos/wpa/<if>.pid` to kill one left over from a previous session. |
| `vpn:<name>` | Drives openvpn, charon, pppd, openconnect or openfortivpn. The program dies with it (`PDEATHSIG`). |

If `lord-netd` restarts, it brings everything back up and resumes the DHCP leases and the VPNs that were up. After a shutdown, VPNs don't reconnect by themselves.

## How to reproduce the test

Nothing touches eth0, where SSH comes in. Everything runs on veth, network namespaces and virtual radios.

```sh
make -C server build/net-test
./build/net-test crypto     # X25519 (RFC 7748), WPA PBKDF2 (IEEE 802.11i), base64
./build/net-test state      # what lord.net sees
./build/net-test wifi-saved # a saved network's key file: what a join without a password keeps (GitHub #124)
./build/net-test wifi-hidden # net-wifi-connect's options line (hidden, security=…) and the key each security allows
```

`sudo net-test act <action> '<arg with \n>'` runs an action like the helper does. `@file` adds a file. Resident processes leave their log in `/run/lordos/test/<process>.log`.

**DHCP**

```sh
sudo ip netns add lnt
sudo ip link add lnt0 type veth peer name lnt1
sudo ip link set lnt1 netns lnt
sudo ip -n lnt addr add 10.77.0.1/24 dev lnt1
sudo ip -n lnt link set lnt1 up
sudo ip netns exec lnt dnsmasq --no-daemon --conf-file=/dev/null --interface=lnt1 --bind-interfaces \
    --dhcp-range=10.77.0.50,10.77.0.99,2m --dhcp-option=6,10.77.0.1 &
sudo ./build/net-test act net-config 'lnt0\nmethod=dhcp'
```

Result: `bound 10.77.0.96/24 10.77.0.1 120`. After 60 s it renews (T1); `method=off` sends DHCPRELEASE.

**Split WireGuard**

```sh
# netns lnw with wg0 (official wg) at 10.88.0.2:51820
sudo ./build/net-test act net-vpn-import 'wireguard\nprueba\n@/tmp/wg.conf'    # PrivateKey = generate
sudo ./build/net-test act net-vpn-up prueba
ping 10.99.0.1
```

`net-vpn-status` shows the handshake.

**Full WireGuard (`AllowedIPs = 0.0.0.0/0`)** is tested inside another netns, `lnc`, because in the system namespace it would cut SSH:

```sh
sudo ip netns exec lnc ./build/net-test act net-vpn-up full
```

There you get rules 32764 (`main suppress_prefixlength 0`) and 32765 (`not fwmark 0xca6c lookup 51820`). Inside a netns DNS is not touched, on purpose.

**OpenVPN**

1. A PKI with `openssl` and an openvpn 2.6 server in `lnw` (UDP 1194, `tls-crypt`, `auth-user-pass-verify`, DNS and route push).
2. The client's `.ovpn` references the files next to it (`ca ca.crt`…).
3. `net-test ovpn-inline` (the same as `lord.net.prepareOvpn`), then `net-vpn-import`, `net-vpn-credentials` and `net-vpn-up`.

**Wi-Fi**

```sh
sudo modprobe mac80211_hwsim radios=2
sudo iw phy phy1 set netns name lnw
# in lnw: hostapd with WPA2 "LordTest" and dnsmasq on wlan1
sudo ./build/net-test act net-restore ''           # wpa_supplicant on wlan0
sudo ./build/net-test act net-wifi-scan wlan0
sudo ./build/net-test act net-wifi-connect 'wlan0\nLordTest\nclave-segura-1'
```

Joining a saved network again without its password (GitHub #124, 0.8.8.8): after the join above, `net-wifi-disconnect`,
then `net-wifi-connect 'wlan0\nLordTest\n'` (empty password). Checked on VM 127 with `mac80211_hwsim` and a WPA2 access
point from wpa_supplicant in AP mode: the build before saved the network as `open` and stayed `SCANNING`; 0.8.8.8 reaches
`COMPLETED` with the key kept.

**IPsec**

1. A server `charon` in `lnw`, with a private `/run` (`unshare -m` + tmpfs) and its config in `/etc/strongswan.d/lordtest/` and `/etc/swanctl/lordtest/`, because of AppArmor.
2. The `eap` connections (EAP-MSCHAPv2, server certificate from a test CA) and `psk`, with pool `10.20.0.0/24`, DNS `10.21.0.1` and `local_ts 10.21.0.0/24`.
3. On the client:

```
server=10.88.0.2
auth=eap
user=lord
password=s3creta
routes=10.21.0.0/24
ca=-----BEGIN CERTIFICATE-----
…
```

Then `net-vpn-import` and `net-vpn-up`. Result: `connected 10.20.0.1`, ping to 10.21.0.1 through `ips-<n>` and DNS 10.21.0.1 only on that interface. With the wrong password: `auth-failed`. The full tunnel is tested inside the `lnc` netns.

**PPTP**

1. `pptpd -c … -f` in `lnw`, with `require-mschap-v2` and `require-mppe-128`.
2. The test user goes in `/etc/ppp/chap-secrets` (restored at the end).
3. Result: `connected 10.30.0.10`, and in pppd's log `MPPE 128-bit stateless compression enabled`.

**OpenConnect**

1. `net-vpn-enable openconnect`.
2. `ocserv -f -c …` in `lnw`, with `auth = plain`, the test CA's certificate, `route = 10.21.0.0/24`, `dns` and `default-domain`.
3. Import with `servercert=pin-sha256:…`.
4. Result: `connected 10.40.0.11`, split route, DNS and domain on `oc-<n>`.

**Fortinet**

1. `net-vpn-enable fortinet`.
2. `net-vpn-up` against `10.88.0.2:10443`, a closed port. Result: `error vpn.fortiUnreachable` ("Couldn't reach the VPN server…") and then `disconnected`.
3. Single sign-on against a real gateway (November 2026, VM 125): the certificate prompt with the
   gateway's fingerprint, subject and issuer; after **Trust**, the browser opened the organization's
   sign-in page and Settings waited with the time left; **Cancel** stopped it. The sign-in itself and
   the tunnel need the organization's account.

**To clean up:** `ip netns del …`, `rmmod mac80211_hwsim` and delete `/etc/lordos/net/if`.

## Packages in the VM

| Package | What for |
|---|---|
| `wpasupplicant` | Wi-Fi (LordOS launches it). It ships `wpa_supplicant.service`, which in D-Bus mode doesn't touch interfaces; on a LordOS image it should be disabled. |
| `openvpn` | OpenVPN VPN (LordOS launches it). `openvpn.service` is an empty service. |
| `strongswan-charon`, `libcharon-extauth-plugins` | IPsec/IKEv2: the `charon` daemon and the EAP-MSCHAPv2 plugin. This is the minimum: `charon-systemd` and `strongswan-swanctl` aren't needed. `strongswan-charon` pulls in `strongswan-starter`, which enables itself and was disabled (`systemctl disable --now strongswan-starter`); on a LordOS image it ships disabled. |
| `pptp-linux`, `ppp` | PPTP |
| `openconnect`, `openfortivpn` | **Optional.** Not in the image: `net-vpn-enable` installs them. In the VM they were installed that way and removed again so the UI could test "Enable". |
| `hostapd`, `dnsmasq-base`, `iw`, `wireguard-tools` | Tests only: access point, DHCP server, moving radios between namespaces and the "official" WireGuard peer to compare against. |
| `pptpd`, `ocserv` | Tests only: PPTP and AnyConnect servers. Their services were left disabled (`systemctl disable --now`). |
| `strongswan-swanctl` | Tests only: loads the server charon's config. |

Already there: `openssl` (test PKI), systemd-networkd, systemd-resolved and the `wireguard` and `mac80211_hwsim` modules of kernel 6.12.

## Pending

- **Untested VPNs:**
  - Fortinet: a complete single sign-on and tunnel against a real gateway (it needs an account there).
  - GlobalProtect and Pulse/Ivanti with OpenConnect.
  - IPsec with a client certificate.
  - L2TP/IPsec, which isn't there.
- **VPN, more:** several IPsec connections at once, which today isn't possible because of charon's single pidfile. IPv6 inside the PPTP, OpenConnect and Fortinet tunnels (today IPv4 only).
- **Wi-Fi:** test WPA3/SAE with an SAE hostapd; WPA-Enterprise (802.1X); hidden networks from the UI; choosing among several BSSIDs.
- **IPv6:** DHCPv6 (today the kernel does SLAAC on its own) and DNS via RA (RDNSS).
- **VPN at boot:** a per-VPN "connect automatically" option. Today interfaces, Wi-Fi and the VPNs that were up before a `lord-netd` restart are restored, but not those from before a shutdown.
- **After waking from sleep:** confirm on a radio that loses its association while asleep (issue #14) that the check notices it and that re-associating, or turning the card off and on, brings it back.
- **Test `lord-netd` with a real physical NIC and Wi-Fi** on a system installed from the ISO (on VM 119 it was tested with a veth and `lord-sessiond` installed like the `.deb`).
- **ifupdown:** the hand-over (since 0.8.10, issue #350) ran against a real ifupdown 0.8.44 with an emulated Wi-Fi card (`mac80211_hwsim`), through lord-netd's actions run directly (`net-test act`), not yet with a full LordOS installed by `install.sh` nor on real Wi-Fi hardware. A `wpa_supplicant@<if>.service` unit is stopped as a process, not disabled.
- **NetworkManager, not tested against a real one:** the take-over (below) is covered by unit tests of the file and the state; `nmcli`'s two command lines have not run against a live NetworkManager yet.
- **A computer installed from the ISO** has none of the three managers and no LordOS package depends on one. An interface LordOS configured falls to "managed by the system" there only when another package installs one (for example `apt install` of an app that Recommends `network-manager`, which then takes every device it sees).
