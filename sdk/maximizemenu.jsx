// maximizemenu.jsx — (0.8.10) the tiling menu on a title bar's maximize button, drawn by the SDK so every theme
// that puts <MaximizeHover> in its button shows the same one (sdk/maximizemenumodel.js has what it offers and where
// it goes; Settings → Appearance → Style settings → Windows → "Tiling menu on the maximize button" turns it off).
//
//   <MaximizeHover win={w} extra={[{ label, onClick }]} />
//       inside the theme's maximize button, covering it: resting the pointer on the button for HOVER_MS, holding it
//       down for PRESS_MS or a right click opens the panel under the button. It never changes a plain click: the press
//       and the click go on to the button, whose onClick is the theme's own (a click also closes the panel). Only the
//       click that ends a long press is kept from the button. extra: the theme's own rows at the end of the panel
//       (Workspaces: its layout flyout). Nothing is drawn, and nothing opens, while the switch is off.
//   <MaximizeMenu />
//       the panel, in the popover layer of startShell's root (sdk/index.js LocaleRoot). Two groups of small pictures of
//       the screen (Move & Resize, Fill & Arrange), then Full Screen and Return to Previous Size. It closes when the
//       pointer leaves the button and the panel, on Escape, on a press anywhere else, when the window moves, and it
//       never opens while a window is dragged or a mouse button is held. Opened with a right click or a long press it
//       takes the keyboard like a menu (arrows, Home, End, Enter, Escape); opened by resting the pointer it doesn't (the
//       person may be typing): only Escape. The same choices are in the window menu (Alt+Space → Tiling ›) for the
//       keyboard alone. It appears at once, with no animation (nothing for Reduce motion to turn off).
// The actions are the Window menu's own (wm.snap's zones, wm.arrange's layouts through sdk/windowmenu.js arrangeWith).
import { useEffect, useRef, useState } from 'react';
import { View, Text, addListener, displayAt, holdKeyboard } from '@lordos/runtime';
import { useStore, createStore } from './store.js';
import { useTheme } from './theme.js';
import { t, direction } from './i18n.js';
import { wm, windows, moveGrab, isWindowLocked, canFullScreen } from './windows.js';
import { settings } from './settings.js';
import { snapRect, ARRANGE_ZONES } from './snap.js';
import { maximizeMenuOn } from './windowbuttons.js';
import { takeTextFocus, releaseTextFocus, focusToken, restoreFocus, textFocusOwner } from './components.jsx';
import { tilingOthers, arrangeWith } from './windowmenu.js';
import { maximizeMenuModel, maximizeMenuEntries, maximizeMenuStep, maximizeMenuPlace, canOpenByHover, HOVER_MS, PRESS_MS, LEAVE_MS } from './maximizemenumodel.js';

// { id, button: { x, y, w, h }, keys, extra, sig } | null
export const maximizeMenu = createStore(null);

let leaveTimer = 0;
let buttonHeld = false;            // a mouse button is down somewhere (MaximizeMenu listens)
const sigOf = (w) => (w ? `${w.x}|${w.y}|${w.w}|${w.h}|${!!w.maximized}|${w.snapped || ''}|${!!w.minimized}|${!!w.fullscreen}` : '');
const stateOf = (w) => ({ has: !!w, maximized: !!w?.maximized, snapped: w?.snapped || null, fullscreen: !!w?.fullscreen, pip: !!w?.pip,
  locked: !!w && isWindowLocked(w.id), others: w ? tilingOthers(w.id).length : 0,
  // full screen from the shell: a LordOS app's window in this process (a Linux app's surface goes full screen by itself)
  canFullscreen: canFullScreen(w) });

