// secret_fields_scene.mjs — a scene of tests/textfield_menu_test.mjs (not run by itself): the password fields that
// moved to secret fields (docs/TEXT-INPUT-SECRET.md): Settings → Users (change password, a new user), the keyring's
// unlock prompt and Backups' passphrase. lord.secret here is a stand-in for server/src/secret/secfield.c (tested by
// build/secfield-test): it keeps what the "keyboard" typed where the scene, as lord-server, can see it, and tells the
// shell only a handle, a word and a count. Checked: the shell draws dots from the count; the natives that use a
// password are given handles, never a string; the old string natives are not called; the repeat is compared natively;
// Tab, Escape, the menu's Paste, Caps Lock; and when a secret field can't be typed into, the fields are ordinary
// password fields that send what they sent before. Synthetic passwords only. Prints "ok <name>" or "FAIL <name> <detail>".
import './battery_settings_scene_stubs.js';
import React from 'react';
import * as rt from '@lordos/runtime';
import { enableShellLayers } from '../../sdk/layers.js';
import { AppHost, textFocusBox } from '../../sdk/components.jsx';
import { registerBuiltinApp, wm } from '../../sdk/windows.js';
import { KeyringPrompt, askKeyringUnlock } from '../../sdk/vault.js';
import { refreshPasswordKind } from '../../sdk/passwordfield.jsx';
import { UsersSettings } from '../../apps/settings/Users.jsx';
import Backup from '../../apps/backup/index.jsx';
import settingsEn from '../../assets/locales/en/settings.json';
import backupEn from '../../assets/locales/en/backup.json';
import passwordsEn from '../../assets/locales/en/passwords.json';

const { texts, parents, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); };
const wait = (ms) => new Promise((res) => setTimeout(res, ms));
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);

const shellCatalog = lord.locale.catalog;
const CAT = { settings: settingsEn, backup: backupEn, passwords: passwordsEn };
lord.locale.catalog = (lang, ns) => (lang === 'en' && CAT[ns] ? JSON.stringify(CAT[ns]) : shellCatalog(lang, ns));
const S = (k) => settingsEn[`users.${k}`];

// ---- lord-server's side, as the scene plays it ----
const sec = { fields: new Map(), next: 1, keys: 0, usable: true, caps: false, clip: '', refuse: false };
const tell = (handle, what) => globalThis.__lordSecret(handle, what, [...(sec.fields.get(handle) || '')].length);
lord.secret = {
  open: () => { for (const k of [...sec.fields.keys()]) { sec.fields.delete(k); tell(k, 'closed'); } const k = sec.next++; sec.fields.set(k, ''); sec.keys = k; return k; },
  add: () => { if (sec.fields.size >= 4) return 0; const k = sec.next++; sec.fields.set(k, ''); return k; },
  focus: (k) => { if (!k) { sec.keys = 0; return true; } if (sec.refuse) throw new Error('hands.refused'); if (!sec.fields.has(k)) return false; sec.keys = k; return true; },
  close: (k) => { if (sec.keys === k) sec.keys = 0; return sec.fields.delete(k); },
  chars: (k) => [...(sec.fields.get(k) || '')].length,
  same: (a, b) => a !== b && sec.fields.has(a) && sec.fields.has(b) && sec.fields.get(a) === sec.fields.get(b),
  paste: (k) => { if (!sec.fields.has(k) || !sec.clip) return false; sec.fields.set(k, sec.fields.get(k) + sec.clip); tell(k, 'change'); return true; },
  caps: () => sec.caps,
  usable: () => sec.usable,
};
// this computer's keyboard while a secret field has the keys: nothing of it is a key event of the shell's
const type = async (s) => { for (const ch of s) { if (!sec.keys) return false; sec.fields.set(sec.keys, sec.fields.get(sec.keys) + ch); tell(sec.keys, 'change'); } await flush(); return true; };
const back = async () => { const k = sec.keys; sec.fields.set(k, [...sec.fields.get(k)].slice(0, -1).join('')); tell(k, 'change'); await flush(); };
const word = async (what) => { const k = sec.keys; if (what === 'cancel') { sec.fields.delete(k); sec.keys = 0; } tell(k, what); await flush(); };
// a native that uses fields: what they held, and they are spent
const spend = (...ks) => ks.map((k) => { const v = k ? sec.fields.get(k) : undefined; if (k) { sec.fields.delete(k); if (sec.keys === k) sec.keys = 0; } return v; });

