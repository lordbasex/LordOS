// "Classic" theme — the second full appearance of LordOS: a centered taskbar with a start menu,
// pinned and open apps, a tray with quick settings and a notification panel, window snapping
// (halves, thirds, quarters) and the SDK's Overview. The apps are the same as in Flow: this theme
// only supplies the window frame and the shell, and restyles the SDK's shared controls through its
// tokens (tokens.js), so every app adapts on its own. See themes/README.md and docs/DESIGN.md.
//
//   tokens.js                   colors, materials and the shape tokens of the shared controls
//   glyphs.jsx                  drawn icons (window buttons, tray, quick settings)
//   components/Window.jsx       the frame: title at the start, buttons at the end, snap layouts
//   components/Taskbar.jsx      start, search, overview, apps, Trash, tray
//   components/StartMenu.jsx    search, pinned, recent, all apps, user and power
//   components/QuickSettings.jsx, NotificationCenter.jsx, Menu.jsx
//   placement.js                the work areas and the panels' places, with a taskbar on every display
//   deskicons.js                the desktop icons' look and this desktop's own items of their menu
import {
  startShell, settings, View, Image, Layer, screen, addListener, ThemeProvider, useSettings, useTrackedSettings, useWindows, useStore, configureWindows,
  getApp, wm, t as tr, DesktopWidgets, WidgetDropTarget, WidgetPicker, startDeskWidgets, registerGestureActions, dockPrefs, mainDisplay, screenDisplays, dockDrag, dockPoof,
  emptyTrash, ConfirmDialog, PowerDialog, findWallpaper, wallpaperIdFor, wallpaperSrc, MotionWallpaper, snapPreview, notifyHistory, setBannerPlacement, Text,
  useShortcuts, runShortcut, AppSwitcher, openSwitcher, switcherKeys, switcherGrabs, switcherHold, spotlight, launchApp, dockActivate,
  classicDesktopKeys, desktopSwipe, DesktopHud, OverviewBackdrop, OverviewChrome, openOverview, closeOverview, toggleOverview, overview, LevelHud,
  menuBarPrefs, menuBarEveryDisplay, barDisplays, pointerDisplay, keepWindowsInWorkAreas,
  guestAppsMode,
  themeStyleTokens,
  titleBarPx,
  windowFrameKey,
  DesktopIcons,
  FullscreenEdge,
} from '@lordos/sdk';
import { apps } from '@lordos/apps';
import { useEffect, useMemo, useRef, useState, Fragment } from 'react';
import { makeTheme } from './tokens.js';
import { Window, TITLE_H, MENU_H } from './components/Window.jsx';
import { Taskbar, BAR_H, barSize, taskbarEntries } from './components/Taskbar.jsx';
import { StartMenu, startBox } from './components/StartMenu.jsx';
import { QuickSettings } from './components/QuickSettings.jsx';
import { NotificationCenter } from './components/NotificationCenter.jsx';
import { Menu } from './components/Menu.jsx';
import { workAreaFor, onBar, trayPanel } from './placement.js';
import { deskLook, deskMenuItems, showDesktop } from './deskicons.js';

// The taskbar's alignment (Settings → Desktop & Dock): 'center' (default) or 'start'.
const alignOf = (s) => (s.taskbarAlign === 'start' ? 'start' : 'center');

// the work area of each display: without its taskbar (placement.js)
const areaFn = (d) => { const s = settings.get(); return workAreaFor(dockPrefs(s).taskbarPosition, d, menuBarEveryDisplay(s)); };

// chrome: borders (1 + 1) and the title bar of Window.jsx's frame
configureWindows({ apps, workArea: areaFn, chrome: () => ({ w: 2, h: titleBarPx(TITLE_H) + 2, menu: MENU_H }), snap: true });

