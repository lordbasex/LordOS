// mail_ribbon_scene.mjs — a scene of tests/textfield_menu_test.mjs (not run by itself): the compose window's ribbon
// (apps/mail/ribbon/Ribbon.jsx, core.jsx) over the made-up lord-maild of tests/mail_window_scene/pre.js. The one-row bar
// and the classic ribbon with its tabs and labelled groups (Mail's `ribbon` pref), a command that runs on the editor,
// what Markdown mode turns off and what it writes instead, the message's options in the draft request, and the Reply-To
// row. Prints "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import * as sdk from '@lordos/sdk';
import { enableShellLayers } from '../../sdk/layers.js';
import { Compose } from '../../apps/mail/Compose.jsx';
import { setMailPref, mailPrefs } from '../../apps/mail/prefs.js';
import { COMMANDS, TABS, GROUPS, commandsOf, simpleCommands } from '../../apps/mail/ribbon/registry.js';
import mailEn from '../../assets/locales/en/mail.json';

const { texts, parents, removed, clip } = globalThis.__lordTest;
const fake = globalThis.__mailFake;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 30)); for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const shellCatalog = lord.locale.catalog;
lord.locale.catalog = (lang, ns) => (lang === 'en' && ns === 'mail' ? JSON.stringify(mailEn) : shellCatalog(lang, ns));
const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const nodes = (s) => [...texts].filter(([id, x]) => String(x) === s && inTree(id)).map(([id]) => id);
const shown = (s) => nodes(s).length > 0;
const click = async (id) => { __lordEvent('down', id, 2, 2, 0); __lordEvent('up', id, 2, 2, 0); await flush(); };
// a press on a text bubbles from it: every ancestor up to six levels gets it until `done`
const clickText = async (s, done = () => false, k = 0) => { const l = nodes(s); let n = l[k < 0 ? l.length + k : k]; for (let i = 0; n && i < 6 && !done(); i++, n = parents.get(n)) await click(n); };
const key = async (name, chr = '', flags = 0) => { __lordKey(0, 1, name, chr, (chr || name).toLowerCase(), flags); __lordKey(0, 0, name, '', '', flags); await flush(); };
const type = async (s) => { for (const ch of s) await key(ch === ' ' ? 'space' : ch, ch); };
const ctrl = 2;
const lastOp = (op) => [...fake.reqs].reverse().find((r) => r.op === op);
const M = (k) => mailEn[k];

// ---- the list of commands ----
check('every command has what its kind needs and its own id', COMMANDS.length >= 30 && new Set(COMMANDS.map((c) => c.id)).size === COMMANDS.length, String(COMMANDS.length));
check('every command is in a known tab and group', COMMANDS.every((c) => TABS.includes(c.tab) && GROUPS.includes(c.group)), COMMANDS.filter((c) => !TABS.includes(c.tab) || !GROUPS.includes(c.group)).map((c) => c.id).join(' '));
check('every label, tab and group has its English text', COMMANDS.every((c) => !c.label.startsWith('mail.') || mailEn[c.label.slice(5)]) && TABS.every((k) => M(`ribbon.tab.${k}`)) && GROUPS.every((k) => M(`ribbon.group.${k}`)),
  COMMANDS.filter((c) => c.label.startsWith('mail.') && !mailEn[c.label.slice(5)]).map((c) => c.label).join(' '));
check('every command but a custom one draws its own icon', COMMANDS.every((c) => c.kind === 'custom' || typeof c.icon === 'function'));
check('the one-row bar: bold, lists, Sign and Encrypt among its commands', ['core.bold', 'core.bullets', 'core.sign', 'core.encrypt', 'core.undo'].every((id) => simpleCommands().some((c) => c.id === id)));
check('Format text shows the text and paragraph commands again', ['core.bold', 'core.align', 'core.paste'].every((id) => commandsOf('format').some((c) => c.id === id)) && !commandsOf('format').some((c) => c.id === 'core.sign'));

enableShellLayers();
setMailPref('compose', 'rich');
setMailPref('ribbon', 'simple');
await flush();
let key0 = 0;
const show = async (draft) => { rt.render(h(rt.View, { key: ++key0, style: { width: 1000, height: 700 } }, h(Compose, { draft }))); await flush(); await flush(); };
await show({ acct: 'w1', to: [{ name: 'N', email: 'team@nimbus.example' }], subject: 'Ribbon', noSignature: true });

// ---- the one-row bar ----
check('one row: the letters of bold, italic and underline, the font', shown('B') && shown('I') && shown('U') && shown(M('fmt.font.sans')));
check('no tabs and no group names in it', !shown(M('ribbon.tab.format')) && !shown(M('ribbon.group.text')) && !shown(M('ribbon.group.clipboard')));

