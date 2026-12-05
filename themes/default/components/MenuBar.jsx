// Top menu bar: L menu, active app, Window menu, keyboard layout,
// Control Center, the notifications' bell and the clock (a click opens notifications and the calendar).
// The keyboard layout and the bell can be turned off in Settings → Desktop & Dock → Menu Bar (issue #58).
// <MenuBars> draws one full bar per display (0.8.8.6; Settings → Desktop & Dock → Menu Bar → "Show the menu bar on
// every display", on by default): the app's menus are lit on the focused window's display and dimmed on the others,
// where a click lights that bar and opens the menu there. sdk/menubarmodel.js decides which bar is lit.
// From the keyboard: F10, or ⌥ pressed and released alone, opens the lit bar's first menu (sdk/shortcuts.js
// addMenuBarKeys); ← and → then move between its menus (sdk/menunav.js barIndex), and the same key closes it.
// With a menu open, the pointer on another title opens that one (sdk/menunav.js barHover; #190). Every item takes the
// bar's whole height, so the pointer pushed against the top of the display is on it (Fitts's law; #190: the 22 px
// items, centered in the 28 px bar, left the top 3 px of the display on the bar itself, where a click did nothing).
// Hidden over a maximized window (Settings → Desktop & Dock → Menu Bar → "Hide the menu bar when a window is
// maximized", off unless turned on; sdk/menubarmodel.js barReserved decides which displays): the window takes the bar's
// height and the bar comes back over it at the top edge (useReveal below).
import { View, Text, useStore, sharedTicker, barDisplays, activeBarId, pinBar, wm, getApp, session, useMenusWithSpeech, t as tr, appName, formatDate, formatTime, keyboard, useSettings, direction, screen, windowAppName, LordOSGlyph, spotlight, PrivacyIndicators, StatusItems, help, menuClock, appMenuItems, recentItems, storeUpdates, windowMenuItems, menuBarPrefs, addMenuBarKeys, barIndex, barHover, webHelpItems, systemMenuItems, useLinuxMenuRow, ownMenusWindow,
  statusItems, shownStatusIds, savedBarOrder, barOrder, barLookPrefs, barSurface, barStrip, useDockCovered, addListener, moveGrab, setBarInView, useCapturePanelOpen } from '@lordos/sdk';
import { memo, useState, useRef, useEffect } from 'react';
import { Menu } from './Menu.jsx';

// Date and time with the region's format (sdk/i18n.js),
// with the format chosen in Settings → Date & Time (sdk/hardware.jsx)
const format = (d) => menuClock(d);
// one timer for every bar's clock: N displays, one setInterval (sdk/ticker.js)
const clockTicker = sharedTicker(format, 1000);
// the [x, width] of a bar item (global), for the panel it opens to sit under it
const itemAt = (ref) => { try { const [x, , w] = lord.getLayout(ref.current.id); return [x, w]; } catch (e) { return null; } };

// The item is as tall as the bar (alignSelf: stretch), its highlight the 22 px pill inside. onEnter: the pointer came
// onto it (a menu title switches the open menu there).
// label: its accessible name when it shows a glyph only (Hands' find and read_window; ws170 QA BUG-11)
function BarItem({ t, children, onClick, active, anchorRef, onEnter, label }) {
  const [hover, setHover] = useState(false);
  return (
    <View ref={anchorRef} onClick={onClick} accessibilityLabel={label || undefined} onMouseEnter={() => { setHover(true); onEnter?.(); }} onMouseLeave={() => setHover(false)}
      style={{ alignSelf: 'stretch', justifyContent: 'center' }}>
      <View style={{ height: 22, paddingHorizontal: 9, borderRadius: 5, justifyContent: 'center', flexDirection: 'row', alignItems: 'center',
        backgroundColor: active || hover ? t.menuHover : 'transparent' }}>
        {children}
      </View>
    </View>
  );
}

// dim: the app's menus on a display without the focused window
const Label = ({ t, children, bold, dim }) => (
  <Text style={{ fontSize: 13, fontWeight: bold ? 700 : 500, color: dim ? t.menuTextDim : t.menuText, whiteSpace: 'nowrap' }}>{children}</Text>
);

