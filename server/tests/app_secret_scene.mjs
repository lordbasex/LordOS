// app_secret_scene.mjs — a scene of tests/textfield_menu_test.mjs (not run by itself): the password fields of the
// isolated system apps as secret fields (docs/TEXT-INPUT-SECRET.md "Isolated apps"): Passwords (unlock with the
// password and with the recovery key, a new vault with its strength, changing the password, importing a vault) and
// Mail (an account's password again, an app password shown in groups, an account added with the provider's other one,
// the kept password for a linked account and for lord-maild's question). lord.secret here is the APP's (no `open`, a
// `use`): a stand-in for server/src/ui/js_brokersecret.c and, behind it, the session (sec/brokersecret.c, tested by
// build/brokersecret-test). Checked: the forms give handles and plain members, never a password; the old requests with
// the text are not sent; the repeat and the strength are the session's answers; nothing typed is a text of the window;
// Mail never reads a password back from the keyring. Synthetic passwords only.
import './battery_settings_scene_stubs.js';
import React from 'react';
import * as rt from '@lordos/runtime';
import { enableShellLayers } from '../../sdk/layers.js';
import { AppHost, textFocusBox } from '../../sdk/components.jsx';
import { registerBuiltinApp, wm } from '../../sdk/windows.js';
import passwordsEn from '../../assets/locales/en/passwords.json';
import safesEn from '../../assets/locales/en/safes.json';
import mailEn from '../../assets/locales/en/mail.json';

const { texts, parents, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); };
const wait = (ms) => new Promise((res) => setTimeout(res, ms));
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const shellCatalog = lord.locale.catalog;
const CAT = { passwords: passwordsEn, mail: mailEn, safes: safesEn };
lord.locale.catalog = (lang, ns) => (lang === 'en' && CAT[ns] ? JSON.stringify(CAT[ns]) : shellCatalog(lang, ns));
const P = (k) => passwordsEn[k];

// ---- the session's side: the app's fields, and what a use is given ----
lord.appId = 'passwords';
const sec = { fields: new Map(), next: 1, keys: 0 };
const tell = (handle, what) => globalThis.__lordSecret(handle, what, [...(sec.fields.get(handle) || '')].length);
const fieldsOf = (spec) => Object.fromEntries(String(spec).split(',').filter(Boolean).map((kv) => { const [k, v] = kv.split('='); return [k, Number(v)]; }));
// the fields named are read by the session and spent
const spend = (spec) => { const out = {}; for (const [k, hd] of Object.entries(fieldsOf(spec))) { out[k] = sec.fields.get(hd); sec.fields.delete(hd); if (sec.keys === hd) sec.keys = 0; } return out; };
const calls = { use: [], requestSecret: [], request: [], keyring: [], mail: [] };
lord.secret = {
  add: () => { const k = sec.next++; sec.fields.set(k, ''); return k; },
  focus: (k) => { if (!k) { sec.keys = 0; return true; } if (!sec.fields.has(k)) return false; sec.keys = k; return true; },
  close: (k) => { if (sec.keys === k) sec.keys = 0; return sec.fields.delete(k); },
  chars: (k) => [...(sec.fields.get(k) || '')].length,
  same: (a, b) => a !== b && sec.fields.has(a) && sec.fields.has(b) && sec.fields.get(a) === sec.fields.get(b),
  check: (k, rule) => (rule === 'strength' ? (sec.fields.get(k) ? { score: Math.min(4, Math.floor(sec.fields.get(k).length / 4)), bits: sec.fields.get(k).length * 5, common: false } : null) : false),
  paste: () => false, caps: () => false, usable: () => true,
  use: (verb, spec, json) => {
    const args = JSON.parse(json), got = spend(spec);
    calls.use.push({ verb, args, got, types: Object.values(fieldsOf(spec)).map((x) => typeof x) });
    if (verb === 'mail.reauth' && args.acct === 'sin-clave') { const e = new Error('keyring.notFound'); e.code = 'keyring.notFound'; throw e; }
    return '{"ok":true}';
  },
};
const type = async (s) => { for (const ch of s) { if (!sec.keys) return false; sec.fields.set(sec.keys, sec.fields.get(sec.keys) + ch); tell(sec.keys, 'change'); } await flush(); return true; };
const word = async (what) => { const k = sec.keys; tell(k, what); await flush(); };

