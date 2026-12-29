// kit.jsx — Machines' own controls in the look of a native virtualization app on a Mac desktop (2026-11-20, the
// maintainer: sheets over the window instead of pages in it, glyphs beside the sections, pill buttons, grouped cards;
// the look of hypervisaur's screenshots, BSD-2-Clause, github.com/Zesty0wl/hypervisaur, reimplemented here: nothing of
// its code or images is used). The glyphs are LordOS's own (assets/machines/symbols).
// The pieces that other windows have too are the SDK's (sdk/settingskit.jsx), here with Machines' glyphs.
import { View, settingsKit } from '@lordos/sdk';
import { useState } from 'react';
import { usePal } from './ui.jsx';

export const { Sym, Sheet, SheetHeader, Round, Pill, SideRow, PaneHeader } = settingsKit('machines/symbols');

// a titled group of rows on a rounded card
export { SettingsCard as Section } from '@lordos/sdk';

// a group of toolbar buttons on one rounded pill (the machine window's toolbar)
export function ToolPill({ children }) {
  const p = usePal();
  return (
    <View style={{ flexDirection: 'row', alignItems: 'center', gap: 2, padding: 3, borderRadius: 20,
      backgroundColor: p.dark ? 'rgba(255,255,255,0.08)' : 'rgba(0,0,0,0.05)', border: `1px solid ${p.dark ? 'rgba(255,255,255,0.08)' : 'rgba(0,0,0,0.06)'}` }}>{children}</View>
  );
}
export function ToolGlyph({ icon, title, onClick, on, disabled, badge }) {
  const p = usePal();
  const [hover, setHover] = useState(false);
  return (
    <View title={title} onClick={disabled ? undefined : onClick} onMouseEnter={() => setHover(true)} onMouseLeave={() => setHover(false)}
      style={{ width: 36, height: 30, borderRadius: 15, alignItems: 'center', justifyContent: 'center', opacity: disabled ? 0.4 : 1,
        backgroundColor: on ? p.accent : hover ? (p.dark ? 'rgba(255,255,255,0.12)' : 'rgba(0,0,0,0.08)') : 'transparent' }}>
      <Sym name={icon} size={18} color={on ? '#ffffff' : p.text} />
      {badge ? <View style={{ position: 'absolute', right: 6, bottom: 4, width: 8, height: 8, borderRadius: 4, backgroundColor: badge,
        border: `1.5px solid ${p.dark ? '#1f1f2b' : '#fff'}` }} /> : null}
    </View>
  );
}
