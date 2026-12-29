// Key.jsx — the security key in Passwords' sheets, with the piece that safes use too (sdk/securitykey.jsx): plugged in or not, its PIN only when it is needed, and
// giving it one. What is known of it: how many are plugged in, its product's name, whether it has a PIN, how many tries are left and the shortest one it takes. It is
// asked when a sheet that uses one opens and when a key comes or goes, never by the clock, and only at this computer (server/src/sec/brokersrv.c BOP_VAULT_FIDO).
import { View, Text, useTheme, useStore, PasswordField, usePassword, requestPermission, onVaultEvent, useSecurityKey, useKeyEntry, SecurityKey, KeyTouch, KeyPinKept, securityKeyModel, t } from '@lordos/sdk';
import { app, APP_ID, PLAIN, appMode, reqOf, reqSecretOf, attachKey, errorText } from './api.js';
import { Glyph } from './glyphs.jsx';

const fail = (code) => { throw Object.assign(new Error(code), { code }); };
async function keyState(no) {
  if (!(await requestPermission(APP_ID, 'usb'))) fail('fido-denied');
  const a = lord.vault.keyState(no || undefined);
  if (!a || a.error) fail(a?.error || 'failed');
  return a.keys === 1 ? { ...a, ...(await reqOf(no, 'key-state')) } : a;
}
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
      await attachKey(to);
      if (!old) { const h = e.take(); if (h > 0) fields.pin = h; } else if (plain.filled) { if (plain.native) fields.pin = plain.take(); else args.pin = plain.text; }
    },
  };
}
export const wantsPin = (slots, type) => securityKeyModel.wantsPin((slots || []).filter((s) => s.type === type));

const Field = ({ quiet, ...p }) => <PasswordField {...p} />;
const code = (c) => (/^fido-/.test(c) || ['mismatch', 'not-here'].includes(c) ? c : c === 'pins-differ' ? 'mismatch' : `fido-${c}`);
// k: useVaultKey's. both: it opens only with the password. busy: it is being used
export function VaultKey({ k, both, busy, autoFocus, onSubmit }) {
  const th = useTheme(), st = useStore(app);
  const x = (n) => t(`safes.sk.${n}`), v = (n) => t(`passwords.key.${n}`);
  if (busy) return <KeyTouch again={st.touch === 'again'} stay={k.e.use === 'make'} />;
  const says = (c) => (c === 'pins-differ' || c === 'mismatch' ? t('safes.cfg.keyPin.differ') : errorText(code(c)));
  const texts = {
    looking: x('looking'), insert: x('insert'), insertWhy: x('insertWhy'), other: x('other'), otherWhy: x('otherWhy'), here: x('here'), pin: t('safes.cfg.pin.field'), pinWhy: v('pinWhy'), pinMaybe: v('pinMaybe'),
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
