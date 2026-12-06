// Window frame of Workspaces: a 36 px title bar (the app's icon and title at the start, the buttons at the end, or
// first with Settings → Desktop & Dock → Title bars → Left) and, for an app with menus of its own, a strip with them
// under it, with Window and Help (there is no global menu bar: F10, or ⌥ pressed and released alone, opens the focused
// window's first menu, sdk/shortcuts.js addMenuBarKeys). The buttons are real targets (28 px, a glyph that says what
// they do, a fill on hover), never colour alone; Settings → Appearance → Window options → Window buttons makes the bar, the buttons,
// their glyphs and their hit areas larger (px, GitHub #151 and #219), and index.jsx's chrome follows it. Right click on the title: tile or float the window, move it to another
// activity, minimize, maximize, close. The title starts with the window's group: its activity's icon in the activity's
// colour, named on hover (the same mark as the activity's pill and spine tile).
// A Linux app that draws its own bar (args.csd, decided on every render) gets no frame: the content with the shadow, and
// the theme's window menu where it asks for one (w.windowMenu). Moving and resizing are lord-server's (<WindowShell>,
// wm.beginMove); a maximized window is dragged out of its place by JS. Memoized: a window redraws only when its own
// entry in the window list changes (index.jsx keeps the tokens object stable).
// (0.8.9.6.3, "Linux apps: one menu bar") The window menu (sdk/windowmenu.js systemMenuItems, with Workspaces' own
// rows: tile or float, Move to another activity ›, Move to group ›, Snap layouts, Pin to this activity) opens from the
// app's icon in the title bar, a right click on it, Alt+Space and a Linux app's own bar (w.windowMenu). A Linux app's
// window gets no strip of LordOS's menus: its icon shows a small ▾ and a ⋯ button beside the window buttons opens the
// same menu, for whoever doesn't know the icon can be pressed ("Show LordOS's menu row in this app" brings the strip back).
import {
  View, Text, addListener, wm, AppHost, windowTitle, windowAccent, WindowShell, windowIcon, useMenusWithSpeech, getApp, appGroup, windowMenuItems, alwaysOnTopItem,
  solidOver, useWindowButtons, addMenuBarKeys, barIndex, webHelpItems, desktopList, desktopName, activeDesktop, useStore, SeamCover, t as tr,
  buttonSizeScale, windowMenuTiling, settings, systemMenuItems, openWindowMenu, useLinuxMenuRow, ownMenusWindow, linuxMenuKey, direction,
 windowButtonName, MaximizeHover } from '@lordos/sdk';
import { memo, useEffect, useRef, useState } from 'react';
import { MinimizeGlyph, MaximizeGlyph, RestoreGlyph, CloseGlyph, LockGlyph, ActivityIcon } from '../glyphs.jsx';
import { flyout } from './SnapTargets.jsx';
import { Menu } from '../../classic/components/Menu.jsx';
import { setFloating, isFloating } from '../tiler.js';
import { tween, EASE } from '../motion.js';
import { launchOrigin, activities, windowGroups, moveWindowToGroup, activityOf, pinToggle } from '../state.js';

export const TITLE_H = 36;          // at the normal size: px(TITLE_H) is the bar now (useWindowButtons)
export const MENU_H = 26;
const BTN = 28;
// the shell started a moment ago: the windows coming back (session restore, a theme switch) don't zoom in
const started = Date.now();

