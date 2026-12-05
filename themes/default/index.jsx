// "Flow" theme (id default) — a menu bar and dock layout, with its own assets.
// The theme builds the desktop (wallpaper, bar, dock, app launcher, Control Center) and the
// window frames. Apps come from apps/ through the SDK.
import {
  startShell, View, Text, Image, screen, ThemeProvider, useSettings, useTrackedSettings, useWindows, configureWindows, getApp, wm, addListener, t as tr,
  useLauncherApps, launchApp, useDockEntries, dockActivate, dockMenu, dockPrefs, DOCK_LAUNCHER,
  useTrash, openTrash, emptyTrash, trashMenu, ConfirmDialog,
  DesktopWidgets, WidgetDropTarget, WidgetPicker, widgetPicker, startDeskWidgets, registerGestureActions, screenDisplays, mainDisplay, settings, Layer, PowerDialog,
  findWallpaper, wallpaperIdFor, wallpaperSrc, MotionWallpaper, useShortcuts, AppSwitcher, openSwitcher, switcherKeys, switcherGrabs, switcherHold, cycleAppWindows, hideApp, hideOthers,
  toggleShowDesktop, appSettingsItem, flowDesktopKeys, flowGrabs, desktopSwipe, DesktopHud, OverviewBackdrop, OverviewChrome,
  openOverview, closeOverview, toggleOverview, LevelHud, useStore, notifyHistory, menuBarEveryDisplay, hasBar, displayAt, keepWindowsInWorkAreas,
  menuBarPrefs, barReserved, hiddenBars, windows as windowList, activeDesktop, captureCornerForHiddenBars,
  snapPreview, titleBarPx,
  guestAppsMode,
  windowFrameKey, windowAppName, minimizedSection, cleanWindowLabel, windowMenuTitle,
} from '@lordos/sdk';
import { apps } from '@lordos/apps';
import { useEffect, useMemo, useRef, useState, Fragment } from 'react';
import { makeTheme } from './tokens.js';
import { minimizeStarts } from './minimize.js';
import { MenuBars } from './components/MenuBar.jsx';
import { Dock, LaunchpadIcon, dockThickness } from './components/Dock.jsx';
import { Window, TITLE_H } from './components/Window.jsx';
import { Launchpad } from './components/Launchpad.jsx';
import { ControlCenter } from './components/ControlCenter.jsx';
import { NotificationCenter } from './components/NotificationCenter.jsx';
import { Menu, menuHasKeys } from './components/Menu.jsx';

const MENU_H = 28;
// The defaults: Files first and the app launcher after it; the Trash is always last (sdk/dockmodel.js).
const DOCK_ORDER = ['files', DOCK_LAUNCHER, 'terminal', 'calculator', 'settings', 'about'];

// Area for windows: below the menu bar and without the Dock's side (unless it hides, always or only under windows),
// so maximized and new windows don't end up under the Dock.
// Several displays (docs/DISPLAYS.md): the Dock goes on the main one; the menu bar on every display (each one's work
// area starts below its own bar) unless Settings → Desktop & Dock → Menu Bar → "Show the menu bar on every display"
// is off or the displays are mirrored, then only on the main one (sdk/menubarmodel.js hasBar).
// Menu Bar → "Hide the menu bar when a window is maximized" (menuBar.autohide, off unless turned on): a display with a
// maximized window in view gives it the bar's height too, and the bar comes back over it at the top edge
// (sdk/menubarmodel.js barReserved, MenuBar.jsx useReveal). The SDK asks this function on demand (wm.frame, snapping,
// the Wayland side's work areas), so it reads the windows as they are then; it never asks for a window's frame, which
// is this area. o.steady: as if every bar were shown (sdk/windows.js workAreaOf: the desktop widgets stay put).
function workAreaFor(p, d, reserved) {
  const bar = reserved ? MENU_H : 0;
  const a = { x: d.x, y: d.y + bar, w: d.w, h: d.h - bar };
  if (!d.main || p.dockAutohide) return a;
  const k = dockThickness(p.dockSize);
  if (p.dockPosition === 'left') { a.x += k; a.w -= k; }
  else if (p.dockPosition === 'right') a.w -= k;
  else a.h -= k;
  return a;
}
// The capture indicator is a security indicator and lives in the bar: while a bar is hidden the SDK draws its corner
// pill on that display, as on full screen (sdk/capturestatus.jsx CaptureCorner; MenuBar.jsx says when a bar is in view).
captureCornerForHiddenBars();
const barHide = (s, o) => (menuBarPrefs(s).autohide && !(o && o.steady) ? { windows: windowList.get(), active: activeDesktop.get(), displays: screen.displays } : null);
const areaFn = (d, o) => { const s = settings.get(); return workAreaFor(dockPrefs(s), d, barReserved(d, menuBarEveryDisplay(s), screen.mirror, barHide(s, o))); };

