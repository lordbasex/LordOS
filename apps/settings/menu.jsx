// MOCK-UP (docs/SETTINGS-MENUS.md), not for merging: one menu for every Settings page that has pages of its own.
import { View, Text, Image, ScrollView, SectionTitle, Hairline, DenyView, useTheme, useStore, createStore, useNarrow, direction, spacing, typeScale } from '@lordos/sdk';
import { useState } from 'react';
import { settingsPageDeny } from '../../sdk/handsdeny.js';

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

// (Hands) The one box a group is drawn in, in the column and in a narrow window's page: what an agent may not touch
// (never: Hands' own rows) stays out of its reach at every width. Nothing else in this file draws a group's rows.
function MenuGroup({ never, children }) {
  return never ? <DenyView handsDeny="never">{children}</DenyView> : <View>{children}</View>;
}
// The menu's own box: a person-only page's menu is person-only like the page (sdk/handsdeny.js settingsPageDeny), and
// names its surface, so that a window lent to an agent is the same window for the menu and for the page.
function MenuBox({ section, style, children }) {
  const denied = settingsPageDeny(section);
  return <DenyView handsDeny={denied} handsSurface={denied ? `settings:${section}` : undefined} style={style}>{children}</DenyView>;
}

// groups: [{ title, never, rows: [{ id, icon | badge, label, detail, dot }] }]
function Rows({ groups, page, onPick }) {
  return groups.map((g, i) => (
    <MenuGroup key={i} never={g.never}>
      <View style={{ gap: 1 }}>
        {g.title ? <SectionTitle>{g.title}</SectionTitle> : null}
        {g.rows.map((r) => <MenuRow key={r.id} {...r} selected={r.id === page} onClick={() => onPick(r.id)} />)}
      </View>
    </MenuGroup>
  ));
}

export function SettingsMenu({ section, groups, page, onPick }) {
  const t = useTheme();
  return (
    <MenuBox section={section} style={{ width: MENU_W, backgroundColor: t.sidebarBg }}>
      <Hairline edge="end" />
      <ScrollView style={{ flex: 1, paddingHorizontal: 10 }}>
        <View style={{ height: 12 }} />
        <Rows groups={groups} page={page} onPick={onPick} />
        <View style={{ height: 12 }} />
      </ScrollView>
    </MenuBox>
  );
}

// a narrow window's way back from a page to the menu, in the title bar. From one of the person's own rows (Hands) it is
// the person's too: in the old menu it was inside the same never root.
export function MenuBack({ never, onClick }) {
  const t = useTheme();
  return (
    <MenuGroup never={never}>
      <View focusable onClick={onClick} onKeyDown={(e) => { if (e.key === 'Enter' || e.key === ' ') onClick(); }} accessibilityRole="button" style={{ width: 24, height: 26, alignItems: 'center', justifyContent: 'center' }}>
        <Text style={{ fontSize: 21, color: t.accent }}>{direction() === 'rtl' ? '›' : '‹'}</Text>
      </View>
    </MenuGroup>
  );
}

// a window too narrow for the column: the same menu is the section's first page
export function SettingsMenuPage({ section, groups, onPick }) {
  const t = useTheme();
  return (
    <MenuBox section={section} style={{ gap: 14, paddingBottom: 24 }}>
      {groups.map((g, i) => (
        <MenuGroup key={i} never={g.never}>
          <View style={{ gap: 4 }}>
            {g.title ? <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text, marginHorizontal: spacing.xs, textAlign: 'start' }}>{g.title}</Text> : null}
            <View style={{ borderRadius: t.groupRadius, backgroundColor: t.mode === 'dark' ? 'rgba(255,255,255,0.045)' : 'rgba(0,0,0,0.03)', border: `1px solid ${t.separator}`, overflow: 'hidden' }}>
              {g.rows.map((r, k) => <View key={r.id}>{k ? <View style={{ height: 1, marginStart: 36, backgroundColor: t.separator }} /> : null}<MenuRow {...r} chevron tall onClick={() => onPick(r.id)} /></View>)}
            </View>
          </View>
        </MenuGroup>
      ))}
    </MenuBox>
  );
}
