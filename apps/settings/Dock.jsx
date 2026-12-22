// Settings → Desktop & Dock: Dock position (bottom, left, right), size, magnification, hiding (never,
// only while a window covers it, always: issue #46) and recent apps; in the Classic theme, the taskbar
// position. Saved in settings.json (sdk/dock.js: DOCK_DEFAULTS) and the theme applies it live, including
// the work area. «Reset Dock to defaults» puts the theme's apps back (dock.reset), after a confirmation in the page.
// Menu Bar (Taskbar in Classic) and Control Center: what the bar and the panel show (issue #58,
// sdk/menubarmodel.js); everything is on until the user turns it off, but the clipboard icon and, in Flow, hiding the
// bar over a maximized window (menuBar.hide, a mode: 'never' or 'maximized'). Title bars: the side of the window buttons in
// both themes (sdk/windowbuttons.js, issue #58). Their size, ❖ + drag and the Window menu's tiling options are in
// Appearance → Window options (WindowPrefs.jsx, #151, #219).
// App launcher (0.8.10, every style): terminal programs in the launcher's grid (settings.launcherTerminalApps,
// sdk/launchergridmodel.js), off by default.
// (0.8.9.6.3) A style other than Flow and Classic gets only the sections it follows (theme.json "supports",
// sdk/thememeta.js themeSupports): its own options, the desktops (every style), and the Dock, Menu Bar, Control Center,
// snapping and title bar sections when it lists dock, menuBar, controlCenter, snap and windowButtonSide.
// Desktop icons (#307): DesktopIcons.jsx, its on/off switch first, in every style that draws them (Flow,
// Classic, and any other that lists desktopIcons in "supports").
import {
  View, Text, Button, useTheme, useLocale, useSettings, Toggle, Slider, Segmented, dockPrefs, dockHideSettings, DOCK_HIDE_MODES, DOCK_SIZE_MIN, DOCK_SIZE_MAX, DOCK_MAGNIFY_MAX, dock, themes,
  spacing, typeScale, menuBarPrefs, menuBarPatch, barHideMode, barHidePatch, cleanerItemShown, getApp, menuBarEveryDisplay,
  themeSupports, themeHides, useStore, statusItems, shownStatusIds, savedBarOrder, barOrder, barOrderMove, barOrderReset,
  barLookPrefs, barLookPatch, BAR_TEXT_TONES, appName, ToolbarButton, useTrayItems, trayNames,
} from '@lordos/sdk';
import { useState } from 'react';
import { Stack, Section, SettingRow, Actions, Note } from './ui.jsx';
import { DesktopsSection } from './Desktops.jsx';
import { ThemeOptions } from './ThemeExtras.jsx';
import { WindowSideRow } from './WindowPrefs.jsx';
import { DesktopIconsSection } from './DesktopIcons.jsx';

// A small picture of the screen with the Dock (or the taskbar) on the chosen side.
function Preview({ side, t }) {
  const W = 96, H = 60, k = 6;
  const bar = side === 'bottom' ? { left: 24, right: 24, bottom: 3, height: k }
    : side === 'top' ? { left: 0, right: 0, top: 0, height: k }
      : side === 'left' ? { left: 3, top: 14, bottom: 10, width: k } : { right: 3, top: 14, bottom: 10, width: k };
  return (
    <View style={{ width: W, height: H, borderRadius: 7, overflow: 'hidden', background: 'linear-gradient(135deg, #4b3aa8, #c0457a)',
      border: `1px solid ${t.separator}`, direction: 'ltr' }}>
      <View style={{ position: 'absolute', left: 0, right: 0, top: 0, height: 4, backgroundColor: 'rgba(0,0,0,0.35)' }} />
      <View style={{ position: 'absolute', ...bar, borderRadius: 3, backgroundColor: 'rgba(255,255,255,0.8)' }} />
    </View>
  );
}

