// Calculator — sample native app: buttons and keyboard (no eval: our own parser, model.js).
import { View, Text, useTheme, useKeyboard, t as tr, formatNumber, SkinRegion, useSkinned } from '@lordos/sdk';
import { useRef, useState } from 'react';
import { evaluate, addPercent, toggleSign, fitSize } from './model.js';

export function Icon({ size: s }) {
  const key = (x, y, c) => (
    <View key={`${x}:${y}`} style={{ position: 'absolute', left: s * x, top: s * y, width: s * 0.15, height: s * 0.15,
      borderRadius: s * 0.075, backgroundColor: c }} />
  );
  return (
    <View style={{ width: s, height: s, borderRadius: s * 0.225, background: 'linear-gradient(180deg, #3a3a40, #18181b)',
      boxShadow: `0 ${s * 0.04}px ${s * 0.12}px rgba(0,0,0,0.35)`, border: '1px solid rgba(255,255,255,0.12)' }}>
      <View style={{ position: 'absolute', left: s * 0.16, right: s * 0.16, top: s * 0.12, height: s * 0.15,
        borderRadius: s * 0.04, backgroundColor: '#9be7b0' }} />
      {[0.34, 0.53, 0.72].flatMap((y) => [key(0.16, y, '#71717a'), key(0.425, y, '#71717a'), key(0.69, y, '#ff9f0a')])}
    </View>
  );
}

// the keypad (GitHub #271: % and ±); "0" and "=" take two places each
const KEYS = [
  ['C', '±', '%', '÷'],
  ['(', ')', '⌫', '×'],
  ['7', '8', '9', '-'],
  ['4', '5', '6', '+'],
  ['1', '2', '3', '.'],
  ['0', '='],
];
const SPAN = { 0: 2, '=': 2 };
const FN = 'C()⌫±%';

export default function Calculator() {
  const t = useTheme();
  const [expr, setExpr] = useState('');
  const [result, setResult] = useState('0');
  // (GitHub #368) after "=" the big line shows the result and the small one what was worked out; while typing, the big
  // line shows what is typed (it was the small 13 px line, too small to read)
  const [done, setDone] = useState(false);
  const [last, setLast] = useState('');
  const displayRef = useRef(null);

  const press = (k) => {
    setDone(k === '=');
    if (k === 'C') { setExpr(''); setResult('0'); setLast(''); }
    else if (k === '⌫') setExpr((e) => e.slice(0, -1));
    else if (k === '%') setExpr((e) => addPercent(e).slice(0, 40));
    else if (k === '±') setExpr((e) => toggleSign(e).slice(0, 40));
    else if (k === '=') {
      setLast(expr);
      try { const v = String(evaluate(expr)); setResult(v); setExpr(v); } catch (e) { setResult(tr('calculator.error')); }
    } else setExpr((e) => (e + k).slice(0, 40));
  };

  useKeyboard((e) => {
    // F9 changes the sign, as in other desktop calculators
    const map = { '*': '×', '/': '÷', Enter: '=', Backspace: '⌫', Escape: 'C', ',': '.', F9: '±' };
    const k = map[e.key] || map[e.char] || e.char;
    if (KEYS.flat().includes(k)) press(k);
  });

  // the region's decimal separator (1,5 or 1.5); internally always '.'
  const dec = formatNumber(1.5, 1)[1];
  // on screen, the typographic minus (−) instead of the hyphen
  const show = (x) => x.replace(/\./g, dec).replace(/-/g, '−');
  const shown = /\d/.test(result) ? show(result) : result;
  const main = done ? shown : (show(expr) || '0');
  const above = done && last ? `${show(last)} =` : ' ';
  // the big line shrinks so it never gets clipped: the largest size at which it fits the display's width
  let room = 256;
  try { const l = displayRef.current ? lord.getLayout(displayRef.current.id) : null; if (l && l[2] > 0) room = l[2] - 12; } catch (e) { /* the first frame */ }
  const big = fitSize(main, room, (x, size) => lord.measureText(x, size, 400));
  // (0.8.9.6.2) app skins (docs/THEMES-GUIDE.md, "App skins → the shared shapes"): the display and the keypad may be a
  // theme's; press() takes only a key of this keypad, and the arithmetic stays the calculator's
  const skinned = useSkinned('calculator');
  const latest = useRef(press);
  latest.current = press;
  const kind = (k) => (k === '=' ? 'equals' : '÷×-+'.includes(k) ? 'operator' : FN.includes(k) ? 'function' : 'digit');
  const vm = skinned ? { app: 'calculator', expression: show(expr), result: shown,
    keys: KEYS.map((row) => row.map((k) => ({ id: k, label: k === '.' ? dec : k === '-' ? '−' : k, kind: kind(k), span: SPAN[k] || 1 }))),
    actions: { press: (k) => { if (KEYS.flat().includes(k)) latest.current(k); } } } : null;
  return (
    // the calculator is always left to right, also in Arabic or Hebrew
    <View style={{ flex: 1, padding: 16, gap: 8, direction: 'ltr', backgroundColor: t.mode === 'dark' ? '#1c1c1e' : '#f5f5f7' }}>
      <SkinRegion app="calculator" region="display" model={vm}>
      <View ref={displayRef} style={{ height: 92, justifyContent: 'flex-end', alignItems: 'flex-end', paddingHorizontal: 6, marginBottom: 4, overflow: 'hidden' }}>
        <Text style={{ fontSize: 15, color: t.textDim, whiteSpace: 'nowrap' }}>{above}</Text>
        <Text style={{ fontSize: big, fontWeight: 400, color: t.text, whiteSpace: 'nowrap' }}>{main}</Text>
      </View>
      </SkinRegion>
      <SkinRegion app="calculator" region="keypad" model={vm}>
      {KEYS.map((row, r) => (
        <View key={r} style={{ flexDirection: 'row', gap: 8, flex: 1 }}>
          {row.map((k) => <Key key={k} k={k} span={SPAN[k] || 1} label={k === '.' ? dec : k === '-' ? '−' : k} onPress={() => press(k)} />)}
        </View>
      ))}
      </SkinRegion>
    </View>
  );
}

// Key: digits, functions (C, ±, %, parentheses, delete) and operators in orange; = in the accent color
// (the primary action). Lightens on hover and dims while pressed.
function Key({ k, label, span = 1, onPress }) {
  const t = useTheme();
  const [hover, setHover] = useState(false);
  const [down, setDown] = useState(false);
  const dark = t.mode === 'dark';
  const op = '÷×-+'.includes(k), fn = FN.includes(k);
  const bg = k === '=' ? t.accent : op ? '#ff9f0a' : fn ? (dark ? '#4a4a50' : '#d4d4d9') : (dark ? '#333338' : '#ffffff');
  return (
    <View onMouseDown={() => setDown(true)} onMouseUp={() => setDown(false)} onClick={onPress}
      onMouseEnter={() => setHover(true)} onMouseLeave={() => { setHover(false); setDown(false); }}
      style={{ flex: span, borderRadius: 12, alignItems: 'center', justifyContent: 'center', backgroundColor: bg,
        opacity: down ? 0.7 : hover ? 0.88 : 1, boxShadow: dark ? 'none' : '0 1px 1px rgba(0,0,0,0.08)' }}>
      <Text style={{ fontSize: op || k === '=' ? 24 : 20, fontWeight: op || k === '=' ? 500 : 400,
        color: op || k === '=' ? '#fff' : t.text }}>{label}</Text>
    </View>
  );
}
