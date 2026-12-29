// securitykey.jsx — the security key in a sheet: plug it in, its PIN only when it is needed, and what a key without one means (docs/SAFE-SETTINGS.md 9.1). Safes use it
// today, and it is made for Passwords' too: it knows nothing of either. Every text is an argument, and so is how the key is asked about.
//
//   const key = useSecurityKey({ on, ask, watch, hold, error })    what is plugged in. It is asked when the sheet opens and when a key comes or goes, never by the clock:
//       ask() → promise of the native's answer, or null when there is no such call; watch(fn) → stop: fn() at each key that comes or goes; hold: something else is using the key; error: how the last
//       thing done with it ended ('pin-locked': it's locked from then on, without asking it again)
//   const e = useKeyEntry({ key, use, wants, must, other })  what this part of the sheet needs of it (securitykeymodel.js keyNeeds)
//       e.ready; e.take() → the PIN's handle or 0; e.clear()
//   <SecurityKey e={e} texts={…} Field setPin={(fields, step) => promise} onSubmit onCancel />    setPin: null, no PIN can be given to a key from here
import { useEffect, useRef, useState } from 'react';
import { View, Text } from '@lordos/runtime';
import { Button, Spinner } from './components.jsx';
import { spacing, typeScale } from './controls.jsx';
import { usePassword, samePasswords } from './passwordfield.jsx';
import { useTheme } from './theme.js';
import { t as tr } from './i18n.js';
import { keyAt, keyNeeds, pinKept } from './securitykeymodel.js';

//
// While a way is made with a key, and after it (one text and one picture for safes, Passwords and Backups):
//   <KeyTouch again stay />    touch it. again: the touch asked without its PIN; stay: more than one may be asked for, so it isn't to be taken out yet
//   <KeyPinKept kept />        what was found by asking it without its PIN: 'yes' or nothing, all is well and nothing is drawn; 'no', a warning, never an error; any other, said as not known
//   pinKeptText(kept)          the same as a line, for a notice
export function useSecurityKey({ on = true, ask, watch, hold = false, error = '' }) {
  const can = on && !!ask;
  const [st, setSt] = useState({ at: can ? 'asking' : 'off' });
  const [turn, setTurn] = useState(0);                      // how many times one came or went
  const now = useRef({}), owed = useRef(false), look = useRef(() => {});
  now.current = { ask, watch, hold };
  useEffect(() => {
    if (!can) { setSt({ at: 'off' }); return undefined; }
    let live = true, last = null;
    look.current = () => {
      if (now.current.hold) { owed.current = true; return; }
      owed.current = false;
      last?.cancel?.();
      const p = now.current.ask();
      last = p;
      p.then((r) => { if (live && last === p) setSt(keyAt(r)); }, (e) => { if (live && last === p) setSt({ at: 'unknown', code: e?.code || 'failed' }); });
    };
    setSt({ at: 'asking' });
    look.current();
    const stop = now.current.watch?.(() => { setTurn((n) => n + 1); look.current(); });
    return () => { live = false; stop?.(); last?.cancel?.(); };
  }, [can]);
  useEffect(() => { if (can && !hold && owed.current) look.current(); }, [hold]);
  // told: the sheet says it already, in the line of what went wrong
  useEffect(() => { const told = error === 'pin-locked'; setSt((s) => (s.at === 'one' && s.pin && (told || s.told) ? { ...s, tries: told ? 0 : s.tries, told } : s)); }, [error]);
  return { ...st, turn, again: () => look.current(), set: (x) => setSt((s) => ({ ...s, ...x })) };
}

export function useKeyEntry({ key, use, wants, must, other }) {
  const pin = usePassword(), fresh = usePassword(), again = usePassword();
  const [chosen, setChosen] = useState(false);
  const [given, setGiven] = useState(false);                // its PIN was made here
  const need = keyNeeds(key, { use, wants, must, other }, { chosen, filled: pin.native && pin.filled });
  // another key, or none: what was typed was for the one that was there
  useEffect(() => { for (const f of [pin, fresh, again]) f.clear(); setChosen(false); setGiven(false); }, [key.turn]);
  return {
    key, need, use, pin, fresh, again, chosen, given, must: !!must, ready: need.go,
    // the box says that this key is locked, and what to do for a new way: the sheet's own line, which is about opening, would say something else
    says: (code) => use === 'make' && code === 'pin-locked' && need.show === 'locked',
    choose: setChosen,
    made: () => { setGiven(true); key.set({ pin: true, tries: -1 }); },
    take: () => (need.field && pin.native && pin.filled ? pin.take() : 0),
    clear: () => { pin.clear(); fresh.clear(); again.clear(); },
  };
}