// ---- the classic ribbon ----
setMailPref('ribbon', 'classic');
await flush();
check('classic: the tabs that have commands', shown(M('ribbon.tab.message')) && shown(M('ribbon.tab.format')));
check('its groups have their names under them', [M('ribbon.group.clipboard'), M('ribbon.group.text'), M('ribbon.group.paragraph'), M('ribbon.group.tags')].every(shown),
  [M('ribbon.group.clipboard'), M('ribbon.group.text'), M('ribbon.group.paragraph'), M('ribbon.group.tags')].filter((s) => !shown(s)).join(' | '));
check('small commands carry their names', shown(M('compose.cut')) && shown(M('compose.copy')) && shown(M('ribbon.core.styles')) && shown(M('ribbon.core.sign')) && shown(M('ribbon.core.encrypt')));
check('the big one too', shown(M('compose.paste')));
await clickText(M('ribbon.tab.format'), () => mailPrefs.get().ribbonTab === 'format');
check('a tab is chosen and remembered', mailPrefs.get().ribbonTab === 'format');
check('Format text: the clipboard and the text, not Sign', shown(M('ribbon.group.clipboard')) && shown(M('ribbon.group.text')) && !shown(M('ribbon.core.sign')));
await clickText(M('ribbon.tab.message'), () => mailPrefs.get().ribbonTab === 'message');
check('back on Message', mailPrefs.get().ribbonTab === 'message' && shown(M('ribbon.core.sign')));

// ---- a command runs on the editor ----
await click(parents.get(nodes('B')[0]));     // one press on the icon: it bubbles to its button
await type('bold');
await key('s', 's', ctrl);
await flush();
const dr = lastOp('draft');
check('Bold from the ribbon: what is typed next is bold', !!dr && /<(b|strong)\b|font-weight/.test(dr.args?.html || dr.html || ''), JSON.stringify(dr?.args?.html || dr?.html || '').slice(0, 200));

// ---- Copy formatting (the format painter): the button is pressed only while it waits (QA ws219, UI-1) ----
// One press arms it, the next selection made with the mouse gets the format and the painter is done. The button stayed
// highlighted after that until something else drew the ribbon again.
{
  const find = (pred) => { let hit = null; const walk = (n, d) => { if (!n || d > 400 || hit) return; if (pred(n)) { hit = n; return; } for (let c = n.first; c; c = c.next) walk(c, d + 1); }; for (const r of rt.hostRoots()) walk(r.node, 0); return hit; };
  const painter = () => find((n) => n.props?.accessibilityRole === 'button' && n.props?.accessibilityLabel === M('ribbon.core.painter'));
  const pressed = () => painter()?.props?.accessibilityState?.selected === true;
  const area = () => find((n) => typeof n.props?.onMouseDown === 'function' && typeof n.props?.onWheel === 'function');
  check('Copy formatting is there, not pressed', !!painter() && !pressed() && !!area());
  await click(painter().id);
  check('one press: it waits for a selection, and shows it', pressed());
  // a double click in the text selects a word: the next selection made with the mouse
  const a = area().id;
  __lordEvent('down', a, 30, 20, 0); __lordEvent('up', a, 30, 20, 0);
  __lordEvent('down', a, 30, 20, 0); __lordEvent('up', a, 30, 20, 0);
  await flush(); await flush();
  check('the format is applied to it and the button is no longer pressed', !pressed());
  // a second press while it waits gives up, and so does Escape
  await click(painter().id);
  check('armed again', pressed());
  await click(painter().id);
  check('a second press gives up', !pressed());
  await click(painter().id);
  __lordEvent('down', a, 30, 20, 0); __lordEvent('up', a, 30, 20, 0);
  await flush();
  await key('Escape');
  check('Escape gives up', !pressed());
}
const sent = dr?.args?.options || dr?.options;
check('at their defaults the message\'s options say nothing, so the draft request carries none', !!dr && sent === undefined, JSON.stringify(sent));
await key('a', 'a', ctrl);
clip.text = '';
await clickText(M('compose.cut'), () => clip.text !== '');
check('Cut takes the selection to the clipboard', clip.text.includes('bold'), JSON.stringify(clip.text));
check('no Reply-To row until it is asked for', !shown(M('ribbon.core.replyTo')));

// ---- Markdown: what it can write stays, the rest is off ----
check('no Markdown commands in rich text', !shown(M('compose.showPreview')));
await clickText(M('compose.markdown'), () => shown(M('compose.showPreview')));
check('Markdown: the ribbon stays, with the preview switch', shown(M('ribbon.group.text')) && shown(M('compose.showPreview')));
await click(parents.get(nodes('B')[0]));     // one press on the icon: it bubbles to its button
await key('s', 's', ctrl);
await flush();
const md = lastOp('draft');
check('Bold in Markdown writes its marks', /\*\*/.test(JSON.stringify(md?.args || md || {})), JSON.stringify(md?.args?.text || md?.text || '').slice(0, 120));

// ---- back to the one-row bar ----
setMailPref('ribbon', 'simple');
await flush();
check('the one-row bar again: no tabs', !shown(M('ribbon.tab.format')) && !shown(M('ribbon.group.text')) && shown('B'));
setMailPref('compose', 'rich');
process.exit(0);
