// settingswindow.jsx — an app's settings in a window of its own (Machines Settings' look, approved 2026-11-22; since
// 0.8.10.5 the Voice Recorder's too): the sections at the start, each with a dim line saying what it holds, and the chosen
// one at the end: a large heading, then rounded cards of rows. In a narrow window the sections go in a row above.
//
//   <SettingsWindow sections={[{ id, title, hint }]} value onChange>  the window; its children are the section's page
//   <SettingsHead title text>        the page's heading (children: a button at its end)
//   <SettingsCard title>             a card of rows
//   <SettingsRow label value note last>  a row: label at the start, value at the end; under them its control and a note
//   <PillButton label onClick>       a button in the same look
//   useWindowPalette()               its colors, from the theme
import { View, Text } from '@lordos/runtime';
import { useState } from 'react';
import { ScrollView } from './components.jsx';
import { useTheme } from './theme.js';
import { useNarrow } from './narrow.jsx';

export function useWindowPalette() {
  const t = useTheme();
  const dark = t.mode === 'dark';
  return {
    t, dark,
    bg: dark ? '#1f1f23' : t.windowBg,
    card: dark ? '#2b2b31' : '#ffffff',
    raised: dark ? '#26262b' : 'rgba(0,0,0,0.035)',
    track: dark ? '#44444c' : 'rgba(0,0,0,0.12)',
    line: dark ? '#3b3b43' : t.separator,
    btn: dark ? '#3b3b43' : 'rgba(0,0,0,0.07)',
    hover: dark ? 'rgba(255,255,255,0.12)' : 'rgba(0,0,0,0.08)',
    text: t.text, dim: t.textDim,
    // the accent the person chose (Settings → Appearance): selections, buttons and glyphs follow it
    accent: t.accent || '#0a84ff',
  };
}

// A button: filled (accent), plain (gray) or a text link; a pill
// final: a delete-type action the person presses (Hands, docs/HANDS.md)
export function PillButton({ label, onClick, primary, disabled, big, link, danger, style, final }) {
  const p = useWindowPalette();
  const [hover, setHover] = useState(false);
  const bg = link ? 'transparent' : primary ? (danger ? '#e5483f' : p.accent) : p.dark ? 'rgba(255,255,255,0.1)' : 'rgba(0,0,0,0.06)';
  const h = big ? 44 : 32;
  return (
    <View onClick={disabled ? undefined : onClick} handsFinal={final || undefined} onMouseEnter={() => setHover(true)} onMouseLeave={() => setHover(false)}
      style={{ height: h, paddingHorizontal: big ? 22 : 16, borderRadius: h / 2, alignItems: 'center', justifyContent: 'center',
        backgroundColor: bg, opacity: disabled ? 0.45 : hover && !link ? 0.86 : 1,
        border: link || primary ? 'none' : `1px solid ${p.dark ? 'rgba(255,255,255,0.08)' : 'rgba(0,0,0,0.08)'}`, ...style }}>
      <Text style={{ fontSize: big ? 14 : 13, fontWeight: primary || big ? 700 : 600, whiteSpace: 'nowrap',
        color: link ? p.accent : primary ? '#fff' : danger ? '#ff453a' : p.text }}>{label}</Text>
    </View>
  );
}

// a titled group of rows on a rounded card
export function SettingsCard({ title, children, style }) {
  const p = useWindowPalette();
  return (
    <View style={{ gap: 8, ...style }}>
      {title ? <Text style={{ fontSize: 13, fontWeight: 700, color: p.text, textAlign: 'start' }}>{title}</Text> : null}
      <View style={{ borderRadius: 14, backgroundColor: p.dark ? 'rgba(255,255,255,0.05)' : '#ffffff',
        border: `1px solid ${p.dark ? 'rgba(255,255,255,0.08)' : 'rgba(0,0,0,0.08)'}` }}>{children}</View>
    </View>
  );
}

// a row of a card: label at the start, value at the end, an optional note and control under them
export function SettingsRow({ label, value, children, note, last }) {
  const p = useWindowPalette();
  return (
    <View style={{ paddingHorizontal: 16, paddingVertical: 12, gap: 8, borderBottomWidth: last ? 0 : 1, borderColor: p.line }}>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10 }}>
        <Text style={{ flex: 1, fontSize: 14, color: p.text, textAlign: 'start' }}>{label}</Text>
        {value != null ? <Text style={{ fontSize: 14, fontWeight: 600, color: p.text, textAlign: 'end' }}>{value}</Text> : null}
      </View>
      {children}
      {note ? <Text style={{ fontSize: 12, lineHeight: 1.4, color: p.dim, textAlign: 'start' }}>{note}</Text> : null}
    </View>
  );
}

// a page's heading: its title, a dim line, and a button at the end
export function SettingsHead({ title, text, children }) {
  const p = useWindowPalette();
  return (
    <View style={{ flexDirection: 'row', alignItems: 'flex-end', gap: 12 }}>
      <View style={{ flex: 1, minWidth: 0 }}>
        <Text style={{ fontSize: 22, fontWeight: 700, color: p.text, textAlign: 'start' }}>{title}</Text>
        {text ? <Text style={{ marginTop: 6, fontSize: 13, lineHeight: 1.4, color: p.dim, textAlign: 'start' }}>{text}</Text> : null}
      </View>
      {children}
    </View>
  );
}

export function SettingsWindow({ sections, value, onChange, children }) {
  const p = useWindowPalette();
  const narrow = useNarrow(760);
  return (
    <View style={{ flex: 1, flexDirection: narrow ? 'column' : 'row', backgroundColor: p.bg }}>
      <View style={{ width: narrow ? undefined : 250, flexDirection: narrow ? 'row' : 'column', flexWrap: narrow ? 'wrap' : 'nowrap', paddingHorizontal: 10, paddingVertical: narrow ? 8 : 16, gap: 2,
        backgroundColor: p.dark ? 'rgba(0,0,0,0.12)' : 'rgba(0,0,0,0.025)', borderEndWidth: narrow ? 0 : 1, borderBottomWidth: narrow ? 1 : 0, borderColor: p.line }}>
        {sections.map(({ id: k, title, hint }) => (
          <View key={k} onClick={() => onChange(k)} style={{ paddingHorizontal: 12, paddingVertical: narrow ? 6 : 10, borderRadius: 10, backgroundColor: value === k ? p.accent : 'transparent' }}>
            <Text style={{ fontSize: 14, fontWeight: 600, color: value === k ? '#fff' : p.text, textAlign: 'start' }}>{title}</Text>
            {narrow ? null : <Text style={{ fontSize: 12, color: value === k ? 'rgba(255,255,255,0.85)' : p.dim, textAlign: 'start', whiteSpace: 'nowrap', overflow: 'hidden' }}>{hint}</Text>}
          </View>
        ))}
      </View>
      <ScrollView style={{ flex: 1, minWidth: 0 }} contentStyle={{ paddingHorizontal: narrow ? 16 : 32, paddingVertical: 24, gap: 18 }} resetKey={value}>{children}</ScrollView>
    </View>
  );
}
