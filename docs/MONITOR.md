# Monitor

Preinstalled native app (`apps/monitor`) to see how this machine is being used: CPU, memory,
network, disks, processes and each app's network connections on a world map. It copies the look
of TangoOS's Monitor (`tangoos/web/packages/app-monitor`): segmented tabs, dark cards with an icon,
a big number and a live area chart, a row of small figures and a footer with the sampling rate.
The Network tab takes the shape of a per-app network monitor (apps on the left, map in the middle, summary on
the right).

Phase 1 was read-only. Since then the Network tab holds per-app firewall rules (Phase 2) and, in
0.8.1, the Processes tab can stop a process and show its details ("Process actions"). In 0.8.2
each destination of an app has its own allow/block switch, the traffic chart reaches back 30 days
("Traffic history"), the Disks tab shows each disk's temperature and health, and the session can
notify when a disk gets too hot or less healthy ("Disk temperature and health"). In 0.8.3 the
remote desktop is a row of its own and blocking an app cuts the connections it had open. In 0.8.5
(0.8.5-beta, released 2026-10-27) the Network tab became a tree with a view menu and search chips, LordOS's own
components and the system's services got rows of their own, and the menu bar network item and the
blocklists arrived ("Network, second generation").

## Tabs

| Tab | What it shows |
|---|---|
| Overview | CPU, Memory, Network and Disk with a 60 s chart; (0.8.8.6) the main GPU (load, graphics memory, temperature, fan, the app using it most, "+N" with several; a click opens the GPU tab), LordOS's AI (active engine or idle) and running virtual machines; below, CPU temperature, fan, 1 min load, 5/15 min load and cached memory |
| CPU | total usage (big chart), one chart per core, 1/5/15 load, temperature and tasks |
| Memory | stacked bar (apps, system and drivers, file cache, free), swap, "Using the most memory" (each app's processes added up, the 8 largest; since 0.8.8.8 each process counts its proportional memory, PSS, when lord-server could read it, the user's own processes of 8 MB or more, else its resident memory; a sandbox wrapper (`bwrap`) adds its memory to the app but isn't counted as one of its processes: `apps/monitor/memtop.js`) and a 60 s chart |
| Network | apps with connections, map, summary or detail of the chosen app (see below) |
| Disks | total read and write; one row per disk (model, `/dev`, size, temperature, health, rates); the chosen disk's temperature over the last 30 minutes and its health, with "Open in Disks" (see "Disk temperature and health") |
| Processes | sortable table (CPU, memory, threads, PID, user), search, "Mine" / "All"; Stop and Get Info for the selected process (see "Process actions") |
| GPU | (0.8.8.6) each graphics card drawn live, load, temperature and fan history, the apps using it, graphics memory, clocks, power, the installed APIs, LordOS's AI engines and, for administrators on amdgpu, the fan by hand (`apps/monitor/Gpu.jsx`, see "GPU") |
| Cooling | the cooling hardware drawn live, the active fan profile, a temperature and fan history and "full speed" (`apps/monitor/Cooling.jsx`, see `FANS.md`) |
| Voltage | (0.8.7) only on machines that report something: the input rail or battery with a trace, the board's power state and rails, motherboard sensors, batteries and adapters (`apps/monitor/Voltage.jsx`, see "Voltage") |

Charts pause with the mouse over them and show a crosshair with the values at that instant, as in
TangoOS. Time always runs left to right, also in Arabic and Hebrew; the rest of the window mirrors
itself.

### Network

Since 0.8.5 the left column is a tree with a view menu, search chips and rows for LordOS's own
parts and the system's services: see "Network, second generation (0.8.5)" below. What follows is
the rest of the tab, and the first generation of the list.

- **Left:** search (by app, address or country) and one row per app with its icon, number of
  connections, a traffic bar (received in green, sent in orange, relative to the app that moved
  the most), a tiny live activity indicator (its traffic over the last 12 s, one bar per second),
  the bytes and the **Rule** column: a per-app allow/deny switch that `lord-netperm`
  enforces in the kernel (see "Phase 2"). Each app expands to show its destinations, one row per
  name the system resolver gave (its addresses together) or per address, with the country, the
  ones the firewall reported recently ("recent connection" or "recently denied") and, since 0.8.2,
  **each one's own allow/block switch** (see "Per-destination switches"); a click on a row selects
  it in the right panel. Since 0.8.3 the app's name gets the row's whole width and wraps to two
  lines (the connection count and the denied badge sit next to the traffic bar; the column is
  336 px and the Data and Rule columns are narrower). Since 0.8.5 the list covers what sits below TCP and
  UDP too (`conn.c`): TCP and UDP from `sock_diag`; ICMP "ping" sockets from `/proc/net/icmp` and `icmp6`,
  shown as "ICMP (ping)" without a destination (the kernel keeps none for an unconnected ping socket);
  raw IP sockets from `/proc/net/raw` and `raw6`, with their IP protocol (ICMP, IGMP, GRE, ESP, OSPF,
  VRRP…); and packet sockets from `/proc/net/packet`, with the ethertype (ALL, IPv4, ARP, IPv6, EAPOL,
  LLDP…) and the interface. Raw and packet sockets need `CAP_NET_RAW` and can see or forge traffic, so
  the row says so. `build/conn-dump` prints one reading for checking it by hand (on VM 116: a ping, a raw
  ICMP socket and an ARP packet socket on eth0, the last two from a process given `CAP_NET_RAW`). The remote desktop's bridge runs as the user but isn't dumpable, so
  its sockets can't be traced to a pid; `conn.c` gives the sockets in `lordos.service`'s root-owned
  `supervisor` group to Remote Desktop (its WebRTC UDP ports), instead of an unknown "?". At the bottom,
  the machine's traffic:
  - the current download and upload speed;
  - two pills with what was sent (↑, orange) and received (↓, green) in the visible minute;
  - a **mirrored chart** of the last 60 s (`TrafficChart.jsx`, `drawMirror` in `draw.js`): one bar
    per second, sent above the baseline and received below, every bar on a faint full-height track
    so the strip reads as one continuous chart even when idle; the newest second grows in from the
    right edge while the rest slides left, redrawn at the 4 samples per second with the window in
    front (once per second behind it). Auto-scaled to a "nice" maximum shown at both ends; any
    bucket that moved bytes is at least one pixel tall;
  - since 0.8.2, a zoom above the chart: **60 s** (the live minute), **1 h**, **24 h**, **7 d**
    and **30 d**, with ‹ › to step one window back or forward and **Now** to come back (see
    "Traffic history").
- **Center:** the map fills the whole height of the column. It has an arc from "This computer" to
  each country, one dot per country (bigger the more connections) and pill labels with the name
  and the count. It's controlled like this:
  - wheel: zoom toward the cursor;
  - touchpad: pinching zooms toward the center of the gesture and two fingers move the map (see
    `TRACKPAD.md`; with remote desktop, the browser's trackpad pinch works too).
    Screenshots: [before](trackpad-map-before.png) and [after pinching](trackpad-map-after.png);
  - drag: move;
  - double click: zoom in;
  - `+`, `−` and "show all" buttons in the corner.

  When zoomed in, the borders and names of the other countries show. The Lite base has no cities,
  so labels are always countries. (0.8.2: city labels would need a city-level IP database with a
  compatible license; Debian 13 only ships country-level ones, `geoip-database`, so none was added.)

  **Direction of the traffic.** While bytes move, dots travel along each arc: sent (orange) from
  "This computer" to the place, received (green) back. The higher the rate, the more dots (1 to 4
  each way) and the faster they go (3.4 s to 1 s per trip, on a log scale from 64 B/s to about
  4 MB/s); any traffic at all moves (one slow dot each way below 64 B/s, 0.8.5). An idle arc has no
  dots and is drawn thinner, still plainly visible (`idle` in the map request, `map.c`). The map
  follows the list: every app's places, the selected app's, or, with a search or a filter (direction,
  protocol, status, chips), only the places of the connections the list shows. A click on the empty space
  under the list clears the selection (0.8.5). Each app has its own
  arc per place, in its own color (the dot before it in the list; the order apps first reached the
  internet, twelve colors), lifted apart when several apps reach the same country (`arcs` in the map
  request: color and lift per arc). A host's own rate misses short connections, so what the app's rate
  doesn't account for is spread over its internet hosts by their bytes. Sockets the kernel reports
  without a cgroup (ping and raw sockets from /proc/net, packet sockets) take their process's
  (`/proc/<pid>/cgroup`, `conn.c`). The
  dots are small ready-made images (a ring and the direction's color, drawn once) moved with
  `lord.setStyle`, no React render per frame: 12 frames per second with the window in front, 5
  behind it, at most the 12 busiest arcs and only those on screen; the timer stops with the window
  minimized, while the map is being moved and when nothing moves. Each frame repaints only the
  small rectangles the dots left and entered (0.8.2, "Several damaged rectangles", off by default
  in the 0.8.2 release). With Appearance → Reduce motion, each busy arc shows two still markers instead: a short
  comet of three dots, the biggest in front, pointing the way the bytes go.

  When an app is chosen, the map shows only its places and frames them. A click on a dot or an arc
  chooses that country: the right panel shows its apps, addresses, ports and bytes. At the bottom,
  a line with the DB-IP attribution and the link to the privacy settings.
- **Right** (0.8.3: the overlay scroll bar sits in the panel's padding, so it never covers a value
  and no strip is reserved; long values, app names and destinations wrap to two lines instead of
  being cut). Every section folds with a click on its header (▾/▸) and the folded ones are
  remembered (`settings.monitor.netFolded`), for every app and the next time Monitor opens:
  - no selection: traffic (current and since boot), allowed and denied connections (0: there are
    no rules yet), incoming, listening and from other users, and the apps and destinations with the
    most traffic, each with "↓ received · ↑ sent" (destinations by the name the resolver gave,
    when known);
  - with a history zoom chosen (0.8.2): also "Most traffic · 24 h" (or the zoom chosen), the apps
    that moved the most in that window, from the history file;
  - with an app chosen, in the sections Process (executable path, user, PIDs), Rule (rule,
    counts, a "Rules for this app" link to Settings → Privacy with that app open), Connections
    (active, incoming, listening, destinations), Data (bytes and speed with the app's own mirrored chart of the last
    minute, one bar per second, or the history window chosen), Ports and protocols (with the
    listening ports) and Destinations. A selected address offers **Allow / Block this domain** (or "this address" when no
    name is known) for that app: a sheet prefilled with the destination (see `FIREWALL.md`, "Rules
    by app");
  - with a country chosen: bytes, apps and addresses (with ports and app).

Hosts are shown by the name the system resolver gave the app (see "Per-destination switches"), or
as IPs when there is none. There is no reverse DNS: asking for an IP's name sends it to the DNS
server, and this app's rule is that no address leaves the machine.

**"This computer"** is placed by the time zone (`/etc/localtime` → coordinates from
`/usr/share/zoneinfo/zone1970.tab`), without the network.

### Network, second generation (0.8.5)

![Monitor → Network: the tree, a listed destination and the system rows](monitor-net2-tree.png)

**Rows for LordOS's own parts.** Everything built in that uses the network is a row of its own,
backed by its own process and cgroup scope, so its rules are enforced by the kernel like any app's
(`FIREWALL.md`, "LordOS components in their own scopes"):

| Row | Firewall id | Its traffic |
|---|---|---|
| Mail and calendars | `lordos:mail` | lord-maild's servers (Mail, Calendar, Contacts, Reminders sync), made by Mail's connector |
| Store and updates | `lordos:store` | the package engine's downloads (the Store, Settings → General, the daily update check) |
| Printers and scanners | `lordos:print` | IPP and eSCL to network printers and scanners, and their mDNS discovery |
| Terminal | `lordos:terminal` | the shell of every terminal and every program it starts; the detail lists the programs by name |
| Blocklist updates | `lordos:lists` | the daily blocklist downloads (`lord-fetch`) |
| Weather | `lordos:weather` | the weather widget's forecasts from Open-Meteo, once turned on (`lord-fetch`) |
| Flathub | `lordos:flathub` | Flatpak's catalog, installs and updates, and the Store's rankings from `flathub.org` (`lord-fetch`, at most once a day per list; FLATPAK.md "Rankings from Flathub's API") |
| VPN | `lordos:vpn` | the counters of LordOS's own VPN interfaces (Settings → Network); not blockable |
| Name resolution (DNS) | `system:dns` | systemd-resolved; shown, never blockable |
| Time synchronization | `system:time` | systemd-timesyncd; shown, never blockable |
| Network service | `system:network` | lord-netd's own leaf (DHCP, Wi-Fi, the VPN daemons); shown, never blockable |

Apps that never touch the network (Calculator, Notes…) never appear: a row exists only for traffic.
The essential system rows show "System" instead of a connection count and a dash instead of a switch.
Blocking the Store asks first, because no security update arrives while it is blocked:

![Blocking the Store and updates asks first](monitor-net2-store-warning.png)

The **"LordOS" row** is now what is left in lord-server itself, close to zero; every socket a
component's connector made counts as that component's, also in the open-connections list (the
socket's cgroup, `INET_DIAG_CGROUP_ID`, mapped to the session's scopes: conn.c `cgApp`).

![The rows: Terminal with its program, the system services and the Store](monitor-net2-components.png)

**The tree.** Each app opens into its destinations (the name the system resolver gave, or the
address), a name with several addresses opens into them, and each address into its ports (TCP 443,
UDP 443…). Every row has its received and sent bytes, a tiny up/down meter of its current rate
(log scale), and, for a destination, its own allow/deny switch with a hint when something else
decides it (another rule, the app's default, a restriction, the deny mode or a blocklist: "Blocked
by the list Scam sites"). Long lists fold after eight rows ("N more…"). For an address reached
through a CNAME chain the row shows the shortest name (usually the one the app asked for) and
searches every name of the chain. The per-port bytes come from lord-netperm (np_flows is per
address and port since 0.8.5; COUNTS sends each address's eight busiest ports).

**The view menu** (one pop-up button at the top of the column) holds the whole view, kept per user in
`settings.monitor.netView`:

- group by: apps, domains, addresses, ports or countries (the tree's levels follow: a domain opens
  into its apps and their ports, a port into its apps and their destinations…);
- direction: all, outgoing, incoming; protocol: all, TCP, UDP and QUIC; status: everything,
  allowed, denied, with rules;
- sort by: name, most traffic, least traffic, most recent, most connections;
- "Show network activity in the menu bar" and "Blocklists…" (Settings → Privacy).

![The view menu](monitor-net2-view-menu.png) ![Grouped by port](monitor-net2-ports.png)

**Search with chips.** Typing `app:firefox`, `domain:example.com`, `ip:10.0.0.0/8`, `port:443`,
`proto:udp` (or `quic`) or `country:AR` and a space turns the token into a chip; Enter turns every
word (an address or network becomes an IP chip, a number a port, `tcp`/`udp` a protocol, two
capital letters a country, a name with a dot a domain, anything else an app). Chips of different
kinds combine (app *and* domain), two of the same kind are alternatives; the rest of the text
matches anywhere. Backspace in an empty field removes the last chip. There is no city chip: there
is no city-level IP database with a compatible licence (see "Map").

![Two chips: port 443 and domain debian.org](monitor-net2-chips.png)

**The time range.** The traffic chart's zoom (1 h, 24 h, 7 d, 30 d, with ‹ ›) now also drives the
list: in a history window it shows each app's bytes in that window, from the history file. The
history never keeps destinations (see "Traffic history", Privacy), so in a window the rows have no
children; the live view keeps the tree.

The pure part (tokens, filters, grouping, sorting, the saved view) is `sdk/netmodel.js`, tested by
`server/tests/netmodel_test.mjs`; the tab is `apps/monitor/Network.jsx` and `apps/monitor/NetTree.jsx`.

### The menu bar network item (0.8.5)

Optional and off by default (Settings → Privacy → Monitor → "Network activity in the menu bar", or
the view menu). It shows the upload and download rates in the status area, rounded ("↑5K ↓231K",
"0" under 1 KB/s), updated every other second and only redrawn when the rounded value changes.
Its panel:

- the sent (up) and received (down) graph of the last five minutes, 60 bars of 5 s, and their totals;
- the apps moving data now, with their rates;
- **Recently denied** in the last ten minutes, with a count, the same destination grouped (×N);
- the firewall mode: Allow silently, Deny silently, Off (`FIREWALL.md`, "The modes"). The ask mode
  is not offered until it exists; rule profiles come with the rules manager (its own release after
  0.8.5, `ROADMAP.md`);
- the blocklists (lists on, entries) and "Open Monitor…".

While the item is shown it reads `lord.monitor.netTotals()` (one read of `/proc/net/dev`) once
per second, without the Monitor's sampling thread; lord-netperm's notices are read only while the
panel is open. Hidden, it costs nothing. `sdk/netstatus.jsx`.

Two switches show it (GitHub #476): the Privacy one above, which turns on the reading, and Settings → Desktop & Dock →
Menu Bar (or Taskbar) → "Network", which says whether the item may take a place in the bar (on by default). Since
0.8.10.3 turning the Privacy switch on (or the view menu's item) also turns "Network" on (`netItemPatch` in
`sdk/menubarmodel.js`), so one switch is enough; if "Network" is turned off later, the Privacy section says the item is
hidden and offers **Show**. The rates are stacked in two small lines, or, with "Upload and download side by side"
(`settings.monitor.menuSideBySide`, off unless chosen), in one larger line. Classic's taskbar at the left or right shows
no status items, this one included.

![The panel](menubar-network-panel.png) ![Deny silently cut the open download; DNS still works](menubar-network-deny.png)

### Blocklists (0.8.5)

Settings → Privacy → Blocklists (`apps/monitor/Blocklists.jsx`): the curated catalog by topic, each
list with its source, its licence, how many entries it had and when it was downloaded; a checkbox
turns it on, "Update Now" downloads again, and your own lists take an https address and a format.
How they are downloaded, checked and enforced is in `FIREWALL.md`, "Blocklists". The Monitor shows
the lists in its summary, "On the list …" under a destination, and "by a blocklist" in Recently
denied.

![Settings → Privacy → Blocklists](settings-blocklists.png)

![Malware lists on, and your own list by its https address](settings-blocklists-malware.png) ![A custom address list, downloaded and checked](settings-blocklists-custom.png)

### Measurements (0.8.5, VM 118, 4 vCPU Xeon Silver 4108, kernel 6.12)

Same session, same test traffic (curl in an app scope: a 120 KB/s download and HTTPS requests every
4 s), main's build (0.8.3 + 0.8.4 so far) against this one, 30 s each, lord-server's CPU in % of
one core:

| | main | this build |
|---|---|---|
| Monitor open on Network, traffic | 17.1 / 16.1 % | 14.8 / 14.0 % (the tree, chips, system rows; 4 blocklists on) |
| desktop idle, menu bar item off | 2.65 % (the VM's previous install) | 2.93 % (4 blocklists on) |
| desktop idle, menu bar item on | — | 2.95 % |
| desktop with traffic, item on / its panel open | — | 0.97 % / 3.87 % |

Memory with 4 lists (379,991 names, 19,405 networks): lord-netperm 13.8 MB (2.9 MB without lists),
lord-server 142 MB with the Monitor open (131 MB on main). The per-packet cost is in `FIREWALL.md`
("Measurements, 0.8.5").

**Before** (main, no lists: the scam site connects) **and after:**

![Before](monitor-net2-before.png) ![After, light](monitor-net2-tree-light.png)

### Remote desktop (0.8.3)

While the remote desktop is on (Settings → Sharing), it is one more row in the app list, **Remote
desktop**, with the Sharing icon: its traffic bar and bytes, the number of browsers connected and,
in the red badge, the failed sign-ins of the last 24 hours. `lord-sessiond` serves it as root,
outside the session's apps, so its sockets never appear among them (they are counted in "From other
users"); the row is built from `lord-sessiond`'s own state (`apps/monitor/RemoteDesktop.jsx`). Its
Rule switch is fixed: the per-app firewall doesn't apply to it; its own lists do.

The detail panel, in the same folding sections:

- **Connected:** each browser's address, user, how long, and its traffic (bytes each way and the
  current rate, reported by the bridge to its root parent every 2 s), with **Block**;
- **Failed sign-ins:** address, the name that was typed (cleaned to printable ASCII), how many times
  and when, with **Block**. Administrators only: it comes from the admin action `remote-failures`,
  which re-validates every row; passwords are never kept anywhere;
- **Temporarily blocked:** the lockout's blocks with the time left, **Unblock** and **Block
  permanently**;
- **Address lists:** the mode, the blocklist (with Unblock), the allowlist, and a field to block a
  typed address or network.

Every action is one of the fixed admin actions Settings uses (`remote-block`, `remote-unblock`;
`sdk/remote.js` `remoteAccess`), validated again on the root side. Everything else is read-only:
`/run/lordos/status.json` (clients, blocks, lists; no user names typed by strangers) through
`lord.remote.status()`. See [REMOTE.md](REMOTE.md), "Blocked and allowed addresses".

![Monitor → Network: the remote desktop (dark)](monitor-remote-desktop-dark.png)

![The same in light mode](monitor-remote-desktop-light.png)

### Blocking cuts what is open (0.8.3)

Switching an app's rule off (or a destination's switch, or adding a restriction) now also ends the
connections it already had: the kernel drops their packets and `lord-netperm` closes the sockets
(`FIREWALL.md`, "Existing connections are cut"). Each cut connection adds one to the app's
*denied* count, and the bytes dropped meanwhile show in its details as **Blocked traffic**
(`COUNTS` index 7). Within a second of the switch the row shows it.

### Per-destination switches (0.8.2)

An open app row lists the destinations it reached and gives each one an allow/block switch
(green: allowed, red: blocked), the same per-app rules Settings → Privacy → Network rules by app
edits (`FIREWALL.md`, "Rules by app"); there is no new enforcement:

- **What a row is:** one per name the system resolver gave for the app's addresses (from
  `lord-netperm`'s notices, `hosts`), with its addresses together ("cdn.example.net (4)"), or one
  per address when no name is known. The first eight show, then "N more…" (and "Show fewer").
  While the row is open the order is kept: busiest first when it opens, newcomers below, so a
  switch never moves under the pointer.
- **What the switch shows** is what the app's rules decide for that destination right now:
  `sdk/fwrule.js` `decide()` runs the same order as `fw_decide` (restrictions, then the most
  specific matching rule; no rule: the mode, which allows — since 0.8.5 the "Deny silently" mode and the
  blocklists can also decide, `decide()`'s `mode` and lists). When another rule decides, the row
  says which ("By the rule \*.example.com", "Follows this app's default"); a restriction ("no
  internet") locks the switch and says so.
- **What a click does** (`toggleOp()`): it writes the rule for exactly that name (or address),
  any port and protocol, with the other verdict; if that name already has its own rule it is flipped,
  or removed when the app's other rules alone already give the new verdict, so going back and forth
  never piles up rules. It goes through `lord.fw.addRule` / `updateRule` / `removeRule`, which save
  `firewall.json` and send `RELOAD`; `lord-netperm` applies it to the next connection.
- Domains match the names the system resolver returned (`FIREWALL.md`, "What domain rules can't
  see"): a browser using its own encrypted DNS shows addresses, and those rows write address rules.
- **Tests:** `server/tests/fw_domain_cases.txt`, 37 cases (exact names, wildcards, CNAME chains,
  networks, ports, protocols, LAN/internet, restrictions, IPv6), run through `fw_decide` by
  `build/fwdest-test` — once from the store and once after a round trip through the
  `firewall.json` text — and through `decide()` by `fwrule_input_test.mjs`, which also checks the
  switch's add / flip / remove choices. On VM 119 a click on a Firefox ESR destination wrote
  `{"app":"desktop:firefox-esr","dst":"scripts.webcontentassessor.com","action":"deny"}` and
  `lord-netperm` logged the reload.

### Traffic history (0.8.2)

The chart's zoom reads a history lord-server keeps: bytes received and sent **per minute for 7 days
and per hour for 30 days**, for the machine (every interface but `lo`, as the live totals) and for
each of the user's apps (`lord-netperm`'s per-app counters, the ones the live list uses).

| Zoom | Window | One bar |
|---|---|---|
| 60 s | the live minute (as before) | 1 s |
| 1 h | 1 hour | 1 minute |
| 24 h | 24 hours | 15 minutes |
| 7 d | 7 days | 1 hour |
| 30 d | 30 days | 6 hours |

‹ and › move one window back or forward (no further back than the oldest record), **Now** comes
back to the present; a window that reaches the present is read again every minute. With an app
selected its own chart follows the same window. Bars are average rates over the bar, the pills the
window's totals.

**Privacy.**

- **Whose file:** the apps are the user's own, so the history is the user's:
  `$XDG_STATE_HOME/lordos/net-history.bin` (default `~/.local/state/lordos/net-history.bin`),
  mode 0600 in a 0700 folder, written by the user's own lord-server. No root process writes into
  a home folder, and the machine's total is recorded only while that user's session runs.
- **What it holds:** app ids (`desktop:firefox-esr`, `lpk:…`, `lordos`) and byte counts. **Never an
  address, a domain name or a country**, whatever the "connections" switch says: the long-term
  file can't be used to rebuild where the machine went, only how much each app moved. (The live
  lists keep showing addresses and names while the Monitor is open and "connections" is on.)
- **Switch and Clear:** Settings → Privacy → Monitor → **Keep a traffic history** (on by default;
  `settings.monitor.history`) stops recording at once; **Clear History** deletes the file and what
  is in memory. Nothing leaves the machine.
- The login screen and isolated apps never record (lord-server only allows it in a user session).

**How it is written** (`server/src/monitor/netrec.c`, `nethist.c`):

- every 5 s lord-server reads `/proc/net/dev` and the latest per-app counters `lord-netperm`
  already sends it (`COUNTS`, read without waiting from the same socket `lord.fw` uses), and adds
  the difference to the minute in progress (in memory: its totals and one entry per app that
  moved bytes);
- when the minute ends it **appends one record** to the file, a few dozen bytes in one `write`;
- at startup and every 6 hours a **compaction** folds minutes older than 7 days into hours, drops
  hours older than 30 days and any damaged tail, and replaces the file atomically (a temporary file,
  `fsync`, `rename`). 40 days of one record every 10 minutes compact to under 64 KB (`nethist-test`); a
  week of minutes with a few apps is a few hundred KB.

**File format.** `"LNH1"`, a version byte and three reserved bytes, then records
`[type u8][length u16][payload][CRC-32]`; payloads use LEB128 numbers. `APP` gives an app id an
index; `MIN` (Unix time / 60) and `HOUR` (Unix time / 3600) hold the totals and `(index, rx, tx)`
per app. The reader checks every length, every varint and every CRC and stops at the first record
that doesn't check out (a crash in the middle of a write): what came before is kept and the next
compaction drops the rest. A file that isn't ours, that isn't a regular file of the user's or that
is bigger than 8 MB is not read; a symlink in its place is refused.

**Cost.** One small file read and a look at a buffer every 5 s, one append per minute: nothing
measurable next to the session (the main loop wakes every 5 s for it, only while recording is on).

`lord.monitor.history({ from, step, n, app })` returns `{ res, oldest, now, enabled, rx: [n], tx: [n],
top: [[app, rx, tx]] }`: bytes per bucket (`from` and `step` in Unix seconds, `n` ≤ 1500), for the
machine or one app id; `res` is the finest resolution found (60 or 3600 s), records longer than a
bucket are spread over it. `historyEnable(on)` and `historyClear()` go with the setting and the
button.

**Tests:** `build/nethist-test` (in `make -C server test`): totals survive writing, reopening and
bigger buckets; the top apps; 40 days of records rotate to 7 days of minutes and 30 days of hours
(totals checked exactly); a cut at every byte of a file and 2,000 random byte changes never crash,
keep what came before the damage and leave a clean file after the next write; a foreign file is
replaced; more than 1,024 apps go to "other"; Clear removes everything and recording goes on; a
symlink is refused. Also run with `-fsanitize=address,undefined`.

### Process actions (0.8.1)

Select a row in Processes and use the two buttons next to "Mine / All", the right-click menu, a
double click or the keyboard:

| Action | Toolbar | Menu | Keys |
|---|---|---|---|
| **Stop** | circle with a cross | "Quit Process…" | Delete (or ❖/Ctrl+Backspace) |
| **Get Info** | circled "i" | "Get Info" | ❖/Ctrl+I, Enter, double click |

The arrow keys move the selection. Both buttons are disabled while nothing is selected.
❖/Ctrl+Q is not used: it quits the Monitor.

**Stop** opens a sheet: *Are you sure you want to quit "name"?* with **Quit** (SIGTERM: the process
is asked to close), **Force Quit** (SIGKILL) and **Cancel**.

- **The user's own processes** (same uid) are signalled by `lord-server` itself with a syscall,
  not a program: `lord.monitor.signal(pid, start, 'TERM' | 'KILL')` (`js_monitor.c` →
  `proc_signal()` in `monitor/procctl.c`).
- **Another user's or root's processes**, only for administrators (sudo/admin/wheel): the root
  helper's fixed action `proc-signal <pid> <start> TERM|KILL` (`monitor/proc_admin.c`), the same
  authorization as every other privileged action (`admin.c` refuses a non-administrator with
  `admin.notAdmin`). The arguments are two decimal numbers and one of two words, checked on the root
  side; there is no shell and no program. A non-administrator gets an explanation instead of the
  buttons.
- **No PID-reuse races.** Every row carries `st`, the process's start time in clock ticks (field 22
  of `/proc/<pid>/stat`). `proc_signal()` first pins the process with `pidfd_open`, then compares
  the start time, and only then calls `pidfd_send_signal` on that pidfd. If the process ended and
  its PID was given to another one before the pin, the start time differs and the request is
  refused (`proc.gone`); if it ends after the pin, the signal can only reach the pinned (dead)
  process. Kernels without pidfd fall back to `kill(2)` right after the check.
- **Protected processes** can't be stopped from the Monitor, in either path (`proc_protect_reason()`;
  each row has `prot`, and the C side checks again). The sheet explains why instead:

  | `prot` | Which | Explanation |
  |---|---|---|
  | `init` | PID 1 | "This process starts and runs the whole system." |
  | `kernel` | kernel threads (`PF_KTHREAD`) | "This is part of the Linux kernel." |
  | `session` | the session's own `lord-server` | "This is your LordOS session. To end it, use Log Out…" |
  | `system` | `lord-sessiond`, `lord-netperm`, `lord-netd`, `lord-fand`, `lord-vault`, `lord-maild`, `lord-doc`, `lord-media`, the root helper (`lord-admin`), any `lord-server` that is not an isolated app (another session, a terminal holder), PipeWire (`pipewire`, `pipewire-pulse`, `wireplumber`) and the systemd managers | "This process is part of LordOS." |

  An isolated `.lpk` app (`lord-server --app <id>`) is not protected: a hung app can be quit. The
  names are matched against the process name and, when it can be read, the executable's name. This
  is a guard against mistakes, not a security boundary (the kernel's rules on who may signal whom
  still apply; a terminal can always `kill` the user's own processes).

**Get Info** opens a sheet that follows the process once per second while it is open:

- **Header:** icon, name, PID and user; the executable path and the command line (arguments with
  spaces are quoted; up to four lines, then "…"; at most 128 arguments of 2 KB each are read).
- **Memory:** real (RSS), virtual, shared, private, proportional share (PSS) and swapped out, plus
  the real memory by kind (anonymous, mapped files, shared memory objects). From
  `/proc/<pid>/status` (anyone can read it) and `/proc/<pid>/smaps_rollup` (the owner or root).
- **Statistics:** user (and the effective uid if it differs), parent process (a link: it selects the
  parent and shows its details), process group and session, CPU %, CPU time, threads, context
  switches (voluntary and forced), page faults (minor and major), start time, nice and priority, the
  control group (the app scope, as the firewall sees it) and the restrictions LordOS knows about:
  an isolated LordOS app (Landlock, seccomp, its own cgroup), a seccomp filter, "no new
  privileges", a network block rule and the app's restrictions from Settings → Privacy (`lord.fw`).
- **Open files and ports:** each descriptor of `/proc/<pid>/fd` (up to 300; the total is always
  shown): files, devices, pipes, kernel objects and sockets, with the protocol, local and remote
  address and TCP state from that process's own `/proc/<pid>/net/{tcp,tcp6,udp,udp6,unix}`. Same
  privacy rules as the rest of the Monitor: addresses are numbers, nothing is looked up on the
  network, and with Settings → Privacy → Monitor → connections off the remote addresses are hidden.
- **Another user's process:** what anyone can read (status, stat, cmdline) comes from the session;
  the memory breakdown, executable, working folder and open files need root. For an administrator
  they come from the helper's read-only `proc-info <pid> <start>` action (the same JSON, sent as LOG
  lines of at most 900 bytes that `sdk/monitor.js` joins); for anyone else those fields say "Not
  available" or "Only an administrator can see this".
- **Quit…** opens the stop sheet for the same process; **Close** (or Escape) closes it. If the
  process ends, the sheet says so.

The details are built on the Monitor's sampling thread (`mon_detail`, once per second and only
while the sheet is open), never during a frame. Sampling a process's stacks ("Sample process") is
not offered: it needs ptrace and an unwinder, which LordOS doesn't ship.

Tests: `build/procctl-test` (in `make -C server test`): stat parsing with a hostile name, the
protected list, a stale start time refused while the process survives, TERM and KILL on real
children, the session and PID 1 refused, and the Get Info JSON (a pipe and a listening TCP socket
among the open files; no private parts when not the owner; "gone" for another start time).

### Grouped view (0.8.9.6)

**Grouped**, next to Mine | All (and combined with either), shows one row per app with an arrow that opens its
processes (→ and ← or Enter, or the arrow). The choice is kept in `settings.monitor.procGrouped`. The groups
(`apps/monitor/procgroupmodel.js`, pure) are one user's each, and every process is in exactly one:

1. **The kernel's threads** (`prot` `kernel`): one group.
2. **An app's scope**, read by lord-server from `/proc/<pid>/cgroup` (`p.app`): a Linux app's
   `app-lordos-<id>.scope`, an isolated app's `lpk-`, a Flatpak app's `fp-`, a web app's
   `app-lordos-lordos-web-<app>.scope`, a machine's `app-lordos-lordos-vm-<id>.scope`, and (new) one of LordOS's
   components, `lordos-net-<name>.scope` (`lordos:<name>`: the Terminal's programs are one "Terminal" group, Mail's
   connector its own). The scope is root-owned and inherited, so a browser's zygotes, renderers, GPU process and its
   double-forked crash reporter (reparented to PID 1) all stay in the browser's group.
3. **LordOS** itself (the session's lord-server, its helpers, any `lord-*` program): one group per user.
4. Otherwise **the process tree**: the top ancestor below a boundary (PID 1, the kernel, a service manager,
   LordOS, another app's scope, another user), and trees whose top process is the same program are one group
   (several runs of the same program, orphans of the same executable).

A group row shows the app's icon and name, its origin badge, the total % CPU, its memory (each process's
proportional memory where lord-server read it, so a shared page counts once: the same number as Memory → "Using
the most memory"), the total threads, the number of processes and the user. Hovering it shows, after a moment, a
summary taken when it opens: the number of processes, the child using the most CPU and the one using the most memory
(name and PID), and the last minute's statistics with two sparklines. It is information only: it holds no buttons.

The search matches a group's name or any of its processes; a group that matched only through some processes opens
with just those. Every column sorts (click again to reverse), the groups by their totals and the processes inside by
the same column; the order is kept in `settings.monitor.procSort`.

**Quit All** (the selected group row's button, the toolbar's ⓧ, Delete, or the right-click menu's Quit All… and
Force Quit All…) works on a snapshot: the sheet lists the processes the group had when it was chosen, each by PID
and start time. Running it signals, one by one and through the same paths as a single process
(`lord.monitor.signal` for the user's own, the root helper's `proc-signal` for an administrator), only those that
are still the same process: a PID now used by another process is skipped and the sheet says how many; protected
processes are never signalled. It then waits: when all have exited it closes, and after three seconds it offers
Force Quit for the ones still open. No new privilege: `cgroup.kill` is not used, since the scopes are root-owned.
LordOS's and the kernel's groups can't be ended as a group (their members still can, one by one, under the usual
rules). A child row has its own ⓧ, Quit… and Force Quit… in its menu, and Get Info.

### Descriptions (0.8.9.6)

Get Info (grouped and flat views) shows **Description** between the command line and the Memory / Statistics / Files
tabs: what the program is, from what the computer already has, local and cheap, never running a program and never
going to the network. One SDK function gives it to anyone who asks (`sdk/describe.js`, `describeProgram(p)` and
`describeApp(item)`; the order and the language rules are `sdk/describemodel.js`, pure and tested); only Monitor uses
it so far, and the Store's cards, Settings → Apps and the Dock's and launcher's tooltips can show the same text.

The sources, in order (the first one in the person's language wins; with none in it, the first one, in English):

1. **Kernel threads** (`prot: kernel` only, never a program that takes a kernel thread's name) and **LordOS's own
   programs** (every `lord-*` built or shipped), from `sdk/programdesc.json`, in English.
2. **The app**: an isolated LordOS app's manifest `description`; a web app's; a Linux or Flatpak app's `.desktop`
   `Comment` (the `Comment[lang]` when it has one: `lord.apps.linux(lang)` now says so, `commentLocal`).
3. **Well-known programs** of the system (systemd, (sd-pam), dbus, PipeWire, WirePlumber, the portals, polkit, udisks,
   cron, sshd, shells, compilers, browsers…), by the executable's file name and only for a program in a system folder,
   from `sdk/programdesc.json`, in English.
4. **The manual page's one line** (what `whatis` shows), read by lord-server without running anything
   (`server/src/monitor/describe.c`): `/usr/share/man/<lang>/man{1,8,6}/<name>.<n>[.gz]` first (Debian's translated
   pages: `es`, `pt_BR`, `zh_CN`…), then `/usr/share/man`; root's files only, at most 2 MB (8 MB decompressed), the
   first section's text after " - ", `man` and `mdoc` pages, one `.so` followed.
5. **The service's `Description=`** for a process in a systemd unit (its cgroup), from the system's and the user's
   unit folders.
6. **The package's description** from dpkg's database (`/var/lib/dpkg/status`), in the person's language when apt
   already has Debian's translation (`/var/lib/apt/lists/*_i18n_Translation-<code>`, the entry whose `Description-md5`
   is the MD5 of the installed English description, so a translation of another version is never shown). When the main
   text is another source's, the package's line is shown under it ("From the package coreutils: …").

lord-server reads 4–6 in a worker thread and caches them (512 answers; a package's again when dpkg's database
changes): `lord.monitor.describe(kind, arg, lang)` answers at once from the cache or `null` while it reads, and the
sheet asks again a moment later. A text that exists only in English says so and, while Sentinela is on, offers
**Translate with Alma** (the local model, kept per language in `~/.cache/lordos/descriptions/<lang>.json`; see
docs/SENTINELA.md). Nothing known: **Unknown**, and **Investigate with Alma** for the person's own processes with
Sentinela on and a local model installed, or a short note how to turn it on (docs/SENTINELA.md, "Investigate").

Every LordOS app and program must have an English description: `tools/desc-check.mjs` (run by `tools/i18n-check.mjs`)
fails when an `apps/<id>/manifest.json` has none or a `lord-*` the Makefiles build or `tools/iso/mkdeb.sh` ships has no
entry. Coverage measured on the development machine (Debian 13, Spanish interface, 647 processes, `tests/describe_coverage.mjs`
with `build/describe-cli`): 616 described (95 %): 316 kernel threads, 211 by their manual page, 50 well-known programs, 17
by their package, 16 of LordOS's, 6 by their service; 176 of them in Spanish for free (translated manual pages and
Debian's translations), the rest in English with "Translate with Alma"; the 31 unknown were programs of no package in
the home folder or a build folder, and other users' processes whose program can't be read. Tests: `build/describe-test` (MD5, a package and its translation, the
language codes, `man` and `mdoc` summaries, a translated page first, a page not root's refused, a unit and a template),
`tests/describe_model_test.mjs` (the order, the language and the fallback, Alma's kept translations, pending, unknown),
`tests/monitor_describe_scene.mjs`.

### A long group opens without a freeze (0.8.9.6)

Opening the Terminal's group with about 240 programs froze the desktop for a second, and again on every redraw while
it stayed open: the table drew every row of the group at once (about 12 800 nodes, each row with its icon, badge,
chain and cells), and the process list redraws the tab once a second. Measured in a headless lord-server over a
made-up Terminal of 240 programs (`tests/monitor_freeze_headless.sh`, the main thread's longest run from
`lord.stats(1)`, on a development machine with a load average of about 20): opening went from 1547 ms to about 20 ms,
a redraw with the group open from 1110 ms to about 17 ms, closing from 185 ms to about 16 ms (the numbers vary with
the machine's load; all of it was JavaScript, layout and paint stayed under 60 ms in total).

- **Only the rows in sight are drawn** (`sdk/lists.jsx` `Table`, `sight`): the tab's ScrollView tells its offset
  (`procSight`, in steps of 104 px), the table draws the rows in sight and six more on each side, and empty space of
  the others' height around them. The keys still move through every row: one not drawn is scrolled into sight by its
  place (`onRevealRow`).
- **A few new rows per pass** (`ROW_BUDGET`, 4): rows not drawn before are drawn four at a time, those in sight
  first, the others waiting a moment as empty rows, so a pass stays within about a frame and the pointer's input is
  handled between passes.
- **A redraw keeps unchanged rows** (`rowSig`): each row's text (name, values, badge, chain, statistics) is one
  string; a row whose string, selection and stripe are the same isn't drawn again.
- A process's letter icon is one component per name (a new one on every redraw drew every icon again), and the
  language's description (`meta.json`) is looked up once even when a language has none.

The order is the same as before (the held order and the sort don't change). `tests/monitor_freeze_scene.mjs` (in
`make test`) opens a group of 300 programs: the first pass draws at most four rows within 16 ms, then only the rows
in sight and the margin, a redraw makes few nodes, and scrolling to the end draws the last rows.

### A steady list (0.8.9.6)

While the pointer is over the table, a menu or a sheet is open, and for two seconds after the pointer leaves, the
order is held (`holdOrder`, `holdGroups`): the values change in place, a new process goes at the end of its group (a
new group at the end), and one that exited stays greyed, marked "ended", until the order is released. A small
"Order paused" note shows meanwhile. Choosing another sort, filter or search applies at once. The selection is the
process (PID and start time) or the group, never a row number, so it stays on the same process as rows move.

### Who started it (0.8.9.6)

A process's chain of ancestors (`chainOf`): its parents from the same process list, up to the session's lord-server
(named after the component the chain runs in: "Terminal › bash › claude › sh › sleep"), PID 1, a service manager or
lord-sessiond. Each link is known by PID and start time, and a cached chain is made again when one of its processes
changes. A child row shows it dimmed after its name (each link selects that process); Get Info → Statistics shows it
in full as "Started by", with the apps' icons, each link opening that process.

### Origin badges (0.8.9.6)

Each process and group carries a badge that stands on a fact LordOS can check, never on a name, with a tooltip
saying why:

| Badge | When |
|---|---|
| Blue verified seal: LordOS | the executable belongs to the `lordos` package (or a `lordos-*` one) |
| Pink verified seal: LordOS app | an isolated `.lpk` app, with its signer (`lord.sign.status`): its scope `app-lordos-lpk-<id>` right inside the session's root-owned subtree (`/system.slice/lordos.service/lordos-session-<uid>/`, made only by lord-sessiond for lord-server; `mon_scope_parse`), and its executable the `lordos` package's `lord-server` (`lord-server --app <id>`) or a file of its own package folder `/usr/lib/lordos-apps/<id>/` (its companion). A scope of that name under `user@` is just a name any program of the person can pick (security finding F10): such a process is badged by its executable |
| Flatpak | a Flatpak app's scope, with its app id |
| Package (the repository's name, such as "Debian" or a vendor's) | another installed package owns the executable; the repository is the package index's label (`lord.pkg.info`); "installed from a file" when no index lists it |
| Web app | a web app's scope, with its site |
| Machine | a machine's QEMU and passt, with the machine's name |
| Unpackaged | no installed package owns the executable (the home folder, an unpackaged `/opt`, an AppImage) |
| Restart | the executable was replaced on disk while it runs (`(deleted)`): an update that needs a restart |

The seals are our own drawing (`apps/monitor/seal.js`: eight rounded scallops and a check mark, as pixels). The
owner comes from `lord.monitor.exeOwners(paths)` (`server/src/monitor/exeown.c`): dpkg's own file lists
(`/var/lib/dpkg/info/*.list`, world-readable), read by a worker thread once for all the queued paths and cached
(1024 paths); a lookup never blocks the screen, and an answer not in yet just shows no badge. The cache is looked
at again when dpkg changes a list. Another user's process whose executable can't be read has no badge. Not shown
yet: whether a Flatpak app is verified on Flathub (the Store's catalog isn't in the session).

**Filters**: chips for System, LordOS apps, Flatpak, Debian, Web apps, Machines and Unpackaged (none chosen: all;
grouped, a group's badge counts) and a **Program** picker that shows one group's processes; they combine with Mine
| All, Grouped and the search, and are kept in `settings.monitor.procFilter`.

### Rolling statistics (0.8.9.6)

`apps/monitor/procstatsmodel.js` keeps, for every process (PID and start time: a restart with the same PID starts
over) and every group, the average and the peak of its CPU and memory over the last 1, 5 and 15 minutes and the
95th percentile of its CPU over the last minute, from the process list lord-server builds once a second while
Monitor shows Processes or Memory. A sample is O(1) per series: a ring of the last 60 samples with running sums,
and a ring of 15 one-minute buckets with their sums and maximums; a series not fed for 15 minutes is dropped. The
**Statistics** picker (Off, 1, 5 or 15 min, kept in `settings.monitor.procStats`) adds four sortable columns (CPU
average and peak, memory average and peak over that window); a group's hover summary and Get Info → Statistics show
the numbers and the last minute as sparklines.

Tests: `tests/monitor_procgroup_test.mjs` (grouping with a browser's helpers, a Flatpak scope, a web app, orphans,
another user; search, sort, the held order, the summary, Quit All's snapshot and a reused PID, the chain, the
badges with made-up owners, the filters, the seal, the rolling statistics) and `tests/monitor_grouped_scene.mjs`
(the tab over a made-up list: Grouped, the summary, Quit All skipping a reused PID, a child's Quit, the held order,
the statistics' columns), in `make -C server test`; `build/procctl-test` covers `exeown.c` and the component
scopes. Screenshots: `tests/monitor_headless.sh OUT_DIR default es` (a made-up list; nothing is signalled).

## Voltage (0.8.7)

The first card draws the machine's board, a small single-board computer on the Pi and a motherboard elsewhere, with the way from the power input to the processor in the color of the power state: green, amber or red. It is our own drawing, with no maker's marks, and it doesn't move.

One view with several sources (`apps/monitor/voltmodel.js` turns them into one list). It shows only what the machine
really reports: nothing is estimated except the board power, which says so. The tab itself exists only if there is
something to show (each sample's `volt`, decided by `volt_read` when the Monitor's thread starts); in a virtual machine it
is not there.

| Source | Where | Privilege |
|---|---|---|
| Raspberry Pi 5, 500, CM5 power chip | `rpi-pmic` admin action: fixed `/usr/bin/vcgencmd pmic_read_adc` | root (`/dev/vcio` is 0600), through the helper |
| The board's under-voltage alarm | hwmon `rpi_volt` `in0_lcrit_alarm`, or `get_throttled` on older kernels (`hw/rpifw.c`) | none |
| Motherboard and other chips | `/sys/class/hwmon/*/in*_input` with `in*_label` | none |
| Batteries, adapters | `/sys/class/power_supply/*/voltage_now` (`voltage_min_design`) | none |

**`rpi-pmic`** (`hw/hw_admin.c`, anyone, no arguments, read-only, BCM2712 only) runs the fixed program with one fixed
word and parses its text strictly (`hw_pmic_parse`): every line must be exactly `NAME_V volt(N)=D.DDDV` or `NAME_A
current(N)=D.DDDA`, the input rail must be there, and anything malformed, repeated, cut or over 30 V or 30 A fails the
whole reading. Rail names come from a closed list in C; a well-formed line of an unknown rail is left out. It answers
`uv <count|-1> <last_s|-1> <RAIL>=<uV>,<uA|-1> ...`: numbers and those names, never the program's text.
`apps/monitor/voltmodel.js` (`parsePmic`) checks that line again.

**States.** Under-voltage is only ever the board's own alarm; LordOS doesn't decide it from a number:

| State | When |
|---|---|
| Under-voltage now | the alarm is on (`rpi_volt`'s window is the last 2 s) |
| Low | the 5 V input reads under **4.8 V** (`LOW_5V`) and the alarm is off. This is LordOS's own line, a warning that the supply or the cable is weak; it isn't a limit of the board |
| Happened since boot | an alarm earlier and none now |
| Normal | the alarm is off and the input is at 4.8 V or more |

"Since boot" needed a source of its own. `rpi_volt` asks the firmware every 2 s and clears its "has occurred" bits, so on
the LordOS kernel those bits never mean "since boot" (`hw/rpifw.h`). The kernel does log each alarm, as `<driver> <device>:
Undervoltage detected!`, so `rpi-pmic` also counts those lines in `/dev/kmsg` (`hw_uv_log`: kernel facility only, only that
exact shape) and answers the count and the last time. That log is a ring: very old messages can be gone, and the view says
so. Without `rpi_volt`, `get_throttled`'s own bit is used. An alarm seen while the view is open also counts.

**Board power** is the sum of volts × amps of the rails with both readings. It leaves out USB devices, the fan and the
regulators' losses, so the real draw is higher, and the view says it is an estimate of the listed rails.

**hwmon.** The chip's name and `inN` are shown as the kernel gives them, labels when it has them. Many motherboards have no
labels without a per-board configuration, and those inputs are the value at the chip's pin, before the board's resistor
dividers: they are shown as raw, never scaled, and get no trace. A raw 0 is an empty pin and is left out. The Raspberry Pi
5's `rp1_adc` inputs appear the same way. A hwmon that only mirrors a `power_supply` device is left to the battery list. A
processor with no sensor driver has no `in*_input` at all, so nothing is shown for it. A value that isn't a strict integer
in range is left out (`volt_parse_int`), not guessed.

**Reading.** `monitor/voltage.c` runs on the Monitor's thread, because a slow embedded controller must not hold a frame. It
reads only after `lord.monitor.wantVoltage(true)`, at most every 1.9 s; `apps/monitor/Voltage.jsx` asks only while the view
is mounted and its window isn't minimized, and calls `rpi-pmic` once per cycle. The trace starts over when the view opens.
With the tab elsewhere or the window minimized nothing is read. `lord.monitor.voltage()` takes no arguments.

**Tested.** `vcgencmd`'s real text from a Raspberry Pi 5 (`tests/settings_hw_test.c`, with 30 damaged variants; the board's
driver module holds the exact "Undervoltage detected!" text) and the sysfs layout of the same board. On fake trees: a desktop,
a laptop, hostile values (`build/voltage-test`), and the model (`tests/voltage_model_test.mjs`). The whole view ran in an
isolated session on VM 116 with that board's values as a fixture: the four states, the desktop and laptop lists, and
6 reads in 12 s on screen against 0 with another tab or the window minimized; on the same VM with its real sysfs, a virtual
machine, there is no tab. Not yet tested: installed on the real Raspberry Pi, a real under-voltage event, a real motherboard
sensor chip, a real battery or adapter.

## GPU (0.8.8.6)

One tab per machine, one view per graphics card (a picker when there are several). Everything comes from files the
session user may read; nothing runs as root, nothing is executed, no library is loaded and no new one is linked.
`monitor/gpustat.c` reads on the Monitor's thread, once per second (`tick % 4 == 3`), only after
`lord.monitor.wantGpu(true)`; `apps/monitor/Gpu.jsx` asks while the GPU tab or the Overview is mounted and the window
isn't minimized (other tabs: nothing is read). `apps/monitor/gpumodel.js` turns the raw counters into rates (tested by
`server/tests/gpu_model_test.mjs`). A whole reading took 4–8 ms on the RX 580 machine with a browser running.

**The drawing** (`GpuArt`, `sdk/cooling.jsx`, with Cooling's fan): a graphics card (shroud, two fans, board, PCIe
fingers, power connector, bracket with outputs) for a discrete card, or a processor package with its graphics block
for integrated, Raspberry Pi and virtual GPUs. The fans turn with the real fan (20 frames per second, only while the
fan turns, the window is visible and Reduce motion is off) and stand still at 0 RPM (AMD's silent mode); the heat line
and the load light take the temperature's color.

| What | Where | Drivers |
|---|---|---|
| Name | `device/vendor`, `device/device` → `pci.ids` (`sysreport/ids.c`); no PCI name: by driver | all PCI |
| Load | `device/gpu_busy_percent`; else the busiest engine summed over the user's apps' clients (marked "from your apps"); else "not reported" | amdgpu; others estimated |
| Graphics memory | `device/mem_info_{vram,vis_vram,gtt}_{used,total}` | amdgpu; integrated: "shares the computer's memory" |
| Temperatures, fan, power | the card's hwmon: `temp*_input` + labels (edge, junction, mem), `fan1_input`, `fan1_max`, `pwm1`/`pwm1_max`, `power1_average` or `power1_input`, `power1_cap`, `energy1_input` (power from its deltas) | amdgpu, i915/xe (power, some temps), nouveau |
| Clocks | hwmon `freq1_input`/`freq2_input` (sclk, mclk), `pp_dpm_sclk`/`pp_dpm_mclk` (current level and top); `gt_act_freq_mhz`/`gt_cur_freq_mhz`/`gt_max_freq_mhz`; xe `tile0/gt0/freq0/{act,max}_freq` | amdgpu; i915; xe |
| Apps | `/proc/<pid>/fd` → `/dev/dri/*`, then `/proc/<pid>/fdinfo/<fd>`: `drm-driver`, `drm-pdev`, `drm-client-id`, `drm-engine-*` (ns), `drm-engine-capacity-*`, `drm-cycles-*`/`drm-total-cycles-*` (xe), `drm-memory-*`, `drm-total-*`, `drm-resident-*`, `drm-shared-*` | every driver with DRM usage stats (amdgpu, i915, xe, v3d, msm, panfrost, nouveau on recent kernels) |
| APIs in use | `/proc/<pid>/maps` of those processes: `libvulkan*`, `libGLX*`/`libEGL*`/`libGLESv2*`, `*_dri.so`, `libgallium-*`, `libOpenCL*`, `libcuda*`, `libva*`/`*_drv_video.so`, `libvdpau*`, `libnvcuvid`, `libnvidia-encode`, `libamdhip64`, `libggml-*` (at most 1 MB read, kept 10 s per process) | all |
| APIs installed | Vulkan ICDs in `/usr/share/vulkan/icd.d` and `/etc/vulkan/icd.d` (`library_path`, `api_version`, read with `sec/json.c`), Mesa's `dri/*_dri.so` and `libgallium-<version>.so`, VA-API `dri/*_drv_video.so`, `vdpau/`, OpenCL `/etc/OpenCL/vendors/*.icd`, the loaders by name, `/dev/kfd` and `libamdhip64` (ROCm), `/proc/driver/nvidia/version` and `libcuda`/`libnvcuvid`/`libnvidia-encode` (NVIDIA); read once a minute | all |
| AI | `/proc/<pid>/stat` of `lord-tts`, `lord-ocr`, `lord-say`; lord-say's note `~/.cache/lordos/say/<pid>` | — |
| Machines | `/proc/<pid>/stat` of the user's `qemu-system-*` (CPU from tick deltas, resident memory) | — |

**Apps.** Only the user's own processes are read (another user's fds are the kernel's to refuse; we don't try).
A client duplicated across fds or handed to another process is counted once (the pair `drm-pdev` + `drm-client-id`,
under the lowest pid). An engine's share is Δns ÷ (Δt × capacity), or Δcycles ÷ Δtotal-cycles on xe, capped at 100 %;
the first second shows memory but no share. Processes become apps exactly as in Processes and Network (`annotate()`
in `js_monitor.c`: the cgroup scope, then the `.desktop` program; lord-server itself is "LordOS"). Each app shows its
busiest engine, the categories (3D, compute, video, encode, copy), its graphics memory (VRAM; on a GPU that shares the
computer's memory, the system memory it holds) and its APIs, e.g. a browser "OpenGL (radeonsi), Video decoding",
lord-server "OpenGL ES (radeonsi)", a game "Vulkan (RADV)".

**APIs installed.** Each line is *available* only with the files that prove it (the card's driver's ICD and the
loader, the Mesa driver for the card, …); *not installed* when this card has a driver for it that isn't there;
*not supported* only where it can't be (CUDA/NVENC on anything but NVIDIA's driver, Vulkan on `radeon`, `vc4`,
`simpledrm`); *not available* when nothing was found and there is no known driver. WebGPU is shown as "in browsers,
through Vulkan". ROCm with `/dev/kfd` but no runtime says so. NVIDIA's paths are tested with fixtures only.

**AI.** A small table of LordOS's AI helpers (`AI_ENGINES` in the model, `ai_name` in C): the voice (`lord-tts`,
started by `lord-say`) and text in pictures (`lord-ocr`, Tesseract, always on the processor). lord-tts runs sandboxed and
not dumpable, so its `/proc/<pid>/fd`, `fdinfo` and `maps` belong to root and its graphics memory is shown as hidden
("it runs isolated"): its sandbox is untouched. What it runs on comes from lord-say, which is not sandboxed: once the first
sentence is made it writes `~/.cache/lordos/say/<pid>` (0600 folder, not lord-tts's folder) with `lord-say 1
<vulkan|cpu> <hd|standard> <language> <speak|save>`, removes it when it ends (also on SIGTERM), and removes notes of dead
lord-say processes; `gpustat.c` reads it only for a running `lord-say` with that pid, as a regular file owned by the user,
and parses it strictly (`gpu_say_parse`). So the card says "Graphics card · Vulkan (ggml)" or "Processor", Standard or HD,
the language, and Speaking, Paused (SIGSTOP), or Saving to a file. With nothing running, it says "No AI engine is using
the GPU right now" and summarizes the installed voice models and the quality and backend settings (`scanVoices`,
`voiceConf`).

**The fan by hand** (amdgpu only): see `FANS.md`, "GPU fans". The card shows a switch (Automatic) and a slider
(30–100 %) to administrators when lord-fand reports a controllable fan for this card's PCI slot; everyone else sees
whether it is automatic or set by hand.

**What each driver gives** (others: whatever of the above they expose; a missing file is left out, never guessed):

| Driver | Load | Memory | Sensors | Apps |
|---|---|---|---|---|
| amdgpu (RX 580 tested) | `gpu_busy_percent` | VRAM, GTT | edge (+ junction, mem on newer cards), fan, power, sclk/mclk | ns per engine, VRAM/GTT |
| i915 | from apps | shared (per app: system memory) | power from energy (where exposed), frequency | ns per engine with capacity |
| xe | from apps | VRAM on discrete | temperatures, power, frequency | cycles per engine class |
| v3d (Raspberry Pi) | from apps | shared | none here | ns per engine |
| virtio_gpu, vmwgfx | not reported | — | — | per app only where the driver has stats |
| simpledrm (VM without GPU) | — | — | — | the tab says drawing is done by the processor |

**Reals read on the RX 580 machine (Polaris, amdgpu, kernel 6.12):** busy 0–1 %, VRAM 344 MiB of 8 GiB, GTT 36 MiB of
62.8 GiB, edge 47 °C, fan 753–756 RPM (fan1_max 3700; `pwm1` reads 0 in automatic on this card while the fan turns, so
the model uses RPM ÷ fan1_max: 20 %), 19–22 W of a 145 W cap, sclk 1315–1329 MHz (DPM top 1340), mclk 300 MHz (top
2000); a browser's GPU process: client 217, 172 MiB VRAM, engines gfx, compute, dec; libraries libEGL_mesa,
libgallium-25.0.7, libva. Mesa 25.0.7, Vulkan RADV 1.4.305, no OpenCL platform installed, `/dev/kfd` present without
ROCm.

**Tested.** `build/gpustat-test` (fdinfo of amdgpu, i915, xe, v3d and hostile lines; pp_dpm; lord-say's note; maps
lines; a fake machine with an RX 580-like card, a client shared by two fds, an AI helper, a VM and the installed APIs
including NVIDIA's), `tests/gpu_model_test.mjs` (69 checks), and in a headless session of this branch on the RX 580
machine: the tab and the Overview open with no errors, and `lord.monitor.gpu()` answers only while one of them is
on screen. Not yet seen: a screenshot (the headless session's `remote.sock` takes only root), Intel, NVIDIA, a
Raspberry Pi, a VM with virtio-gpu, lord-tts actually running on the GPU.

### The 0.8.9.6 layout (approved by the maintainer on 2026-11-24)

The tab was redrawn after the mockup the maintainer approved (`/var/tmp/lordos-gpu-mock/`, the single-GPU "One" view
is the reference). `apps/monitor/GpuView.jsx` draws it; `Gpu.jsx` keeps the sampler (`useGpu`), the fan by hand and the
APIs card (both behind "Fan and APIs" under the card's name) and the Overview's lines.

- **GPU chips**: one per card (vendor dot, short name, a three-minute load sparkline, load, temperature, VRAM). A click
  picks the card. With two or more cards a **One / Side by side** switch shows the first two cards in two columns
  (compact header, engines chart with the categories in its title, memory bar, a process table of App, Type, GPU, VRAM
  and API).
- **Header**: the vendor's color, the name, `driver · Mesa <version> (or NVIDIA's driver) · PCI slot · VRAM`, and tiles:
  Load, Temperature (sensor and `temp*_crit` when the driver gives it), Power (of the cap; `power1_max` when there is no
  `power1_cap`), Fan (RPM and %) or, with no fan, **Idle (RC6)** (i915 `power/rc6_residency_ms`, xe's render GT
  `gtidle/idle_residency_ms`: the share of the last second the GPU slept), Core clock (of the DPM top, or i915's
  `gt_RP0_freq_mhz`), Memory clock, **PCIe link** (`current_link_speed`/`width` as "Gen3 ×16", "of Gen4 ×16" when the
  link runs below `max_link_*`). An integrated GPU's "Unknown" link is left out. `pcie_bw` is never read (it stalls
  the card for a second) and debugfs is never read.
- **Utilization by engine**: 3D, Compute, Video decode, Video encode, Copy (`engineCategory`), each summed over the
  user's processes' clients this second, with a 180-sample chart (one per second, three minutes).
- **Graphics memory**: VRAM used of total and GTT; a bar split by the type of process holding it (compute, graphics,
  video; what no process of the user accounts for is counted as graphics) and free; amdgpu's `mem_busy_percent` as
  "Memory controller busy"; a VRAM history chart. An integrated GPU shows the system memory its processes hold.
- **Processes using the GPU**: App / process, PID, Type (Compute when its compute engines lead, or it maps CUDA, HIP
  or OpenCL with no OpenGL; Video when decode/encode lead; else Graphics), GPU % with a bar split by engine, 3D, Comp,
  Dec, Enc, Copy, VRAM, GTT and API. **Hidden** rows: another user's process that holds `/dev/kfd` (its pid is a folder
  name in `/sys/class/kfd/kfd/proc`, world-readable): pid and name only, "its use is counted in the card total, not per
  process". Shown on amdgpu cards only.
- **AI on this computer**: one row per engine: the model runners (`llama-server`, `llama-cli`, `ollama`, `whisper-*`)
  with the model's base name from their own `-m`/`--model` argument ("(from argv -m)"); Sentinela's engine, recognized
  by the pid `lord.sentinela.state()` gives (with its model; "CPU only by design"); LordOS Voice (lord-say's note);
  LordOS Studio; and any of the user's processes that map a model runtime (`libcuda`, `libamdhip64`, `libggml*`,
  `libllama`, `libcudart`, `libonnxruntime`, `libtorch_cuda`) and use the GPU. "On this GPU" rows show the compute
  share and VRAM; CPU rows show CPU (from `/proc/<pid>/stat` ticks) and RAM. A name or a model only ever labels a row:
  a process of the same user can call itself anything and map any library, so nothing is trusted or granted because
  of it, and the model is the base name only, `[A-Za-z0-9._+-]`, never a path and never cut.
- **Size**: from a window of 1100×600 (the default is 1180×700) everything fits without scrolling; the table and the AI
  list show the rows their boxes have room for (measured after each draw), with "+N more". Smaller windows scroll as
  before. Light and dark follow the mockup's colors; right-to-left mirrors the layout (charts stay left to right).

**Cost.** `gpu_json` used to walk all of `/proc` every second (15 ms with about 600 processes). Now the walk (every
process's `stat`, the user's processes' fd folders) runs every 5 s (`GPU_RESCAN_MS`): it keeps the processes holding a
`/dev/dri`, `/dev/kfd` or `/dev/nvidia*` fd with those fd numbers, the AI engines and machines. Each second only those
fds' `fdinfo` and those processes' `stat` are read again: about 0.45 ms on the RX 580 PC with 8 GPU processes, plus
about 0.4 ms for the two cards' sysfs. A kept process whose start time changed (pid reused) is dropped at once; a new
process shows within 5 s. The reading is on the Monitor's thread, never during a draw.

**New per card and per process (gpustat.c):** PCIe link, `mem_busy_percent`, `temp*_crit`, `power1_max`, i915
`gt_RP0_freq_mhz` and `power/rc6_residency_ms`, xe `tile<T>/gt<G>/freq0/{act,cur,max,rp0}_freq` and
`gtidle/{name,idle_residency_ms}` per GT, NVIDIA's `/proc/driver/nvidia/gpus/<slot>/information` (Model and Video BIOS
only); ROCm's KFD per process (`/sys/class/kfd/kfd/proc/<pid>/vram_<gpu>`, `sdma_<gpu>`, `stats_<gpu>/cu_occupancy`, the
gpu id mapped to its PCI slot through `topology/nodes/*/gpu_id` and `properties`' `domain` and `location_id`) for the
user's own processes; which `/dev/nvidia<N>` minors a process of the user holds. `build/gpustat-test` covers each with
fake trees and malformed files (link speeds, topology, information, argv), the cache, pid reuse and another user.

**NVIDIA (lord-nvgpu).** The proprietary driver has no DRM fdinfo or sysfs sensors; its numbers come from the
sandboxed `lord-nvgpu` (below, "NVIDIA"), which `mon.c` splices into the sample as `"nv"`. `gpumodel.js` merges each
entry into the card with the same PCI slot (only where sysfs has nothing) and its processes into the rows by pid,
checking every number's range again (`mergeNv`, `nvEngines`, `nvSlot`; `gpu_model_test.mjs` with canned and hostile
values). Without the helper there is no `"nv"` and nothing changes. No report yet shows it giving numbers on NVIDIA hardware (#273 and #688 got none).

**Screenshots** with made-up data: `server/tests/gpu_headless.sh OUT [theme] [language] [WxH] [dark|light]` (the scene
in `tests/gpu_scene/`).
### NVIDIA (0.8.9.6)

NVIDIA's proprietary driver has no fdinfo usage stats, no hwmon and no `gpu_busy_percent`, so the cards above show
almost nothing for it. Its numbers come from NVIDIA's NVML, through a sandboxed helper (approved by the maintainer
on 2026-11-24; AGENTS.md, `lord-nvgpu`). `lord-server` never links or loads NVML and never runs `nvidia-smi`.

- **When.** `monitor/nvgpu.c` starts `lord-nvgpu` (installed next to `lord-server`) only while
  `lord.monitor.wantGpu(true)` is in force (the GPU tab or the Overview on screen) and a PCI device of vendor `0x10de`
  is bound to the `nvidia` driver (checked at most every 30 s). At most one helper; it is killed when the view goes
  away (`wantGpu(false)`), when the Monitor's thread goes idle, and when lord-server dies (`PR_SET_PDEATHSIG`).
  A helper that exits, says it can't read the cards, sends something malformed or doesn't answer within 5 s (15 s for
  the first sample, while NVML initializes) is killed and started again after 2, 4, 8 … 60 s; opening the view again
  tries at once.
- **The helper** (`monitor/nvgpu_main.c`): no arguments, an empty environment, fd 3 a `SOCK_SEQPACKET` socketpair,
  fds 0–2 `/dev/null`, every other fd closed, `no_new_privs`. It `dlopen`s only `libnvidia-ml.so.1` from
  `/usr/lib/x86_64-linux-gnu`, `/usr/lib/aarch64-linux-gnu`, `/usr/lib64`, `/usr/lib` or Debian's own
  `/usr/lib/<arch>-linux-gnu/nvidia/current` (where the libnvidia-ml1 package puts it; GitHub #273), after checking that the
  folder and each parent, and the real file behind the symlink (in one of those folders), belong to root and aren't
  writable by group or others; `RTLD_NOW | RTLD_LOCAL`. Then `nvmlInit_v2`, the device handles and one warm-up sample,
  and only then `sandbox_apply_helper` (scope `lordos-nvgpu`, 256 MB): no network or new sockets, no exec, threads
  only, Landlock read-only on `/proc/driver/nvidia`, `/sys/bus/pci/devices`, `/sys/devices` and the library folders,
  read/write/ioctl only on `/dev/nvidiactl` and `/dev/nvidia<N>`, and `ioctl` only of NVIDIA's type `'F'` (0x46,
  `NV_IOCTL_MAGIC` in the open kernel modules' `nv-ioctl-numbers.h`; `SANDBOX_IOCTL_NVIDIA`). The sandbox goes on
  after init because NVML's init opens the device nodes by path, may read driver files that can't be listed without
  the hardware and asks `nvidia-persistenced`; no input reaches the helper before it (no arguments, no environment).
- **The wire** (`monitor/nvproto.h`): lord-server sends one byte per sample, at most once a second; the helper
  answers with one message of fixed-size records: a header (CUDA version as a number, the driver version as at most
  31 digits and dots), one record per GPU (PCI address as numbers, utilization of SM, memory, encoder and decoder,
  temperature, fan, power and its limit in mW, core and memory clocks, VRAM used and total, compute mode as a number,
  ECC on/off) and one per process (GPU index, pid, memory, SM/encoder/decoder share from NVML's latest sample).
  Numbers only. The header (`"NVG2"` since 0.8.9.6.1) also carries why there are no GPUs and what the sandbox refused
  (below).
- **Why there is no data (0.8.9.6.1).** The helper answers even when it can't read the cards, with a fixed code in the
  header and one number, never NVML's or the driver's text: `noDriver` (no `0x10de` device bound to `nvidia`),
  `libMissing` (`libnvidia-ml.so.1` not in the fixed folders, or not root's), `dlopen`, `symbol` (which of
  `nvmlInit_v2`, `nvmlDeviceGetCount_v2`, `nvmlDeviceGetHandleByIndex_v2` is missing), `init` and `count` (the
  `nvmlReturn_t`: 9 driver not loaded, 18 driver/library version mismatch, …), `noDevice`. lord-server adds what only it
  sees: `sandbox` (the helper exited 70: seccomp couldn't be applied), `killed` (it died of `SIGSYS`), `crash` (another
  signal), `exit` (its exit code), `timeout`, `badMessage`, `noHelper` (`lord-nvgpu` missing or not root's), `spawn`.
  The helper's exit status is read when its socket closes (`waitpid` without blocking, again on later ticks).
- **What the sandbox refused (0.8.9.6.1).** For this helper only, `sandbox_apply_helper`'s `trap_denied` makes the
  filter's two EPERM answers (a syscall off the lists, an ioctl of a type other than `'F'`) `SECCOMP_RET_TRAP`
  instead. The helper's `SIGSYS` handler (`on_sigsys`, installed before the filter, SIGSYS unblocked) makes no
  syscall and takes no lock: it adds the syscall number (and an ioctl's request, from the saved registers) to small
  static arrays with atomics, puts `-EPERM` in the return register and returns, so NVML sees exactly the EPERM it got
  before. The kernel never runs a refused call either way; TRAP allows nothing ERRNO didn't. Every header carries the
  count and the first 8 distinct syscall numbers and ioctl requests. If a thread had SIGSYS blocked, the kernel would
  kill the helper with SIGSYS instead, and lord-server reports `killed`. Nothing else about the filter changed: no
  syscall, ioctl type, path or device was added.
- **The checks** (`nvgpu_parse`): exact size for the counts, at most 64 GPUs and 256 processes; percentages 0–100,
  temperature −50…150 °C, clocks ≤ 100 000 MHz, power ≤ 10 kW, sizes ≤ 1 PiB, compute mode 0–3, ECC 0/1, the PCI
  address in range, the driver string NUL-terminated digits and dots; anything else becomes `null`. A process is kept
  only if its GPU index exists, its pid is 1…4 194 304 and `/proc/<pid>` belongs to the session user, checked when
  the sample arrives (at most 256 `stat`s per sample). Nothing is ever read from the helper on the JS thread:
  `nvgpu_poll()` runs on the Monitor's thread with non-blocking `recv`/`send`, and `nvgpu_json()` copies the latest
  checked sample.
- **What JS gets.** `lord.monitor.gpu()` gains `nv: [{ bus, util: { sm, mem, enc, dec }, temp, fan, power,
  powerLimit, clk: { core, mem }, vram: { used, total }, cuda, driver, computeMode, ecc, procs: [{ pid, mem, sm, enc,
  dec }] }]` (power in watts, clocks in MHz, memory in bytes, temperature in °C, the rest percent; `null` when not
  reported; `computeMode` one of `default`, `exclusiveThread`, `prohibited`, `exclusiveProcess`). Without an NVIDIA
  card, a helper or a sample, `nv` is absent. With a PCI display device of vendor `0x10de` it also gains
  `nvDiag: { state, detail, denied, syscalls, ioctls, driverVersion, pci: [{ slot, id, class, driver, name }] }`
  (`nvgpu_diag_json`): one of the fixed state names above (or `ok`, `starting`), its number or `null`, the refusals,
  `/sys/module/nvidia/version` (digits and dots, or `null`) and the cards from sysfs (`10de:<device>`, the class, the
  bound driver, the name from `pci.ids`), rescanned at most every 30 s. Only numbers and fixed names. A card bound to
  another driver (`nouveau`, `vfio-pci`) or to none shows `noDriver`.
- **Cards on nouveau (0.8.10.3, GitHub #457).** When every NVIDIA card in `nvDiag.pci` is bound to `nouveau`, the free
  driver, nothing failed: NVIDIA's monitoring library only works with NVIDIA's own driver. `nvFailure` returns `null`
  (`nvAllFree`), so no "Couldn't read NVIDIA data" card or report, and the card's line under its name says
  "nouveau (free driver)" (`monitor.gpu.freeDriver`) with Mesa's version; its readings come from DRM and hwmon like
  any other card's. A card on another driver (`vfio-pci`, lent to a machine) or on none still gets the card, naming
  that driver first.
- **"Driver not loaded" with the driver loaded (GitHub #688).** An RTX 3060 on Debian's 550.163.01 reported `init` with
  9 (`NVML_ERROR_DRIVER_NOT_LOADED`) while sysfs showed the module loaded and driving the card, and Monitor said
  "NVIDIA's driver isn't loaded". Now, when `nvDiag` has a `driverVersion` and a card bound to `nvidia`, it says that the
  driver is loaded but its monitoring couldn't reach it (`monitor.gpu.nv.r.unreachable`), and the report asks for
  `ls -l /dev/nvidia*`. Nothing was changed in the helper, so the numbers still don't come.
  - **Measured** (2026-12-28, Debian's `libnvidia-ml.so.550.163.01` in a container with a made-up `/proc/driver/nvidia`, no
    NVIDIA card): without `/dev/nvidiactl`, `nvmlInit_v2` tries `mknod`, runs `/usr/bin/nvidia-modprobe -c=255`, tries
    to open the node and returns 9; with a node it may not open it returns 4, and with one that isn't the driver's, 17.
  - **Debian 13's packages** (550.163.01: `nvidia-driver` and every NVIDIA and GLX package it depends on or recommends, their
    files and scripts read): none has a udev rule or a boot step that makes `/dev/nvidia*`, but `nvidia-persistenced`'s
    service may, and it is only recommended (the Store installs no Recommends). `nvidia-modprobe`, a dependency, is setuid root
    for that, and NVIDIA's libraries run it when a node is missing.
  - **Inferred, not confirmed on NVIDIA hardware:** the reporter's nodes didn't exist yet, and `lord-nvgpu` can't have them
    made, because it sets `no_new_privs` before `nvmlInit` and the kernel then ignores `nvidia-modprobe`'s setuid bit. Any
    NVIDIA program run before without `no_new_privs` (a game, or `nvidia-modprobe -c 0 -c 255` in Terminal) should leave them made,
    and then the helper should work. If lord-server composes with NVIDIA's own OpenGL ES, its library would have made them too, and
    the cause is another: the report doesn't say how that desktop was composed.
  - **Not changed, for the maintainer to decide:** letting the helper's `nvmlInit` run `nvidia-modprobe` as root, or making
    the nodes at boot, is a new use of root.
- **"Couldn't read NVIDIA data" (0.8.9.6.1).** When `nvDiag` says the helper failed and there is no `nv`,
  Monitor → GPU shows a card above the GPU's header (`apps/monitor/nvreport.js`'s `nvFailure`): the reason in plain
  words (another driver in use, no driver, the library missing or unusable, the driver not loaded, or loaded but out of
  reach (#688), a version mismatch
  that a restart fixes, access refused, NVML's error number, no card, the sandbox couldn't start, the sandbox stopped
  the reader, it stopped, it didn't answer, it couldn't start) and **Copy report**. With data but refusals counted, a
  shorter line says some readings were blocked, with the same button. The report (`nvReportText`, in English like
  every GitHub issue) is plain text: the LordOS version, the kernel release and architecture, each card's PCI slot,
  `10de:<device>`, name, class and driver, the driver version from sysfs, the state with its number (and the NVML
  error's or signal's name), the refusals (syscall numbers, ioctl requests with their type and number), and where to
  open an issue (`gpu-report.yml`). Each field is checked against its expected shape (anything else is left out), and
  the text goes through `sdk/gpureport.js`'s `scrubReport` with the home, the user and the host name: no user data,
  no path in the home, no host name, no pid.
- **Tested** (`build/nvgpu-test`, ASan and UBSan): hand-made messages (canned, out of range, bad sizes and headers,
  the largest one); 120 000 mutated messages, every parsed one giving valid JSON within range; the helper end to end
  with a fake NVML (`tests/nvgpu_fake_nvml.c`, test-only `build/lord-nvgpu-test --lib`): canned values, hostile
  values (a billion GPUs and processes, out-of-range numbers, a driver string with no NUL, root's and impossible
  pids), every call failing, init failing, a call that hangs (killed and restarted, `nvgpu_poll` never blocked more
  than 100 ms), and `wantGpu(false)` killing it; and the sandbox: after it, the helper can't create a socket, exec,
  write a file, read `/etc` or do a tty ioctl, and the socket, execve and `TCGETS` it tried are recorded while each
  still fails with EPERM. The failure codes end to end: a fake without `nvmlInit_v2` (`build/libnvfake-nosym.so`:
  `symbol`), a library that doesn't exist (`dlopen`), `nvmlInit` returning 9 (`init`, 9), the count failing
  (`count`, 999), the real path on a machine with no card bound to `nvidia` (`noDriver`), a sampling call that tries
  `socket()` and a tty ioctl after the sandbox (data still flows; both syscall numbers and the request `0x5401`
  counted), the same with SIGSYS blocked (`killed`, signal 31), and a hang (`timeout`); the header's codes and numbers
  range-checked, and `nvDiag`'s JSON valid with hostile names. `tests/nv_report_test.mjs`: the reason for each state,
  every reason key in every language, the report's lines, and a report built from hostile fields (paths in the home,
  the host and user names, a pid) holding none of them. The installed `lord-nvgpu` has no `--lib` or `--probe`.
- **Not yet verified on NVIDIA hardware:** the exact files NVML reads after init (Landlock might need another
  read-only path), that every NVML ioctl after init is of type `'F'` (strace shows `_IOC(..., 0x46, ...)` for the RM
  escapes; `/dev/nvidia-uvm`, whose ioctls aren't, is not allowed and NVML shouldn't need it), the 256 MB cap,
  per-process utilization on consumer cards, and `nvidia-persistenced`'s absence. To check on an NVIDIA machine:
  (1) open Monitor → GPU and compare `nv` (`lord.monitor.gpu()`) with `nvidia-smi -q`; (2) run the helper by hand
  under strace, with fd 3 a seqpacket socket and one request:
  `python3 -c 'import socket,subprocess,os;a,b=socket.socketpair(socket.AF_UNIX,socket.SOCK_SEQPACKET);os.dup2(b.fileno(),3);p=subprocess.Popen(["strace","-f","-o","/tmp/nv.trace","/usr/lib/lordos/bin/lord-nvgpu"],pass_fds=(3,));a.send(b"s");print(len(a.recv(20000)));a.send(b"s");print(len(a.recv(20000)))'`
  — two answers of the same size mean the sandboxed sampling works; in `/tmp/nv.trace`, after the `seccomp` line,
  look for `EACCES` (a path Landlock refused) and `SIGSYS {si_code=SYS_SECCOMP …}` (a syscall or ioctl type refused:
  the handler answers EPERM), and check every `ioctl` is `_IOC(..., 0x46, ...)`. Simpler for a tester: Monitor → GPU
  → **Copy report** gives the same refusals as numbers.

## Disk temperature and health (0.8.2)

![Monitor → Disks, dark](disks-monitor-dark.png) ![Monitor → Disks, light](disks-monitor-light.png)

**Temperature, from the kernel, without root.** Each physical disk's temperature comes from its
hwmon sensor, which the session reads like any other sysfs file (`server/src/monitor/disktemp.c`):

| Disk | Sensor | Where it sits in sysfs |
|---|---|---|
| NVMe / M.2 (also an M.2 drive on a Raspberry Pi 5 HAT) | the nvme driver's own (`CONFIG_NVME_HWMON`, on in Debian's and LordOS's Pi kernel) | `/sys/block/nvme0n1/device` is the controller; the sensor is its child `hwmonN` (name `nvme`). With native multipath the block device's `device` is the `nvme-subsysN`, and the sensor is found through the controllers it lists |
| SATA | `drivetemp` (`CONFIG_SENSORS_DRIVETEMP=m`), loaded at boot by `/usr/lib/modules-load.d/lordos-drivetemp.conf` from the `lordos` package (migration `003-0.8.2-drivetemp` loads it once on an upgraded running system) | `/sys/block/sda/device` is the SCSI device; the sensor is in its glue folder `hwmon/hwmonN` (name `drivetemp`) |
| microSD / eMMC cards, virtual disks (virtio, QEMU), optical drives, most USB bridges | none | the tab says **No sensor**: there is never a made-up value |

Only chips named `nvme` or `drivetemp` count, `temp1_input` is the drive's main temperature
("Composite" on NVMe) and a reading outside −40…150 °C is "no value". The drive's own limits come
from `temp1_max` (warning) and `temp1_crit` (critical) when it exposes them; otherwise the tab says
"the drive does not report its own" and uses a conservative default: 75 °C for NVMe, 70 °C for a SATA
SSD and 55 °C for a spinning disk (`diskTempLimit` in `sdk/smart.js`).

**Cost.** The temperatures are read by the Monitor's own sampling thread (`mon.c`), never on the screen
thread: every 3 s (one sysfs read per disk) while the Monitor is open. The chart keeps the last 600
readings (30 minutes) in `diskTempHistory` (`sdk/monitor.js`), drawn with the same `Chart.jsx` as
Cooling. **A spinning disk is only read while it is awake** (I/O in the last minute, from
`/proc/diskstats`): asking a resting drive for its temperature can keep it from spinning down
(drivetemp sends it an ATA command), so it shows **Resting** until it is used again.

**Health light: OK / Check / Failing.** Each row and the chosen disk's card show the health from a
cached SMART summary (`smartSummaries`, `smart.refresh` in `sdk/smart.js`):

- with smartmontools installed: the root helper's `smart-health` action (`smartctl -n standby -i -H
  -A -c -l selftest`), which **never wakes a resting disk** (`-n standby`: smartctl only asks the
  power mode, and a disk in standby keeps its previous summary);
- without it: LordOS's own reader (`disk-smart`, see `SYSTEM.md`), only for flash disks and for
  spinning disks that are awake;
- at most once every 5 minutes per disk, one disk at a time, and only for disks that can have
  SMART (`sd*`, `hd*`, `nvme*n*`). Cards, optical drives and virtual disks say **No SMART** or **No
  data**.

The verdict is the one in "SMART with smartmontools" (`SYSTEM.md`): **Failing** when the disk says
so (overall status, a pre-fail attribute below its threshold, NVMe reliability or read-only
bits), **Check** with reallocated, pending or uncorrectable sectors, low NVMe spare, media errors or
more than 90 % of its rated life used. "Open in Disks" opens the Disks app on that disk.

**Notifications** (`sdk/diskwatch.js`, started by `startShell`), on by default, with a switch at the
bottom of the tab (`settings.monitor.diskAlerts`):

- **too hot:** while the Monitor is closed, `lord.monitor.watchDisks(true)` lets the sampling thread
  wake every 30 s and read only the disk list and their sensors (spinning disks only when awake);
  the session polls `lord.monitor.diskTemps()` every 30 s, which does not keep the 4 Hz sampling
  alive. A notice when a disk reaches its limit ("critical temperature", and it stays on screen, at
  its critical limit), at most one per disk every 30 minutes and again only after it has cooled
  3 °C below the limit;
- **health got worse:** 3 minutes after login and then every 6 hours the summaries are refreshed
  (the same `smart-health`, never waking a disk). A notice only when a disk is worse than the last
  time it was seen (remembered by model and serial in `settings.monitor.diskHealth`), with "Open in
  Disks";
- notices go through the session's notifications, so Do Not Disturb and Settings → Notifications
  apply. With the switch off, the background reading stops too.

## Architecture

```
apps/monitor/            index.jsx (tabs), Network.jsx (Network), NetTree.jsx (0.8.5: the tree, chips and
                         view menu), Blocklists.jsx (0.8.5: Settings → Privacy → Blocklists), MapView.jsx (map), Chart.jsx,
                         TrafficChart.jsx (mirrored sent/received chart), History.jsx (zoom and
                         history windows), draw.js (pixels),
                         icons.jsx, Privacy.jsx, countries.js (generated)
apps/monitor/Processes.jsx   the Processes tab, its context menu, the stop sheet and Get Info
apps/monitor/DisksTab.jsx    the Disks tab: rates, temperature and health per disk, the chosen disk's cards
sdk/smart.js, sdk/smartparse.js   SMART summaries and smartctl's JSON → one model (Disks app too)
sdk/diskwatch.js         notices when a disk gets too hot or less healthy
sdk/netmodel.js          (0.8.5) search tokens, filters, the tree, sorting and the component rows (pure)
sdk/netstatus.jsx        (0.8.5) the menu bar network item and the blocklists' hourly update check
sdk/monitor.js           useMonitor(), stores monitorSamples / monitorProcesses / monitorConnections /
                         monitorDetail; monitor.watchProcess(), monitor.stopProcess()
server/src/ui/js_monitor.c   lord.monitor (read-only, validated API)
server/src/monitor/mon.c     sampling thread: /proc, /sys, processes
server/src/monitor/disktemp.c  which hwmon sensor belongs to which disk (nvme, drivetemp)
server/src/monitor/conn.c    connections via sock_diag + inode → process
server/src/monitor/mmdb.c    our own MaxMind DB reader (IP → country)
server/src/monitor/map.c     vector map, on its own thread
server/src/monitor/nethist.c the traffic history file (append, query, compaction)
server/src/monitor/netrec.c  feeds it every 5 s from /proc/net/dev and lord-netperm's counters
server/src/monitor/procctl.c the protected list, proc_signal() (pidfd) and the Get Info JSON
server/src/monitor/proc_admin.c  the root helper's proc-signal / proc-info (administrators)
assets/monitor/          land.bin (Natural Earth 1:50m), geoip-country.mmdb.xz (DB-IP Lite)
tools/gen-monitor-data.py    generates that data, countries.js and the country names
apps/monitor/RemoteDesktop.jsx  (0.8.3) the remote desktop row and its detail
apps/monitor/Cooling.jsx     the Cooling tab (lord.fan, see FANS.md)
apps/monitor/Voltage.jsx, voltmodel.js   (0.8.7) the Voltage tab and its pure model
server/src/monitor/voltage.c  hwmon, batteries and adapters, read on the Monitor's thread
apps/monitor/Firewall.jsx, FwRules.jsx, RuleSheet.jsx   Settings → Privacy's firewall sections and the rule sheet
server/tests/mmdb_test.c, server/tests/map_bench.c   reader test and map benchmark
```

### lord.monitor

| Function | What it does |
|---|---|
| `start()` / `stop()` | adds or removes an interested party; at 0, or with no queries for 3 s, the thread goes to sleep |
| `want(processes, connections, countries)` | which lists the thread builds besides the sample |
| `sample()` | the latest sample, or `null` if there is no new one |
| `processes(lang)` | `{ t, total, hz, list: [{ pid, ppid, uid, user, name, cmd, exe, state, threads, cpu, rss, start, st, self, prot, pss, app, appName, appIcon }] }` (`st`: start time in ticks; `prot`: why it can't be stopped, or `null`; `pss`: proportional memory in bytes, since 0.8.8.8, only for the user's own processes of 8 MB or more resident, absent otherwise) |
| `connections(lang)` | `{ t, ok, others, list: [{ id, proto, fam, state, dir, local, lport, remote, rport, scope, cc, pid, self, name, exe, sent, recv, app, appName, appIcon }] }` |
| `info()` | `{ cpuModel, cores, geo, tick, home: { zone, cc, lat, lon } }`; `cpuModel` comes from `js_sys_cpu_name()`, the same one About uses (on ARM, the core from "CPU part" and the board) |
| `map(view)` | requests a map frame: `{ width, height, lon, lat, ppd, land, border, accent, homeColor, selColor, home, dots: [{ lon, lat, r, sel }] }` (validated numbers, up to 2048×2048 and 256 dots) |
| `mapFrame()` | the latest ready frame `{ seq, width, height, lon, lat, ppd, ms, data }`, or `null` |
| `detail(pid, st)` | Get Info: the process the thread describes once per second (`0, 0`: none) |
| `detailInfo()` | its latest details, or `null` if there is nothing new; `{ pid, gone: true }` once it ended |
| `signal(pid, st, 'TERM' \| 'KILL')` | stops one of the user's own processes: `null`, or an error code (`proc.gone`, `proc.protected…`, `proc.notOwn`, `proc.denied`) |
| `watchDisks(on)` | (0.8.2) with the Monitor closed, the thread wakes every 30 s and reads only the disk sensors |
| `diskTemps()` | (0.8.2) `{ t, disks: [{ name, model, rota, sensor, temp, tempT, tempMax, tempCrit, tempIdle, awake }] }` or `null` if nothing new; it does not keep the 4 Hz sampling alive |
| `wantVoltage(on)` | (0.8.7) Monitor → Voltage is on screen: the thread reads the voltages about every 2 s (see "Voltage") |
| `voltage()` | (0.8.7) `{ board, alarm, sinceBoot, chips: [{ dev, name, in: [{ i, v, label }] }], supplies: [{ name, battery, v, min }] }` or `null` if nothing new |
| `wantGpu(on)` | (0.8.8.6) Monitor → GPU or the Overview is on screen: the thread reads the GPUs once per second (see "GPU") |
| `gpu(language)` | (0.8.8.6) `{ t, mono, hz, cards: [{ card, driver, slot, vendor, device, vendorName, deviceName, render, busy, vramUsed, vramTotal, visUsed, visTotal, gttUsed, gttTotal, temps: [{ label, c }], fanRpm, fanMax, fanPct, powerW, powerCapW, energyUj, sclk, sclkMax, mclk, mclkMax, curMhz, maxMhz }], list: [{ pid, ppid, name, cmd, exe, self, libs, clients: [{ driver, pdev, id, engines, capacity, cycles, totalCycles, mem: { region: { memory, total, resident, shared } } }], app, appName, appIcon }], ai: [{ pid, ppid, name, state, own }], say: [{ pid, state, backend, quality, lang, mode }], vms: [{ pid, ticks, rss }], caps: { dri, va, vdpau, libs, vulkan: [{ file, lib, api }], opencl: [{ file, lib }], kfd, nvidia } }` (null: not reported) or `null` if nothing new |

| `history({ from, step, n, app })` | the traffic history in `n` buckets (see "Traffic history"), or `null` |
| `netTotals()` | (0.8.5) `{ t, rx, tx }`: the machine's byte counters now (every interface but `lo`), without the sampling thread (the menu bar item) |
| `historyEnable(on)` / `historyClear()` | the "Keep a traffic history" setting; deletes the history |
| `exeOwners([path, …])` | (0.8.9.6) `{ path: package \| "" }`: the installed package that owns each executable, `""` for none; a path not known yet is left out and asked about (`monitor/exeown.c`, a worker thread over dpkg's file lists; at most 512 absolute paths, no control characters). Only reads world-readable files |

Each disk in `sample().disk.disks` carries the same fields (`sensor`: `"nvme"`, `"drivetemp"` or
`null`; `temp` in °C or `null`; `tempT`: when it was read; `tempIdle`: a spinning disk at rest, not
read; `awake`: I/O in the last minute).

No function takes commands, and only `exeOwners` takes paths (looked up in dpkg's lists, never opened): the other
arguments are booleans, a language code (letters, digits, `-` and `_`, up to 15), a PID with its start time
(integers), `'TERM'` or `'KILL'`, and the history's integers and app id (`[A-Za-z0-9._:@+~/-]`, up to 127).
`lord-server` runs nothing for the Monitor.

### Sampling without slowing the screen

- A dedicated thread (`mon.c`) builds the sample every **250 ms** (4 Hz, as TangoOS): `/proc/stat`
  (total and per-core CPU), `/proc/meminfo`, `/proc/loadavg`, `/proc/uptime`, `/proc/net/dev`,
  `/proc/diskstats` (only whole disks from `/sys/block` with `device/`), and the temperature and
  fans from `/sys/class/hwmon` (chip `coretemp`, `k10temp`, `zenpower`, `cpu_thermal`…; if there
  is none, `/sys/class/thermal`); every 3 s, the disks' own sensors (see "Disk temperature and
  health").
- Processes (`/proc/<pid>/stat`, `cmdline`, and `exe` for the user's own) and connections: **once
  per second**, and only if the tab that shows them is open.
- The thread leaves the JSON ready; the screen thread only copies and converts it
  (`JS_ParseJSON`). It never reads files during a frame.
- **Zero cost when closed:** without `start()` the thread doesn't even exist; after `stop()` (or if
  nobody asks for a sample for 3 s, for example when switching themes) it sleeps on a condition
  variable, and releases the country database.

### Connections

`conn.c` does the same as `ss`: a `NETLINK_SOCK_DIAG` dump for TCP and UDP, IPv4 and IPv6, with
`INET_DIAG_INFO` (`tcpi_bytes_acked` and `tcpi_bytes_received` come from `tcp_info`). Since 0.8.5 it
also reads ICMP "ping", raw IP and packet sockets from `/proc/net/{icmp,icmp6,raw,raw6,packet}` (see
"Network" above). No root needed. For other users' sockets, only how many there are is counted.

**Bytes per app (0.8.1).** `tcp_info` only exists for TCP and only while the socket is open, so up
to 0.8.0 UDP — and with it QUIC: HTTP/3, a browser playing a video — counted nothing, and a closed
connection took its bytes with it (a browser streaming music showed 13 KB). With `lord-netperm`
running, the bytes and rates of each app and of each of its addresses come from the kernel instead:
its `cgroup_skb` programs count every packet of the app's sockets, TCP and UDP, both directions
(`FIREWALL.md`, "Traffic accounting"), and its `COUNTS` notice brings, every second, the app's
totals since its scope appeared, its rates over the last second and its 64 busiest addresses
(`lord.fw.poll()`, `firewallState.counts`). An address whose socket already closed keeps its bytes
and its country (remembered from the last open connection to it). Without `lord-netperm` (or with
`STATUS` `bytes: false`) the Monitor falls back to `tcp_info`.

The owning process of each of the user's sockets comes from `/proc/<pid>/fd` (`socket:[inode]`) of
the user's own processes. That walk is the most expensive part, so there is an inode → pid cache
that is only rebuilt when an unknown socket appears, and at most once per second.

Direction: `listen` (TCP listening or UDP without a destination), `in` (the local port is a
listening one) or `out`. Scope: `internet`, `lan` (private, CGNAT, link-local, ULA, multicast) or
`local`.

**From process to app** (`js_monitor.c`, on the screen thread with the list from `apps.c`):

0. (0.8.5) a socket made in one of the session's scopes is that scope's app (`cgApp`, from the
   socket's cgroup id; conn.c reads the session's scope ids every 5 s): Mail's connector, the
   Terminal's programs, an app's own sockets;
1. `lord-server` itself is **LordOS** (native apps and the Store run inside it);
2. otherwise, the `.desktop` whose `Exec` program (`DesktopApp.bin`) matches the executable,
   `argv[0]` or the process name;
3. otherwise, `StartupWMClass` equal to the process name;
4. otherwise, the process name.

### Country of an IP

- **Database:** DB-IP Lite Country (CC BY 4.0, <https://db-ip.com>), converted to the MaxMind DB
  format by `tools/gen-monitor-data.py`. To keep it small:
  - it only stores `country.iso_code`;
  - IPv4 blocks smaller than /24 and IPv6 blocks smaller than /32 go to the country with the most
    addresses inside;
  - it's compressed with xz.
- **Size:** 854 KB in the package (4.2 MB in memory). The DB-IP original is 8.3 MB.
- **Accuracy:** against the full DB-IP file, over 200,000 random addresses, it matches
  **99.96 %** for IPv4 and **99.78 %** for IPv6 (`build/mmdb-test <ours> <dbip.mmdb>`).
- **The reader** (`mmdb.c`) is our own:
  - every access goes through a bounds check;
  - a decoder pointer is followed only once;
  - depth is bounded;
  - a broken file gives "no data".
- **Test:** `build/mmdb-test` (in `make -C server test`) looks up known addresses and opens 400
  broken copies (truncated, with random bytes, fake metadata); during development it is also run
  with `-fsanitize=address,undefined`.
- **Loading:** the database is decompressed on the Monitor thread the first time connections with
  countries are requested. It is released when the app closes or when location is turned off.

No address is sent to any service: neither online geolocation nor reverse DNS.

### Map

The map is drawn as vectors, sharp at any zoom (no scaled PNG).

- **Data:** `assets/monitor/land.bin` (200 KB), from Natural Earth 1:50m, public domain.
  - The outlines are simplified (Douglas-Peucker, 0.02°) and in hundredths of a degree.
  - No Antarctica: the map goes from 84° N to 56° S.
  - `countries.js` has each country's label point (`LABEL_X`/`LABEL_Y`).
  - The country names in `assets/locales/{es,en,pt}/countries.json` come from
    `NAME_ES`/`NAME_EN`/`NAME_PT`.
- **Drawing** (`map.c`, on its own thread, equirectangular projection):
  - fill with an active edge table, 4 sub-scanlines per row and exact horizontal coverage
    (antialiasing), even-odd over all countries;
  - borders and a 30° grid (10° when zoomed) with Wu lines;
  - arcs and dots on top.

  Segments shorter than one pixel are skipped, and edges are sorted by sub-scanline with a
  counting sort, in O(n).
- **Without stalling:**
  - the screen thread requests a frame (`map`) and picks it up when it's ready (`mapFrame`),
    without waiting; if several requests arrive, only the last one is drawn;
  - meanwhile, the app shows the previous frame shifted, and scaled if the zoom changed, so
    dragging and zooming respond immediately;
  - labels are engine text, always sharp, and are placed without overlapping.
- **Memory:** after 20 s without requests, the thread releases the outlines and the buffers.

### Charts

`Chart.jsx` draws in pixels at the box's real width (`lord.getLayout`):

- gradient fill from 0.32 to 0.02 opacity and a 1.6 px line, as in TangoOS;
- guides at 25/50/75 %;
- axis with a "nice" scale (1, 2, 2.5 or 5 × 10ⁿ).

With `Uint32Array` it costs one pixel per write.

**A chart that follows the samples keeps its pixels (0.8.10.5).** `AreaPlot` in `draw.js`: a new sample moves the picture
left by whole pixels (one native copy, `copyWithin`) and draws only the columns it brings, two or three of a thousand
(`drawColumns`). What is left of a step is carried on, so the newest sample is at the right edge or less than a pixel past
it: the curve may be up to a pixel from where a whole drawing would put it, and nothing else differs. It is drawn whole
(`drawArea`) at first, for another size, scale or colour, and when most of its samples are new. The chart hands its pixels
to lord-server itself, without React. The Network tab's strip (`drawMirror`) copies its track row by row and draws only the
bars over it. `tests/monitor_draw_test.mjs` compares both with the per-pixel versions they replaced.

### What a refresh costs (0.8.10.5)

Every sample used to draw the whole tab again: four times a second, on the CPU tab of a 20-thread computer, some 250 nodes
and 21 charts from nothing. Now a tab is drawn once and each part follows the samples by itself (`apps/monitor/live.js`):

- **`<LiveSamples>`** holds the samples for what is inside, at the tab's rate (four a second in front, one behind), and
  draws nothing. Out of sight (minimized, on another desktop, wholly covered) it stops, and the history goes on.
- **A number** is a `<LiveText of={(m) => …}>`: a function of the latest sample that gives its text. Only that text is
  drawn again, and only when it changes. `useLive(select)` is the same for a component; `select` gives a plain value,
  never a new object.
- **A chart** takes `pick` in its series, what it takes of a sample, and adds each new one to its pixels ("Charts" above).
  Scrolled away it stops, and catches up when it comes back into sight.
- **`<Same deps={[…]}>`** keeps a part of a page that comes from the once-a-second lists (Memory's apps, Network's panel)
  while what it shows is the same, in the same language and region.
- **The process table** draws again only the cells that changed of a row that changed (`cellSig` in `sdk/lists.jsx`), and
  the tab's toolbar and filters only when they change. In Network, a closed row and the map are kept while what they show
  is the same, and the blocklists are read every half minute instead of every second.
- **Proportional memory** (`pss`): the kernel walks a process's page tables to add it up, 18 ms for each 2 GB interpreter of a
  build. It is read again after 200 times what the last read took (every second for nearly all, at most every 10 s) and
  follows the resident memory in between (`mon_pss_due`, `mon_pss_now` in `monitor/mon.c`).

`tests/monitor_refresh_scene.mjs` (in `make test`) counts, tab by tab, the nodes React changed and the styles, texts and
pictures lord-server got per refresh: with the same numbers nothing but the charts, with new ones only their texts, nothing
while it is minimized. `tests/app_scene_headless.sh monitor_tabs_scene` takes the tabs over fixed numbers, to compare two
builds pixel by pixel.

Measured with `PERF_PROCS=300 tests/perf_headless.sh default ticks` (`MAIN-THREAD.md`, "What ticks at rest"):

| Scene | CPU of the main thread, % of a core | Main thread per refresh, ms |
|---|---|---|
| CPU tab, 20 threads | 9.4 → 3.0 | 22.9 → 7.2 |
| CPU tab, maximized (1920 × 1080) | 17.5 → 4.6 | 42.9 → 10.6 |
| Overview | 6.0 → 2.7 | 14.6 → 6.3 |
| Disks | 6.4 → 2.2 | 14.8 → 4.7 |
| Processes (about 850) | 5.4 → 3.9 | 50.7 → 34.9 |
| Processes, Grouped | 4.1 → 2.7 | 37.4 → 23.4 |
| Memory | 3.8 → 2.3 | 36.4 → 21.3 a second |
| Network | 11.2 → 5.0 | 109.2 → 46.9 a second |
| CPU tab behind another window | 3.5 → 1.9 | |
| Network, minimized | 6.0 → 1.0 | |
| No window open | 0.3 | |

Development PC (i9-10900), headless at 1920 × 1080 on the CPU path, two runs of each build in turn, with other builds running on
the computer (load 12 to 25), so single numbers vary; before is commit ba9fc9229. "Per refresh" is all the main
thread's JavaScript, layout and paint of a second over its refreshes: four for a chart tab, one for a list; a list's refresh
is spread over three or four runs. Memory and Network have both kinds, so theirs is per second. The thread that reads `/proc`, with
nine 2 GB interpreters running: 24.5 → 8.1 % of a core (both builds at once). Not measured: composition on the GPU, which a headless session never uses.

## Privacy

Settings → Privacy → **Monitor** (registered with `registerPrivacySection` if the page exists) has
four switches, saved in `settings.monitor`, and a button:

- `connections`: see each app's connections. When off, the thread doesn't query sock_diag.
- `geo`: place them on the map. When off, the country database isn't loaded.
- `history` (0.8.2, on by default): keep the traffic history (bytes per minute and per hour, never
  addresses; see "Traffic history"). **Clear History** deletes it.
- `menuItem` (0.8.5, off by default): the network activity item in the menu bar (see "The menu bar
  network item").
- `menuSideBySide` (0.8.10.3, off by default): that item's upload and download rates side by side in one line.

## Phase 2

**Done (firewall, see `FIREWALL.md`):**

- The **Rule** column is a per-app switch (`lord.fw.setAppRule`). `lord-netperm` applies it in the
  kernel and a denied app gets EPERM.
- The **allowed** and **denied** counters in the summary and for each app come from the kernel.
- An app with no open connections but with denied attempts still shows up in the list.
- Each process is attributed to the scope of the app it runs in (`/proc/<pid>/cgroup`).
- **Per-destination rules:** "Allow / Block this domain" on an app's destination writes a rule for
  that app (domain, `*.domain`, address or network, optional port and protocol), and the app's
  rules are listed and edited in Settings → Privacy → Network rules by app. Domains match the names
  the system resolver returned; an app with its own encrypted DNS is held only by address rules.
  Screenshots: [light](firewall-domain-rules-monitor-light.png),
  [dark](firewall-domain-rules-monitor-dark.png).
- **Host names** without asking anyone (0.8.2): `lord-netperm` learns them from the system resolver
  and its notices carry them (`hosts`); the destinations are listed by those names.
- (0.8.2) Each destination's own switch and the traffic history; (0.8.3) blocking cuts the open
  connections; (0.8.5) the tree, the "Deny silently" mode, the blocklists and LordOS's own components
  as rows of their own (see "Network, second generation").

**Planned:**


- **Connection alerts** (the "ask" mode, `FIREWALL.md`) and rules per country.
- **Devices:** `monitor.deviceUsers()` → `[{ kind: 'camera' | 'microphone', app, name, pid }]` and
  the `monitorDevices` store (already exported, empty).
- Usage alerts (the history is in place since 0.8.2).

## Measurements

VM 123 (4 vCPU Xeon Silver 4108 at 1.8 GHz, `virtio_gpu` without 3D, CPU compositing, 1280×800).

### lord-server CPU

Percentage of one core, 30 s average (`~/thr.sh`, per thread, from `/proc/<pid>/task`). During the
measurement there were 13 downloads in progress and Firefox open on the Network tab.

| Situation | Main thread | Sampling thread | Map thread |
|---|---|---|---|
| Monitor closed | 0.4–0.5 % | (doesn't exist / asleep) | (doesn't exist / asleep) |
| Overview, in front (4 charts at 4 Hz) | 10.4 % | 0.1–0.2 % | — |
| Overview, in the background (drawn at 1 Hz) | 4.7 % | 0.2 % | — |
| Processes, in front | 5.6 % | 0.7 % | — |
| Network, map still | 5.1 % | 0.5 % | 0 % |
| Network, dragging the map nonstop | 20.6 % | 0.6 % | 4.0 % |
| Monitor closed again | 0.4 % | 0 % | 0 % |

- **Closed costs nothing:**
  - without `start()` the sampling thread doesn't exist;
  - afterwards, it sleeps on a condition variable;
  - the map thread releases everything after 20 s.
- **Sampling:** reading `/proc` and `/sys` four times per second costs less than 1 %.
- **Drawing the interface:** this is what costs.
  - Each tab subscribes only to what it shows and at its own rate: charts at 4 Hz with the window
    in front and 1 Hz behind; Processes and Network at 1 Hz.
  - Before splitting it this way, Processes cost 17 % and Network 14 %.
  - In Overview, most of it is repainting the box that holds the four charts (the engine uses a
    single damaged region per frame, about 12 ms) and drawing the charts in JS (around 1.5 %).

### 0.8.1: traffic accounting, chart and moving dots (VM 118)

VM 118: 4 vCPU Xeon Silver 4108 at 1.8 GHz, `virtio_gpu` without 3D, CPU compositing, 1280×800.
Network tab in front, five downloads running (one over HTTP/3), arcs to 4–6 countries.
`lord-server` (whole process, % of one core), 3 × 30 s each:

| Build | Runs | Mean |
|---|---|---|
| 0.8.0 theme (bars redrawn once per second, no animation) | 5.2 / 6.0 / 8.2 % | 6.5 % |
| 0.8.1, Reduce motion (chart at 4 Hz, still markers) | 8.9 / 9.4 % | 9.2 % |
| 0.8.1, dots moving at 12 frames per second | 11.7 / 12.7 / 13.1 % | 12.5 % |
| 0.8.1, window minimized | 2.0 % | |

- **The chart** (redrawn 4 times per second with the window in front) costs about 2.5 points; behind
  other windows it drops to once per second.
- **The moving dots** cost about 0.3 points per frame per second (5 fps: 10.1 %, 15 fps:
  13.6 %): each frame repaints the box around all the dots, which with arcs across the world is
  most of the map. 12 fps is the compromise. (0.8.2: several damaged rectangles, see below.)
- An `lord.setStyle` that only moves an absolutely positioned node (the dots, the map image while
  panning) now just places it again instead of remeasuring every ancestor (`js.c`, like a window
  drag); it made no measurable difference here because painting dominates.
- **`lord-netperm`** stays at 0.0–0.07 % with traffic flowing (one map read per app per second,
  plus one batch read of the address table only while bytes move).
- **The kernel side** of the accounting is in `FIREWALL.md` ("Measurements").

### 0.8.2: several damaged rectangles (VM 119)

**Off by default in the 0.8.2 release.** During the release integration test, a Terminal window
minimized over the animated map once (out of five tries) left a grey rectangle on the screen until
the window came back. The cause was not found in time: `test_minimize_damage` in
`build/engine-test` (a window remounted with a shrinking, fading transform towards a blurred Dock
and then removed, over moving dots, every frame compared with a full repaint) passes, so it is not
in the scene's painting as the test models it. Until it is found, lord-server repaints one box per
frame, exactly as in 0.8.1; `LORD_DAMAGE=multi` in its environment turns on the several-rectangles
path described here (with the clipped-subtree skip and the per-rectangle present, which follow the
same switch). The measurements below are with it on. The 9×9 dot images and the map frame's opaque
color (below, "The Monitor's side") stay on.

**0.8.6: the search for the grey rectangle (still off by default).** Two new `build/engine-test`
suites compare every frame with a full repaint that bypasses the transformed subtrees' raster cache
(`paint_tf_nocache`): `test_damage_pipeline` runs the reported scene (Monitor's moving map, a
translucent, blurred Terminal minimized into a blurred Dock with the default theme's frame and
`fxStyle` transform, a blurred menu bar, menus, title changes, the cursor) through a copy of
`main.c`'s bookkeeping (each frame's rectangles gathered while a flip is pending, `paint_out`'s
parts, `present_cpu`'s per-buffer lists and copy, the cursor), with 0, 30 and 60 % of the flips
pending; it also checks every presented buffer against the scene. `test_damage_fuzz` does the same
with random trees and random changes. The pipeline's double-buffer and cursor bookkeeping was
right in every frame. The fuzz found seven engine bugs, all in **both** damage modes (one box or
several), each able to leave a stale area until something repainted it, and all are fixed
(CHANGELOG, 0.8.6): a parent's border lost where an opaque child started a partial repaint; cached
rasters of transformed subtrees kept after a change made while hidden, unscaled or inside a nested
transform; a raster grid that moved with the subtree's extent; a raster changing kind (a blur
coming in) outside the damage; blurs taking in what is painted above them from outside the
repainted area; and several frames' rectangles cutting through a blurred node. Which one the 0.8.2
report was is not proven (the reported scene itself never failed), so `LORD_DAMAGE=multi` is still
needed to turn the several-rectangles path on. The margin of a blurred surface is now repainted
with it: in `test_multi_damage` the pixels repainted per frame went from 24,078 to 27,363.

**The 0.8.2 integration test, repeated (VM 116, 2026-10-29).** An isolated headless session of the
real default theme (own home, runtime folder and bus; 1280×800, CPU composition), driven over its
remote desktop socket. The viewer subscribes to the video with lossless tiles and keeps its own copy
of the screen from them; for the test, the VM copy of `mirror.c` sends the changed tiles every frame
instead of only once the screen is still (`LORD_TEST_TILES`, never committed), so the copy is exactly
what the partial repaints left. At each check a second connection makes the session repaint the whole
screen (`cb.refresh`), and the copy before is compared with the copy after; pixels that changed within
2.2 s before or after are left out as animation. The scene: Monitor → Network with ten slow downloads
to mirrors in ten countries, a Terminal at 30 % transparency with blur over the map, minimized into the
Dock and restored 22 times while the dots move, then its six menus; the downloads pause for each check
(2.5 s, or 7 s for the still runs) so the map stops. 54 checks per run, six runs:

| Build | Mode | Scene at the check | Differing pixels outside Monitor's live numbers |
|---|---|---|---|
| previous `main` | one box | still 7 s | 3 (one pixel each, the Dock's corner) |
| this commit | one box | still 7 s | **0** |
| previous `main` | one box | still 2.5 s | 1 |
| this commit | one box | still 2.5 s | 389 (an arc fading under the blurred Terminal, ≤ 3 levels; 2 pixels on the Dock's corner) |
| previous `main` | several (`multi`) | still 2.5 s | 6 (the Dock's corner) |
| this commit | several (`multi`) | still 2.5 s | 505 (the arc, ≤ 3 levels; 7 on the Dock's corner) |

No stale area in any run. The Dock's corner pixels (1 to 7, antialiased) change with Monitor's
"Load" line, which the Dock's blur takes in; the arc is a connection whose line faded between the
last partial frame and the full one; both are the scene changing between the two copies, and neither
appears when the scene is still for 7 s. The grey rectangle did not appear in either build, so the
0.8.2 report is still not reproduced, and several rectangles stay off by default.

Cost, the same sessions with one viewer (`lord-server` whole process, % of one core, 5 × 30 s, two
batches, the build alternated):

| Scene | Mode | Before | After |
|---|---|---|---|
| Monitor → Network, dots moving | one box | 56.7 / 57.2 % | 58.7 / 59.7 % |
| Monitor → Network, dots moving | several | 59.2 / 58.1 % | 57.2 / 58.0 % |
| the same with the blurred Terminal over the map | one box | 35.8 / 36.4 % | 38.0 / 37.7 % |
| the same with the blurred Terminal over the map | several | 36.7 / 36.6 % | 37.5 / 35.9 % |

Layout and paint per frame (`LORD_FRAME_STATS`) were the same within 0.1 ms in every row (14.6 to
14.8 ms). `--profile` shows why: in these sessions every frame repainted one box of 64 to 79 % of the
screen, also with `LORD_DAMAGE=multi`, so the blur margin adds next to nothing. The reason, found
afterwards (next section): those sessions had a translucent, blurred Terminal hidden behind Monitor,
and the blur rule repainted it whole every frame. Most of the process's CPU here is the remote
desktop's frame comparison and the session itself, not paint. LordBench's desktop mode in the headless harness (`perf-theme.js`, three runs each):
58.9–60.0 fps, build p50 1.25–1.26 ms, p99 5.9–7.6 ms before; 60.0 fps, p50 1.24–1.27 ms, p99
5.95–6.32 ms after.

**A blurred window hidden behind Monitor (0.8.6, VM 116).** Why the repeated scene gave one box of
64 to 79 % per frame where VM 119 gave 5 to 11 small rectangles: the harness left the Terminal's
session holder (`lord-term-holder`) of an earlier run alive (it killed holders with a pattern that
never matched the holder's process name), so each new session restored a Terminal window at 30 %
transparency with blur, and Monitor opened over it. A debug build printing `multi_rects`' steps
showed three blurred nodes every frame: the menu bar, the Dock and the hidden Terminal's body
(858×437 at 211,201, opacity 1, fully under Monitor's opaque window). The dots' rectangles all
touched that body's blur margin, so the blur rule joined them into the body and its margin, 918×497
(44.6 % of the screen); when the Terminal sat lower, its margin met the Dock's and the Dock joined
too (62 to 73 %; with the Terminal in front of the map, 75 to 80 %, which is the rule itself). The
one-box mode grew its box the same way. A fresh session with no Terminal gave the expected 5 to 10
rectangles under 1 % of the screen.

The blur rule now leaves out a blurred node that an opaque node painted after it covers whole
(`blur_hidden` in `paint.c`, the opaque-cover skip's test in paint order; CPU path without a dragged
window). The same scene, Terminal opened first and Monitor → Network over it, ten downloads, one
remote viewer, `--profile` over the last 150 frames, and `lord-server`'s CPU (whole process, % of
one core, 5 × 30 s, two batches):

| Mode | Repainted per frame | Paint per frame | CPU before | CPU after |
|---|---|---|---|---|
| one box | 46.4 → 14.5 % | 5.6 → 2.0 ms | 24.3 / 22.3 % | 13.2 / 15.3 % |
| several (`multi`) | 46.2 % in 1 → 3.8 % in 5.6 rectangles | 5.2 → 1.7 ms | 21.5 / 21.7 % | 15.0 / 14.3 % |

Without a hidden blurred window nothing changes (Monitor → Network alone, one box: 10.2 and 13.8 %
of the screen per frame, the live charts). Visual check with the same tools, both modes: the 0.8.2
scenario (54 checks) and a new one where the Terminal is hidden behind the moving map, raised over it
from the Dock and sent back behind it ten times (21 checks): no stale area, only Monitor's live
numbers and charts and the clocks changing between the partial and the full copy.
`build/engine-test` `test_hidden_blur_damage` covers it (three of its checks fail without the change).

Checked again after rebasing onto the frame-cost work (2026-10-29). `blur_hidden` stays off with a
dragged window (so with GPU drag) and inside a transform (on the GPU path too since 0.8.9.6.2, below); a frame the pipeline undoes
and GPU drag's rectangle repainted on the CPU join the next frame's damage, and `paint_damage_settle`
applies the rule, this one included, to the tree being painted. That first check of the 0.8.2
scenario had a flaw: with no leftover holder, a fresh Terminal opens at 240,153, and the scenario's
minimize click (placed for the restored Terminal) missed its button, so its 54 checks ran with the
Terminal over the map, never minimized. With the click on the button, the rebased build, both modes:

| Scenario | One box | Several rectangles |
|---|---|---|
| 0.8.2 (22 minimize/restore cycles, menus; 54 checks), downloads paused 2.5 s | 0 | 0 |
| the same, scene still 7 s before each check | 0 | 0 |
| Terminal hidden behind the map, raised and sent back 10 times (21 checks) | 1 (a Dock corner next to the live Load line) | 0 |

(Pixels differing between the partial and the full copy outside Monitor's live numbers and charts
and the clocks. The fresh Terminal no longer covers Monitor's left-panel chart, the `curl` row's
sparkline or its own footer clock, so those were added to the live areas.) `--profile` on the rebased
build, Terminal hidden behind Monitor → Network, last 150 frames: 11.2 % of the screen per frame in
one box (paint 1.24 ms) and 3.3 % in 5.8 rectangles (0.82 ms); Monitor → Network alone: 9.1 % and
3.2 % in 6.1 rectangles.

**On the GPU path too (0.8.9.6.2).** QA on the maintainer's PC (ws174: three 4K displays at 200 %,
about 18 windows under Monitor) logged a 0.8 to 1.6 s `stall: paint display` every two seconds with `lord-server` at
100 %, gone with Monitor closed. The opaque-cover skip and `blur_hidden` ran only on the CPU path, so on the GPU path
each of Monitor's live rectangles (about 4 frames a second, 9 to 10 % of a display in 6 to 8 rectangles) painted every
window under it again. Both now hold on the GPU path as well: what the cover leaves out is not painted, only walked to
note its app windows and GPU pictures in the frame's list in paint order (`skip_note_walk`), and only when nothing
before the cover is transformed (`cover_notable`); never in a capture or with a dragged window. `build/engine-test`
`test_gpu_cover` (18 windows with shadows, three app windows and a blurred one under an opaque Monitor whose chart
changes): every frame equals a full repaint, the list of app windows equals the full repaint's, and no covered window
is painted; GPU path 6.2 → 0.55 ms a frame, CPU path unchanged (0.2 to 0.3 ms).

VM 119: 4 vCPU Xeon Silver 4108 at 1.8 GHz, `virtio` GPU without 3D, CPU compositing, 1280×800.
Network tab in front, ten slow downloads to mirrors in ten countries (arcs to 8–11 countries, about
20 moving dots). `lord-server` (whole process, % of one core), 5 × 30 s each, the same session
restarted with each build:

| Build | Dots moving | Reduce motion (still) | Animation's cost |
|---|---|---|---|
| before (0.8.1 engine and Monitor, `origin/main`) | 11.3 / 11.5 / 10.8 / 10.7 / 10.7 = **11.0 %** | 7.9 / 8.1 / 8.0 / 8.5 / 8.0 = **8.1 %** | **2.9 points** |
| after (this branch) | 10.1 / 9.2 / 8.8 / 9.2 / 9.8 = **9.4 %** | 7.8 / 7.9 / 7.9 / 8.1 / 7.6 = **7.9 %** | **1.6 points** (−46 %) |

What changed, and what each step bought (main thread, instrumented builds, per second of the dots
moving, about 14 frames per second):

| Step | Repainted per frame | Paint | Render (layout, damage, paint, present) |
|---|---|---|---|
| one damaged box (before) | 164,000 px, 1 rectangle | 25 ms/s | 33 ms/s |
| several rectangles (`dlist_add`, joined when the union wastes < 6,144 px) | 41,000 px, 5 | 21 ms/s | 29 ms/s |
| + clipped subtrees outside the rectangle skipped, cover search pruned | 45,000 px, 5 | 13 ms/s | 21 ms/s |
| + joined only below 1,024 px of waste | 30,000 px, 10 | 11 ms/s | 19 ms/s |
| + only the rectangles copied to the screen (`present_cpu`) | 26,000 px, 11 | 11 ms/s | 16 ms/s |

- **Several rectangles** (`ui.dlist`, `paint_damage_rects`, `paint.c` "Several damaged
  rectangles"): `damage_add` keeps the changes as up to 16 non-overlapping rectangles besides
  the box around them; `paint_damage` joins pairs whose union wastes less than `DAMAGE_PASS_PX`
  (1,024 px, measured: 256 to 4,096 px all cost within 10 %), falls back to one box when they
  cover 70 % of it, and `paint_out` paints each one (clear, `paint_root` clipped to it). Only on
  the CPU path and without a window being dragged; only with `LORD_DAMAGE=multi` (off by default
  in 0.8.2, see above).
- **Blurred surfaces** keep the 0.8.1 rule ("Paint: repaint a blurred surface whole"): a rectangle
  that touches a blurred node or the margin its blur samples grows to the whole node, and every
  rectangle touching that margin joins it, so the margin is either repainted in the same pass or
  not at all this frame (`docs/LAYERS.md`).
- **Each pass is cheaper:** `paint_node` skips a node that clips its children (`overflow: hidden`)
  when it lies outside the clip (CPU path, not through transforms), and the opaque-cover search
  stops at such a node when it doesn't hold the region and keeps away from rounded corners.
- **Present:** the CPU path copies the painted rectangles (plus what the other buffer missed and
  the cursor) into the display's buffer instead of the box around them; Night Light tints the same
  rectangles.
- **The Monitor's side:** the dots are 9×9 images drawn once, and the map's frame has the card's
  own opaque color, so a repaint starts there instead of at the card.
- **What is left** of the animation's cost is mostly per frame and not per pixel: the tree walks of
  each pass (about 45 µs per rectangle), layout and damage walks, and the frame itself.
- **Tests:** `build/engine-test` `test_multi_damage`: 40 frames of 24 translucent round dots moving
  inside a clipped, rounded "map" under a translucent blurred bar (dots crossing its blur margin, a
  menu opening and closing), each frame painted rectangle by rectangle and compared with a full
  repaint: identical (at most 1 level, as `test_backdrop_band`); no rectangle outside the box or
  overlapping another; one box when it is off; a full repaint set directly stays one box.
  With the blur rule turned off, 15 checks fail. `perf` was installed on VM 119 to find where the
  time went (`VM-SETUP.md`).

### Map

Time for an 800×560 frame on the map thread (`build/map-bench`):

| View | Average | Worst case |
|---|---|---|
| Whole world | 13.0 ms | 16.0 ms |
| Europe zoomed in | 6.7 ms | 8.1 ms |
| South America zoomed in | 4.4 ms | 5.2 ms |

It runs outside the frame. While it draws, the screen shows the previous frame shifted.

### Country by IP

- **First load:** the database (854 KB → 4.2 MB) is decompressed only once, on the sampling
  thread, outside the frame.
  - The whole `build/mmdb-test`, which includes that load and 400 broken files, takes 0.5 s in the
    VM.
- **Lookup:** each one walks at most 128 nodes.

## Screenshots (0.8.2, VM 119, English)

- An app's destinations with their switches, one blocked, and the 24-hour history:
  ![dark](monitor-network-082-dark.png) ![light](monitor-network-082-light.png)
- Settings → Privacy → Monitor with "Keep a traffic history" and "Clear History":
  ![privacy](monitor-network-082-privacy.png)

## Screenshots (0.8.1, process actions, VM 118)

- The Stop and Get Info buttons with a row selected: ![light](monitor-process-toolbar-light.png)
  ![dark](monitor-process-toolbar-dark.png)
- The right-click menu: ![light](monitor-process-menu-light.png) ![dark](monitor-process-menu-dark.png)
- The stop sheet: ![light](monitor-process-stop-light.png) ![dark](monitor-process-stop-dark.png)
- Get Info of a download (curl), Memory, Statistics and Open files and ports:
  ![memory](monitor-process-info-memory-light.png) ![statistics](monitor-process-info-stats-light.png)
  ![files](monitor-process-info-files-light.png); dark: ![memory](monitor-process-info-memory-dark.png)
  ![statistics](monitor-process-info-stats-dark.png) ![files](monitor-process-info-files-dark.png)
- A root process as an administrator (read through `proc-info`): ![root](monitor-process-info-root.png)
- A non-administrator trying to stop another user's process: ![refused](monitor-process-needadmin.png)
- Right to left (Arabic): ![rtl](monitor-process-rtl.png)

## Screenshots (0.8.1, VM 118, real traffic: a browser on a video site over QUIC and five downloads)

- Network, dark and light: ![dark](monitor-network-dark.png) ![light](monitor-network-light.png)
- The browser chosen (detail panel, its own chart): ![dark](monitor-network-detail-dark.png)
  ![light](monitor-network-detail-light.png)
- The map with traffic moving (a still frame): ![map](monitor-network-map-flow.png); with Reduce
  motion: ![still](monitor-network-map-still.png)
- Minimum window size in Spanish (the longest values go on their own line):
  ![es](monitor-network-min-es.png); right to left (Arabic): ![rtl](monitor-network-rtl.png)
- Before the fix (0.8.0, Spanish): a 400 KB/s HTTP/3 download shows "—" and "0 B":
  ![before](monitor-network-before.png)

## Screenshots (VM 123)

- Overview: ![Overview](monitor-overview.png)
- CPU: ![CPU](monitor-cpu.png)
- Memory: ![Memory](monitor-memory.png)
- Disks: ![Disks](monitor-disks.png)
- Network, with curl expanded: ![Network](monitor-network.png)
- Firefox chosen: ![Chosen app](monitor-network-app.png)
- Map:
  - the world: ![Map](monitor-map-world.png)
  - zoomed in on Europe: ![Europe](monitor-map-europe.png)
  - zoomed in on South America: ![South America](monitor-map-south-america.png)
  - Germany chosen: ![Chosen place](monitor-map-selection.png)
- Settings → Privacy → Monitor: ![Privacy](monitor-privacy.png)
- In Arabic (RTL): ![RTL](monitor-rtl.png)

## Pending

- **Privacy link:** with the window's default size (1180×700 on 1280×800), the "Monitor privacy
  settings" link in the map footer falls in the Dock area, which takes the click. It can still be
  reached through Settings → Privacy.
- **Arabic and other languages:** the Monitor's texts exist in es/en/pt. In Arabic the window
  mirrors correctly, but the texts show in English until the language pack translates them.
- **Sensors:** the VM has no CPU `hwmon` or fans, so temperature and fan show "—". Still needs
  testing on real hardware (the code looks for `coretemp`, `k10temp`, `zenpower`, `cpu_thermal`
  and `pwmfan`).
- **Disk temperatures on real hardware:** the code paths and the sysfs layouts are tested on fake
  trees (`build/disktemp-test`), and on VM 119 every disk correctly says "No sensor" (QEMU's SATA disk
  has neither SCT nor attribute 194, so `drivetemp` does not bind to it). A real NVMe drive (a PC, or
  a Pi 5 with an M.2 HAT) and a real SATA disk with `drivetemp` loaded are still to be checked, and
  with them the "too hot" notice.
- **Phase 2:** what's in the "Phase 2" section.

## Attributions

- **Countries by IP:** DB-IP Lite Country © db-ip.com, CC BY 4.0 license
  (<https://creativecommons.org/licenses/by/4.0/>).
  - The attribution is shown in About LordOS, at the foot of the map and in
    `/usr/share/doc/lordos/copyright`.
  - Source used: `dbip-country-lite-2026-10`.
- **Country outlines and names:** Natural Earth (<https://www.naturalearthdata.com>), public
  domain.
