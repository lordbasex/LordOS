// appearance_bar_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself): Settings → Appearance keeps the
// picked style and its buttons in a bar under the page (apps/settings/Appearance.jsx AppearanceBar), so Apply is in
// view however far down the gallery is scrolled, and the panel at the top stays the style in use, with its Style
// Settings, until another is applied (GitHub #587). No bar before a card is picked; a click on a card shows it with the
// style's name and Apply, or Install and its page for one that isn't installed; the picked card doesn't repeat them
// (#530); a double click applies; the bar goes on a style's own page and when another section opens. The stub lord has
// no translations: texts are their keys.
// Prints "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import { AppWindowContext } from '../../sdk/components.jsx';
import { registerAppSkins, themes } from '../../sdk/index.js';
import Settings from '../../apps/settings/index.jsx';

const { parents, texts, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 20)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const nodes = (label) => [...texts].filter(([id, s]) => s === label && inTree(id)).map(([id]) => id);
const count = (label) => nodes(label).length;
const click = async (id) => { __lordEvent('down', id, 2, 2, 0); __lordEvent('up', id, 2, 2, 0); await flush(); };
const dbl = async (id) => { __lordEvent('down', id, 2, 2, 0); __lordEvent('up', id, 2, 2, 0); __lordEvent('down', id, 2, 2, 0); __lordEvent('up', id, 2, 2, 0); await flush(); };
const clickText = async (s, done, k = 0) => { const all = nodes(s); let n = all[k < 0 ? all.length + k : k]; for (let i = 0; n && i < 6 && !done(); i++, n = parents.get(n)) await click(n); };

const used = [];
lord.themes = {
  list: () => [
    { id: 'default', current: true, meta: JSON.stringify({ name: 'Flow', author: 'LordOS' }) },
    { id: 'classic', current: false, meta: JSON.stringify({ name: 'Classic', author: 'LordOS' }) },
  ],
  use: (id) => { used.push(id); return true; },
  catalog: () => ({ catalog: { categories: [], themes: [{ id: 'meridian', name: 'Meridian', official: false, author: 'someone', version: '1.0.0', zip: { size: 9, sha256: 'a'.repeat(64) } }] } }),
  catalogRefresh: () => undefined, info: () => null,
};
let agent = false;
lord.hands = { injecting: () => agent };

const errs = [];
const ce = console.error;
console.error = (...a) => { errs.push(a.map(String).join(' ').slice(0, 400)); ce(...a); };
let model = null;
registerAppSkins({ settings: { sidebar: ({ model: m }) => { model = m; return null; }, home: () => null } });
rt.render(h(rt.View, { style: { width: 1100, height: 700 } },
  h(AppWindowContext.Provider, { value: { id: 'settings-1', args: {} } }, h(Settings))));
await flush();
model.actions.open('appearance');
await flush();
const APPLY = 'settings.appearance.apply', SET = '⚙ settings.appearance.styleSettings';
// the hero shows the style in use: its settings button once, no Apply anywhere
check('opens on the style in use: one Style Settings, no Apply', count(SET) === 1 && count(APPLY) === 0, `${count(SET)} ${count(APPLY)}`);
const cards = () => nodes('Classic');
check('the other style has a card', cards().length >= 1, String(cards().length));
// the panel at the top: the column that holds the Preview control, and whose name it has
const within = (id, anc) => { for (let n = id; n; n = parents.get(n)) if (n === anc) return true; return false; };
const inHero = (label) => {
  let col = nodes('settings.appearance.viewLabel')[0];
  while (col && !nodes(SET).some((n) => within(n, col))) col = parents.get(col);
  return !!col && nodes(label).some((n) => within(n, col));
};
check('the panel at the top is the style in use', inHero('Flow') && !inHero('Classic'));
// the card's picture is what picks it: the node near the card's name that answers a click
const kids = (p) => [...parents].filter(([c, q]) => q === p && inTree(c)).map(([c]) => c);
let picture = 0;
{
  let root = cards()[cards().length - 1];
  for (let up = 0; up < 6 && !picture; up++) {
    root = parents.get(root);
    for (const k of kids(root)) { await click(k); if (count(APPLY) > 0) { picture = k; break; } }
  }
}
check("a click on the card's picture picks it", picture > 0);
// picked: Apply only in the bar under the page, not again on the card (GitHub #530); the panel at the top is still the
// style in use, with its own Style Settings (GitHub #587)
check('a card picked: Apply in the bar only', count(APPLY) === 1, String(count(APPLY)));
check('a card picked: the panel at the top is still the style in use (#587)', inHero('Flow') && inHero('settings.style.inUse') && !inHero('Classic') && !inHero(APPLY));
check('a card picked: Style Settings in the hero and in the bar', count(SET) === 2, String(count(SET)));
check('picking applies nothing', used.length === 0, used.join());
// the bar's Apply is the last one drawn (it is after the page)
await clickText(APPLY, () => used.length > 0, -1);
check("the bar's Apply applies the picked style", used.join() === 'classic', used.join());
used.length = 0;
// a double click on a card's picture applies; an agent's only picks
const pic = () => picture;
agent = true;
await dbl(pic());
check("an agent's double click applies nothing", used.length === 0, used.join());
agent = false;
await new Promise((res) => setTimeout(res, 700));   // a new run of clicks, not the third and fourth of the last
await dbl(pic());
check('a double click on a card applies it', used.join() === 'classic', used.join());
// the top's Style Settings open the page of the style in use, the bar's the picked one's; back, the pick is kept
const TAB = 'settings.appearance.tab.windows', BACK = 'settings.appearance.back';
await clickText(SET, () => count(TAB) > 0, 0);
check("the top's Style Settings: the style in use's page (#587)", count(TAB) === 1 && count('Flow') > 0 && count('Classic') === 0, `${count('Flow')} ${count('Classic')}`);
await clickText(BACK, () => count(TAB) === 0);
await clickText(SET, () => count(TAB) > 0, -1);
check("the bar's Style Settings: the picked style's page", count(TAB) === 1 && count('Classic') > 0 && count('Flow') === 0, `${count('Flow')} ${count('Classic')}`);
await clickText(BACK, () => count(TAB) === 0);
check('back: the style in use at the top, the picked one in the bar', inHero('Flow') && count(APPLY) === 1 && count(SET) === 2);
// one that isn't installed: Install and its page from the bar, the top as it was (#587)
const INST = 'settings.appearance.install';
await clickText('Meridian', () => count(APPLY) === 0, -1);
check("a style that isn't installed picked: Install once, its page in the bar, the top as it was", count(INST) === 1 && count(SET) === 2 && inHero('Flow') && !inHero('Meridian'), `${count(INST)} ${count(SET)}`);
// a style's own page has no bar; another section neither
await clickText(SET, () => count(SET) === 0, -1);
check("a style's page: no bar", count(SET) === 0 && count(APPLY) <= 1, `${count(SET)} ${count(APPLY)}`);
model.actions.open('clipboard');
await flush();
check('another section: no bar', count(APPLY) === 0 && count(SET) === 0, `${count(APPLY)} ${count(SET)}`);
check('no React errors', !errs.length, JSON.stringify(errs.slice(0, 2)));
process.exit(0);
