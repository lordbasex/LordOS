// android_adb_hands_scene.mjs — the scene of `node tests/menubar_test.mjs android_adb_hands_scene.mjs` (docs/ANDROID-ADB.md):
// Settings → Android → Debugging (adb), the real page over a stub Android and a stub admin helper. Hidden when lord-droid
// doesn't have it; an AI agent's click asks nothing of root at any level; the person's click makes sure adb is installed
// and Android is up, then asks for the password, and nothing is sent before it is given; while it is on the person turns
// it off without a password, an agent can't. Prints "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import { t } from '../../sdk/i18n.js';
import { codeError, errorText } from '../../sdk/errors.js';
import { refreshAndroidSys } from '../../sdk/androidsys.js';
import { AndroidSettings } from '../../apps/settings/Android.jsx';

const { texts, removed, parents } = globalThis.__lordTest;
const h = React.createElement;
const flush = async (ms = 10) => { for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, ms)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
let agent = false;
lord.hands = { injecting: () => agent, agentOpen: () => true, refuseInput: () => {} };
const root = { adb: false, supported: false, pkg: false };
const asked = [];
let id = 0;
const answer = (word, kind = 'OK') => { const k = ++id; setTimeout(() => globalThis.__lordAdmin(k, kind, word), 0); return k; };
lord.android = {
  state: () => ({ installed: true, images: true, running: true, frozen: false, ready: true, memoryMiB: 900, tasks: 1, adb: root.adb, adbSupported: root.supported }),
  adbOn: (k) => {
    const pass = sec.fields.get(k);
    sec.fields.delete(k);
    asked.push('adbOn');
    if (pass !== 'right') return answer('users.wrongPassword', 'ERR');
    root.adb = true;
    return answer('android.adbOn');
  },
  adbOff: () => { asked.push('adbOff'); root.adb = false; return answer('android.adbOff'); },
};
lord.pkg = { ...(lord.pkg || {}), info: (n) => (n === 'adb' && root.pkg ? { name: n, installed: '1:34' } : { name: n, installed: null }) };
lord.admin = { available: () => true, request: (a, arg) => { asked.push(`${a} ${arg}`.trim()); if (a === 'pkg-install') root.pkg = true; return answer(''); } };
// the secret field (server/src/secret/secfield.c), without its text: only the native reads it
const sec = { fields: new Map(), next: 1, keys: 0 };
lord.secret = {
  add: () => { const k = sec.next++; sec.fields.set(k, ''); return k; },
  focus: (k) => { if (!k) { sec.keys = 0; return true; } if (!sec.fields.has(k)) return false; sec.keys = k; return true; },
  close: (k) => { if (sec.keys === k) sec.keys = 0; return sec.fields.delete(k); },
  chars: (k) => (sec.fields.get(k) || '').length, same: () => false, check: () => false, paste: () => false, caps: () => false, usable: () => true,
};
const type = async (s) => {
  const tell = (what) => globalThis.__lordSecret(sec.keys, what, sec.fields.get(sec.keys).length);
  for (const ch of s) { if (!sec.keys) return; sec.fields.set(sec.keys, sec.fields.get(sec.keys) + ch); tell('change'); }
  await flush();
  tell('submit');
  await flush(300);
};
refreshAndroidSys();
let top = null;
rt.render(h(rt.View, { ref: (n) => { top = n; } }, h(AndroidSettings)));
await flush();
const inTree = (k) => { for (let n = k; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const find = (label, role) => {
  let seen = false, found = null;
  (function walk(n, d) {
    if (!n || d > 300 || found) return;
    if (n.type === 'raw' && n.text === label && inTree(n.id)) seen = true;
    if (seen && (!role || (n.props && n.props.accessibilityRole === role))) { found = n; return; }
    for (let c = n.first; c; c = c.next) walk(c, d + 1);
  })(top, 0);
  return found;
};
const click = async (n, asAgent = false) => {
  agent = asAgent;
  try { __lordEvent('down', n.id, 1, 1, 0); __lordEvent('up', n.id, 1, 1, 0); } finally { agent = false; }
  await flush(700);
};
const sw = () => find(t('android.adb.title'), 'switch');
const settled = async () => { for (let i = 0; i < 40 && sw()?.props.accessibilityState?.checked && !find(t('passwords.polkit.typeHere')); i++) await flush(100); };
const mine = () => asked.filter((a) => !a.startsWith('android-') && !a.startsWith('net'));
check('hidden with a lord-droid that has no adb', !find(t('android.adb.title')));
root.supported = true;
refreshAndroidSys();
await flush();
check('the switch is on the page, off, never an agent\'s', sw()?.props.handsDeny === 'never' && sw().props.accessibilityState?.checked === false);
check('the warning is said before it is turned on', !!find(t('android.adb.warning')));
if (sw()) {
  await click(sw(), true);
  check('an agent\'s click asks for nothing', !mine().length && !find(t('passwords.polkit.typeHere')), JSON.stringify(asked));
  await click(sw());
  await settled();
  check('the person\'s: adb is installed first, then the password is asked for', mine().join() === 'pkg-install adb' && !!find(t('passwords.polkit.typeHere')), JSON.stringify(asked));
  check('and nothing is turned on before it', !root.adb);
  await click(sw());
  check('the switch again: the question is put away, nothing asked of root', !find(t('passwords.polkit.typeHere')) && sw()?.props.accessibilityState?.checked === false && mine().length === 1, JSON.stringify(asked));
  await click(sw());
  await settled();
  const wrong = errorText(codeError('users.wrongPassword'));
  await type('no');
  check('a wrong password: said, and asked again', !root.adb && !!find(wrong) && !!find(t('passwords.polkit.typeHere')), JSON.stringify(asked));
  await type('right');
  check('the right one: on, the question and the error gone', root.adb && sw()?.props.accessibilityState?.checked === true && !find(t('passwords.polkit.typeHere')) && !find(wrong), JSON.stringify([asked, !!find(wrong)]));
  await click(sw(), true);
  check('an agent can\'t turn it off either', root.adb, JSON.stringify(asked));
  await click(sw());
  check('the person turns it off, without a password', !root.adb && mine().pop() === 'adbOff', JSON.stringify(asked));
}
rt.render(null);
await flush();
process.exit(0);
