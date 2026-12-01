// mail_layout_scene.mjs — a scene of tests/textfield_menu_test.mjs (not run by itself): Mail's window over the made-up
// lord-maild of tests/mail_window_scene/pre.js, for its panes and layouts (apps/mail/layoutmodel.js, Splitter.jsx,
// Grid.jsx). The folder pane and the list take the widths kept in the view file, clamped to their measured minimums; a
// drag of a handle moves only the guide line and the width is kept on release; the folder pane hides and comes back
// (the button, ❖B, the rail's Mail icon); the "List" layout draws the grid's columns, sorts by a column, opens a
// message in place with Back and next; Settings offers the layouts. Prints "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import { enableShellLayers } from '../../sdk/layers.js';
import { MailMain } from '../../apps/mail/Main.jsx';
import { MailSettings } from '../../apps/mail/Settings.jsx';
import { setMailPref, setMailSize, mailPrefs } from '../../apps/mail/prefs.js';
import { sideMin, listMin, sideBounds, listBounds, GRID_RESIZE } from '../../apps/mail/layoutmodel.js';
import { listDate } from '../../apps/mail/util.js';
import mailEn from '../../assets/locales/en/mail.json';
import calEn from '../../assets/locales/en/calendar.json';
import remEn from '../../assets/locales/en/reminders.json';
import contactsEn from '../../assets/locales/en/contacts.json';
import filesEn from '../../assets/locales/en/files.json';

const { texts, parents, removed, styles } = globalThis.__lordTest;
const fake = globalThis.__mailFake;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 30)); for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); };
const settle = async () => { await new Promise((r) => setTimeout(r, 450)); await flush(); await flush(); };    // prefs are written after 400 ms
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const CATS = { mail: mailEn, calendar: calEn, reminders: remEn, contacts: contactsEn, files: filesEn };
const shellCatalog = lord.locale.catalog;
lord.locale.catalog = (lang, ns) => (lang === 'en' && CATS[ns] ? JSON.stringify(CATS[ns]) : shellCatalog(lang, ns));

const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const nodes = (s) => [...texts].filter(([id, x]) => String(x) === s && inTree(id)).map(([id]) => id);
const shown = (s) => nodes(s).length > 0;
const click = async (id) => { __lordEvent('down', id, 2, 2, 0); __lordEvent('up', id, 2, 2, 0); await flush(); };
const clickText = async (s, done, k = 0) => { let n = nodes(s)[k]; for (let i = 0; n && i < 6 && !done(); i++, n = parents.get(n)) await click(n); };
// the live nodes with a style value, e.g. every node as wide as the folder pane
const withStyle = (k, v) => [...styles].filter(([id, s]) => s[k] === v && inTree(id)).map(([id]) => id);
// the live nodes with an accessibility label or a title (React props: the stub lord never sees them)
const labelled = (l) => [...styles.keys()].filter((id) => { const p = rt.instanceOf(id)?.props; return p && (p.accessibilityLabel === l || p.title === l) && inTree(id); });
const lists = () => fake.reqs.filter((r) => r.op === 'list');
const key = (k, mods = {}) => __lordEvent('key', 0, 0, 0, 0, { key: k, base: k, ...mods });

enableShellLayers();
setMailPref('reading', 'right');
setMailPref('myDay', false);
setMailPref('focused', false);
await flush();
rt.render(h(rt.View, { style: { width: 1920, height: 1080 } }, h(MailMain)));
// the window measures itself every 400 ms: until then it lays out for a small one
await new Promise((r) => setTimeout(r, 900));
await settle();

// the stub measures every character as 10 px and every node as 1920 × 1080: the window is in the 'wide' size class
const measure = (s) => [...String(s)].length * 10;
const rows = ['unread', 'flagged', 'folder.inbox', 'folder.drafts', 'folder.sent', 'folder.archive', 'folder.junk', 'folder.trash', 'folder.scheduled'].map((k) => mailEn[k]);
const sMin = sideMin(rows, measure), lMin = listMin(measure, listDate(new Date(2000, 10, 28).getTime()));
const sB = sideBounds(1920, sMin), lB = listBounds(1920, lMin, { side: sB.dflt });

// ---- the default widths, inside the measured bounds ----
check('the folder pane at its default width', withStyle('width', sB.dflt).length > 0 && shown(mailEn.favorites), `${sB.dflt}`);
check('the list at its default width', withStyle('width', lB.dflt).length > 0, `${lB.dflt}`);
check('a handle on the folder pane and one before the message', labelled(mailEn['layout.resizePane']).length === 1 && labelled(mailEn['layout.resizeList']).length === 1);

// ---- widths kept in the view file, clamped ----
setMailSize('sideW', 'wide', 333);
setMailSize('listW', 'wide', 517);
await settle();
check('the folder pane takes the kept width', withStyle('width', 333).length > 0);
check('the list takes the kept width', withStyle('width', 517).length > 0);
setMailSize('sideW', 'wide', 90);
setMailSize('listW', 'wide', 100);
await settle();
check('never under the measured minimums', withStyle('width', sMin).length > 0 && withStyle('width', lMin).length > 0, `${sMin} ${lMin}`);
setMailSize('sideW', 'compact', 123);
await settle();
check('another size class\'s width is not this window\'s', withStyle('width', 123).length === 0);