// lord-vault through the app's own channel: the plain requests, and the ones the session builds from the fields
let nextId = 100, status = { main: { exists: true, unlocked: false, slots: [{ type: 'password' }, { type: 'recovery' }] }, login: { unlocked: true } };
const replies = [];
const answer = (id, data) => replies.push({ id, kind: 'rep', data });
lord.vault = {
  appMode: true, available: () => true, pending: () => 0, promptDone: () => true, fidoAttach: () => ({ ok: true }),
  request: (json) => { const r = JSON.parse(json); calls.request.push(r); const id = ++nextId; answer(id, r.op === 'status' ? status : r.op === 'list' ? { entries: [], meta: {}, cats: [], tags: [] } : r.op === 'strength' ? { score: 1, bits: 9 } : {}); return id; },
  requestSecret: (verb, spec, json, opts) => {
    const args = JSON.parse(json), want = fieldsOf(spec);
    // as brokersecret.c: a password that has a repeat goes with it, and both hold the same
    const twice = ['vault.create', 'vault.slot-add', 'vault.password-change', 'vault.mailkey-backup'].includes(verb) && (want.password || want.pass);
    if ((twice || want.repeat) && !(want.repeat && lord.secret.same(want.password || want.pass, want.repeat))) { spend(spec); calls.requestSecret.push({ verb, args, mismatch: true }); return -2; }
    const got = spend(spec);
    calls.requestSecret.push({ verb, args, got, fds: opts && opts.fds, specType: typeof spec });
    const id = ++nextId;
    if (verb === 'vault.unlock') { const good = got.password === 'maestra 123' || got.recovery === 'AAAAA-BBBBB'; if (good) status = { ...status, main: { ...status.main, unlocked: true } }; answer(id, good ? { ms: 5 } : { error: 'bad-key' }); }
    else if (verb === 'vault.create') answer(id, { recovery: 'RRRRR-SSSSS' });
    else answer(id, { count: 3 });
    return id;
  },
  poll: () => (replies.length ? JSON.stringify(replies.splice(0)) : null),
};
const mailEvents = [];
// Mail's side of the stand-in: the accounts file, lord-maild's requests, and the keyring the app must not read
let mailCfg = { accounts: [{ id: 'ana-example', kind: 'mail', email: 'ana@gmail.com', user: 'ana@gmail.com', name: 'Ana' },
  { id: 'sin-clave', kind: 'mail', email: 'b@example.org', user: 'b@example.org', name: 'B' },
  { id: 'ana-icloud', kind: 'mail', email: 'ana@icloud.com', user: 'ana@icloud.com', name: 'iCloud' }] };
lord.mail = new Proxy({ appMode: true, config: () => JSON.stringify(mailCfg), saveConfig: (j) => { mailCfg = JSON.parse(j); }, start: () => true,
  request: (j) => { calls.mail.push(JSON.parse(j)); return ++nextId; }, poll: () => (mailEvents.length ? mailEvents.splice(0) : null) }, { get: (o, k) => (k in o ? o[k] : () => []) });
lord.keyring = { request: (op, service, account) => { calls.keyring.push({ op, service, account }); return '{"ok":true}'; } };

const { UnlockView, CreateView } = await import('../../apps/passwords/Lock.jsx');
const { SettingsSheet, ImportSheet } = await import('../../apps/passwords/Settings.jsx');
const { ConvertSheet } = await import('../../apps/passwords/VaultFile.jsx');
const { app: pwApp } = await import('../../apps/passwords/api.js');
const { Overlays } = await import('../../apps/passwords/ui.jsx');
const { PasswordPrompt } = await import('../../apps/mail/Setup.jsx');
const { mailAccounts, mailStatus, trackMailStatus } = await import('../../sdk/mail.js');

const stage = { view: 'unlock' };
let rerender = () => {};
function Stage() {
  const [, bump] = React.useState(0);
  rerender = () => bump((n) => n + 1);
  const v = stage.view;
  return h(rt.View, { lordWin: 'demo', style: { width: 900, height: 800 } },
    v === 'unlock' ? h(UnlockView) : v === 'create' ? h(CreateView) : v === 'settings' ? h(SettingsSheet, { onClose: () => {} })
      : v === 'convert' ? h(ConvertSheet, { onClose: () => {} }) : v === 'import' ? h(ImportSheet, { onClose: () => {} }) : v === 'mailpw' ? h(PasswordPrompt, { acct: 'ana-example', onClose: () => { stage.closed = true; } }) : null,
    h(Overlays));
}
const show = async (v) => { stage.view = v; rerender(); await flush(); await wait(30); await flush(); };
pwApp.set((s) => ({ ...s, status, phase: 'locked' }));
registerBuiltinApp({ id: 'demo', Component: Stage });
wm.setFrame(wm.open('demo'), { x: 0, y: 0, w: 980, h: 800 });      // wide: under 720 the ways to unlock are a menu
enableShellLayers();
rt.render(h(rt.View, { style: { width: 980, height: 900 } }, h(AppHost, { id: 'demo', focused: true })));
await flush(); await wait(60); await flush();