// The sides as picture tiles (like Appearance), the chosen one ringed in the accent color.
function SidePicker({ value, sides, onChange }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  return (
    <View style={{ flexDirection: 'row', flexWrap: 'wrap', justifyContent: 'center', gap: spacing.l, paddingVertical: spacing.m }}>
      {sides.map((v) => (
        <View key={v} onClick={() => onChange(v)} style={{ alignItems: 'center', gap: 6 }}>
          <View style={{ padding: 2, borderRadius: 9, border: `2px solid ${value === v ? t.accent : 'transparent'}` }}>
            <Preview side={v} t={t} />
          </View>
          <Text style={{ fontSize: typeScale.callout, fontWeight: value === v ? 600 : 400, color: t.text }}>{tr(`settings.dock.${v}`)}</Text>
        </View>
      ))}
    </View>
  );
}

function SizeSlider({ value, min, max, onChange }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const cap = { fontSize: typeScale.caption, color: t.textDim };
  return (
    <View style={{ flexDirection: 'row', alignItems: 'center', gap: spacing.s }}>
      <Text style={cap}>{tr('settings.dock.small')}</Text>
      <Slider value={value} min={min} max={max} width={150} onChange={(v) => onChange(Math.round(v))} />
      <Text style={cap}>{tr('settings.dock.large')}</Text>
    </View>
  );
}

// The pinned apps back to the theme's: the button asks first, in place (never alert()).
function ResetDock({ classic }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const [ask, setAsk] = useState(false);
  const [done, setDone] = useState(false);
  return (
    <Section footer={tr(classic ? 'settings.dock.resetHintTaskbar' : 'settings.dock.resetHint')}>
      {ask ? (
        <View style={{ gap: spacing.s, paddingVertical: spacing.s }}>
          <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text, textAlign: 'start' }}>{tr('settings.dock.resetAsk')}</Text>
          <Text style={{ fontSize: typeScale.callout, color: t.textDim, textAlign: 'start' }}>{tr('settings.dock.resetDetail')}</Text>
          <Actions>
            <Button label={tr('settings.dock.resetCancel')} onClick={() => setAsk(false)} />
            <Button primary label={tr('settings.dock.resetConfirm')} onClick={() => { dock.reset(); setAsk(false); setDone(true); }} />
          </Actions>
        </View>
      ) : (
        <SettingRow label={tr(classic ? 'settings.dock.resetTaskbar' : 'settings.dock.reset')} hint={done ? tr('settings.dock.resetDone') : undefined}>
          <Button label={tr('settings.dock.resetButton')} onClick={() => { setDone(false); setAsk(true); }} />
        </SettingRow>
      )}
    </Section>
  );
}

// What the bar shows next to the clock, in both themes. The Cleaner item (the crown) shares its key with
// Cleaner → Settings. autohide: the row that hides Flow's bar over a maximized window (settings.menuBar.hide,
// sdk/menubarmodel.js barHideMode), only on Flow's page: no other style hides its bar yet. An ordinary appearance
// switch, like "Hide the Dock": the capture indicator doesn't depend on the bar (sdk/capturestatus.jsx CaptureCorner).
function MenuBarSection({ classic, flow, look, autohide = false }) {
  const { t: tr } = useLocale();
  const [s, set] = useSettings();
  const p = menuBarPrefs(s);
  const items = useStore(statusItems);
  // text: the row's own text keys when they differ from the setting's (the taskbar's wording in Classic)
  const row = (key, on, hint, text = key) => (
    <SettingRow key={key} label={tr(`settings.dock.menubar.${text}`)} hint={hint ? tr(`settings.dock.menubar.${text}Hint`) : undefined}>
      <Toggle small on={on} onChange={(v) => set(menuBarPatch(s, key, v))} />
    </SettingRow>
  );
  // (GitHub #311) the items a computer doesn't have get no switch: the battery's only where one is registered
  const has = (id) => items.some((x) => x.id === id);
  return (
    <>
      <Section title={tr(classic ? 'settings.dock.menubar.titleTaskbar' : 'settings.dock.menubar.title')} footer={tr('settings.dock.menubar.footer')}>
        {/* a full bar on each display: Flow's menu bar, Classic's taskbar (the same setting) */}
        {row('everyDisplay', menuBarEveryDisplay(s), true, classic ? 'everyDisplayTaskbar' : 'everyDisplay')}
        {autohide ? (
          <SettingRow label={tr('settings.dock.menubar.autohide')} hint={tr('settings.dock.menubar.autohideHint')}>
            <Toggle small on={barHideMode(s) === 'maximized'} onChange={(v) => set(barHidePatch(s, v ? 'maximized' : 'never'))} />
          </SettingRow>
        ) : null}
        {getApp('cleaner') ? row('cleaner', cleanerItemShown(s), true) : null}
        {row('keyboard', p.keyboard, true)}
        {row('osk', p.osk, true)}
        {row('bell', p.bell, true)}
        {row('calendar', p.calendar, true)}
        {row('clipboard', p.clipboard, true)}
        {getApp('backup') ? row('backup', p.backup, true) : null}
        {flow || classic ? row('search', p.search, true) : null}
        {has('battery') ? row('battery', p.battery) : null}
        {has('network') ? row('network', p.network, true) : null}
      </Section>
      {look ? <BarLookSection /> : null}
      <BarOrderSection builtIn={flow ? ['keyboard', 'search', 'bell'] : []} />
    </>
  );
}

