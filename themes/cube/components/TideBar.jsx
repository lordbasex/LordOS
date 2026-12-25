// The tide bar: Cube's menu bar is three floating glass pills over the sea, never a full-width strip.
//   start  the LordOS menu, the focused app's name and its menus (Window and Help too), as a menu bar's
//   centre the face pager: one square per desktop (and per full-screen desktop), the one showing lit in aqua; a click
//          switches to it (on the cube, when it is the switch effect), a click on the lit one turns the cube freely
//          (or opens the Overview without the cube)
//   end    the keyboard layout, the status items, the privacy indicators, search, Control Center, the bell and the clock
// One bar per display (Settings → Desktop & Dock → Menu Bar → "Show the menu bar on every display"): the app's menus are
// lit on the focused window's display and dimmed on the others (sdk/menubarmodel.js). F10 or ⌥ alone opens the lit bar's
// first menu, ← and → move between its menus. Hidden over a maximized window when Menu Bar asks for it, and on a
// full-screen desktop, coming back at the top edge (the SDK's useEdgeReveal, as Flow's bar).
// Right to left the pills keep their places mirrored by the layout (row direction), and the pager's squares follow the
// desktops' order mirrored, as the strip does.
import * as SDK from '@lordos/sdk';
import { View, Text, SearchGlyph, useStore, sharedTicker, barDisplays, activeBarId, pinBar, wm, getApp, session, useMenusWithSpeech, t as tr, appName, keyboard, useSettings, direction, windowAppName, ANDROID_LOADING_APP, LordOSGlyph, spotlight, PrivacyIndicators, StatusItems, help, menuClock, appMenuItems, recentItems, storeUpdates, windowMenuItems, menuBarPrefs, addMenuBarKeys, barIndex, barHover, webHelpItems, systemMenuItems, useLinuxMenuRow, ownMenusWindow,
  statusItems, shownStatusIds, savedBarOrder, barOrder, barLookPrefs, barSurface, barStrip, useDockCovered, moveGrab, setBarInView, useBarInView, useCapturePanelOpen, useEdgeReveal, useBarsHeld, barHideMode, BAR_DWELL_MS, clipboardPanel,
  desktopList, activeDesktop, desktopName, switchDesktop, toggleOverview, cubeOn, openCube } from '@lordos/sdk';
import { memo, useState, useRef, useEffect } from 'react';
import { Menu } from './Menu.jsx';

export const PILL_H = 32;
export const PILL_TOP = 8;
export const BAR_H = PILL_TOP + PILL_H + 8;    // the strip the pills take from the work area

// (full screen in its own desktop) the displays a full-screen desktop covers now, where the bar gives way; an older SDK
// without it has none
const useFullscreenBars = SDK.useFullscreenBars || (() => '');

const clockTicker = sharedTicker((d) => menuClock(d), 1000);
const itemAt = (ref) => { try { const [x, , w] = lord.getLayout(ref.current.id); return [x, w]; } catch (e) { return null; } };

function PillItem({ t, children, onClick, active, anchorRef, onEnter, label }) {
  const [hover, setHover] = useState(false);
  return (
    <View ref={anchorRef} onClick={onClick} accessibilityLabel={label || undefined} onMouseEnter={() => { setHover(true); onEnter?.(); }} onMouseLeave={() => setHover(false)}
      style={{ alignSelf: 'stretch', justifyContent: 'center' }}>
      <View style={{ height: PILL_H - 8, paddingHorizontal: 9, borderRadius: (PILL_H - 8) / 2, justifyContent: 'center', flexDirection: 'row', alignItems: 'center',
        backgroundColor: active || hover ? t.menuHover : 'transparent' }}>
        {children}
      </View>
    </View>
  );
}

const Label = ({ t, children, bold, dim }) => (
  <Text style={{ fontSize: 13, fontWeight: bold ? 700 : 500, color: dim ? t.menuTextDim : t.menuText, whiteSpace: 'nowrap' }}>{children}</Text>
);