// chrome: borders (1 + 1) and title bar (40 + 1 separator) of Window.jsx's frame, the bar at the size Settings → Appearance →
// Window options asks (titleBarPx)
// snap (0.8.8.10, GitHub #182): a window dragged to a side of the screen takes that half, near a corner a quarter, to the
// top it fills the screen (sdk/snap.js); Settings → Desktop & Dock → Windows turns it off (settings.windowSnap)
configureWindows({ apps, workArea: areaFn, chrome: () => ({ w: 2, h: titleBarPx(TITLE_H) + 3 }), snap: true });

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

// Pinned by default (the user changes the Dock by dragging and with «Keep in Dock»: settings.dockPinned).
const DOCK_DEFAULT = [...DOCK_ORDER, ...apps.filter((a) => a.dock && !DOCK_ORDER.includes(a.id)).map((a) => a.id)];

// Minimize effect: a window that was just minimized stays drawn for MIN_MS, shrinking towards the
// Dock (transform: scale, painted from a cached raster by lord-server; layout doesn't change). With Reduce motion
// none starts (minimize.js).
const MIN_MS = 260;
function useMinimizing(windows) {
  const prev = useRef(new Map());
  const [anim, setAnim] = useState([]);                 // [{ id, t0 }]
  useEffect(() => {
    const started = minimizeStarts(windows, prev.current, { reduce: !!settings.get().reduceMotion });
    if (started.length) setAnim((a) => [...a.filter((x) => !started.some((y) => y.id === x.id)), ...started]);
  }, [windows]);
  const [, tick] = useState(0);
  useEffect(() => {
    if (!anim.length) return undefined;
    let raf = requestAnimationFrame(function step() {
      const now = Date.now();
      if (anim.some((x) => now - x.t0 >= MIN_MS)) setAnim((a) => a.filter((x) => now - x.t0 < MIN_MS));
      else { tick((n) => n + 1); raf = requestAnimationFrame(step); }
    });
    return () => cancelAnimationFrame(raf);
  }, [anim]);
  const now = Date.now();
  return anim.map((x) => ({ win: windows.find((w) => w.id === x.id), p: Math.min(1, (now - x.t0) / MIN_MS) }))
    .filter((x) => x.win && x.win.minimized);
}

// Flow's own shortcuts (the common ones are in sdk/shortcuts.js).
const onFront = (fn) => () => { const id = wm.focused(); if (id) fn(id); };
const minimizeFront = onFront(wm.minimize);
const hideFront = onFront(hideApp);
const hideOtherApps = onFront(hideOthers);
const openForceQuit = () => wm.open('forcequit');
const toggleDockAutohide = () => settings.set({ dockAutohide: !dockPrefs(settings.get()).dockAutohide });
const frontSettings = () => { const id = wm.focused(); return id ? appSettingsItem(id) : null; };
const openFrontSettings = () => frontSettings()?.onClick();
const switchApps = (e) => openSwitcher(switcherHold(e), e.shift);
const cycleWindows = (e) => cycleAppWindows(e.shift);

const flowTable = (toggleLauncher) => [
  { id: 'launcher', keys: ['F4', 'Meta+F4'], show: ['❖', 'F4'], run: toggleLauncher, label: 'shell.shortcuts.launcher', group: 'system' },
  { id: 'showDesktop', keys: ['Meta+F11'], run: toggleShowDesktop, label: 'shell.shortcuts.showDesktop', group: 'system' },
  { id: 'dockAutohide', keys: ['Meta+Alt+D'], run: toggleDockAutohide, label: 'shell.shortcuts.dockAutohide', group: 'system' },
  { id: 'switchApps', keys: switcherKeys('meta'), run: switchApps, label: 'shell.shortcuts.switchApps', group: 'windows' },
  { id: 'cycleWindows', keys: ['Meta+`', 'Meta+Shift+`'], run: cycleWindows, label: 'shell.shortcuts.cycleWindows', group: 'windows' },
  { id: 'minimize', keys: ['Meta+M'], run: minimizeFront, label: 'shell.shortcuts.minimize', group: 'windows' },
  { id: 'hide', keys: ['Meta+H'], run: hideFront, label: 'shell.shortcuts.hide', group: 'windows' },
  { id: 'hideOthers', keys: ['Meta+Alt+H'], run: hideOtherApps, label: 'shell.shortcuts.hideOthers', group: 'windows' },
  { id: 'forceQuit', keys: ['Meta+Alt+Escape'], run: openForceQuit, label: 'shell.shortcuts.forceQuit', group: 'apps' },
  { id: 'appSettings', keys: ['Meta+,'], run: openFrontSettings, when: frontSettings, label: 'shell.shortcuts.appSettings', group: 'apps' },
  ...flowDesktopKeys,
];

