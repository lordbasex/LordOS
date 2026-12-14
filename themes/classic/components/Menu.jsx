// A small menu at a point of the screen, in the popover layer (docs/LAYERS.md): the taskbar's jump
// lists, the Trash, the desktop, a window's title bar and the start menu's right click.
// items: [{ label, onClick, disabled, checked, destructive | danger, hint, submenu, header } | '-']; submenus are
// flattened, unless `nested` (the window menu, 0.8.9.6.3; an app's menus in a window's menu strip, 0.8.10): a row
// with a submenu then shows › and opens it beside itself, on hover after a short pause, on a click, or with → (← and
// Escape close it again; mirrored in Arabic/Hebrew).
// (0.8.10) The menu is as wide as its widest row, from `width` up to the SDK's cap (sdk/menunav.js menuWidth,
// MENU_MAX_W): a longer label (a window's title in the Window menu) is cut with an ellipsis at its end and its
// shortcut stays. The theme's tokens shape it: menuRadius and menuItemRadius, menuHighlight ('accent': the row under
// the pointer is filled with the accent and its text is onAccent, as in Flow; 'subtle': a light fill) and
// menuRowHeight (30 by default; Workspaces' 26).
// Keyboard (sdk/menunav.js): ↑/↓ move and wrap, skipping separators and disabled rows, Home/End jump, Enter/Space
// choose, Escape closes, and typing the first letters of a row goes to it. `keys`: opened from the keyboard, so its
// first row starts highlighted; `onStep(dir)`: → (+1) and ← (-1) move to the next or previous menu of the strip
// that opened it (mirrored in Arabic/Hebrew). `above`: the menu ends at y (a bottom taskbar) instead of starting there.
// `boxRef`: receives the menu's node. The menu is a portal into the popover layer, so its rows are not
// inside the panel that opened it: a panel that closes on a click outside itself must also treat a
// click in its menu as inside (the start menu), or it unmounts the menu before the row's click lands.
// The menu stays inside the display of the point it opens at (a jump list near the edge of one taskbar must not
// spill onto the next display).
import { View, Text, Layer, ScrollView, addListener, takeTextFocus, releaseTextFocus, focusToken, restoreFocus, textFocusOwner, direction, displayAt, holdKeyboard,
  selectable, stepIndex, edgeIndex, menuAction, typeAhead, matchIndex, subPlace, SUB_DELAY, menuWidth } from '@lordos/sdk';
import { useEffect, useRef, useState } from 'react';

// Hands (LordOS's AI agents): this menu takes the keys with no node focused, so it says so (handsPopup) and lord-server
// asks its rows before an agent's key: a row that is the person's (handsDeny 'never', final) refuses every key while
// the menu shows. A row that opens a submenu holding such a row carries a never mark of no size, so the key that would
// open the submenu is refused too (a submenu that is not a list yet counts as holding one). rowDeny is the one test for
// both: any handsDeny a row carries ('never', true) is marked on the row itself. Kept here, not imported:
// the theme also runs on a LordOS whose SDK has no such helper.
const rowDeny = (it) => (!it || typeof it !== 'object' || !it.handsDeny ? undefined : it.handsDeny === 'never' ? 'never' : true);
// a row's handsFinal, the same test as LordOS's own menus (sdk/menunav.js rowFinal): final true; a danger or destructive
// row 'auto' (final inside a person-only surface or the window the person lent), unless it says final: false
const rowFinal = (it) => (!it || typeof it !== 'object' ? undefined : it.final === true ? true : it.final === false ? undefined : it.danger || it.destructive ? 'auto' : undefined);
const holdsPersonRow = (items) => (!Array.isArray(items) ? !!items
  : items.some((it) => !!it && typeof it === 'object' && (rowDeny(it) !== undefined || it.final === true || (!!it.submenu && holdsPersonRow(it.submenu)))));
const SUBMENU_MARK_STYLE = { position: 'absolute', left: 0, top: 0, width: 0, height: 0 };
const SEP = 9, HEAD = 22;
// the width a row asks for: the check, the label, the hint and the submenu's arrow, with the paddings and gaps
const measure = (s, size) => (typeof lord !== 'undefined' && lord.measureText ? lord.measureText(String(s), size, 400) : String(s).length * size * 0.55);
const rowWidth = (it) => 10 + 10 + 14 + 8 + (it.dot ? 22 : 0) + measure(it.label, 13) + (it.hint ? 8 + measure(it.hint, 11) : 0) + (it.submenu ? 16 : 0) + 10 + 2;

