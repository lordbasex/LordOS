// settingskit.jsx — the look of a machine's settings (Machines' kit, 2026-11-20), for any window of LordOS's that has it: Machines, and a
// safe's settings (docs/SAFE-SETTINGS.md). Glyphs beside the sections, pill buttons, sheets over the window. The cards, rows
// and small buttons are settingswindow.jsx's.
//
//   const { Sym, SideRow, PaneHeader, Pill, Round, Sheet, SheetHeader } = settingsKit('machines/symbols');
//
// folder: where its glyphs are in assets/, each <name>-symbolic.svg, one color, drawn in the theme's.
import { View, Text, Image, addListener } from '@lordos/runtime';
import { useEffect, useRef, useState } from 'react';
import { useWindowPalette } from './settingswindow.jsx';

// a color as rrggbb for a tinted glyph ('#rgb', '#rrggbb[aa]', 'rgb(…)'); white when it isn't one
export function glyphHex(c) {
  const s = String(c || '').trim().toLowerCase();
  let m = /^#([0-9a-f]{3})$/.exec(s);
  if (m) return m[1].split('').map((d) => d + d).join('');
  m = /^#([0-9a-f]{6})/.exec(s);
  if (m) return m[1];
  m = /^rgba?\(\s*(\d+(?:\.\d+)?)\s*,\s*(\d+(?:\.\d+)?)\s*,\s*(\d+(?:\.\d+)?)/.exec(s);
  if (m) return m.slice(1, 4).map((v) => Math.max(0, Math.min(255, Math.round(+v))).toString(16).padStart(2, '0')).join('');
  return 'ffffff';
}

export function settingsKit(folder) {
  // a glyph of the folder, tinted (the theme's accent unless told)
  function Sym({ name, size = 20, color }) {
    const p = useWindowPalette();
    const hex = glyphHex(color || p.accent);
    const px = Math.max(16, Math.min(256, Math.ceil(size * 2)));
    return <Image src={`svg:${px}:${hex}:asset:${folder}/${name}-symbolic.svg`} style={{ width: size, height: size }} />;
  }

  // A sheet: the window behind stays, dimmed, and the sheet comes to the front, as an alert does. Escape and a press on
  // the dimmed part close it (unless `modal`).
  function Sheet({ width = 880, height = 640, onClose, modal, children }) {
    const p = useWindowPalette();
    const close = useRef(onClose);
    close.current = onClose;
    useEffect(() => addListener('keydown', (e) => { if (e.key === 'Escape' && !modal) close.current?.(); }), [modal]);
    return (
      // (the host prop modal: Tab stays in the sheet, sdk/focus.js; the `modal` argument only says whether it may be dismissed)
      <View modal onClick={modal ? undefined : () => close.current?.()} style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0,
        backgroundColor: p.dark ? 'rgba(0,0,0,0.5)' : 'rgba(30,30,40,0.28)', alignItems: 'center', justifyContent: 'center', padding: 24 }}>
        <View onClick={(e) => e.stopPropagation()} style={{ width, height, maxWidth: '100%', maxHeight: '100%', borderRadius: 16, overflow: 'hidden',
          backgroundColor: p.dark ? '#1f1f2b' : '#f6f6f8', border: `1px solid ${p.dark ? 'rgba(255,255,255,0.12)' : 'rgba(0,0,0,0.12)'}`,
          boxShadow: '0 24px 64px rgba(0,0,0,0.55)' }}>
          {children}
        </View>
      </View>
    );
  }

  // a sheet's title bar: an optional back button, a title and a subtitle
  function SheetHeader({ title, subtitle, onBack, right }) {
    const p = useWindowPalette();
    return (
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 12, paddingHorizontal: 18, height: 60,
        backgroundColor: p.dark ? 'rgba(255,255,255,0.04)' : 'rgba(0,0,0,0.03)', borderBottomWidth: 1, borderColor: p.line }}>
        {onBack ? <Round onClick={onBack}><Sym name="chevron-back" size={18} color={p.text} /></Round> : null}
        <View style={{ flex: 1, minWidth: 0 }}>
          <Text style={{ fontSize: 14, fontWeight: 700, color: p.text, textAlign: 'start' }}>{title}</Text>
          {subtitle ? <Text style={{ fontSize: 12, color: p.dim, textAlign: 'start', whiteSpace: 'nowrap', overflow: 'hidden' }}>{subtitle}</Text> : null}
        </View>
        {right || null}
      </View>
    );
  }

  // a round button (back, refresh)
  function Round({ onClick, children, size = 32, title, final }) {
    const p = useWindowPalette();
    const [hover, setHover] = useState(false);
    return (
      <View title={title} onClick={onClick} handsFinal={final || undefined} onMouseEnter={() => setHover(true)} onMouseLeave={() => setHover(false)}
        style={{ width: size, height: size, borderRadius: size / 2, alignItems: 'center', justifyContent: 'center',
          backgroundColor: hover ? (p.dark ? 'rgba(255,255,255,0.16)' : 'rgba(0,0,0,0.1)') : (p.dark ? 'rgba(255,255,255,0.08)' : 'rgba(0,0,0,0.05)') }}>
        {children}
      </View>
    );
  }

  // a pill button: Cancel, Done, Continue; final: a delete-type action the person presses (Hands, docs/HANDS.md)
  function Pill({ label, onClick, primary, disabled, danger, icon, final }) {
    const p = useWindowPalette();
    const [hover, setHover] = useState(false);
    const bg = primary ? (danger ? '#e5483f' : p.accent) : p.dark ? 'rgba(255,255,255,0.1)' : 'rgba(0,0,0,0.06)';
    return (
      <View onClick={disabled ? undefined : onClick} handsFinal={final || undefined} onMouseEnter={() => setHover(true)} onMouseLeave={() => setHover(false)}
        style={{ height: 36, paddingHorizontal: 20, borderRadius: 18, flexDirection: 'row', gap: 8, alignItems: 'center', justifyContent: 'center',
          backgroundColor: bg, opacity: disabled ? 0.45 : hover ? 0.88 : 1, border: primary ? 'none' : `1px solid ${p.dark ? 'rgba(255,255,255,0.08)' : 'rgba(0,0,0,0.08)'}` }}>
        {icon ? <Sym name={icon} size={16} color={primary ? '#ffffff' : danger ? '#ff453a' : p.text} /> : null}
        <Text style={{ fontSize: 13, fontWeight: 600, color: primary ? '#fff' : danger ? '#ff453a' : p.text, whiteSpace: 'nowrap' }}>{label}</Text>
      </View>
    );
  }

  // a sidebar row: glyph, title and a one-line summary; the selected one filled with the accent
  // dot: a change in this section not saved yet (Configure's sidebar)
  function SideRow({ icon, title, detail, selected, onClick, dot }) {
    const p = useWindowPalette();
    const [hover, setHover] = useState(false);
    return (
      <View onClick={onClick} onMouseEnter={() => setHover(true)} onMouseLeave={() => setHover(false)}
        style={{ flexDirection: 'row', alignItems: 'center', gap: 10, paddingHorizontal: 10, paddingVertical: 7, borderRadius: 10,
          backgroundColor: selected ? p.accent : hover ? (p.dark ? 'rgba(255,255,255,0.06)' : 'rgba(0,0,0,0.04)') : 'transparent' }}>
        <Sym name={icon} size={22} color={selected ? '#ffffff' : p.accent} />
        <View style={{ flex: 1, minWidth: 0 }}>
          <Text style={{ fontSize: 13, fontWeight: 600, color: selected ? '#fff' : p.text, textAlign: 'start' }}>{title}</Text>
          {detail ? <Text style={{ fontSize: 11, color: selected ? 'rgba(255,255,255,0.82)' : p.dim, textAlign: 'start', whiteSpace: 'nowrap', overflow: 'hidden' }}>{detail}</Text> : null}
        </View>
        {dot ? <View title={dot} style={{ width: 8, height: 8, borderRadius: 4, backgroundColor: selected ? '#ffffff' : p.accent }} /> : null}
      </View>
    );
  }

  // a pane's header: its glyph, title and summary
  function PaneHeader({ icon, title, detail }) {
    const p = useWindowPalette();
    return (
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 12 }}>
        <Sym name={icon} size={28} color={p.text} />
        <View style={{ flex: 1, minWidth: 0 }}>
          <Text style={{ fontSize: 20, fontWeight: 700, color: p.text, textAlign: 'start' }}>{title}</Text>
          {detail ? <Text style={{ fontSize: 13, color: p.dim, textAlign: 'start' }}>{detail}</Text> : null}
        </View>
      </View>
    );
  }

  return { Sym, Sheet, SheetHeader, Round, Pill, SideRow, PaneHeader };
}