// A pill: glass, a thin light edge, fully round ends.
const Pill = ({ t, children, style }) => (
  <View style={{ height: PILL_H, borderRadius: PILL_H / 2, flexDirection: 'row', alignItems: 'center', paddingHorizontal: 6,
    backgroundColor: t.menuBg, backdropFilter: `blur(${t.blur}px)`, border: `1px solid ${t.pillEdge}`, boxShadow: '0 6px 18px rgba(0,8,14,0.28)', ...style }}>
    {children}
  </View>
);

function ControlGlyph({ t }) {
  const bar = (top, knob) => (
    <View style={{ position: 'absolute', left: 0, top, width: 16, height: 6, borderRadius: 3, border: `1.5px solid ${t.menuText}` }}>
      <View style={{ position: 'absolute', left: knob, top: 0.5, width: 2, height: 2, borderRadius: 1, backgroundColor: t.menuText }} />
    </View>
  );
  return <View style={{ width: 16, height: 14, direction: 'ltr' }}>{bar(0, 9)}{bar(8, 2)}</View>;
}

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

// The face pager: one rounded square per desktop, the one showing lit. Its own small component, so the bar doesn't draw
// again when the desktop changes. Each square is the cube's trigger (cubeTrigger, lord-server's src/cube/trigger.h):
// the person's press on it is what lets lord.cube.open follow; without the mark a click only ever opened the Overview.
function FacePager({ t }) {
  const list = useStore(desktopList);
  const active = useStore(activeDesktop);
  const [hover, setHover] = useState(null);
  return (
    <View accessibilityLabel={tr('shell.cube.pager')} style={{ flexDirection: 'row', alignItems: 'center', gap: 8, paddingHorizontal: 10 }}>
      {list.map((id) => {
        const on = id === active;
        return (
          <View key={id} accessibilityLabel={desktopName(id)} onMouseEnter={() => setHover(id)} onMouseLeave={() => setHover(null)}
            cubeTrigger={cubeOn()}
            onClick={() => { if (!on) switchDesktop(id); else if (!(cubeOn() && openCube())) toggleOverview(); }}
            style={{ width: 18, height: PILL_H - 8, alignItems: 'center', justifyContent: 'center' }}>
            <View style={{ width: on ? 15 : 12, height: on ? 15 : 12, borderRadius: 4,
              backgroundColor: on ? t.aqua : hover === id ? t.menuText : t.menuTextDim, opacity: on ? 1 : 0.7,
              boxShadow: on ? `0 0 10px ${t.aqua}` : 'none' }} />
          </View>
        );
      })}
    </View>
  );
}

function BarCovered({ area, height, onChange }) {
  const covered = useDockCovered(barStrip(area, height), true);
  useEffect(() => { onChange(covered); }, [covered]);
  return null;
}

const OVER = 8;

