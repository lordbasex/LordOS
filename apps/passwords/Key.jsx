// Key.jsx — the security key in Passwords' sheets, with the piece that safes use too (sdk/securitykey.jsx): plugged in or not, its PIN only when it is needed, and
// giving it one. What is known of it: how many are plugged in, its product's name, whether it has a PIN, how many tries are left and the shortest one it takes. It is
// asked when a sheet that uses one opens and when a key comes or goes, never by the clock, and only at this computer (server/src/sec/brokersrv.c BOP_VAULT_FIDO).
import { useEffect, useState } from 'react';
import { View, Text, useTheme, formatDate, formatTime, useStore, usePassword, requestPermission, onVaultEvent, useSecurityKey, useKeyEntry, SecurityKey, KeyTouch, KeyPinKept, securityKeyModel, t } from '@lordos/sdk';
import { app, APP_ID, PLAIN, appMode, reqOf, reqSecretOf, attachKey, errorText } from './api.js';
import { Glyph } from './glyphs.jsx';
import { PasswordField } from './ui.jsx';

const fail = (code) => { throw Object.assign(new Error(code), { code }); };
async function keyState(no) {
  if (!(await requestPermission(APP_ID, 'usb'))) fail('fido-denied');
  const a = lord.vault.keyState(no || undefined);
  if (!a || a.error) fail(a?.error || 'failed');
  return a.keys === 1 ? { ...a, ...(await inTurn(() => reqOf(no, 'key-state'))) } : a;
}
// lord-vault asks a key one thing at a time, and says "busy" to the next one
let line = Promise.resolve();
const inTurn = (fn) => { const p = line.then(fn); line = p.catch(() => {}); return p; };
const watch = (fn) => onVaultEvent((ev) => { if (ev.ev === 'key') fn(); });
// Only where secrets are typed into lord-server's own fields: with the on-screen keyboard or a remote desktop nothing is known of the key, and its PIN's field is as ever
const can = (f) => appMode && f.native && typeof lord.vault.keyState === 'function';

// What a sheet needs of the key. on: it uses one; no: the vault it is for; use, wants, other: as useKeyEntry; hold: a request is using it; error: how the last one ended
export function useVaultKey({ on, no = 0, use = 'open', wants, other, hold, error }) {
  const plain = usePassword(PLAIN);                    // where nothing can be known of the key: the field as always
  const key = useSecurityKey({ on, hold, error: error === 'fido-pin-blocked' ? 'pin-locked' : error, ask: can(plain) ? () => keyState(no) : null, watch });
  const e = useKeyEntry({ key, use, wants, other: other?.(key) });
  const old = e.need.show === 'plain';
  return {
    key, e, plain, old, no,
    ready: old || e.ready,
    clear: () => { e.clear(); plain.clear(); },
    // the key for the request that follows, and its PIN: its field's handle in fields, or its text in args. to: the vault it is lent to, when it is another
    give: async (fields, args, to = no) => {
      await line;
      await attachKey(to);
      if (!old) { const h = e.take(); if (h > 0) fields.pin = h; } else if (plain.filled) { if (plain.native) fields.pin = plain.take(); else args.pin = plain.text; }
    },
  };
}
// Which rows of a list are the key's that is plugged in: → their ids. It says so by itself, without its PIN or a touch; one that doesn't, or a second one plugged in, marks none. Looked at when
// the list opens and when a key comes or goes. lord-server refuses while the person hasn't let Passwords use keys (brokersrv.c), and a list never asks for that
export function useKeyRows({ on = true, no = app.get().cur, slots = [] } = {}) {
  const [mine, setMine] = useState([]), [turn, setTurn] = useState(0);
  const ids = slots.filter((s) => s.type === 'fido' || s.type === 'both').map((s) => s.id).join(',');
  useEffect(() => watch(() => setTurn((n) => n + 1)), []);
  useEffect(() => {
    let live = true;
    setMine([]);
    if (on && ids && appMode && typeof lord.vault.keyState === 'function') {
      const a = lord.vault.keyState(no || undefined);
      if (a?.keys === 1) inTurn(() => (live ? reqOf(no, 'key-state', { whose: true }) : null)).then((r) => { if (live && Array.isArray(r?.mine)) setMine(r.mine); }).catch(() => {});
    }
    return () => { live = false; };
  }, [on, ids, turn, no]);
  return mine;
}
const at = (secs) => new Date(secs * 1000);
export const addedAt = (s, all, name) => securityKeyModel.addedAt(s, all, name, (x) => formatDate(at(x)), (x, seconds) => formatTime(at(x), { seconds }));
export const wantsPin = (slots, type) => securityKeyModel.wantsPin((slots || []).filter((s) => s.type === type));