export function cancelMaximizeMenuClose() { clearTimeout(leaveTimer); leaveTimer = 0; }
export function closeMaximizeMenu() { cancelMaximizeMenuClose(); if (maximizeMenu.get()) maximizeMenu.set(null); }
export function closeMaximizeMenuSoon(ms = LEAVE_MS) { cancelMaximizeMenuClose(); if (maximizeMenu.get()) leaveTimer = setTimeout(closeMaximizeMenu, ms); }
// Opens the panel for window `id` under its maximize button (button: its box on the screen). False when it must not
// open (no such window, a locked, picture-in-picture or full screen one, the switch off).
export function openMaximizeMenu(id, button, { keys = false, extra = [] } = {}) {
  const w = id ? wm.get(id) : null;
  if (!w || !button || !maximizeMenuOn(settings.get()) || !maximizeMenuModel(stateOf(w))) return false;
  cancelMaximizeMenuClose();
  maximizeMenu.set({ id, button, keys: !!keys, extra: (extra || []).filter((x) => x && x.label && typeof x.onClick === 'function'), sig: sigOf(w) });
  return true;
}

export function MaximizeHover({ win, extra }) {
  const on = useStore(settings, maximizeMenuOn);
  const ref = useRef(null), timer = useRef(0), long = useRef(false);
  useEffect(() => () => clearTimeout(timer.current), []);
  if (!on || !win) return null;
  const open = (keys) => {
    const n = ref.current;
    if (!n) return false;
    try { const [x, y, w, h] = lord.getLayout(n.id); return openMaximizeMenu(win.id, { x, y, w, h }, { keys, extra }); } catch (e) { return false; }
  };
  const may = () => canOpenByHover({ enabled: true, dragging: !!moveGrab.get(), buttonHeld, locked: isWindowLocked(win.id), pip: !!win.pip, fullscreen: !!win.fullscreen });
  return (
    // role "none": not a control of its own for a screen reader or Hands, the button under it keeps its name
    <View ref={ref} accessibilityRole="none"
      onMouseEnter={() => {
        clearTimeout(timer.current);
        if (maximizeMenu.get()?.id === win.id) { cancelMaximizeMenuClose(); return; }
        if (may()) timer.current = setTimeout(() => { if (may()) open(false); }, HOVER_MS);
      }}
      onMouseLeave={() => { clearTimeout(timer.current); closeMaximizeMenuSoon(); }}
      onMouseDown={(e) => {
        clearTimeout(timer.current);
        long.current = false;
        if (e.button) return;
        timer.current = setTimeout(() => { long.current = open(true); }, PRESS_MS);
      }}
      onMouseUp={() => clearTimeout(timer.current)}
      // a plain click goes on to the theme's button, unchanged; the release of a long press is not a click on it
      onClick={(e) => { clearTimeout(timer.current); if (long.current) { long.current = false; e.stopPropagation(); } else closeMaximizeMenu(); }}
      onDoubleClick={(e) => { if (long.current) e.stopPropagation(); }}
      onContextMenu={(e) => { e.stopPropagation(); clearTimeout(timer.current); if (!moveGrab.get()) open(true); }}
      style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0 }} />
  );
}

const ARRANGE_KEY = { 'left-right': 'leftRight', 'right-left': 'rightLeft', 'top-bottom': 'topBottom', 'bottom-top': 'bottomTop', quarters: 'quarters' };
export function maximizeEntryLabel(e) {
  if (e.kind === 'zone') return t(e.key === 'max' ? 'shell.window.fill' : `shell.window.zone.${e.key}`);
  if (e.kind === 'arrange') return t(`shell.window.arrange.${ARRANGE_KEY[e.key]}`);
  if (e.kind === 'fullscreen') return t('shell.window.fullScreen');
  return t('shell.window.previousSize');
}
function run(id, e) {
  if (e.kind === 'zone') { wm.focus(id); wm.snap(id, e.key); }
  else if (e.kind === 'arrange') arrangeWith(id, e.key);
  else if (e.kind === 'fullscreen') wm.toggleFullScreen(id);       // the Window menu's and ❖⌃F's path
  else wm.snap(id, 'restore');
}

const CELL_W = 38, CELL_H = 30, GLYPH_W = 26, GLYPH_H = 18, GAP = 4, PAD = 10, HEAD = 18, ROW = 26;
export const MAXIMIZE_MENU_W = PAD * 2 + 6 * CELL_W + 5 * GAP;
const heightOf = (m, extra) => PAD * 2 + HEAD + m.move.length * CELL_H + (m.move.length - 1) * GAP + 8 + HEAD + CELL_H
  + (m.more.length + extra ? 8 + (m.more.length + extra) * ROW : 0);