// A security key seen from the front: drawn, one color
export function KeyGlyph({ color, size = 16 }) {
  const s = size;
  return (
    <View style={{ width: s, height: s, alignItems: 'center', direction: 'ltr' }}>
      <View style={{ width: s * 0.3, height: s * 0.24, border: `1.5px solid ${color}`, borderBottomWidth: 0 }} />
      <View style={{ width: s * 0.56, height: s * 0.74, borderRadius: s * 0.14, backgroundColor: color, alignItems: 'center', justifyContent: 'center' }}>
        <View style={{ width: s * 0.26, height: s * 0.26, borderRadius: s * 0.13, backgroundColor: 'rgba(255,255,255,0.9)' }} />
      </View>
    </View>
  );
}

const WARN = '#ff9f0a', OK = '#30a14e';

// what there is, in a calm box: a glyph, what it is in bold, and a line about it
function Box({ title, name, children, spin, tone, calm }) {
  const t = useTheme();
  const c = tone === 'warn' ? WARN : tone === 'ok' ? OK : calm ? t.textDim : t.accent;
  return (
    <View accessibilityRole="status" style={{ flexDirection: 'row', alignItems: 'center', gap: spacing.m, paddingHorizontal: spacing.m, paddingVertical: 10, borderRadius: 8, backgroundColor: t.control }}>
      {spin ? <Spinner size={18} color={c} /> : <KeyGlyph size={20} color={c} />}
      <View style={{ flex: 1, minWidth: 0, gap: 1 }}>
        <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 8 }}>
          {title ? <Text style={{ fontSize: typeScale.body, lineHeight: 1.4, fontWeight: 600, color: t.text, textAlign: 'start' }}>{title}</Text> : null}
          {name ? <Text style={{ fontSize: typeScale.body, lineHeight: 1.4, color: t.textDim, textAlign: 'start' }}>{name}</Text> : null}
        </View>
        {children ? <Text style={{ fontSize: typeScale.callout, lineHeight: 1.4, color: title ? t.textDim : t.text, textAlign: 'start' }}>{children}</Text> : null}
      </View>
    </View>
  );
}

export const pinKeptText = (kept) => { const k = pinKept(kept); return k ? tr(`safes.sk.pinKept.${k}`) : ''; };
export const KeyPinKept = ({ kept }) => { const s = pinKeptText(kept); return s ? <Box tone="warn">{s}</Box> : null; };
export const KeyTouch = ({ again, stay }) => <Box spin title={again ? undefined : tr('passwords.fido.touch')}>{again ? tr('safes.sk.again') : stay ? tr('safes.sk.stay') : ''}</Box>;