const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const nodes = (s) => [...texts].filter(([id, x]) => String(x) === s && inTree(id)).map(([id]) => id);
const shown = (s) => nodes(s).length > 0;
// a recovery key: whole in one text, or its groups in order, one text each (sdk's RecoveryKeyView)
const shownKey = (s) => shown(s) || s.split('-').every((g) => shown(g));
const anyText = (re) => [...texts].some(([id, x]) => inTree(id) && re.test(String(x)));
const click = async (id) => { __lordEvent('down', id, 2, 2, 0); __lordEvent('up', id, 2, 2, 0); await flush(); };
const clickText = async (s, done, k = 0) => { const all = nodes(s); let n = all[k < 0 ? all.length + k : k]; for (let i = 0; n && i < 6 && !done(); i++, n = parents.get(n)) await click(n); };
const press = async (placeholder, k = -1) => { const was = sec.keys; await clickText(placeholder, () => sec.keys > 0 && sec.keys !== was, k); return sec.keys > 0 && sec.keys !== was; };
const settle = async () => { for (let i = 0; i < 5; i++) { await wait(25); await flush(); } };
const dots = (n) => '•'.repeat(n);
const leaked = () => anyText(/maestra|nueva|vieja|AAAAA|clave|abcd/);
const plainOps = (op) => calls.request.filter((r) => r.op === op);

// ======== Passwords: unlock ========
check('the unlock screen: the password field has the keys, and it is the session\'s', shown(P('unlock.button')) && sec.keys > 0 && sec.fields.size === 1, `keys ${sec.keys}`);
{ const b = textFocusBox(); check('a password field to captures and to an AI agent (protected, no value)', !!b && b.props.protected === true && b.props.accessibilityValue === undefined); }
await type('no es esta');
check('ten characters: ten dots, nothing of the text', shown(dots(10)) && !leaked());
await word('submit');
await settle();
{
  const c = calls.requestSecret[0];
  check('Enter: the verb, the field\'s handle and the plain member; no password', !!c && c.verb === 'vault.unlock' && c.got.password === 'no es esta' && JSON.stringify(c.args) === '{"method":"password"}' && c.specType === 'string', JSON.stringify(c));
  check('the plain unlock request was never sent', plainOps('unlock').length === 0 && !leaked());
  check('lord-vault\'s answer arrives like any other: a wrong password is said', shown(P('err.bad-key')) && sec.keys > 0);
}
await type('maestra 123');
await clickText(P('unlock.button'), () => calls.requestSecret.length > 1, -1);
await settle();
check('the right one unlocks', calls.requestSecret[1]?.got.password === 'maestra 123' && pwApp.get().phase === 'unlocked' && plainOps('unlock').length === 0);
// the recovery key: hidden as it is typed
status = { ...status, main: { ...status.main, unlocked: false } };
pwApp.set((s) => ({ ...s, status, phase: 'locked' }));
await show(null); await show('unlock');
await clickText(safesEn['how.more'], () => shown(P('method.recovery')), -1);
check('More Options: the ways it has in place of the field, the recovery key the last one', shown(P('method.recovery')) && shown(safesEn['how.ask']) && !shown(P('unlock.button')));
await clickText(P('method.recovery'), () => anyText(/^XXXXX-/), -1);
check('the recovery key\'s field', anyText(/^XXXXX-/) && sec.keys > 0);
await type('AAAAA-BBBBB');
check('…is dots while it is typed (it was in sight before)', shown(dots(11)) && !leaked());
await word('submit');
await settle();
{ const c = calls.requestSecret[2]; check('…and goes as the field "recovery"', !!c && c.got.recovery === 'AAAAA-BBBBB' && c.args.method === 'recovery' && !('recovery' in c.args) && plainOps('unlock').length === 0, JSON.stringify(c)); }