// The Dock's right-click menus open toward the inside of the screen, next to the icon.
function DockMenu({ pos, at, items, onClose }) {
  return pos === 'bottom'
    ? <Menu above side="right" x={at.x - 110} y={at.y} onClose={onClose} items={items} />
    : <Menu centered side={pos === 'left' ? 'right' : 'left'} x={at.x} y={at.y} onClose={onClose} items={items} />;
}

function App() {
  startDeskWidgets();      // the desktop widgets' grid and data (sdk/deskwidgets.jsx), as in Workspaces
  const [s] = useTrackedSettings();   // the desktop renders again only for the settings it reads (sdk/settings.js)
  // the same tokens until a setting they read changes: a window's title or a timer re-rendering the desktop must not
  // re-render every window and widget with it (0.8.9.6.2 QA: ~4300 nodes a second while a terminal's title spun)
  const t = useMemo(() => makeTheme(s), [s]);
  const { windows, mounted, focused, desktop } = useWindows();
  const preview = useStore(snapPreview);
  const top = mounted[mounted.length - 1];
  const minimizing = useMinimizing(windows);
  const minFx = (id) => { const m = minimizing.find((x) => x.win.id === id); return m ? { p: m.p, x: main.x + main.w / 2, y: main.y + main.h - 36 } : undefined; };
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
  // the work area follows the Dock live (position, size, auto-hide, another screen)
  const every = menuBarEveryDisplay(s);
  useEffect(() => { configureWindows({ apps, workArea: areaFn }); },
    [dp.dockPosition, dp.dockSize, dp.dockAutohide, every, screen.mirror, screen.width, screen.height]);
  // the bar turned on for every display: windows at the top of the other displays move below their new bar
  const barsWere = useRef(every);
  useEffect(() => { if (barsWere.current !== every) { barsWere.current = every; keepWindowsInWorkAreas(); } }, [every]);
  const main = mainDisplay();
  const all = screenDisplays();
  // the bars hidden over a maximized window now (sdk/menubarmodel.js hiddenBars, from the windows this render draws).
  // The work area follows by itself (areaFn reads the windows); a bar that comes back (its last maximized window was
  // restored, minimized, closed or moved away, the desktop changed, the switch was turned off) moves the windows left
  // at the top of that display below it, as when the bar is turned on for every display
  const autohide = menuBarPrefs(s).autohide;
  const hidden = hiddenBars(all, every, screen.mirror, autohide ? { windows, active: desktop, displays: all } : null).join(',');
  const hiddenWere = useRef(hidden);
  useEffect(() => {
    const was = hiddenWere.current ? hiddenWere.current.split(',') : [], now = hidden ? hidden.split(',') : [];
    hiddenWere.current = hidden;
    if (was.some((id) => !now.includes(id))) keepWindowsInWorkAreas();
  }, [hidden]);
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
  const entries = useDockEntries(DOCK_DEFAULT, { recents: dp.dockRecents ? 3 : 0, launcher: { Icon: LaunchpadIcon, onOpen: () => setLaunchpad(true) } });
  const byId = new Map(entries.map((e) => [e.id, e]));
  // (GitHub #314) minimized windows in their own section of the Dock, when Settings → Desktop & Dock asks for it
  const minimized = minimizedSection(entries, dp.dockMinimized).map((m) => {
    const e = byId.get(m.entry), w = e.windows.find((x) => x.id === m.win);
    return { ...m, Icon: e.Icon, name: cleanWindowLabel(windowMenuTitle(w)) || e.name };
  });

  return (
    <ThemeProvider tokens={t}>
      <View style={{ width: '100%', height: '100%', ...(ga ? { backgroundColor: '#000' } : null) }}>
        {!ga && all.map((d) => (
          <Image key={d.id + ':' + d.x} src={wallpaperSrc(findWallpaper(t.wallpapers, wallpaperIdFor(s, d)), d.w * (d.scale || 100) / 100, d.h * (d.scale || 100) / 100)} onContextMenu={(e) => setContext({ x: e.x, y: e.y })}
            style={{ position: 'absolute', left: d.x, top: d.y, width: d.w, height: d.h, objectFit: 'cover' }} />
        ))}
        {!ga && all.map((d) => <MotionWallpaper key={d.id + ':' + d.x} display={d} />)}
        {!ga && <DesktopWidgets layer="below" />}
        <WidgetDropTarget />
        <OverviewBackdrop />
        {/* keyed on the window: raising one reorders this list, and it must move, not mount again */}
        {mounted.map((w) => (
          <Fragment key={w.id}>
            {preview && w === top ? <SnapPreview t={t} /> : null}
            <Window win={w} app={getApp(w.id)} t={t} focused={w.id === focused} fx={minFx(w.id)} frameKey={windowFrameKey(w)} />
          </Fragment>
        ))}
        {minimizing.filter((x) => !mounted.includes(x.win)).map(({ win }) => <Window key={win.id} win={win} app={getApp(win.id)} t={t} focused={false} fx={minFx(win.id)} frameKey={windowFrameKey(win)} />)}
        {!ga && <DesktopWidgets layer="above" />}
        <WidgetPicker />
        {/* Everything above the windows goes in its layer (sdk/layers.js, docs/LAYERS.md): the
            order is the layers', not this tree's, and clicks follow it. Menus go to «popover»
            by themselves (Menu.jsx). */}
        {!ga && <Layer name="menubar">
          <MenuBars t={t} height={MENU_H} displays={all} every={every} mirror={screen.mirror} hidden={hidden} focused={focused} focusRect={focusRect}
            focusName={fw ? windowAppName(fw) : ''} control={control ? control.area.id : null} clock={clockPanel ? clockPanel.area.id : null} unread={unread}
            onClock={panelToggle(setClockPanel, setControl)} onControlCenter={panelToggle(setControl, setClockPanel)}
            onLaunchpad={() => setLaunchpad(true)} />
        </Layer>}
        {!ga && <Layer name="dock">
        <Dock t={t} items={entries} running={entries.filter((e) => e.running).map((e) => e.id)}
          onOpen={(id) => byId.has(id) && dockActivate(byId.get(id))}
          onContext={(id, at) => byId.has(id) && setDockCtx({ entry: byId.get(id), at })}
          onTrash={openTrash} onTrashContext={(at) => setTrashCtx(at)} trashFull={trash.full}
          position={dp.dockPosition} size={dp.dockSize} magnify={dp.dockMagnify} maxSize={dp.dockMagnifySize}
          hideMode={dp.dockHide} top={MENU_H} keepOpen={!!dockCtx || !!trashCtx} area={main}
          minimized={minimized} onRestore={(id) => wm.focus(id)} />
        </Layer>}
        {dockCtx && <DockMenu pos={dp.dockPosition} at={dockCtx.at} onClose={() => setDockCtx(null)} items={dockMenu(byId.get(dockCtx.entry.id) || dockCtx.entry)} />}
        {trashCtx && <DockMenu pos={dp.dockPosition} at={trashCtx} onClose={() => setTrashCtx(null)} items={trashMenu({ onEmpty: () => setAskEmpty(true) })} />}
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
        {context && (
          <Menu x={context.x} y={context.y} onClose={() => setContext(null)} items={[
            { label: tr('shell.desktop.wallpaper'), onClick: () => { const d = displayAt(context.x, context.y); setControl({ area: hasBar(d, every, screen.mirror) ? d : main, at: null }); } },
            { label: tr('shell.widgets.add'), onClick: () => widgetPicker.set({ display: displayAt(context.x, context.y) || main, x: context.x, y: context.y }) },
            { label: tr('shell.desktop.openLaunchpad'), onClick: () => setLaunchpad(true) },
            { label: tr('shell.desktops.overview'), onClick: () => toggleOverview() },
            '-',
            { label: tr('shell.menu.settings'), onClick: () => wm.open('settings') },
            { label: tr('shell.menu.about'), onClick: () => wm.open('about') },
          ]} />
        )}
        {launchpad && <Layer name="overlay"><Launchpad t={t} apps={launcherApps} onOpen={launchApp} onClose={() => setLaunchpad(false)} area={main} /></Layer>}
      </View>
    </ThemeProvider>
  );
}

startShell(<App />);