function ControlGlyph({ t }) {
  const bar = (top, knob) => (
    <View style={{ position: 'absolute', left: 0, top, width: 16, height: 6, borderRadius: 3, border: `1.5px solid ${t.menuText}` }}>
      <View style={{ position: 'absolute', left: knob, top: 0.5, width: 2, height: 2, borderRadius: 1, backgroundColor: t.menuText }} />
    </View>
  );
  return <View style={{ width: 16, height: 14 }}>{bar(0, 9)}{bar(8, 2)}</View>;
}

// A bell drawn with views (it doesn't depend on a font), with the accent's dot when there is something unread.
function BellGlyph({ color, dot }) {
  return (
    <View style={{ width: 14, height: 14, alignItems: 'center' }}>
      <View style={{ marginTop: 1, width: 10, height: 9, borderTopLeftRadius: 5, borderTopRightRadius: 5, border: `1.5px solid ${color}`, borderBottomWidth: 0 }} />
      <View style={{ width: 13, height: 1.5, borderRadius: 1, backgroundColor: color }} />
      <View style={{ marginTop: 1, width: 4, height: 2, borderBottomLeftRadius: 2, borderBottomRightRadius: 2, backgroundColor: color }} />
      {dot ? <View style={{ position: 'absolute', right: -2, top: -1, width: 6, height: 6, borderRadius: 3, backgroundColor: dot }} /> : null}
    </View>
  );
}

// Watches whether a window is at this display's bar, only while "Usual look when a window reaches the bar" is on: it
// is this small component that follows the windows, so the bar itself never redraws for a window that moves (and with
// the option off, the default, nothing watches at all). Draws nothing.
function BarCovered({ area, height, onChange }) {
  const covered = useDockCovered(barStrip(area, height), true);
  useEffect(() => { onChange(covered); }, [covered]);
  return null;
}

// The bar hidden over a maximized window, brought back by the pointer: the Dock's auto-hide (Dock.jsx useAutohide) for
// the top edge of one display. on: the switch is on (off: the bar is always shown and nothing listens); may: a
// maximized window has the bar's height on this display now. The pointer resting REVEAL_MS on the display's top edge
// shows the bar over the window; it hides HIDE_MS after the pointer leaves it (with a margin), never while keepOpen
// (one of its menus, the keyboard's included, or its Control Center or clock panel is open), and COVER_MS after a
// window is maximized under it. A window being dragged to the top edge (to maximize it) doesn't bring it. The state
// changes only when crossing those limits: moving the pointer elsewhere draws nothing. Reduce motion: no slide.
// Returns how much of the bar is in view, 0 … 1.
const REVEAL_MS = 120, HIDE_MS = 500, COVER_MS = 300, SLIDE_MS = 180, OVER = 8;
function useReveal(on, may, areaRef, height, keepOpen, reduce) {
  const [p, setP] = useState(on && may ? 0 : 1);
  const want = useRef(!(on && may));
  const keep = useRef(keepOpen);
  keep.current = keepOpen;
  const mayHide = useRef(may);
  mayHide.current = may;
  const still = useRef(reduce);
  still.current = reduce;
  const api = useRef(null);
  useEffect(() => {
    if (!on) { want.current = true; setP(1); return undefined; }
    want.current = !mayHide.current || keep.current;
    setP(want.current ? 1 : 0);
    let timer = 0, raf = 0, cur = want.current ? 1 : 0, px = -1, py = -1;
    const animate = (to) => {
      cancelAnimationFrame(raf);
      if (still.current) { cur = to; setP(to); return; }
      const from = cur, t0 = performance.now();
      const step = (now) => {
        const k = Math.min(1, (now - t0) / SLIDE_MS), e = 1 - (1 - k) * (1 - k);
        cur = from + (to - from) * e;
        setP(cur);
        if (k < 1) raf = requestAnimationFrame(step);
      };
      raf = requestAnimationFrame(step);
    };
    const set = (show) => { if (want.current !== show) { want.current = show; animate(show ? 1 : 0); } };
    const stop = () => { if (timer) { clearTimeout(timer); timer = 0; } };
    const isOver = () => {
      const A = areaRef.current;
      return px >= A.x && px < A.x + A.w && py >= A.y && py < A.y + height + OVER;
    };
    // hides after ms unless, by then, the pointer is on it, a menu or panel of it is open or no window has its height
    const hideSoon = (ms) => {
      if (!timer) timer = setTimeout(() => { timer = 0; if (!keep.current && mayHide.current && !isOver()) set(false); }, ms);
    };
    api.current = {
      show: () => { stop(); set(true); },
      cover: (yes) => {
        stop();
        if (!yes) set(true);
        else if (want.current && !keep.current && !isOver()) hideSoon(COVER_MS);
      },
      release: () => { if (want.current && mayHide.current && !isOver()) hideSoon(HIDE_MS); },
    };
    const off = addListener('pointermove', (e) => {
      px = e.x; py = e.y;
      const A = areaRef.current;
      const edge = e.x >= A.x && e.x < A.x + A.w && e.y >= A.y && e.y <= A.y + 1 && !moveGrab.get();
      if (!want.current) {
        if (edge && mayHide.current && !timer) timer = setTimeout(() => { timer = 0; set(true); }, REVEAL_MS);
        else if (!edge) stop();
      } else if (!isOver() && !keep.current && mayHide.current) hideSoon(HIDE_MS);
      else stop();
    });
    return () => { off(); stop(); cancelAnimationFrame(raf); api.current = null; };
  }, [on]);
  useEffect(() => { if (on) api.current?.cover(may); }, [may, on]);
  useEffect(() => { if (on) { if (keepOpen) api.current?.show(); else api.current?.release(); } }, [keepOpen, on]);
  return on ? p : 1;
}

