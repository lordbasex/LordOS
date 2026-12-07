// "Cube" theme (id cube) — a reef seen through glass, with a shell of its own: three floating glass pills at the top
// (TideBar.jsx: the app and its menus, a face pager with one square per desktop, status and clock), a shell button and an
// arc of app bubbles at the bottom (Reef.jsx, Launcher.jsx), glass window frames, and desktops that switch on lord-server's
// 3D glass cube when the person picks Settings → Desktop & Dock → Switch effect → Cube (the SDK's sdk/cube.js; this theme
// lists "cube" in theme.json "supports", which only official themes may). Without graphics acceleration the SDK switches
// with a flat effect; the theme has no 3D code of its own. Its structure follows Flow's index.jsx (same author).
import {
  startShell, View, Text, Image, screen, ThemeProvider, useSettings, useTrackedSettings, useWindows, configureWindows, getApp, wm, addListener, t as tr,
  useLauncherApps, launchApp, useDockEntries, dockActivate, dockMenu, dockPrefs, DOCK_LAUNCHER,
  useTrash, openTrash, emptyTrash, trashMenu, ConfirmDialog,
  DesktopWidgets, WidgetDropTarget, WidgetPicker, widgetPicker, startDeskWidgets, registerGestureActions, screenDisplays, mainDisplay, settings, Layer, PowerDialog,
  findWallpaper, wallpaperSrc, CubeBackground, useShortcuts, AppSwitcher, openSwitcher, switcherKeys, switcherGrabs, switcherHold, cycleAppWindows, hideApp, hideOthers,
  toggleShowDesktop, appSettingsItem, flowDesktopKeys, flowGrabs, desktopSwipe, DesktopHud, OverviewBackdrop, OverviewChrome, cubeKeys,
  openOverview, closeOverview, toggleOverview, LevelHud, useStore, notifyHistory, menuBarEveryDisplay, hasBar, displayAt, keepWindowsInWorkAreas,
  barHideMode, useHiddenBars,
  snapPreview, titleBarPx,
  guestAppsMode,
  windowFrameKey, windowAppName,
  DesktopIcons, setDesktopFocus, deskIconsPrefs,
} from '@lordos/sdk';
import { apps } from '@lordos/apps';
import { useEffect, useMemo, useRef, useState, Fragment } from 'react';
import { makeTheme } from './tokens.js';
import { TideBars, BAR_H } from './components/TideBar.jsx';
import { Reef, REEF_H } from './components/Reef.jsx';
import { Window, TITLE_H } from './components/Window.jsx';
import { Launcher } from './components/Launcher.jsx';
import { ControlCenter } from './components/ControlCenter.jsx';
import { NotificationCenter } from './components/NotificationCenter.jsx';
import { Menu, menuHasKeys } from './components/Menu.jsx';

// Cube's own still while the person never chose a picture: the reef at dusk in dark mode, the lagoon in light

const MENU_H = BAR_H;
// The reef's defaults (the SDK's Dock list; the launcher is the shell button, so it isn't a bubble; the Trash is last).
const DOCK_ORDER = ['files', 'terminal', 'calculator', 'settings', 'about'];

// Area for windows: below the pills.
// Several displays (docs/DISPLAYS.md): the reef goes on the main one; the pills on every display (each one's work
// area starts below its own bar) unless Settings → Desktop & Dock → Menu Bar → "Show the menu bar on every display"
// is off or the displays are mirrored, then only on the main one (sdk/menubarmodel.js hasBar).
// The reef gives way to windows (it hides while one covers it and comes back at the bottom edge), so it takes nothing
// from the work area; the pills take their strip at the top of each display with a bar.
function workAreaFor(p, d, every) {
  const bar = hasBar(d, every, screen.mirror) ? MENU_H : 0;
  return { x: d.x, y: d.y + bar, w: d.w, h: d.h - bar };
}
const areaFn = (d) => { const s = settings.get(); return workAreaFor(dockPrefs(s), d, menuBarEveryDisplay(s)); };
// Menu Bar → "Hide the menu bar when a window is maximized" (settings.menuBar.hide): the strip of a display its bar
// gives a maximized window while hidden. The work area above doesn't change with it: the SDK adds the strip to a
// maximized window's frame alone and decides which bars are hidden (sdk/windows.js maxAreaOf, useHiddenBars).
const barStrip = (d) => { const s = settings.get(); return barHideMode(s) !== 'never' && hasBar(d, menuBarEveryDisplay(s), screen.mirror) ? { edge: 'top', size: MENU_H } : null; };
// Where the desktop icons go (sdk/deskicons.jsx): the work area without the reef's band on the main display, so an icon
// is never under a bubble on an empty desktop.
const iconAreaFor = (p, d, every) => { const a = workAreaFor(p, d, every); return d.main ? { ...a, h: a.h - REEF_H } : a; };

