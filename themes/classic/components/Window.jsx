// Window frame of the Classic theme: the app's icon and title at the start of a 34 px title bar and
// the minimize / maximize / close buttons at the end (on the left in right-to-left languages, the
// engine mirrors the row). Rounded corners in every state but fullscreen. Hovering over maximize
// offers the snap layouts (halves, thirds, quarters; sdk/windows.js "Snapping"). Moving and
// resizing are done in C (<WindowShell>, wm.beginMove; docs/WINDOWS.md); a maximized window is
// dragged out of its place by JS, and snaps where it is dropped.
// Classic has no global menu bar: an app that declares menus (File, Edit, View, Go…; the same
// ones Flow shows on top, useAppMenus) gets them in a strip under its title bar, with Window and
// Help, as desktop apps do on a taskbar layout. Apps without menus of their own get no strip.
// Settings → Desktop & Dock → Title bars can put the buttons at the start instead (close, minimize, maximize; the
// icon and title follow them), and the snap layouts then open from there (useWindowButtons, issue #58). Its Size makes
// the bar, the buttons, their glyphs and their hit areas larger (px, GitHub #151 and #219); index.jsx's chrome follows.
// Settings → Appearance → Window options can leave the snap items out of the title bar's menu (windowMenuTiling, #151).
// (0.8.9.6.3, "Linux apps: one menu bar") The window menu is Windows' system menu (sdk/windowmenu.js systemMenuItems:
// Restore, Move, Size, Minimize, Maximize, Snap ›, Move to another display ›, Always on Top, Close): the app's icon at
// the start of the title bar opens it, and so do a right click on the bar, Alt+Space and a Linux app's own bar
// (w.windowMenu). A Linux app's window gets no strip of LordOS's menus (its own menus are the only row) and its icon
// shows a small ▾; the window menu's "Show LordOS's menu row in this app" brings the strip back for that app.
import { View, Text, Layer, addListener, wm, AppHost, windowTitle, windowAccent, WindowShell, windowIcon, snapZoneAt, screen, useMenusWithSpeech, getApp, appGroup, windowMenuItems, solidOver, useWindowButtons, addMenuBarKeys, barIndex, webHelpItems, SeamCover, t as tr, buttonSizeScale, windowMenuTiling, settings, systemMenuItems, openWindowMenu, useLinuxMenuRow, ownMenusWindow, direction, windowButtonName } from '@lordos/sdk';
import { memo, useEffect, useRef, useState } from 'react';
import { MinimizeGlyph, MaximizeGlyph, RestoreGlyph, CloseGlyph, LayoutGlyph } from '../glyphs.jsx';
import { Menu } from './Menu.jsx';

export const TITLE_H = 34;          // at the normal size: px(TITLE_H) is the bar now (useWindowButtons)
export const MENU_H = 26;
const BTN_W = 44;

// The window's menu strip: the app's menus, then Window and Help. One menu open at a time, under its
// item; hovering another item while one is open moves to it, as menu bars do. From the keyboard: F10, or ⌥ pressed
// and released alone, opens the focused window's first menu (sdk/shortcuts.js addMenuBarKeys), and ← and → move
// between them (sdk/menunav.js barIndex).
function MenuStrip({ t, win, focused, menus, transparent }) {
  const [open, setOpen] = useState(null);           // { i, x, y, keys }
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
  useEffect(() => addMenuBarKeys({
    can: () => live.current,
    run: () => setOpen((o) => (o ? null : { ...at(0), keys: true })),
  }), []);
  return (
    <View onMouseDown={(e) => e.stopPropagation()}
      style={{ height: MENU_H, flexDirection: 'row', alignItems: 'center', paddingHorizontal: 6, gap: 2,
        backgroundColor: focused ? t.titleBg : t.titleBgBlur, borderBottom: `1px solid ${t.separator}` }}>
      {/* inside its bottom border: 2 reaches 1 px into the app (GitHub #162) */}
      {transparent ? <SeamCover color={focused ? t.titleBg : t.titleBgBlur} below={2} above={0} /> : null}
      {all.map((m, i) => (
        <View key={i} ref={(inst) => { refs.current[i] = inst; }}
          onClick={() => setOpen((o) => (o?.i === i ? null : at(i)))}
          onMouseEnter={() => { if (open && open.i !== i) setOpen(at(i)); }}
          style={{ height: 22, paddingHorizontal: 8, borderRadius: 4, justifyContent: 'center',
            backgroundColor: open?.i === i ? t.hover : 'transparent' }}>
          <Text style={{ fontSize: 12, color: focused ? t.text : t.textDim, whiteSpace: 'nowrap' }}>{m.label}</Text>
        </View>
      ))}
      {open && all[open.i] && <Menu key={open.i} t={t} x={open.x} y={open.y} items={all[open.i].items} onClose={() => setOpen(null)} width={250} nested keys={!!open.keys} onStep={step} />}
    </View>
  );
}

