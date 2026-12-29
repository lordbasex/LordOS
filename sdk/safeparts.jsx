// safeparts.jsx — what the sheets of safes (safesheets.jsx) and a safe's settings (apps/safe-settings) share: its password fields, showing one of
// its ways, one request at a time and what is being waited for. The desktop's own only, never an isolated app's.
//
// Passwords: only secret fields (PasswordField's native kind). This side has a handle and a count. Unlike the older forms,
// these never fall back to an ordinary field: where a secret field can't be typed into (a remote viewer, the
// on-screen keyboard, no keyboard of this computer) they say so and take nothing (Secret below).
import { useEffect, useRef, useState } from 'react';
import { View, Text } from '@lordos/runtime';
import { Segmented, Spinner } from './components.jsx';
import { spacing, typeScale } from './controls.jsx';
import { PasswordField, usePassword, refreshPasswordKind } from './passwordfield.jsx';
import { useTheme } from './theme.js';
import { direction, t as tr } from './i18n.js';
import { safes } from './safe.js';
import * as fs from './fs.js';
import * as M from './safemodel.js';

export const RED = '#ff453a';
// tries: how many the security key still takes, with a wrong PIN and only when lord-server says it
export const errText = (code, tries) => { const k = M.errorKey(code); return !k ? '' : `${tr(k, { count: M.PASSWORD_MIN })}${code === 'pin' && tries > 0 ? ` ${tr('safes.pinLeft', { n: tries })}` : ''}`; };
// a sentence that begins with a safe's or a program's name still reads in the language's direction
export const lead = (s) => (direction() === 'rtl' ? `\u200f${s}` : s);
export const shortPath = (p) => { const h = fs.home(); return p === h ? '~' : p.startsWith(`${h}/`) ? `~${p.slice(h.length)}` : p; };

// ---- pieces ----

export const Dim = ({ children, style }) => { const t = useTheme(); return <Text style={{ fontSize: typeScale.callout, lineHeight: 1.4, color: t.textDim, textAlign: 'start', ...style }}>{children}</Text>; };
export const Head = ({ children }) => { const t = useTheme(); return <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text, textAlign: 'start' }}>{children}</Text>; };
export const Problem = ({ children }) => (children ? <Text accessibilityRole="alert" style={{ fontSize: typeScale.callout, lineHeight: 1.4, color: RED, textAlign: 'start' }}>{children}</Text> : null);

// a calm box: what the security key is waiting for, or what must be known before going on
export function Note({ children, spin, glyph, tone }) {
  const t = useTheme();
  const c = tone === 'warn' ? '#ff9f0a' : t.accent;
  return (
    <View style={{ flexDirection: 'row', alignItems: 'center', gap: spacing.m, paddingHorizontal: spacing.m, paddingVertical: 10, borderRadius: 8, backgroundColor: t.control }}>
      {spin ? <Spinner size={16} color={c} /> : glyph ? <View style={{ width: 16, alignItems: 'center' }}>{glyph}</View> : <Text style={{ width: 16, fontSize: 13, fontWeight: 700, color: c, textAlign: 'center' }}>!</Text>}
      <Text style={{ flex: 1, fontSize: typeScale.callout, lineHeight: 1.4, color: t.text, textAlign: 'start' }}>{children}</Text>
    </View>
  );
}

// A security key seen from the front, for the notes about it: drawn, one color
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

// ---- secrets ----

// One password: a secret field, or a line that says why it can't be typed now. Never an ordinary field.
export function Secret({ field, quiet, ...props }) {
  useEffect(() => {
    refreshPasswordKind();
    if (field.native) return undefined;
    const id = setInterval(refreshPasswordKind, 1500);      // the viewer left, the on-screen keyboard closed: the field comes
    return () => clearInterval(id);
  }, [field.native]);
  if (field.native) return <PasswordField field={field} {...props} />;
  return quiet ? null : <Note tone="warn">{tr('safes.noKeyboard')}</Note>;
}

const STRENGTH = ['#ff453a', '#ff9f0a', '#ffd60a', '#30d158', '#30d158'];
export function Strength({ field }) {
  const t = useTheme();
  const s = field.filled ? field.strength() : null;
  if (!s) return <Text style={{ height: 14, fontSize: typeScale.caption, color: t.textDim, textAlign: 'start' }}>{errText('short')}</Text>;
  const score = Math.max(0, Math.min(4, Math.floor(s.score) || 0));
  return (
    <View style={{ height: 14, flexDirection: 'row', alignItems: 'center', gap: spacing.s }}>
      <View style={{ width: 120, flexDirection: 'row', gap: 3, direction: direction() }}>
        {[0, 1, 2, 3].map((i) => <View key={i} style={{ flex: 1, height: 4, borderRadius: 2, backgroundColor: i < Math.max(1, score) ? STRENGTH[score] : t.control }} />)}
      </View>
      <Text style={{ fontSize: typeScale.caption, color: t.textDim }}>{tr(`passwords.strength.${score}`)}</Text>
    </View>
  );
}

// a new password and its repeat, side by side
export function NewPassword({ pw, again, placeholder, onSubmit, onCancel, autoFocus }) {
  return (
    <View style={{ gap: spacing.s }}>
      <View style={{ flexDirection: 'row', gap: spacing.s }}>
        <View style={{ flex: 1, minWidth: 0 }}><Secret field={pw} placeholder={placeholder || tr('passwords.method.password')} autoFocus={autoFocus} onSubmit={onSubmit} onCancel={onCancel} /></View>
        {again.native ? <View style={{ flex: 1, minWidth: 0 }}><Secret field={again} quiet placeholder={tr('safes.repeat')} onSubmit={onSubmit} onCancel={onCancel} /></View> : null}
      </View>
      {pw.native ? <Strength field={pw} /> : null}
    </View>
  );
}