// The desktop icons' look in Cube: pale names with a soft shadow over the sea, a glass box behind a selected icon and its
// name on an accent pill; the rubber band takes the accent.
const rgba = (hex, a) => {
  const m = /^#([0-9a-f]{6})$/i.exec(hex || '');
  if (!m) return `rgba(10,132,255,${a})`;
  const n = parseInt(m[1], 16);
  return `rgba(${(n >> 16) & 255},${(n >> 8) & 255},${n & 255},${a})`;
};
// the desktop icons' names sit on the reef in both modes: always the light ink
const ICON_INK = '#e8fbff';
const cubeIconLook = (t) => ({
  label: ICON_INK, labelShadow: '0 1px 2px rgba(0,8,14,0.85)', labelSel: '#ffffff', selFill: t.accent, selRadius: 6,
  iconSel: 'rgba(63,214,224,0.18)', iconRadius: 10, hover: 'rgba(63,214,224,0.10)', dropFill: 'rgba(63,214,224,0.28)',
  bandFill: rgba(t.accent, 0.16), bandBorder: rgba(t.accent, 0.85), tileFill: t.dockBg, tileText: t.menuText, font: 12,
});

// Show Desktop (❖F11): with the windows out of the way, the desktop's icons take the keyboard (sdk/windows.js
// desktopFocus); bringing them back gives it to the front window again.
const showDesktop = () => {
  toggleShowDesktop();
  if (!wm.focused() && deskIconsPrefs().on) setDesktopFocus(true);
};

// chrome: borders (1 + 1) and title bar (40 + 1 separator) of Window.jsx's frame, the bar at the size Settings → Appearance →
// Window options asks (titleBarPx)
// snap (0.8.8.10, GitHub #182): a window dragged to a side of the screen takes that half, near a corner a quarter, to the
// top it fills the screen (sdk/snap.js); Settings → Desktop & Dock → Windows turns it off (settings.windowSnap)
configureWindows({ apps, workArea: areaFn, barStrip, chrome: () => ({ w: 2, h: titleBarPx(TITLE_H) + 3 }), snap: true });

// Where a dragged window would snap: a translucent rounded rectangle with the accent's edge, under the window.
function SnapPreview({ t }) {
  const p = useStore(snapPreview);
  if (!p) return null;
  const r = p.rect;
  return (
    <View style={{ position: 'absolute', left: r.x + 8, top: r.y + 8, width: r.w - 16, height: r.h - 16, borderRadius: 12, pointerEvents: 'none',
      backgroundColor: t.mode === 'dark' ? 'rgba(255,255,255,0.10)' : 'rgba(255,255,255,0.35)', border: `2px solid ${t.accent}` }} />
  );
}

// Pinned by default (the person changes the reef with «Keep in Dock»: settings.dockPinned).
const DOCK_DEFAULT = [...DOCK_ORDER, ...apps.filter((a) => a.dock && !DOCK_ORDER.includes(a.id)).map((a) => a.id)];

// Cube's own shortcuts (the common ones are in sdk/shortcuts.js); ❖⇧↑ turns the cube (cubeKeys, only while it is the effect).
const onFront = (fn) => () => { const id = wm.focused(); if (id) fn(id); };
const minimizeFront = onFront(wm.minimize);
const hideFront = onFront(hideApp);
const hideOtherApps = onFront(hideOthers);
const openForceQuit = () => wm.open('forcequit');
const frontSettings = () => { const id = wm.focused(); return id ? appSettingsItem(id) : null; };
const openFrontSettings = () => frontSettings()?.onClick();
const switchApps = (e) => openSwitcher(switcherHold(e), e.shift);
const cycleWindows = (e) => cycleAppWindows(e.shift);