// ======== Passwords: a new vault ========
await show('create');
check('a new vault: the password field has the keys', shown(P('create.button')) && sec.keys > 0);
await type('nueva 12');
await settle();
check('the strength bar shows from the session\'s numbers; the text never went in a request', plainOps('strength').length === 0 && !leaked());
await press(P('create.repeat'));
const hRep = sec.keys;
await type('nueva 13');
await clickText(P('create.button'), () => shown(P('create.mismatch')), -1);
check('the repeat differs: said (the session\'s yes or no), nothing sent', shown(P('create.mismatch')) && !calls.requestSecret.some((c) => c.verb === 'vault.create'));
sec.fields.set(hRep, 'nueva 12'); tell(hRep, 'change'); await flush();
await clickText(P('create.button'), () => calls.requestSecret.some((c) => c.verb === 'vault.create'), -1);
await settle();
{
  const c = calls.requestSecret.find((x) => x.verb === 'vault.create');
  check('Create: the password and its repeat as fields, the method plain', !!c && c.got.password === 'nueva 12' && c.got.repeat === 'nueva 12' && JSON.stringify(c.args) === '{"method":"password"}', JSON.stringify(c));
  check('the recovery key lord-vault made is shown (that is its purpose), and no plain create was sent', shownKey('RRRRR-SSSSS') && plainOps('create').length === 0);
}
// short: said before anything is used
await show(null); await show('create');
await type('corta');
await press(P('create.repeat'));
await type('corta');
const nCreate = calls.requestSecret.length;
await clickText(P('create.button'), () => shown(P('create.short')), -1);
check('under eight characters: said, nothing used', shown(P('create.short')) && calls.requestSecret.length === nCreate && sec.fields.size === 2);

// ======== Passwords: today's vault into a .kdbx ========
// The session takes vault.create only with the repeat: without it every conversion ended in "Error: mismatch"
lord.vault.place = () => ({ token: 41, name: 'Passwords.kdbx', folder: '~/Passwords' });
status = { ...status, main: { ...status.main, unlocked: true, places: true, slots: [{ type: 'password' }, { type: 'recovery' }] } };
pwApp.set((x) => ({ ...x, status, phase: 'unlocked' }));
await show(null); await show('convert');
await clickText(P('file.continue'), () => plainOps('prepare').some((r) => r.what === 'convert'), -1);
await settle();
{
  const n = calls.requestSecret.length, made = () => calls.requestSecret.slice(n).find((x) => x.verb === 'vault.create');
  await type('maestra 123');                 // the field has the keys
  await press(P('create.repeat'));
  const again = sec.keys;
  await type('maestra 124');
  await clickText(P('file.convertButton'), () => shown(P('create.mismatch')), -1);
  check('converting: a repeat that differs is said, and nothing is sent', shown(P('create.mismatch')) && calls.requestSecret.length === n);
  sec.fields.set(again, 'maestra 123'); tell(again, 'change'); await flush();
  await clickText(P('file.convertButton'), () => !!made(), -1);
  await settle();
  const c = made();
  check('converting: the password goes with its repeat, as the session asks', !!c && !c.mismatch && c.got.password === 'maestra 123' && c.got.repeat === 'maestra 123', JSON.stringify(c));
  check('…and the new recovery key is shown', shownKey('RRRRR-SSSSS') && plainOps('create').length === 0 && !leaked());
  await show(null);
  sec.fields.clear(); sec.keys = 0;
}

// ======== Passwords: changing the password ========
status = { main: { exists: true, unlocked: true, slots: [{ type: 'password', id: 1 }] }, login: { unlocked: true } };
pwApp.set((s) => ({ ...s, status, phase: 'unlocked' }));
await show('settings');
await clickText(P('set.change'), () => shown(P('set.oldPassword')), -1);
check('Change password: three fields', shown(P('set.oldPassword')) && shown(P('create.password')) && shown(P('create.repeat')));
// the form's first field takes the keys when it opens: no click needed (VM test of the secret fields, D2)
check('Change password: the current password takes the keys at once', sec.keys > 0 && sec.fields.get(sec.keys) === '');
await type('vieja 123');
await press(P('create.password')); await type('nueva 456');
await press(P('create.repeat')); await type('nueva 456');
await clickText(P('save'), () => calls.requestSecret.some((c) => c.verb === 'vault.password-change'), -1);
await settle();
{
  const c = calls.requestSecret.find((x) => x.verb === 'vault.password-change');
  check('Save: the old one, the new one and the repeat as fields', !!c && c.got.old === 'vieja 123' && c.got.password === 'nueva 456' && c.got.repeat === 'nueva 456' && JSON.stringify(c.args) === '{}', JSON.stringify(c));
  check('no plain password-change, and every field is spent', plainOps('password-change').length === 0 && sec.fields.size === 0 && !leaked());
}