const calls = { setPassword: [], create: [], request: [], vaultRequest: [], unlockLogin: [], unlock: [], unlockSecret: [] };
let nextId = 100;
lord.users = {
  list: () => ({ users: [{ name: 'ana', full: 'Ana', self: true, admin: true }, { name: 'beto', full: 'Beto', self: false, admin: false }], autologin: '' }),
  setPassword: (name, a, b, c) => { const same = lord.secret.same(a, b); const [pass, rep, cur] = spend(a, b, c); calls.setPassword.push({ name, pass, rep, cur, args: [typeof a, typeof b, typeof c] }); return same && pass ? ++nextId : 0; },
  create: (name, full, a, b, admin) => { const same = lord.secret.same(a, b); const [pass, rep] = spend(a, b); calls.create.push({ name, full, pass, rep, admin, args: [typeof a, typeof b] }); return same && pass ? ++nextId : 0; },
};
lord.admin = { available: () => true, request: (action, arg) => { calls.request.push({ action, arg }); return ++nextId; } };
lord.remote = { status: () => ({ config: '', status: '', installed: false }) };
lord.system = { ...(lord.system || {}), info: () => ({ admin: true, user: 'ana', version: 'test' }) };
const replies = [];
lord.vault = {
  available: () => true, pending: () => 0,
  request: (json) => { calls.vaultRequest.push(json); const id = ++nextId; replies.push({ id, kind: 'rep', data: {} }); return id; },
  unlockLogin: (k) => { const [pass] = spend(k); calls.unlockLogin.push({ pass, arg: typeof k }); if (!pass) return 0; const id = ++nextId; replies.push({ id, kind: 'rep', vault: 3, data: pass === 'llave buena' ? { error: 'forged' } : {} }, { id, kind: 'rep', vault: 0, data: pass === 'llave buena' ? {} : { error: 'wrong' } }); return id; },      // another vault's answer first: nobody's
  poll: () => (replies.length ? replies.splice(0) : null),      // a list, as server/src/ui/vaultch.c gives it
  promptDone: () => true,
};
// Backups' only job, with a destination that was asked to be encrypted and has no passphrase yet
const BAT = { job: '00000000', dest: '3f0a91c2' };
const bstat = (d) => ({ state: 'idle', dest: '', destAvailable: true, destEncrypted: false, locked: false, last: {}, progress: {}, restore: {}, unlock: {}, rev: 1, off: false, settings: 'ok', now: [], choices: [],
  jobs: [{ id: BAT.job, dests: [{ id: BAT.dest, state: 'locked', why: '', available: true, checking: false, free: 1, total: 2, encrypted: false, locked: true, unreadable: false, sameDisk: false, next: 0, lastOk: 0, seen: 0, late: false, count: 0, oldest: 0, progress: null, last: null, unlock: null, check: null, ...d }] }] });
let bst = bstat({});
let bcfg = { version: 1, rev: 1, pauseOnBattery: true, off: false, jobs: [{ id: BAT.job, name: '', icon: 'home', sources: [''], exclude: [], dests: [{ id: BAT.dest, path: '/media/u/USB', include: null, interval: 'hourly', at: null, encrypt: true }] }] };
lord.backup = {
  status: () => bst, config: () => JSON.parse(JSON.stringify(bcfg)), configure: (c) => { bcfg = { ...bcfg, ...c }; }, list: () => [],
  unlock: (pass, create) => { calls.unlock.push({ pass, create }); return true; },
  unlockSecret: (a, b, create, at) => { const same = !b || lord.secret.same(a, b); const [pass, rep] = spend(a, b); calls.unlockSecret.push({ pass, rep, create, at, args: [typeof a, typeof b] }); return same ? true : false; },
};

// ---- the scene: Settings → Users in a window, Backups' settings, and the keyring's prompt over them ----
registerBuiltinApp({ id: 'demo', Component: () => h(rt.View, { lordWin: 'demo', style: { width: 980 } }, h(UsersSettings), h(Backup)) });
wm.open('demo');
enableShellLayers();
rt.render(h(rt.View, { style: { width: 980, height: 900 } }, h(AppHost, { id: 'demo', focused: true }), h(KeyringPrompt)));
await flush();
await wait(80);
await flush();