const Field = ({ quiet, ...p }) => <PasswordField {...p} />;
const code = (c) => (/^fido-/.test(c) || ['mismatch', 'not-here'].includes(c) ? c : c === 'pins-differ' ? 'mismatch' : `fido-${c}`);
// k: useVaultKey's. both: it opens only with the password. busy: it is being used
// otherWhy: why the one that is plugged in isn't of use, when it isn't that it was used already
export function VaultKey({ k, both, otherWhy, busy, autoFocus, onSubmit }) {
  const th = useTheme(), st = useStore(app);
  const x = (n) => t(`safes.sk.${n}`), v = (n) => t(`passwords.key.${n}`);
  if (busy) return <KeyTouch again={st.touch === 'again'} stay={k.e.use === 'make'} />;
  const says = (c) => (c === 'pins-differ' || c === 'mismatch' ? t('safes.cfg.keyPin.differ') : errorText(code(c)));
  const texts = {
    looking: x('looking'), insert: x('insert'), insertWhy: x('insertWhy'), other: x('other'), otherWhy: otherWhy || x('otherWhy'), here: x('here'), pin: t('safes.cfg.pin.field'), pinWhy: v('pinWhy'), pinMaybe: v('pinMaybe'),
    optional: t('passwords.fido.pinOptional'), touch: x('touch'), bare: x('bare'), bareWhy: both ? x('bareBoth') : v('bareWhy'), bareMust: t('safes.err.no-pin-set'), noPinModel: x('noPinModel'), set: x('set'),
    recommended: x('recommended'), without: x('without'), withoutOn: x('withoutOn'), back: t('passwords.cancel'), fresh: t('safes.cfg.keyPin.new'), again: t('safes.cfg.keyPin.again'), every: t('safes.cfg.keyPin.every'),
    save: x('save'), saving: t('passwords.saving'), given: x('given'), locked: t('passwords.err.fido-pin-blocked'), lockedWhy: (use, go) => (use === 'open' && go ? x('lockedTouch') : v(use === 'make' ? 'lockedMake' : 'lockedOpen')), error: says,
  };
  const old = (
    <View style={{ gap: 10 }}>
      <View style={{ flexDirection: 'row', gap: 10, alignItems: 'center', paddingHorizontal: 12, paddingVertical: 10, borderRadius: 8, backgroundColor: th.control }}>
        <Glyph kind="key" size={16} color={th.accent} />
        <Text style={{ flex: 1, fontSize: 12, color: th.text, lineHeight: 17, textAlign: 'start' }}>{k.key.at === 'many' ? x('many') : t(k.e.use === 'make' ? 'passwords.fido.insertCreate' : 'passwords.fido.insert')}</Text>
      </View>
      <PasswordField field={k.plain} placeholder={t('passwords.fido.pinOptional')} onSubmit={onSubmit} />
    </View>
  );
  return <SecurityKey e={k.e} texts={texts} plain={old} Field={Field} autoFocus={autoFocus} onSubmit={onSubmit}
    setPin={can(k.plain) ? ({ newPin, repeat }) => reqSecretOf(k.no, 'vault.key-pin', { newPin, repeat }, {}) : null} />;
}
// what was found of the key a way has just been made with: said when it isn't what it should be
export function KeyKept() { const st = useStore(app); return <KeyPinKept kept={st.kept} />; }
