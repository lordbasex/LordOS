// ui.jsx — the pieces of a safe's settings (docs/SAFE-SETTINGS.md): a machine's settings' kit (sdk/settingskit.jsx) with this window's glyphs,
// rows with their buttons, boxes that say something, the choices and the sheets.
import { View, Text, ScrollView, FormFields, addListener, settingsKit, useWindowPalette, SettingsCard, PillButton } from '@lordos/sdk';
import { useEffect, useRef } from 'react';

export const { Sym, SideRow, PaneHeader, Pill, SheetHeader } = settingsKit('safes/symbols');
export const Card = SettingsCard;
export const Btn = PillButton;

export const T = ({ s = 13, b, dim, c, children, style }) => {
  const p = useWindowPalette();
  return <Text style={{ fontSize: s, fontWeight: b ? 600 : 400, lineHeight: 1.4, color: c || (dim ? p.dim : p.text), textAlign: 'start', ...style }}>{children}</Text>;
};
// a link: another way to do the step
export const Link = ({ label, onClick }) => { const p = useWindowPalette(); return <View onClick={onClick} accessibilityRole="button" accessibilityLabel={label} style={{ alignSelf: 'flex-start' }}><T s={12} c={p.accent}>{label}</T></View>; };

// a box that says something: calm, or worth doing (warn)
export function Note({ warn, title, icon = 'lock', children, actions }) {
  const p = useWindowPalette();
  return (
    <View style={{ flexDirection: 'row', gap: 12, padding: 14, borderRadius: 14, backgroundColor: warn ? (p.dark ? '#4a3512' : '#fff1d6') : p.dark ? 'rgba(255,255,255,0.05)' : 'rgba(0,0,0,0.04)' }}>
      <Sym name={icon} size={22} color={warn ? (p.dark ? '#ffc56e' : '#a85600') : p.text} />
      <View style={{ flex: 1, minWidth: 0, gap: 6 }}>
        {title ? <T b>{title}</T> : null}
        {children ? <T s={12.5} dim={!warn}>{children}</T> : null}
        {actions ? <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 8, marginTop: 4 }}>{actions}</View> : null}
      </View>
    </View>
  );
}

// a row: a glyph, what it is and how it is now, and its buttons; in a narrow window they go under it
export function Item({ icon, title, sub, children, last, stack }) {
  const p = useWindowPalette();
  return (
    <View style={{ flexDirection: 'row', flexWrap: stack ? 'wrap' : 'nowrap', alignItems: 'center', gap: 12, paddingHorizontal: 16, paddingVertical: 11, minHeight: 54, borderBottomWidth: last ? 0 : 1, borderColor: p.line }}>
      {icon ? <Sym name={icon} size={20} /> : null}
      <View style={{ flexGrow: 1, flexShrink: 1, flexBasis: stack ? 220 : 0, minWidth: 0 }}>
        <T s={14}>{title}</T>
        {sub ? <T s={12} dim>{sub}</T> : null}
      </View>
      {children}
    </View>
  );
}

// one of several; was: it is how it is now, and another one is chosen
export function Choice({ on, title, sub, was, last, disabled, onClick }) {
  const p = useWindowPalette();
  return (
    <View onClick={disabled ? undefined : onClick} accessibilityRole="radio" accessibilityLabel={title} accessibilityState={{ checked: !!on, disabled: !!disabled }}
      style={{ flexDirection: 'row', alignItems: 'center', gap: 12, paddingHorizontal: 16, paddingVertical: 10, borderBottomWidth: last ? 0 : 1, borderColor: p.line, opacity: disabled && !on ? 0.55 : 1 }}>
      <View style={{ width: 18, height: 18, borderRadius: 9, alignItems: 'center', justifyContent: 'center', backgroundColor: on ? p.accent : 'transparent', border: `1.5px solid ${on ? p.accent : p.dim}` }}>
        {on ? <View style={{ width: 7, height: 7, borderRadius: 4, backgroundColor: '#fff' }} /> : null}
      </View>
      <View style={{ flex: 1, minWidth: 0 }}><T s={14} b={on}>{title}</T><T s={12} dim>{sub}</T></View>
      {was ? <T s={12} dim>{was}</T> : null}
    </View>
  );
}

export const Foot = ({ children }) => <View style={{ flexDirection: 'row', flexWrap: 'wrap', justifyContent: 'flex-end', gap: 10 }}>{children}</View>;

// A sheet over the window, as tall as what it has and never taller than the window: then its body scrolls. Escape closes it (onClose), a press outside doesn't:
// there may be a password half typed. over: the file dialog; then Escape is its own
export function Sheet({ width = 560, title, subtitle, children, footer, onClose, over }) {
  const p = useWindowPalette();
  const live = useRef(null);
  live.current = over ? null : onClose;
  useEffect(() => addListener('keydown', (e) => { if (e.key === 'Escape') live.current?.(); }), []);
  return (
    <View modal style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0, backgroundColor: p.dark ? 'rgba(0,0,0,0.5)' : 'rgba(30,30,40,0.28)', alignItems: 'center', justifyContent: 'center', padding: 16 }}>
      <View accessibilityRole="dialog" accessibilityLabel={title} style={{ width, maxWidth: '100%', maxHeight: '100%', borderRadius: 16, overflow: 'hidden', backgroundColor: p.dark ? '#1f1f2b' : '#f6f6f8',
        border: `1px solid ${p.dark ? 'rgba(255,255,255,0.12)' : 'rgba(0,0,0,0.12)'}`, boxShadow: '0 24px 64px rgba(0,0,0,0.55)' }}>
        <SheetHeader title={title} subtitle={subtitle} />
        <ScrollView style={{ flex: -1 }}><FormFields><View style={{ padding: 20, gap: 14 }}>{children}</View></FormFields></ScrollView>
        <View style={{ paddingHorizontal: 20, paddingTop: 4, paddingBottom: 18 }}><Foot>{footer}</Foot></View>
      </View>
      {over || null}
    </View>
  );
}

// a control that rests: it is seen as it is and nothing in it answers. For the ones that have no `disabled` of their own (Toggle)
export const Rest = ({ children }) => (
  <View style={{ opacity: 0.45 }} accessibilityState={{ disabled: true }}>
    {children}
    <View onClick={() => {}} style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0 }} />
  </View>
);
