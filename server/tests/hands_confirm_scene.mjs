// hands_confirm_scene.mjs — a scene of tests/textfield_menu_test.mjs (not run by itself): Hands' password prompt
// (sdk/hands.jsx HandsConfirm) closing by itself is said where the change was asked for (VM test of the secret fields,
// D1). lord.secret and lord.hands are stand-ins. Checked: the field closed by lord-server (its five minutes, the lock)
// and the change forgotten after its five minutes each leave { result: 'closed' } for Settings → AI → Hands, with the
// change cancelled; Cancel, Escape and a password taken leave nothing to say. Synthetic passwords only.
import './battery_settings_scene_stubs.js';
import React from 'react';
import * as rt from '@lordos/runtime';
import '@lordos/sdk';
import { HandsConfirm, handsConfirmResult, refreshHands } from '../../sdk/hands.jsx';
import handsEn from '../../assets/locales/en/hands.json';

const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);

const sec = { fields: new Map(), next: 1 };
const tell = (handle, what) => globalThis.__lordSecret(handle, what, [...(sec.fields.get(handle) || '')].length);
lord.secret = {
  open: () => { const k = sec.next++; sec.fields.set(k, ''); return k; },
  close: (k) => sec.fields.delete(k),
  chars: (k) => [...(sec.fields.get(k) || '')].length,
  usable: () => true, caps: () => false, paste: () => false,
};
const open = () => [...sec.fields.keys()].pop() || 0;
const type = async (s) => { const k = open(); for (const ch of s) { sec.fields.set(k, sec.fields.get(k) + ch); tell(k, 'change'); } await flush(); };

const LEVELS = { other: 'approve', claude: 'approve', alma: 'readonly' };
let pending = null;
const calls = { cancel: 0, password: 0 };
lord.hands = new Proxy({
  serve: () => true,
  status: () => ({ on: false, qa: false, allow: [], clients: [], events: 0, persist: { on: false, lockable: true, levels: LEVELS, pending } }),
  confirmCancel: () => { calls.cancel++; pending = null; },
  confirmPassword: (k) => { calls.password++; sec.fields.delete(k); return true; },
}, { get: (o, k) => (k in o ? o[k] : () => undefined) });

rt.render(h(rt.View, { style: { width: 1200, height: 900 } }, h(HandsConfirm)));
const ask = async (left = 290) => { pending = { on: true, levels: LEVELS, left }; handsConfirmResult.set(null); refreshHands(); await flush(); };
const isClosed = () => { const r = handsConfirmResult.get(); return !!(r && typeof r === 'object' && r.result === 'closed'); };

check('the text says why and what to do', /five minutes/.test(handsEn['settings.confirmClosed'] || '') && /OK/.test(handsEn['settings.confirmClosed']));

// the field closed by lord-server (its time limit, the lock): the change is cancelled and that is said
await ask();
check('the prompt opens a secret field', open() > 0);
await type('ab');
{ const k = open(); sec.fields.delete(k); tell(k, 'closed'); await flush(); }
check('field closed by lord-server: the change cancelled', calls.cancel === 1 && pending === null);
check('…and Settings is told it closed by itself', isClosed(), JSON.stringify(handsConfirmResult.get()));

// the change forgotten after its five minutes (lord-server's status has no pending any more)
await ask(4);
pending = null; refreshHands(); await flush();
check('the change ran out with the prompt open: said', isClosed(), JSON.stringify(handsConfirmResult.get()));

// the person's Escape: nothing to say
await ask();
{ const k = open(); sec.fields.delete(k); tell(k, 'cancel'); await flush(); }
check('Escape: cancelled, nothing said', pending === null && !isClosed(), JSON.stringify(handsConfirmResult.get()));

// a password taken and answered yes with the change about to run out: nothing to say
await ask(4);
await type('cd');
{ const k = open(); tell(k, 'submit'); await flush(); }
check('Enter sends the field', calls.password === 1);
globalThis.__lordHandsEvent(JSON.stringify({ t: 'confirm', result: 'ok' }));
pending = null; refreshHands(); await flush();
check('a yes: nothing said', !isClosed(), JSON.stringify(handsConfirmResult.get()));
process.exit(0);