// What is being dragged (from the bar or the start menu), and the remove cue.
function DragGhost({ t }) {
  const drag = useStore(dockDrag);
  if (!drag) return null;
  return (
    <View style={{ position: 'absolute', left: drag.x - 14, top: drag.y - 14, pointerEvents: 'none', opacity: drag.removing ? 0.5 : 0.9, alignItems: 'center' }}>
      {drag.Icon ? <drag.Icon size={28} /> : null}
      {drag.removing && (
        <View style={{ marginTop: 4, paddingHorizontal: 6, paddingVertical: 2, borderRadius: 4, backgroundColor: t.popupBg, border: `1px solid ${t.windowBorder}` }}>
          <Text style={{ fontSize: 11, color: t.text, whiteSpace: 'nowrap' }}>{tr('shell.dock.unpinCue')}</Text>
        </View>
      )}
    </View>
  );
}

// After an unpin: the button fades out where it was dropped (nothing with reduce motion).
function PoofFade() {
  const poof = useStore(dockPoof);
  const reduce = !!useStore(settings, (s) => s.reduceMotion);
  const [, tick] = useState(0);
  const p = poof ? Math.min(1, (Date.now() - poof.t0) / 300) : 1;
  useEffect(() => {
    if (!poof || p >= 1 || reduce) return undefined;
    const raf = requestAnimationFrame(() => tick((n) => n + 1));
    return () => cancelAnimationFrame(raf);
  });
  if (!poof || p >= 1 || reduce) return null;
  const k = Math.round(28 * (1 - 0.5 * p));
  return (
    <View style={{ position: 'absolute', left: poof.x - k / 2, top: poof.y - k / 2, pointerEvents: 'none', opacity: 1 - p }}>
      {poof.Icon ? <poof.Icon size={k} /> : null}
    </View>
  );
}

// Where a dragged window would snap: a translucent accent rectangle under the window.
function SnapPreview({ t }) {
  const p = useStore(snapPreview);
  if (!p) return null;
  const r = p.rect;
  return (
    <View style={{ position: 'absolute', left: r.x + 6, top: r.y + 6, width: r.w - 12, height: r.h - 12, borderRadius: 8, pointerEvents: 'none',
      backgroundColor: t.mode === 'dark' ? 'rgba(255,255,255,0.10)' : 'rgba(255,255,255,0.35)', border: `2px solid ${t.accent}` }} />
  );
}

// Classic's own shortcuts (the common ones are in sdk/shortcuts.js). `ui` is a ref to what the
// shell's state offers at that moment.
const switchApps = (e) => openSwitcher(switcherHold(e), e.shift);
const openFiles = () => launchApp('files');
const openSettings = () => launchApp('settings');
const openMonitor = () => launchApp('monitor');
const openSearch = () => spotlight.open();
const captureArea = () => runShortcut('capture.area');
function openTaskbarItem(e) {
  const entry = taskbarEntries()[e.code - 2];
  if (entry) dockActivate(entry, { toggle: false });
}
const SNAP_DIRS = { 103: 'up', 105: 'left', 106: 'right', 108: 'down' };     // physical sides, also in right-to-left languages