// (GitHub #313) How see-through the bar is, for a style whose bar follows it (Flow; a style that lists "barOpacity").
// 100 % is the style's own look and the default. With Appearance → Transparency off the bar is solid and these rest.
function BarLookSection() {
  const t = useTheme();
  const { t: tr } = useLocale();
  const [s, set] = useSettings();
  const p = barLookPrefs(s);
  const off = s.effects === false;
  const cap = { fontSize: typeScale.caption, color: t.textDim, minWidth: 34, textAlign: 'end' };
  return (
    <Section footer={tr('settings.dock.menubar.opacityHint')}>
      <SettingRow label={tr('settings.dock.menubar.opacity')} disabled={off}>
        <View style={{ flexDirection: 'row', alignItems: 'center', gap: spacing.s }}>
          <Slider value={p.opacity} min={0} max={100} width={150} onChange={(v) => { if (!off) set(barLookPatch(s, 'opacity', Math.round(v / 5) * 5)); }} />
          <Text style={cap}>{`${p.opacity} %`}</Text>
        </View>
      </SettingRow>
      {p.opacity < 100 ? (
        <SettingRow label={tr('settings.dock.menubar.solidCovered')} disabled={off}>
          <Toggle small on={p.solidCovered} onChange={(v) => { if (!off) set(barLookPatch(s, 'solidCovered', v)); }} />
        </SettingRow>
      ) : null}
      {p.opacity < 100 ? (
        <SettingRow label={tr('settings.dock.menubar.text')} disabled={off}>
          <Segmented small appearance="neutral" value={p.text} onChange={(v) => { if (!off) set(barLookPatch(s, 'text', v)); }}
            options={BAR_TEXT_TONES.map((v) => [v, tr(v === 'auto' ? 'settings.appearance.mode.auto' : v === 'light' ? 'settings.light' : 'settings.dark')])} />
        </SettingRow>
      ) : null}
    </Section>
  );
}