const flowTable = (toggleLauncher) => [
  { id: 'launcher', keys: ['F4', 'Meta+F4'], show: ['❖', 'F4'], run: toggleLauncher, label: 'shell.shortcuts.launcher', group: 'system' },
  { id: 'showDesktop', keys: ['Meta+F11'], run: showDesktop, label: 'shell.shortcuts.showDesktop', group: 'system' },
  { id: 'switchApps', keys: switcherKeys('meta'), run: switchApps, label: 'shell.shortcuts.switchApps', group: 'windows' },
  { id: 'cycleWindows', keys: ['Meta+`', 'Meta+Shift+`'], run: cycleWindows, label: 'shell.shortcuts.cycleWindows', group: 'windows' },
  { id: 'minimize', keys: ['Meta+M'], run: minimizeFront, label: 'shell.shortcuts.minimize', group: 'windows' },
  { id: 'hide', keys: ['Meta+H'], run: hideFront, label: 'shell.shortcuts.hide', group: 'windows' },
  { id: 'hideOthers', keys: ['Meta+Alt+H'], run: hideOtherApps, label: 'shell.shortcuts.hideOthers', group: 'windows' },
  { id: 'forceQuit', keys: ['Meta+Alt+Escape'], run: openForceQuit, label: 'shell.shortcuts.forceQuit', group: 'apps' },
  { id: 'appSettings', keys: ['Meta+,'], run: openFrontSettings, when: frontSettings, label: 'shell.shortcuts.appSettings', group: 'apps' },
  ...flowDesktopKeys,
  ...cubeKeys,
];

// The reef's right-click menus open above the bubble.
const ReefMenu = ({ at, items, onClose }) => <Menu above side="right" x={at.x - 110} y={at.y} onClose={onClose} items={items} />;