const classicTable = (ui) => {
  const snapFront = (e) => { const f = ui.current.focused; if (f) wm.snapKey(f, SNAP_DIRS[e.code]); };
  const closeFront = () => { const f = ui.current.focused; if (f) wm.close(f); };
  return [
    { id: 'start', keys: [], show: ['❖'], run: () => {}, label: 'shell.shortcuts.startMenu', group: 'system' },
    { id: 'searchRun', keys: ['Meta+R'], run: openSearch, label: 'shell.shortcuts.search', group: 'system' },
    { id: 'quick', keys: ['Meta+A'], run: () => ui.current.toggle('quick'), label: 'shell.shortcuts.quickSettings', group: 'system' },
    { id: 'notif', keys: ['Meta+N'], run: () => ui.current.toggle('notif'), label: 'shell.shortcuts.notifications', group: 'system' },
    { id: 'showDesktop', keys: ['Meta+D'], run: showDesktop, label: 'shell.shortcuts.showDesktop', group: 'system' },
    { id: 'files', keys: ['Meta+E'], run: openFiles, label: 'shell.shortcuts.files', group: 'system' },
    { id: 'settings', keys: ['Meta+I'], run: openSettings, label: 'shell.shortcuts.settings', group: 'system' },
    { id: 'monitor', keys: ['Ctrl+Shift+Escape'], run: openMonitor, label: 'shell.shortcuts.monitor', group: 'system' },
    { id: 'captureArea', keys: ['Meta+Shift+S'], run: captureArea, label: 'shell.shortcuts.captureArea', group: 'system' },
    { id: 'switchApps', keys: switcherKeys('alt'), run: switchApps, label: 'shell.shortcuts.switchApps', group: 'windows' },
    { id: 'snap', keys: ['Meta+ArrowLeft', 'Meta+ArrowRight', 'Meta+ArrowUp', 'Meta+ArrowDown'], show: ['❖←→↑↓'], run: snapFront, repeat: true, label: 'shell.shortcuts.snap', group: 'windows' },
    { id: 'closeWindow', keys: ['Alt+F4'], run: closeFront, label: 'shell.shortcuts.closeWindow', group: 'windows' },
    { id: 'taskbar', keys: ['Meta+1', 'Meta+2', 'Meta+3', 'Meta+4', 'Meta+5', 'Meta+6', 'Meta+7', 'Meta+8', 'Meta+9'], show: ['❖1…9'], run: openTaskbarItem, label: 'shell.shortcuts.taskbarItem', group: 'apps' },
    ...classicDesktopKeys.map((k) => (k.id === 'overview' && switcherKeys('alt').includes('Meta+Tab') ? { ...k, keys: ['Meta+W'] } : k)),
  ];
};

