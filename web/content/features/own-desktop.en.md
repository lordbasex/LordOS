## The short version

LordOS is a GNU/Linux distribution based on Debian 13. What makes it different is the desktop: instead of shipping GNOME or KDE, LordOS has a desktop environment of its own, built from its fundamental components on top of Debian and Wayland.

Think of a house. Debian and the Linux kernel are the foundations, the plumbing and the wiring: they are reused, well tested and maintained by a large community. LordOS builds the rooms you actually live in: the screen you see, the windows you move, the apps you open and the guards at the doors.

[[shot:0]]

[[diagram:layers]]

## What is ours and what is reused

Being precise matters here, because "our own" is easy to overstate.

**Written for LordOS (in this repository):**

- **The display server and Wayland compositor** (`lord-server`, in C). It sets display modes with the kernel's DRM/KMS interface directly, without libdrm; reads keyboards, mice, touchpads and touchscreens from evdev, without libinput; composites every window; and speaks the Wayland protocol to Linux apps.
- **The UI engine.** The desktop and the native apps are written in JavaScript with React. They run on QuickJS (a small JavaScript engine, vendored as source) inside `lord-server`, with a native node tree, a flexbox layout engine, a 2D rasterizer and a text engine written in C. There is no web browser engine behind the interface.
- **The native apps:** Files, Settings, Terminal, Store, Mail, Calendar, Contacts, Reminders, Passwords, Monitor, Photos, Player, PDF Viewer, Disks, Backups and the rest, all React apps on the same engine.
- **The security services:** the app sandbox launcher, the permission broker, the per-app permission store, the firewall service (`lord-netperm`), package signing and the password vault (`lord-vault`).
- **System services** such as the session manager and login screen (`lord-sessiond`), the network service (`lord-netd`) and the fan service (`lord-fand`).

**Reused from Debian and the free software world:**

- the Linux kernel and Debian's packages (`dpkg` still unpacks and configures every package);
- Mesa, for optional GPU composition;
- PipeWire, for sound;
- the Wayland protocol itself, through `libwayland-server` and `libwayland-client`;
- `libxkbcommon` for keyboard layouts;
- libraries used only inside sandboxed helper processes: FFmpeg (media), Poppler and libarchive (documents), OpenSSL (TLS for mail and remote desktop), FreeRDP's core (RDP in Remote Desk), Monocypher (the vault's cryptography; `lord-server` links it too, only for encrypted backups), libpipewire (screen sharing, `lord-screencast`), Tesseract (text recognition), audio.cpp (read aloud), nanosvg (SVG icons);
- WPE WebKit, only in `lord-web`, the optional LordOS Web Runtime, with WebKit's own sandbox around its web and network processes.

The rule the project follows is written down in `docs/ARCHITECTURE.md`: X11, wlroots, libdrm, libinput, WebKit, GTK and Qt are not used inside LordOS itself; the one exception is the optional web app runtime, `lord-web`. GTK and Qt apps still run, as Wayland clients.

## How a frame reaches the screen

Here is what happens when you move the mouse over the Dock, step by step:

1. The kernel delivers an input event through evdev. `lord-server` reads it and finds which node of the interface is under the pointer.
2. It calls the JavaScript event handler. React updates its state and tells the engine which nodes changed: a style, a child, a text.
3. The engine recomputes the layout and works out the damaged region: only the part of the screen that really changed.
4. It repaints only that region, copies it to the back buffer, draws the cursor and flips the page on the next vertical blank.

If a GPU with 3D acceleration is present, composition goes through Mesa (GBM, EGL and GLES2). If not, or if the only renderer is a software one, the CPU path does the work. The CPU path always has to keep working: it is a hard rule in the code (`LORD_GPU=0` forces it), and grub's "safe mode" boot entry uses it.

[[diagram:frame]]

## Where Linux apps plug in

There are four kinds of windows on a LordOS desktop, and they connect at different layers:

- **Built-in apps and the theme** (menu bar, Dock, Files, Settings…) run inside `lord-server`'s own JavaScript context, on the UI engine. The exceptions are Passwords and, since 0.8.2, Mail, Calendar, Contacts and Reminders, which run as isolated processes like `.lpk` apps.
- **Installed `.lpk` apps** each run as a separate process (`lord-server --app <id>`, the same binary in "app mode"). That process has its own copy of the UI engine, locks itself in a sandbox and draws into a shared-memory buffer, which it hands to the compositor as an ordinary Wayland client.
- **Linux apps** (GTK, Qt, Chromium, Firefox…) connect to the compositor's Wayland socket. They draw themselves; the theme puts its window frame around them.
- **Web apps** (0.8.8.8, the optional `lordos-web` package) each run in their own `lord-web` process per app and profile, on WPE WebKit, as a Wayland client of the compositor (see [LordOS Web Runtime](/features/web-apps/)).

