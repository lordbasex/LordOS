// android_share_wake_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself): a share to Android the
// person started keeps Android awake and wakes a paused one (QA Round 15 SH-3: started from Settings with no window,
// Android paused itself seconds after boot, and a pick in the share sheet then only said "Android is paused"). A stub
// lord.android (its state, shareTargets and share answered through the workers' reply) and a stub admin helper that
// records the actions it is asked for. A stopped Android is never started. Prints "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import { AndroidShareSheet } from '../../sdk/androidsharepick.jsx';
import { shareWith } from '../../sdk/androidshare.js';
import { refreshAndroidSys } from '../../sdk/androidsys.js';

const h = React.createElement;
const flush = async () => { for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 10)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);

const st = { installed: true, images: true, running: true, frozen: true, ready: true, memoryMiB: 0, tasks: 0, shared: '' };
const asked = [];         // admin actions
const shares = [];        // lord.android.share calls, with whether Android was paused then
let req = 100;
const reply = (r) => { const id = ++req; setTimeout(() => globalThis.__lordFsReply(id, r), 0); return { req: id }; };
globalThis.lord.android = {
  state: () => ({ ...st }),
  shareTargets: () => (st.running && !st.frozen ? reply({ packages: ['org.example.share'] }) : { why: 'off' }),
  share: (pkg) => { shares.push({ pkg, paused: st.frozen }); return st.running && !st.frozen ? reply({ ok: true }) : { why: 'off' }; },
};
let adminId = 0;
globalThis.lord.admin = {
  available: () => true,
  request: (action, arg) => {
    const id = ++adminId;
    asked.push(`${action} ${arg}`.trim());
    setTimeout(() => {
      if (action === 'android-freeze' && arg === 'off') st.frozen = false;
      if (action === 'android-start') st.running = true;
      globalThis.__lordAdmin(id, 'OK', '');
    }, 0);
    return id;
  },
};
refreshAndroidSys();

// 1. paused, the sheet opens: Android is woken for it and the apps are listed
rt.render(h(AndroidShareSheet, { paths: ['/home/test/a.txt'], onClose: () => {} }));
await flush();
check('sheet over a paused Android: woken (android-freeze off)', asked.includes('android-freeze off'), JSON.stringify(asked));
check('sheet: never a start', !asked.some((a) => a.startsWith('android-start')), JSON.stringify(asked));
rt.render(null);
await flush();

// 2. paused again when the pick is sent: thawed first, the share goes through once
st.frozen = true;
asked.length = 0;
let r = await shareWith('org.example.share', ['/home/test/a.txt']);
await flush();
check('pick over a paused Android: thawed before the share', asked[0] === 'android-freeze off' && shares.length === 1 && !shares[0].paused, JSON.stringify({ asked, shares }));
check('pick: shared', r && r.ok === true, JSON.stringify(r));

// 3. stopped: neither the sheet nor the pick starts Android; the share answers "off"
st.running = false; st.frozen = false;
asked.length = 0; shares.length = 0;
rt.render(h(AndroidShareSheet, { paths: ['/home/test/a.txt'], onClose: () => {} }));
await flush();
r = await shareWith('org.example.share', ['/home/test/a.txt']);
await flush();
check('stopped: never started', !asked.length, JSON.stringify(asked));
check('stopped: the share says off', r && r.why === 'off', JSON.stringify(r));
rt.render(null);
await flush();
process.exit(0);
