## The short version

**Workspaces is new in 0.8.9, released on 18 November 2026.**

LordOS doesn't have one desktop: it has four, and you choose. **Flow** has a menu bar on top and a Dock at the bottom. **Classic** puts everything in one taskbar with a start menu. **Workspaces** organizes your work by activities, with a layout for each screen and widgets on the desktop. **Luna** is a tribute to the desktops of 2001.

The four run on the same display server, the same interface engine and the same apps. Files, Settings, Mail, the Terminal and your Linux apps are the same in all of them. What changes is the way you get to them, and you can change it at any time, live, without logging out.

## Flow

**Since 0.8.0, the first release.** A menu bar on top and a Dock at the bottom, with soft glass and rounded corners. It's the desktop many people already know how to use, so nobody has to learn a new way of working just to try a new system.

- **The Dock** magnifies under the pointer, shows which apps are open and gives each app its own actions. It can also sit on the left or the right.
- **The menu bar** holds the app's menus, the status items and the clock; the **Control Center** gathers network, sound, brightness, Do Not Disturb and the rest.
- **The app launcher** shows every app, and Search finds apps, settings and files.
- **Snap windows** by dragging them to the edges: a half, a quarter or the whole screen (in Flow since 0.8.9).
- **Linux apps: one menu bar** (since 0.8.9.6.3, in every LordOS desktop). LibreOffice, GIMP or any other Linux app keeps only its own menus: no second row of LordOS's under the title bar. The window's options are in its **window menu**, opened from the app's icon in the title bar, a right click on the title bar, **Alt+Space**, or the app's own title bar (a GNOME header bar, Chrome's tabs); in Flow, the app's name and one Window menu in the menu bar. *Show LordOS's menu row in this app* brings the row back for an app that needs it.
- **Menu bar and Dock options** (since 0.8.10). Settings → Desktop & Dock: the bar's opacity, which bar items show and in what order (the privacy indicators, Control Center and the clock always stay), and minimized windows in a Dock section of their own; all off or unchanged until you change them. With Transparency effects off, Flow's bar and Dock are solid. Settings → Keyboard → App shortcuts opens an app with keys you choose. In Flow you can also hide the menu bar while a window is maximized: the window takes its room and the bar comes back when you rest the pointer at the top edge; the screen-sharing indicator moves to the corner and never disappears. In Settings → Appearance → Style settings → Window options, window buttons gain a **Small** size with a 24 px title bar, **Title bar height** sets the bar's height in pixels for each style, and resting on the maximize button opens a tiling menu (halves, corners, thirds, arrangements, Full Screen).
- **Full screen in its own desktop** (since 0.8.10). In Flow, Classic and Luna, a LordOS window put in full screen (Enter Full Screen in the Window menu, ❖⌃F, the app's own button or the maximize button's menu) gets a desktop of its own right after the one it came from, named after the app. The desktop keys and the swipe reach it, the bars hide and come back at the edges, other monitors keep showing your desktop, and leaving full screen puts the window back where it was. Settings → Desktop & Dock → Desktops turns it off. Linux apps' own full screen (F11, a video) gets its desktop too. Over it, the green capture pill shows for 3 seconds when a capture starts (or when the full screen begins with one running) and again when you rest the pointer at the top edge, so a game or a video stays smooth; Hands' banner and password and permission prompts always stay on top, and a password typed into a prompt never reaches the app.
- **Always on Top** in the window menu keeps a window over the others while you type in another one (since 0.8.9.5, in every LordOS desktop; X11 apps can ask for it too).
- **Minimize on click** (in development, GitHub #427; off by default). Settings → Desktop & Dock: a click on the Dock or taskbar icon of the app in front minimizes all its windows, and another click brings them back; an app behind another one still comes forward. In Flow, Classic, Luna and Cube, for LordOS, isolated and Linux apps alike.
- **Alt+F4 closes the window in front** in every LordOS desktop (since 0.8.10.2; before, in Classic and Luna only), over LordOS, Linux and Android apps alike (Android apps are still in development). It is the key the window menu's Close shows.
- **A wallpaper slideshow** (since 0.8.10.3, in development; before, in Workspaces only). Settings → Wallpaper → *Change the wallpaper automatically* goes through a category with a slow crossfade, and the category can be **Your pictures**: choose several pictures at once, or *Add a Folder…* to add every PNG and JPEG in a folder (up to 60 pictures), then *Use as slideshow*.
- **Desktops** with an Overview, since 0.8.7, and an app switcher on ❖Tab.

**Who it's for:** anyone who wants to start working without learning anything new.

[[shot:0]]

## Classic

**Since 0.8.3.** Everything in one bar at the bottom: the start button, search, the pinned and open apps, a tray with quick settings and the clock.

- **The start menu** has a search field that searches like the system search (apps, settings, files, notes, the calculator, Help), a grid of pinned apps you arrange yourself, recently used apps, every app from A to Z or by category (Games, Graphics, Internet, Office…, each with its count and opened in place, with the keyboard too; since 0.8.9.5), and the power button.
- **Quick settings** by the clock: network, Bluetooth, Do Not Disturb, Night Light, dark mode, volume.
- **A taskbar on every display**, on by default; the start menu and the panels open on the display you clicked.
- **The taskbar** can be centered or aligned to the start, on any side of the screen.
- **Menus inside the window**: with no menu bar on top, an app's menus sit in a strip under its title.

**Who it's for:** anyone coming from a desktop with a taskbar who wants to feel at home.

[[shot:1]]

## Workspaces

**New in 0.8.9.** Your work is not a pile of windows: it's a set of things you're doing. Workspaces gives each one its own place.

- **Activities.** Up to nine, each with its own name, icon, colour, pinned apps and window layout per display. Pills at the top switch between them, and resting the pointer on one shows what it holds before you go there. Groups inside an activity take it up to 36 places to work.
- **The Context Spine**, a slim rail on the left with the crown, your activities, apps, files and the Control Atlas. It folds to icons on smaller screens.
- **Six layouts per display**: Free, One at a time, Two halves, Main and side, Three columns and Grid. Every monitor keeps its own, and minimized windows wait in the header of the monitor they came from.
- **The Control Atlas**: light or dark, high contrast, the effects style (Opaque, Translucent or Crystal), the accent colour, the wallpaper, the layout and your activities, in one place.
- **Widgets**: 21 of them, in six groups, on a grid of each display. They all read from one shared feed, and only while you can see them: a widget behind a window, on a display that is off, or while the session is locked reads nothing.
- **Its own look**: a pink accent and the Cyberpunk City HD wallpapers by default, an optional slideshow, and a pointer filled with your accent colour.
- **The bar on each display (since 0.8.9.6)** lists the activity's windows there, open and minimized, and a click brings one back to its place. A window you launch from a display goes to that display and that activity, in its slot, even if you switched meanwhile. Chrome, Chromium, Brave and Edge open in the profile you use in that activity, and Chrome's Save as uses LordOS's own file dialog.

**Who it's for:** anyone who works with many windows, or with two or three monitors.

[[shot:2]]

## Luna (since 0.8.9.6.2)

Since 0.8.9.6.2: a tribute to the desktops of 2001, with art drawn by us in that style. Glossy blue title bars with rounded tops, a green start button on a blue taskbar with quick launch and a button for every window, and Files as that era's explorer: big Back, Forward and Up buttons, an address bar with Go, and a task pane with "File and Folder Tasks", "Other Places" and "Details".

It is also the first desktop that brings a **style pack** and **app skins**: its own icons, white pointers, a few short sounds and its own font, and Files' toolbar, sidebar, items and status bar drawn its way. Files still does every action itself, with its usual checks. In **Settings → Appearance → From this style** you can turn each part off, for example to keep its frames and use LordOS's own icons.

## Cube (since 0.8.10.1)

*New in 0.8.10.1.* Cube puts your desktops on the faces of a glass prism with a living tropical aquarium inside. It has no wallpaper: the background of your desktop **is** the aquarium, seen from just in front of its glass, with the fish swimming live; ❖⇧↑ turns the cube freely and ❖⌃← / → turns it to the next desktop. Its own shell is three floating glass pills and a reef launcher. The fish are Quaternius' Animated Cute Fish Pack (CC0), drawn by LordOS's own code on the graphics card. The aquarium pauses when it can't be seen (a maximized or full-screen window, the lock screen), slows down on battery, and without a graphics card a still picture of the tank shows instead. Community styles may use the cube too, and bring their own fish, which LordOS reads only in a sandboxed helper.

## Celeste (a community style since 0.8.9.6.3)

*Since 0.8.9.6.3.* Celeste was made by Reddit user u/ExcuseOutside4981, inspired by Caelestia Shell, and adapted for LordOS by our team; it shipped with LordOS from 0.8.9.5 to 0.8.9.6.2, and was credited to us by mistake. It now lives in [LordOS-themes-community](https://github.com/lordbasex/LordOS-themes-community) with its author's name, and you install it from its .zip with **Settings → Appearance → Install from a File…** As a community style it runs with a restricted API: it shows Bluetooth, sound, brightness, battery, what is playing and your notifications, and its tiles open Settings to change them; it has no Wi-Fi icon. If you used Celeste, the update gives you Flow with your wallpaper and other settings kept, and a notification tells you where Celeste went.

It draws a frame around each display with a bar on its thick side and drawers that slide out of its edges: the dashboard, the launcher, the session menu and a sidebar with your notifications, in five colour schemes and four surfaces.

## Names of their own, and their own repository (since 0.8.9.6.2)

Since 0.8.9.6.2, the desktops dropped "Lord" from their names: Lord Flow, Lord Classic, Lord Workspaces and Lord Celeste are now **Flow**, **Classic**, **Workspaces** and **Celeste**, in every language. Nothing changes for you: LordOS keeps your choice, because it was always stored by an id that didn't change. Each desktop now names its author in Settings → Appearance (ours: Federico Pereira, IPERFEX).

The official desktops (Flow, Classic, Workspaces and Luna) are now developed in their own repository, **LordOS-themes-official** (LordOS-themes until 28 November 2026), like the wallpapers: one folder per desktop with its source, screenshots, a README, its license and where it came from, and a catalog with the SHA-256 of every file. LordOS builds from a checked copy of one pinned version of it, so building LordOS still needs no network, and every file must match the catalog before it's copied in. To make your own, start with [lordos-theme-kit](https://github.com/lordbasex/lordos-theme-kit).

## Icons on the desktop (since 0.8.10)

Since 0.8.10 (GitHub #307). The files and folders of your Desktop folder show as icons on the desktop of every style, and you handle them as in Files: select, drag a rubber band, rename with Enter or F2, open, copy and paste, move to the Trash, and drag them to and from Files, LordOS apps and Linux apps. Home, the Trash, your disks and network places can join them, each with its own switch. It is optional: **Settings → Desktop & Dock → Desktop Icons → Show icons on the desktop** turns them on or off for the style you use. They start on in Flow, Classic and Luna and off in Workspaces. Nothing in the Desktop folder ever runs: a program or a script left there is only shown in Files, and a shortcut left by another system only opens the installed app with the same name.

*In development (GitHub #410):* Home, the Trash (empty or full) and each kind of disk get an icon of their own, drawn for LordOS: internal, external, USB stick, memory card, disc and network place. A disk with a system LordOS recognizes from its partitions carries a small mark and the system's name, such as “Main (Windows)”. External and internal disks have a switch each.

## Switching

Go to **Settings → Appearance → Desktop style** and pick another one. The change happens right away, without logging out: your open windows come back, each on its own desktop, and your settings stay. *Since 0.8.10.2:* unsaved work comes along too, and also when you change the language. The Text Editor's tabs come back with the text you hadn't saved, still marked unsaved; a PDF's annotations and form values, a photo being edited, a Mail draft and a contact or event being edited come back as they were. If an app holds changes that can't be carried over (a Databases query not run or changes waiting for Apply), Settings lists those apps and asks before switching. PDF Viewer and Photos also ask before closing a window with unsaved work.

A few things belong to each desktop. Workspaces starts with a pink accent; Flow and Classic keep blue. Since 0.8.9.6.3, each desktop also has its own wallpaper while you haven't chosen one: Alma Celestial in Flow, Royal Waves in Classic, the Cyberpunk City HD panorama in Workspaces and Paper hills in Luna (a catalog picture; Luna brings a 1080p copy until Settings → Wallpaper downloads the catalog's). Once you pick an accent or a wallpaper yourself, it stays yours in every desktop. Desktop widgets work in all of them since 0.8.9.

## First start

On a new installation, the first time a new account logs in, LordOS asks which desktop you want:

1. **Choose your desktop.** Three equal cards, each with a real picture. They come in a random order every time, none is chosen and none is marked as recommended.
2. **See it live.** The desktop you picked is applied for real. A small box lets you switch between the three, live, until one feels right.
3. **Change it whenever you like.** A picture of Settings → Appearance shows where to change it later.

It never shows on the live system, on the login screen or to anyone who already used LordOS.

## Why we can have many

On LordOS, a desktop is one theme on one engine. The display server, the compositor and the interface engine are LordOS's own, written for it, and a theme is the whole desktop on top: the bars, the panels, the menus and every window frame, written in React and drawn by that engine. That's why Workspaces didn't need a fork of the system, a new toolkit or a chain of plugins, and why it switches live.

On other desktops, such as GNOME or KDE, a desktop that works like Workspaces would mean stacking extensions: one for tiling, another for per-monitor workspaces, a third for a taskbar on each screen, each with its own release schedule. Here it is the desktop itself.

That is also why there will be more. If you have an idea for the next one, [tell us on GitHub](https://github.com/lordbasex/LordOS/issues/new?template=feature_request.yml).

## Honest limits

- **Workspaces** was checked with scene tests on three displays and headless screenshots. On real monitors and the GPU path it has only run on the maintainer's own computer, with test builds, and it has not been checked in a right-to-left language yet.
- **Not in Workspaces yet:** live miniatures of hidden activities (the Overview shows frames with each app's icon), real frosted glass over Linux apps on the GPU path, and a different activity on each monitor.
- **The wallpaper slideshow** was checked on test displays only, not on real monitors or the GPU path.
- **The first-start chooser** is covered by automated tests in all three desktops, but hasn't been seen yet on a real first start.
- **A theme you build yourself** runs only on a development build of LordOS for now: a release build loads only code listed in LordOS's signed manifest.
- **Luna** and app skins were checked with automated tests and headless screenshots, in light and dark; not yet in a real session. Every native app that runs in the desktop's process can be skinned; Mail and Calendar, which run as isolated processes, take only the colours.
