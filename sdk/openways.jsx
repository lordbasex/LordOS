// openways.jsx — "More Options": the usual way of opening something first, ready to be used, and a list with the others to pick one (docs/UNLOCK-METHODS.md 4.4). One for
// safes, Passwords and Backups, when they are opened and when a change asks who is there. It only chooses: the fields, and what is typed in them, stay each app's own.
//
//   const w = useOpenWays({ ways, last, made, key, names, many, confirm, onPick })
//       ways, last, made    openwaysmodel.js: what the item opens with; the word this computer remembers of it; the one it was made with
//       key                 useSecurityKey's answer, when the app has asked already: nothing is asked of a key for this
//       names               { password: 'Contraseña', … }: another name for a way, as the app calls it
//       many                it is said of several things (the backups)          confirm    a change asks who it is, nothing is being opened
//       onPick(kind)        another way was picked. What was typed for the one before is the app's to clear
//     w.way → the way whose fields are shown; w.open → the list is what is shown, and the fields and the main button aren't; w.ask → the question for the sheet's second line, then
//   <MoreOptions w={w} disabled />      the link under the fields. Nothing at all when there is one way only
//   <WayList w={w} />                   the list, in place of the fields
//   backToFields()                      for the sheet's Escape: true when a list was showing in the window in front, and it went back to the fields; else the sheet closes as always
import { useEffect, useRef, useState } from 'react';
import { View, Text, addListener } from '@lordos/runtime';
import { useAppWindow } from './components.jsx';
import { useTheme } from './theme.js';
import { spacing, typeScale } from './controls.jsx';
import { keyFocused, revealNode } from './focus.js';
import { choiceKey } from './focusmodel.js';
import { direction, t as tr } from './i18n.js';
import { kindsOf, staysFirst, wayRows } from './openwaysmodel.js';

const NAME = { password: 'passwords.method.password', key: 'passwords.method.fido', both: 'safes.how.name.both', keyfile: 'passwords.method.keyfile', passkey: 'passwords.method.passkey', recovery: 'passwords.method.recovery' };
const WARN = { dark: '#ffb340', light: '#a85600' };

const showing = [];                                            // the lists that are on the screen, the newest last
export function backToFields() {
  const l = showing.filter((x) => x.current.front).pop();
  l?.current.hide();
  return !!l;
}

export function useOpenWays({ ways, last, made, key, names, many, confirm, onPick } = {}) {
  const kinds = kindsOf(ways);
  const [picked, setPicked] = useState('');
  const [open, setOpen] = useState(false);
  const first = useRef('');
  first.current = staysFirst(ways, first.current, { last, made });
  const usual = first.current;
  const way = kinds.includes(picked) ? picked : usual;
  const on = open && kinds.length > 1;
  return {
    way, usual, open: on,
    rows: wayRows(ways, { last, made, key, first: usual }),
    ask: tr(confirm ? 'safes.how.confirm' : many ? 'safes.how.askMany' : 'safes.how.ask'),
    name: (kind) => names?.[kind] || (NAME[kind] ? tr(NAME[kind]) : ''),
    show: () => setOpen(true),
    hide: () => setOpen(false),
    pick: (kind) => {
      if (!kinds.includes(kind)) return;
      setOpen(false);
      if (kind === way) return;
      onPick?.(kind);
      setPicked(kind);
    },
  };
}

export function MoreOptions({ w, disabled }) {
  const t = useTheme();
  const [hover, setHover] = useState(false);
  if (w.rows.length < 2 || w.open) return null;
  return (
    <View focusable={!disabled} onClick={disabled ? undefined : w.show} onMouseEnter={() => setHover(true)} onMouseLeave={() => setHover(false)}
      accessibilityRole="button" accessibilityLabel={tr('safes.how.more')} accessibilityState={{ disabled: !!disabled, expanded: false }}
      style={{ alignSelf: 'flex-start', flexDirection: 'row', alignItems: 'center', gap: 6, paddingVertical: 4, paddingHorizontal: 2, borderRadius: 6, opacity: disabled ? 0.4 : hover ? 0.8 : 1 }}>
      <Text style={{ fontSize: typeScale.body, fontWeight: 500, color: t.accent, textAlign: 'start' }}>{tr('safes.how.more')}</Text>
      <Down color={t.accent} />
    </View>
  );
}