function MenuStrip({ t, win, focused, menus, transparent }) {
  const [open, setOpen] = useState(null);
  const refs = useRef([]);
  const all = [
    ...menus,
    { label: tr('shell.menu.window'), items: windowMenuItems(win.id) },
    { label: tr('shell.menu.help'), items: [
      ...webHelpItems(win.id),
      ...(getApp('help') ? [{ label: tr('shell.help.open'), onClick: () => wm.open('help') }, '-'] : []),
      ...(getApp('appabout') && appGroup(win.id) ? [{ label: tr('shell.app.about', { app: appGroup(win.id).name }), onClick: () => wm.open('appabout', { new: true, args: { key: appGroup(win.id).key, win: win.id } }) }] : []),
      { label: tr('shell.menu.about'), onClick: () => wm.open('about') },
    ] },
  ];
  const at = (i) => {
    const n = refs.current[i];
    if (!n) return null;
    const [x, y, , h] = lord.getLayout(n.id);
    return { i, x, y: y + h + 2 };
  };
  const count = useRef(0);
  count.current = all.length;
  const live = useRef(focused);
  live.current = focused;
  const step = (dir) => setOpen((o) => (o ? { ...at(barIndex(count.current, o.i, dir)), keys: true } : o));
  useEffect(() => addMenuBarKeys({ can: () => live.current, run: () => setOpen((o) => (o ? null : { ...at(0), keys: true })) }), []);
  return (
    <View onMouseDown={(e) => e.stopPropagation()}
      style={{ height: MENU_H, flexDirection: 'row', alignItems: 'center', paddingHorizontal: 8, gap: 2,
        backgroundColor: focused ? t.titleBg : t.titleBgBlur, borderBottom: `1px solid ${t.separator}` }}>
      {/* inside its bottom border: 2 reaches 1 px into the app (GitHub #162) */}
      {transparent ? <SeamCover color={focused ? t.titleBg : t.titleBgBlur} below={2} above={0} /> : null}
      {all.map((m, i) => (
        <View key={i} ref={(inst) => { refs.current[i] = inst; }}
          onClick={() => setOpen((o) => (o?.i === i ? null : at(i)))}
          onMouseEnter={() => { if (open && open.i !== i) setOpen(at(i)); }}
          style={{ height: 22, paddingHorizontal: 8, borderRadius: 6, justifyContent: 'center', backgroundColor: open?.i === i ? t.hover : 'transparent' }}>
          <Text style={{ fontSize: 12, color: focused ? t.text : t.textDim, whiteSpace: 'nowrap' }}>{m.label}</Text>
        </View>
      ))}
      {open && all[open.i] && <Menu key={open.i} t={t} x={open.x} y={open.y} items={all[open.i].items} onClose={() => setOpen(null)} width={250} nested keys={!!open.keys} onStep={step} />}
    </View>
  );
}

// subscribes on its own: an app that sets its menus after every draw must not redraw the window
function AppMenuStrip({ t, win, focused, transparent }) {
  const menus = useMenusWithSpeech(win.id) || [];
  return menus.length ? <MenuStrip t={t} win={win} focused={focused} menus={menus} transparent={transparent} /> : null;
}

// size: Settings → Appearance → Window options → Window buttons: the button (its hit area) and its glyph grow with the bar
// max: the most the button may measure (the bar less its margins, Title bar height); more: over the glyph (the maximize
// button's MaximizeHover: the SDK's tiling menu, 0.8.9.6.4)
function FrameButton({ t, focused, onClick, danger, children, label, onHover, size = 'normal', a11y, max = 1000, more }) {
  const [hover, setHover] = useState(false);
  const ref = useRef(null);
  const k = buttonSizeScale(size), b = Math.min(Math.round(BTN * k), max);
  const glyph = children(hover && danger ? '#ffffff' : t.text);
  return (
    <View {...a11y} ref={ref} onMouseDown={(e) => e.stopPropagation()} onClick={onClick} title={onHover || more ? undefined : label}
      onMouseEnter={() => { setHover(true); onHover?.(true, ref.current); }} onMouseLeave={() => { setHover(false); onHover?.(false, ref.current); }}
      style={{ width: b, height: b, borderRadius: b / 2, alignItems: 'center', justifyContent: 'center', opacity: focused || hover ? 1 : 0.6,
        backgroundColor: hover ? (danger ? t.closeHover : t.hover) : 'transparent' }}>
      {k === 1 ? glyph : <View style={{ transform: `scale(${k})`, pointerEvents: 'none' }}>{glyph}</View>}
      {more}
    </View>
  );
}

// ⋯ beside the window buttons: the window menu (a Linux app's window without LordOS's strip)
function MoreButton({ t, focused, onClick, anchor, size = 'normal', max = 1000 }) {
  const [hover, setHover] = useState(false);
  const k = buttonSizeScale(size), b = Math.min(Math.round(BTN * k), max);
  return (
    <View ref={anchor} onMouseDown={(e) => e.stopPropagation()} onClick={onClick} onMouseEnter={() => setHover(true)} onMouseLeave={() => setHover(false)}
      accessibilityRole="button" accessibilityLabel={tr('shell.window.menuButton')} title={tr('shell.window.menuButton')}
      style={{ width: b, height: b, borderRadius: b / 2, alignItems: 'center', justifyContent: 'center', opacity: focused || hover ? 1 : 0.6,
        backgroundColor: hover ? t.hover : 'transparent' }}>
      <Text style={{ fontSize: Math.round(15 * k), lineHeight: b, color: t.text }}>⋯</Text>
    </View>
  );
}

// The activities a window can move to (and a new one), for its title bar's menu.
function moveItems(win) {
  const list = desktopList.get();
  return list.filter((d) => d !== win.desktop).map((d) => ({ label: desktopName(d), onClick: () => wm.moveToDesktop(win.id, d) }));
}