const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const nodes = (s) => [...texts].filter(([id, x]) => String(x) === s && inTree(id)).map(([id]) => id);
const shown = (s) => nodes(s).length > 0;
const anyText = (re) => [...texts].some(([id, x]) => inTree(id) && re.test(String(x)));
const click = async (id) => { __lordEvent('down', id, 2, 2, 0); __lordEvent('up', id, 2, 2, 0); await flush(); };
const clickText = async (s, done, k = 0) => { const all = nodes(s); let n = all[k < 0 ? all.length + k : k]; for (let i = 0; n && i < 6 && !done(); i++, n = parents.get(n)) await click(n); };
const key = async (name, chr = '') => { globalThis.__lordKey(0, 1, name, chr, (chr || name).toLowerCase(), 0); globalThis.__lordKey(0, 0, name, '', '', 0); await flush(); };
// a press on a plain text field (its placeholder): until a field has the keys
const pressField = async (s, k = -1) => { let n = 0; await clickText(s, () => n++ > 0 && !!textFocusBox(), k); };
const dots = (n) => '•'.repeat(n);
// nothing typed in this scene may ever be a text of the tree (the synthetic passwords all hold one of these words)
const leaked = () => anyText(/vieja|nueva|llave|frase/);

// ======== Settings → Users: the person's own password ========
check('the page shows the three password fields', shown(S('current')) && shown(S('newPassword')) && shown(S('repeat')));
check('no secret field is open before one is touched', sec.fields.size === 0 && sec.keys === 0);
await clickText(S('current'), () => sec.keys > 0, -1);
const hCur = sec.keys;
check('a press on Current password: lord-server types into a field of its own', hCur > 0 && sec.fields.size === 1);
{
  const b = textFocusBox();
  check('it is a password field to an AI agent and to captures (secure, protected, no text)', !!b && b.props.accessibilityState?.secure === true && b.props.protected === true
    && b.props.accessibilityValue === undefined && b.props.handsSetValue === undefined);
}
await type('vieja 1');
check('seven characters: seven dots', shown(dots(7)) && !leaked());
await back();
check('Backspace: six dots', shown(dots(6)) && !shown(dots(7)));
await type('1');
// a key event of the shell's own (the stub's __lordKey) changes nothing: the field's keys never come that way
await key('x', 'x');
check('a key event of the shell types nothing into it', sec.fields.get(hCur) === 'vieja 1' && shown(dots(7)));
// Caps Lock: the hint, from what lord-server says
sec.caps = true; tell(hCur, 'change'); await flush();
check('Caps Lock on: the hint', shown('⇪'));
sec.caps = false; tell(hCur, 'change'); await flush();
check('Caps Lock off: no hint', !shown('⇪'));
// Tab: the next control of the window
await word('tab');
const hNew = sec.keys;
check('Tab moves the keys to New password', hNew > 0 && hNew !== hCur && sec.fields.size === 2);
await type('nueva 22');
await word('tab');
const hRep = sec.keys;
check('Tab again: Repeat password', hRep > 0 && hRep !== hNew && sec.fields.size === 3);
await type('nueva 2');
check('the repeat differs: said, from lord-server\'s yes or no', shown(S('mismatch')));
await type('2');
check('the repeat is the same: no message', !shown(S('mismatch')) && !leaked());
await word('backtab');
check('Shift+Tab goes back', sec.keys === hNew);
// the menu's Paste: lord-server's own copy of what was copied
sec.clip = 'X';
{
  const box = textFocusBox();
  globalThis.__lordEvent('down', box.id, 3, 3, 2); globalThis.__lordEvent('up', box.id, 3, 3, 2);
  await flush();
  check('the field\'s menu has Paste and nothing that needs the text', shown('Paste') && !shown('Copy') && !shown('Cut') && !shown('Select All'));
  await click(parents.get(nodes('Paste')[0]));
  check('Paste adds lord-server\'s copy, not through the shell', sec.fields.get(hNew) === 'nueva 22X' && shown(S('mismatch')));
  await back();
}
// a click elsewhere: the keyboard is everyone's again, the fields keep what they hold
await clickText(S('you') ? `Ana · ${S('you')}` : 'Ana', () => sec.keys === 0);
check('a press elsewhere gives the keyboard back; the fields stay', sec.keys === 0 && sec.fields.size === 3 && shown(dots(8)));
// Change password
await clickText(S('changePassword'), () => calls.setPassword.length > 0, -1);
{
  const c = calls.setPassword[0];
  check('Change password: lord.users.setPassword is given the three handles', !!c && c.name === 'ana' && c.args.join() === 'number,number,number', JSON.stringify(c && c.args));
  check('…which held the new password, its repeat and the current one', !!c && c.pass === 'nueva 22' && c.rep === 'nueva 22' && c.cur === 'vieja 1');
  check('no request with a password was built in JavaScript', calls.request.every((r) => r.action !== 'user-passwd'));
  check('the fields are spent and drawn empty', sec.fields.size === 0 && !anyText(/^•+$/));
  globalThis.__lordAdmin(nextId, 'OK', 'users.unchanged');
  await flush();
  check('the helper\'s answer arrives as any other', shown(S('passwordChanged')));
}
// Escape: emptied, and the field keeps the keys
await clickText(S('newPassword'), () => sec.keys > 0, -1);
await type('nueva 3');
const before = sec.keys;
await word('cancel');
check('Escape empties the field and it keeps the keys', sec.keys > 0 && sec.keys !== before && sec.fields.get(sec.keys) === '' && !anyText(/^•+$/));
// taking the keyboard is the person's: refused while an AI agent's input came last
await clickText('Ana', () => sec.keys === 0, 0);
sec.refuse = true;
await pressField(S('current'));
check('refused to an agent\'s input: no field takes the keyboard', sec.keys === 0);
sec.refuse = false;