export function WayList({ w }) {
  const t = useTheme(), rows = w.rows;
  const [lit, setLit] = useState(() => Math.max(0, rows.findIndex((r) => r.kind === w.way)));
  const at = Math.min(lit, rows.length - 1);
  const [keys, setKeys] = useState(false);                    // the arrows are being used: where they are is drawn
  const win = useAppWindow(), live = useRef(null), lines = useRef([]);
  useEffect(() => { if (keys) revealNode(lines.current[at]); }, [at, keys]);      // in a small window the sheet scrolls to it
  const onKey = (e) => {
    if (e.key === 'Enter' || e.key === ' ') { w.pick(rows[at].kind); return true; }
    const i = choiceKey(e, { index: at, count: rows.length, rtl: direction() === 'rtl' });
    if (i == null) return false;
    setKeys(true); setLit(i);
    return true;
  };
  // the keys are the list's from the moment it shows, unless something else in the sheet has them
  // a sheet that no window has (the desktop's own prompt) is over everything: the keys are its own
  const mine = !win?.id || win.focused !== false;
  live.current = (e) => { if (mine && !keyFocused() && onKey(e)) e.preventDefault?.(); };
  const here = useRef({});
  here.current = { front: mine, hide: w.hide };
  useEffect(() => {
    showing.push(here);
    const off = addListener('keydown', (e) => live.current(e));
    return () => { off(); showing.splice(showing.indexOf(here), 1); };
  }, []);
  const sel = t.mode === 'dark' ? 'rgba(10,132,255,0.18)' : 'rgba(10,132,255,0.12)', line = t.mode === 'dark' ? 'rgba(255,255,255,0.09)' : 'rgba(0,0,0,0.08)';
  return (
    <View focusable onKeyDown={onKey} accessibilityRole="radiogroup" accessibilityLabel={w.ask}
      style={{ borderRadius: 10, overflow: 'hidden', backgroundColor: t.control }}>
      {rows.map((r, i) => {
        const on = r.kind === w.way, c = r.warn ? WARN[t.mode === 'dark' ? 'dark' : 'light'] : t.textDim, name = w.name(r.kind), says = tr(`safes.how.${r.line}`);
        return (
          <View key={r.kind} ref={(x) => { lines.current[i] = x; }} onClick={() => w.pick(r.kind)} onMouseEnter={() => { setKeys(false); setLit(i); }} accessibilityRole="radio" accessibilityLabel={`${name}. ${says}`} accessibilityState={{ checked: on }}
            style={{ flexDirection: 'row', alignItems: 'center', gap: spacing.m, minHeight: 52, paddingHorizontal: spacing.m, paddingVertical: 8, borderTopWidth: i ? 1 : 0, borderTopColor: line,
              backgroundColor: on ? sel : i === at ? t.hover : 'transparent' }}>
            {keys && i === at ? <View pointerEvents="none" style={{ position: 'absolute', left: 1, right: 1, top: 1, bottom: 1, borderRadius: 9, border: `2px solid ${t.accent}` }} /> : null}
            <View style={{ opacity: r.warn ? 0.6 : 1 }}><WayGlyph kind={r.kind} color={t.text} /></View>
            <View style={{ flex: 1, minWidth: 0, gap: 1 }}>
              <Text style={{ fontSize: typeScale.body, lineHeight: 1.35, fontWeight: 500, color: r.warn ? t.textDim : t.text, textAlign: 'start' }}>{name}</Text>
              <Text style={{ fontSize: typeScale.callout, lineHeight: 1.35, color: c, textAlign: 'start' }}>{says}</Text>
            </View>
            {on ? <Tick color={t.accent} /> : null}
          </View>
        );
      })}
    </View>
  );
}