export function TideBar({ t: t0, focused, onLaunchpad, onControlCenter, controlCenter, onClock, clockPanel, unread, area, active = true, onActivate, hidden = false }) {
  const height = BAR_H;
  const clock = useStore(clockTicker);
  const [s] = useSettings();
  const bar = menuBarPrefs(s);
  const lookPrefs = barLookPrefs(s);
  const [covered, setCovered] = useState(false);
  const watch = lookPrefs.solidCovered && lookPrefs.opacity < 100 && t0.effects !== false;
  const look = barSurface({ bg: t0.menuBg, blur: t0.blur, text: t0.menuText, textDim: t0.menuTextDim, hover: t0.menuHover }, lookPrefs, { effects: t0.effects !== false, covered: watch && covered });
  const full = useFullscreenBars().split(',').includes(String(area.id));
  const t = look.clear && !hidden && !full ? { ...t0, menuBg: look.bg, blur: look.blur, menuText: look.text, menuTextDim: look.textDim, menuHover: look.hover } : t0;
  const statusList = useStore(statusItems);
  const savedOrder = savedBarOrder(s);
  const [open, setOpen] = useState(null);
  const refs = { logo: useRef(null), app: useRef(null), window: useRef(null), help: useRef(null), cc: useRef(null), clock: useRef(null), bell: useRef(null) };
  const appRefs = useRef({});
  const app = focused ? getApp(focused) : null;
  const extra = useMenusWithSpeech(focused) || [];
  const focusWin = focused ? wm.get(focused) : null;
  const rowShown = useLinuxMenuRow(focusWin);
  const linuxOnly = !!focusWin && ownMenusWindow(focusWin) && !rowShown;
  const anchorX = (ref) => {
    if (!ref?.current) return direction() === 'rtl' ? area.x + area.w - 6 : area.x + 6;
    const [x, , w] = lord.getLayout(ref.current.id);
    return direction() === 'rtl' ? x + w : x;
  };
  const toggle = (name, ref) => {
    if (!active && onActivate) onActivate();
    setOpen((o) => (o?.name === name ? null : { name, x: anchorX(ref) }));
  };
  const slide = (name, ref) => setOpen((o) => (barHover(o?.name, name) ? { name, x: anchorX(ref) } : o));
  const dim = !active;
  const close = () => setOpen(null);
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
  const hides = barHideMode(s) !== 'never';
  const privacyPanel = useCapturePanelOpen();
  const popups = useBarsHeld();
  const clipPanel = !!useStore(clipboardPanel);
  const reveal = useEdgeReveal({
    enabled: hides || full, may: hidden || full, dwell: BAR_DWELL_MS, press: true, reduce: !!s.reduceMotion,
    atEdge: (x, y) => { const A = areaRef.current; return x >= A.x && x < A.x + A.w && y >= A.y && y <= A.y + 1; },
    isOver: (x, y) => { const A = areaRef.current; return x >= A.x && x < A.x + A.w && y >= A.y && y < A.y + height + OVER; },
    blocked: () => !!moveGrab.get(),
    show: !!open || !!controlCenter || !!clockPanel || privacyPanel,
    hold: popups || clipPanel,
  });
  const inView = reveal >= 1;
  useEffect(() => { setBarInView(area.id, inView); return () => setBarInView(area.id, false); }, [area.id, inView]);
  const told = useBarInView(area.id);
  const shown = reveal < 1 && told ? 1 : reveal;

  const menus = {
    logo: { items: [
      { label: tr('shell.menu.about'), onClick: () => wm.open('about') },
      '-',
      { label: tr('shell.menu.settings'), onClick: () => wm.open('settings') },
      ...(getApp('store') ? [(() => { const n = storeUpdates(); return { label: tr('shell.menu.store'), hint: n ? tr('shell.menu.storeUpdates', { count: n }) : undefined,
        onClick: () => wm.open('store', n ? { args: { page: 'updates' } } : undefined) }; })()] : []),
      { label: tr('shell.menu.apps'), hint: 'F4', onClick: onLaunchpad },
      ...(cubeOn() ? [{ label: tr('shell.cube.turn'), hint: '❖⇧↑', cubeTrigger: true, onClick: () => openCube() }] : []),
      '-',
      { label: tr('shell.menu.recent'), submenu: recentItems(10) },
      '-',
      ...(getApp('forcequit') ? [{ label: tr('shell.menu.forceQuit'), hint: '❖⌥Esc', onClick: () => wm.open('forcequit') }, '-'] : []),
      ...(session.managed() ? [
        { label: tr('shell.menu.lock'), hint: '❖L', final: true, onClick: () => session.lock() },
        { label: tr('shell.menu.switchUser'), final: true, onClick: () => session.switchUser() },
      ] : []),
      { label: tr('shell.menu.logout'), final: true, onClick: () => session.quit() },
      ...(session.canPower() ? [
        '-',
        { label: tr('shell.menu.restart'), final: true, onClick: () => session.restart() },
        { label: tr('shell.menu.shutdown'), final: true, onClick: () => session.shutdown() },
      ] : []),
    ] },
    app: { items: app ? appMenuItems(focused) : [{ label: tr('shell.menu.about'), onClick: () => wm.open('about') }] },
    window: { items: linuxOnly ? systemMenuItems(focused, { flavor: 'mac' }) : windowMenuItems(app ? focused : null) },
    help: { items: [
      ...(focused ? webHelpItems(focused) : []),
      ...(getApp('help') ? [{ label: tr('shell.help.open'), onClick: () => wm.open('help') }, { label: tr('shell.help.tour'), onClick: () => help.startTour() }, '-'] : []),
      { label: tr('shell.menu.about'), onClick: () => wm.open('about') },
    ] },
  };
  extra.forEach((m, i) => { menus[`app${i}`] = { items: m.items }; });

  // (LordOS Hands) only the app's own menus (app0…: its menus and their providers' rows) are tied to its window; the
  // shell's (the LordOS menu, the app menu, Window with the open windows, Help) stay the shell's, never a lent window's
  const cur = open && menus[open.name];
  const anchor = open && refOf(open.name);
  const clip = hides || full;
  const away = clip && shown <= 0 && !cur;
  const status = (() => {
    const kb = bar.keyboard ? (
      <PillItem key="keyboard" t={t} onClick={() => keyboard.next()}><Label t={t}>{keyboard.label(keyboard.active())}</Label></PillItem>
    ) : null;
    const search = bar.search ? <PillItem key="search" t={t} label={tr('shell.shortcuts.search')} onClick={() => spotlight.toggle(area)}><SearchGlyph color={t.menuText} /></PillItem> : null;
    const bell = bar.bell ? <PillItem key="bell" t={t} label={tr('shell.shortcuts.notifications')} active={clockPanel} anchorRef={refs.bell} onClick={() => onClock(itemAt(refs.bell))}><BellGlyph color={t.menuText} dot={unread ? t.accent : null} /></PillItem> : null;
    const cc = <PillItem key="cc" t={t} label={tr('shell.shortcuts.quickSettings')} active={controlCenter} anchorRef={refs.cc} onClick={() => onControlCenter(itemAt(refs.cc))}><ControlGlyph t={t} /></PillItem>;
    if (!savedOrder) return [kb, <StatusItems key="status" color={t.menuText} />, (away ? null : <PrivacyIndicators key="privacy" />), search, cc, bell];
    const own = { keyboard: kb, search, bell };
    const ids = barOrder(['keyboard', ...shownStatusIds(statusList, s), 'search', 'bell'], savedOrder);
    return [...ids.map((id) => (id in own ? own[id] : <StatusItems key={id} only={id} color={t.menuText} />)), (away ? null : <PrivacyIndicators key="privacy" />), cc];
  })();
  const strip = (
    <View style={{
      position: 'absolute', left: clip ? 0 : area.x, top: clip ? -Math.round((1 - shown) * height) : area.y, width: area.w, height,
      flexDirection: 'row', alignItems: 'flex-start', paddingTop: PILL_TOP, paddingHorizontal: 12, pointerEvents: 'box-none',
    }}>
      <View style={{ flex: 1, flexDirection: 'row', pointerEvents: 'box-none', minWidth: 0 }}>
        <Pill t={t} style={{ maxWidth: Math.round(area.w * 0.4), overflow: 'hidden' }}>
          <PillItem t={t} label={tr('monitor.lordos')} active={open?.name === 'logo'} anchorRef={refs.logo} onClick={() => toggle('logo', refs.logo)} onEnter={() => slide('logo', refs.logo)}>
            <View style={{ width: 16, height: 16, borderRadius: 8, backgroundColor: t.aqua, alignItems: 'center', justifyContent: 'center' }}>
              <LordOSGlyph size={11} color="#032029" />
            </View>
          </PillItem>
          <PillItem t={t} active={open?.name === 'app'} anchorRef={refs.app} onClick={() => toggle('app', refs.app)} onEnter={() => slide('app', refs.app)}>
            <Label t={t} bold dim={dim}>{app ? (app.builtin || app.id === ANDROID_LOADING_APP ? windowAppName(wm.get(focused)) : appName(app)) : 'LordOS'}</Label>
          </PillItem>
          {extra.map((m, i) => {
            const key = `app${i}`;
            const ref = { get current() { return appRefs.current[key]; } };
            return (
              <PillItem key={key} t={t} active={open?.name === key} anchorRef={(inst) => { appRefs.current[key] = inst; }}
                onClick={() => toggle(key, ref)} onEnter={() => slide(key, ref)}><Label t={t} dim={dim}>{m.label}</Label></PillItem>
            );
          })}
          <PillItem t={t} active={open?.name === 'window'} anchorRef={refs.window} onClick={() => toggle('window', refs.window)} onEnter={() => slide('window', refs.window)}><Label t={t} dim={dim}>{tr('shell.menu.window')}</Label></PillItem>
          {linuxOnly ? null : <PillItem t={t} active={open?.name === 'help'} anchorRef={refs.help} onClick={() => toggle('help', refs.help)} onEnter={() => slide('help', refs.help)}><Label t={t} dim={dim}>{tr('shell.menu.help')}</Label></PillItem>}
        </Pill>
      </View>
      <Pill t={t}><FacePager t={t} /></Pill>
      <View style={{ flex: 1, flexDirection: 'row', justifyContent: 'flex-end', pointerEvents: 'box-none', minWidth: 0 }}>
        <Pill t={t}>
          {status}
          <PillItem t={t} active={clockPanel} anchorRef={refs.clock} onClick={() => onClock(itemAt(refs.clock))}><Label t={t}>{clock}</Label></PillItem>
        </Pill>
      </View>
    </View>
  );
  return (
    <View style={{ position: 'absolute', left: 0, top: 0, width: 0, height: 0 }}>
      {watch ? <BarCovered area={area} height={height} onChange={setCovered} /> : null}
      {clip ? <View style={{ position: 'absolute', left: area.x, top: area.y, width: area.w, height, overflow: 'hidden', display: away ? 'none' : 'flex', pointerEvents: 'box-none' }}>{strip}</View> : strip}
      {cur && <Menu key={open.name} x={open.x} y={area.y + PILL_TOP + PILL_H + 4} items={cur.items} onClose={close} anchor={anchor} width={260} keys={!!open.keys} onStep={step} win={/^app\d+$/.test(open.name) && focused ? focused : undefined} />}
    </View>
  );
}

function TideBarsOf({ t, displays, every, mirror, focused, focusRect, control, clock, unread, onClock, onControlCenter, onLaunchpad, hidden = '' }) {
  const [pin, setPin] = useState(null);
  const bars = barDisplays(displays, every, mirror);
  const under = hidden ? hidden.split(',') : [];
  const focus = focused ? { id: focused, rect: focusRect || null } : null;
  const lit = activeBarId(displays, bars, focus, pin);
  return bars.map((d) => (
    <TideBar key={d.id + ':' + d.x} t={t} focused={focused} area={d} active={d.id === lit} hidden={under.includes(String(d.id))}
      onActivate={() => setPin(pinBar(displays, focus, d.id))}
      controlCenter={control === d.id} clockPanel={clock === d.id} unread={unread}
      onClock={(at) => onClock(d, at)} onControlCenter={(at) => onControlCenter(d, at)} onLaunchpad={onLaunchpad} />
  ));
}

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
export const TideBars = memo(TideBarsOf, sameBarProps);
