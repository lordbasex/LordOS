// recoverykey.jsx — replacing a recovery key, the same wherever there is one (safes today; made for Passwords' and Backups' too): why another one is
// wanted, the new one shown with one of its groups to type back, and when the one there is was made and tried. They draw: every text is an argument,
// and none of them asks lord-server for anything, prints or writes a file. The rules of the groups: safemodel.js (pure).
import { useState } from 'react';
import { View, Text } from '@lordos/runtime';
import { Button, TextInput } from './components.jsx';
import { spacing, typeScale } from './controls.jsx';
import { SettingsCard, useWindowPalette } from './settingswindow.jsx';
import { useTheme } from './theme.js';
import { recoveryGroups, askedGroup, groupMatches } from './safemodel.js';

// One of several, in a card of a settings window. was: a word at the end, when it is how it is now and another one is chosen
export function SettingsChoice({ on, title, sub, was, last, disabled, onClick }) {
  const p = useWindowPalette();
  return (
    <View onClick={disabled ? undefined : onClick} accessibilityRole="radio" accessibilityLabel={title} accessibilityState={{ checked: !!on, disabled: !!disabled }}
      style={{ flexDirection: 'row', alignItems: 'center', gap: 12, paddingHorizontal: 16, paddingVertical: 10, borderBottomWidth: last ? 0 : 1, borderColor: p.line, opacity: disabled && !on ? 0.55 : 1 }}>
      <View style={{ width: 18, height: 18, borderRadius: 9, alignItems: 'center', justifyContent: 'center', backgroundColor: on ? p.accent : 'transparent', border: `1.5px solid ${on ? p.accent : p.dim}` }}>
        {on ? <View style={{ width: 7, height: 7, borderRadius: 4, backgroundColor: '#fff' }} /> : null}
      </View>
      <View style={{ flex: 1, minWidth: 0 }}>
        <Text style={{ fontSize: 14, lineHeight: 1.4, fontWeight: on ? 600 : 400, color: p.text, textAlign: 'start' }}>{title}</Text>
        {sub ? <Text style={{ fontSize: 12, lineHeight: 1.4, color: p.dim, textAlign: 'start' }}>{sub}</Text> : null}
      </View>
      {was ? <Text style={{ fontSize: 12, color: p.dim }}>{was}</Text> : null}
    </View>
  );
}

// Why another one? value: 'lost' or 'seen' (somebody may have it: what is copied already still opens with the old one). texts: { title, lost, lostWhat, seen, seenWhat }
export const RECOVERY_REASONS = Object.freeze(['lost', 'seen']);
export function RecoveryReason({ value, onChange, texts }) {
  return (
    <SettingsCard title={texts.title}>
      {RECOVERY_REASONS.map((k, i) => <SettingsChoice key={k} on={value === k} title={texts[k]} sub={texts[`${k}What`]} last={i === RECOVERY_REASONS.length - 1} onClick={() => onChange(k)} />)}
    </SettingsCard>
  );
}

// When the one there is was made and when it was last tried, one under the other. rows: [[what, when], …]; one without `when` isn't drawn
export function RecoveryDates({ rows }) {
  const p = useWindowPalette();
  return (
    <View style={{ gap: 2 }}>
      {rows.filter((r) => r[1]).map(([what, when]) => (
        <View key={what} style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 6 }}>
          <Text style={{ fontSize: 12, lineHeight: 1.4, color: p.dim, textAlign: 'start' }}>{what}</Text>
          <Text style={{ fontSize: 12, lineHeight: 1.4, fontWeight: 600, color: p.text, textAlign: 'start' }}>{when}</Text>
        </View>
      ))}
    </View>
  );
}

// The new key: its groups, numbered; Print and Save; and one group to type back, which is what onOk(true) says. Out of every capture, as a password is, and read left
// to right in every language. A key of any number of groups. texts: { print, save, type(n), wrong }; onPrint and onSave: null, that button isn't there.
// note: what is said over the field; said: how Save went. low: a small window: the key, its buttons and the field first and close together, so that they are seen at once,
// and what is said after them (the sheet says that there is more: morebelow.jsx)
export function RecoveryKeyView({ code, texts, note, said, low, onPrint, onSave, onOk, onEnter }) {
  const t = useTheme();
  const groups = recoveryGroups(code), half = Math.ceil(groups.length / 2);
  const [asked] = useState(() => askedGroup(code));
  const [typed, setTyped] = useState('');
  const ok = groupMatches(code, asked, typed), size = groups[asked]?.length || 5;
  const set = (v) => { const s = v.slice(0, 12); setTyped(s); onOk?.(groupMatches(code, asked, s)); };
  const told = <>
    {said ? <Text style={{ fontSize: typeScale.callout, lineHeight: 1.4, color: t.textDim, textAlign: 'center' }}>{said}</Text> : null}
    {note || null}
  </>;
  return <>
    <View protected style={{ paddingVertical: low ? 7 : 14, borderRadius: 10, gap: low ? 3 : 6, border: `1px solid ${t.separator}`, backgroundColor: t.control, alignItems: 'center', direction: 'ltr' }}>
      {[groups.slice(0, half), groups.slice(half)].map((l, i) => (
        <View key={i} style={{ flexDirection: 'row', gap: 14 }}>
          {l.map((g, j) => (
            <View key={j} style={{ alignItems: 'center', gap: 1 }}>
              <Text style={{ fontSize: 9, fontWeight: 600, color: t.textDim }}>{String(i * half + j + 1)}</Text>
              <Text style={{ fontSize: 17, fontWeight: 600, color: t.text, fontFamily: 'monospace' }}>{g}</Text>
            </View>
          ))}
        </View>
      ))}
    </View>
    <View style={{ flexDirection: 'row', flexWrap: 'wrap', justifyContent: 'center', gap: spacing.s }}>
      {onPrint ? <Button label={texts.print} onClick={onPrint} /> : null}
      {onSave ? <Button label={texts.save} onClick={onSave} /> : null}
    </View>
    {low ? null : told}
    <View style={low ? { flexDirection: 'row', flexWrap: 'wrap', alignItems: 'center', gap: spacing.s } : { gap: 6 }}>
      <Text style={{ fontSize: typeScale.body, color: t.text, textAlign: 'start' }}>{texts.type(asked + 1)}</Text>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: spacing.s }}>
        <View protected style={{ width: 130 }}><TextInput secret spellCheck={false} writing={false} value={typed} onChange={set} placeholder={'X'.repeat(size)} onSubmit={() => { if (ok) onEnter?.(); }} accessibilityLabel={texts.type(asked + 1)} style={{ direction: 'ltr' }} /></View>
        {typed.trim().length >= size ? <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: ok ? '#30a14e' : '#ff453a' }}>{ok ? '✓' : texts.wrong}</Text> : null}
      </View>
    </View>
    {low ? told : null}
  </>;
}