// ---- drawn, one color: an isolated app has them too ----
const Down = ({ color }) => (
  <View style={{ width: 10, height: 10, alignItems: 'center', justifyContent: 'center', direction: 'ltr' }}>
    <View style={{ width: 6, height: 6, marginTop: -3, borderRightWidth: 1.6, borderBottomWidth: 1.6, borderColor: color, transform: 'rotate(45deg)' }} />
  </View>
);
const Tick = ({ color }) => (
  <View style={{ width: 16, height: 16, alignItems: 'center', justifyContent: 'center', direction: 'ltr' }}>
    <View style={{ width: 6, height: 11, marginTop: -3, borderRightWidth: 2, borderBottomWidth: 2, borderColor: color, transform: 'rotate(45deg)' }} />
  </View>
);
const Fob = ({ s, c }) => (
  <View style={{ alignItems: 'center', direction: 'ltr' }}>
    <View style={{ width: s * 0.24, height: s * 0.24, border: `1.5px solid ${c}`, borderBottomWidth: 0 }} />
    <View style={{ width: s * 0.5, height: s * 0.62, borderRadius: s * 0.13, border: `1.5px solid ${c}`, alignItems: 'center', justifyContent: 'center' }}>
      <View style={{ width: s * 0.2, height: s * 0.2, borderRadius: s * 0.1, border: `1.5px solid ${c}` }} />
    </View>
  </View>
);
const Dots = ({ w, h, c }) => (
  <View style={{ width: w, height: h, borderRadius: h * 0.32, border: `1.5px solid ${c}`, flexDirection: 'row', alignItems: 'center', justifyContent: 'center', gap: Math.max(1, w * 0.09), direction: 'ltr' }}>
    {[0, 1, 2].map((i) => <View key={i} style={{ width: 2, height: 2, borderRadius: 1, backgroundColor: c }} />)}
  </View>
);
const Page = ({ s, c }) => (
  <View style={{ width: s * 0.6, height: s * 0.78, borderRadius: s * 0.1, border: `1.5px solid ${c}`, alignItems: 'center', justifyContent: 'center' }}>
    <View style={{ width: s * 0.2, height: s * 0.2, borderRadius: s * 0.1, border: `1.5px solid ${c}` }} />
    <View style={{ width: 1.5, height: s * 0.18, backgroundColor: c }} />
  </View>
);
export function WayGlyph({ kind, color, size = 22 }) {
  const s = size, small = s * 0.72;
  const two = (a, b) => <View style={{ flexDirection: 'row', alignItems: 'center', gap: 1.5, direction: 'ltr' }}>{a}{b}</View>;
  return (
    <View style={{ width: s + 4, height: s, alignItems: 'center', justifyContent: 'center' }}>
      {kind === 'password' ? <Dots w={s * 0.95} h={s * 0.52} c={color} />
        : kind === 'key' ? <Fob s={s} c={color} />
          : kind === 'both' ? two(<Dots w={s * 0.64} h={s * 0.46} c={color} />, <Fob s={small} c={color} />)
            : kind === 'keyfile' ? <Page s={s} c={color} />
              : kind === 'passkey' ? two(<Dots w={s * 0.64} h={s * 0.46} c={color} />, <Page s={small} c={color} />)
                : (
                  <View style={{ width: s * 0.74, height: s * 0.84, border: `1.5px solid ${color}`, borderTopLeftRadius: s * 0.12, borderTopRightRadius: s * 0.12, borderBottomLeftRadius: s * 0.37, borderBottomRightRadius: s * 0.37,
                    alignItems: 'center', justifyContent: 'center', direction: 'ltr' }}>
                    <View style={{ width: s * 0.17, height: s * 0.32, marginTop: -s * 0.1, borderRightWidth: 1.5, borderBottomWidth: 1.5, borderColor: color, transform: 'rotate(45deg)' }} />
                  </View>
                )}
    </View>
  );
}
