// mail_draft_scene.mjs — a scene of tests/textfield_menu_test.mjs (not run by itself): a draft never loses text
// (docs/MAIL.md "Drafts never lose text"), over the made-up lord-maild of tests/mail_window_scene/pre.js. A copy on this
// computer a moment after the person stops typing, the draft on the server after a longer pause (and then no copy), a
// failed save shown in the status line with the copy kept, closing that waits for the save, what Mail offers when it
// opens, and Ctrl+S from the body. Prints "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import * as sdk from '@lordos/sdk';
import { enableShellLayers } from '../../sdk/layers.js';
import { Compose } from '../../apps/mail/Compose.jsx';
import { RecoveredDrafts } from '../../apps/mail/Recovered.jsx';
import { setMailPref } from '../../apps/mail/prefs.js';
import { draftOfEntry, LOCAL_IDLE_MS, SERVER_IDLE_MS } from '../../apps/mail/draftmodel.js';
import mailEn from '../../assets/locales/en/mail.json';

const { texts, parents, removed } = globalThis.__lordTest;
const fake = globalThis.__mailFake;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 30)); for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); };
const sleep = async (ms) => { await new Promise((res) => setTimeout(res, ms)); await flush(); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const shellCatalog = lord.locale.catalog;
lord.locale.catalog = (lang, ns) => (lang === 'en' && ns === 'mail' ? JSON.stringify(mailEn) : shellCatalog(lang, ns));
const key = async (name, chr = '', flags = 0) => { __lordKey(0, 1, name, chr, (chr || name).toLowerCase(), flags); __lordKey(0, 0, name, '', '', flags); await flush(); };
const type = async (s) => { for (const ch of s) await key(ch === ' ' ? 'space' : ch, ch); };
const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const count = (s) => [...texts].filter(([id, x]) => String(x).includes(s) && inTree(id)).length;
const nodes = (s) => [...texts].filter(([id, x]) => String(x) === s && inTree(id)).map(([id]) => id);
const click = async (id) => { __lordEvent('down', id, 2, 2, 0); __lordEvent('up', id, 2, 2, 0); await flush(); };
const clickText = async (s, done) => { const l = nodes(s); let n = l[l.length - 1]; for (let i = 0; n && i < 6 && !done(); i++, n = parents.get(n)) await click(n); };
const drafts = () => fake.reqs.filter((r) => r.op === 'draft');
const copyText = () => [...fake.recovery.values()].map((e) => e.src.doc?.t || e.src.body || '').join('|');

enableShellLayers();
setMailPref('compose', 'rich');
await flush();
let key0 = 0;
const show = async (draft) => { rt.render(h(rt.View, { key: ++key0, style: { width: 1000, height: 700 } }, h(Compose, { draft }))); await flush(); await flush(); };
const fresh = { acct: 'w1', to: [{ name: 'Olga', email: 'olga@friends.example' }], subject: 'Plans', noSignature: true };

// ---- the copy on this computer, then the server ----
await show(fresh);
check('an untouched window keeps nothing', fake.recovery.size === 0 && drafts().length === 0);
await type('first words');
check('while typing: nothing saved yet', fake.recovery.size === 0 && drafts().length === 0);
await sleep(LOCAL_IDLE_MS + 700);
check('a moment after the last key: a copy on this computer, with the text', fake.recovery.size === 1 && /first words/i.test(copyText()) && drafts().length === 0, copyText());
const e1 = [...fake.recovery.values()][0];
check('the copy is the window\'s state: account, recipient, subject', e1.v === 1 && e1.src.acct === 'w1' && e1.src.subject === 'Plans' && e1.src.to[0].email === 'olga@friends.example' && e1.at > 0);
await sleep(SERVER_IDLE_MS - LOCAL_IDLE_MS);
check('after a longer pause: the draft is on the server', drafts().length === 1 && /first words/i.test(drafts()[0].text), JSON.stringify(drafts().map((d) => d.text)));
check('and the copy is no longer needed', fake.recovery.size === 0);
check('the status line says when it was saved', [...texts.values()].some((x) => /^Draft saved at /.test(String(x)) || String(x).startsWith(mailEn['compose.savedAt'].split('{')[0])));

// ---- a save that fails is not silent, and the copy is kept ----
fake.fail.draft = 'offline';
await type(' and more');
await sleep(SERVER_IDLE_MS + 900);
check('the server refused: the status line says so', count(mailEn['compose.draftFailed']) >= 1, String(count(mailEn['compose.draftFailed'])));
check('and the copy on this computer has every word', fake.recovery.size === 1 && /first words and more/i.test(copyText()), copyText());
check('the copy knows the server draft it replaces', [...fake.recovery.values()][0].draftUid > 0);
// Ctrl+S from the body (the body has the keys: the window's own listener never saw it)
fake.fail.draft = '';
const before = drafts().length;
await key('s', '', 2);
await sleep(200);
check('Ctrl+S in the body saves the draft', drafts().length === before + 1 && /and more/.test(drafts()[drafts().length - 1].text));
check('saved: the warning goes and so does the copy', count(mailEn['compose.draftFailed']) === 0 && fake.recovery.size === 0);

// ---- closing waits for the save ----
await type(' last');
const n0 = drafts().length;
check('closing right after typing is held back', sdk.wm.close(null) === false);
await sleep(300);
check('the draft was saved before the window went', drafts().length === n0 + 1 && /last/.test(drafts()[drafts().length - 1].text));
check('then the window may close', sdk.wm.close(null) !== false);
// neither the server nor this computer can keep it: the window stays and says so
await show(fresh);
await type('only here');
fake.fail.draft = 'offline';
fake.fail.recovery = true;
check('closing with nowhere to save is held back', sdk.wm.close(null) === false);
await sleep(400);
check('and the window says the text is only in it', count(mailEn['compose.draftFailedBoth']) >= 1);
fake.fail.draft = '';
fake.fail.recovery = false;

// ---- Mail opens: what never reached the server is offered ----
fake.recovery.clear();
fake.recovery.set(4, { v: 1, at: Date.now() - 60000, src: { v: 1, format: 'rich', acct: 'w1', to: [{ name: '', email: 'pablo@work.example' }], cc: [], bcc: [], subject: 'Budget', doc: { t: 'Recovered words\n', r: [], s: [0], p: [{}, {}] } },
  lost: { attachments: 1, pictures: 0 } });
fake.recovery.set(5, { v: 1, at: Date.now(), src: { format: 'rich', doc: { t: '' }, to: [], subject: '' } });
const opened = [];
const realOpen = sdk.wm.open;
sdk.wm.open = (app, opts) => { opened.push({ app, opts }); return null; };
rt.render(h(rt.View, { key: ++key0, style: { width: 1000, height: 700 } }, h(RecoveredDrafts)));
await flush(); await flush();
check('the banner lists the draft with its subject and recipient', count('Budget · pablo@work.example') === 1 && count(mailEn['recover.title'].replace('{count}', '1')) === 1);
check('it says the files were not kept, and leaves the empty copy out', count(mailEn['recover.lost']) === 1);
await clickText(mailEn['recover.discard'], () => count(mailEn['recover.discardSure']) > 0);
check('Discard asks once more and removes nothing yet', count(mailEn['recover.discardSure']) === 1 && fake.recovery.has(4));
await clickText(mailEn['att.open'], () => opened.length > 0);
check('Open continues it in a compose window, with its slot', opened.length === 1 && opened[0].app === 'mail' && opened[0].opts.args.compose.recoverSlot === 4 && opened[0].opts.args.compose.src.subject === 'Budget');
sdk.wm.open = realOpen;
const d0 = drafts().length;
await show(draftOfEntry(fake.recovery.get(4), 4));
check('the compose window shows the recovered words', count('Recovered words') >= 1 && count('Budget') >= 1);
check('the copy stays until the server has the draft', fake.recovery.has(4));
await sleep(SERVER_IDLE_MS + 900);
// (the window shown before is still alive in this harness and retries its own save: counted apart, by subject)
const mineSaved = drafts().slice(d0).filter((d) => d.subject === 'Budget');
check('a save that failed is tried again once the server answers', drafts().slice(d0).some((d) => d.subject === 'Plans' && /Only here/.test(d.text)));
check('then the draft goes to the server and the copy is dropped', mineSaved.length === 1 && /Recovered words/.test(mineSaved[0].text) && !fake.recovery.has(4), JSON.stringify(drafts().slice(d0).map((d) => [d.subject, d.text, d.replace])));
process.exit(0);