function App() {
  startDeskWidgets();      // the desktop widgets' grid and data (sdk/deskwidgets.jsx), as in Workspaces
  const [s] = useTrackedSettings();   // the desktop renders again only for the settings it reads (sdk/settings.js)
  // the same tokens until a setting they read changes: a window's title or a timer re-rendering the desktop must not
  // re-render every window and widget with it (0.8.9.6.2 QA: ~4300 nodes a second while a terminal's title spun)
  const t = useMemo(() => makeTheme(s), [s]);
  const { windows, mounted, focused } = useWindows();
  const preview = useStore(snapPreview);
  const top = mounted[mounted.length - 1];
  const [launchpad, setLaunchpad] = useState(false);
  const [control, setControl] = useState(null);         // { area, at }: the display whose menu bar opened it, and the item
  const [clockPanel, setClockPanel] = useState(null);   // the same, for the clock's notifications and calendar
  const history = useStore(notifyHistory);
  const seen = useRef(0);
  if (clockPanel && history.length) seen.current = Math.max(seen.current, history[0].id);
  const unread = history.some((n) => n.id > seen.current);
  const [context, setContext] = useState(null);
  const [dockCtx, setDockCtx] = useState(null);
  const [trashCtx, setTrashCtx] = useState(null);         // where the Trash's menu opens
  const [askEmpty, setAskEmpty] = useState(false);
  const trash = useTrash();
  const launcherApps = useLauncherApps({ grid: true });     // terminal programs only when Settings → Desktop & Dock turns them on
  const dp = dockPrefs(s);
  // the work area follows the displays and the bars
  const every = menuBarEveryDisplay(s);
  useEffect(() => { configureWindows({ apps, workArea: areaFn }); }, [every, screen.mirror, screen.width, screen.height]);
  // the bar turned on for every display: windows at the top of the other displays move below their new bar
  const barsWere = useRef(every);
  useEffect(() => { if (barsWere.current !== every) { barsWere.current = every; keepWindowsInWorkAreas(); } }, [every]);
  const main = mainDisplay();
  const all = screenDisplays();
  // the bars hidden over a maximized window now (the SDK's answer; nothing else moves when one hides or returns)
  const hidden = useHiddenBars();
  // a panel opened from a bar goes on that bar's display, under the item; the same item again closes it
  const panelToggle = (set, other) => (d, at) => { other(null); set((v) => (v && v.area.id === d.id ? null : { area: d, at })); };
  // the focused window's frame decides which bar has the app's menus lit (sdk/menubarmodel.js activeBarId)
  const fw = focused ? windows.find((w) => w.id === focused) : null;
  const focusRect = fw ? wm.frame(fw) : null;
  // a panel follows its display by id (moved in Settings → Displays) and closes when that display is unplugged
  const ccArea = control && all.find((d) => d.id === control.area.id);
  const clockArea = clockPanel && all.find((d) => d.id === clockPanel.area.id);

  // F4 opens the app launcher; ❖ too, but only if released without being used in a shortcut.
  const toggleLauncher = () => { closeOverview(); setLaunchpad((v) => !v); };
  useShortcuts({ grabs: switcherGrabs(flowGrabs()), table: flowTable(toggleLauncher), onSuperTap: toggleLauncher, appsPaste: true });
  useEffect(() => addListener('keydown', (e) => { if (e.key === 'Escape' && !menuHasKeys()) { setControl(null); setClockPanel(null); setContext(null); } }), []);

  // Trackpad: a 3-finger swipe up opens the app launcher (4 fingers: the overview) and down closes
  // them; left/right switch desktops, or windows with only one desktop. See docs/TRACKPAD.md.
  useEffect(() => registerGestureActions({
    up: (g) => { if (g.fingers >= 4) { setLaunchpad(false); openOverview(); } else setLaunchpad(true); },
    down: () => { setLaunchpad(false); closeOverview(); },
    left: desktopSwipe('left'), right: desktopSwipe('right'),
  }), []);

  // Pinned and open apps; windows of the same app (Linux too) share a single icon. The app launcher
  // is a Dock item too (it moves, but can't be removed).
  // inside a Machines guest in apps mode (sdk/guestwin.js) only the windows are drawn: the host shows them one by one
  const ga = useStore(guestAppsMode);
  const entries = useDockEntries(DOCK_DEFAULT, { recents: 0 }).filter((e) => !e.launcher && e.id !== DOCK_LAUNCHER);
  const byId = new Map(entries.map((e) => [e.id, e]));
  // The desktop's own menu items (a right click on the wallpaper). With the desktop icons on, the same items go into
  // their menu, after the icons' own and before Desktop Settings… (sdk/deskicons.jsx, decision D5).
  const desktopMenu = ({ x, y }) => [
    { label: tr('shell.widgets.add'), onClick: () => widgetPicker.set({ display: displayAt(x, y) || main, x, y }) },
    { label: tr('shell.desktop.openLaunchpad'), onClick: () => setLaunchpad(true) },
    { label: tr('shell.desktops.overview'), onClick: () => toggleOverview() },
    '-',
    { label: tr('shell.menu.settings'), onClick: () => wm.open('settings') },
    { label: tr('shell.menu.about'), onClick: () => wm.open('about') },
  ];

  return (
    <ThemeProvider tokens={t}>
      <View style={{ width: '100%', height: '100%', ...(ga ? { backgroundColor: '#000' } : null) }}>
        {/* Cube has no wallpaper (theme.json "background": "aquarium"): the desktop's background is the cube's own tank,
            live, drawn by lord-server behind the windows (CubeBackground, docs/CUBE.md "The live background"). Under it,
            the still picture of the reef in the light or dark mode: what shows without a GPU, before the first picture,
            and what takes the desktop's clicks */}
        {!ga && all.map((d) => (
          <Image key={d.id + ':' + d.x} src={wallpaperSrc(findWallpaper(t.wallpapers, t.defaultWallpaper), d.w * (d.scale || 100) / 100, d.h * (d.scale || 100) / 100)} onContextMenu={(e) => setContext({ x: e.x, y: e.y })}
            style={{ position: 'absolute', left: d.x, top: d.y, width: d.w, height: d.h, objectFit: 'cover' }} />
        ))}
        {!ga && all.map((d) => <CubeBackground key={d.id + ':' + d.x} display={d} />)}
        {/* the files of the Desktop folder, the places and the apps added to the desktop (sdk/deskicons.jsx): above the
            wallpaper and under the widgets, which they flow around; nothing is drawn when they are off for Lord Flow */}
        {!ga && all.map((d) => (
          <DesktopIcons key={d.id + ':' + (d.connector || '')} display={d} area={iconAreaFor(dp, d, every)} look={cubeIconLook}
            menuItems={desktopMenu} onChangeWallpaper={null} onShowInLauncher={() => setLaunchpad(true)} />
        ))}
        {!ga && <DesktopWidgets layer="below" />}
        <WidgetDropTarget />
        <OverviewBackdrop />
        {/* keyed on the window: raising one reorders this list, and it must move, not mount again */}
        {mounted.map((w) => (
          <Fragment key={w.id}>
            {preview && w === top ? <SnapPreview t={t} /> : null}
            <Window win={w} app={getApp(w.id)} t={t} focused={w.id === focused} frameKey={windowFrameKey(w)} />
          </Fragment>
        ))}
        {!ga && <DesktopWidgets layer="above" />}
        <WidgetPicker />
        {/* Everything above the windows goes in its layer (sdk/layers.js, docs/LAYERS.md): the
            order is the layers', not this tree's, and clicks follow it. Menus go to «popover»
            by themselves (Menu.jsx). */}
        {!ga && <Layer name="menubar">
          <TideBars t={t} displays={all} every={every} mirror={screen.mirror} hidden={hidden} focused={focused} focusRect={focusRect}
            focusName={fw ? windowAppName(fw) : ''} control={control ? control.area.id : null} clock={clockPanel ? clockPanel.area.id : null} unread={unread}
            onClock={panelToggle(setClockPanel, setControl)} onControlCenter={panelToggle(setControl, setClockPanel)}
            onLaunchpad={() => setLaunchpad(true)} />
        </Layer>}
        {!ga && <Layer name="dock">
          <Reef t={t} items={entries} running={entries.filter((e) => e.running).map((e) => e.id)} area={main}
            onOpen={(id) => byId.has(id) && dockActivate(byId.get(id))}
            onContext={(id, at) => byId.has(id) && setDockCtx({ entry: byId.get(id), at })}
            onShell={() => { closeOverview(); setLaunchpad((v) => !v); }} onShellContext={(at) => setContext(at)}
            onTrash={openTrash} onTrashContext={(at) => setTrashCtx(at)} trashFull={trash.full} keepOpen={!!dockCtx || !!trashCtx} />
        </Layer>}
        {dockCtx && <ReefMenu at={dockCtx.at} onClose={() => setDockCtx(null)} items={dockMenu(byId.get(dockCtx.entry.id) || dockCtx.entry)} />}
        {trashCtx && <ReefMenu at={trashCtx} onClose={() => setTrashCtx(null)} items={trashMenu({ onEmpty: () => setAskEmpty(true) })} />}
        {askEmpty && (
          <Layer name="modal">
            <ConfirmDialog title={tr('shell.trash.confirmTitle')} detail={tr('shell.trash.confirmDetail')} okLabel={tr('shell.trash.empty')}
              cancelLabel={tr('shell.trash.cancel')} destructive area={main}
              onCancel={() => setAskEmpty(false)} onOk={() => { setAskEmpty(false); emptyTrash(); }} />
          </Layer>
        )}
        {/* Restart… and Shut Down… (sdk/power.jsx): inside the ThemeProvider, so it takes the theme's colors */}
        <Layer name="modal"><PowerDialog /></Layer>
        <AppSwitcher />
        <OverviewChrome />
        <DesktopHud />
        <LevelHud />
        {ccArea && <Layer name="popover"><ControlCenter t={t} top={MENU_H} area={ccArea} at={control.at} onClose={() => setControl(null)} /></Layer>}
        {clockArea && <Layer name="popover"><NotificationCenter t={t} top={MENU_H} area={clockArea} at={clockPanel.at} onClose={() => setClockPanel(null)} /></Layer>}
        {context && <Menu x={context.x} y={context.y} onClose={() => setContext(null)} items={desktopMenu(context)} />}
        {launchpad && <Layer name="overlay"><Launcher t={t} apps={launcherApps} onOpen={launchApp} onClose={() => setLaunchpad(false)} area={main} /></Layer>}
      </View>
    </ThemeProvider>
  );
}

startShell(<App />);