// (GitHub #311) The order of the items that can move, in every style that draws them (sdk/statusitems.js follows it;
// Flow's bar places its own keyboard layout, search and bell among them). The privacy indicators, the Control Center
// and the clock keep their places. builtIn: the style's own movable buttons, in its bar's order.
function BarOrderSection({ builtIn }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const [s, set] = useSettings();
  const list = useStore(statusItems);
  const p = menuBarPrefs(s);
  const on = { keyboard: p.keyboard, search: p.search, bell: p.bell, osk: p.osk, clipboard: p.clipboard, backup: p.backup, cleaner: cleanerItemShown(s) };
  const status = shownStatusIds(list, { menuBar: { ...(s.menuBar || {}), order: undefined } });
  const first = builtIn.filter((x) => x === 'keyboard'), last = builtIn.filter((x) => x !== 'keyboard');
  const known = [...first, ...status, ...last].filter((id) => on[id] !== false);
  const ids = barOrder(known, savedBarOrder(s));
  const tray = useTrayItems();
  if (ids.length < 2) return null;
  // an app's tray item by its title (or its tooltip), never the number lord-server gave it; "App icon" when it has none
  const trayOf = trayNames(ids.filter((id) => id.startsWith('tray:')).map((id) => id.slice(5)), tray, tr('settings.dock.menubar.trayItem'));
  const name = (id) => {
    if (id.startsWith('app:')) return appName(getApp(id.slice(4))) || id.slice(4);
    if (id.startsWith('machines:')) return appName(getApp('machines')) || id;
    if (id.startsWith('tray:')) return trayOf[id.slice(5)];
    if (id === 'cloud') return tr('settings.section.cloud');
    if (id === 'clock') return tr('clock.tab.alarms');
    return tr(`settings.dock.menubar.${id}`);
  };
  return (
    <Section title={tr('settings.dock.menubar.order')} footer={tr('settings.dock.menubar.orderHint')}>
      {ids.map((id, i) => (
        <View key={id} style={{ flexDirection: 'row', alignItems: 'center', gap: spacing.s, minHeight: 30 }}>
          <Text style={{ flex: 1, minWidth: 0, fontSize: typeScale.body, color: t.text, textAlign: 'start', whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis' }}>{name(id)}</Text>
          <ToolbarButton small icon="↑" title={tr('settings.lang.up')} disabled={i === 0} onClick={() => set(barOrderMove(s, ids, id, -1))} />
          <ToolbarButton small icon="↓" title={tr('settings.lang.down')} disabled={i === ids.length - 1} onClick={() => set(barOrderMove(s, ids, id, 1))} />
        </View>
      ))}
      {savedBarOrder(s) ? <Actions><Button label={tr('settings.dock.menubar.orderReset')} onClick={() => set(barOrderReset(s))} /></Actions> : null}
    </Section>
  );
}

// Flow's Control Center: the tiles that can go (issue #114 added Do Not Disturb, Night Light, brightness and Log
// Out, all shown unless turned off). Dark mode, transparency, sound and the wallpaper stay.
function ControlCenterSection() {
  const { t: tr } = useLocale();
  const [s, set] = useSettings();
  const p = menuBarPrefs(s);
  const row = (key, hint) => (    // ccSystem → settings.dock.cc.system
    <SettingRow key={key} label={tr(`settings.dock.cc.${key.slice(2).toLowerCase()}`)} hint={hint ? tr(`settings.dock.cc.${key.slice(2).toLowerCase()}Hint`) : undefined}>
      <Toggle small on={p[key]} onChange={(v) => set(menuBarPatch(s, key, v))} />
    </SettingRow>
  );
  return (
    <Section title={tr('settings.dock.cc.title')} footer={tr('settings.dock.cc.footer')}>
      {row('ccSystem', true)}
      {row('ccNetwork')}
      {row('ccWifi', true)}
      {row('ccBluetooth', true)}
      {row('ccDnd')}
      {row('ccNight')}
      {row('ccBrightness', true)}
      {row('ccLogout', true)}
      {row('ccMedia', true)}
    </Section>
  );
}

// Where the close, minimize and maximize buttons go in the style in use: left or right, remembered per style (0.8.9.6.3:
// the same row as Appearance → Style settings → Windows, WindowSideRow; Linux apps that draw their own title bar and
// browsers with their tabs in it follow it too). Nothing when the style doesn't let the person move them.
function WindowsSection() {
  const { t: tr } = useLocale();
  const info = themes.info();
  if (!info || !themeSupports(info, 'windowButtonSide')) return null;
  return (
    <Section title={tr('settings.dock.windows.title')} footer={tr('settings.dock.windows.sideHint')}>
      <WindowSideRow theme={info} />
    </Section>
  );
}

// Dragging a window to an edge of the screen snaps it (0.8.8.10, GitHub #182; sdk/snap.js snapAllowed): every theme
// that snaps follows this switch, on by default.
function SnapSection() {
  const { t: tr } = useLocale();
  const [s, set] = useSettings();
  return (
    <Section footer={tr('settings.dock.snap.footer')}>
      <SettingRow label={tr('settings.dock.snap.label')}>
        <Toggle small on={s.windowSnap !== false} onChange={(windowSnap) => set({ windowSnap })} />
      </SettingRow>
    </Section>
  );
}

// (GitHub #427) "Minimize on click": a click on the app in front minimizes its windows, another brings them back
// (sdk/dock.js dockActivate, dockmodel.js dockClickAction). Off by default: a click only brings the app up.
function ClickMinimizeRow() {
  const { t: tr } = useLocale();
  const [s, set] = useSettings();
  return (
    <SettingRow label={tr('settings.dock.clickMinimize')} hint={tr('settings.dock.clickMinimizeHint')}>
      <Toggle small on={dockPrefs(s).dockClickMinimize} onChange={(dockClickMinimize) => set({ dockClickMinimize })} />
    </SettingRow>
  );
}
const ClickMinimizeSection = () => <Section><ClickMinimizeRow /></Section>;

// Flow's Dock: its side, size, magnification, hiding and recent apps.
function DockSections({ minimized = false, clickMinimize = true }) {
  const { t: tr } = useLocale();
  const [s, set] = useSettings();
  const p = dockPrefs(s);
  return (
    <>
      <Section title={tr('settings.dock.position')} footer={tr('settings.dock.sidesHint')}>
        <SidePicker value={p.dockPosition} sides={['left', 'bottom', 'right']} onChange={(v) => set({ dockPosition: v })} />
      </Section>
      <Section>
        <SettingRow label={tr('settings.dock.size')}>
          <SizeSlider value={p.dockSize} min={DOCK_SIZE_MIN} max={DOCK_SIZE_MAX} onChange={(dockSize) => set({ dockSize })} />
        </SettingRow>
        <SettingRow label={tr('settings.dock.magnify')} hint={tr('settings.dock.magnifyHint')}>
          <Toggle small on={p.dockMagnify} onChange={(dockMagnify) => set({ dockMagnify })} />
        </SettingRow>
        {p.dockMagnify && (
          <SettingRow label={tr('settings.dock.magnifySize')}>
            <SizeSlider value={p.dockMagnifySize} min={p.dockSize} max={DOCK_MAGNIFY_MAX} onChange={(dockMagnifySize) => set({ dockMagnifySize })} />
          </SettingRow>
        )}
      </Section>
      <Section>
        <SettingRow label={tr('settings.dock.autohide')} hint={tr(`settings.dock.hideHint.${p.dockHide}`)}>
          <Segmented small appearance="neutral" value={p.dockHide} onChange={(mode) => set(dockHideSettings(mode))}
            options={DOCK_HIDE_MODES.map((m) => [m, tr(`settings.dock.hide.${m}`)])} />
        </SettingRow>
        <SettingRow label={tr('settings.dock.recents')} hint={tr('settings.dock.recentsHint')}>
          <Toggle small on={p.dockRecents} onChange={(dockRecents) => set({ dockRecents })} />
        </SettingRow>
        {/* (GitHub #314) minimized windows in a section of their own next to the Trash; off: into the app's icon */}
        {minimized ? (
          <SettingRow label={tr('settings.dock.minimized')} hint={tr('settings.dock.minimizedHint')}>
            <Toggle small on={p.dockMinimized} onChange={(dockMinimized) => set({ dockMinimized })} />
          </SettingRow>
        ) : null}
        {clickMinimize ? <ClickMinimizeRow /> : null}
      </Section>
    </>
  );
}

// App launcher: whether terminal programs (fish, htop, mc, xterm, foot…) show in the launcher's grid. Off, they still open
// from the Dock and Open with, and the system search finds them.
function LauncherSection() {
  const { t: tr } = useLocale();
  const [s, set] = useSettings();
  return (
    <Section title={tr('settings.dock.launcher')}>
      <SettingRow label={tr('settings.dock.launcherTerminal')} hint={tr('settings.dock.launcherTerminalHint')}>
        <Toggle small on={s.launcherTerminalApps === true} onChange={(launcherTerminalApps) => set({ launcherTerminalApps })} />
      </SettingRow>
    </Section>
  );
}

const PAGE_SUPPORTS = ['desktopIcons', 'dock', 'menuBar', 'controlCenter', 'snap', 'windowButtonSide', 'dockClickMinimize'];

export function DockSettings() {
  const { t: tr } = useLocale();
  const [s, set] = useSettings();
  const p = dockPrefs(s);
  const current = themes.current();
  const classic = current === 'classic';
  // a style Settings doesn't know by id (Workspaces, Luna, a community one): its own choices (theme.json "options"),
  // the desktops, and only the sections it follows (theme.json "supports", 0.8.9.6.3)
  const info = classic || current === 'default' ? null : themes.info();
  if (info) {
    const has = (k) => themeSupports(info, k);
    return (
      <Stack>
        <DesktopsSection tr={tr} />
        {/* a community style can't draw them yet (the theme facade has no <DesktopIcons />): no switch that does nothing */}
        {has('desktopIcons') && !info.community ? <DesktopIconsSection /> : null}
        <ThemeOptions theme={info} />
        {has('dock') ? <DockSections minimized={has('dockMinimized')} clickMinimize={has('dockClickMinimize')} /> : null}
        {/* a Dock or taskbar of its own (Luna's taskbar, Cube's reef) that goes through dockActivate */}
        {!has('dock') && has('dockClickMinimize') ? <ClickMinimizeSection /> : null}
        <LauncherSection />
        {has('menuBar') ? <MenuBarSection look={has('barOpacity')} /> : null}
        {has('controlCenter') ? <ControlCenterSection /> : null}
        {has('snap') ? <SnapSection /> : null}
        {has('windowButtonSide') ? <WindowsSection /> : null}
        {has('dock') ? <ResetDock /> : null}
        {themeHides(info, PAGE_SUPPORTS).length
          ? <Note>{tr(Array.isArray(info.supports) ? 'settings.appearance.hiddenSome' : 'settings.appearance.hiddenUndeclared', { name: info.name })}</Note> : null}
      </Stack>
    );
  }
  if (classic) {
    return (
      <Stack>
        <Section title={tr('settings.dock.taskbar')} footer={`${tr('settings.dock.taskbarHint')} ${tr('settings.dock.sidesHint')}`}>
          <SidePicker value={p.taskbarPosition} sides={['bottom', 'top', 'left', 'right']} onChange={(v) => set({ taskbarPosition: v })} />
        </Section>
        <DesktopIconsSection />
        {p.taskbarPosition === 'bottom' || p.taskbarPosition === 'top' ? (
          <Section>
            <SettingRow label={tr('settings.dock.taskbarAlign')}>
              <Segmented small appearance="neutral" value={s.taskbarAlign === 'start' ? 'start' : 'center'} onChange={(taskbarAlign) => set({ taskbarAlign })}
                options={[['center', tr('settings.dock.alignCenter')], ['start', tr('settings.dock.alignStart')]]} />
            </SettingRow>
          </Section>
        ) : null}
        <ClickMinimizeSection />
        <LauncherSection />
        <MenuBarSection classic />
        <SnapSection />
        <WindowsSection />
        <ResetDock classic />
      </Stack>
    );
  }
  return (
    <Stack>
      <DesktopsSection tr={tr} />
      <DesktopIconsSection />
      <DockSections minimized />
      <LauncherSection />
      <MenuBarSection flow look autohide />
      <ControlCenterSection />
      <SnapSection />
      <WindowsSection />
      <ResetDock />
    </Stack>
  );
}
