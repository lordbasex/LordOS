// settingsmenu.jsx — the one menu of Settings (docs/SETTINGS-MENUS.md): named groups of rows, each with a small
// one-colour icon, its name, a count or a word at the end and a state dot. Settings' main column is one, and so is the
// second column of a page that has pages of its own (Artificial intelligence, Privacy…); in a window too narrow for that
// second column the same rows are the page's first page, as cards with "›".
//
//   groups: [{ id, title, never, rows: [{ id, icon, badge, label, detail, dot, say }] }]
//     title: none for a group with no name (an overview)
//     icon: a name of assets/symbols; badge: an element instead of it (an account's own colour)
//     detail: a count, or one or two words; never cut (a long label ends in "…" before it)
//     dot: a colour, and say: the same in words, which goes with the row's name (a colour alone says nothing)
//     never: rows that no level of Hands opens (Hands' own). One box draws the rows of a group at every width, and that
//       box is where the mark is, so an agent reaches them in neither
//   page: the row shown; onPick(id); handsDeny and handsSurface: the page's own, as its content has them
//   menuRef: { current: { focus() } }, the keyboard back on the row of the page shown (Escape in a page)
//
// The keyboard: the menu is one Tab stop, the row shown (or the one the arrows left); ↓ ↑ Home End go through the rows
// and Enter or Space opens one. The row itself has the focus (sdk/focus.js focusTo), so what lord-server and focus.js
// check for an agent's key is the row's own place: a "never" row takes no agent's Enter, and its arrows stop before it.
import { useEffect, useRef, useState } from 'react';
import { View, Text, Image } from '@lordos/runtime';
import { ScrollView, SectionTitle } from './components.jsx';
import { DenyView } from './handsscope.js';
import { useTheme } from './theme.js';
import { Hairline, spacing, typeScale } from './controls.jsx';
import { useNarrow } from './narrow.jsx';
import { direction } from './i18n.js';
import { hexColor } from './iconsrc.js';
import { focusTo } from './focus.js';
import { rowKey } from './focusmodel.js';

// the second column's width, and the window's from which it is a column (Settings' own column and a readable page
// beside it); below, the menu is the page's first page
export const SETTINGS_MENU_W = 248;
export const SETTINGS_MENU_AT = 860;
export const useSettingsMenuColumn = () => !useNarrow(SETTINGS_MENU_AT);

// One of LordOS's own one-colour icons (assets/symbols/<name>-symbolic.svg: 24 × 24, line 1.8), drawn by lord-media. Its
// box is there before it arrives, so nothing moves; with no lord-media the name beside it is enough.
export function SymbolIcon({ name, size = 18, color }) {
  const t = useTheme();
  const px = Math.max(16, Math.min(256, Math.ceil(size * 2)));
  return (
    <View style={{ width: size, height: size }}>
      {/^[a-z0-9]+$/.test(name || '') ? <Image src={`svg:${px}:${hexColor(color || t.accent) || '0a84ff'}:asset:symbols/${name}-symbolic.svg`} style={{ width: size, height: size }} /> : null}
    </View>
  );
}