So the compositor is the meeting point. The UI engine is used by LordOS's own interface and apps, not by Linux apps.

[[shot:3]]

## Light by design

LordOS aims at modest machines. A few real measurements from the project's test logs:

- The final test ISO, idle a minute after login on a 4 GB, 4-core VM: **465 MB of RAM used** for the whole system in the live session and **487 MB** on the installed system, with the CPU **99 % idle**. Boot took 16.3 s (`docs/ISO.md`, "Final ISO test").
- On a Raspberry Pi 5 (16 GB) at the login screen, without a monitor: `lord-server` at **36 MB RSS** and 0.6 % CPU (`docs/RASPBERRY.md`).
- When the machine has no 3D-capable card, `lord-server` doesn't even load Mesa and stays at about 32 MB of RSS (`docs/GPU.md`).
- **0.8.9.1, measured on a real PC:** a session with three 1080p displays, Workspaces, 7 widgets and a Terminal running Claude Code went from **269 to 183 MB** of `lord-server` memory at rest (−32 %). The method and the data, so anyone can repeat it: `docs/perf/MEMORY-HEAPTRACK.md`.
- **0.8.9 on the same PC, and the Raspberry Pi 5:** with Workspaces' wallpaper slideshow on, `lord-server` used **19 % of one core** over two hours; turned off, **2 %**. On a Raspberry Pi 5 without a monitor, an hour at rest: `lord-server` at about **113 MB** and **6.1 %** of one core, against 116 MB and 3.4 % in 0.8.8.9; with Workspaces, **99 MB** and **0.06 %** (0.8.9.1). Every run and its data: `docs/PERFORMANCE-0.8.9.md`.
- Since 0.8.5 the login screen no longer stays in memory behind your session: it closes 10 seconds after a session takes the screen and starts again in a few milliseconds when you lock or switch user. On a VMware VM the whole system went from **603 to 548 MB** in use, and locking the screen went from 903 ms to **141 ms**.
- On virtual graphics cards that complete every page flip at once (VMware's `vmwgfx`), 0.8.5 paces frames to the display's refresh instead of drawing 500–580 frames a second: **59.8 frames a second** at 60 Hz, 99th percentile 18.4 ms. Every boot's time is shown in About LordOS → Startup time and kept for comparing versions (`docs/RESULTS.md`).
- **From the password to the desktop (#500; since 0.8.10.3):** 0.8.10.1 took **8.1–8.6 s** on a 4-core test VM drawing on the processor, against 2.2–2.4 s in 0.8.8.7: QuickJS looked up the desktop's tens of thousands of variables one list walk at a time. With two indexes in QuickJS it takes **1.9–2.1 s** on the same VM, and a theme switch **2.6 s** instead of 8.7 s. Settings → Session shows how long your own session's desktop took and what opens at login.
- **In 0.8.6, measured on pre-release builds:** on a Raspberry Pi 5 with a 1920×1080 monitor, LordBench's desktop test moves a window with a turning square inside at **59.8–60 frames a second** (53–58 before the work on a dragged window's frame, which keeps every pixel the same), and at about 31 (30.5–31.1) while every core is busy with a low-priority load (24–25 before; `docs/BENCHMARK.md`). Drawing the dragged window on the graphics chip and painting the next frame while the previous one waits for the screen were measured there too and were off by default in 0.8.6: the first was exact but gave no measurable gain, the second gave 33–36 frames a second under load but the pointer reached the screen 17–29 ms later. In 0.8.7 the first covers the whole drag and is on by default (see the limits below).

[[chart:memory-0891]]

These numbers come from virtual machines, one board and the maintainer's PC. Reports from 48 real machines, some with LordBench runs, are in the [hardware reports](https://github.com/lordbasex/LordOS/blob/main/docs/HARDWARE-REPORT.md). They are a starting point, not a promise for every machine.

[[shot:2]]

## Desktops

In 0.8.7: several desktops in both Flow and Classic, with an Overview of live windows, a strip of desktops and dragging a window from one to another. Each window comes back on its desktop after a restart, and a window on a hidden desktop never has the keyboard, not even one that asks for fullscreen from there. Checked in an isolated session on a virtual machine, with X11 apps in a full session on another, and the Overview on a Raspberry Pi 5's monitor; a right-to-left language on screen and real trackpad swipes are still to check.

In 0.8.9: a third desktop style, **Workspaces**. Each activity is a desktop with its own name, icon, colour, pinned apps and a layout per monitor, with up to three groups inside it; a Context Spine on the side opens Activities, Apps, Files and the Control Atlas, the Control Center with sections for tiling, activities, displays and security; windows tile per display, and Save layout remembers which app goes in which place of which monitor. Its surfaces take one of three effects styles, Opaque, Translucent or Crystal, and a high-contrast mode turns every surface solid. It has its own pointer in the accent colour, pink by default, Cyberpunk City HD's panorama as its wallpaper and, if you want, a slideshow with a different picture on each monitor. Flow and Classic don't change. Checked in test sessions without a monitor and on the maintainer's own computer with test builds; not yet in right-to-left languages.

## Files, servers and other disks

All in 0.8.7.

- **Connect to a server.** Network lists each computer like a folder, and its shares unfold in place; you sign in with a user and password or as a guest, which passed against one real shared folder and one test server. Since 0.8.10.3: as a guest, a computer that refuses anonymous sessions (Windows with password-protected sharing off) is reached through its Guest account, and a slow share's folders are no longer shown read-only. Go → Connect to Server takes smb, nfs, sftp, ftp, ftps and WebDAV addresses, and all of them open as folders in Files, with SSH keys and certificates checked first.
- **Share folders with other computers (since 0.8.10.5).** Settings → Sharing → Folder sharing offers folders of your home to the local network, with a user name and a sharing password of its own. The connection is encrypted, only the folders you choose can be seen, and sharing pauses by itself on any network where you didn't turn it on. Tried with Linux computers so far, not yet with Windows, macOS, phones or televisions.
- **Several backup jobs, on several disks (in development, not in 0.8.10.5-beta).** Backups will have a job for each thing you want copied (your whole home folder, your work, your photos), each stored on one or more disks, whole or in part, with a schedule for each disk. The backups you have become the first job, and nothing is copied again. If you remove a job or change computers, Backups finds the backups that are on the disk and can go on with them. Disks are copied one at a time. Not yet tried for days on real disks.
- **Encrypted backups that open with a security key (in development, not in 0.8.10.5-beta).** A password, a security key, both together, or a recovery key on paper will open them. Backups are still made by themselves, without the key or a password; only looking inside and restoring ask for it. The ones you have stay as they are, with their passphrase. On a new computer, *Restore from a disk…* brings everything back, and writes nothing on that disk. If you lose a key, you remove it by its name, and the others go on working without having them there. Not yet tried with a real security key.
- **Remote screens.** Remote Desk, one app for RDP and VNC, comes with the system and draws with LordOS's own engine: no client window, no X11 session, no toolkit. Both protocols were tried against a throwaway test machine; RDP to a real desktop session and RDP's shared folders are not verified yet.
- **Disks from other systems.** Disk Formats, one Store item, opens NTFS, exFAT and FAT for reading and writing, journaled HFS+ read-only and, on amd64 as an optional part, APFS read-only. These are commercial formats; the drivers are free software at no cost. Since 0.8.8.9: with two systems on one disk, an administrator can mount the other system's partition from Files or Disks, and an NTFS volume left hibernated opens read-only.
- **Your way of working.** Choose, reorder and resize list columns, zoom the icons and the list (the slider in the status bar, Ctrl and + or −, or Ctrl and the wheel) with each folder remembering its own size, set Files' own Settings, and open Terminal in the folder you're in.
- **Your sidebar, since 0.8.10 (GitHub #303).** Home sits among the Favorites; right-click a Favorite to remove it (Files' Settings bring it back) and drag them into your own order. Locations come before your cloud accounts, with the Trash last, and the Trash's right-click menu empties it, puts everything back or says how much it holds. Home, Desktop, Documents, Downloads, Music, Pictures, Videos and LordOS's own folders show a small drawing of what they hold, in every view.

## Keys, the on-screen keyboard and coming back

All in 0.8.7, except the two items marked 0.8.8.

- **Shortcuts per theme.** One dispatcher runs before every key listener, so a key it takes reaches nobody else, and both themes get an app switcher with large icons. Over a Linux app the desktop keeps only a fixed list of keys, chosen by name. Settings → Keyboard lists the shortcuts of the theme in use.
- **Pointer lock.** A lock holds only with the pointer on the window and the keyboard on its app, and ❖Esc always releases it, so a window in the background can't hide the pointer as it passes over.
- **Moving wallpapers.** Short loops for the desktop and the login screen, by section, downloaded when you choose one, with credits for every clip. You can add your own video of up to 10 seconds. They need a compatible GPU and pause when nobody sees them.
- **Your own wallpaper picture (0.8.8).** Settings → Wallpaper takes a PNG or JPEG of yours for the desktop and the login screen, in every theme. A process running as you converts it, and the login screen gets its own copy in a system folder, so it never reads your home.
- **A new app switcher (0.8.8).** 1 to 9 go straight to an app, the selected app's windows show live in a row, and Z or the key under Esc moves through them; Settings → Keyboard chooses the keys, which apps show, the size and the look.
- **On-screen keyboard.** Opened by hand from the button next to the clock, for a computer with no physical keyboard, in LordOS fields, Linux apps, isolated apps and at the login and lock screens. It takes a closed list of keys, so it can't be a shortcut, nothing keeps what is typed, and its panel is black in screenshots and recordings. No run on a real touchscreen is recorded.
- **Windows reopen where they were.** Size, position, maximized state and display, per app, in both themes, for LordOS and Linux apps; if a display is gone or the place is off screen, the window opens somewhere visible. Not tested across two displays.
- **Shutting down (#500; since 0.8.10.3).** From the confirmation to the power-off, with six apps open on a 4-core test VM: **0.96 s**, against 1.28 s in 0.8.10.2 and 0.95 s in 0.8.8. With 1.2 GB in the compressed swap: **1.03 s** instead of 1.85 s.
- **Session restore.** Apps open at logout, Restart or Shut Down come back with their windows and desktop, and after a power cut or a crash LordOS asks first. Only app identifiers are saved, never document paths. Tested on a virtual machine, with reboots, a real shutdown and a forced power-off.

## New in 0.8.9

Published in 0.8.9 Beta on 18 November 2026; the latest release is 0.8.10.5 Beta (28 December 2026).

- **Choose your desktop.** The first time a new account signs in on an installed system, LordOS shows Flow, Classic and Workspaces side by side, in a random order and with none chosen for you, lets you try the one you pick live and shows where to change it later.
- **Desk widgets in every theme.** "Add widget" in the wallpaper's menu: a clock (with a second hand if you like), weather for the city you choose from a list that never leaves the computer, a calendar, your devices' batteries, a sound wave that follows the music, a camera or TV channel, Claude Code's limits and more. They read their data only while you can see them.
- **Batteries.** Settings → Battery for any laptop, with the history kept on the computer and optimized charging an administrator can turn on; Monitor's Battery and Devices tabs; and the exact charge of many Logitech mice and keyboards. Not tested on laptop hardware yet.
- **Cameras, streams and TV.** The Player's Streams and the Video widget play RTSP, HLS, SRT and other addresses and M3U lists, in a sandboxed helper with its own row in the firewall.
- **Text consoles.** Ctrl+Alt+F1…F12 switch to a text console and lock the desktop first; a "text mode" boot entry and `startlordos` start the desktop by hand, as `startx` does.
- **One wallpaper per display, in every theme,** and Cyberpunk City HD, seventeen pictures made for LordOS.
- **Snap windows to the edges in Flow too,** with a switch for every theme, and 75 % and 80 % display scales for more space on small screens.
- **Fixes from your reports on GitHub,** among them Linux apps' drag and drop, GTK 4 menus that froze, full screen on several monitors, a laptop that woke right after going to sleep with its lid open, and restarting LordOS with sessions open on newer systemd.

Workspaces, the battery settings, the 75 % and 80 % scales and the lid fix have not been checked on real monitors or laptops yet.

## New in 0.8.8.8

Released on 12 November 2026.

- **The Terminal works over the tab's `ssh`.** Port forwards from a profile (a badge on the tab, Open in the browser, Copy, Close), files dragged from Files onto an `ssh` pane uploaded to the remote shell's folder, ❖ + click on a name in `ls` output to download it, and Open, Open With and Edit for a server's file in Files mode, where each save goes back to the server. All over the same connection, with no second login and no program run.
- **Text fields select as on any desktop,** in every LordOS app: Ctrl/⌘+A, Shift with the arrows, a mouse drag, a double click on a word, typing over the selection, copy and cut (never from a password field).
- **Dragging files.** What you drag from Files follows the pointer above every window and shows a + over one that takes files; the Text Editor opens a dropped file in a tab and a dropped folder as its project.
- **Colors.** A tagged folder is drawn in its tag's color in Files, and a group of favorites in Databases has a color of its own.
- **Lists of names in order.** The Apps grid and every other list of names sort the same way, so an app whose name starts with a lowercase letter is no longer left after the last row.
- **The keyboard reaches everything.** Tab and Shift+Tab move between the controls of every LordOS app, with a focus ring that shows only once you use the keyboard; Space and Enter press, the arrows move sliders and selectors, and the menus of both themes work with the arrows, typed letters and Escape. F10, or the left ⌥ on its own, opens the menu bar.
- **Password fields** have an eye to show what you typed, hidden again when you leave the field, and tell you when Caps Lock is on.
- **Middle click pastes** what you selected, in LordOS's own text fields and the Terminal as in Linux apps; Settings → Mouse & Trackpad turns it off.
- **Linux apps fit in.** Drag and drop and copied files between Files and Linux apps, LordOS's input methods inside them, their tray icons and their players in Now Playing (see *Your Linux apps too*). Also sharing a screen or a window, SVG icons, apps that take the shortcuts, global shortcuts, drags with X11 apps and sharp X11 apps on HiDPI.
- **Lists, tables and choices from the keyboard.** The SDK's lists and tables select with the arrows, Shift and Ctrl and find a row as you type; drop-downs, tabs, radio buttons, checkboxes, popovers, tooltips and progress bars work from the keyboard too, and the wheel moves sliders.
- **The caret follows the text as it is drawn.** In Hebrew or Arabic mixed with numbers the selection is drawn piece by piece, the arrows move on screen, and an emoji, a flag or a letter with its accents is never split.
- **Web apps.** Install web apps from the Store, each in a window and process of its own, with several accounts and permissions asked once (Settings → Web apps). They need the optional `lordos-web` package; a closed app can keep running behind its tray icon. They follow the desktop's light or dark mode, live, except pages whose colors come only from CSS media queries. Tried on our test machine. The Store's catalog has 37 web apps; one is marked tested on LordOS so far.
- **Logs in one place.** Every LordOS log is in `/var/log/lordos`, one file per app, rotated, and the previous session's log is kept; the Logs app shows each line's time and level.
- **From your reports on GitHub.** Fold a whole Mail account, File → Open recent in the Text Editor, remove any Linux app a Debian package brought from Store → Installed and deactivate built-in apps you don't use, turn a Cloud account off without losing its sign-in, a smaller Dock, and about twenty fixes, from X11 apps run as root to rejoining a saved Wi-Fi network.
- **Locking from logind.** `loginctl lock-sessions` and other admin tools lock the screen; only your password unlocks it.

The keyboard widgets, the caret, global shortcuts and logind's lock are built and tested, but not yet checked on our test machine.

## New in 0.8.8.7

Released on 9 November 2026.

- **The Terminal shows a server's files.** In a tab connected with `ssh`, Files mode puts this computer on the left and the server on the right, over the same connection, with no second login. The SFTP protocol is spoken by `lord-sftp`, a sandboxed helper that gets open descriptors and never a path, and LordOS runs no program for it. The Terminal's Settings and a new Profiles window open in windows of their own, and Claude Code's footer now works inside `screen`, `tmux` and `ssh`.
- **Duplicate Connection (since 0.8.10).** Right click on an `ssh` tab, or ❖⇧T: a new tab (or a split pane) on the same server, with the tab's title numbered, its color and its profile. It rides the tab's own connection, so it opens at once with no password, code or host key asked again; with no shared connection it says "new sign-in". On a local tab, Duplicate Tab opens a shell in the same folder.
- **Databases.** A new app for MySQL and MariaDB, with each connection in its own sandboxed helper, `lord-sql`, and its own row in the firewall and the Monitor.
- **Window buttons on either side.** Settings → Desktop & Dock → Window buttons puts them on the left or the right in both themes, and Linux apps that draw their own title bar follow.
- **Window options (since 0.8.9.5; #151, #219).** Settings → Appearance → Window options: window buttons Normal, Large or Extra large, with a live preview; move and resize a window from anywhere in it with ❖ + drag or Alt + drag (off by default; Linux apps too); and the tiling options of the window menu shown or hidden.
- **Displays stay lit across lock, logout and login.** Every lit display gets a black frame of its own before the next session takes the monitor, instead of the session's buffers being pulled from under the screen, which some cards refused and left the displays dark.
- **Lithuanian is complete,** CDs and DVDs mount read-only in Files, and Cloud and network folders no longer freeze the desktop.

## New in 0.8.8.6

Released on 8 November 2026.

- **Read aloud.** Speech in every app with text, ❖Esc for the selection, a small player with the voice's wave, Live Speech and a Personal Voice, all on the computer and without the internet (see *Read aloud* in the features).
- **Screenshots on every display.** ❖⇧3 saves one file per display and ❖⇧4 selects on all of them at once, with a magnifier and a color picker; T copies the text inside the area, read by a sandboxed helper. Every capture is also on the clipboard. Since 0.8.9.5, Options choose what Print Screen does: the whole screen, an area, a window, the toolbar or nothing.
- **Shake the pointer to find it.** A few quick strokes make the cursor grow for a moment; on by default in Settings → Mouse & Trackpad.
- **Keyboard.** The Caps Lock, Num Lock and Scroll Lock lights follow the keyboard, and a user who never chose a layout types with the computer's own instead of a Latin American default.

## Many displays, sharp text

The compositor drives several displays at once, extended or mirrored, and draws each one at its own scale: 100 to 200 % in 25 % steps, and since 0.8.8.6 up to 300 % for 4K laptop panels, as long as the desktop keeps at least 1024 × 600 (a 3840 × 2160 panel at 300 % is a 1280 × 720 desktop); since 0.8.9 it also offers 75 % and 80 % for more space on small screens. Text, vectors and images are rasterized at each display's real resolution, so a 4K panel at 150 % next to a 1080p one at 100 % is sharp on both. Linux apps get one `wl_output` per display and the fractional scale protocol, so GTK 4, Qt 6 and Chromium render sharp too. Since 0.8.5, Settings → Displays numbers each display, Identify shows that number big on the monitor itself, and a dragged display snaps edge to edge without overlapping. The Window menu can move a window to another display, and the Dock can assign an app to one.

**Turn one display off (since 0.8.10.5).** Settings → Displays → **Use this display**: it stays dark and its windows move to another one, as if you had unplugged it. LordOS turns it on again after 15 seconds unless you keep the change, and the switch to bring it back is on the same page. The last display on can't be turned off, and the login and lock screens still use them all. Not tried with real monitors yet. (#406)

[[shot:1]]

## Honest limits

- **NVIDIA cards are verified on seven machines only.** GPU composition works on real Intel graphics from 2008 (a G41) and 2010 (Ironlake) to 2019 (Whiskey Lake), Skylake, Tiger Lake, 2023's Raptor Lake, Cherry Trail, Braswell and Gemini Lake, and on eight AMD generations from TeraScale 1 (a Radeon HD 4200) to RDNA 4, two of them integrated in the CPU (a Ryzen 5 5500U and a Radeon 890M), among the 48 machines in the [hardware reports](https://github.com/lordbasex/LordOS/blob/main/docs/HARDWARE-REPORT.md). Seven NVIDIA cards have been reported drawing the desktop: four on Mesa's free nouveau driver (a GT 730 and a GTX 650 composed on the GPU and smooth, a GeForce 210 smooth, and a GeForce 8300's chipset graphics composed on the GPU), and three on NVIDIA's own driver: on an RTX 3060 with the proprietary driver the desktop works and was drawn with the CPU (0.8.8.9), on a GTX 1070 with the proprietary driver 580 it was composed on the GPU and runs smoothly, and on an RTX 5070 Ti with the open kernel modules it runs smoothly. Mesa's nouveau has been reported on those four only and NVK on none, and nobody has reported Ice Lake, Alder Lake or newer-than-Raptor-Lake Intel graphics, yet (`docs/GPU.md`).
- **GPU drag, on by default in 0.8.7, is verified on V3D and SVGA3D only.** On a Raspberry Pi 5, in real drags, it halves the session's CPU alone and takes a memory load from 29 to 35 frames a second. On any other GPU only its self-test guards it, and `LORD_GPU_DRAG=0` turns it off (`docs/GPU.md`).
- **Multiple displays were tested with two virtual heads and on one PC with a Radeon RX 580 and three monitors** (`docs/DISPLAYS.md`), the author's own LordOS machine, used every day installed on bare metal since November 2026. That PC brought the hardware cursor's size and the login screen on the chosen main display in 0.8.8.6, and in 0.8.8.7 the hand-off that keeps DisplayPort monitors lit across lock, logout and login. Beyond it, [21 more machines from the community](https://github.com/lordbasex/LordOS/blob/main/docs/HARDWARE-REPORT.md) (9 hardware reports and 12 machines named in other issues) cover Intel (14) and AMD (3 more: a FirePro W6150M, an RX 7800 XT on two 120 Hz monitors and an RX 9060 XT) graphics, from laptops to x86 tablets; no NVIDIA card has been reported yet, and DisplayPort hubs are untested.
- **The Raspberry Pi 5 has been tested with one HDMI monitor only.** Since 0.8.4.1 the image shows the login screen and the desktop on an HDMI monitor from the first boot, and LordBench measured it there; two monitors and 4K have not been tested on the board yet (`docs/RASPBERRY.md`).
- **On the Raspberry Pi 5 a busy app still halves the desktop's frame rate:** about 31 instead of 60 frames a second in LordBench's desktop test while every core is busy. Under that load the graphics chip takes 14–16 ms per frame instead of 1.5, with no clock or thermal throttling; in 0.8.7, a measurement put the cause on memory: 28 ms a frame with four cores reading memory, 1.4 ms with four cores only spinning. How much of that the compositor can avoid is still open (`docs/GPU.md`).
- **Moving wallpapers copy each frame on its way to the screen.** On the Raspberry Pi 5 at the login screen, at 1080p and 60 frames a second, `lord-media` took 41 % of a core and `lord-server` 147 %; a path without that copy is planned for a later release. The Pi 5's hardware decoder handles HEVC only, so H.264, VP9 and AV1 clips don't play there.
- **Switching theme closes and reopens LordOS windows.** Since 0.8.10.2 the unsaved work in them comes back; before, it was lost with no warning.
- **X11 apps run through Xwayland since 0.8.3** and can see each other, as on any X11 desktop. Since 0.8.8.8 they scale themselves on HiDPI (before, they were sharp only at 100 %) and take drags through XDND, both built but not yet checked on our test machine. LordOS input methods compose in Wayland apps, not in X11 ones (`docs/WAYLAND.md`).
- **Accessibility is mostly ahead of us:** today there is a "reduce motion" setting, an on-screen keyboard and, since 0.8.8.6, reading aloud and Live Speech, and since 0.8.8.8 keyboard navigation with a focus ring; a screen reader and zoom are on the roadmap, and high contrast exists only in Workspaces, since 0.8.9.

## Read the source

- [docs/ARCHITECTURE.md](https://github.com/lordbasex/LordOS/blob/main/docs/ARCHITECTURE.md): the layers and the dependency policy
- [server/src/kms.c](https://github.com/lordbasex/LordOS/blob/main/server/src/kms.c): modesetting with DRM ioctls, no libdrm
- [server/src/input.c](https://github.com/lordbasex/LordOS/blob/main/server/src/input.c): evdev input
- [server/src/gpu/gpu.c](https://github.com/lordbasex/LordOS/blob/main/server/src/gpu/gpu.c): optional GPU composition with Mesa
- [server/src/ui/layout.c](https://github.com/lordbasex/LordOS/blob/main/server/src/ui/layout.c) and [server/src/ui/paint.c](https://github.com/lordbasex/LordOS/blob/main/server/src/ui/paint.c): layout and painting
- [runtime/index.js](https://github.com/lordbasex/LordOS/blob/main/runtime/index.js): the React renderer for the native engine
- [server/src/wl/wl.c](https://github.com/lordbasex/LordOS/blob/main/server/src/wl/wl.c): the Wayland compositor
- [docs/GPU.md](https://github.com/lordbasex/LordOS/blob/main/docs/GPU.md), [docs/DISPLAYS.md](https://github.com/lordbasex/LordOS/blob/main/docs/DISPLAYS.md), [docs/ISO.md](https://github.com/lordbasex/LordOS/blob/main/docs/ISO.md)
