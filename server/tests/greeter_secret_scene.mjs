// greeter_secret_scene.mjs — a scene of tests/textfield_menu_test.mjs (not run by itself): the login screen's password
// field (themes/greeter/index.jsx) as a secret field (docs/TEXT-INPUT-SECRET.md), and as the ordinary field it must
// still be whenever a secret field can't be typed into: a bug here locks people out. lord.secret is a stand-in for
// server/src/secret/secfield.c (build/secfield-test), lord.greeter for lord-sessiond's side. Checked: the keys go to
// lord-server and the screen draws dots; Enter sends lord.greeter.login(user, handle), never a string; an empty
// password is a request too; a wrong password and a new showing leave a field that still takes the keys with no press
// of the mouse; lord-server closing the field (its time limit) is followed by a fresh one; and with no keyboard of this
// computer, with someone at the remote desktop, or with no field to be had, the field is an ordinary password field
// whose request is what it always was. Synthetic passwords only. Prints "ok <name>" or "FAIL <name> <detail>".
import './battery_settings_scene_stubs.js';
import greeterEn from '../../assets/locales/en/greeter.json';
import { settings } from '../../sdk/settings.js';

const { texts, parents, removed } = globalThis.__lordTest;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); };
const wait = (ms) => new Promise((res) => setTimeout(res, ms));
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);

const shellCatalog = lord.locale.catalog;
lord.locale.catalog = (lang, ns) => (lang === 'en' && ns === 'greeter' ? JSON.stringify(greeterEn) : shellCatalog(lang, ns));

// ---- lord-server's side ----
const sec = { fields: new Map(), next: 1, keys: 0, usable: true, none: false };
const tell = (handle, what) => globalThis.__lordSecret(handle, what, [...(sec.fields.get(handle) || '')].length);
lord.secret = {
  open: () => 0,
  add: () => { if (sec.none) return 0; const k = sec.next++; sec.fields.set(k, ''); return k; },
  focus: (k) => { if (!k) { sec.keys = 0; return true; } if (!sec.fields.has(k)) return false; sec.keys = k; return true; },
  close: (k) => { if (sec.keys === k) sec.keys = 0; return sec.fields.delete(k); },
  chars: (k) => [...(sec.fields.get(k) || '')].length,
  same: () => false, paste: () => false, caps: () => false, check: () => false,
  usable: () => sec.usable,
};
const type = async (s) => { for (const ch of s) { if (!sec.keys) return false; sec.fields.set(sec.keys, sec.fields.get(sec.keys) + ch); tell(sec.keys, 'change'); } await flush(); return true; };
const word = async (what) => { const k = sec.keys; if (what === 'cancel' || what === 'closed') { sec.fields.delete(k); sec.keys = 0; } tell(k, what); await flush(); };
const calls = { send: [], login: [] };
lord.greeter = {
  send: (json) => { calls.send.push(JSON.parse(json)); return true; },
  // lord-server reads the field and it is spent
  login: (user, k) => { const pass = k ? sec.fields.get(k) : ''; if (k) { sec.fields.delete(k); if (sec.keys === k) sec.keys = 0; } calls.login.push({ user, pass, arg: typeof k, k }); return true; },
};
lord.net = { interfaces: () => [] };
lord.fs = { ...(lord.fs || {}), read: () => { throw new Error('none'); }, exists: () => false, stat: () => null };

await import('../../themes/greeter/index.jsx');
await flush();
const notice = async (m) => { globalThis.__lordGreeter(JSON.stringify(m)); await flush(); };
const hello = { t: 'hello', mode: 'login', user: '', last: 'ana', host: 'pc', layouts: 'us', variants: '', lang: 'en_US.UTF-8',
  users: [{ name: 'ana', full: 'Ana', color: '', image: '', admin: true, open: false }, { name: 'beto', full: 'Beto', color: '', image: '', admin: false, open: false }] };
await notice(hello);
await wait(60);
await flush();

const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const nodes = (s) => [...texts].filter(([id, x]) => String(x) === s && inTree(id)).map(([id]) => id);
const shown = (s) => nodes(s).length > 0;
const anyText = (re) => [...texts].some(([id, x]) => inTree(id) && re.test(String(x)));
const key = async (name, chr = '') => { globalThis.__lordKey(0, 1, name, chr, (chr || name).toLowerCase(), 0); globalThis.__lordKey(0, 0, name, '', '', 0); await flush(); };
const dots = (n) => '•'.repeat(n);
const leaked = () => anyText(/clave|llave/);
const logins = () => calls.send.filter((m) => m.t === 'login');

