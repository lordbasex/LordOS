// A small menu at a point of the screen, in the popover layer (docs/LAYERS.md): the taskbar's jump
// lists, the Trash, the desktop, a window's title bar and the start menu's right click.
// items: [{ label, onClick, disabled, checked, destructive, hint, submenu } | '-']; submenus are flattened, unless
// `nested` (the window menu, 0.8.9.6.3): a row with a submenu then shows › and opens it beside itself, on hover after a
// short pause, on a click, or with → (← and Escape close it again; mirrored in Arabic/Hebrew).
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
  selectable, stepIndex, edgeIndex, menuAction, typeAhead, matchIndex, subPlace, SUB_DELAY } from '@lordos/sdk';
import { useEffect, useRef, useState } from 'react';

const ROW = 30, SEP = 9;
// the width a row asks for: the check, the label, the hint and the submenu's arrow, with the paddings
const measure = (s, size) => (typeof lord !== 'undefined' && lord.measureText ? lord.measureText(String(s), size, 400) : String(s).length * size * 0.55);
const rowWidth = (it) => 10 + 20 + 22 + measure(it.label, 13) + (it.hint ? 8 + measure(it.hint, 11) : 0) + (it.submenu ? 18 : 0) + 10;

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
  // a nested menu (the window menu) is as wide as its longest row, up to 420 px: its texts are long in some languages
  const width = nested ? Math.max(minWidth, Math.min(420, Math.max(0, ...items.filter((it) => it && it.label).map((it) => rowWidth(it))))) : minWidth;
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
  const H = items.reduce((h, it) => h + (it === '-' ? SEP : ROW), 10);
  const d = displayAt(x, y);
  const maxH = Math.max(120, d.h - 24);
  const h = Math.min(H, maxH);
  // in right-to-left languages the menu opens toward the left of the point
  const rtl = direction() === 'rtl';
  let left = rtl ? x - width : x;
  left = Math.max(d.x + 6, Math.min(left, d.x + d.w - width - 6));
  let top = above ? y - h : y;
  top = Math.max(d.y + 6, Math.min(top, d.y + d.h - h - 6));
  // a submenu goes beside its row, on the side with room (the reading direction's first)
  const SUB_W = Math.max(220, width - 20);
  const subAt = (i, fromKeys) => {
    const rowTop = 5 + items.slice(0, i).reduce((s, it) => s + (it === '-' ? SEP : ROW), 0);
    const p = subPlace({ x: left, w: width }, SUB_W, { x: d.x, w: d.w }, rtl);
    return { i, x: rtl ? p.x + SUB_W : p.x, y: top + rowTop - 5, keys: !!fromKeys };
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
  const rows = items.map((it, i) => (it === '-'
    ? <View key={i} style={{ height: 1, backgroundColor: t.separator, marginVertical: 4, marginHorizontal: 6 }} />
    : (
      <View key={i} onMouseEnter={() => hover(i, it)} onClick={() => pick(i, it)} accessibilityRole="menuitem" accessibilityState={{ disabled: !!it.disabled, checked: !!it.checked }}
        style={{ flexDirection: 'row', alignItems: 'center', height: ROW, paddingHorizontal: 10, gap: 8, borderRadius: t.menuItemRadius,
          backgroundColor: i === active || open?.i === i ? t.hover : 'transparent', opacity: it.disabled ? 0.45 : 1 }}>
        <Text style={{ width: 14, fontSize: 12, color: t.accent }}>{it.checked ? '✓' : ''}</Text>
        {it.dot ? <View style={{ width: 14, alignItems: 'center' }}><View style={{ width: 8, height: 8, borderRadius: 4, backgroundColor: it.dot }} /></View> : null}
        <Text style={{ flex: 1, fontSize: 13, color: it.destructive ? t.closeHover : t.text, whiteSpace: 'nowrap', textOverflow: 'ellipsis', textAlign: 'start' }}>{it.label}</Text>
        {it.hint ? <Text style={{ fontSize: 11, color: t.textDim }}>{it.hint}</Text> : null}
        {nested && it.submenu ? <Text style={{ fontSize: 13, color: t.textDim }}>{arrow}</Text> : null}
      </View>
    )));
  return (
    <Layer name="popover">
      <View ref={(n) => { ref.current = n; if (n) chain.add(n); if (boxRef) boxRef.current = n; }} onMouseDown={keep} onMouseEnter={onEnter}
        style={{ position: 'absolute', left, top, width, padding: 5, borderRadius: t.menuRadius,
          backgroundColor: t.panelBg, backdropFilter: t.blur ? `blur(${t.blur}px)` : undefined, border: `1px solid ${t.windowBorder}`, boxShadow: t.shadow }}>
        {H > maxH ? <ScrollView style={{ height: maxH - 10 }}>{rows}</ScrollView> : rows}
      </View>
      {open && items[open.i]?.submenu ? (
        <Menu key={open.i} t={t} items={items[open.i].submenu} x={open.x} y={open.y} width={SUB_W} keys={open.keys} nested sub chain={chain}
          onEnter={() => { clearTimeout(timer.current); setActive(open.i); }}
          onBack={() => { setActive(open.i); setOpen(null); }} onClose={closeAll} />
      ) : null}
    </Layer>
  );
}