// ======== another account's password: no current password ========
await clickText('Beto', () => !shown(S('current')));
check('another account: no Current password field', !shown(S('current')) && shown(S('newPassword')));
await clickText(S('newPassword'), () => sec.keys > 0, -1);
await type('nueva beto');
await word('tab');
await type('nueva beto');
await clickText(S('changePassword'), () => calls.setPassword.length > 1, -1);
{
  const c = calls.setPassword[1];
  check('an administrator changing another account sends no current password', !!c && c.name === 'beto' && c.pass === 'nueva beto' && c.cur === undefined);
  globalThis.__lordAdmin(nextId, 'ERR', 'users.failed');
  await flush();
}

// ======== a new user ========
await clickText(S('add'), () => shown(S('create')));
await pressField(S('fullName'));
for (const ch of 'Carla') await key(ch, ch);
check('the plain fields of the form are still the shell\'s', shown('Carla') && shown('carla'));
await clickText(S('password'), () => sec.keys > 0, -1);
check('from a text field to a password field: lord-server takes the keys', sec.keys > 0);
await type('nueva carla');
await word('tab');
check('Tab from Password goes to Repeat password', sec.fields.size === 2 && sec.keys > 0 && sec.fields.get(sec.keys) === '');
await type('nueva carlo');
check('the repeat differs: Create user says why', shown(S('mismatch')));
await back(); await type('a');
await word('submit');
{
  const c = calls.create[0];
  check('Enter in the repeat creates the user from the two handles', !!c && c.name === 'carla' && c.full === 'Carla' && c.pass === 'nueva carla' && c.rep === 'nueva carla' && c.admin === false && c.args.join() === 'number,number');
  check('no user-add request was built in JavaScript', calls.request.every((r) => r.action !== 'user-add'));
  globalThis.__lordAdmin(nextId, 'OK', 'users.unchanged');
  await flush();
}
check('nothing typed was ever a text of the shell', !leaked());

// ======== the keyring's unlock prompt ========
const asked = askKeyringUnlock();
let answer = null;
asked.then((ok) => { answer = ok; });
await flush(); await wait(30); await flush();
check('the prompt is up and its field has the keys at once', shown(passwordsEn['keyring.title']) && sec.keys > 0);
await type('llave mala');
await word('submit');
await wait(60); await flush();
check('a wrong password: lord.vault.unlockLogin got the handle, the prompt says so and stays', calls.unlockLogin.length === 1 && calls.unlockLogin[0].pass === 'llave mala'
  && calls.unlockLogin[0].arg === 'number' && shown(passwordsEn['keyring.wrong']) && answer === null);
check('the field is empty and has the keys again', sec.keys > 0 && sec.fields.get(sec.keys) === '' && !anyText(/^•+$/));
await type('llave buena');
await clickText(passwordsEn['keyring.unlock'], () => calls.unlockLogin.length > 1);
await wait(60); await flush();
check('the right one: unlocked, the prompt gone', calls.unlockLogin.length === 2 && answer === true && !shown(passwordsEn['keyring.title']));
check('no unlock request with a password was built in JavaScript', calls.vaultRequest.length === 0 && !leaked());
check('the prompt\'s field is closed with it', sec.fields.size === 0 && sec.keys === 0);