// The other groups of the window's activity (state.js), for its title bar's menu.
function groupItems(win) {
  const m = activities.get()[win.desktop];
  if (!m?.groups?.length) return [];
  const cur = windowGroups.get().get(win.id) ?? null;
  return [{ id: null, name: desktopName(win.desktop) }, ...m.groups.map((g, i) => ({ id: g.id, name: g.name || tr('shell.ws.group.name', { n: i + 1 }) }))]
    .filter((g) => g.id !== cur).map((g) => ({ label: g.name, onClick: () => moveWindowToGroup(win.id, g.id) }));
}

// The app's icon at the start of the title (the window menu under it); a Linux app's window without LordOS's strip
// shows a small ▾ beside it
function TitleIcon({ t, Icon, win, anchor, onOpen, open, mark, h = 24 }) {
  const [hover, setHover] = useState(false);
  return (
    <View ref={anchor} onMouseDown={(e) => e.stopPropagation()} onClick={onOpen} onMouseEnter={() => setHover(true)} onMouseLeave={() => setHover(false)}
      accessibilityRole="button" accessibilityLabel={tr('shell.window.menuButton')} title={tr('shell.window.menuButton')}
      style={{ flexDirection: 'row', alignItems: 'center', gap: 2, height: h, paddingHorizontal: mark ? 5 : 3, borderRadius: 7,
        backgroundColor: hover || open ? t.hover : 'transparent' }}>
      {Icon ? <Icon size={16} /> : <View style={{ width: 16, height: 16 }} />}
      {mark ? <Text style={{ fontSize: 9, color: t.textDim }}>▾</Text> : null}
    </View>
  );
}

// Pin to this activity: the app opens with the activity (its pins, state.js); only an app that can be launched again
function pinItem(win) {
  const key = linuxMenuKey(win);
  if (!key || key.startsWith('linux:') || key.startsWith('vm:') || win.desktop == null) return null;
  const pins = activityOf(win.desktop).pins || [];
  return { label: tr('shell.ws.window.pin'), checked: pins.includes(key), onClick: () => pinToggle(win.desktop, key) };
}

