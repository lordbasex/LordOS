// colorgrid.jsx — (0.8.10.3, GitHub #481) <ColorGridPicker>: a colour of one's own, picked from a grid of swatches (12
// hues in five tones and a row of greys, sdk/stylecolorsmodel.js pickerColors) or typed as a hex code, with a preview of
// it. Nothing is written while the person looks: a click on a swatch, Enter on one (the arrow keys move over the grid)
// or Enter in the field (or its button) calls onPick once with '#rrggbb'. Drawn left to right in every language (it is a palette, not
// text). Settings → Appearance → Accent color → "+" uses it.
//
//   <ColorGridPicker value="#3a7bd5" onPick={(hex) => …} label={t('…')} hexLabel={t('…')} useLabel={t('…')} />
import { useState } from 'react';
import { View, Text } from '@lordos/runtime';
import { TextInput, Button } from './components.jsx';
import { useTheme } from './theme.js';
import { pickerColors, pickerMove, PICKER_COLUMNS, parseHex, inkOn, validHex } from './stylecolorsmodel.js';

const COLORS = pickerColors();
const SW = 20, GAP = 4;

export function ColorGridPicker({ value, onPick, label, hexLabel, useLabel }) {
  const t = useTheme();
  const cur = validHex(value) ? value.toLowerCase() : null;
  const [lit, setLit] = useState(-1);
  const [text, setText] = useState(cur || '');
  const typed = parseHex(text);
  const pick = (hex) => { const c = parseHex(hex); if (c) { setText(c); if (onPick) onPick(c); } };
  const keys = (ev) => {
    if ((ev.key === 'Enter' || ev.key === ' ') && lit >= 0) { pick(COLORS[lit]); return true; }
    const next = pickerMove(lit, ev.key, COLORS.length, PICKER_COLUMNS);
    if (next === lit) return ['ArrowLeft', 'ArrowRight', 'ArrowUp', 'ArrowDown'].includes(ev.key);
    setLit(next);
    return true;
  };
  const rows = [];
  for (let r = 0; r * PICKER_COLUMNS < COLORS.length; r++) rows.push(COLORS.slice(r * PICKER_COLUMNS, (r + 1) * PICKER_COLUMNS));
  return (
    <View style={{ gap: 10, direction: 'ltr' }}>
      <View focusable onKeyDown={keys} onBlur={() => setLit(-1)} accessibilityRole="radiogroup" accessibilityLabel={label}
        style={{ gap: GAP, alignSelf: 'flex-start', padding: 4, borderRadius: 8 }}>
        {rows.map((row, r) => (
          <View key={r} style={{ flexDirection: 'row', gap: GAP }}>
            {row.map((c, i) => {
              const at = r * PICKER_COLUMNS + i, on = cur === c;
              return (
                <View key={c + at} onClick={() => { setLit(at); pick(c); }} accessibilityRole="radio" accessibilityLabel={c} accessibilityState={{ checked: on }}
                  style={{ width: SW, height: SW, borderRadius: 5, backgroundColor: c, alignItems: 'center', justifyContent: 'center',
                    border: lit === at ? `2px solid ${t.text}` : `1px solid ${t.separator}` }}>
                  {on ? <View style={{ width: 6, height: 6, borderRadius: 3, backgroundColor: inkOn(c) }} /> : null}
                </View>
              );
            })}
          </View>
        ))}
      </View>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
        <View style={{ width: 28, height: 22, borderRadius: 6, backgroundColor: typed || cur || 'transparent', border: `1px solid ${t.separator}` }} />
        <Text style={{ fontSize: 12, color: t.textDim }}>{hexLabel}</Text>
        <TextInput value={text} onChange={setText} onSubmit={(v) => pick(v)} placeholder="#3a7bd5" spellCheck={false} writing={false}
          accessibilityLabel={hexLabel} style={{ width: 96 }} />
        {useLabel ? <Button small final={false} label={useLabel} disabled={!typed || typed === cur} onClick={() => pick(text)} /> : null}
      </View>
    </View>
  );
}