// ======== Backups: turning encryption on (the passphrase twice), then unlocking ========
globalThis.__lordBackup(bst);             // (the store read lord.backup when the SDK loaded, before this stub)
await flush();
await clickText(backupEn['card.passphrase'], () => shown(backupEn['pass.new']));
check('Backups asks for the passphrase twice', shown(backupEn['pass.new']) && shown(backupEn['pass.again']));
await clickText(backupEn['pass.new'], () => sec.keys > 0);
await type('frase 1');
await clickText(backupEn['protect.turnOn'], () => shown(backupEn['pass.short']));
check('shorter than 8 characters: refused from the count alone', shown(backupEn['pass.short']) && calls.unlockSecret.length === 0);
await clickText(dots(7), () => sec.keys > 0);
await type('234');
await clickText(backupEn['pass.again'], () => sec.fields.size === 2 && sec.fields.get(sec.keys) === '');
await type('frase 1235');
await clickText(backupEn['protect.turnOn'], () => shown(backupEn['pass.mismatch']));
check('the repeat differs: refused, nothing sent', shown(backupEn['pass.mismatch']) && calls.unlockSecret.length === 0);
await clickText(dots(10), () => sec.keys > 0, -1);
await back(); await type('4');
await word('submit');
{
  const c = calls.unlockSecret[0];
  check('Turn On: lord.backup.unlockSecret is given the two handles', !!c && c.pass === 'frase 1234' && c.rep === 'frase 1234' && c.create === true && JSON.stringify(c.at) === JSON.stringify(BAT) && c.args.join() === 'number,number');
}
bst = bstat({ encrypted: true });
globalThis.__lordBackup(bst);
await flush();
check('a locked destination: one passphrase field and Unlock', shown(backupEn['protect.unlock']) && shown(backupEn['pass.ask']) && !shown(backupEn['pass.again']));
await clickText(backupEn['pass.ask'], () => sec.keys > 0);
await type('frase 1234');
await clickText(backupEn['protect.unlock'], () => calls.unlockSecret.length > 1);
{
  const c = calls.unlockSecret[1];
  check('Unlock: the handle, no repeat', !!c && c.pass === 'frase 1234' && c.rep === undefined && c.create === false && JSON.stringify(c.at) === JSON.stringify(BAT));
  check('lord.backup.unlock was never given a string', calls.unlock.length === 0 && !leaked());
}

// ======== someone connects to the remote desktop with the caret in a password field (#364) ========
// a viewer's keys never reach a secret field: the field they find with the caret must take them without a press
await clickText('Ana', () => shown(S('current')), 0);
await clickText(S('current'), () => sec.keys > 0, -1);
await type('vieja');
check('typed here before anybody connects: a secret field with the keys', sec.keys > 0 && shown(dots(5)));
sec.usable = false;
await wait(1200);
await flush();
check('a viewer connects: the secret field is wiped and closed', sec.fields.size === 0 && sec.keys === 0 && !shown(dots(5)));
for (const ch of 'nueva') await key(ch, ch);
check('…and the viewer\'s keys go into the field that had the caret, with no press', sec.keys === 0 && shown(dots(5)));
sec.usable = true;
await wait(1200);
await flush();
check('they disconnect: what was typed stays', shown(dots(5)));
await key('Escape');
for (let i = 0; i < 5; i++) await key('Backspace');

// ======== when a secret field can't be typed into: ordinary password fields, as before ========
sec.usable = false;
refreshPasswordKind();
await flush();
check('nobody at this computer\'s keyboard: every secret field is closed', sec.fields.size === 0 && sec.keys === 0);
if (!shown(S('current'))) await clickText('Ana', () => shown(S('current')), 0);
await pressField(S('current'));
for (const ch of 'vieja') await key(ch, ch);
check('the field is an ordinary password field: lord-server types nothing, the shell draws its dots', sec.keys === 0 && sec.fields.size === 0 && shown(dots(5)));
await pressField(S('newPassword'));
for (const ch of 'nueva') await key(ch, ch);
await pressField(S('repeat'));
for (const ch of 'nuevo') await key(ch, ch);
check('the repeat differs: said', shown(S('mismatch')));
await key('Backspace'); await key('a', 'a');
const sentBefore = calls.setPassword.length;
await clickText(S('changePassword'), () => calls.request.some((r) => r.action === 'user-passwd'), -1);
{
  const r = calls.request.find((x) => x.action === 'user-passwd');
  check('Change password sends what it sent before', !!r && r.arg === 'ana\nnueva\nvieja', JSON.stringify(r));
  check('…and no handle native is called', calls.setPassword.length === sentBefore);
}
process.exit(0);