function MenuRow({ row: r, selected, list, stop, nodes, onPick, onKey }) {
  const t = useTheme();
  const [hover, setHover] = useState(false);
  // selection 'indicator' (a theme token): a light fill and a short accent bar at the leading edge, as SidebarItem's
  const ind = t.selection === 'indicator';
  const filled = selected && !ind;
  const sel = t.mode === 'dark' ? 'rgba(255,255,255,0.09)' : 'rgba(0,0,0,0.06)';
  return (
    <View ref={(n) => { if (n) nodes.current[r.id] = n; else delete nodes.current[r.id]; }}
      onClick={() => onPick(r.id)} onKeyDown={(e) => onKey(e, r.id)} focusable={stop ? true : 'keys'} focusOnPress
      onFocus={() => onKey(null, r.id)} onMouseEnter={() => setHover(true)} onMouseLeave={() => setHover(false)}
      accessibilityRole="row" accessibilityState={{ selected: !!selected }} accessibilityLabel={r.say ? `${r.label}, ${r.say}` : undefined}
      style={{ height: list ? 40 : 28, paddingHorizontal: 10, borderRadius: list ? 0 : t.controlRadiusSmall, flexDirection: 'row', alignItems: 'center', gap: 8,
        backgroundColor: filled ? t.accent : selected ? sel : hover ? t.hover : 'transparent' }}>
      {selected && ind ? <View style={{ position: 'absolute', insetInlineStart: 0, top: 8, width: 3, height: 12, borderRadius: 2, backgroundColor: t.accent }} /> : null}
      <View style={{ width: 18, height: 18, alignItems: 'center', justifyContent: 'center' }}>{r.badge || <SymbolIcon name={r.icon} color={filled ? '#ffffff' : t.accent} />}</View>
      <Text style={{ flex: 1, minWidth: 0, fontSize: 13, fontWeight: selected && ind ? 600 : 500, color: filled ? '#fff' : t.text, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis', textAlign: 'start' }}>{r.label}</Text>
      {r.detail != null && r.detail !== '' ? <Text style={{ fontSize: 11, maxWidth: '50%', color: filled ? 'rgba(255,255,255,0.8)' : t.textDim, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis' }}>{r.detail}</Text> : null}
      {r.dot ? <View style={{ width: 7, height: 7, borderRadius: 4, backgroundColor: r.dot, border: filled ? '1px solid #ffffff' : undefined }} /> : null}
      {list ? <Text style={{ fontSize: 15, color: t.textDim }}>{direction() === 'rtl' ? '‹' : '›'}</Text> : null}
    </View>
  );
}

// The one box a group's rows are drawn in, at every width (never: the person's own at every level of Hands).
function MenuGroup({ never, children }) {
  return never ? <DenyView handsDeny="never">{children}</DenyView> : <View>{children}</View>;
}

// The rows of every group: the column's, or (list) the cards of a narrow window's first page.
export function SettingsMenuRows({ groups, page, onPick, list, menuRef }) {
  const t = useTheme();
  const nodes = useRef({});
  const rows = groups.flatMap((g) => g.rows);
  const [lit, setLit] = useState(null);
  useEffect(() => { setLit(null); }, [page]);
  const has = (id) => rows.some((r) => r.id === id);
  const stop = lit != null && has(lit) ? lit : has(page) ? page : rows[0]?.id;
  if (menuRef) menuRef.current = { focus: () => focusTo(nodes.current[has(page) ? page : stop]) };
  useEffect(() => () => { if (menuRef) menuRef.current = null; }, []);
  // e null: the row got the focus (Tab, an arrow or a press), and Tab comes back to it
  const onKey = (e, id) => {
    if (!e) { setLit(id); return false; }
    const k = rowKey(e, { index: rows.findIndex((r) => r.id === id), count: rows.length });
    if (k == null) return false;
    focusTo(nodes.current[rows[k].id]);
    return true;
  };
  const row = (r) => <MenuRow key={r.id} row={r} selected={!list && r.id === page} list={list} stop={r.id === stop} nodes={nodes} onPick={onPick} onKey={onKey} />;
  if (!list) {
    return groups.map((g) => (
      <MenuGroup key={g.id} never={g.never}>
        <View style={{ gap: 1 }}>
          {g.title ? <SectionTitle>{g.title}</SectionTitle> : null}
          {g.rows.map(row)}
        </View>
      </MenuGroup>
    ));
  }
  return groups.map((g) => (
    <MenuGroup key={g.id} never={g.never}>
      <View style={{ gap: 6 }}>
        {g.title ? <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text, paddingHorizontal: spacing.xs, textAlign: 'start' }}>{g.title}</Text> : null}
        <View style={{ borderRadius: t.groupRadius, backgroundColor: t.mode === 'dark' ? 'rgba(255,255,255,0.045)' : 'rgba(0,0,0,0.03)', border: `1px solid ${t.separator}`, overflow: 'hidden' }}>
          {g.rows.map((r, i) => <View key={r.id}>{i ? <View style={{ height: 1, marginStart: 36, backgroundColor: t.separator }} /> : null}{row(r)}</View>)}
        </View>
      </View>
    </MenuGroup>
  ));
}

// The second column. In a person-only page the menu is person-only as the page is, and names the same surface: the names
// in it (accounts, networks) are the page's, and a window lent to an agent is lent for both.
export function SettingsMenu({ handsDeny, handsSurface, ...rest }) {
  const t = useTheme();
  return (
    <DenyView handsDeny={handsDeny} handsSurface={handsSurface} accessibilityRole="list" style={{ width: SETTINGS_MENU_W, backgroundColor: t.sidebarBg }}>
      <Hairline edge="end" />
      <ScrollView focusable={false} style={{ flex: 1, paddingHorizontal: 10 }}>
        <View style={{ height: 12 }} />
        <SettingsMenuRows {...rest} />
        <View style={{ height: 12 }} />
      </ScrollView>
    </DenyView>
  );
}

// A narrow window: the same rows as the page's first page, and the way back to them from a row's page, in the title bar
// (never: from one of the person's own rows, where the way out was always the person's too).
export function SettingsMenuPage({ handsDeny, handsSurface, ...rest }) {
  return (
    <DenyView handsDeny={handsDeny} handsSurface={handsSurface} accessibilityRole="list" style={{ gap: 16, paddingBottom: 24 }}>
      <SettingsMenuRows list {...rest} />
    </DenyView>
  );
}
export function SettingsMenuBack({ never, label, onClick }) {
  const t = useTheme();
  return (
    <MenuGroup never={never}>
      <View focusable onClick={onClick} accessibilityRole="button" accessibilityLabel={label} style={{ width: 24, height: 28, borderRadius: t.controlRadiusSmall, alignItems: 'center', justifyContent: 'center' }}>
        <Text style={{ fontSize: 21, color: t.accent }}>{direction() === 'rtl' ? '›' : '‹'}</Text>
      </View>
    </MenuGroup>
  );
}