export const WAY_LABEL = { password: 'passwords.method.password', key: 'passwords.method.fido', recovery: 'passwords.method.recovery', both: 'safes.cfg.mode.both' };
// Showing one of a safe's ways: which, and its field. fields(proof): the handles for the native, which spends them.
export function useUnlock(ways) {
  const pw = usePassword(), rec = usePassword(), pin = usePassword();
  const [picked, setPicked] = useState(null);
  const way = picked && M.hasWay(ways, picked) ? picked : M.firstWay(ways);
  const clear = () => { pw.clear(); rec.clear(); pin.clear(); };
  return {
    pw, rec, pin, way, clear,
    pick: (w) => { clear(); setPicked(w); },
    ready: way === 'key' || (way === 'password' || way === 'both' ? pw.native && pw.filled : rec.native && rec.filled),
    // with the password from Passwords: of a way that needs both, the key's PIN is what is typed
    pinOnly: () => { const h = way === 'both' && pin.native && pin.filled ? pin.take() : 0; return h > 0 ? { pin: h } : {}; },
    fields: (proof) => {
      const out = {};
      const put = (name, f) => { const h = f.native && f.filled ? f.take() : 0; if (h > 0) out[proof ? `proof${name[0].toUpperCase()}${name.slice(1)}` : name] = h; };
      if (way === 'password' || way === 'both') put('password', pw);
      if (way === 'recovery') put('recovery', rec);
      if (way === 'key' || way === 'both') put('pin', pin);
      return out;
    },
  };
}
// quiet: the sheet has said already that nothing can be typed
export function Unlock({ ways, u, onSubmit, onCancel, autoFocus, quiet }) {
  const t = useTheme();
  const kinds = M.WAY_KINDS.filter((k) => M.hasWay(ways, k));
  return (
    <View style={{ gap: spacing.m }}>
      {kinds.length > 1 ? <Segmented appearance="neutral" fill value={u.way} onChange={u.pick} options={kinds.map((k) => [k, tr(WAY_LABEL[k])])} /> : null}
      {u.way === 'password' || u.way === 'both' ? <Secret key="p" quiet={quiet} field={u.pw} autoFocus={autoFocus} placeholder={tr('passwords.method.password')} onSubmit={onSubmit} onCancel={onCancel} /> : null}
      {u.way === 'recovery' ? <Secret key="r" quiet={quiet} field={u.rec} autoFocus={autoFocus} placeholder="XXXXX-XXXXX-XXXXX-XXXXX-XXXXX-XXXXX-XXXXX-XXXXX" onSubmit={onSubmit} onCancel={onCancel} /> : null}
      {u.way === 'key' || u.way === 'both' ? (
        <>
          <Note glyph={<KeyGlyph color={t.accent} />}>{tr(u.way === 'both' ? 'safes.key.after' : 'safes.key.how')}</Note>
          {/* no PIN is asked for where the safe says that none of its keys wants one */}
          {ways.some((w) => (w.kind === 'key' || w.kind === 'both') && w.pin !== false) ? <Secret key="k" field={u.pin} quiet placeholder={tr('passwords.fido.pinOptional')} onSubmit={onSubmit} onCancel={onCancel} /> : null}
        </>
      ) : null}
    </View>
  );
}

// what is going on while the native works: the security key's turn is said large
export const Step = ({ step, idle }) => (step === 'touch' || step === 'insert' ? <Note spin>{tr(step === 'touch' ? 'passwords.fido.touch' : 'safes.key.insert')}</Note> : idle ? <Note spin>{idle}</Note> : null);

// one native request at a time: { busy, step, error, run(fn, ok, more) }. fn(step) returns the promise; closing the sheet cancels it. more:
// late(r), what was made all the same once the sheet had gone; bad(code, here), it failed, with the sheet still here or not
export function useWork() {
  const [st, setSt] = useState({ busy: false, step: '', error: '', tries: 0 });
  const now = useRef(null), alive = useRef(true);
  useEffect(() => () => { alive.current = false; now.current?.cancel?.(); }, []);
  const put = (x) => { if (alive.current) setSt((s) => ({ ...s, ...x })); };
  return {
    ...st,
    clear: () => put({ error: '' }),
    fail: (error) => put({ error }),
    cancel: () => now.current?.cancel?.(),
    discard: () => now.current?.discard?.(),
    alive: () => alive.current,
    run: (fn, ok, { late, bad } = {}) => {
      if (now.current) return;
      put({ busy: true, step: '', error: '' });
      const p = fn((step) => put({ step }));
      now.current = p;
      p.then((r) => { now.current = null; put({ busy: false, step: '' }); if (!alive.current) late?.(r); else if (ok) ok(r); },
        (e) => { now.current = null; put({ busy: false, step: '', error: e?.code || 'failed', tries: e?.tries || 0 }); bad?.(e?.code || 'failed', alive.current); });
    },
  };
}

// a safe's header: its ways, its size, its choices. round: another number reads it again
export function useInfo(path, round = 0) {
  const [st, setSt] = useState({ info: null, error: '' });
  useEffect(() => {
    let live = true;
    const p = safes.info(path);
    p.then((info) => live && setSt({ info, error: '' }), (e) => live && setSt({ info: null, error: e?.code || 'failed' }));
    return () => { live = false; p.cancel?.(); };
  }, [path, round]);
  return [st.info, st.error, (info) => setSt((s) => ({ ...s, info: { ...s.info, ...info } }))];
}
export const Waiting = () => <View style={{ height: 60, alignItems: 'center', justifyContent: 'center' }}><Spinner size={20} /></View>;