// The snap layouts (cells in 0..1 of the work area) and the zone each cell snaps to.
const LAYOUTS = [
  { cells: [[0, 0, 0.5, 1], [0.5, 0, 0.5, 1]], zones: ['left', 'right'] },
  { cells: [[0, 0, 2 / 3, 1], [2 / 3, 0, 1 / 3, 1]], zones: ['left-two-thirds', 'right-third'] },
  { cells: [[0, 0, 1 / 3, 1], [1 / 3, 0, 1 / 3, 1], [2 / 3, 0, 1 / 3, 1]], zones: ['left-third', 'center-third', 'right-third'] },
  { cells: [[0, 0, 0.5, 0.5], [0.5, 0, 0.5, 0.5], [0, 0.5, 0.5, 0.5], [0.5, 0.5, 0.5, 0.5]], zones: ['top-left', 'top-right', 'bottom-left', 'bottom-right'] },
];

const LAYOUTS_W = 4 * 72 + 3 * 8 + 24;

// at: { x, y } under the maximize button (the flyout ends there), or { left, y } where it starts
// (opened from the window menu of an app that draws its own bar).
function SnapLayouts({ t, win, at, onEnter, onLeave, onDone, bw = BTN_W }) {
  const [hover, setHover] = useState(null);         // [layout, cell]
  const W = LAYOUTS_W;
  const left = at.left != null ? Math.min(at.left, screen.width - W - 6) : at.x - W + bw * 1.5;
  return (
    <Layer name="popover">
      <View onMouseEnter={onEnter} onMouseLeave={onLeave}
        style={{ position: 'absolute', left: Math.max(6, left), top: at.y, width: W, padding: 12, gap: 8, borderRadius: t.menuRadius + 2,
          backgroundColor: t.panelBg, backdropFilter: t.blur ? `blur(${t.blur}px)` : undefined, border: `1px solid ${t.windowBorder}`, boxShadow: t.shadow }}>
        <Text style={{ fontSize: 11, fontWeight: 600, color: t.textDim, textAlign: 'start' }}>{tr('shell.classic.snapLayouts')}</Text>
        <View style={{ flexDirection: 'row', gap: 8, direction: 'ltr' }}>
          {LAYOUTS.map((l, li) => (
            <View key={li} style={{ padding: 6, borderRadius: 6, backgroundColor: t.hover }}>
              <LayoutGlyph cells={l.cells} w={60} h={40} color={t.textDim} accent={t.accent}
                hoverIndex={hover && hover[0] === li ? hover[1] : -1}
                onHover={(i) => setHover(i < 0 ? null : [li, i])}
                onPick={(i) => { onDone(); wm.focus(win.id); wm.snap(win.id, l.zones[i]); }} />
            </View>
          ))}
        </View>
      </View>
    </Layer>
  );
}

