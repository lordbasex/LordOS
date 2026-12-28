# How to build a LordOS appearance (theme)

This guide is for a React developer who has never seen LordOS. It explains what a theme is, what it
must provide, the SDK pieces it builds on, how it is built and loaded, and what to check before
sharing it. Everything here is checked against the current code; file references point to where
each piece lives. A small working starting point is in [`examples/theme-minimal/`](../examples/theme-minimal/).

Read first, if you can: [`themes/README.md`](../themes/README.md) (the short reference: components,
events and the supported style subset), [DESIGN.md](DESIGN.md) (tokens and the shared controls),
[LAYERS.md](LAYERS.md) (stacking order) and [WINDOWS.md](WINDOWS.md) (moving and resizing).

> **A theme you make runs on a normal LordOS as a community theme** (since 0.8.9.6.3): package its
> source as a `.zip` and install it from Settings → Appearance → Install from a File… LordOS checks it, builds it
> itself and runs it with a restricted API ([Community themes](#6-community-themes-installed-from-a-file)). Copying a
> built bundle next to LordOS's own themes still only works on a development build
> ([Verified code](#verified-code-what-happens-to-a-theme-that-lordos-did-not-sign)).

## 1. What a theme is

A theme is **the whole desktop, written in React**: wallpaper, menu bar or taskbar, Dock, app
launcher, panels, menus and every window frame. It is not a style sheet and it does not run in a web
engine. `lord-server` (the display server and Wayland compositor, in C) evaluates the theme's bundle
with QuickJS; a React reconciler (`runtime/index.js`) turns the tree into native nodes
(`lord.setStyle`, `appendChild`…) that `lord-server` lays out (flexbox) and paints itself, on the
CPU or the GPU. So you write ordinary function components with hooks, but with `<View>`, `<Text>`,
`<Image>` instead of DOM elements, and a CSS subset as React Native-style style objects
(`themes/README.md`, "Supported styles").

**What the SDK (`@lordos/sdk`, `sdk/`) gives a theme:**

- the native components and events (`View`, `Text`, `Image`, `Terminal`, `addListener`, gestures);
- the window manager: the window list, open/focus/minimize/maximize/snap, the work area, moving and
  resizing done in C (`sdk/windows.js`, `sdk/windowshell.jsx`);
- `AppHost`, which draws an app inside a window; the native apps themselves come from `apps/`
  (`@lordos/apps`) and Linux (Wayland and X11) windows arrive on their own (`sdk/wayland.js`);
- the token contract and the shared controls apps use (`ThemeProvider`, `useTheme`,
  `sdk/theme.js`, `sdk/components.jsx`, `sdk/controls.jsx`);
- the layers that order everything above the windows (`Layer`, `Overlay`, `sdk/layers.js`);
- the models behind the desktop pieces, without their look: the Dock and taskbar (`sdk/dock.js`),
  app menus and the Window menu (`useAppMenus`, `appMenuItems`, `windowMenuItems`), notifications,
  status items, search, sound, battery, Bluetooth, Night Light, displays, the clock, translations;
- the surfaces that look the same in every theme, placed by `startShell`: search, notification
  banners, permission and keyring prompts, the file chooser, the print dialog, the input method's
  candidate window, fullscreen and picture-in-picture windows.

**What the theme must provide:** the colors and shapes (tokens), the window frame, the desktop
around the windows (bars, Dock, launcher, panels), where menus open, and the keyboard shortcuts of
its own layout (for example what the Super key alone does).

**The built-in themes are the references:**

| Theme | Folder | Layout |
|---|---|---|
| Flow | `themes/default` | menu bar on top (with the app's menus), magnifying Dock, app launcher, Control Center |
| Classic | `themes/classic` | taskbar (bottom, top or a side), start menu with search, quick settings, notification panel, menus in each window, snapping and the SDK's Overview |
| Workspaces (since 0.8.9) | `themes/workspaces` | activities (desktops with an icon, a colour, pinned apps and a layout per display), a Context Spine, group frames with static tiling, its own Search panel and Control Center, menus in each window, three effects styles ([WORKSPACES.md](WORKSPACES.md)) |
| Luna (since 0.8.9.6.2) | `themes/luna` | a tribute to the desktops of 2001: glossy blue title bars with rounded tops, a green start button on a blue taskbar with quick launch and a button per window; the demo of [style packs and app skins](#style-packs-and-app-skins): its own icons, pointers, sounds and font, and Files as that era's explorer |

Celeste (since 0.8.9.5; official in 0.8.9.6.2) left LordOS in 0.8.9.6.3: it is a community theme by u/ExcuseOutside4981,
adapted for LordOS by the LordOS team, in [LordOS-themes-community](https://github.com/lordbasex/LordOS-themes-community),
installed from a file like any other ("Community themes" below); a person who used it gets Flow after the update and
one notification saying so.

`themes/greeter` is the login and lock screen: it is a separate program, not a desktop theme (see
[The login and lock screen](#the-login-and-lock-screen-are-not-your-theme)).

**Switching.** The user switches themes live from **Settings → Appearance → Desktop style**, which
since 0.8.5 lists every installed theme (the only place to choose one). It is a gallery
(`apps/settings/ThemeGallery.jsx`, with its pure parts in `sdk/themegallery.js`): a search field
(name, description, author and id, without accents), the filters All / Official / Community /
Installed and a grid of cards that wraps with the window; the arrow keys move over the cards and
Enter opens one. The official themes come first (Flow, Classic, then by name), then the
community ones by name; a theme with `"hidden": true` in its `theme.json` is not listed. A card opens
the theme's page: a larger picture, its description, author, license and version, its own options
and **Apply**. A theme that couldn't start in this session (lord-server went back to the one before,
`ui.theme_failed` and `ui.theme_failed_why`, read by `lord.themes.list` as `failed` and `failedWhy`)
says "Couldn't start — back on ‹the theme in use›" with **Report**, which opens the GitHub bug form in
the browser with the theme's id and the error filled in; nothing is sent until the person submits it
there. Switching happens live, in the same session: it never logs out. `lord.themes.use`
(`server/src/ui/js_sys.c`) first reads the new bundle through the verified-code check while the running theme still
runs (`js_theme_prepare` in `server/src/ui/js.c`); a refused or unreadable bundle is answered with `false` at once,
nothing is discarded, the choice goes back to the theme in use and a notification says the style couldn't be applied
(`sdk/themeswitch.jsx`). When it is accepted, `themes.use` (`sdk/index.js`) puts up a short overlay over the whole
desktop ("Changing to ‹name›…", with a ring), `lord-server` draws two more frames so it is on screen, and then
`switch_theme` (`server/src/main.c`) discards the JavaScript context and starts the new one from exactly the bytes
that were checked (`js_init_prepared`); the new theme's first frame replaces the overlay. The LordOS app windows that
were open (the last 8, and every one that carries or holds unsaved work) reopen in the new theme with their frames, and
Linux windows stay connected and get the new frame; so do isolated apps' windows, whose processes are their own.
**Unsaved work** (QA Round 12 TL-1): before anything changes, `themes.use` asks every LordOS app window what it
registered with `wm.setUnsavedWork(id, { dirty, carry })` (or `useUnsavedWork(dirty, carry)`; never a close guard,
which may ask the person or close a Linux app). A window whose `carry()` returns a state gets it back in the new
theme from `takeCarried(id)` (the Text Editor's tabs, unsaved text included, still unsaved;
`apps/editor/carrymodel.js`); the states stay in lord-server's memory, never in a file (`lord.themes.keepCarry` before
`lord.themes.use`), and are emptied 15 s after the new context started, so the old theme can read it again if the new one
fails at its start (`sdk/themecarrymodel.js`, at most 10 M characters; a watchdog fallback later carries nothing). Stores that save
a moment after the last change register `onBeforeThemeSwitch(fn)` and write first (Notes). A window that is `dirty()`
but can't carry (Databases' pending changes and query text not run, a PDF form's password field; PDF annotations and
Photos edits carry since the TL-1 follow-up) makes `themes.use` answer `false` with
nothing changed; Settings asks first with `themes.unsavedWork()` and lists those apps in "Unsaved changes in open apps",
whose **Switch anyway** (destructive, final, person-only) calls `themes.use(id, { discard: true })`.
Closing such a window is a separate question: an app makes it ask "Save changes?" with
`useUnsavedClose(dirty, { name, saveLabel, onSave })`, the same `dirty()` and its own save (PDF Viewer, Photos; QA
0.8.10.2 RC1-07). Windows that `lord-server` keeps connected (Linux, Android, isolated apps) keep their minimized state
across a switch (`settings.themeMinimized`, RC1-06).
If the new theme throws while it starts, `lord-server` starts the theme that was running again from the bytes
verified when it was loaded (`js_init_previous`), not from its file, which a package update may have replaced under
the session; its `startShell()` puts the choice back and shows the same notification. The choice is stored as
`theme` in `~/.config/lordos/settings.json`. `server/tests/theme_switch_headless.sh` switches round the four desktops
in one headless session with a Wayland client connected.

How a session starts: `lord-sessiond` always starts `lord-server` with
`--theme <LordOS folder>/themes/default/theme.bundle.js` (`server/src/remote/sessiond.c`,
`sess.c`), and `lord-server` starts the theme the user chose instead (`chosen_theme` in `server/src/main.c` reads
`theme` from the settings), so no theme is loaded only to switch; if the default one did start anyway, its
`startShell()` switches to the chosen one. If the chosen theme can't be loaded, the session starts in the default
theme (then Classic, then the recovery screen) and its `startShell()` puts the choice back and says why.

## 2. Anatomy of a theme

```
themes/<id>/
  theme.json       name, description, hidden, community, author, license, version, sketch, options…
  index.jsx        the entry point: puts the desktop together, ends with startShell(<App />)
  tokens.js        the colors and shapes (by convention; the bundled themes use makeTheme())
  components/      the frame, bars, Dock, menus… (by convention)
  assets/          images the theme loads (<Image src="assets/…">)
  theme.bundle.js  the build output (generated)
```

The theme's **id is its folder name**: letters, digits, `-` and `_`, at most 64 characters
(`valid_id` in `js_sys.c`). A folder is listed as a theme when it holds a readable
`theme.bundle.js`.

### `theme.json`

```json
{ "name": "Minimal", "description": "One sentence for Settings.", "hidden": false }
```

- `name` and `description` are what Settings shows, unless the `shell` catalog has
  `shell.theme.<id>.name` / `shell.theme.<id>.description` (the bundled themes translate theirs
  that way; `themes.list` in `sdk/index.js`). A missing or invalid `theme.json` shows the id.
- `hidden: true` keeps it out of Settings (the login screen uses it).
- The name is the theme's own, never "Lord …" (`tools/brand-check.mjs` refuses one, in `theme.json` and in every
  language's `shell.theme.<id>.name`), and `author` names a real person or project (with `email` and `organization`
  when there is one: the official themes say Federico Pereira, fpereira@iperfex.com, IPERFEX). The official themes
  are developed in LordOS-themes-official (called LordOS-themes until 2026-11-28) and synced into `themes/`
  (`themes/README.md`).
- It is read as text of at most 4 KB. It is data, not code, so it is not in the code manifest.
- (0.8.9) Three optional fields for Settings, which knows only Flow and Classic by id. `sdk/thememeta.js`
  checks them and drops anything else (labels must be `shell.*` locale keys or, from 0.8.9.6.2, keys of the theme's
  own namespace `theme-<id>`, see [Translations](#translations); values short plain strings):
  - `"sketch": { "rail": true, "pills": true, "frame": true }` (also `menubar`, `dock`, `taskbar`): the drawn picture
    in Appearance → Desktop style.
  - `"options": [{ "key", "label", "hint", "choices": [[value, label], …] | "toggle": true, "default" }]`: the theme's
    own choices, shown under Desktop style and on Desktop & Dock while it is the current theme, stored in
    `settings.themeOptions[<theme id>][key]`; read them with `themeOptionValue` (`@lordos/sdk`).
  - `"desktopArrows": true`: the Desktops section offers Settings → Keyboard's ⌃-arrows switch, as for Flow
    (the theme then uses `flowDesktopKeys` and `flowGrabs()`).
  - `"wallpaper": { "id": "<wallpaper id>", "slideshow": true }`: (0.8.9.6.3) the theme's own picture, shown while the
    person hasn't chosen one: a built-in picture's id (`lumo-celestial`) or a picture of the wallpaper catalog
    (`abstract-07-paper-hills`, which shows once Settings → Wallpaper has downloaded it). The SDK makes it the default of
    `findWallpaper` and `wallpaperIdFor` (`themeDefaultWallpaper`), so the theme needs no code for it; a choice of the
    person's always wins. `"default"` is its old name (0.8.9 to 0.8.9.6.2). Every official theme names one (Flow
    `lumo-celestial`, Classic `royal-waves`, Workspaces `cyberpunk-panorama`, Luna `abstract-07-paper-hills`).
    `"slideshow": true` turns on Settings → Wallpaper's slideshow; the theme then draws `<SlideshowWallpapers list
    displays onContextMenu>` in place of its still pictures while `slideshowPrefs(settings).on` (Workspaces and, since
    0.8.10.3, Flow).

  - `"mode": "light"` or `"dark"`: (0.8.9.6.3) the mode the theme starts in. When the person switches to it,
    `themes.use` brings back the mode they last used in that theme, and only when they never used it uses this one;
    the theme they leave keeps its mode for next time (`themeModePatch` in `sdk/thememeta.js`, `settings.themeModes`).
    With Settings → Appearance → Mode → Automatic nothing changes. Luna declares `"light"`.

  Workspaces' `theme.json` uses the first three.
- (0.8.9.6.3) `"supports"`: which of LordOS's own appearance settings the theme follows. A style's General and Windows
  tabs (Settings → Appearance → Style settings) and Desktop & Dock show only these, so a switch never sits there doing
  nothing (Meridian's title bar has one height: "Window buttons: Small / Normal / Large / Extra large" isn't offered for it).
  `cleanThemeMeta` keeps the known names in this order and drops the rest (`themeSupports`, `sdk/thememeta.js`;
  `server/tests/theme_supports_test.mjs`); lord-themec refuses anything but a list of names and warns about a name it
  doesn't know (a theme made for a newer LordOS still installs). List only what the code does:

  | Name | Settings shows | The theme's code |
  |---|---|---|
  | `accent` | Accent color (General) | its colours come from `settings.accent` (the shared names `azul`, `violeta`, …) |
  | `transparency` | Transparency (General) | `settings.effects === false` makes its surfaces opaque |
  | `windowButtonSize` | Window buttons Small / Normal / Large / Extra large and Title bar height (Windows) | its title bar, buttons and hit areas use `useWindowButtons().px`, and `configureWindows`' chrome `titleBarPx(TITLE_H)`. Since 0.8.10 `px(TITLE_H)` (the same number the chrome gives `titleBarPx`) is the bar's height now: 24 px at Small, or what Title bar height says, down to 20 px. Keep each button's box inside the bar (`useWindowButtons().fit(n)`; a button drawn as tall as the bar uses the bar's height) and use `font(n)` for the title, one notch smaller at Small |
  | `windowButtonSide` | Title bars → Window buttons (Desktop & Dock) | its buttons use `useWindowButtons().order` and `atStart` |
  | `windowMenuTiling` | Show tiling options in the window menu and (0.8.10) Tiling menu on the maximize button (Windows) | its window menu is `windowMenuItems(id)`. The official themes also put the SDK's `<MaximizeHover win={w} />` inside their maximize button (`sdk/maximizemenu.jsx`: resting the pointer, a long press or a right click opens the tiling menu, a plain click stays the theme's own). A community theme doesn't have it: `MaximizeHover` is not in the theme API (`sdk/themeapi.js`), and its window menu keeps offering the same choices |
  | `snap` | Snap windows to the edges (Desktop & Dock) | `configureWindows({ …, snap: true })` and a `snapPreview` |
  | `browserTabs` | Browsers: tabs in the title bar (Windows) | a window with `win.args.csd` gets only its `<AppHost>` |
  | `dock` | Dock position, size, magnification, hiding, recent apps, Reset (Desktop & Dock) | Flow's Dock, following `dockPrefs` |
  | `taskbar` | Taskbar position and alignment (Desktop & Dock) | Classic's taskbar, following `taskbarPosition`, `taskbarAlign` |
  | `menuBar` | Menu Bar items (Desktop & Dock) | its bar follows `menuBarPrefs` |
  | `controlCenter` | Control Center items (Desktop & Dock) | its Control Center follows `menuBarPrefs`' `cc*` |
  | `barOpacity` | Bar opacity, usual look under a window, bar text (Desktop & Dock → Menu Bar, 0.8.10) | its bar draws with `barSurface(base, barLookPrefs(settings), { effects, covered })` |
  | `dockMinimized` | Show minimized windows in their own section (Desktop & Dock, 0.8.10) | its Dock adds `minimizedSection(entries, dockPrefs(s).dockMinimized)` before the Trash |
  | `dockClickMinimize` | Minimize on click (Desktop & Dock, since 0.8.10.3, #427) | a click on its Dock or taskbar item calls `dockActivate(entry)`; the SDK minimizes and brings back, nothing more to draw |
  | `fullscreenDesktops` | Full screen in its own desktop (Desktop & Dock → Desktops, 0.8.10; official themes only for now) | its bars hide over a full-screen desktop and come back at their edge: `useFullscreenBars()` passed to `useEdgeReveal` (Flow), or the bar wrapped in `<FullscreenEdge display edge size show>` (Classic, Luna) |
  | `accentCustom` | Accent color's "+" swatch: a colour of one's own from a picker or a hex code (General, 0.8.10.3, #481) | the apps get it through the SDK's `ThemeProvider`. An official theme's own chrome gets it when its tokens go through `themeStyleTokens(tokens, settings)` (Flow, Classic: `themeStyleTokens(makeTheme(s), s)`); a community theme reads `settings.accentCustom` (`'#rrggbb'` or null). A preset clears it: an official theme's picker writes `accentPresetPatch(name)`, and a community theme's write of `accent` clears it by itself |
  | `focusBorder` | Accent border on the active window, and its width (Windows, 0.8.10.3, #481; off by default) | nothing: the SDK's `WindowShell` draws it around every window it frames, Linux windows included, just outside the frame (just inside when maximized or snapped) |
  | `widgetColor` | Widgets color (General, 0.8.10.3, #481), and Color in each desktop widget's right-click menu | nothing: the SDK's desktop widgets (`<DesktopWidgets />`) tint their cards |
  | `windowMenu` | (no row: a behaviour, 0.8.9.6.3) | it opens the SDK's window menu for every window, so a Linux app gets no LordOS menu row (below) |

  Always shown, whatever the theme says (`UNIVERSAL_SETTINGS`): the mode (every app gets it; its cards stay in the
  General tab), Reduce motion and the scroll bars (the SDK's controls), the wallpaper, ❖ + drag (lord-server moves the
  window) and the desktops. **A theme without the field** (every community theme made before 0.8.9.6.3, and a style of
  the catalog that isn't installed here) gets only those, and the tab says "‹Style› doesn't say which of LordOS's
  settings it follows"; one that leaves names out gets "‹Style› doesn't use some of LordOS's settings". An older
  LordOS ignores the field and shows everything, so no `minLordOS` is needed for it. Flow and Classic keep their own
  Desktop & Dock pages (by id) and declare what those pages offer. What each official theme declares (checked in its
  code; `theme_supports_test.mjs` holds the lists):

  **Window buttons Left / Right (`windowButtonSide`, `"windowButtonsDefault"`).** With `windowButtonSide`, the person
  picks the side of the close, minimize and maximize buttons **per style** in Style settings → Windows (and in Desktop &
  Dock → Title bars for the style in use): `settings.windowButtonsByTheme[<theme id>]`, `"left"` or `"right"`, the
  screen's sides in every language (`sdk/windowbuttons.js` `windowButtonsFor`, `windowButtonsSidePatch`). A style the
  person never chose for keeps 0.8.8.7's one choice for every style (`settings.windowButtons`), else its own place:
  `theme.json` `"windowButtonsDefault": "left"` or `"right"` (lord-themec refuses another value), mirrored in a
  right-to-left language as the frames always were, else the side the theme's code passes to `useWindowButtons()`.
  `useWindowButtons()` gives the frame `atStart` (first in the title bar's row; the engine mirrors the row right to left)
  and `order`; every official frame already lays its title out from them (Flow centres it; Classic, Workspaces and Luna
  put icon and title on the other side). The same side goes to Linux apps that draw their own title bar and to
  Chromium, Brave and Firefox with their tabs in it, through the settings portal's GTK `button-layout`
  (`sdk/theme.js`). A theme that doesn't declare `windowButtonSide` always gets its own place, and Settings offers no
  choice (`sdk/runningtheme.js`). Defaults: Flow `left`; Classic, Workspaces and Luna `right`; Celeste `left`,
  Meridian `right`.

  **Linux apps: one menu bar (`windowMenu`, `"windowMenu"`; 0.8.9.6.3).** A Linux app (GTK, Qt, Electron, XWayland,
  Flatpak or .deb: every window of the Wayland server that isn't LordOS's own, `ownMenusWindow`) has its own menus. A
  theme that declares `windowMenu` gets no LordOS menu row under such a window's title bar: `useMenusWithSpeech` leaves
  LordOS's Edit menu (Speech, a web app's editing) out for it, so a strip built from it is empty, and
  `useLinuxMenuRow(win)` says whether the row shows (sdk/linuxmenurow.js). What the row offered moves to the **window
  menu**, `systemMenuItems(id, { flavor, extra, desktops })` (sdk/windowmenu.js; its order is
  `sdk/windowmenumodel.js` `windowMenuModel`, tested by `server/tests/window_menu_model_test.mjs`):

  - `flavor: 'windows'`: Restore, Move, Size, Minimize, Maximize │ Snap ›, Move to another display ›, Move to Desktop ›,
    the theme's `extra` rows, Always on Top │ Speech ›, Show LordOS's menu row in this app │ Close Alt+F4.
  - `flavor: 'mac'` (Flow's menu-bar Window menu): Minimize, Zoom, Move, Size │ Tiling ›, Move to ‹display› (or ›),
    Move to Desktop ›, extra, Always on Top │ Speech ›, the row checkbox │ Close Window.

  Move and Size work from the keyboard (the arrows, Shift for small steps, Enter keeps, Escape puts it back:
  `startKeyMove`). The checkbox is per app (`settings.linuxMenuRow[<launcher key>]`). The theme draws
  `win.windowMenu` (`{ x, y, keys }`) for **every** window with `systemMenuItems` and opens it with
  `openWindowMenu(win.id, { x, y })` from its openers; `"windowMenu"` in `theme.json` names them:

  ```json
  "supports": [..., "windowMenu"],
  "windowMenu": { "opener": ["icon", "titlebarRightClick", "altSpace"], "linuxMenuRow": false }
  ```

  `opener`: `icon` (the app's icon in the title bar; a Linux app's shows a small ▾), `titlebarRightClick`, `altSpace`,
  `button` (a button of the theme's own: Workspaces' ⋯, Meridian's ≡) and `menuBar` (a global bar's Window menu).
  Without `opener`, `icon`, `titlebarRightClick` and `altSpace`. `"linuxMenuRow": true` keeps the row for Linux apps
  anyway. **Alt+Space** opens the focused window's menu in every theme (lord-server keeps it from a Linux app in every
  key table, `server/src/wl/keygrab.c`; the Terminal keeps it for its programs), and a window with its own title bar
  asks for it at a point (`xdg_toplevel.show_window_menu`, `w.windowMenu`). A theme that doesn't declare `windowMenu`
  keeps the row as before; Alt+Space on one of its framed windows opens the SDK's own menu over it
  (`sdk/windowmenuui.jsx` `WindowMenuFallback`, `windowMenuRoute`). LordOS's own apps and web apps keep their menus.
  lord-themec warns about an unknown opener or key, and about `"windowMenu"` without the `supports` name.

  | Theme | Openers |
  |---|---|
  | Flow | `menuBar` (the app's name and one Window menu, no Help, in the menu bar), `titlebarRightClick`, `altSpace` |
  | Classic | `icon` (Windows' system menu, as a click on the title bar's icon), `titlebarRightClick`, `altSpace` |
  | Workspaces | `icon` and `button` (⋯ beside the window buttons, for a Linux app), `titlebarRightClick`, `altSpace`; extra rows: Tile or Float, Move to another activity ›, Move to group ›, Snap window…, Pin to this activity |
  | Luna | `icon` (a double click on it closes the window, as in 2001), `titlebarRightClick`, `altSpace` |
  | Celeste (community 1.1.0) | `icon` (a Linux app's, with ▾, away from the lights), `titlebarRightClick`, `altSpace` |
  | Meridian (community 1.2.0) | `button` (the island's ≡ shows the window menu for a Linux app), `titlebarRightClick`, `altSpace` |

  | Theme | `supports` |
  |---|---|
  | Flow | accent, transparency, windowButtonSize, windowButtonSide, windowMenuTiling, snap, browserTabs, dock, menuBar, controlCenter, windowMenu |
  | Classic | accent, transparency, windowButtonSize, windowButtonSide, windowMenuTiling, snap, browserTabs, taskbar, menuBar, windowMenu |
  | Workspaces | accent, transparency, windowButtonSize, windowButtonSide, windowMenuTiling, snap, browserTabs, windowMenu |
  | Luna | accent, windowButtonSize, windowButtonSide, windowMenuTiling, snap, browserTabs, windowMenu (always opaque: `effects: false`) |
  | Celeste (community 1.1.0) | accent, transparency, windowButtonSize, windowButtonSide, windowMenuTiling, snap, browserTabs, windowMenu |
  | Meridian (community 1.2.0) | transparency, windowButtonSide, windowMenuTiling, browserTabs, windowMenu (its accent is its own option) |
- Five optional fields that Settings → Appearance shows on the theme's card and page (checked by
  `cleanThemeMeta` in `sdk/thememeta.js`; an invalid value is dropped):

  | Field | Value | Shown as |
  |---|---|---|
  | `community` | `true` for a theme LordOS didn't make | the badge **"Community · unofficial"**, the Community filter, and a note that LordOS didn't make or review it |
  | `author` | plain text, one line, at most 80 characters, no control or bidi-override characters | the author; missing, invalid or the placeholder `"author pending"` reads **"Unknown author"** |
  | `license` | an SPDX expression: `"MIT"`, `"GPL-3.0-or-later"`, `"MIT OR Apache-2.0"` (up to four terms joined by `OR`, `AND` or `WITH`) | the license; missing reads "Not stated" |
  | `version` | `1`, `1.2`, `1.2.3` or `1.2.3.4`, with an optional `-beta.1` or `+build` suffix | "Version 1.2.3" |
  | `minLordOS` | (0.8.9.6.2) the oldest LordOS release it runs on: `"0.8.9.6.2"` (two to six numbers, no suffix) | on an older release, "Needs LordOS 0.8.9.6.2" on the card and "Needs LordOS 0.8.9.6.2 or later" instead of Apply; `themes.use` refuses it with a notification |
  | `email` (0.8.9.6.2) | the author's address, one `local@domain.tld`, at most 120 characters | an "Email" row on the theme's page, as text (never opened by itself) |
  | `organization` (0.8.9.6.2) | plain text, one line, at most 60 characters, the same rules as `author` | an "Organization" row on the theme's page |

  Luna declares its author, email and organization (it is official, so its license and version are LordOS's).
  The other official themes (no `community: true`) declare none of them: Settings shows LordOS as their author, MIT as
  their license and the release's version as theirs. A community theme should declare all five:

  ```json
  { "name": "Aurora", "description": "Soft colors and a floating dock.",
    "community": true, "author": "Ana Pérez", "license": "MIT", "version": "1.0.0", "minLordOS": "0.8.9.6.2",
    "sketch": { "dock": true, "menubar": true },
    "supports": ["accent", "transparency", "windowButtonSize", "windowButtonSide", "windowMenuTiling", "snap", "browserTabs"] }
  ```

  `community` is the author's own statement for now: an installed community theme still needs its bundle in the
  code manifest to run (below). From stage 2 of the themes plan, a theme installed from a file is a community
  theme whatever it says.
  Credit any work a community theme was inspired by in its own `PROVENANCE.md` (Celeste's, in LordOS-themes-community,
  is an example).

### `tokens.js`: the contract with the apps

Every app reads its colors with `useTheme()` (`sdk/theme.js`), so it looks right in any theme. The
theme passes its tokens to `<ThemeProvider tokens={…}>`; whatever it leaves out falls back to
`DEFAULT_TOKENS` (Flow's dark colors), and its own extra keys pass through untouched. Isolated
apps (their own processes) receive the same tokens through the broker, and Linux apps get the mode,
the accent and the title-bar button order through the settings portal (`publishTokens` and
`syncPortal` in `sdk/theme.js`). So the tokens must be plain JSON values (no functions).

**Base tokens (required in practice: apps use all of them):**

| Token | Meaning | Used by |
|---|---|---|
| `mode` | `'dark'` or `'light'`: apps pick icons, shadows and contrast from it | 67 places in `apps/` |
| `accent` | the accent color (`#rrggbb`): selection, focus, toggles, primary buttons | 118 |
| `text` | primary text | 281 |
| `textDim` | secondary text: labels, hints, captions | 446 |
| `windowBg` | the window's content background | 28 |
| `sidebarBg` | sidebars and secondary panes | 17 |
| `separator` | hairlines and borders between areas (usually a translucent `rgba`) | 101 |
| `hover` | the fill of a hovered row or button (translucent) | 18 |
| `control` | neutral control fills (buttons, tracks, segmented controls) | 44 |
| `inputBg` | text fields | the SDK's `TextInput`, `SearchField` |

(The counts are uses of `t.<token>` in `apps/**/*.jsx` on 2026-10-26.)

**Optional tokens apps and the SDK read:**

- `accents`: a map name → color. Settings → Appearance shows these swatches and stores the chosen
  *name* (`settings.accent`). Use the same names as the bundled themes (`azul`, `violeta`, `rosa`,
  `naranja`, `verde`, `grafito`) so the user's choice survives a switch; `syncPortal` maps them to
  the portal's accent names.
- `wallpapers`: `[{ id, nameKey, name, src, thumb?, category?, variants? }]` for Settings →
  Wallpaper; `lordosWallpapers` from the SDK is the LordOS collection
  (`assets/wallpapers/README.md`).
- Shape tokens for the shared controls: `controlRadius`, `controlRadiusSmall`, `groupRadius`,
  `menuRadius`, `menuItemRadius`, `menuHighlight` (`'accent'`|`'subtle'`), `selection`
  (`'fill'`|`'indicator'`), `inputFocus` (`'ring'`|`'underline'`), `buttonBorder`, `popupBg`, `focusRing`. They
  restyle `Button`, `TextInput`, `GroupBox`, `SidebarItem`, menus… in every app without touching
  the apps ([DESIGN.md](DESIGN.md#theme-tokens-for-the-shared-controls)).
- Scroll bars: `scrollThumb`, `scrollThumbHover`, `scrollRadius`, `scrollThumbBorder`.
- `gtkButtons`: the GTK title-bar button order sent to Linux apps (`':minimize,maximize,close'` for
  buttons on the right; by default `'close,minimize,maximize:'`). It is used while Settings → Desktop &
  Dock → Title bars → Window buttons is Automatic; Left or Right override it.
- Window buttons: a theme's frame asks `useWindowButtons(themeStart)` (from `@lordos/sdk`; `themeStart` is
  where the theme puts them by itself) and draws its buttons first in the title bar's row when `atStart`,
  in the returned `order` (`'close'`, `'minimize'`, `'maximize'`, close always nearest the corner). Left
  and Right are the screen's sides in every language; Automatic follows the reading direction (#58).
- `radius`: a general corner radius (default 8).
- Richer tokens (0.8.9.6.2, part 4 of the community-themes plan; all plain JSON, `null` keeps LordOS's flat look):
  `toolbarBg` (the apps' toolbars: a colour or a two-stop `linear-gradient`, the toolbar "texture"), `buttonBg` (neutral
  buttons' fill), `bevel: { light, dark }` (neutral buttons drawn raised, an active toolbar button sunken) and
  `stateBorders: { normal, hover, pressed, disabled, toolbar }` (the border of buttons and toolbar buttons per state;
  `toolbar` is a toolbar button at rest). `Button`, `Toolbar` and `ToolbarButton` read them (`sdk/components.jsx`,
  `sdk/controls.jsx`; `stateBorder` and `bevelStyle` in `sdk/theme.js`), so every app gets the look without a change.
  The engine's gradients have two stops: a `linear-gradient` with more uses its first and last colours.

`ThemeProvider` adds two tokens from the user's settings: `scrollBars` and `reduceMotion`. The
user's choices that a theme turns into tokens itself are in `settings` (`sdk/settings.js`): `mode`,
`accent` (a name), `effects` (transparency with blur), `wallpaper`. Both bundled themes do it with a
`makeTheme({ mode, accent, effects })` in `tokens.js`, called on every render with
`useSettings()`, so a change in Settings → Appearance applies at once.

### `index.jsx`: what it does and how the shell starts it

There is no exported component: `index.jsx` is a script that runs once when the bundle is
evaluated. The order the bundled themes follow:

```jsx
import { startShell, configureWindows, ThemeProvider, useSettings, useWindows, getApp, Layer } from '@lordos/sdk';
import { apps } from '@lordos/apps';          // every native app in apps/, added by the build
import { makeTheme } from './tokens.js';

// 1. At module level: the apps, the work area and the frame size (before startShell)
configureWindows({ apps, workArea: (d) => areaFor(d), chrome: { w: 2, h: TITLE_H + 2 } });

function App() {
  const [s] = useSettings();
  const t = makeTheme(s);
  const { windows, visible, focused } = useWindows();
  return (
    <ThemeProvider tokens={t}>
      {/* wallpaper, <DesktopWidgets layer="below" />, the windows, <DesktopWidgets layer="above" /> */}
      {/* <Layer name="dock">…</Layer>, <Layer name="menubar">…</Layer>, popovers, modals */}
    </ThemeProvider>
  );
}

// 2. Last: the SDK starts the desktop
startShell(<App />);
```

**`configureWindows({ apps, workArea, chrome, snap })`** (`sdk/windows.js`):

- `apps`: always the `apps` from `@lordos/apps`.
- `workArea`: a function `display → { x, y, w, h }`, the free area for windows on that display
  (without the bar and the Dock). Maximize, snapping, new windows and `wm.beginMove`'s top limit use
  it. An object is still accepted and means the main display's area. Call it again when the bar or
  Dock changes (both themes do it in a `useEffect` on the Dock settings and the screen size). A bar
  that hides over a maximized window (Flow's menu bar) doesn't change this area: the theme passes `barStrip`
  (display → `{ edge, size }` or `null`) and the SDK adds the strip to a maximized window's frame alone and says which
  bars are hidden (`useHiddenBars`); `barStrip` is LordOS's own themes' for now, not in the community facade.
- `chrome: { w, h }`: how much the frame adds around the content (borders plus title bar), so a
  Linux window opens at the size it asked for.
- `snap: true`: window snapping (drag to the edges, `wm.snap`, `wm.snapKey`, the `snapPreview`
  store to draw the preview; [WINDOWS.md](WINDOWS.md#snapping-083)). Classic turns it on.

**`startShell(element)`** (`sdk/index.js`): switches to the user's theme if it isn't this one, turns
the layers on, reopens the windows after a theme switch, renders your element inside a root that
remounts on a language change, and adds the SDK's own surfaces in their layers (search,
clipboard and emoji panels, print dialog, notification banners, prompts, Identify displays,
fullscreen windows, the input method). It also starts the background services every theme gets:
alarms, mail and reminder notifications, hardware (Night Light, idle, battery), disk health,
browser video, the network item, and the "modified component" notice.

The window objects (`useWindows()`: `windows` all of them bottom to top, `visible` without
minimized/fullscreen/picture-in-picture, `focused` the id in front) carry `id`, `app`, `title`,
`args`, `x`, `y`, `w`, `h`, `minimized`, `maximized`, `snapped`, `fullscreen`, `pip`, `protected`
and, for Linux windows, `windowMenu`. Use `wm.frame(w)` for the effective geometry (a maximized
window takes the work area), `windowTitle(w)` for the title, `windowIcon(w)` for its icon, and
`getApp(w.id)` for the app (`transparent`, `minSize`, `name`…). The `wm` object has `open`, `close`,
`focus`, `minimize`, `toggleMaximize`, `snap`, `center`, `moveToDisplay`, `arrange`, `move`,
`resize`, `setFrame`, `beginMove`, `beginResize` and more (`sdk/windows.js`).

A session starts on an empty desktop: a theme opens no window of its own at start.

### Window frames

Build every frame on **`<WindowShell win={w} style={…} onMouseDown={() => wm.focus(w.id)}>`**
(`sdk/windowshell.jsx`). It positions the window, marks the node for the C side (`wm.frameRef`), and
adds invisible resize edges on 4 sides and 4 corners (6 px outside, 3 px inside) with their cursors.
Inside it:

- a title bar whose `onMouseDown` calls **`wm.beginMove(w.id)`**. Moving and resizing are then done
  by `lord-server` in C (`server/src/ui/grab.c`): React gets no event per frame, and the moving
  window is painted from a cached layer ([WINDOWS.md](WINDOWS.md)). `beginMove` returns `false` when
  it can't (a maximized window, no button held); Classic then drags out of the maximized place
  in JS with `wm.move`;
- **`<AppHost id={w.id} focused={…} />`** for the content, in a `flex: 1` box;
- no background under the content when `getApp(w.id).transparent` (the Terminal). Such a window has
  nothing behind its border either: draw the border with `solidOver(line, titleBg)` so it stays
  opaque (both themes do). Put **`<SeamCover color={titleBg} below={…} />`** (from `@lordos/sdk`) first in its title
  bar, and in any bar under it: at 125 %, 150 % or 175 % the edges between the border, the bars and the app's first
  row fall inside a pixel, and without it that row lets the desktop through (GitHub #162). `below` reaches past the
  bar into what follows it (the default theme: 2, its 1 px separator and 1 px of the app);
- the title with `windowTitle(w)` (apps change it, for example the Terminal);
- buttons that `stopPropagation()` on mouse down, so pressing them doesn't start a move.

**Linux windows** enter as windows of the internal app `linux` (`sdk/wayland.js`). When
**`w.args.csd`** is true the app draws its own title bar: render only `<WindowShell>` +
`<AppHost>` (with your shadow) and no frame. `args.csd` can change while the window is open (the
browsers' "tabs in the title bar" switch), so decide on every render. Give that shell your frames'
corners (`borderRadius` with `overflow: 'hidden'`; the content is cut to the window's geometry, its shadow is outside
it). A shell with no `borderRadius` of its own gets the radius your own frames were last drawn with (12 before any
was), so it is never square beside them; pass `borderRadius: 0` to keep it square (`sdk/cornermodel.js`). A
maximized or snapped window keeps your style's corners, flush with the screen's edges or not (they clip against the
wallpaper, with no inset): give it the same radius as a placed one. If you still draw it with radius 0, it gets the
radius it had while placed (or your frames'); a style that is square everywhere stays square. Only fullscreen is
square, edge to edge (the SDK draws fullscreen windows). When such an app asks for the
window menu (a right click on its own bar), `w.windowMenu` is `{ x, y }`: draw your window menu there
and call `wm.closeWindowMenu(w.id)` when it closes ([WAYLAND.md](WAYLAND.md)). With `chrome`
declared in `configureWindows`, server-side-decorated windows open at the size they requested.

### Menus

The SDK gives menus as **item lists**; the theme draws them. An item is
`{ label, onClick, hint, disabled, checked, submenu, header }` or `'-'` for a separator.

| Source | What it is |
|---|---|
| `useAppMenus(winId)` | the app's own menus (`[{ label, items }]`, e.g. the Terminal's Shell, Edit, View); `null` if it has none. Isolated apps' menus come through the broker and arrive the same way |
| `appMenuItems(winId)` | the app menu: About *app*, Settings…, Hide, Hide Others, Show All, Quit (`sdk/appcontrol.js`) |
| `windowMenuItems(winId)` | the Window menu, the same in every theme: Minimize, Zoom, Fill, Center, Move & Resize (halves, quarters, thirds, arrangements), Move to *display*, Bring All to Front, the window list (`sdk/windowmenu.js`) |
| `dockMenu(entry)` | a Dock or taskbar item's context menu |
| `trashMenu({ onEmpty })` | the Trash's menu |
| `recentItems(n)`, `storeUpdates()`, `runningApps()`, `forceQuit(key)`, `appGroup(winId)` | for a system menu like Flow's crown menu |

Where they go is the theme's choice: Flow shows the app menus in its top menu bar
(`themes/default/components/MenuBar.jsx`), Classic in a strip under each window's title bar
(`themes/classic/components/Window.jsx`). A theme without either must still give the app's menus a
place, or the apps lose commands. Each bundled theme has its own `components/Menu.jsx` that puts the
menu in the `popover` layer.

### Layers

`zIndex` only orders siblings. Everything above the windows goes into a named **layer**:
`<Layer name="dock|menubar|overlay|popover|modal|notification|tooltip|drag">` (the full order, with
`floating`, `system` and `input` reserved for the SDK, is in `sdk/layers.js` and
[LAYERS.md](LAYERS.md)). The layer, not the tree, decides what is drawn and clicked on top, so a menu
is never under the Dock. A popover anchored to a control is `<Overlay anchor={ref} onClose={…}>`.
While something is in `overlay`, `modal` or `system`, Linux apps don't get the keyboard; `popover`
keeps it.

### The Dock or taskbar

`sdk/dock.js` is the model; the theme draws it ([DOCK.md](DOCK.md)):

```js
const entries = useDockEntries(['files', DOCK_LAUNCHER, 'terminal', 'settings'], { launcher: { Icon, onOpen }, recents: 0 });
// entry = { id, kind, name, Icon, windows, pinned, running, focused, locked, movable, … }
dockActivate(entry);            // click: launch, or bring up (cycle) its windows
dockMenu(entry);                // context menu items
dock.pin(id, i) · dock.move(id, i) · dock.unpin(id) · dock.reset()
```

Pinned items are typed ids (`app:`, `lpk:`, `desktop:`, `shell:launcher`; `sdk/dockmodel.js`);
Files is always first and the Trash last. `dockPrefs(settings)` gives the user's position, size,
magnification and auto-hide (and `taskbarPosition` for a taskbar). Dragging uses
`beginDockDrag`, `registerDockTarget`, the `dockDrag` and `dockPoof` stores (the theme draws the
drag image and the "poof"). The Trash: `useTrash()`, `openTrash()`, `emptyTrash()` (ask first with
`ConfirmDialog`).

### Panels: launcher, Control Center, quick settings, notifications

There are no ready-made panels in the SDK: each theme draws its own from SDK stores and controls.

- **App launcher / start menu:** `useLauncherApps()` (LordOS apps and installed Linux apps, sorted by
  name, with `name`, `Icon`, `kind`), `launchApp(id)`, `appCategory(app)`, `APP_CATEGORIES`;
  system-wide search results from `searchEverything` (Classic's start menu). Since 0.8.10, the
  grid of all apps, its categories and its own filter box use `useLauncherApps({ grid: true })`: the same list without
  terminal programs (`Terminal=true` entries such as htop and mc, other terminal emulators such as XTerm and Foot;
  `sdk/launchergridmodel.js`) unless the person turns on Settings → Desktop & Dock → App launcher → "Show terminal
  programs in the launcher". Keep the full list for pins, the Dock and `searchEverything`, so a hidden entry still
  opens and the system search still finds it.
- **The person's account:** `useSelfAccount()` (`selfAccount()` outside React) gives their own entry as Settings →
  Users shows it: `name`, `full`, `color` and `image`, the photo's path or `null`; draw `<Image src={image}>` when there
  is one, else initials (Classic's start menu). Official themes only for now.
- **Control Center / quick settings:** `Toggle`, `Slider`, `Segmented`; `useSound`, `sound`,
  `defaultSink`; `useBluetooth`; `useBattery`, `BatteryGlyph`; `nightActive`, `setNightManual`;
  `notifyPrefs`, `dndActive` (Do Not Disturb); `NowPlayingTile`; `useCpuUsage`, `useSystemInfo`;
  `keyboard.label(keyboard.active())`, `keyboard.next()`. See
  `themes/default/components/ControlCenter.jsx` and `themes/classic/components/QuickSettings.jsx`.
- **Status area:** `<StatusItems color={…} />` (items apps register with `registerStatusItem`, such
  as the network item, and since 0.8.9.6.3 the optional clipboard icon, GitHub #288: a theme that draws the items gets it
  with no code of its own; its click handler stops the click, so a tray that opens a panel on a click doesn't open it too) and `<PrivacyIndicators />` (camera, microphone, screen in use). A bar on the side of the
  display passes `vertical` (0.8.9.6.3): the items one under the other, each `height` tall, instead of a row that
  would be wider than the bar (Celeste's rail puts that column in a rounded group).
- **Notifications:** banners are drawn by the SDK (`NotificationBanner`, placed by `startShell`);
  `setBannerPlacement('bottom')` puts them above a bottom taskbar. A notification centre reads
  `notifyHistory` (and `useNotifications()` for what is on screen), with `dismissNotification(id)`
  and `clearNotifyHistory()` (`themes/classic/components/NotificationCenter.jsx`).
- **Search:** the SDK's search panel opens with ❖Space or Ctrl+Space by itself; a button calls
  `spotlight.toggle()` ([SPOTLIGHT.md](SPOTLIGHT.md)).
- **Session:** `session.quit()`, `session.lock()`, `session.switchUser()` (with `session.managed()`),
  `session.restart()`, `session.shutdown()` (60 s confirmations; render `<PowerDialog />` in the
  `modal` layer, inside your `ThemeProvider`, so it takes your colors).
- **Gestures:** `registerGestureActions({ up, down, left, right })` in a `useEffect` (it returns the
  function that removes them; [TRACKPAD.md](TRACKPAD.md)).
- **Desktop widgets:** `<DesktopWidgets layer="below" />` between the wallpaper and the windows and
  `<DesktopWidgets layer="above" />` after them (the Notes app's notes, [NOTES.md](NOTES.md)).

Keyboard shortcuts: a theme passes its own table to `useShortcuts({ grabs, table, onSuperTap })`, and the SDK
adds the common ones (search, clipboard, lock, quit…) and runs them all from one dispatcher, so a key never
also reaches an app ([SHORTCUTS.md](SHORTCUTS.md)). `grabs` names a fixed list of keys kept from Wayland
apps. Mount `<AppSwitcher />` inside the `ThemeProvider` for the app switcher, and open it with
`openSwitcher(modifierBit, back)`.

### The login and lock screen are not your theme

`themes/greeter` is loaded by `lord-sessiond` with `lord-server --greeter`, as the system user
`lordos-greeter`, from a fixed path (`server/src/remote/sessiond.c`). It is also the lock screen
(mode `lock`) and the user switcher. It calls `render()` itself instead of `startShell()`, and it never
sees passwords being checked: it sends them with `lord.greeter.send()` and the root process answers
([SESSIONS.md](SESSIONS.md)). A desktop theme can't replace or restyle it; the first frame of a
boot (the hand-off from the boot splash) is the greeter's, or the default theme's with autologin.

### Right to left

With Arabic or Hebrew the engine flips rows and alignment by itself. Your part
([LANGUAGES.md](LANGUAGES.md)):

- text that follows the language uses `textAlign: 'start'`/`'end'`, never `'left'`/`'right'`;
- use the logical edges (`paddingStart`, `marginInlineEnd`, `insetInlineStart`,
  `borderTopStartRadius`…) instead of physical ones;
- anything positioned from the mouse x (a magnifying Dock) is laid out with `direction: 'ltr'` or
  takes `direction()` into account; drop-down menus open towards the inside (`direction() === 'rtl'`);
- physical things stay physical: Super+Left snaps to the left in any language, and the Dock's
  `left`/`right` positions are screen sides.

### Light, dark, accent, transparency and motion

- Build every color from `mode` (both themes switch the whole palette in `makeTheme`).
- The accent comes as a name (`settings.accent`) mapped through your `accents`.
- `settings.effects === false` means "no transparency": draw opaque bars and `blur: 0`.
- **Reduce motion** (`settings.reduceMotion`, also `useTheme().reduceMotion`): skip decorative
  animation (both themes skip the Dock's "poof" when an item is removed, Flow also the Dock's
  reorder glide; `ScrollView` stops fading).

### Several displays

Use `screenDisplays()` (`[{ id, name, x, y, w, h, scale, main }]`), `mainDisplay()`,
`displayAt(x, y)`, `displayFor(rect)` and `screen.mirror` ([DISPLAYS.md](DISPLAYS.md#the-theme-and-the-sdk)).
The bundled themes draw a wallpaper per display at its pixel size
(`wallpaperSrc(w, d.w * d.scale / 100, d.h * d.scale / 100)`), and put the Dock on the main display.
Flow draws a menu bar on every display (`<MenuBars>` in `themes/default/components/MenuBar.jsx`;
off with `settings.menuBarAllDisplays === false`, read it with `menuBarEveryDisplay(settings)`):
`barDisplays`, `hasBar`, `activeBarId`, `pinBar` and `panelLeft` (`sdk/menubarmodel.js`) say which
displays get a bar, which work areas reserve it, which bar has the app's menus lit and where a panel
opens; with `settings.menuBar.hide` (Flow's "Hide the menu bar when a window is maximized"), `useHiddenBars()` says
which bars are hidden now and `useEdgeReveal` (`sdk/barreveal.js`) brings one back at its edge ([DOCK.md](DOCK.md#the-menu-bar-over-a-maximized-window)); `sharedTicker` (`sdk/ticker.js`) gives every bar's clock one timer; `spotlight.toggle(display)`
opens Search on that display. Classic draws a taskbar on every display under the same setting
(`themes/classic/placement.js`; each bar registers its own `registerDockTarget`, and a drop goes to the first
bar that is hit). Your `workArea` function receives each display; `workAreaOf(d)` and
`pointerWorkArea()` read it back. New windows open on the display under the pointer, or the one the
user assigned the app to from the Dock. The window list is global: windows are not per display.

### Performance rules

Everything runs on `lord-server`'s main thread, which also composites the screen and serves the
Linux apps. A slow theme makes the whole desktop slow.

- **No React render per frame.** Moving and resizing windows is already in C. To animate, change one
  style with **`lord.setStyle(ref.current.id, 'opacity' | 'rotate' | 'scaleX' | …, value)`** from a timer or
  `requestAnimationFrame` (the `ScrollView` thumb fade in `sdk/components.jsx`, the fans in
  `sdk/cooling.jsx`); stop the loop when the animation ends or the surface is hidden, and don't start
  it with reduce motion. `lord.setStyle` takes the engine's own keys (`rotate` in degrees, `scaleX`,
  `scaleY`), not a CSS `transform` string: an unknown key changes nothing and is logged once.
- **`transform` scale and rotate are cheap**: the subtree is painted once into a cached raster and
  composited (Flow's minimize effect scales a whole window). The raster is freed 30 s after its last use
  (0.8.9.1), so an animation costs its memory only while it runs and shortly after.
- **Blur costs**: `backdropFilter: blur(r)` reads a margin of 2×r around the surface, and any change
  touching it repaints the whole surface ([LAYERS.md](LAYERS.md#blurred-surfaces-and-partial-repaints)).
  Keep blurred surfaces few and small, and turn blur off with `effects: false`.
- **Subscribe narrowly**: `useStore(store, selector)` re-renders only when the selected value changes;
  a clock that renders every second should only re-render its own text.
- **Don't poll** when a store exists (sound, battery, Bluetooth and displays arrive as events).
  Classic's network glyph polls every 5 s; that is the upper bound to aim for.
- The style subset has no CSS animations, dashed borders, skew or 3D (`themes/README.md`). An
  unknown style key is logged as `js: unsupported style '<key>'`, once per key per process (an
  animation that sends it every frame writes one line). After 64 different keys, one more line ends
  with `(further unknown style keys are not logged)` and no others are logged.

### Images, fonts and other files

`<Image src="assets/x.png">` is resolved against the theme's folder; `asset:wallpapers/…` against
LordOS's `assets/`; an absolute path as is (`server/src/ui/js.c`). PNG and JPEG. Text uses the
bundled Inter (400/500/600/700); a style pack can name an installed font for `fontFamily: 'theme'`
([Style packs](#level-1-a-style-pack)). The `.deb` packaging copies only `theme.json`, `theme.bundle.js`
and `assets/` of each theme (`tools/iso/mkdeb.sh`), so keep your files there.

### Translations

Visible text goes through `t('namespace.key')` ([LANGUAGES.md](LANGUAGES.md)); app names through
`appName(app)`, dates and times through `formatDate`/`formatTime`. The bundled themes' strings are in
the `shell` catalog (`assets/locales/<lang>/shell.json`, in every one of the 35 languages). A theme of your own can reuse existing
`shell.*` keys (the example does) or bring its own namespace: `lord.locale.catalog` reads
`<lang>/<namespace>.json` from `~/.local/share/lordos/locales/` first and then LordOS's
`assets/locales/` (`f_locale_catalog` in `js_sys.c`). A missing key shows the key itself. Inside the
LordOS tree, `node tools/i18n-check.mjs` checks every `t()` key in `themes/` against the English
catalog and every language against English.

**A community theme's own namespace (0.8.9.6.2): `theme-<id>`.** A theme that LordOS didn't make keeps its texts in
`theme-<id>` (`themeNamespace` in `sdk/thememeta.js`; its id at most 26 characters), as
`assets/locales/<lang>/theme-<id>.json`: [lordos-theme-kit](https://github.com/lordbasex/lordos-theme-kit) keeps
them as `locales/<lang>.json` in the theme and copies them there when it builds. The theme's code calls
`t('theme-<id>.bar.apps')`; its `theme.json` option labels, hints and choices may use the same keys
(`"label": "theme-aurora.opt.glass"`), never another theme's (they are dropped); and `theme-<id>.theme.name` /
`theme-<id>.theme.description` translate its name and description in Settings. Settings shows those texts through
`themeText`: one line, without control or bidi-override characters, cut with "…" at 48 characters for a name or label,
24 for a choice, 160 for a hint and 240 for a description. Like every text of LordOS, a theme's are in all 35
languages: `node tools/i18n-check.mjs` checks each `theme-<id>.json` like LordOS's own catalogs, and every label in
`themes/*/theme.json` against English. No `.lpk` package may have an id that starts with `theme-`.
## Style packs and app skins

(Since 0.8.9.6.2; part 4 of the community-themes plan, approved on 2026-11-26.) A theme draws the
desktop and gives the apps their colours through tokens. Two more levels let it go further without touching an app's
logic. Both are registered at module level, before `startShell`, and both are the person's to turn off: **Settings →
Appearance → From this style** lists only the parts the style in use brings, each with its own switch
(`settings.themeParts[part] === false`), so someone can keep a theme's frames and use LordOS's icons. The rules are in
`sdk/appskinmodel.js` (node-tested by `server/tests/appskin_test.mjs`), the session side in `sdk/appskins.jsx`. Lord
Luna (`themes/luna`) uses all of it.

### Level 1: a style pack

```jsx
import { registerStylePack } from '@lordos/sdk';
registerStylePack({
  icons: {
    apps: { files: FilesIcon },                     // app icons, by app id
    files: { folder: Folder, text: Page, pdf: Pdf }, // file-type icons: 'folder' and the kinds of sdk/filekinds.js
    toolbar: { back: Back, forward: Fwd, up: Up },   // toolbar icons, by our names (TOOLBAR_ICONS)
  },
  cursors: { fill: '#ffffff', outline: '#000000' },
  sounds: { startup: [[392, 160], [523.25, 160], [783.99, 420]], notify: [[880, 90], [1174.66, 220]], error: [[220, 110]], emptyTrash: [[988, 60]] },
  fonts: { family: 'DejaVu Sans' },
});
```

| Part | What it is | Where it shows |
|---|---|---|
| `icons.apps` | a component `({ size }) => …` or an image the theme carries (`"assets/….png"` or `.svg`, never `..`, an absolute path or a URL), by app id | every native app's icon (`getApp(id).Icon`: the Dock, the taskbar, the launcher, the title bars) |
| `icons.files` | the same, for `folder` and each kind: `text`, `code`, `pdf`, `archive`, `audio`, `video`, `image`, `doc`, `deb`, `lpk`, `other`; and (#303) a special folder's own, `folder-<kind>` for the kinds of `sdk/folderkinds.js` (`folder-home`, `folder-desktop`, `folder-documents`, `folder-downloads`, `folder-music`, `folder-pictures`, `folder-videos`, `folder-templates`, `folder-public`, `folder-cloud`, `folder-machines`, `folder-notes`). Without one, a component `folder` gets `{ size, color, folderKind }` (`folderKind` null for an ordinary folder) and may draw the kind itself | Files and the file dialog (`EntryIcon` in `sdk/fileglyphs.jsx`); thumbnails of pictures and videos stay |
| `icons.toolbar` | the same, for our names: `back`, `forward`, `up`, `newFolder`, `search`, `views`, `icons`, `list`, `columns`, `gallery`, `sort`, `tags`, `refresh`, `terminal`, `more`, `go`, `copy`, `cut`, `paste`, `trash`, `info`, `sidebar` | a `ToolbarButton` with that `iconName` (Files' toolbar names all of its buttons) |
| `cursors` | `fill` and `outline`, two `#rrggbb` colours | every pointer shape lord-server draws (`lord.input.pointerScheme`, `cursor_set_scheme` in `server/src/cursor.c`); the shapes and the shadow stay ours |
| `sounds` | for `startup`, `notify`, `error`, `emptyTrash`: up to 8 notes `[Hz, ms]` (60–5000 Hz, or 0 for a rest; 10–1000 ms; 2.5 s in all) | synthesized by lord-server like LordOS's own sounds (`lord.sound.scheme`, `snd_set_scheme` in `server/src/sound/snd.c`): the default notification sound, errors, emptying the Trash, and the startup tune once per session (not again after a theme switch). A notification sound chosen per app in Settings stays that sound |
| `fonts` | `family`: the name of a font installed on the system (LordOS's own folder or the system's font folders) | text styled `fontFamily: 'theme'`: `useThemeFont()` returns `'theme'` while the pack brings a font and the person keeps it, else nothing (Inter). The theme's frames and its skins use it; the apps' own text stays Inter |

A community theme (installed from a file, running under the restricted API) may register a style pack too, through its
facade (`sdk/themeapi.js`): its pointer colours, its tunes, an installed font and icons as image files of its own; the
three native calls are on the restricted API's allowlist (`server/src/ui/js_theme.c`) because they take data only.
Component icons and app skins stay an official theme's: they would draw inside LordOS's apps.

What a pack can't do, by design: a theme brings no audio file, no cursor image and no font file for lord-server to
parse. Sounds are notes, pointers are two colours, and a font is one that is already installed (a Debian package, so its
licence is a free one: Luna names DejaVu Sans of `fonts-dejavu-core`, which LordOS recommends). Anything the
checks don't accept is dropped, and the rest of the pack still applies.

### Level 2: app skins

A native app names the regions a theme may draw (`APP_REGIONS` in `sdk/appskinmodel.js`) and keeps all its logic. A theme
registers a component per region:

```jsx
import { registerAppSkins } from '@lordos/sdk';
registerAppSkins({ files: { toolbar: MyToolbar, addressBar: MyAddress, sidebar: MyTaskPane, itemView: MyItems, statusBar: MyStatus, contextMenu: MyMenu } });
```

The app draws each region through `<SkinRegion app="files" region="toolbar" model={vm}>{its own}</SkinRegion>`: the
theme's component gets `{ model }` and is drawn instead. **The rule that keeps it safe:** a skin only **asks** for
actions through `model.actions`; the app does them with its own checks (`lord.fs`'s rules, the protected folders, the
confirmations, the Trash instead of deleting). A skin never calls `lord.fs`, never opens a terminal and never gets one
of the app's internal objects: the model is plain data, frozen, plus the app's actions as functions. It also has to
work under the restricted theme API of part 2. A skin that throws is replaced by the app's own region for the rest of
the session (logged once as `skin files.itemView failed, using the app's own`). Unknown apps, regions and anything that
isn't a component are dropped when registered. App layouts off in Settings brings every app's own regions back at once.

#### Files

| Region | Where | Files' own | The skin's `model` |
|---|---|---|---|
| `toolbar` | the top row | Back, Forward, New Folder, the views, sort, tags, terminal, ⋯, search | the view model below |
| `addressBar` | under the toolbar | none (Files' path bar is at the bottom) | the view model |
| `sidebar` | the start side, resizable (Files keeps the width) | Favorites, Locations, Tags | the view model |
| `itemView` | the content | icons, list, columns or gallery | the view model |
| `statusBar` | the bottom | the path bar and the status line with the zoom | the view model |
| `contextMenu` | over the window | Files' menu | `{ x, y, items, close, bounds }`: the items Files built (`{ label, onClick, hint, disabled, checked, danger, submenu, header, note, swatches }` or `'-'`); clicking one runs Files' action |

The view model (`apps/files/skinmodel.js`, `filesViewModel`):

- `location`: `{ type, path, title, crumbs: [{ label, folder, index }], readOnly, readOnlyText, writable }` (`type` is
  `dir`, `recent`, `trash`, `network`, `apps`, `tag`, `search` or `archive`; `path` only for a folder);
- `history`: `{ back, forward, up }`, booleans;
- `view` (`icons`, `list`, `columns`, `gallery`), `views`, `sort: { by, desc }`, `zoom`, `query`;
- `items`: `[{ key, name, label, dir, size, mtime, kind, folder, ext, selected, cut, renaming }]`, fresh copies (`folder`:
  a special folder's kind, `home`, `desktop`, `documents`… as in `sdk/folderkinds.js`, else null; #303) (`key` is what
  the actions take; `mtime` in milliseconds, as `new Date(mtime)` takes it, 0 when unknown: Files' own list shows
  `formatDate(d, 'numeric')` and `formatTime(d)`);
- `selection`: `{ count, keys, first }`; `follow` (since 0.8.10.6): `{ key, index, move }`, the item the keys (arrows, Home, End, typing) just
  went to, or null; each move has another `move`. An `itemView` that scrolls brings it into sight when `move` changes; `renaming`: `{ key, value }` or null; `details`: the first selected item or the
  folder shown (`{ name, kind, dir, size, mtime, count }`), for a "Details" box;
- `places`: `[{ id, label, kind, folder, selected }]` (`folder` as in `items`) for `home`, `desktop`, `documents`, `downloads`, `pictures`, `music`,
  `videos`, `computer`, `network`, `recent`, `trash` (those that exist here);
- `status`: `{ text, message, job: { label, fraction, cancelling } | null }` (`label` also says how much is written, or what a cancel waits for;
  `actions.cancelJob()` is its ✕, not to be offered while `cancelling`); `empty` (the text for an empty folder), `loading`,
  `canPaste`;
- `FileIcon`: a component `({ item, size })` that draws the item's own icon (a thumbnail, the pack's, or ours);
- `split` (since 0.8.10.3): `{ on, side, other: { type, path, title } | null, canTransfer }`, Files' split view
  (`apps/files/splitmodel.js`): whether it is on, on which side the active pane is (`start` or `end`), the other pane's
  place (`path` only for a folder) and whether Copy/Move to Other Pane has a folder to go to. The `itemView` region is
  always the active pane's; Files draws the other pane, with its strip, itself;
- `actions`: `back()`, `forward()`, `up()`, `goPlace(id)`, `goCrumb(index)`, `goAddress(text)` (`~`, `~/…`, an absolute
  path or one under the folder shown; false and a status message when there is no folder there), `open(key)`,
  `openSelection()`, `select(key, { add, range })`, `selectAll()`, `clearSelection()`, `menu(key | null, event)` (Files'
  context menu at the event's place), `newFolder()`, `refresh()` (since 0.8.10.6: Files' ↻), `rename(key?)`, `renameChange(text)`, `renameCommit()`,
  `renameCancel()`, `copy()`, `cut()`, `paste()`, `cancelJob()`, `trash()`, `duplicate()`, `info()`, `quickLook()`, `terminal()`,
  `emptyTrash()`, `setView(view)`, `sortBy(by)`, `zoom(±1)`, `search(text)`, `newWindow()`, and for the split view
  `toggleSplit()`, `switchPane()`, `copyToOther()`, `moveToOther()` (F3, Tab, F5, F6 in Files). The object stays the same
  across renders; each call runs what the current render offers, exactly as Files' own button would (a new folder in a
  folder Files only browses shows Files' read-only notice; Move to Trash in a cloud folder asks first).

#### The shared shapes, and the apps that use them

Most apps' regions take one of two shapes from `sdk/appskinmodel.js`, so one skin component can draw them all:

- **A command bar** (`commandBar`): `{ title, commands: [{ id, label, disabled, active, group }], actions: { command(id) } }`.
  The app lists only its own commands for the place shown; `command(id)` runs one only while it is on that list and not
  disabled (`pickCommand`), exactly as the app's own button or menu item does.
- **A list pane** (`listPane`): `{ title, items: [{ key, label, detail, selected, group }], actions: { select(key) } }`;
  `select(key)` opens only a listed item (`pickItem`).
- **A header** (`SkinHeader` in `sdk/appskins.jsx`), for an app that has no bar of its own: region `header`, a command
  bar with the app's title (and its commands where the app gives them). Without a skin the app is drawn exactly as before,
  with no wrapper; Machines and Databases give it to their main window only.

| App | Regions (shape) | What stays the app's | Stub scene |
|---|---|---|---|
| Notes | `sidebar` (list pane with the search: titles and dates only), `toolbar` (command bar) | the note, its text and editor, every dialog | `notes_skin_scene.mjs` (14 checks) |
| Calculator | `display` (`{ expression, result }`), `keypad` (`{ keys: [[{ id, label, kind }]], actions: { press(id) } }`, only a key of the keypad) | the arithmetic | `calculator_skin_scene.mjs` (9 checks) |
| Photos | `sidebar` (list pane: All Photos, the folders, the cloud places), `toolbar` (command bar: smaller, larger, refresh) | the photos, the viewer, every edit and the Trash | `photos_skin_scene.mjs` (13 checks) |
| Player | `sidebar` (list pane: the views), `toolbar` (command bar: the title, Back), `transport` (command bar: previous, play or pause, next, with `position` and `duration`; only while something plays) | the lists, the playing, the volume and the streams | `player_skin_scene.mjs` (12 checks) |
| Monitor | `toolbar` (command bar: the tabs this computer has, the one shown `active`) | every tab's content and every action on a process | `monitor_skin_scene.mjs` (10 checks) |
| Clock | `toolbar` (command bar: the four tabs, the one shown `active`, and Add where the tab has one) | the clocks, alarms, timer and stopwatch | `clock_skin_scene.mjs` (11 checks) |
| Screenshots | `toolbar` (command bar: close, the five modes with the chosen one `active`, the color picker, text, and Capture or Record) | the capturing, the options menu, the files and the markup editor | `screenshots_skin_scene.mjs` (10 checks) |
| Disks | `sidebar` (list pane: each disk and its partitions, grouped by disk) | the details, every disk action and the administrator prompt | `disks_skin_scene.mjs` (9 checks) |
| About | `banner` (`{ version, build, code, codeNote, tagline, rows: [{ label, value }] }`; one action, `systemReport()`) | every number it reads and the rest of the window | `about_skin_scene.mjs` (8 checks) |
| Help | `sidebar` (list pane with the search: the tour and the articles by section, or the search's results) | the articles and the tour | `help_skin_scene.mjs` (9 checks) |
| Characters | `toolbar` (command bar: the emoji and symbols tabs), `sidebar` (list pane: the emoji groups or the symbol blocks) | the grid, the search, the skin tones and the copying | `characters_skin_scene.mjs` (12 checks) |
| Fonts | `sidebar` (list pane with the search: the collections and the families) | the samples, installing and removing | `fonts_skin_scene.mjs` (9 checks) |
| Logs | `sidebar` (list pane: the journal sources and the log files by group), `toolbar` (command bar: Live, Export) | the reading, the filters and the export's file dialog | `logs_skin_scene.mjs` (12 checks) |
| System Information | `toolbar` (command bar: the six tabs and Refresh) | every tab's content, the checks, the benchmark and the report | `sysinfo_skin_scene.mjs` (9 checks) |
| Backups | `toolbar` (command bar: the Jobs, Restore and Settings tabs) | the backups, restoring and every setting | `backup_skin_scene.mjs` (9 checks) |
| PDF Viewer | `toolbar` (command bar: the sidebar, zoom, rotate, the four tools, invert, print; disabled with no document; the page in the title) | the pages, the annotations, the search, the password and printing | `pdf_skin_scene.mjs` (10 checks) |
| Force Quit | `list` (list pane of the running apps, plus `commands` with Force Quit, disabled until one is chosen, and `error`) | quitting (forceQuit, only an app on the list) | `forcequit_skin_scene.mjs` (9 checks) |
| About App | `banner` (About's banner shape for one app: `name`, `version`, `code` (its kind), `codeNote`, `tagline`, `AppIcon`; no action) | the rest of the window | `appabout_skin_scene.mjs` (6 checks) |
| Scanner | `header` (command bar with the app's title; the app has no bar of its own: `SkinHeader`) | everything: the header is added above the app, which is drawn as before | `scanner_skin_scene.mjs` (8 checks) |
| Voice Recorder | `header` (command bar with the app's title; the app has no bar of its own: `SkinHeader`) | everything: the header is added above the app, which is drawn as before | `recorder_skin_scene.mjs` (8 checks) |
| Camera | `header` (command bar with the app's title; the app has no bar of its own: `SkinHeader`) | everything: the header is added above the app, which is drawn as before | `camera_skin_scene.mjs` (8 checks) |
| LordOS Imager | `header` (command bar with the app's title; the app has no bar of its own: `SkinHeader`) | everything: the header is added above the app, which is drawn as before | `imager_skin_scene.mjs` (8 checks) |
| Install LordOS | `header` (command bar with the app's title; the app has no bar of its own: `SkinHeader`) | everything: the header is added above the app, which is drawn as before | `installer_skin_scene.mjs` (8 checks) |
| Databases | `header` (command bar with the app's title; the app has no bar of its own: `SkinHeader`) | everything; only the main window gets the header (a machine's screen, a console are drawn as before) | `databases_skin_scene.mjs` (8 checks) |
| Machines | `header` (command bar with the app's title; the app has no bar of its own: `SkinHeader`) | everything; only the main window gets the header (a machine's screen, a console are drawn as before) | `machines_skin_scene.mjs` (8 checks) |
| Cleaner | `header` (command bar with the app's title; the app has no bar of its own: `SkinHeader`) | everything: the header is added above the app, which is drawn as before | `cleaner_skin_scene.mjs` (2 checks) |
| LordOS Studio | `header` (command bar with the app's title; the app has no bar of its own: `SkinHeader`) | everything: the header is added above the app, which is drawn as before | `studio_skin_scene.mjs` (8 checks) |
| Remote Desk | `header` (command bar with the app's title; the app has no bar of its own: `SkinHeader`) | everything: the header is added above the app, which is drawn as before | `remote-desk_skin_scene.mjs` (8 checks) |

A region drawn in the SDK's floating layer (Screenshots' capture bar, a picture-in-picture window) is outside the theme's
tree: `useTheme()` there gives the default tokens, so a skin for it makes its own (Luna calls its `makeTheme`).

`server/tests/app_skin_helpers.js` gives each scene the common checks (the stubs drawn, the model frozen, a command not on
the list refused, layouts off, no React errors); `server/tests/luna_apps_scene` screenshots Luna's skin of each
(`tests/app_scene_headless.sh luna_apps_scene OUT luna en light|dark`).

**Isolated apps can't be skinned this way.** Mail, Calendar, Contacts, Passwords and Reminders run as their own processes
(`"process": "isolated"`), where the theme's code never runs: they receive the tokens (richer ones included, as JSON
through the broker), never a pack's components or a skin. Skinning them would need a declarative, data-only form of
skins, which is not built.

What a skin doesn't get in Files: drag and drop (Files' own item view keeps it), tabs, the search scope bar, the
read-only banner and Files' sheets (Get Info, Quick Preview, Connect to Server, the confirmations), which stay Files'
own over any skin. `server/tests/files_skin_scene.mjs` runs Files with every region replaced by a minimal stub
(`node tests/menubar_test.mjs files_skin_scene.mjs`, in `make test`): the stubs get the model, the actions go through
Files (`lord.fs.trash`, no `mkdir` in a read-only folder), a throwing stub gives the region back and layouts off brings
Files' own regions. `server/tests/luna_scene` screenshots Luna's skins
(`tests/app_scene_headless.sh luna_scene OUT luna en light|dark`).

#### Settings

| Region | Where | Settings' own | The skin's `model` |
|---|---|---|---|
| `sidebar` | the start side | the search field, the user card and the sections in four groups | the view model below |
| `home` | the content, before a section is open | none: Settings opens on the last section | the view model; with a `home` skin Settings opens on it unless another app asked for a section |

The view model (`apps/settings/skinmodel.js`, `settingsViewModel`): `section` (the open section's id, or null on the home
page), `title`, `query`, `groups: [{ id, label, sections: [{ id, label, color, glyph, selected }] }]` (the groups are
`look`, `connect`, `input` and `system`, named by `settings.skin.group.*`; only the sections this computer shows and the
search keeps), `user: { name, admin }`, `SectionIcon` (a component `({ color, glyph, size })`, the section's own badge)
and `actions`: `open(id)` (only a section Settings shows here), `home()`, `search(text)` and `users()`. Each section's
page is always Settings' own, drawn by Settings with its own title bar: a skin chooses where to go, never what a page
does. `server/tests/settings_skin_scene.mjs` runs Settings with both regions stubbed (in `make test`).

#### Terminal

| Region | Where | The Terminal's own | The skin's `model` |
|---|---|---|---|
| `tabBar` | the top | the tabs and + | the view model below |
| `statusBar` | the bottom, only while the profile shows one | the folder, the program, Claude Code's segments, the size, the clock | the view model |
| `contextMenu` | over the window | the Terminal's menu | `{ x, y, items, close, bounds }`, as in Files |

The view model (`apps/terminal/skinmodel.js`, `terminalViewModel`): `tabs: [{ key, title, color, active, busy, bell,
index }]`, `status: { cwd, process, busy, shell, cols, rows }` (the session in front, read when the Terminal draws; null
without one), `broadcast`, `commands: [{ id, label }]` and `actions`: `selectTab(key)`, `closeTab(key)` (the Terminal
still asks before closing a busy tab), `tabMenu(key, event)` (the Terminal's own tab menu) and `command(id)`, which runs
only one of `SKIN_COMMANDS` (`newTab`, `newWindow`, `copy`, `paste`, `find`, `splitRight`, `splitDown`, `selectAll`,
`clearBuffer`, `preferences`, `closePane`) exactly as its menu item does. **The panes are never a skin's**, and no action
writes to a session or reads its text. `server/tests/terminal_skin_scene.mjs` runs the Terminal with every region stubbed
and checks that nothing a skin does reaches a session (in `make test`).

#### Text Editor

| Region | Where | The Text Editor's own | The skin's `model` |
|---|---|---|---|
| `toolbar` | above the tabs | none | the view model below |
| `tabBar` | the top of the text | the open files' tabs | the view model |
| `statusBar` | the bottom | line and column, cursors, selection, a message, language, indent, line ends | the view model |
| `contextMenu` | over the text | the clipboard and Speech | `{ x, y, items, close, bounds }`, as in Files |

The view model (`apps/editor/skinmodel.js`, `editorViewModel`): `tabs: [{ key, name, dirty, active, index }]`,
`status: { line, col, cursors, selected, language, indent, eol, message: { text, ok } | null }`, `commands: [{ id,
label }]` and `actions`: `selectTab(key)`, `closeTab(key)` (a tab with unsaved changes still asks), `menu(event)` (the
editor's own menu at the event's place) and `command(id)`, which runs only one of `SKIN_COMMANDS` (`new`, `open`,
`openFolder`, `save`, `saveAs`, `close`, `print`, `undo`, `redo`, `cut`, `copy`, `paste`, `selectAll`, `find`, `findNext`,
`gotoLine`, `gotoFile`, `language`, `toggleProject`) as its menu item does. **The text is never a skin's:** the model
carries no document text, and the project tree, the find bar and every dialog stay the editor's.
`server/tests/editor_skin_scene.mjs` runs it with every region stubbed (in `make test`).

#### Store

| Region | Where | The Store's own | The skin's `model` |
|---|---|---|---|
| `sidebar` | the start side | the pages in three groups (the Store, the origins, the picks) and the package status | the view model below |
| `toolbar` | the top of the page | Back, the title, refresh and the search | the view model |

The view model (`apps/store/skinmodel.js`, `storeViewModel`): `pages: [{ id, label, count, group, soon, selected }]`
(`group` is `store`, `origin` or `picks`; `soon` marks an origin that isn't there yet), `page`, `title`, `inApp` (an
app's page is open), `query`, `searchHint`, `refresh: { title, busy } | null` and `actions`: `go(id)` (only a listed page
that isn't `soon`), `back()`, `search(text)` and `refresh()`. Every page, card, install, update and removal stays the
Store's, with its confirmations and the administrator prompt. `server/tests/store_skin_scene.mjs` (in `make test`).

## 3. Building it

`npm install` once (React, the reconciler and esbuild), then:

```sh
npm run build                         # every theme, the isolated-app host and the system apps
node tools/build-theme.mjs <id>       # only themes/<id>
```

`tools/build-theme.mjs` bundles `themes/<id>/index.jsx` with esbuild into
**`themes/<id>/theme.bundle.js`** (one minified IIFE, ES2020, JSX automatic). React, the reconciler,
`@lordos/runtime` (`runtime/index.js`) and `@lordos/sdk` (`sdk/index.js`) are **bundled into it**, and
so is every native app: the virtual module `@lordos/apps` imports `apps/<id>/index.jsx` and
`manifest.json` for each app (and checks that each has a semver `version`). That is why a theme
bundle is about 6 MB since 0.8.10 (1.8 MB compressed; 1.5–1.8 MB before 0.8.9) and why every theme carries the same
apps. Its top-level function holds tens of thousands of variables; lord-server's QuickJS indexes such functions
(`LordOS patch`, `THIRD_PARTY.md`), so the load stays linear in the bundle's size (#500). Apps with `"process": "isolated"`
(Passwords, Mail…) run as their own processes; in the theme they are only a starter
(`isolatedApp` in `sdk/packages.js`).

The tool only builds folders under `themes/` of the tree it lives in: there is no option for a theme
elsewhere, so a theme is developed inside a LordOS development tree (copy it to `themes/<id>`).

After building, it rewrites **`code-manifest.json`** at the tree's root (`tools/code-manifest.mjs`):
the size and SHA-256 of every `themes/*/theme.bundle.js`, `assets/app-host.bundle.js` and
`assets/sysapps/*/app.js`. If the manifest changed, a `code-manifest.sig` next to it is deleted (it
signed the old one).

### Verified code: what happens to a theme that LordOS did not sign

LordOS's own JavaScript is checked before it runs ([SIGNING.md](SIGNING.md#verified-system-code-082)).
Every bundle goes through `codesig_load` (`server/src/sec/codesig.c`, called from `load_code` in
`server/src/ui/js.c`): once per process `lord-server` reads `code-manifest.json` and
`code-manifest.sig` from the LordOS folder (`/usr/lib/lordos` installed, the repository root in a
development tree) and verifies the signature with the release key compiled into it. Then, per
bundle:

| `lord-server` build | Manifest in the LordOS folder | A `themes/<id>/theme.bundle.js` that is not listed |
|---|---|---|
| **Release** (`make -C server RELEASE=1`; the published images and `.deb`) | signed by LordOS | **refused**: `code: REFUSED themes/<id>/theme.bundle.js: not listed in the manifest` |
| Release | missing, unsigned, or a bad signature | **everything is refused** (state "invalid"): the recovery screen |
| Development (`make -C server`) | none | **loads** (About says "Development build") |
| Development | unsigned (what `npm run build` writes) | **refused unless listed**: the hashes are still checked, so rebuild with `npm run build` / `build-theme.mjs` to list it |
| Development | signed | refused unless listed |

So on an installed release system, copying a theme into `/usr/lib/lordos/themes/<id>/` (which needs
root anyway) makes it **appear** in Settings → Appearance → Desktop style (the list only looks for a
readable `theme.bundle.js`), but choosing it does nothing visible except a notice: `lord.themes.use` refuses it
before the running theme is touched (`js_theme_prepare`), the session goes on in the theme it was on, the choice is
put back, and the notifications say the style couldn't be applied and "This LordOS component was modified and was
not loaded" naming the file (`sdk/codesig.js`); choosing it again in that session does nothing (`ui.theme_failed`).
**Do not** try to make it load by
regenerating the installed manifest: on a release build an unsigned or changed manifest invalidates
all of LordOS's code and leaves only the recovery screen.

**The official styles in their own package (since 0.8.9.6.3).** Classic, Workspaces and Luna ship in
`lordos-themes`, apart from `lordos`, and are listed by that package's own signed manifest,
`/usr/lib/lordos/code-manifest.d/lordos-themes.json` (same release key, same rules; [SIGNING.md](SIGNING.md),
"Package manifests"). lord-server takes that manifest only for `themes/classic/`, `themes/luna/` and
`themes/workspaces/` (a table compiled in), only while it was built with the `lordos` in use, and refuses it whole on
anything else. Flow and the login screen stay in `lordos`, so a desktop always starts: without `lordos-themes` the
three are simply not in Desktop style, and a refused one falls back to Flow like any refused theme. In a development
tree `npm run build` writes `code-manifest.d/lordos-themes.json` next to `code-manifest.json`; a new official theme goes
to `lordos` unless its id is added to that table (a security review, AGENTS.md).

A bundle outside the LordOS folder (for example `lord-server --theme /home/me/x/theme.bundle.js`)
is run only when the state is "development" (a development build with no manifest or an unsigned
one), logged as `code: … loaded unchecked (outside …, development build)`; otherwise it is refused
with "not part of LordOS's system code".

**A bundle built elsewhere can't run on release builds.** That is deliberate: a bundle in LordOS's folder is not
sandboxed. It runs inside `lord-server`, in the same JavaScript context as every native app, with
the whole `lord.*` API of the session (files, the terminal, the network, administrator requests),
and it sees the desktop's keyboard and pointer input. It also carries its own copy of the SDK,
including the code that shows the permission prompts and records the answers (`lord.perms.set`,
`server/src/ui/js_sec.c`), so a theme decides what those prompts do. Supporting
them would need, at least: a theme package format and a separate, user-confirmed trust decision
(signed like `.lpk` packages, [SIGNING.md](SIGNING.md), not the LordOS release key), a place for
user-installed themes that the code check knows about, and probably a narrower API for theme code
than what built-in code gets. Since 0.8.9.6.2 that exists for themes installed from a source `.zip`:
see [Community themes](#6-community-themes-installed-from-a-file).

## 4. Installing and testing

**Where themes live.** Installed: `/usr/lib/lordos/themes/<id>/` (`theme.json`, `theme.bundle.js`,
`assets/`), next to `/usr/lib/lordos/code-manifest.json`; the development VMs also use
`/usr/local/lib/lordos` ([VM-SETUP.md](VM-SETUP.md), step 22). The list of themes is the folder that
holds LordOS's themes (`themes_root` in `js_sys.c`), plus the community themes the person installed from a file in
`~/.local/share/lordos/themes/` ([Community themes](#6-community-themes-installed-from-a-file)).

**Trying one in a development session** (a development build of `lord-server`, see the table
above):

1. Put the theme in `themes/<id>` of your LordOS tree and run `node tools/build-theme.mjs <id>` (or
   `npm run build`).
2. Copy the tree to the VM and build `lord-server` as in [VM-SETUP.md](VM-SETUP.md), step 6 (`themes/`
   and `assets/` with `server/`). Copy `code-manifest.json` too, or none at all: a stale manifest
   refuses the new bundle.
3. Start it and choose the theme in **Settings → Appearance → Desktop style**. Passing
   `--theme ../themes/<id>/theme.bundle.js` to a standalone `sudo ./build/lord-server` also works,
   but `startShell` switches to the theme saved in `~/.config/lordos/settings.json` (`"theme"`) if it
   is another one, so set that too.
4. After rebuilding, switch to another theme and back (or log out and in) to load the new bundle.
   There is no hot reload.

A theme that throws while its bundle is evaluated makes the switch fall back to the theme you came
from (`lord-server: the theme failed, going back to …`); the error is in the log. Keep Flow or
Classic installed: they are the fallback (`start_theme` in `main.c`).

**Debugging.**

- Sessions started by `lord-sessiond` write their log to **`/var/log/lordos/users/<user>/compositor.log`**,
  and the shell's `js:` lines (with their stacks) to `shell.log` next to it; the previous session's are
  `compositor.log.prev` and `shell.log.prev` (docs/SYSTEM.md, "Log files"). A standalone `lord-server` writes to
  the terminal it was started from; a headless one without lord-sessiond to `~/.cache/lordos/`.
- `console.log`, `.info`, `.debug` → `js: …` lines; `console.warn` → `js: [warn] …`;
  `console.error` → `js: [error] …` (the prelude in `server/src/ui/js_prelude.h`). Exceptions in timers
  and animation frames are logged as `js: [error] timer: …` / `raf: …`.
- Useful lines: `js: theme <path> loaded in N ms (K KB)`, `code: …` (the verified-code state and each
  check or refusal), `lord-server: cambiando a tema <path>` (a switch), `js: unsupported style '<key>'`.
- `sudo /usr/lib/lordos/bin/lord-server --check-code [<folder>]` checks a whole tree the way a session
  would; `lord-server --debug` and `--profile` (per-primitive timings) for drawing problems.
- `lord.getLayout(node.id)` returns `[x, y, w, h]` of a node (both themes use it to place menus).

## 5. Checklist before sharing a theme

Check each item on a real session and take a screenshot ([VM-SETUP.md](VM-SETUP.md), `screendump`). For a first
look without a session, the headless theme tour keeps the same three screenshots a reviewer starts from (the desktop,
two windows, a sidebar app) for any theme in `themes/<id>`; from `server/`, after `npm run build` and `make`:

```sh
tests/app_scene_headless.sh theme_tour_scene /tmp/shots <id> en dark
tests/app_scene_headless.sh theme_tour_scene /tmp/shots <id> ar light     # right to left
```


- **Both kinds of window:** LordOS apps (the Terminal for a transparent one, Settings, Files) and
  Linux apps with and without their own frame (`args.csd`), including the window menu from a right
  click on an app's own bar, and an app opening at the size it asked for (`chrome`).
- **Menus:** every app's menus are reachable (`useAppMenus`), the Window menu works, menus never open
  under the Dock or off screen.
- **Light and dark**, every accent, transparency on and off.
- **Right to left:** with the Arabic test pack (`docs/packs/lordos-lang-ar.json`): rows mirrored,
  `textAlign: 'start'`, menus opening inwards, mouse-driven pieces in `direction: 'ltr'`.
- **Translations:** no hard-coded text; every key in all 35 languages (`node tools/i18n-check.mjs` shows each one
  complete); long translations truncate with an ellipsis instead of overflowing.
- **Accessibility:** readable contrast of `text` and `textDim` on `windowBg`, `sidebarBg` and your
  bars in both modes; reduce motion respected; everything opened from the keyboard can be closed
  with Escape; targets big enough to hit with a touchpad.
- **Several displays:** wallpaper on each, the work area right on each, maximize on a second display,
  a display unplugged and plugged back, mirror mode; and a single display at 150 % scale.
- **The work area follows the bar and the Dock** (position, size, auto-hide) live.
- **Performance:** dragging and resizing stay smooth with your blur; nothing re-renders per frame
  when idle (no `requestAnimationFrame` loop left running).
- **Theme switch both ways** with windows open: they come back in your theme, and back in Flow.
- **The login and lock screen** are the system's (`themes/greeter`): nothing in your theme should
  try to imitate them.
- **Notifications, search, permission prompts and the power dialog** look right inside your
  `ThemeProvider` (they use your tokens).
- And the [DESIGN.md](DESIGN.md#robustness-checklist) robustness checklist.

To share a theme with LordOS, open an issue with the **"New desktop style"** form
(`.github/ISSUE_TEMPLATE/new-desktop-style.yml`): screenshots in light, dark and Arabic, a link to the source-only
`.zip` and its SHA-256, the provenance of every idea, piece of code or art, and the check report. The
[lordos-theme-kit](https://github.com/lordbasex/lordos-theme-kit) plugin for Claude Code (`/lordos-theme publish`)
fills in every section.

## 6. Community themes installed from a file

(Since 0.8.9.6.2; approved by the maintainer on 2026-11-26. The plan: [THEMES-PLAN.md](THEMES-PLAN.md) stage
2; AGENTS.md "Community themes".) A theme someone else made runs on a normal LordOS without being "a program with full
access". Five pieces make that so.

**1. Install from a source `.zip`.** Settings → Appearance → **Install from a File…** takes the archive
lordos-theme-kit's `/lordos-theme package` makes: one folder named after the theme's id (`[A-Za-z0-9_-]`, at most 26
characters) holding `theme.json`, `index.jsx` and its other `.js`/`.jsx` files, `.json` data, `assets/` images (PNG,
JPEG), `locales/<language>.json`, `LICENSE` and text files, and (since 0.8.10.1) for a theme
whose `"supports"` lists `"cube"`, the desktop cube's models `assets/aquarium/<name>.glb` (at most 52, 5 MB each, 16 MB
together; installed as bytes, read only by the sandboxed `lord-model`: [CUBE.md](CUBE.md#community-models)). The
sandboxed helper **lord-themec**
(`server/src/themec/`: no files, no network, no exec) reads it strictly — any `..`, absolute name, link, device, second
folder, duplicate, encryption, Zip64, oversized entry or wrong CRC refuses the whole archive — then runs LordOS's theme
compiler (`tools/themec/themec.js`) in a QuickJS of its own: the kit's static checks and the build. Settings lists what
was refused, with the file and line. LordOS never runs a bundle from the archive: it **builds `theme.js` itself**.
An id that one of LordOS's themes has is refused.

**2. The static checks** (the kit's `check.mjs`, on the files in memory): the manifest (`name`, `description`,
`"community": true`, `author`, `license`, `version`, `capabilities`); allowed file types and sizes; imports only of
`react`, `@lordos/sdk`, `@lordos/apps` and its own files (a parent import such as `../tokens.js` from `components/` is
fine while it stays inside the theme's folder: the build refuses one that leaves it); no `eval`, `Function`, dynamic `import()`, `require`,
`globalThis`/`window`, names starting with `__`, `constructor`/`__proto__` tricks, `Reflect`, `Proxy`, `Symbol.for`,
`fetch` and friends, remote URLs, obfuscation or minified lines; no `lord.*` beyond the theme's own five functions; no
host elements (`<view>`); every visible text through `t()` (keys of its own namespace `theme-<id>` must be in
`locales/en.json`). Run `/lordos-theme check` before packaging: it is the same list.

**3. A restricted `lord.*`.** The theme's code runs in a **second JavaScript realm** of the session
(`server/src/ui/js.c` `start_community`). Its global has only:

| | |
|---|---|
| `lord` | `getLayout`, `setStyle` (its own nodes only), `measureText`, `now`, `log`, `version` |
| timers | `setTimeout`, `setInterval`, `requestAnimationFrame`, `queueMicrotask`, `console`, `performance.now` |
| imports | `react` (its own `createElement`, hooks, `memo`, context…), `@lordos/sdk` (an allowlist, `sdk/themeapi.js`), `@lordos/apps` |

LordOS's code — React, the SDK, every app and the system layer, the signed **theme host**
`assets/theme-host.bundle.js` — keeps the full API in the first realm, which is frozen before the theme's first line
(no built-in can be changed and no code made from text). lord-server checks **every native call** made while the
theme's code runs or runs for it (its timers, promises, callbacks, effects, stores and bound functions:
`server/src/ui/js_theme.c`): a theme may manage windows, launch apps through the shell, read text, pictures and
translations, lock the session, and **read** the models its `theme.json` declares:

```json
{ "capabilities": ["wifi", "bluetooth", "sound", "battery", "brightness", "media", "notifications"] }
```

`notifications` (approved by the maintainer on 2026-11-26) gives a notification centre the history as read-only plain
data: titles, bodies, apps and times, never their actions, and no dismissing or clearing.
Two more (0.8.9.6.3, approved by the maintainer on 2026-11-28), from `@lordos/sdk`: `hands.injecting()` is `true`
while the input being handled is an AI agent's (Hands), so a theme can leave an agent's click alone as LordOS's own
surfaces do (nothing else of Hands); `launchFlatpak(appId)` starts an installed Flatpak app the shell lists, by its id
only (no arguments, files or URIs; lord-server checks the id, the installation and the app's restrictions again), and
gives `true` when it started. `launchApp('flatpak:<id>')` from the launcher's list works too.
Without a capability the SDK's hook gives a neutral value (no battery, no players). Never: the terminal, files,
administrator actions, permission answers, packages, the keyring, the clipboard, network settings, switching themes or
changing Wi-Fi, Bluetooth, the volume, the brightness or what plays. Refs and events give the theme a handle
`{ id, type }`, never LordOS's node objects; LordOS's data (windows, settings, stores) arrives as frozen copies;
whatever the theme hands back (props at any depth, arguments, what its callbacks return) is copied by an allowlist,
always as the theme's own code (a getter, a Proxy or an iterator in it runs under the theme's policy), and a host
node whose element LordOS's own React didn't make is refused (a forged React element never becomes a node); its key listeners hear keys only while the keyboard is the shell's (its
launcher, its menus, no window focused) and never while a system prompt is up; its shortcut table takes the SDK's own
entries (`{ id, keys: ['Alt+F4', …], run, when, repeat, label, group }`; `{ combo }` is read as one key), and each key
needs ❖, ⌃ or ⌥ (or is Esc or F1–F24) and is never one every theme shares (search, lock, the clipboard, media keys…:
such an entry is dropped, so a theme can't shadow them);
`settings` is read whole but written only for its own options (`themeOptions[<id>]`) and `mode`, `accent`, `effects`,
`dock…`, `menuBar…`, `taskbar…`. A refused call throws `theme.notAllowed` and is logged as
`community theme: lord.<name> refused` in the compositor log.

React's render after a state update the theme makes (a click that opens a menu, a timer) is LordOS's own code, as at
the theme's start: it is queued with `lord.hostMicrotask`, a job that doesn't inherit the theme's taint
(`JS_EnqueueTrustedJob`; only a function of LordOS's realm, never the theme's, a bound or a native one), and every
function of the theme it reaches still runs through `lord.themeCall`. An app's `Icon` (in `useLauncherApps`,
`useDockEntries`) and `windowIcon(win)` are drawn as the facade's own components. `findWallpaper` gives the person's own
picture and the catalog's downloaded ones (checked by LordOS's code when the settings change, never from the theme's
call), and a theme's `Image` may show exactly those files besides its `assets/` and `asset:` pictures. A status item
drawn as a picture follows `<StatusItems color>` (light or dark by the colour).

**4. The system layer.** Permission, keyring and administrator prompts, the file chooser and the other system surfaces
are drawn by LordOS in the `system` layer; notification banners and the privacy pill in `notification`, above every
layer a theme can draw in (`dock`, `menubar`, `overlay`, `popover`, `modal`, `tooltip`, `drag`). A community theme
can't dismiss a banner or run its actions (a notification centre reads plain data with the `notifications`
capability), and with one the privacy pill is always in each display's corner. The lock and login screens are the
greeter's, another process.

**5. Trust and recovery.** The first time, Settings asks: **"This theme isn't from LordOS"**, with the author, what it
can't do and what it may read; only the person's answer there lets it run (lord-server keeps it in the theme's install
record, which `lord.fs` can't write). A **watchdog** (`community_watch` in `server/src/main.c`) takes a community theme
off when it throws at start, never calls `startShell`, draws nothing within 6 seconds, has its React tree die, stalls
the desktop until the main-loop watchdog stops it, or was running when two sessions in a row ended abnormally (a
lord-server that died; logging out, shutting down, restarting or switching user from LordOS is never counted, however
short, while a logout the theme's own code asks for keeps the count until the theme has run a healthy minute, and a
Restart… or Shut Down… countdown the theme starts never confirms by itself: only the person's click or key does): the previous style comes back and
Settings shows "Couldn't start" with Report, **Try Again** and **Remove**. **Ctrl+Alt+Shift+Backspace** always
restores Flow.

**Where it lives:** `~/.local/share/lordos/themes/<id>/` (`theme.json`, the built `theme.js`, `assets/`, `locales/`,
`install.json`), written only by lord-server (`server/src/ui/themestore.c`). Its texts are the catalog `theme-<id>`
(`lord.locale.catalog` reads `locales/<language>.json` there).

**Tests:** `build/realm-taint-test`, `build/themestore-test`, `tests/themec_test.mjs` and
`tests/community_theme_headless.sh` (`make -C server test-full`), whose probe fixture tries every way past the policy.

## 7. Community styles from LordOS's catalog

(Since 0.8.9.6.3; approved by the maintainer on 2026-11-28; design: [design/THEMES-CATALOG.md](design/THEMES-CATALOG.md);
AGENTS.md "The desktop styles catalog and installs from it".) Settings → Appearance lists the styles installed here and
every style in the signed catalog `lordos.org/themes/catalog.json`. A community style published in
`lordbasex/LordOS-themes-community` (its folder with `theme.json`, `listing.json` in English at least, `screenshots/dark.png`
and `light.png`, and a release `<id>-<version>` with `<id>-<version>.zip` made by the kit's `package.mjs`) gets there when
the maintainer regenerates and signs the catalog (§5 of the design).

- **What LordOS checks:** lord-server fetches the catalog and its signature only when Appearance opens (at most every
  6 hours) or on Refresh, verifies the release key's signature, the schema, `kind`, a `sequence` that never goes back,
  `expires` and `revoked`, all in C (`server/src/ui/themecat.c`), and keeps the last good copy in
  `~/.local/share/lordos/themes-catalog/`. Settings sees only a copy without any address.
- **Install and Update:** the person presses Install (or Update when the catalog lists a newer `version` than the one
  installed). Only the id goes to lord-server, which downloads the zip from the catalog's own URL, checks its size and
  SHA-256 and then installs it exactly as a file (§6): the static checks, the build, the trust sheet before it first
  runs, the restricted realm. The zip must build the id it is listed under; `minLordOS` gates it as in `theme.json`.
- **Revoked:** an archive the maintainers withdraw (`security`, `broken`, `license`, `author-request`) can't be
  installed, and an installed copy (matched by its zip's SHA-256) isn't started; Appearance says why and offers Remove.
- **Your screenshots** are what the gallery's hero and cards show: the dark one or the light one, as the hero's
  **Preview: Dark / Light** control says (0.8.9.6.3; it opens on the mode in use and changes only the pictures, never
  the system's mode, which is in the style's settings → General); without them LordOS draws a preview from your
  style's wallpaper and its `sketch`. Take them with an app window open (§5 of the design).
- **Categories** come from the catalog (`familiar`, `productivity`, `minimal`, `retro`, `anime`, …; a style may list up to
  six). LordOS names the known ones in every language; others show the catalog's name.

**Tests:** `build/themecat-test`, `build/themes-fetch-test`, `tests/theme_catalog_model_test.mjs` and
`tests/app_scene_headless.sh settings_appearance_scene`.
