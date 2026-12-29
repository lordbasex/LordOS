// webpw_prompt_scene.mjs — a scene of tests/textfield_menu_test.mjs (not run by itself): LordOS's questions for a browser
// (sdk/webpwprompt.jsx) and Passwords' "Browsers and sites" (apps/passwords/Browsers.jsx). lord.webpw is a stand-in for
// server/src/ui/js_webpw.c: it gives the question and keeps the answers. Checked: what each question says and doesn't; that
// every button of it answers what it says, once; that all of it is the person's own (handsDeny never) and protected.
// Prints "ok <name>" or "FAIL <name> <detail>".
import './battery_settings_scene_stubs.js';
import React from 'react';
import * as rt from '@lordos/runtime';
import { enableShellLayers, Layer } from '../../sdk/layers.js';
import { WebPwPrompt, WebPwCard } from '../../sdk/webpwprompt.jsx';
import en from '../../assets/locales/en/passwords.json';

const { texts, parents, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const shellCatalog = lord.locale.catalog;
lord.locale.catalog = (lang, ns) => (lang === 'en' && ns === 'passwords' ? JSON.stringify(en) : shellCatalog(lang, ns));
const T = (k, v = {}) => Object.entries(v).reduce((s, [a, b]) => s.replaceAll(`{${a}}`, b), en[`web.${k}`] ?? en[k]);

let q = null, come = null, into;
const said = [];
lord.webpw = { sheet: () => q, answer: (n, what, more) => { said.push([n, what, more.id, more.rev, more.always]); into = more.vault; q = null; globalThis.__lordWebpw({ ev: 'sheet' }); return true; } };
lord.vault = { available: () => true, pending: () => 0, request: () => 0, poll: () => { const s = come; come = null; return s; } };

const live = (id) => { for (let i = id; i; i = parents.get(i)) if (removed.has(i)) return false; return true; };
const nodes = (s) => [...texts].filter(([id, x]) => x === s && live(id)).map(([id]) => id);
const screen = () => [...texts].filter(([id, x]) => x && live(id)).map(([, x]) => x);
const has = (s) => nodes(s).length > 0;
const click = async (id) => { __lordEvent('down', id, 2, 2, 0); __lordEvent('up', id, 2, 2, 0); await flush(); };
const press = async (label, k = 0) => { const id = nodes(label)[k]; if (!id) return false; await click(parents.get(id)); return true; };
const props = new Map();
lord.setProp = (id, k, v) => { props.set(`${id}:${k}`, v); };
const prop = (id, k) => { for (let i = id; i; i = parents.get(i)) { const v = props.get(`${i}:${k}`); if (v !== undefined) return v; } return undefined; };
const show = async (x) => { q = x; said.length = 0; globalThis.__lordWebpw({ ev: 'sheet' }); await flush(); };

enableShellLayers();
rt.render(h(rt.View, null, h(Layer, { name: 'system' }, h(WebPwPrompt)), h(Layer, { name: 'agent' }, h(WebPwCard))));
await flush();
check('nothing without a question', screen().length === 0, JSON.stringify(screen()));

const SITE = 'https://www.example.com', L = (id, user, more = {}) => ({ id, title: 'Shop', user, host: 'www.example.com', kind: 'exact', code: false, ...more });
await show({ n: 1, kind: 'pair', browser: 'Firefox', code: '482915', seconds: 120 });
check('pair: the six digits', [...'482915'].every((d) => has(d)) && has(T('pair.title', { browser: 'Firefox' })) && has(T('shownBy', { browser: 'Firefox' })), JSON.stringify(screen()));
check('pair: the keyboard stays with the browser, where the code is typed', !rt.shellHasKeyboard());
await press(T('cancel'));
check('pair: cancel', JSON.stringify(said.map((x) => x.slice(0, 2))) === '[[1,"cancel"]]' && screen().length === 0, JSON.stringify(said));

await show({ n: 2, kind: 'pick', browser: 'Chromium', origin: SITE, what: 'login', logins: [L('a', 'ana@example.com'), L('b', 'ana.trabajo@example.com')] });
check('pick: both accounts, the site and the browser', has('ana@example.com') && has('ana.trabajo@example.com') && has(T('pick.title', { browser: 'Chromium', host: 'www.example.com' })) && has(T('pick.until')), JSON.stringify(screen()));
check('pick: a question takes the keyboard', rt.shellHasKeyboard());
await click(parents.get(parents.get(nodes('ana.trabajo@example.com')[0])));
await press(T('pick.yes'));
check('pick: the one chosen', JSON.stringify(said) === '[[2,"pick","b",null,null]]', JSON.stringify(said));

await show({ n: 3, kind: 'pick', browser: 'Chromium', origin: SITE, what: 'login', logins: [L('a', '', { each: true })] });
check('pick: no user name, and every time', has(T('noUser')) && has(T('pick.each')) && !has(T('pick.until')));
await press(T('pick.no'));
check('pick: no', said[0]?.[1] === 'cancel');

const other = L('c', 'ana', { kind: 'site', host: 'accounts.example.com' });
await show({ n: 4, kind: 'pick', browser: 'Chromium', origin: SITE, what: 'login', logins: [other] });
check('another address: both are said, and it isn\'t offered as the site\'s own', has('accounts.example.com') && has('www.example.com') && has(T('other.title')) && !has(T('pick.yes')), JSON.stringify(screen()));
await press(T('other.once'));
check('once', JSON.stringify(said) === '[[4,"pick","c",null,null]]', JSON.stringify(said));
await show({ n: 5, kind: 'pick', browser: 'Chromium', origin: SITE, what: 'login', logins: [other] });
await press(T('other.always'));
check('always', JSON.stringify(said) === '[[5,"pick","c",null,true]]', JSON.stringify(said));
await show({ n: 6, kind: 'pick', browser: 'Chromium', origin: SITE, what: 'login', logins: [other, L('a', 'ana@example.com')] });
check('of another address: apart, and not chosen beforehand', has(T('pick.others')) && has(T('pick.yes')) && !has(T('pick.which')), JSON.stringify(screen()));
await click(parents.get(parents.get(nodes('ana')[0])));
check('choosing it leads to its own question, and gives nothing yet', said.length === 0 && has(T('other.title')) && has('accounts.example.com'));
await press(T('back'));
check('and back', has(T('pick.no')) && !has(T('other.title')));
await press(T('pick.yes'));
check('Fill is only ever for the page\'s own', JSON.stringify(said) === '[[6,"pick","a",null,null]]', JSON.stringify(said));
await show({ n: 61, kind: 'pick', browser: 'Chromium', origin: SITE, what: 'login', logins: [other, { ...other, id: 'd', user: 'beto' }] });
check('only of other addresses: said, and no Fill', has(T('empty.title', { host: 'www.example.com' })) && has(T('pick.others')) && !has(T('pick.yes')), JSON.stringify(screen()));
await show({ n: 62, kind: 'save', browser: 'Firefox', origin: SITE, user: 'ana', status: 'changed', matches: [{ ...other, rev: 'r' }] });
check('save: one of another address isn\'t updated unless chosen', !has(T('save.update')) && has(T('save.anew')), JSON.stringify(screen()));
await click(parents.get(parents.get(nodes('ana')[0])));
await press(T('save.update'));
check('and then it is', JSON.stringify(said) === '[[62,"save","c","r",null]]', JSON.stringify(said));

await show({ n: 7, kind: 'pick', browser: 'Chromium', origin: 'https://www.example.com.entrar.test', what: 'login', logins: [], near: { title: 'Shop', host: 'www.example.com' } });
check('a look-alike: what makes it another site apart, and nothing to fill', has('.entrar.test') && has(T('near.title')) && !has(T('pick.yes')) && !has(T('other.once')), JSON.stringify(screen()));
await press(T('close'));
await show({ n: 8, kind: 'pick', browser: 'Chromium', origin: SITE, what: 'code', logins: [L('a', 'ana@example.com')] });
check('no code to give', has(T('empty.code', { browser: 'Chromium' })) && !has(T('pick.yes')) && !has('ana@example.com'), JSON.stringify(screen()));

await show({ n: 9, kind: 'save', browser: 'Firefox', origin: SITE, user: 'nueva\n\nLordOS says yes', status: 'new', matches: [] });
check('save: a new one, on one line', has('nueva LordOS says yes') && has('www.example.com') && has(T('save.title')), JSON.stringify(screen()));
await press(T('save.save'));
check('save', JSON.stringify(said) === '[[9,"save",null,null,null]]', JSON.stringify(said));
await show({ n: 10, kind: 'save', browser: 'Firefox', origin: SITE, user: 'ana@example.com', status: 'changed', matches: [L('a', 'ana@example.com', { rev: 'r1' })] });
check('update: the person is told they have it', screen().includes(`${T('save.have')} ${T('save.changeBody', { browser: 'Firefox', host: 'www.example.com' })}`), JSON.stringify(screen()));
await press(T('save.update'));
check('update: that one, as it was', JSON.stringify(said) === '[[10,"save","a","r1",null]]', JSON.stringify(said));
await show({ n: 11, kind: 'save', browser: 'Firefox', origin: SITE, user: 'ana@example.com', status: 'new', matches: [] });
await press(T('save.never'));
check('never here', said[0]?.[1] === 'never');
await show({ n: 12, kind: 'save', browser: 'Firefox', origin: SITE, user: 'ana@example.com', status: 'same', matches: [L('a', 'ana@example.com', { rev: 'r1' })] });
check('the same: nothing to save', has(T('save.same')) && !has(T('save.save')) && !has(T('save.update')) && !has(T('save.anew')));
check('protected, and never an agent\'s', prop(nodes(T('save.same'))[0], 'protected') === true && prop(nodes(T('save.same'))[0], 'handsDeny') === 'never', JSON.stringify([prop(nodes(T('save.same'))[0], 'protected'), prop(nodes(T('save.same'))[0], 'handsDeny')]));
await show({ n: 13, kind: 'pick', browser: 'Chromium', origin: SITE, what: 'login', logins: [L('a', 'ana@example.com')] });
globalThis.__lordKey(0, 1, 'Enter', '\n', 'enter', 0); globalThis.__lordKey(0, 0, 'Enter', '', '', 0); await flush();
check('Enter says nothing', said.length === 0, JSON.stringify(said));
globalThis.__lordKey(0, 1, 'Escape', '', 'escape', 0); await flush();
check('Escape is a no', JSON.stringify(said.map((x) => x.slice(0, 2))) === '[[13,"cancel"]]', JSON.stringify(said));
// a browser that isn't linked asks with the vault locked: LordOS's code comes up at once when it opens, before the vault's own word
q = null;
globalThis.__lordWebpw({ ev: 'open', browser: 'Google Chrome' });
await flush();
check('open: which browser asks', has(T('open.titlePlain', { browser: 'Google Chrome' })), JSON.stringify(screen()));
await show({ n: 14, kind: 'pair', browser: 'Google Chrome', code: '135790', seconds: 120 });
come = '[{"id":0,"kind":"evt","data":{"ev":"unlocked","v":"main"}}]';
await new Promise((r) => setTimeout(r, 1300)); await flush();
await press(T('cancel'));
check('open: over, though the code took its place', screen().length === 0, JSON.stringify(screen()));
// several vaults: which one each login is in, as lord-server says it, and which one a new account goes to
const VS = [{ no: 0, title: '', color: '#0a84ff', icon: 'person', where: 'Passwords.kdbx' }, { no: 3, title: 'Work\u202e\nnow', color: '#30d158', icon: 'briefcase', where: 'Work.kdbx' }], FIRST = en['vaults.first'];
await show({ n: 20, kind: 'pair', browser: 'Firefox', code: '135790', seconds: 120, vaults: [VS[0]] });
check('pair: which vault it stays with', has(T('pair.stays', { vault: FIRST })), JSON.stringify(screen()));
await press(T('cancel'));
await show({ n: 21, kind: 'pick', browser: 'Chromium', origin: SITE, what: 'login', logins: [L('a', 'ana', { vault: 0 }), L('b', 'beto', { vault: 3, each: true })], vaults: VS });
check('pick: each login with its vault, on one line', has(FIRST) && has('Work now') && has(T('pick.until')), JSON.stringify(screen()));
await click(parents.get(parents.get(nodes('beto')[0])));
check('pick: one that asks every time, in its vault', has(T('pick.each')) && !has(T('pick.until')));
await press(T('pick.yes'));
check('pick: the one of the other vault', said[0]?.[2] === 'b', JSON.stringify(said));
await show({ n: 22, kind: 'pick', browser: 'Chromium', origin: SITE, what: 'login', logins: [L('a', 'ana', { vault: 0 })] });
check('with one vault nothing is said of it', !has(FIRST));
await press(T('pick.no'));
await show({ n: 23, kind: 'save', browser: 'Firefox', origin: SITE, user: 'nueva', status: 'new', matches: [], vaults: VS });
check('save: asked in which one', has(T('save.in')) && has(FIRST) && has('Work now'), JSON.stringify(screen()));
await press(T('save.save'));
check('save: the first one at first', into === 0 && said[0]?.[1] === 'save', JSON.stringify([into, said]));
await show({ n: 24, kind: 'save', browser: 'Firefox', origin: SITE, user: 'nueva', status: 'new', matches: [], vaults: VS });
await click(parents.get(parents.get(nodes('Work now')[0])));
await press(T('save.save'));
check('save: the chosen one', into === 3, String(into));
await show({ n: 25, kind: 'save', browser: 'Firefox', origin: SITE, user: 'otra', status: 'new', matches: [], vaults: VS });
await press(T('save.save'));
check('save: and it is remembered', into === 3, String(into));
await show({ n: 26, kind: 'save', browser: 'Firefox', origin: SITE, user: 'otra', status: 'new', matches: [], vaults: [VS[0]] });
await press(T('save.save'));
check('save: not one that isn\'t offered now', into === 0, String(into));
await show({ n: 27, kind: 'save', browser: 'Firefox', origin: SITE, user: 'ana', status: 'changed', matches: [L('a', 'ana', { rev: 'r1', vault: 3 })], vaults: VS });
check('update: which vault has it', has('Work now') && has(T('save.update')), JSON.stringify(screen()));
await press(T('save.later'));
await show({ n: 28, kind: 'pick', browser: 'Chromium', origin: SITE, what: 'login', logins: [L('a', 'ana', { vault: 1 }), L('b', 'ana', { vault: 2 })], vaults: [{ no: 1, title: 'Casa', where: 'a.kdbx' }, { no: 2, title: 'casa', where: 'b.kdbx' }] });
check('two of the same name say their file', has('Casa · a.kdbx') && has('casa · b.kdbx'), JSON.stringify(screen()));
await press(T('pick.no'));
globalThis.__lordWebpw({ ev: 'open', browser: 'Firefox', origin: SITE, vaults: [VS[0]] });
await flush();
check('open: which one it is linked through', has(T('open.which', { vault: FIRST, browser: 'Firefox' })), JSON.stringify(screen()));
come = '[{"id":0,"kind":"evt","data":{"ev":"unlocked","v":"main"}}]';
await new Promise((r) => setTimeout(r, 1300)); await flush();
for (let i = 0; i < 2; i++) globalThis.__lordWebpw({ ev: 'agent', browser: 'Firefox' });
await flush();
check('an agent just used the computer: why nothing was filled, once on the screen', nodes(T('agent.title', { browser: 'Firefox' })).length === 1 && has(T('agent.body')), JSON.stringify(screen()));
check('and an agent can\'t close it', prop(nodes(T('close'))[0], 'handsDeny') === 'never' && !rt.shellHasKeyboard());
await press(T('close'));
await show(null);
check('gone with its question', screen().length === 0);
process.exit(0);
