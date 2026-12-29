// MOCK-UP (docs/SETTINGS-MENUS.md), not for merging: one menu for every Settings page that has pages of its own.
import { View, Text, Image, ScrollView, SectionTitle, Hairline, DenyView, useTheme, useStore, createStore, useNarrow, direction, spacing, typeScale } from '@lordos/sdk';
import { useState } from 'react';

export const mock = createStore({ mono: false, page: { privacy: 'camera', cloud: 'home', network: 'wifi', ai: null }, list: false });
globalThis.__menuMock = mock;
export const menuPage = (section) => mock.get().page[section];
export const setMenuPage = (section, p) => mock.set({ page: { ...mock.get().page, [section]: p }, list: false });

const hex = (c) => (/^#([0-9a-f]{6})/i.exec(String(c)) || [0, '0a84ff'])[1].toLowerCase();
export function Sym({ name, size = 18, color }) {
  const t = useTheme();
  return <Image src={`svg:${size * 2}:${hex(color || t.accent)}:${lord.fs.home()}/.local/share/icons/menus/${name}-symbolic.svg`} style={{ width: size, height: size }} />;
}

// a row: SidebarItem's box, with the icon in an 18 px box that turns white when chosen, a state dot and a count
export function MenuRow({ icon, badge, label, detail, dot, selected, onClick, chevron, tall, soon }) {
  const t = useTheme();
  const [hover, setHover] = useState(false);
  const ind = t.selection === 'indicator', filled = selected && !ind;
  const sel = t.mode === 'dark' ? 'rgba(255,255,255,0.09)' : 'rgba(0,0,0,0.06)';
  return (
    <View onClick={onClick} focusable onMouseEnter={() => setHover(true)} onMouseLeave={() => setHover(false)} accessibilityRole="row" accessibilityState={{ selected: !!selected }}
      style={{ height: tall ? 38 : 28, paddingHorizontal: 10, borderRadius: t.controlRadiusSmall, flexDirection: 'row', alignItems: 'center', gap: 8, opacity: soon ? 0.45 : 1,
        backgroundColor: filled ? t.accent : selected ? sel : hover ? t.hover : 'transparent' }}>
      {selected && ind ? <View style={{ position: 'absolute', insetInlineStart: 0, top: 8, width: 3, height: 12, borderRadius: 2, backgroundColor: t.accent }} /> : null}
      <View style={{ width: 18, height: 18, alignItems: 'center', justifyContent: 'center' }}>
        {badge ? badge : <Sym name={icon} color={filled ? '#ffffff' : t.accent} />}
      </View>
      <Text style={{ flex: 1, fontSize: 13, fontWeight: selected && ind ? 600 : 500, color: filled ? '#fff' : t.text, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis', textAlign: 'start' }}>{label}</Text>
      {detail != null ? <Text style={{ fontSize: 11, color: filled ? 'rgba(255,255,255,0.8)' : t.textDim, whiteSpace: 'nowrap' }}>{detail}</Text> : null}
      {dot ? <View style={{ width: 7, height: 7, borderRadius: 4, backgroundColor: dot, border: filled ? '1px solid #ffffff' : undefined }} /> : null}
      {chevron ? <Text style={{ fontSize: 15, color: t.textDim }}>{direction() === 'rtl' ? '‹' : '›'}</Text> : null}
    </View>
  );
}

export const MENU_W = 236;
export const MENU_AT = 860;
export const useMenuColumn = () => !useNarrow(MENU_AT);

// groups: [{ title, never, rows: [{ id, icon | badge, label, detail, dot }] }]
function Rows({ groups, page, onPick, chevron }) {
  return groups.map((g, i) => {
    const body = (
      <View style={{ gap: 1 }}>
        {g.title ? <SectionTitle>{g.title}</SectionTitle> : null}
        {g.rows.map((r) => <MenuRow key={r.id} {...r} selected={!chevron && r.id === page} chevron={chevron} tall={chevron} onClick={() => onPick(r.id)} />)}
      </View>
    );
    // what an agent may not touch stays out of its reach inside the menu too (Hands' own rows)
    return g.never ? <DenyView key={i} handsDeny="never">{body}</DenyView> : <View key={i}>{body}</View>;
  });
}

export function SettingsMenu({ groups, page, onPick, deny }) {
  const t = useTheme();
  return (
    <DenyView handsDeny={deny} style={{ width: MENU_W, backgroundColor: t.sidebarBg }}>
      <Hairline edge="end" />
      <ScrollView style={{ flex: 1, paddingHorizontal: 10 }}>
        <View style={{ height: 12 }} />
        <Rows groups={groups} page={page} onPick={onPick} />
        <View style={{ height: 12 }} />
      </ScrollView>
    </DenyView>
  );
}

// a window too narrow for the column: the same menu is the section's first page
export function SettingsMenuPage({ groups, onPick, deny }) {
  const t = useTheme();
  return (
    <DenyView handsDeny={deny} style={{ gap: 14, paddingBottom: 24 }}>
      {groups.map((g, i) => {
        const box = (
          <View style={{ gap: 4 }}>
            {g.title ? <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text, marginHorizontal: spacing.xs, textAlign: 'start' }}>{g.title}</Text> : null}
            <View style={{ borderRadius: t.groupRadius, backgroundColor: t.mode === 'dark' ? 'rgba(255,255,255,0.045)' : 'rgba(0,0,0,0.03)', border: `1px solid ${t.separator}`, overflow: 'hidden' }}>
              {g.rows.map((r, k) => <View key={r.id}>{k ? <View style={{ height: 1, marginStart: 36, backgroundColor: t.separator }} /> : null}<MenuRow {...r} chevron tall onClick={() => onPick(r.id)} /></View>)}
            </View>
          </View>
        );
        return <View key={i}>{box}</View>;
      })}
    </DenyView>
  );
}