// ======== Mail: an account's password again ========
lord.appId = 'mail';
await show('mailpw');
check('Mail asks for the password in a secret field', sec.keys > 0);
await type('abcd efgh ijkl mnop');
await word('submit');
await settle();
{
  const c = calls.use[0];
  check('mail.auth: the handle, the account, the user, and that the spaces go (the provider shows it in groups)', !!c && c.verb === 'mail.auth' && c.got.password === 'abcd efgh ijkl mnop'
    && c.args.acct === 'ana-example' && c.args.user === 'ana@gmail.com' && c.args.strip === 'spaces' && /ana@gmail\.com$/.test(c.args.label) && c.types.every((x) => x === 'number'), JSON.stringify(c));
  check('the keyring and lord-maild were never given the password by Mail', calls.keyring.length === 0 && calls.mail.every((m) => m.op !== 'auth') && !leaked() && stage.closed === true);
}
// an account added with the provider's other one: one field, one use
{
  const n0 = calls.use.length;
  const davId = await mailAccounts.add({ kind: 'dav', name: 'Nube', url: 'https://dav.example.org', user: 'ana', cal: true, card: true });
  const k = lord.secret.add(); sec.fields.set(k, 'clave nube');
  const id = await mailAccounts.add({ kind: 'mail', name: 'ana@nube.example', email: 'ana@nube.example', user: 'ana' }, { handle: k, strip: false }, davId);
  const c = calls.use[n0];
  check('an account and its calendars: one mail.auth for both', calls.use.length === n0 + 1 && c.verb === 'mail.auth' && c.args.acct === id && c.args.alsoAcct === davId && c.args.alsoUser === 'ana' && !('strip' in c.args) && c.got.password === 'clave nube', JSON.stringify(c));
  check('the accounts were saved before the session signed them in, and Mail sent no password', mailCfg.accounts.some((a) => a.id === id) && mailCfg.accounts.some((a) => a.id === davId) && calls.keyring.length === 0 && calls.mail.every((m) => m.op !== 'auth'));
}
// lord-maild asks for a password: the session gives it the kept one; Mail reads nothing
{
  trackMailStatus();
  const n0 = calls.use.length;
  mailEvents.push({ id: 0, type: 'evt', data: { ev: 'need-auth', acct: 'ana-example' } }, { id: 0, type: 'evt', data: { ev: 'need-auth', acct: 'sin-clave' } });
  await wait(700);                          // the events are polled
  await settle();
  const got = calls.use.slice(n0).filter((x) => x.verb === 'mail.reauth');
  check('need-auth: mail.reauth for the account, no field', got.length === 2 && got[0].args.acct === 'ana-example' && got[0].args.user === 'ana@gmail.com' && !got[0].args.toAcct && got[0].types.length === 0, JSON.stringify(got));
  check('…Mail asked lord-maild nothing itself and read no keyring item', calls.mail.every((m) => m.op !== 'auth') && calls.keyring.every((r) => r.op !== 'get'));
  check('…an account with no kept password is marked as needing one', mailStatus.get().authFailed['sin-clave'] === true && !mailStatus.get().authFailed['ana-example']);
}
// the provider's other account, from the kept password: read and kept by the session
{
  const n0 = calls.use.length;
  let id2 = null, err = null;
  try { id2 = await mailAccounts.addLinked('ana-icloud', 'dav'); } catch (e) { err = e.code; }
  const c = calls.use.slice(n0).find((x) => x.verb === 'mail.reauth');
  check('a linked account: the session keeps the password for it too (toAcct), Mail reads none', !!id2 && !!c && c.args.acct === 'ana-icloud' && c.args.toAcct === id2 && !!c.args.toUser && calls.keyring.every((r) => r.op !== 'get'), JSON.stringify({ id2, err, c }));
}
check('Mail never read a password back from the keyring in this scene', calls.keyring.every((r) => r.op !== 'get') && !leaked());
process.exit(0);
