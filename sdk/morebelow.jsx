// morebelow.jsx — a sheet whose body doesn't fit in a small window says that there is more under what is seen: the scroll bar may be hidden, and what is missing may be
// the field that its button waits for. The sign goes beside the sheet's buttons, where it covers nothing, and goes down when it's pressed.
//
//   const m = useMoreBelow();     <ScrollView {...m.scroll}>…</ScrollView>     <MoreBelow m={m} label={t('safes.more')} small />
//   small: only the arrow (the label is still its name)
import { useEffect, useRef, useState } from 'react';
import { View, Text } from '@lordos/runtime';
import { useTheme } from './theme.js';
import { typeScale } from './controls.jsx';

const BIT = 12;                                             // px: less than this is the body's own margin

export function useMoreBelow() {
  const roll = useRef(null);
  const [more, setMore] = useState(false);
  const look = () => {
    const v = roll.current;
    if (!v?.outer?.current || !v.inner?.current) return;
    setMore(lord.getLayout(v.inner.current.id)[3] - lord.getLayout(v.outer.current.id)[3] - v.offset() > BIT);
  };
  // (more than once: the first look can come before what is new was laid out, and nothing else would make it look again)
  useEffect(() => { const ids = [16, 60, 200, 600].map((ms) => setTimeout(look, ms)); return () => ids.forEach(clearTimeout); });
  const down = () => { const v = roll.current; if (v?.outer?.current) v.scrollTo(v.offset() + lord.getLayout(v.outer.current.id)[3] * 0.8); };
  return { more, down, look, scroll: { scrollRef: roll, onScroll: look } };
}

export function MoreBelow({ m, label, small }) {
  const t = useTheme();
  if (!m.more) return null;
  return (
    <View onClick={m.down} title={label} accessibilityRole="button" accessibilityLabel={label}
      style={{ height: 26, flexShrink: 0, alignSelf: 'center', paddingHorizontal: small ? 9 : 12, borderRadius: 13, justifyContent: 'center', backgroundColor: t.mode === 'dark' ? '#4b4b55' : '#ffffff', border: `1px solid ${t.separator}`, cursor: 'pointer' }}>
      <Text style={{ fontSize: typeScale.callout, fontWeight: 600, color: t.text, whiteSpace: 'nowrap' }}>{small ? '↓' : `↓ ${label}`}</Text>
    </View>
  );
}
