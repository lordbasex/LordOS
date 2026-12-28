// hands_android_ask_scene.mjs — the scene of `node tests/menubar_test.mjs hands_android_ask_scene.mjs` (docs/HANDS.md
// "Android apps"): LordOS's prompt for an Android app (sdk/hands.jsx HandsApprove) as each level shows it. At `approve` it
// has the "Ask before each click" tick; at `full` it says that nothing else is asked for in that app and has no tick, and
// its answers keep the app as one that asks. Prints "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import '@lordos/sdk';
import { t } from '../../sdk/i18n.js';
import { HandsApprove, refreshHands } from '../../sdk/hands.jsx';

const { texts, removed, parents } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
let approve = null;
const answers = [];
lord.hands = new Proxy({
  status: () => ({ on: true, clients: [{ bus: ':1.5', name: 'Claude Code', state: 'granted' }], approve }),
  approve: (id, yes) => answers.push(['act', id, yes]),
  approveApp: (id, how, ask) => answers.push([id, how, ask]),
}, { get: (o, k) => (k in o ? o[k] : () => undefined) });

let top = null;
rt.render(h(rt.View, { ref: (n) => { top = n; } }, h(HandsApprove)));
const inTree = (k) => { for (let n = k; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const shown = () => [...texts].filter(([k]) => inTree(k)).map(([, s]) => s);
const has = (s) => shown().includes(s);
const press = async (label) => {
  let hit = null;
  (function walk(n, d) {
    if (!n || d > 100 || hit) return;
    if (n.type === 'raw' && n.text === label && inTree(n.id)) { hit = n; return; }
    for (let c = n.first; c; c = c.next) walk(c, d + 1);
  })(top, 0);
  while (hit && !(hit.props && hit.props.onClick)) hit = hit.parent;
  if (!hit) return false;
  __lordEvent('down', hit.id, 1, 1, 0); __lordEvent('up', hit.id, 1, 1, 0);
  await flush();
  return true;
};
const ask = async (o) => {
  approve = { id: (approve ? approve.id : 0) + 1, bus: ':1.5', name: 'Claude Code', call: 'pointer', action: 'left_click', what: 'app', pkg: 'com.whatsapp', each: true, always: true, class: 'app', whole: true, picture: 0, text: '', ...o };
  answers.length = 0;
  refreshHands();
  await flush();
};
const tick = t('hands.approve.appAsk'), once = t('hands.approve.appFull', { level: t('hands.level.full') });
const title = t('hands.approve.appTitle', { client: 'Claude Code', app: 'com.whatsapp' });

await ask({});
check('approve: asks for the app, with the tick', has(title) && has(tick) && !has(once), JSON.stringify(shown()));
await ask({ class: 'code' });
check('approve: a command line has no tick and says each action asks', has(t('hands.approve.appCode')) && !has(tick) && !has(t('hands.approve.appRuns')), JSON.stringify(shown()));
await ask({ each: false });
check('full: the same question, says it is the only one, no tick', has(title) && has(once) && !has(tick), JSON.stringify(shown()));
check('full: the three answers', ['appNo', 'appOpen', 'appAlways'].every((k) => has(t(`hands.approve.${k}`))));
check('full: While it\'s open keeps it as asking', await press(t('hands.approve.appOpen')) && JSON.stringify(answers) === JSON.stringify([[approve.id, 'open', true]]), JSON.stringify(answers));
await ask({ each: false });
check('full: Always too', await press(t('hands.approve.appAlways')) && JSON.stringify(answers) === JSON.stringify([[approve.id, 'always', true]]), JSON.stringify(answers));
await ask({ each: false, class: 'install' });
check('full: a store is named as one, without saying each action asks', has(t('hands.approve.appRuns')) && has(once) && !has(t('hands.approve.appCode')), JSON.stringify(shown()));
await ask({ what: 'act' });
check('approve: one action, without the app\'s words', has(t('hands.approve.actTitle', { client: 'Claude Code', app: 'com.whatsapp' })) && !has(once) && !has(tick), JSON.stringify(shown()));
process.exit(0);