// area: the display it is on (global coordinates; the main one, or each one with "menu bar on every display")
// clockPanel / controlCenter: that panel is open from this bar; unread: a notification came since it was last opened
// onClock(at) / onControlCenter(at): at is the clicked item's [x, width], for the panel to open under it
// active: the app's menus are lit here (false: dimmed, and a click first calls onActivate to light this bar)
// hidden: a maximized window has this display's bar height now (menuBar.autohide on): the bar comes back at the edge
export function MenuBar({ t: t0, height, focused, onLaunchpad, onControlCenter, controlCenter, onClock, clockPanel, unread, area = { x: 0, y: 0, w: screen.width, h: screen.height }, active = true, onActivate, hidden = false }) {
  const clock = useStore(clockTicker);
  const [s] = useSettings();         // the active keyboard layout lives in the settings
  const bar = menuBarPrefs(s);
  // (GitHub #313) the bar's opacity: Settings → Desktop & Dock → Menu Bar thins the fill and the blur (100 %, the
  // default, is this theme's own look), puts the usual look back while a window reaches the bar when asked to, and
  // lets the person pick light or dark text. With Transparency off the solid bar wins (sdk/menubarmodel.js barSurface).
  const lookPrefs = barLookPrefs(s);
  const [covered, setCovered] = useState(false);
  const watch = lookPrefs.solidCovered && lookPrefs.opacity < 100 && t0.effects !== false;
  const look = barSurface({ bg: t0.menuBg, blur: t0.blur, text: t0.menuText, textDim: t0.menuTextDim, hover: t0.menuHover }, lookPrefs, { effects: t0.effects !== false, covered: watch && covered });
  const t = look.clear ? { ...t0, menuBg: look.bg, blur: look.blur, menuText: look.text, menuTextDim: look.textDim, menuHover: look.hover } : t0;
  // (GitHub #311) the movable items in the person's order (settings.menuBar.order); without one the bar is as always
  const statusList = useStore(statusItems);
  const savedOrder = savedBarOrder(s);
  const [open, setOpen] = useState(null);
  const refs = { logo: useRef(null), app: useRef(null), window: useRef(null), help: useRef(null), cc: useRef(null), clock: useRef(null), bell: useRef(null) };
  const appRefs = useRef({});
  const app = focused ? getApp(focused) : null;
  const extra = useMenusWithSpeech(focused) || [];
  // (0.8.9.6.3, "Linux apps: one menu bar") a Linux app has its own menus in its window: the bar keeps its name and one
  // menu, Window, with the window's options (sdk/windowmenu.js systemMenuItems), unless the person brought LordOS's
  // menus back for that app (its window menu's "Show LordOS's menu row in this app")
  const focusWin = focused ? wm.get(focused) : null;
  const rowShown = useLinuxMenuRow(focusWin);
  const linuxOnly = !!focusWin && ownMenusWindow(focusWin) && !rowShown;
  // Menu position: below the item that opened it (from its right edge in Arabic/Hebrew).
  const anchorX = (ref) => {
    if (!ref?.current) return direction() === 'rtl' ? area.x + area.w - 6 : area.x + 6;
    const [x, , w] = lord.getLayout(ref.current.id);
    return direction() === 'rtl' ? x + w : x;
  };
  const toggle = (name, ref) => {
    if (!active && onActivate) onActivate();
    setOpen((o) => (o?.name === name ? null : { name, x: anchorX(ref) }));
  };
  // the pointer onto a menu title while another menu of this bar is open: that one opens instead (#190)
  const slide = (name, ref) => setOpen((o) => (barHover(o?.name, name) ? { name, x: anchorX(ref) } : o));
  const dim = !active;
  const close = () => setOpen(null);
  // the menus in the bar's order, for ← and → (keys: opened from the keyboard, its first row highlighted)
  const order = ['logo', 'app', ...extra.map((m, i) => `app${i}`), 'window', ...(linuxOnly ? [] : ['help'])];
  const refOf = (name) => refs[name] || { current: appRefs.current[name] };
  const step = (dir) => setOpen((o) => {
    if (!o) return o;
    const name = order[barIndex(order.length, order.indexOf(o.name), dir)];
    return { name, x: anchorX(refOf(name)), keys: true };
  });
  const live = useRef(active);
  live.current = active;
  useEffect(() => addMenuBarKeys({
    can: () => live.current,
    run: () => setOpen((o) => (o ? null : { name: 'logo', x: anchorX(refs.logo), keys: true })),
  }), []);
  const areaRef = useRef(area);
  areaRef.current = area;
  // the privacy panel (which apps capture, each with its Stop) keeps the bar too: it hangs from the bar's indicator
  const privacyPanel = useCapturePanelOpen();
  const shown = useReveal(bar.autohide, hidden, areaRef, height, !!open || !!controlCenter || !!clockPanel || privacyPanel, !!s.reduceMotion);
  // The capture indicator must never leave the screen with the bar: the SDK draws its corner pill on a display whose
  // bar is hidden (sdk/capturestatus.jsx CaptureCorner) until this bar says it is wholly in view, and again as soon as
  // it starts to go (and when it is gone for good: a display unplugged).
  const inView = shown >= 1;
  useEffect(() => { setBarInView(area.id, inView); return () => setBarInView(area.id, false); }, [area.id, inView]);

  const menus = {
    logo: { items: [
      { label: tr('shell.menu.about'), onClick: () => wm.open('about') },
      '-',
      { label: tr('shell.menu.settings'), onClick: () => wm.open('settings') },
      ...(getApp('store') ? [(() => { const n = storeUpdates(); return { label: tr('shell.menu.store'), hint: n ? tr('shell.menu.storeUpdates', { count: n }) : undefined,
        onClick: () => wm.open('store', n ? { args: { page: 'updates' } } : undefined) }; })()] : []),
      { label: tr('shell.menu.apps'), hint: 'F4', onClick: onLaunchpad },
      '-',
      { label: tr('shell.menu.recent'), submenu: recentItems(10) },
      '-',
      ...(getApp('forcequit') ? [{ label: tr('shell.menu.forceQuit'), hint: '❖⌥Esc', onClick: () => wm.open('forcequit') }, '-'] : []),
      ...(session.managed() ? [
        { label: tr('shell.menu.lock'), hint: '❖L', onClick: () => session.lock() },
        { label: tr('shell.menu.switchUser'), onClick: () => session.switchUser() },
      ] : []),
      { label: tr('shell.menu.logout'), onClick: () => session.quit() },
      ...(session.canPower() ? [
        '-',
        { label: tr('shell.menu.restart'), onClick: () => session.restart() },
        { label: tr('shell.menu.shutdown'), onClick: () => session.shutdown() },
      ] : []),
    ] },
    // the app menu under the app's name (About, Settings…, Hide, Quit; sdk/appcontrol.js)
    app: { items: app ? appMenuItems(focused) : [{ label: tr('shell.menu.about'), onClick: () => wm.open('about') }] },
    // Minimize, Zoom, Fill, Center, Move & Resize, Move to <display>, the open windows (sdk/windowmenu.js)
    window: { items: linuxOnly ? systemMenuItems(focused, { flavor: 'mac' }) : windowMenuItems(app ? focused : null) },
    help: { items: [
      ...(focused ? webHelpItems(focused) : []),
      ...(getApp('help') ? [{ label: tr('shell.help.open'), onClick: () => wm.open('help') }, { label: tr('shell.help.tour'), onClick: () => help.startTour() }, '-'] : []),
      { label: tr('shell.menu.about'), onClick: () => wm.open('about') },
      { label: tr('shell.help.theme'), disabled: true },
    ] },
  };
  extra.forEach((m, i) => { menus[`app${i}`] = { items: m.items }; });

  const cur = open && menus[open.name];
  const anchor = open && refOf(open.name);
  // with the switch on, the bar slides inside a box of its own size, so it never shows on a display above this one, and
  // isn't drawn at all while it is hidden (its menus need it shown: keepOpen)
  const clip = bar.autohide;
  if (clip && shown <= 0 && !cur) return null;
  const strip = (
    <View style={{
      position: 'absolute', left: clip ? 0 : area.x, top: clip ? -Math.round((1 - shown) * height) : area.y, width: area.w, height,
      flexDirection: 'row', alignItems: 'center', paddingHorizontal: 8, backgroundColor: t.menuBg, backdropFilter: `blur(${t.blur}px)`,
    }}>
      <BarItem t={t} label="LordOS" active={open?.name === 'logo'} anchorRef={refs.logo} onClick={() => toggle('logo', refs.logo)} onEnter={() => slide('logo', refs.logo)}>
        <LordOSGlyph size={16} color={t.menuText} />
      </BarItem>
      <BarItem t={t} active={open?.name === 'app'} anchorRef={refs.app} onClick={() => toggle('app', refs.app)} onEnter={() => slide('app', refs.app)}><Label t={t} bold dim={dim}>{app ? (app.builtin ? windowAppName(wm.get(focused)) : appName(app)) : 'LordOS'}</Label></BarItem>
      {extra.map((m, i) => {
        const key = `app${i}`;
        const ref = { get current() { return appRefs.current[key]; } };
        return (
          <BarItem key={key} t={t} active={open?.name === key} anchorRef={(inst) => { appRefs.current[key] = inst; }}
            onClick={() => toggle(key, ref)} onEnter={() => slide(key, ref)}><Label t={t} dim={dim}>{m.label}</Label></BarItem>
        );
      })}
      <BarItem t={t} active={open?.name === 'window'} anchorRef={refs.window} onClick={() => toggle('window', refs.window)} onEnter={() => slide('window', refs.window)}><Label t={t} dim={dim}>{tr('shell.menu.window')}</Label></BarItem>
      {linuxOnly ? null : <BarItem t={t} active={open?.name === 'help'} anchorRef={refs.help} onClick={() => toggle('help', refs.help)} onEnter={() => slide('help', refs.help)}><Label t={t} dim={dim}>{tr('shell.menu.help')}</Label></BarItem>}
      <View style={{ flex: 1 }} />
      {(() => {
        const kb = bar.keyboard ? (
          <BarItem key="keyboard" t={t} onClick={() => keyboard.next()}>
            <Label t={t}>{keyboard.label(keyboard.active())}</Label>
          </BarItem>
        ) : null;
        const search = bar.search ? <BarItem key="search" t={t} label={tr('shell.shortcuts.search')} onClick={() => spotlight.toggle(area)}><Label t={t}>⌕</Label></BarItem> : null;
        const bell = bar.bell ? <BarItem key="bell" t={t} label={tr('shell.shortcuts.notifications')} active={clockPanel} anchorRef={refs.bell} onClick={() => onClock(itemAt(refs.bell))}><BellGlyph color={t.menuText} dot={unread ? t.accent : null} /></BarItem> : null;
        const cc = <BarItem key="cc" t={t} label={tr('shell.shortcuts.quickSettings')} active={controlCenter} anchorRef={refs.cc} onClick={() => onControlCenter(itemAt(refs.cc))}><ControlGlyph t={t} /></BarItem>;
        // the bar's own order: the layout, the status items, the privacy indicators, search, Control Center, the bell
        if (!savedOrder) return [kb, <StatusItems key="status" color={t.menuText} />, <PrivacyIndicators key="privacy" />, search, cc, bell];
        // the person's order for what moves; the privacy indicators, the Control Center and the clock stay at the end
        const own = { keyboard: kb, search, bell };
        const ids = barOrder(['keyboard', ...shownStatusIds(statusList, s), 'search', 'bell'], savedOrder);
        return [...ids.map((id) => (id in own ? own[id] : <StatusItems key={id} only={id} color={t.menuText} />)), <PrivacyIndicators key="privacy" />, cc];
      })()}
      <BarItem t={t} active={clockPanel} anchorRef={refs.clock} onClick={() => onClock(itemAt(refs.clock))}><Label t={t}>{clock}</Label></BarItem>
    </View>
  );
  return (
    <View style={{ position: 'absolute', left: 0, top: 0, width: 0, height: 0 }}>
      {watch ? <BarCovered area={area} height={height} onChange={setCovered} /> : null}
      {clip ? <View style={{ position: 'absolute', left: area.x, top: area.y, width: area.w, height, overflow: 'hidden' }}>{strip}</View> : strip}
      {cur && <Menu key={open.name} x={open.x} y={area.y + height + 2} items={cur.items} onClose={close} anchor={anchor} width={260} keys={!!open.keys} onStep={step} />}
    </View>
  );
}

