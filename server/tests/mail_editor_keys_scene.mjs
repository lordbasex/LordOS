// mail_editor_keys_scene.mjs — a scene of tests/textfield_menu_test.mjs (not run by itself): the keys reach Mail's body
// after the mouse was used in it. The maintainer's report on 0.8.9.6.4~ws196: with text selected in a reply, Backspace
// did not delete the selection and neither Delete nor a typed space worked. The cause was in the text focus, not in the
// editing: a press on a field of an app's own that already had the keys counted as a click elsewhere, so every second
// press (placing the caret and then dragging a selection, or the second press of a double click) took the keys from
// the editor (sdk/components.jsx keepTextFocus). Checked in the rich text editor (RichEditor.jsx) and in the Markdown
// and plain text one (BodyEditor.jsx). Prints "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import * as sdk from '@lordos/sdk';
import { enableShellLayers } from '../../sdk/layers.js';
import { Compose } from '../../apps/mail/Compose.jsx';
import { setMailPref } from '../../apps/mail/prefs.js';
import mailEn from '../../assets/locales/en/mail.json';

const { texts, parents, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 30)); for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const shellCatalog = lord.locale.catalog;
lord.locale.catalog = (lang, ns) => (lang === 'en' && ns === 'mail' ? JSON.stringify(mailEn) : shellCatalog(lang, ns));
const key = async (name, chr = '', flags = 0) => { __lordKey(0, 1, name, chr, (chr || name).toLowerCase(), flags); __lordKey(0, 0, name, '', '', flags); await flush(); };
const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const sleep = (ms) => new Promise((res) => setTimeout(res, ms));
// The stub lord gives every node the box [0, 0, 1920, 1080] and every character 10 px: a press at (x, y) on any node of
// the body lands at that column and row of the text. Each format's lines carry its own tag, so the rows of the window
// shown before (their texts stay in the test's table) are not counted.
let TAG = '';
const mine = () => [...texts].filter(([id, x]) => inTree(id) && String(x).includes(TAG));
const size = () => mine().map(([, x]) => String(x)).join('\n').length;
const target = () => parents.get(mine()[0][0]);
const press = async (x, y) => { __lordEvent('down', target(), x, y, 0); await flush(); __lordEvent('up', target(), x, y, 0); await flush(); };
const drag = async (x0, x1, y) => { await sleep(450); __lordEvent('down', target(), x0, y, 0); await flush(); __lordEvent('move', target(), x1, y, 0); await flush(); __lordEvent('up', target(), x1, y, 0); await flush(); };

enableShellLayers();
const lines = (tag) => Array.from({ length: 12 }, (_, i) => `Line ${i} ${tag} of the original with some words in it`);
const reply = (tag, body) => ({ acct: 'w1', kind: 'reply', to: [{ name: 'N', email: 'team@nimbus.example' }], subject: 'Re: x', noSignature: true,
  quote: { head: 'On Monday Nimbus wrote:', text: lines(tag).join('\n'), quoted: true }, ...(body ? { body } : {}) });
let key0 = 0;
const show = async (draft) => { rt.render(h(rt.View, { key: ++key0, style: { width: 1000, height: 700 } }, h(Compose, { draft }))); await flush(); await flush(); };

async function run(name, tag) {
  TAG = tag;
  const owner = () => sdk.textFocusOwner();
  await sleep(450);
  await press(200, 150);
  const tok = owner();
  check(`${name}: a press in the body gives it the keys`, tok !== null);
  await sleep(450);
  await press(200, 150);
  check(`${name}: a second press keeps them (it was taken as a click elsewhere)`, owner() === tok && tok !== null, String(owner()));
  let n = size();
  await key('Z', 'Z'); await key('Z', 'Z');
  check(`${name}: typing after it goes into the text`, size() === n + 2, `${size()} ${n}`);
  // a selection dragged with the mouse, then each of the three keys
  await drag(150, 350, 190);
  check(`${name}: after a drag the body still has the keys`, owner() === tok);
  n = size();
  await key('Backspace', '');
  const cut = n - size();
  check(`${name}: Backspace deletes the whole selection`, cut >= 10 && owner() === tok, `${cut}`);
  await drag(150, 350, 230);
  n = size();
  await key('Delete', '');
  check(`${name}: Delete deletes the whole selection`, n - size() >= 10, `${n - size()}`);
  await drag(150, 350, 270);
  n = size();
  await key('space', ' ');
  check(`${name}: a space typed over the selection replaces it`, n - size() >= 9, `${n - size()}`);
  // a double click selects a word; the key then acts on it
  await sleep(450);
  await press(250, 310); await press(250, 310);
  n = size();
  await key('Backspace', '');
  check(`${name}: Backspace after a double click deletes the word`, n - size() >= 2 && owner() === tok, `${n - size()}`);
}

setMailPref('compose', 'rich');
await flush();
await show(reply('qrich'));
await run('rich text', 'qrich');
for (const fmt of ['plain', 'markdown']) {
  const tag = `q${fmt}`;
  setMailPref('compose', fmt);
  await flush();
  await show(reply(tag, `\n\nOn Monday Nimbus wrote:\n${lines(tag).map((l) => `> ${l}`).join('\n')}`));
  await run(fmt === 'plain' ? 'plain text' : 'Markdown', tag);
}
setMailPref('compose', 'rich');
process.exit(0);