// size: Settings → Appearance → Window options → Window buttons: the button (its hit area) and its glyph grow with the bar
// h: the bar's height now (the button is as tall as the bar, whatever Title bar height says)
function FrameButton({ t, focused, onClick, danger, children, anchor, onEnter, onLeave, size = 'normal', a11y, h }) {
  const [hover, setHover] = useState(false);
  const k = buttonSizeScale(size);
  const glyph = children(hover && danger ? '#ffffff' : t.text);
  return (
    <View {...a11y} ref={anchor} onMouseDown={(e) => e.stopPropagation()} onClick={onClick}
      onMouseEnter={() => { setHover(true); onEnter?.(); }} onMouseLeave={() => { setHover(false); onLeave?.(); }}
      style={{ width: Math.round(BTN_W * k), height: h ?? Math.round(TITLE_H * k), alignItems: 'center', justifyContent: 'center', opacity: focused || hover ? 1 : 0.55,
        backgroundColor: hover ? (danger ? t.closeHover : t.hover) : 'transparent' }}>
      {k === 1 ? glyph : <View style={{ transform: `scale(${k})`, pointerEvents: 'none' }}>{glyph}</View>}
    </View>
  );
}

// Subscribes on its own: the app's window must not redraw when its menus change. Notes and Mail set
// them after every draw, and redrawing them here would never end.
function AppMenuStrip({ t, win, focused, transparent }) {
  const menus = useMenusWithSpeech(win.id) || [];
  return menus.length ? <MenuStrip t={t} win={win} focused={focused} menus={menus} transparent={transparent} /> : null;
}

const rtl = () => direction() === 'rtl';

// The app's icon at the start of the title bar: a click opens the window menu (Windows' system menu). A Linux app's
// window without LordOS's menu strip shows a small ▾ beside it, so the menu is found.
function TitleIcon({ t, Icon, win, anchor, onOpen, open, h = 22 }) {
  const [hover, setHover] = useState(false);
  const row = useLinuxMenuRow(win);
  const mark = ownMenusWindow(win) && !row;
  return (
    <View ref={anchor} onMouseDown={(e) => e.stopPropagation()} onClick={onOpen} onMouseEnter={() => setHover(true)} onMouseLeave={() => setHover(false)}
      accessibilityRole="button" accessibilityLabel={tr('shell.window.menuButton')} title={tr('shell.window.menuButton')}
      style={{ flexDirection: 'row', alignItems: 'center', gap: 2, height: h, paddingHorizontal: mark ? 4 : 2, borderRadius: 4,
        backgroundColor: hover || open ? t.hover : 'transparent' }}>
      {Icon ? <Icon size={16} /> : <View style={{ width: 16, height: 16 }} />}
      {mark ? <Text style={{ fontSize: 9, color: t.textDim }}>▾</Text> : null}
    </View>
  );
}