// One bar per display (only the main display's when the setting is off or the displays are mirrored). displays:
// screenDisplays(); every: menuBarEveryDisplay(settings); mirror: screen.mirror. control / clock: the display id
// whose Control Center / clock panel is open. onControlCenter(display, at) and onClock(display, at) open them there.
// Adding or removing a monitor re-renders the shell (startShell's screen revision): its bar comes and goes with it.
// hidden: the ids of the displays whose bar hides over a maximized window, joined by commas (sdk/menubarmodel.js
// hiddenBars; a string, so the memo below compares it by value)
function MenuBarsOf({ t, height, displays, every, mirror, focused, focusRect, control, clock, unread, onClock, onControlCenter, onLaunchpad, hidden = '' }) {
  const [pin, setPin] = useState(null);       // the dimmed bar the user clicked (sdk/menubarmodel.js pinBar)
  const bars = barDisplays(displays, every, mirror);
  const under = hidden ? hidden.split(',') : [];
  const focus = focused ? { id: focused, rect: focusRect || null } : null;
  const lit = activeBarId(displays, bars, focus, pin);
  return bars.map((d) => (
    <MenuBar key={d.id + ':' + d.x} t={t} height={height} focused={focused} area={d} active={d.id === lit} hidden={under.includes(String(d.id))}
      onActivate={() => setPin(pinBar(displays, focus, d.id))}
      controlCenter={control === d.id} clockPanel={clock === d.id} unread={unread}
      onClock={(at) => onClock(d, at)} onControlCenter={(at) => onControlCenter(d, at)} onLaunchpad={onLaunchpad} />
  ));
}

// The bars draw again for what they show, never because the desktop around them did (a window's title changing, a
// timer): handlers count as the same (the shell's only call its state setters), the displays and the focused window's
// frame by value; focusName (the focused window's app name, the bar's bold item) is compared only to draw again for it.
const sameRect = (a, b) => a === b || (!!a && !!b && a.x === b.x && a.y === b.y && a.w === b.w && a.h === b.h);
const sameDisplays = (a, b) => a === b || (Array.isArray(a) && Array.isArray(b) && a.length === b.length
  && a.every((d, i) => JSON.stringify(d) === JSON.stringify(b[i])));
export function sameBarProps(a, b) {
  const keys = new Set([...Object.keys(a), ...Object.keys(b)]);
  for (const k of keys) {
    const x = a[k], y = b[k];
    if (typeof x === 'function' && typeof y === 'function') continue;
    if (k === 'focusRect' ? !sameRect(x, y) : k === 'displays' ? !sameDisplays(x, y) : !Object.is(x, y)) return false;
  }
  return true;
}
export const MenuBars = memo(MenuBarsOf, sameBarProps);