export function flatten(items) {
  const out = [];
  for (const it of items || []) {
    if (it && it !== '-' && it.submenu) { if (out.length && out[out.length - 1] !== '-') out.push('-'); out.push(...it.submenu); }
    else if (it) out.push(it);
  }
  return tidy(out);
}
// no separator first, last or twice in a row
function tidy(out) {
  while (out[0] === '-') out.shift();
  while (out[out.length - 1] === '-') out.pop();
  return out.filter((it, i) => !(it === '-' && out[i - 1] === '-'));
}

// nested: submenus open beside their row. sub: this is one (← and Escape give the keys back to the menu that opened
// it: onBack); chain: the boxes of the menus open together, so a click in any of them is inside
export function Menu({ t, items: raw, x, y, above, onClose, width: minWidth = 240, boxRef, keys = false, onStep, nested = false, sub = false, onBack, chain: chainIn, onEnter }) {
  // while it shows, its keys are the menu's: Escape closes it and never reaches the app or machine behind (runtime holdKeyboard)
  useEffect(() => holdKeyboard(), []);
  const items = nested ? tidy((raw || []).filter(Boolean)) : flatten(raw);
  const ROW = t.menuRowHeight || 30;
  const rowH = (it) => (it === '-' ? SEP : it.header ? HEAD : ROW);
  const d = displayAt(x, y);
  // as wide as its widest row, from minWidth up to the SDK's cap and the display (sdk/menunav.js menuWidth)
  const width = menuWidth(items, { min: minWidth, area: d.w, row: rowWidth });
  const accentLit = t.menuHighlight === 'accent';
  const ref = useRef(null);
  const own = useRef(new Set());
  const chain = chainIn || own.current;
  const [active, setActive] = useState(() => (keys ? edgeIndex(items) : -1));
  const [open, setOpen] = useState(null);          // the submenu: { i, x, y, keys }
  const timer = useRef(0);
  const st = useRef({});
  const ok = selectable;
  const typed = useRef(null);
  const holder = useRef(null);                     // { tok, onKey }
  // a press in the menu is not a press elsewhere: the menu keeps the keyboard (sdk/components.jsx drops it otherwise)
  const keep = () => { const k = holder.current; if (k && textFocusOwner() === k.tok) takeTextFocus(k.tok, k.onKey); };
  const H = items.reduce((h, it) => h + rowH(it), 10);
  const maxH = Math.max(120, d.h - 24);
  const h = Math.min(H, maxH);
  // in right-to-left languages the menu opens toward the left of the point
  const rtl = direction() === 'rtl';
  let left = rtl ? x - width : x;
  left = Math.max(d.x + 6, Math.min(left, d.x + d.w - width - 6));
  let top = above ? y - h : y;
  top = Math.max(d.y + 6, Math.min(top, d.y + d.h - h - 6));
  // a submenu goes beside its row, on the side with room (the reading direction's first)
  // as wide as its own rows (from 200 px), the same rule as this one
  const subWidth = (i) => menuWidth(tidy((items[i]?.submenu || []).filter(Boolean)), { min: 200, area: d.w, row: rowWidth });
  const subAt = (i, fromKeys) => {
    const rowTop = 5 + items.slice(0, i).reduce((s, it) => s + rowH(it), 0);
    const w = subWidth(i);
    const p = subPlace({ x: left, w: width }, w, { x: d.x, w: d.w }, rtl);
    return { i, w, x: rtl ? p.x + w : p.x, y: top + rowTop - 5, keys: !!fromKeys };
  };
  st.current = { items, active, onClose, onStep, open, sub, onBack, subAt };
  const closeAll = () => { setOpen(null); onClose(); };
  useEffect(() => {
    const offPtr = addListener('pointerdown', (e) => {
      for (let n = e.target; n; n = n.parent) { if (n === ref.current) return; for (const b of chain) if (n === b) return; }
      if (!st.current.sub) st.current.onClose();
    });
    const prev = focusToken();
    const tok = {};
    const onKey = (e) => {
      const { items: list, active: a, onClose: close, onStep: step, sub: isSub, onBack: back, subAt: place } = st.current;
      const act = menuAction(e, direction() === 'rtl');
      const go = (i) => { if (i >= 0) setActive(i); };
      if (act !== 'type') typed.current = null;
      if (act === 'close') (isSub && back ? back : close)();
      else if (act === 'next' || act === 'prev') go(stepIndex(list, a, act === 'next' ? 1 : -1));
      else if (act === 'first' || act === 'last') go(edgeIndex(list, act === 'last'));
      else if (act === 'activate' && ok(list[a])) { if (list[a].submenu && nested) setOpen(place(a, true)); else { close(); list[a].onClick?.(); } }
      else if (act === 'open' && nested && ok(list[a]) && list[a].submenu) setOpen(place(a, true));
      else if (act === 'back' && isSub && back) back();
      else if ((act === 'open' || act === 'back') && step) step(act === 'open' ? 1 : -1);
      else if (act === 'type') { typed.current = typeAhead(typed.current, e.char, Date.now()); go(matchIndex(list, a, typed.current.buf)); }
    };
    holder.current = { tok, onKey };
    takeTextFocus(tok, onKey);
    // the field that had the keys gets them back, unless the click that closed the menu gave them to another one
    return () => { offPtr(); clearTimeout(timer.current); if (ref.current) chain.delete(ref.current); const mine = textFocusOwner() === tok; releaseTextFocus(tok); if (mine) restoreFocus(prev); };
  }, []);
  const hover = (i, it) => {
    setActive(ok(it) ? i : -1);
    if (!nested) return;
    clearTimeout(timer.current);
    if (open && open.i === i) return;
    timer.current = setTimeout(() => setOpen(it.submenu && ok(it) ? subAt(i, false) : null), SUB_DELAY);
  };
  const pick = (i, it) => {
    if (it.disabled) return;
    if (nested && it.submenu) { clearTimeout(timer.current); setOpen(subAt(i, false)); return; }
    onClose(); it.onClick?.();
  };
  const arrow = '›';                   // mirrored by the engine in right-to-left (a bidi-mirrored character)
  const rows = items.map((it, i) => {
    if (it === '-') return <View key={i} style={{ height: 1, backgroundColor: t.separator, marginVertical: 4, marginHorizontal: 6 }} />;
    if (it.header) {
      return <Text key={i} style={{ height: HEAD, paddingHorizontal: 12, paddingTop: 5, fontSize: 11, fontWeight: 600, color: t.textDim, whiteSpace: 'nowrap', textOverflow: 'ellipsis', textAlign: 'start' }}>{it.header}</Text>;
    }
    const lit = (i === active || open?.i === i) && !it.disabled;
    const on = lit && accentLit ? (t.onAccent || '#ffffff') : null;      // the text on the accent fill
    return (
      <View key={i} onMouseEnter={() => hover(i, it)} onClick={() => pick(i, it)} accessibilityRole="menuitem" accessibilityState={{ disabled: !!it.disabled, checked: !!it.checked }}
        handsFinal={rowFinal(it)} handsDeny={rowDeny(it)}
        style={{ flexDirection: 'row', alignItems: 'center', height: ROW, paddingHorizontal: 10, gap: 8, borderRadius: t.menuItemRadius,
          backgroundColor: lit ? (accentLit ? t.accent : t.hover) : 'transparent', opacity: it.disabled ? 0.45 : 1 }}>
        <Text style={{ width: 14, fontSize: 12, color: on || t.accent }}>{it.checked ? '✓' : ''}</Text>
        {it.dot ? <View style={{ width: 14, alignItems: 'center' }}><View style={{ width: 8, height: 8, borderRadius: 4, backgroundColor: it.dot }} /></View> : null}
        {/* a label longer than the menu's cap is cut at its end; the shortcut and the arrow after it stay */}
        <Text style={{ flex: 1, fontSize: 13, color: on || (it.destructive || it.danger ? t.closeHover : t.text), whiteSpace: 'nowrap', textOverflow: 'ellipsis', textAlign: 'start' }}>{it.label}</Text>
        {it.hint ? <Text style={{ fontSize: 11, color: on || t.textDim, whiteSpace: 'nowrap' }}>{it.hint}</Text> : null}
        {nested && it.submenu ? <Text style={{ fontSize: 13, color: on || t.textDim }}>{arrow}</Text> : null}
        {it.submenu && holdsPersonRow(it.submenu) ? <View handsDeny="never" style={SUBMENU_MARK_STYLE} /> : null}
      </View>
    );
  });
  return (
    <Layer name="popover">
      <View ref={(n) => { ref.current = n; if (n) chain.add(n); if (boxRef) boxRef.current = n; }} handsPopup onMouseDown={keep} onMouseEnter={onEnter}
        style={{ position: 'absolute', left, top, width, padding: 5, borderRadius: t.menuRadius,
          backgroundColor: t.panelBg, backdropFilter: t.blur ? `blur(${t.blur}px)` : undefined, border: `1px solid ${t.windowBorder}`, boxShadow: t.shadow }}>
        {H > maxH ? <ScrollView style={{ height: maxH - 10 }}>{rows}</ScrollView> : rows}
      </View>
      {open && items[open.i]?.submenu ? (
        <Menu key={open.i} t={t} items={items[open.i].submenu} x={open.x} y={open.y} width={open.w} keys={open.keys} nested sub chain={chain}
          onEnter={() => { clearTimeout(timer.current); setActive(open.i); }}
          onBack={() => { setActive(open.i); setOpen(null); }} onClose={closeAll} />
      ) : null}
    </Layer>
  );
}