function WindowFrame({ win, t, focused, app }) {
  const drag = useRef(null);
  const geo = wm.frame(win);
  const maxRef = useRef(null);
  const [layouts, setLayouts] = useState(null);       // where the snap layouts open
  const iconRef = useRef(null);
  const hoverTimer = useRef(0), leaveTimer = useRef(0);
  const { atStart, order, size, px, font, fit } = useWindowButtons(false);
  const bar = px(TITLE_H), bw = px(BTN_W);
  useEffect(() => {
    const offMove = addListener('pointermove', (e) => {
      const d = drag.current;
      if (!d) return;
      if (!d.moving) {
        if (Math.abs(e.x - d.x0) + Math.abs(e.y - d.y0) < 6) return;
        d.moving = true;
        // out of the maximized place: back to its own size, under the pointer where it was grabbed
        d.dx = Math.round(d.rel * win.w);
        d.dy = Math.min(bar / 2, d.y0 - geo.y);
      }
      wm.move(win.id, e.x - d.dx, e.y - d.dy);
    });
    const offUp = addListener('pointerup', (e) => {
      const d = drag.current;
      drag.current = null;
      if (d && d.moving) { const z = snapZoneAt(e.x, e.y); if (z) wm.snap(win.id, z); }
    });
    return () => { offMove(); offUp(); clearTimeout(hoverTimer.current); clearTimeout(leaveTimer.current); };
  }, [win.id, win.w, geo.y, bar]);

  const shadow = focused ? t.shadow : (t.mode === 'dark' ? '0 8px 22px rgba(0,0,0,0.4)' : '0 8px 22px rgba(0,0,0,0.16)');

  // closes the snap layouts a moment after the pointer leaves (or `ms` after opening them from a menu)
  const leaveMax = (ms = 300) => { clearTimeout(hoverTimer.current); clearTimeout(leaveTimer.current); leaveTimer.current = setTimeout(() => setLayouts(null), ms); };
  // The window menu (w.windowMenu: the icon, a right click on the bar, Alt+Space, a Linux app's own bar): Windows'
  // system menu from the SDK; for an app that draws its own bar it also offers the snap layouts (its maximize button
  // is the app's, so there is no hover flyout).
  const wmenu = win.windowMenu;
  const systemMenu = (extra) => (
    <Menu t={t} x={wmenu.x} y={wmenu.y} nested keys={!!wmenu.keys} width={260} onClose={() => wm.closeWindowMenu(win.id)}
      items={systemMenuItems(win.id, { flavor: 'windows', extra })} />
  );

  // Linux app with its own frame (GTK, Chromium and Firefox with their own bar): only the content,
  // with the theme's shadow. A right click on its bar asks for the window menu (w.windowMenu).
  if (win.args?.csd || app.ownFrame) {
    return (
      // (a Linux app's own frame gets the corners of the theme's frames: Chrome with its tabs in the title bar was square)
      <WindowShell win={win} onMouseDown={() => wm.focus(win.id)} style={{ borderRadius: win.fullscreen ? 0 : (app.ownFrame ? 12 : 8), overflow: 'hidden', boxShadow: shadow }}>
        <AppHost id={win.id} focused={focused} />
        {app.ownFrame ? (
          <View style={{ position: 'absolute', left: 0, right: 0, top: 0, height: bar, flexDirection: 'row', pointerEvents: 'box-none' }}>
            {atStart ? null : <View style={{ flex: 1, pointerEvents: 'none' }} />}
            {order.map((k) => (k === 'close' ? <FrameButton key={k} t={t} focused={focused} size={size} h={bar} danger a11y={windowButtonName('close', win)} onClick={() => wm.close(win.id)}>{(c) => <CloseGlyph color={c} />}</FrameButton>
              : k === 'minimize' ? <FrameButton key={k} t={t} focused={focused} size={size} h={bar} a11y={windowButtonName('minimize', win)} onClick={() => wm.minimize(win.id)}>{(c) => <MinimizeGlyph color={c} />}</FrameButton>
                : <FrameButton key={k} t={t} focused={focused} size={size} h={bar} a11y={windowButtonName('maximize', win)} onClick={() => wm.toggleMaximize(win.id)}>{(c) => (win.maximized || win.snapped ? <RestoreGlyph color={c} /> : <MaximizeGlyph color={c} />)}</FrameButton>))}
            {atStart ? <View style={{ flex: 1, pointerEvents: 'none' }} /> : null}
          </View>
        ) : null}
        {wmenu && systemMenu(windowMenuTiling(settings.get()) ? [
          { label: tr('shell.classic.snapLayouts'), onClick: () => { setLayouts({ left: wmenu.x, y: wmenu.y }); leaveMax(3000); } },
        ] : [])}
        {layouts && <SnapLayouts t={t} win={win} at={layouts} bw={bw} onEnter={() => clearTimeout(leaveTimer.current)} onLeave={() => leaveMax()} onDone={() => setLayouts(null)} />}
      </WindowShell>
    );
  }

  const Icon = windowIcon(win);
  const openLayouts = () => {
    if (!maxRef.current) return;
    const [x, y, w, h] = lord.getLayout(maxRef.current.id);
    // under the button: ending there when the buttons are on the window's right, starting there when on its left
    setLayouts(x + w / 2 < geo.x + geo.w / 2 ? { left: x, y: y + h + 4 } : { x: x + w / 2 - bw / 2, y: y + h + 4 });
  };
  const enterMax = () => { clearTimeout(leaveTimer.current); clearTimeout(hoverTimer.current); hoverTimer.current = setTimeout(openLayouts, 550); };
  const titleMenu = (e) => openWindowMenu(win.id, { x: e.x, y: e.y });
  // the icon: the window menu under it, at its start (its end in right-to-left)
  const iconMenu = () => {
    const n = iconRef.current;
    if (!n) { openWindowMenu(win.id); return; }
    const [x, y, w, h] = lord.getLayout(n.id);
    openWindowMenu(win.id, { x: rtl() ? x + w : x, y: y + h + 4 });
  };
  const button = (k) => (k === 'close' ? <FrameButton key={k} t={t} focused={focused} size={size} h={bar} danger a11y={windowButtonName('close', win)} onClick={() => wm.close(win.id)}>{(c) => <CloseGlyph color={c} />}</FrameButton>
    : k === 'minimize' ? <FrameButton key={k} t={t} focused={focused} size={size} h={bar} a11y={windowButtonName('minimize', win)} onClick={() => wm.minimize(win.id)}>{(c) => <MinimizeGlyph color={c} />}</FrameButton>
      : (
        <FrameButton key={k} t={t} focused={focused} size={size} h={bar} anchor={maxRef} a11y={windowButtonName('maximize', win)} onClick={() => { setLayouts(null); wm.toggleMaximize(win.id); }} onEnter={enterMax} onLeave={leaveMax}>
          {(c) => (win.maximized || win.snapped ? <RestoreGlyph color={c} /> : <MaximizeGlyph color={c} />)}
        </FrameButton>
      ));
  const buttons = <View style={{ flexDirection: 'row', gap: px(8) }}>{order.map(button)}</View>;
  return (
    <WindowShell win={win} onMouseDown={() => wm.focus(win.id)} style={{
      borderRadius: win.fullscreen ? 0 : 8, backgroundColor: app.transparent ? 'transparent' : t.windowBg, overflow: 'hidden',
      // a transparent app (the Terminal) has nothing behind its border: the border is drawn opaque
      border: `1px solid ${app.transparent ? solidOver(focused ? t.windowBorder : t.separator, t.titleBg) : (focused ? t.windowBorder : t.separator)}`, boxShadow: shadow,
    }}>
      <View onMouseDown={(e) => {
        if (e.button) return;
        if (!wm.beginMove(win.id)) drag.current = { x0: e.x, y0: e.y, rel: geo.w ? (e.x - geo.x) / geo.w : 0.5, moving: false };
      }}
        onDoubleClick={() => wm.toggleMaximize(win.id)} onContextMenu={titleMenu}
        style={{ height: bar, flexDirection: 'row', alignItems: 'center', ...(atStart ? { paddingEnd: 12 } : { paddingStart: 12 }), gap: 8,
          backgroundColor: focused ? t.titleBg : t.titleBgBlur }}>
        {/* a transparent app: under the bar and the next one's first row, so their edges let nothing through (GitHub #162) */}
        {app.transparent ? <SeamCover color={focused ? t.titleBg : t.titleBgBlur} /> : null}
        {atStart ? buttons : null}
        <TitleIcon t={t} Icon={Icon} win={win} anchor={iconRef} onOpen={iconMenu} open={!!wmenu} h={fit(22)} />
        <Text style={{ flex: 1, fontSize: font(12), color: focused ? t.text : t.textDim, whiteSpace: 'nowrap', textOverflow: 'ellipsis', textAlign: 'start' }}>{windowTitle(win)}</Text>
        {atStart ? null : buttons}
      </View>
      <AppMenuStrip t={t} win={win} focused={focused} transparent={!!app.transparent} />
      <View style={{ flex: 1 }}><AppHost id={win.id} focused={focused} /></View>
      {/* a web app's profile: a thin strip in its color on top of the frame */}
      {windowAccent(win) ? <View style={{ position: 'absolute', left: 0, right: 0, top: 0, height: 3, backgroundColor: windowAccent(win), pointerEvents: 'none' }} /> : null}
      {layouts && <SnapLayouts t={t} win={win} at={layouts} bw={bw} onEnter={() => clearTimeout(leaveTimer.current)} onLeave={() => leaveMax()} onDone={() => setLayouts(null)} />}
      {wmenu && systemMenu()}
    </WindowShell>
  );
}

// memo: a window draws again for its own changes (win, focused, the tokens, the minimize effect, a maximized one's work
// area: frameKey), never because another window's title or the desktop around it changed (0.8.9.6.2 QA, BUG-9)
export const Window = memo(WindowFrame);
