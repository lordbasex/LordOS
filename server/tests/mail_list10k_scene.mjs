// mail_list10k_scene.mjs — a scene of tests/textfield_menu_test.mjs (not run by itself; Mail roadmap stage 1,
// docs/mail-10000-messages.png): 10,000 messages in the unified inbox. The list asks lord-maild for a window of rows,
// never all of them, and draws only the rows in view; scrolling far down asks for that window. Prints "ok <name>" or
// "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import { enableShellLayers } from '../../sdk/layers.js';
import { MessageList } from '../../apps/mail/List.jsx';
import { normalizePrefs } from '../../apps/mail/prefsmodel.js';
import mailEn from '../../assets/locales/en/mail.json';

const { texts, parents, removed } = globalThis.__lordTest;
const fake = globalThis.__mailFake;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 30)); for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const shellCatalog = lord.locale.catalog;
lord.locale.catalog = (lang, ns) => (lang === 'en' && ns === 'mail' ? JSON.stringify(mailEn) : shellCatalog(lang, ns));
const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const rowsDrawn = () => [...texts].filter(([id, x]) => /^Hello Ana/.test(String(x)) && inTree(id)).length;

// the list box is 700 px high (the stub's layout answers 1920 × 1080 for every node; the list reads its own height)
lord.getLayout = () => [0, 0, 400, 700];
enableShellLayers();
check('10,000 made-up messages', fake.msgs.length === 10000);
const api = { current: null };
rt.render(h(rt.View, { style: { width: 400, height: 700 } }, h(MessageList, { src: { kind: 'unified', folder: 'inbox' }, opts: { focused: false, threaded: true },
  rev: 0, selected: null, onSelect: () => {}, onMenu: () => {}, colors: null, prefs: normalizePrefs(null), api })));
await flush(); await new Promise((r) => setTimeout(r, 300)); await flush();
const lists = fake.reqs.filter((r) => r.op === 'list');
check('it asks for a window of rows, not all', lists.length > 0 && lists.every((r) => r.count <= 60), JSON.stringify(lists.map((r) => [r.offset, r.count])));
const drawn = rowsDrawn();
check('only the rows in view are drawn', drawn > 3 && drawn < 20, String(drawn));
// far down: a wheel of 600,000 px
// on a drawn row (the wheel goes up its chain to the list); deltaY is -48 px per notch
const row = [...texts].find(([id, x]) => /^Hello Ana/.test(String(x)) && inTree(id))[0];
for (let i = 0; i < 10; i++) __lordEvent('wheel', parents.get(row) || row, 2, 2, -1250);
await flush(); await new Promise((r) => setTimeout(r, 300)); await flush();
const deep = fake.reqs.filter((r) => r.op === 'list').map((r) => r.offset);
check('scrolling far asks for that window', Math.max(...deep) > 1000, JSON.stringify(deep.slice(-3)));
check('still only the rows in view', rowsDrawn() < 20, String(rowsDrawn()));
process.exit(0);