export const Window = memo(function Window({ win, t, focused, app, tight, leaving = false, locked = false }) {
  const drag = useRef(null);
  const geo = wm.frame(win);
  const iconRef = useRef(null), moreRef = useRef(null);
  const row = useLinuxMenuRow(win);
  const linuxNoRow = ownMenusWindow(win) && !row;
  const { atStart, order: buttonOrder, size, px, font, fit } = useWindowButtons(false);
  const bar = px(TITLE_H), btn = fit(px(BTN));      // the buttons never past the bar (Small, Title bar height)
  // on a locked display (the frame's padlock): only minimize, no move, resize or window menu (the SDK refuses them too)
  const order = locked ? [] : buttonOrder;
  const floating = isFloating(win.id);
  // zoom in from where it was launched (the spine, the search panel), on its cached raster; not the windows a session
  // or a theme switch brings back, and never with Reduce motion (motion.js)
  useEffect(() => {
    if (Date.now() - started < 2500 || win.minimized || win.desktop !== activeDesktop.get()) return;
    const node = wm.frameNode(win.id);
    if (!node) return;
    const recent = Date.now() - launchOrigin.t < 1500;
    if (recent) {
      try {
        lord.setStyle(node, 'transformOriginX', Math.max(0, Math.min(geo.w, launchOrigin.x - geo.x)));
        lord.setStyle(node, 'transformOriginY', Math.max(0, Math.min(geo.h, launchOrigin.y - geo.y)));
      } catch (e) { /* gone */ }
    }
    tween(node, { scaleX: [0.9, 1], scaleY: [0.9, 1], opacity: [0, 1] }, { ms: 200, ease: EASE.out,
      done: () => { try { lord.setStyle(node, 'transformOriginX', undefined); lord.setStyle(node, 'transformOriginY', undefined); } catch (e) { /* gone */ } } });
  }, []);
  useEffect(() => {
    const offMove = addListener('pointermove', (e) => {
      const d = drag.current;
      if (!d) return;
      if (!d.moving) {
        if (Math.abs(e.x - d.x0) + Math.abs(e.y - d.y0) < 6) return;
        d.moving = true;
        d.dx = Math.round(d.rel * win.w);
        d.dy = Math.min(bar / 2, d.y0 - geo.y);
      }
      wm.move(win.id, e.x - d.dx, e.y - d.dy);
    });
    const offUp = addListener('pointerup', () => { drag.current = null; });
    return () => { offMove(); offUp(); };
  }, [win.id, win.w, geo.y, bar]);

  // resting on the maximize button opens the SDK's tiling menu (0.8.9.6.4, MaximizeHover), with this theme's own layout
  // flyout (SnapTargets.jsx) as its last row; before it, resting there opened the flyout itself
  const maxMenuExtra = windowMenuTiling(settings.get())
    ? [{ label: tr('shell.ws.snapfly.open'), onClick: () => flyout.set({ id: win.id, x: atStart ? geo.x + 40 : geo.x + geo.w - 40, y: geo.y + bar + 4, at: 'point' }) }] : [];
  const shadow = focused ? t.shadow : t.shadowSoft;
  // the window menu (w.windowMenu): the SDK's system menu with Workspaces' own rows, its activities in place of desktops
  const wmenu = win.windowMenu;
  const items = () => systemMenuItems(win.id, { flavor: 'windows', desktops: false, extra: [
    floating
      ? { label: tr('shell.ws.window.tile'), onClick: () => setFloating(win.id, false) }
      : { label: tr('shell.ws.window.float'), onClick: () => setFloating(win.id, true) },
    ...(moveItems(win).length ? [{ label: tr('shell.ws.layout.move'), submenu: moveItems(win) }] : []),
    ...(groupItems(win).length ? [{ label: tr('shell.ws.group.moveTo'), submenu: groupItems(win) }] : []),
    // the layout flyout from the window menu too: for Linux apps that draw their own maximize button (Chrome)
    ...(locked || !windowMenuTiling(settings.get()) ? [] : [{ label: tr('shell.ws.snapfly.open'), onClick: () => { const m = win.windowMenu; flyout.set({ id: win.id, x: m ? m.x : win.x + 40, y: m ? m.y : win.y + 40, at: 'point' }); } }]),
    pinItem(win),
  ].filter(Boolean) });
  const systemMenu = wmenu && !locked ? (
    <Menu t={t} x={wmenu.x} y={wmenu.y} nested keys={!!wmenu.keys} width={270} onClose={() => wm.closeWindowMenu(win.id)} items={items()} />
  ) : null;
  // under a node of the title bar (the icon, the ⋯ button): at its start, or its end in right-to-left
  const menuUnder = (ref, end) => {
    const n = ref.current;
    if (!n) { openWindowMenu(win.id); return; }
    const [x, y, w, h] = lord.getLayout(n.id);
    openWindowMenu(win.id, { x: (direction() === 'rtl') !== !!end ? x + w : x, y: y + h + 4 });
  };

  const group = useStore(activities, (m) => { const a = m[win.desktop]; return a ? `${a.icon}|${a.color}` : ''; });
  if (win.args?.csd || app.ownFrame) {
    return (
      // the same 12 px corners as the theme's own frames, on all four: a Linux app that draws its own bar (Chrome)
      // rounds only its top ones, or none (the content is cut to the window's geometry, its shadow is outside it)
      <WindowShell win={win} leaving={leaving} resizable={!locked} onMouseDown={() => wm.focus(win.id)} style={{ borderRadius: win.fullscreen ? 0 : 12, overflow: 'hidden', boxShadow: shadow }}>
        <AppHost id={win.id} focused={focused} />
        {app.ownFrame ? (
          <View style={{ position: 'absolute', left: 0, right: 0, top: 4, height: btn, flexDirection: 'row', gap: px(4), paddingHorizontal: 6, pointerEvents: 'box-none' }}>
            {atStart ? null : <View style={{ flex: 1, pointerEvents: 'none' }} />}
            {order.map((k) => button(k))}
            {atStart ? <View style={{ flex: 1, pointerEvents: 'none' }} /> : null}
          </View>
        ) : null}
        {systemMenu}
      </WindowShell>
    );
  }

  function button(k) {
    if (k === 'close') return <FrameButton key={k} t={t} focused={focused} size={size} max={btn} danger label={tr('shell.classic.close')} a11y={windowButtonName('close', win)} onClick={() => wm.close(win.id)}>{(c) => <CloseGlyph color={c} size={11} />}</FrameButton>;
    if (k === 'minimize') return <FrameButton key={k} t={t} focused={focused} size={size} max={btn} label={tr('shell.classic.minimize')} a11y={windowButtonName('minimize', win)} onClick={() => wm.minimize(win.id)}>{(c) => <MinimizeGlyph color={c} />}</FrameButton>;
    return (
      <FrameButton key={k} t={t} focused={focused} size={size} max={btn} more={<MaximizeHover win={win} extra={maxMenuExtra} />} label={tr(win.maximized ? 'shell.classic.restore' : 'shell.classic.maximize')} a11y={windowButtonName('maximize', win)} onClick={() => { flyout.set(null); wm.toggleMaximize(win.id); }}>
        {(c) => (win.maximized ? <RestoreGlyph color={c} /> : <MaximizeGlyph color={c} />)}
      </FrameButton>
    );
  }

  const Icon = windowIcon(win);
  const [gIcon, gColor] = group.split('|');
  const buttons = locked
    ? (
      // locked: minimize stays (another app can take the slot), then the padlock where maximize and close were
      <View style={{ flexDirection: 'row', gap: px(4) }}>
        {button('minimize')}
        <View style={{ width: btn, height: btn, alignItems: 'center', justifyContent: 'center', opacity: 0.55 }}><LockGlyph color={t.textDim} size={px(12)} /></View>
      </View>
    )
    : (
      <View style={{ flexDirection: 'row', gap: px(4) }}>
        {/* ⋯: the window menu, for a Linux app's window without LordOS's strip (next to the buttons, on their outer side's
            other end) */}
        {linuxNoRow && !atStart ? <MoreButton t={t} focused={focused} size={size} max={btn} anchor={moreRef} onClick={() => menuUnder(moreRef, true)} /> : null}
        {order.map(button)}
        {linuxNoRow && atStart ? <MoreButton t={t} focused={focused} size={size} max={btn} anchor={moreRef} onClick={() => menuUnder(moreRef, false)} /> : null}
      </View>
    );
  // a maximized window fills the group frame's work area, inside its margins: it keeps its rounded corners
  const flat = !!win.fullscreen;
  const border = focused ? t.windowBorder : t.separator;
  return (
    <WindowShell win={win} leaving={leaving} resizable={!locked} onMouseDown={() => wm.focus(win.id)} style={{
      borderRadius: flat ? 0 : 12, backgroundColor: app.transparent ? 'transparent' : t.windowBg, overflow: 'hidden',
      border: `1px solid ${app.transparent ? solidOver(border, t.titleBg) : border}`, boxShadow: shadow,
    }}>
      <View onMouseDown={(e) => {
        if (e.button || locked) return;
        if (!wm.beginMove(win.id)) drag.current = { x0: e.x, y0: e.y, rel: geo.w ? (e.x - geo.x) / geo.w : 0.5, moving: false };
      }}
        onDoubleClick={() => { if (!locked) wm.toggleMaximize(win.id); }} onContextMenu={(e) => { if (!locked) openWindowMenu(win.id, { x: e.x, y: e.y }); }}
        style={{ height: bar, flexDirection: 'row', alignItems: 'center', paddingHorizontal: 6, gap: 8, backgroundColor: focused ? t.titleBg : t.titleBgBlur }}>
        {/* a transparent app: under the bar and the next one's first row, so their edges let nothing through (GitHub #162) */}
        {app.transparent ? <SeamCover color={focused ? t.titleBg : t.titleBgBlur} /> : null}
        {atStart ? buttons : <View style={{ width: 4 }} />}
        {group ? (
          <View title={desktopName(win.desktop)} style={{ width: 16, height: 16, borderRadius: 5, backgroundColor: gColor, alignItems: 'center', justifyContent: 'center' }}>
            <ActivityIcon icon={gIcon} color="#ffffff" bg={gColor} size={9} />
          </View>
        ) : null}
        {locked ? (Icon ? <Icon size={16} /> : null)
          : <TitleIcon t={t} Icon={Icon} win={win} anchor={iconRef} onOpen={() => menuUnder(iconRef, false)} open={!!wmenu} mark={linuxNoRow} h={fit(24)} />}
        <Text style={{ flex: 1, fontSize: font(12.5), fontWeight: focused ? 600 : 500, color: focused ? t.text : t.textDim, whiteSpace: 'nowrap', textOverflow: 'ellipsis', textAlign: 'start' }}>{windowTitle(win)}</Text>
        {tight ? <View title={tr('shell.ws.layout.tight')} style={{ width: 8, height: 8, borderRadius: 4, backgroundColor: '#E59A12' }} /> : null}
        {atStart ? <View style={{ width: 4 }} /> : buttons}
      </View>
      <AppMenuStrip t={t} win={win} focused={focused} transparent={!!app.transparent} />
      <View style={{ flex: 1 }}><AppHost id={win.id} focused={focused} /></View>
      {windowAccent(win) ? <View style={{ position: 'absolute', left: 0, right: 0, top: 0, height: 3, backgroundColor: windowAccent(win), pointerEvents: 'none' }} /> : null}
      {systemMenu}
    </WindowShell>
  );
});