// Field: how a secret is drawn ({ field, placeholder, autoFocus, quiet, onSubmit, onCancel }): the sheet's own, which says when nothing can be typed.
// plain: what is shown when nothing is known of the key: as always, by the sheet. texts: { looking; insert, insertWhy; other, otherWhy; here; pin, pinWhy, pinMaybe, optional; touch;
//   locked, lockedWhy(use, go): the PIN is locked (without them, error('pin-locked')); bare, bareWhy, bareMust, noPinModel; set, recommended, without, withoutOn, back; fresh, again, every, save, saving, given; error(code, tries) }
export function SecurityKey({ e, texts, plain, Field, setPin: give_, onSubmit, onCancel, autoFocus }) {
  const t = useTheme();
  const { key, need } = e, setPin = key.canPin === false ? null : give_;
  const [giving, setGiving] = useState(false);
  const [st, setSt] = useState({ busy: false, error: '' });
  const live = useRef(true), last = useRef(null);
  useEffect(() => () => { live.current = false; last.current?.cancel?.(); }, []);
  useEffect(() => { setGiving(false); setSt({ busy: false, error: '' }); }, [key.turn]);
  const line = (s) => <Text style={{ fontSize: typeScale.callout, lineHeight: 1.4, color: t.textDim, textAlign: 'start' }}>{s}</Text>;
  if (need.show === 'plain') return plain || null;
  if (need.show === 'asking') return <Box spin calm title={texts.looking} />;
  if (need.show === 'insert') return <Box title={texts.insert}>{texts.insertWhy}</Box>;
  if (need.show === 'other') return <Box title={texts.other}>{texts.otherWhy}</Box>;
  if (need.show === 'locked') return <Box tone="warn" title={texts.locked || texts.error('pin-locked')} name={key.name}>{key.told && e.use === 'open' && !need.go ? null : texts.lockedWhy?.(e.use, need.go)}</Box>;
  if (need.show === 'touch') return <Box tone="ok" title={texts.here} name={key.name}>{texts.touch}</Box>;
  if (need.show === 'pin') {
    const needed = need.field === 'needed';
    return (
      <View style={{ gap: spacing.s }}>
        <Box tone="ok" title={texts.here} name={key.name}>{e.given ? texts.given : ''}</Box>
        <Field field={e.pin} quiet={!autoFocus} autoFocus={autoFocus || e.given} placeholder={needed ? texts.pin : texts.optional} onSubmit={onSubmit} onCancel={onCancel} />
        {line(needed ? texts.pinWhy : texts.pinMaybe)}
      </View>
    );
  }
  // it has no PIN
  const give = () => {
    if (st.busy || !e.fresh.filled) return;
    if (e.fresh.chars < key.min) { setSt({ busy: false, error: texts.error('pin-short') }); return; }
    if (!samePasswords(e.fresh, e.again)) { setSt({ busy: false, error: texts.error('pins-differ') }); return; }
    setSt({ busy: true, error: '' });
    const p = setPin({ newPin: e.fresh.take(), repeat: e.again.take() }), here = () => live.current && last.current === p;
    last.current = p;
    p.then(() => { if (here()) { setSt({ busy: false, error: '' }); setGiving(false); e.made(); } }, (x) => { if (here()) setSt({ busy: false, error: texts.error(x?.code || 'failed', x?.tries) }); });
  };
  return (
    <View style={{ gap: spacing.s }}>
      <Box tone="warn" title={texts.bare} name={key.name}>{e.must ? key.canPin === false ? texts.noPinModel : texts.bareMust : e.chosen ? texts.withoutOn : texts.bareWhy}</Box>
      {st.busy ? <Box spin title={texts.saving} /> : giving ? (
        <View style={{ gap: spacing.s }}>
          <View style={{ flexDirection: 'row', gap: spacing.s }}>
            <View style={{ flex: 1, minWidth: 0 }}><Field field={e.fresh} autoFocus placeholder={texts.fresh} onSubmit={give} onCancel={onCancel} /></View>
            {e.fresh.native ? <View style={{ flex: 1, minWidth: 0 }}><Field field={e.again} quiet placeholder={texts.again} onSubmit={give} onCancel={onCancel} /></View> : null}
          </View>
          {line(texts.every)}
          {st.error ? <Text accessibilityRole="alert" style={{ fontSize: typeScale.callout, lineHeight: 1.4, color: '#ff453a', textAlign: 'start' }}>{st.error}</Text> : null}
          <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: spacing.s }}>
            <Button small primary label={texts.save} disabled={!e.fresh.filled || !e.again.filled} onClick={give} />
            <Button small label={e.must ? texts.back : texts.without} onClick={() => { setGiving(false); setSt({ busy: false, error: '' }); e.fresh.clear(); e.again.clear(); if (!e.must) e.choose(true); }} />
          </View>
        </View>
      ) : (
        <View style={{ flexDirection: 'row', flexWrap: 'wrap', alignItems: 'center', gap: spacing.s }}>
          {setPin ? <Button small primary={!e.chosen} label={texts.set} onClick={() => { e.choose(false); setGiving(true); }} /> : null}
          {setPin && !e.chosen && !e.must ? <View style={{ paddingInlineEnd: 20 }}><Text style={{ fontSize: typeScale.callout, color: t.textDim }}>{texts.recommended}</Text></View> : null}
          {e.chosen || e.must ? null : <Button small label={texts.without} onClick={() => e.choose(true)} />}
        </View>
      )}
    </View>
  );
}