// ---- a drag: the guide line moves, the width is kept on release ----
setMailSize('sideW', 'wide', 300);
await settle();
const handle = labelled(mailEn['layout.resizePane'])[0];
const before = lists().length;
__lordEvent('down', handle, 500, 300, 0);
await flush();
__lordEvent('move', handle, 560, 300, 0);
await flush();
check('while dragging the pane keeps its width (only the guide moves)', withStyle('width', 300).length > 0 && mailPrefs.get().sizes.sideW.wide === 300);
__lordEvent('up', handle, 560, 300, 0);
await settle();
check('on release the folder pane has the dragged width, kept in the view file', mailPrefs.get().sizes.sideW.wide === 360 && withStyle('width', 360).length > 0, JSON.stringify(mailPrefs.get().sizes.sideW));
check('resizing asks lord-maild for nothing', lists().length === before);
// a double click: the default again
{ const hd = labelled(mailEn['layout.resizePane'])[0]; for (let i = 0; i < 2; i++) { __lordEvent('down', hd, 2, 2, 0); __lordEvent('up', hd, 2, 2, 0); } await flush(); }
await settle();
check('a double click on the handle: the default width', mailPrefs.get().sizes.sideW.wide === undefined && withStyle('width', sB.dflt).length > 0, JSON.stringify(mailPrefs.get().sizes.sideW));

// ---- the folder pane hides and comes back ----
setMailSize('sideW', 'wide', null);
setMailSize('sideHidden', 'wide', true);
await settle();
check('hidden: no folder pane, the rail and the list stay', !shown(mailEn.favorites) && shown('Olga Ruiz') && labelled(mailEn['layout.resizePane']).length === 0);
check('hidden is kept per size class', mailPrefs.get().sizes.sideHidden.wide === true && mailPrefs.get().sizes.sideHidden.compact === undefined);
// the rail's Mail icon, in Mail, brings it back
const railMail = labelled(mailEn['rail.mail'])[0];
if (railMail) await click(railMail);
await settle();
check('the rail\'s Mail icon brings the folder pane back', shown(mailEn.favorites) && mailPrefs.get().sizes.sideHidden.wide === false, String(!!railMail));
setMailSize('sideHidden', 'wide', false);
await settle();

// ---- the "List" layout: a grid of columns ----
setMailPref('reading', 'grid');
await settle();
check('the grid\'s columns: From, Subject, Received', shown(mailEn['layout.col.from']) && shown(mailEn['layout.col.subject']) && shown(mailEn['layout.col.received']));
check('the grid shows the messages, with the date sections', shown('Olga Ruiz') && shown('Migration proposal') && shown(mailEn['section.today']));
check('no reading pane beside the grid', labelled(mailEn['layout.resizeList']).length === 0);
check('the From column at its default width', withStyle('width', GRID_RESIZE.from.dflt).length > 0);
setMailSize('gridCols', 'from', 260);
await settle();
check('a column takes the kept width', withStyle('width', 260).length > 0);
// sort by sender: the whole list is asked for (it is small) and drawn A to Z without sections
const n0 = lists().length;
await clickText(mailEn['layout.col.from'], () => mailPrefs.get().sizes.gridSort.key === 'from');
await settle();
check('a click on From sorts by sender', mailPrefs.get().sizes.gridSort.key === 'from' && mailPrefs.get().sizes.gridSort.dir === 'asc');
check('the sort asks for the whole list in large windows', lists().slice(n0).some((r) => r.count === 500 && r.offset === 0), JSON.stringify(lists().slice(n0).map((r) => [r.offset, r.count])));
check('sorted here: no date sections', !shown(mailEn['section.today']) && shown('Olga Ruiz'));
await clickText(mailEn['layout.col.from'], () => mailPrefs.get().sizes.gridSort.dir === 'desc');
check('a second click reverses it', mailPrefs.get().sizes.gridSort.dir === 'desc');
await clickText(mailEn['layout.col.received'], () => mailPrefs.get().sizes.gridSort.key === 'date');
await settle();
check('Received: newest first again, with the sections', mailPrefs.get().sizes.gridSort.key === 'date' && mailPrefs.get().sizes.gridSort.dir === 'desc' && shown(mailEn['section.today']));
// a message opens in place of the grid
const opens = () => fake.reqs.filter((r) => r.op === 'open').length;
const o0 = opens();
await clickText('Migration proposal', () => opens() > o0);
await settle();
check('a click opens the message in place of the grid', opens() > o0 && [...texts.values()].some((x) => /I'm sending the plan/.test(String(x))) && !shown(mailEn['layout.col.from']));
check('with Back, previous and next', labelled(filesEn['menu.back']).length > 0 && labelled(mailEn['layout.prev']).length === 1 && labelled(mailEn['layout.next']).length === 1);
const o1 = opens();
await click(labelled(mailEn['layout.next'])[0]);
await settle();
check('next opens the following message', opens() > o1);
await click(labelled(filesEn['menu.back'])[0]);
await settle();
check('Back shows the grid again', shown(mailEn['layout.col.from']));

// ---- three panes again ----
setMailPref('reading', 'right');
await settle();
check('three panes again: the cards and the handle before the message', !shown(mailEn['layout.col.from']) && labelled(mailEn['layout.resizeList']).length === 1);

// ---- Settings → Appearance: the layout ----
rt.render(h(rt.View, { style: { width: 900, height: 700 } }, h(MailSettings, { initial: 'appearance' })));
await settle();
check('Settings offers the layout', shown(mailEn['layout.title']) && [...texts.values()].some((x) => String(x) === mailEn['view.right']));
process.exit(0);