function App() {
  startDeskWidgets();      // the desktop widgets' grid and data (sdk/deskwidgets.jsx), as in Workspaces
  const [s] = useTrackedSettings();   // the desktop renders again only for the settings it reads (sdk/settings.js)
  // the same tokens until a setting they read changes (memo Window); the person's own accent when chosen (LordOS #481)
  const t = useMemo(() => themeStyleTokens(makeTheme(s), s), [s]);
  const { mounted, focused } = useWindows();
  const taskView = !!useStore(overview);
  const [panel, setPanel] = useState(null);           // { name: 'start' | 'quick' | 'notif', display: id } | null
  const [desk, setDesk] = useState(null);             // the desktop's right-click menu
  const [askEmpty, setAskEmpty] = useState(null);     // the display whose Trash asked to be emptied
  const history = useStore(notifyHistory);
  const seen = useRef(0);
  const pos = dockPrefs(s).taskbarPosition;
  const align = alignOf(s);
  const m = mainDisplay();
  const all = screenDisplays();
  // a taskbar on every display (the main one alone with the setting off or mirrored displays); plugging or
  // unplugging a monitor re-renders the shell (startShell's screen revision), so its bar comes and goes with it
  const every = menuBarEveryDisplay(s);
  const bars = barDisplays(all, every, screen.mirror);
  // the work area and the banners follow the bar live
  useEffect(() => {
    configureWindows({ apps, workArea: areaFn });
    setBannerPlacement(pos === 'top' ? 'top' : 'bottom');
  }, [pos, every, screen.mirror, screen.width, screen.height]);
  // the bars turned on for every display: windows at the edge of the other displays move clear of their new bar
  const barsWere = useRef(every);
  useEffect(() => { if (barsWere.current !== every) { barsWere.current = every; keepWindowsInWorkAreas(); } }, [every]);
  // a panel opened from a bar goes on that bar's display; the same button again closes it, another bar's moves it
  const toggle = (name, d) => setPanel((p) => (p && p.name === name && p.display === d.id ? null : { name, display: d.id }));
  // from the keyboard or a gesture: the bar of the display under the pointer (the main one's if it has none)
  const here = () => { const at = pointerDisplay(); return bars.find((b) => b.id === at.id) || bars.find((b) => b.main) || bars[0] || m; };
  const close = () => setPanel(null);
  // a panel follows its display by id (moved in Settings → Displays) and closes when its bar goes (unplugged, or
  // the setting turned off)
  const pd = panel ? bars.find((d) => d.id === panel.display) : null;
  const open = pd ? panel.name : null;
  useEffect(() => { if (panel && !pd) setPanel(null); });
  if (open === 'notif' && history.length) seen.current = Math.max(seen.current, history[0].id);
  const unread = history.some((n) => n.id > seen.current);

  // ❖ alone opens the start menu (only if released without being used in a shortcut); Escape closes
  // what is open. The rest of the keys are in classicTable.
  const ui = useRef(null);
  ui.current = { toggle: (name) => toggle(name, here()), here, focused };
  useShortcuts({ grabs: switcherGrabs('classic'), table: classicTable(ui), onSuperTap: () => { closeOverview(); toggle('start', here()); } });
  useEffect(() => addListener('keydown', (e) => { if (e.key === 'Escape') { setPanel(null); setDesk(null); } }), []);
  // the overview takes the place of the open panels
  useEffect(() => { if (taskView) setPanel(null); }, [taskView]);
  // trackpad: a 3-finger swipe up opens the start menu (4 fingers: the overview), down closes them;
  // left/right switch desktops, or windows with only one desktop (docs/TRACKPAD.md)
  useEffect(() => registerGestureActions({
    up: (g) => { if (g.fingers >= 4) openOverview(); else setPanel({ name: 'start', display: ui.current.here().id }); },
    down: () => { setPanel(null); closeOverview(); },
    left: desktopSwipe('left'), right: desktopSwipe('right'),
  }), []);

  // inside a Machines guest in apps mode (sdk/guestwin.js) only the windows are drawn: the host shows them one by one
  const ga = useStore(guestAppsMode);
  const isOnBar = (x, y) => onBar(pos, x, y, bars);
  const preview = useStore(snapPreview);
  const top = mounted[mounted.length - 1];
  const pm = pd || m;          // the display of the bar whose button opened the panel
  const qsAt = trayPanel(pos, 360, pm.h - BAR_H - 24, pm);
  // without the calendar (Settings → Desktop & Dock → Taskbar) the notifications' panel is shorter
  const ncH = Math.min(menuBarPrefs(s).calendar ? 760 : 460, pm.h - (pos === 'left' || pos === 'right' ? 0 : BAR_H) - 24);
  const ncAt = trayPanel(pos, 380, ncH, pm);
  const trashArea = (askEmpty != null && all.find((d) => d.id === askEmpty)) || m;
  return (
    <ThemeProvider tokens={t}>
      <View style={{ width: '100%', height: '100%', backgroundColor: ga ? '#000' : t.mode === 'dark' ? '#101216' : '#c9d3e0' }}>
        {!ga && all.map((d) => (
          <Image key={d.id + ':' + d.x} src={wallpaperSrc(findWallpaper(t.wallpapers, wallpaperIdFor(s, d)), d.w * (d.scale || 100) / 100, d.h * (d.scale || 100) / 100)}
            onContextMenu={(e) => setDesk({ x: e.x, y: e.y })}
            style={{ position: 'absolute', left: d.x, top: d.y, width: d.w, height: d.h, objectFit: 'cover' }} />
        ))}
        {!ga && all.map((d) => <MotionWallpaper key={d.id + ':' + d.x} display={d} />)}
        {/* the icons of the Desktop folder (sdk/deskicons.jsx): in each display's work area, so never under a taskbar;
            the desktop widgets are obstacles by themselves. Their menu is this desktop's menu while they are on. */}
        {!ga && all.map((d) => (
          <DesktopIcons key={'icons:' + d.id + ':' + d.x} display={d} look={deskLook}
            menuItems={deskMenuItems} onShowInLauncher={() => { closeOverview(); setPanel({ name: 'start', display: (bars.find((b) => b.id === d.id) || here()).id }); }} />
        ))}
        {!ga && <DesktopWidgets layer="below" />}
        <WidgetDropTarget />
        <OverviewBackdrop />
        {/* keyed on the window: raising one reorders this list, and it must move, not mount again */}
        {mounted.map((w) => (
          <Fragment key={w.id}>
            {preview && w === top ? <SnapPreview t={t} /> : null}
            <Window win={w} t={t} focused={!taskView && w.id === focused} app={getApp(w.id)} frameKey={windowFrameKey(w)} />
          </Fragment>
        ))}
        {!ga && <DesktopWidgets layer="above" />}
        <WidgetPicker />
        {/* a bar on each display and the panels above them: each in its layer (sdk/layers.js,
            docs/LAYERS.md), so the order and the clicks are the layers' */}
        {!ga && <Layer name="dock">
          {bars.map((d) => (
            <View key={d.id + ':' + d.x} style={{ position: 'absolute', left: d.x, top: d.y, width: d.w, height: d.h, pointerEvents: 'box-none' }}>
              {/* (0.8.10) over a full-screen desktop on this display the bar slides out and comes back at its edge */}
              <FullscreenEdge display={d} edge={pos} size={barSize(pos)} show={!!pd && pd.id === d.id}>
              <Taskbar t={t} pos={pos} align={align} area={d} start={open === 'start' && pd.id === d.id} onStart={() => { closeOverview(); toggle('start', d); }}
                onSearch={() => { closeOverview(); toggle('start', d); }} taskView={taskView} onTaskView={() => toggleOverview()}
                quick={open === 'quick' && pd.id === d.id} onQuick={() => toggle('quick', d)}
                notif={open === 'notif' && pd.id === d.id} onNotif={() => toggle('notif', d)} unread={unread}
                onEmptyTrash={() => setAskEmpty(d.id)} />
              </FullscreenEdge>
            </View>
          ))}
        </Layer>}
        {/* keyed on the display: another bar's button opens the panel anew on its own display */}
        {open === 'start' && <Layer name="overlay"><StartMenu key={pd.id} t={t} box={startBox(pos, align, pd)} onClose={close} isOnBar={isOnBar} /></Layer>}
        {open === 'quick' && <Layer name="popover"><QuickSettings key={pd.id} t={t} at={qsAt} onClose={close} isOnBar={isOnBar} /></Layer>}
        {open === 'notif' && <Layer name="popover"><NotificationCenter key={pd.id} t={t} at={ncAt} onClose={close} isOnBar={isOnBar} /></Layer>}
        {desk && (
          <Menu t={t} x={desk.x} y={desk.y} onClose={() => setDesk(null)} items={deskMenuItems({ x: desk.x, y: desk.y, wallpaper: true })} />
        )}
        <Layer name="drag">
          <DragGhost t={t} />
          <PoofFade />
        </Layer>
        {/* Restart…, Shut Down… (sdk/power.jsx) */}
        <Layer name="modal"><PowerDialog /></Layer>
        <AppSwitcher />
        <OverviewChrome />
        <DesktopHud />
        <LevelHud />
        {askEmpty != null && (
          <Layer name="modal">
            <ConfirmDialog title={tr('shell.trash.confirmTitle')} detail={tr('shell.trash.confirmDetail')} okLabel={tr('shell.trash.empty')}
              cancelLabel={tr('shell.trash.cancel')} destructive area={trashArea}
              onCancel={() => setAskEmpty(null)} onOk={() => { setAskEmpty(null); emptyTrash(); }} />
          </Layer>
        )}
      </View>
    </ThemeProvider>
  );
}

startShell(<App />);