// A small picture of the screen with the zones filled: always left to right, as the screen is.
function Pictogram({ zones, color, fill, dim }) {
  const a = { x: 2, y: 2, w: GLYPH_W - 4, h: GLYPH_H - 4 };
  return (
    <View style={{ width: GLYPH_W, height: GLYPH_H, borderRadius: 4, border: `1px solid ${color}`, direction: 'ltr', pointerEvents: 'none' }}>
      {zones.map((z, i) => {
        const r = snapRect(z, a);
        return <View key={z} style={{ position: 'absolute', left: r.x - 1 + (r.x > a.x ? 0.5 : 0), top: r.y - 1 + (r.y > a.y ? 0.5 : 0),
          width: r.w - (r.x > a.x || r.w < a.w ? 0.5 : 0), height: r.h - (r.y > a.y || r.h < a.h ? 0.5 : 0), borderRadius: 2, backgroundColor: i === 0 ? fill : dim }} />;
      })}
    </View>
  );
}

export function MaximizeMenu() {
  const m = useStore(maximizeMenu);
  const th = useTheme();
  const w = useStore(windows, (ws) => (m ? ws.find((x) => x.id === m.id) || null : null));
  const grab = useStore(moveGrab);
  const [active, setActive] = useState(-1);
  const inside = useRef(false);
  const st = useRef({});
  // a mouse button held anywhere: resting on the button must not open the panel then (sdk/maximizemenumodel.js canOpenByHover)
  useEffect(() => {
    const offDown = addListener('pointerdown', () => { buttonHeld = true; });
    const offUp = addListener('pointerup', () => { buttonHeld = false; });
    return () => { offDown(); offUp(); buttonHeld = false; };
  }, []);
  const model = m && w ? maximizeMenuModel(stateOf(w)) : null;
  const entries = maximizeMenuEntries(model);
  const gone = !!m && (!model || grab != null || sigOf(w) !== m.sig);
  st.current = { m, entries, active };
  useEffect(() => { if (gone) closeMaximizeMenu(); }, [gone]);
  useEffect(() => { setActive(-1); }, [m?.id, m?.sig]);
  const pick = (e) => { const id = st.current.m?.id; closeMaximizeMenu(); if (id && e && !e.disabled) run(id, e); };
  useEffect(() => {
    if (!m) return undefined;
    // a press outside the panel closes it (the press itself goes where it was made: a click on the maximize button
    // still maximizes); Escape closes it
    const offPtr = addListener('pointerdown', () => { if (inside.current) { inside.current = false; return; } closeMaximizeMenu(); });
    if (!m.keys) {
      const offKey = addListener('keydown', (e) => { if (e.key === 'Escape') closeMaximizeMenu(); });
      return () => { offPtr(); offKey(); };
    }
    const release = holdKeyboard();
    const prev = focusToken();
    const tok = {};
    takeTextFocus(tok, (e) => {
      const cur = st.current;
      if (e.key === 'Escape') { closeMaximizeMenu(); return; }
      if (e.key === 'Enter' || e.key === ' ' || e.key === 'Space') {
        const n = cur.entries.length + (cur.m?.extra.length || 0);
        if (cur.active >= cur.entries.length && cur.active < n) { const x = cur.m.extra[cur.active - cur.entries.length]; closeMaximizeMenu(); x.onClick(); }
        else if (cur.active >= 0) pick(cur.entries[cur.active]);
        return;
      }
      const all = [...cur.entries, ...(cur.m?.extra || []).map(() => ({ disabled: false }))];
      setActive(maximizeMenuStep(all, cur.active, e.key));
    });
    return () => { offPtr(); const mine = textFocusOwner() === tok; releaseTextFocus(tok); if (mine) restoreFocus(prev); release(); };
  }, [m?.id, m?.sig, m?.keys]);
  if (!m || !model || gone) return null;
  const d = displayAt(m.button.x + m.button.w / 2, m.button.y + m.button.h / 2);
  const size = { w: MAXIMIZE_MENU_W, h: heightOf(model, m.extra.length) };
  const at = maximizeMenuPlace(m.button, size, d);
  const dark = th.mode === 'dark';
  const line = th.textDim, accent = th.accent;
  // the pictures are the screen's, left to right in every language; their rows start where the text does
  const side = direction() === 'rtl' ? 'flex-end' : 'flex-start';
  let n = -1;
  const cell = (e) => {
    const i = ++n, on = active === i && !e.disabled;
    const zones = e.kind === 'zone' ? [e.key] : ARRANGE_ZONES[e.key];
    return (
      <View key={e.key} accessibilityRole="menuitem" accessibilityLabel={maximizeEntryLabel(e)} accessibilityState={{ disabled: !!e.disabled, checked: !!e.current }}
        title={maximizeEntryLabel(e)} onMouseEnter={() => setActive(e.disabled ? -1 : i)} onClick={() => pick(e)}
        style={{ width: CELL_W, height: CELL_H, borderRadius: 6, alignItems: 'center', justifyContent: 'center', opacity: e.disabled ? 0.35 : 1,
          backgroundColor: on ? th.hover : 'transparent', border: `1px solid ${e.current ? accent : 'transparent'}` }}>
        <Pictogram zones={zones} color={line} fill={on || e.current ? accent : th.text} dim={line} />
      </View>
    );
  };
  const head = (key) => <Text style={{ height: HEAD, fontSize: 11, fontWeight: 600, color: th.textDim, textAlign: 'start', whiteSpace: 'nowrap' }}>{t(key)}</Text>;
  const textRow = (key, label, onClick) => {
    const i = ++n, on = active === i;
    return (
      <View key={key} accessibilityRole="menuitem" accessibilityLabel={label} onMouseEnter={() => setActive(i)} onClick={onClick}
        style={{ height: ROW, borderRadius: 5, paddingHorizontal: 8, justifyContent: 'center', backgroundColor: on ? accent : 'transparent' }}>
        <Text style={{ fontSize: 13, color: on ? '#ffffff' : th.text, textAlign: 'start', whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis' }}>{label}</Text>
      </View>
    );
  };
  return (
    <View handsPopup="panel" accessibilityRole="menu" accessibilityLabel={t('shell.window.tiling')}
      onMouseEnter={cancelMaximizeMenuClose} onMouseLeave={() => closeMaximizeMenuSoon()} onMouseDown={() => { inside.current = true; }}
      style={{ position: 'absolute', left: at.left, top: at.top, width: size.w, padding: PAD, borderRadius: (th.menuRadius || 8) + 2,
        backgroundColor: th.panelBg || (dark ? 'rgba(30,30,34,0.96)' : 'rgba(255,255,255,0.97)'), backdropFilter: th.blur ? `blur(${th.blur}px)` : undefined,
        border: `1px solid ${th.windowBorder || th.separator}`, boxShadow: th.shadow || '0 10px 30px rgba(0,0,0,0.35)' }}>
      {head('shell.window.moveResize')}
      <View style={{ gap: GAP }}>
        {model.move.map((row, r) => <View key={r} style={{ flexDirection: 'row', gap: GAP, direction: 'ltr', justifyContent: side }}>{row.map(cell)}</View>)}
      </View>
      <View style={{ height: 8 }} />
      {head('shell.window.fillArrange')}
      <View style={{ flexDirection: 'row', gap: GAP, direction: 'ltr', justifyContent: side }}>{model.fill.map(cell)}</View>
      {model.more.length + m.extra.length ? <View style={{ height: 1, marginVertical: 3.5, backgroundColor: th.separator }} /> : null}
      {model.more.map((e) => textRow(e.key, maximizeEntryLabel(e), () => pick(e)))}
      {m.extra.map((x, i) => textRow(`x${i}`, x.label, () => { closeMaximizeMenu(); x.onClick(); }))}
    </View>
  );
}