// ======== a secret field: lord-server types, the screen draws ========
check('the screen shows the user and asks who is there', shown('Ana') && calls.send.some((m) => m.t === 'hello'));
check('the password field has the keys with no press of the mouse', sec.keys > 0 && sec.fields.size === 1, `keys ${sec.keys} fields ${sec.fields.size}`);
await type('clave 1');
check('seven characters: seven dots, nothing of the text', shown(dots(7)) && !leaked());
await key('x', 'x');
check('a key event of the screen types nothing into it', sec.fields.get(sec.keys) === 'clave 1' && shown(dots(7)));
const h1 = sec.keys;
await word('submit');
{
  const c = calls.login[0];
  check('Enter: lord.greeter.login is given the user and the handle', !!c && c.user === 'ana' && c.arg === 'number' && c.k === h1 && c.pass === 'clave 1', JSON.stringify(c));
  check('the request with the password as text was never sent', logins().length === 0 && !leaked());
}
check('a fresh field has the keys while the answer comes', sec.keys > 0 && sec.keys !== h1 && sec.fields.size === 1 && !shown(dots(7)));
await notice({ t: 'fail', wait: 0 });
check('a wrong password: said, and the field takes the keys as before', shown(greeterEn.wrong) && sec.keys > 0, `keys ${sec.keys}`);
await type('clave 2');
check('typing again clears the message', shown(dots(7)) && !shown(greeterEn.wrong));
await word('cancel');
check('Escape empties it and the keys stay', sec.keys > 0 && !shown(dots(7)), `keys ${sec.keys}`);
// an account without a password (the live system's): Enter with nothing typed is a request too
const before = calls.login.length;
await word('submit');
{
  const c = calls.login[before];
  check('Enter with nothing typed: a request with no field (an empty password)', !!c && c.user === 'ana' && c.pass === '' && logins().length === 0, JSON.stringify(c));
}
await notice({ t: 'fail', wait: 3 });
check('…and the wait is said', anyText(/3/) && sec.keys > 0);
// lord-server closes the field under it (its time limit): a fresh one takes the keys, no mouse
await type('clave');
const hOld = sec.keys;
await word('closed');
await wait(30);
await flush();
check('closed by lord-server: a fresh field has the keys', sec.keys > 0 && sec.keys !== hOld && sec.fields.size === 1 && !shown(dots(5)), `keys ${sec.keys} fields ${sec.fields.size}`);
// every field closed at once (the screen left the monitor), then shown again for a lock
for (const k of [...sec.fields.keys()]) { sec.fields.delete(k); sec.keys = 0; tell(k, 'closed'); }
await wait(30);
// a layout picked in the menu at an earlier showing (the second of the computer's): not carried to this one (VM test D6)
await notice({ ...hello, layouts: 'us,es', variants: ',' });
settings.set({ keyboardIndex: 1 });
await flush();
await notice({ t: 'mode', mode: 'lock', user: 'beto', dark: 0, off: 0, sleep: 0, sleepLeft: 0 });
check('shown again: the computer\'s first keyboard layout, not one picked at an earlier showing', (settings.get().keyboardIndex || 0) === 0, `index ${settings.get().keyboardIndex}`);
await notice({ ...hello, mode: 'lock', user: 'beto' });
await wait(60);
await flush();
check('shown again for a lock: the locked user, and the field has the keys', shown('Beto') && shown(greeterEn.locked) && sec.keys > 0 && sec.fields.size === 1, `keys ${sec.keys} fields ${sec.fields.size}`);
await type('llave 9');
await word('submit');
{
  const c = calls.login[calls.login.length - 1];
  check('unlocking sends the locked user and the handle', !!c && c.user === 'beto' && c.pass === 'llave 9' && c.arg === 'number' && logins().length === 0, JSON.stringify(c));
}
await notice({ t: 'ok' });

// ======== no secret field can be typed into: the ordinary field, and the request it always sent ========
await notice({ t: 'mode', mode: 'login', user: '', dark: 0, off: 0, sleep: 0, sleepLeft: 0 });
await notice(hello);
await wait(60);
check('back at the login screen with a secret field', sec.keys > 0);
await type('cla');
sec.usable = false;                         // someone connected to the remote desktop: their keys never reach a secret field
await wait(1200);                           // the screen asks again every second
await flush();
check('within a second the field is an ordinary one, and what was typed natively is gone', sec.fields.size === 0 && sec.keys === 0 && !shown(dots(3)));
for (const ch of 'clave') await key(ch, ch);
check('the keys are the screen\'s own now, with no press of the mouse: five dots', shown(dots(5)) && !leaked());
let n0 = calls.login.length;
await key('Enter');
{
  const m = logins()[0];
  check('Enter sends what it always sent', !!m && m.user === 'ana' && m.pass === 'clave', JSON.stringify(m));
  check('…and no handle native is called', calls.login.length === n0);
}
await notice({ t: 'fail', wait: 0 });
check('a wrong password empties it', !shown(dots(5)) && shown(greeterEn.wrong));
for (const ch of 'ab') await key(ch, ch);
check('…and it is typed again', shown(dots(2)));
await key('Escape');

// ======== back to a secret field (the remote viewer left; the same as the on-screen keyboard closing) ========
// (VM test of sf2) the secret field mounted with the keys, then usePassword closed its field for the new kind without a
// notice: the keys stayed with a closed field and the login screen took no key, no Enter and no click
sec.usable = true;
await wait(1200);
await flush();
check('a secret field again, with the keys, no press of the mouse', sec.keys > 0 && sec.fields.has(sec.keys) && sec.fields.size === 1, `keys ${sec.keys} fields ${sec.fields.size}`);
await type('cl');
check('…and it is typed into: two dots', shown(dots(2)), `keys ${sec.keys}`);
await word('submit');
{
  const c = calls.login[calls.login.length - 1];
  check('…and Enter sends the handle', calls.login.length === n0 + 1 && !!c && c.pass === 'cl' && c.arg === 'number', JSON.stringify(c));
}
await notice({ t: 'fail', wait: 0 });
await wait(30);
sec.usable = false;
await wait(1200);
await flush();

// ======== a keyboard of this computer again, but lord-server has no field to give ========
sec.usable = true;
sec.none = true;
await wait(1200);
await flush();
check('no field to be had: the field is an ordinary one, with the keys', sec.fields.size === 0 && sec.keys === 0);
for (const ch of 'clave') await key(ch, ch);
check('the password can be typed all the same', shown(dots(5)), `fields ${sec.fields.size}`);
n0 = calls.login.length;
const sentBefore = logins().length;
await key('Enter');
check('…and sent as text', logins().length === sentBefore + 1 && logins()[sentBefore].pass === 'clave' && calls.login.length === n0);
process.exit(0);
