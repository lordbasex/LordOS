// mail_merge_scene.mjs — a scene of tests/textfield_menu_test.mjs (not run by itself): the mail merge sheet
// (apps/mail/MailMerge.jsx, the ribbon's Options → Mail merge) driven as a person would, over a made-up compose
// window (ctx): the people from the To field, the fields, the preview with its problems, the confirmation, one copy per
// person through ctx.actions.sendOne, a failure kept for Retry, and the cases where nothing may be sent. Prints
// "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import { enableShellLayers } from '../../sdk/layers.js';
import { MailMergeSheet } from '../../apps/mail/MailMerge.jsx';
import { commands } from '../../apps/mail/ribbon/merge.jsx';
import { emptyDoc, docEdit } from '../../apps/mail/richdoc.js';
import mailEn from '../../assets/locales/en/mail.json';

const { texts, parents, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 30)); for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const shellCatalog = lord.locale.catalog;
lord.locale.catalog = (lang, ns) => (lang === 'en' && ns === 'mail' ? JSON.stringify(mailEn) : shellCatalog(lang, ns));
const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const shown = (s) => [...texts].some(([id, x]) => String(x).includes(s) && inTree(id));
const nodes = (s) => [...texts].filter(([id, x]) => String(x) === s && inTree(id)).map(([id]) => id);
const click = async (id) => { __lordEvent('down', id, 2, 2, 0); __lordEvent('up', id, 2, 2, 0); await flush(); };
const clickText = async (s, done) => { const l = nodes(s); let n = l[l.length - 1]; for (let i = 0; n && i < 6 && !done(); i++, n = parents.get(n)) await click(n); };
const M = (k, v = {}) => Object.entries(v).reduce((s, [a, b]) => s.split(`{${a}}`).join(String(b)), mailEn[`ribbon.merge.${k}`]);

enableShellLayers();
await flush();

// the command
const cmd = commands[0];
check('the command: Options, its own group, a drawn icon, a sheet', commands.length === 1 && cmd.id === 'merge.start' && cmd.tab === 'options' && cmd.group === 'merge'
  && cmd.kind === 'button' && typeof cmd.icon === 'function' && !!mailEn[cmd.label.replace(/^mail\./, '')] && !!mailEn[cmd.hint.replace(/^mail\./, '')]);
let opened = null;
cmd.run({ sheet: (n) => { opened = n; }, d: {}, set() {} });
check('running it opens the sheet through ctx.sheet', opened && opened.type === MailMergeSheet && typeof opened.props.onClose === 'function');

// a made-up compose window
function world({ encrypt = false, keys = null, sendOne = 'ok', failFor = null } = {}) {
  const w = { sent: [], closed: 0, keyAsks: 0 };
  w.d = {
    acct: 'w1', to: [{ name: 'Olga', email: 'olga@friends.example' }, { name: 'Bob', email: 'bob@friends.example' }, { name: '', email: 'carol@friends.example' }],
    cc: [{ name: '', email: 'boss@work.example' }], bcc: [], subject: 'Party for {{name|friend}}', format: 'rich',
    doc: docEdit(emptyDoc(), 0, 0, 'Hi {{name|there}}, see you. Write to {{email}}.'), attachments: [],
  };
  w.ctx = {
    d: w.d, ed: null, th: {}, set: (p) => { Object.assign(w.d, p); }, sheet() {}, say() {}, fail() {},
    crypto: { encrypt, sign: false, kind: 'pgp' },
    actions: {
      draftNow: () => w.d,
      ...(sendOne ? { sendOne: async (patch, opts) => { if (failFor && patch.to[0].email === failFor) { const e = new Error('offline'); e.code = 'offline'; throw e; } w.sent.push({ patch, opts }); return { ok: true }; } } : {}),
      ...(keys ? { keysFor: async () => { w.keyAsks++; return keys; } } : {}),
    },
  };
  return w;
}
// one host for the whole scene: showing a world takes the sheet of the one before out of the tree
let key0 = 0, setWorld = null;
function Host() {
  const [cur, set] = React.useState(null);
  setWorld = set;
  return h(rt.View, { style: { width: 1000, height: 760 } }, cur ? h(MailMergeSheet, { key: cur.key, ctx: cur.w.ctx, onClose: () => { cur.w.closed++; } }) : null);
}
rt.render(h(Host));
await flush();
const show = async (w) => { setWorld({ key: ++key0, w }); await flush(); await flush(); };
const toPreview = async () => {
  await clickText(M('useTo', { count: 3 }), () => shown(M('count', { count: 3 })));
  await clickText(mailEn['setup.next'], () => shown(M('fieldsLead')));
  await clickText(mailEn['setup.next'], () => shown(M('nOf', { n: 1, count: 3 })));
};

// ---- the three steps and a clean run ----
let w = world();
await show(w);
check('it opens on the people: the title, the three steps, the limits', shown(M('title')) && shown(M('stepPeople')) && shown(M('stepPreview')) && shown(M('limits', { rows: 500, cols: 30, kb: 64 })));
await clickText(M('useTo', { count: 3 }), () => shown(M('count', { count: 3 })));
check('the To field as the list: three people, the address column found', shown(M('count', { count: 3 })) && shown('olga@friends.example') && shown(M('addrColumn')));
await clickText(mailEn['setup.next'], () => shown(M('fieldsLead')));
check('the fields: one token per column, the ones in use marked', shown('{{name}}') && shown('{{email}}') && shown(M('used')) && shown(M('toSubject')) && shown(M('toBody')));
await clickText(M('toSubject'), () => /\{\{name\}\}$/.test(w.d.subject));
check('a field button puts its token in the subject', /\{\{name\}\}$/.test(w.d.subject) || /\{\{email\}\}$/.test(w.d.subject), w.d.subject);
w.d.subject = 'Party for {{name|friend}}';
await clickText(mailEn['setup.next'], () => shown(M('nOf', { n: 1, count: 3 })));
check('the preview shows the first person\'s own copy', shown('Party for Olga') && shown('Hi Olga, see you. Write to olga@friends.example.') && shown('Olga <olga@friends.example>'));
check('nothing is sent by looking', w.sent.length === 0);
check('the draft has Cc: the box to keep it is offered, off', shown(M('keepCc', { count: 1 })));
await clickText(M('send', { count: 3 }), () => shown(M('confirmTitle', { count: 3 })));
check('Send asks first: how many and from which account', shown(M('confirmTitle', { count: 3 })) && w.sent.length === 0);
await clickText(mailEn['compose.send'], () => w.sent.length >= 3);
await flush();
check('one copy per person, each with only that person in To', w.sent.length === 3 && w.sent.every((s) => s.patch.to.length === 1)
  && w.sent.map((s) => s.patch.to[0].email).join() === 'olga@friends.example,bob@friends.example,carol@friends.example', JSON.stringify(w.sent.map((s) => s.patch.to)));
check('the fields are filled per person, the fallback where the cell is empty', w.sent[1].patch.subject === 'Party for Bob' && w.sent[2].patch.subject === 'Party for friend'
  && w.sent[2].patch.doc.text === 'Hi there, see you. Write to carol@friends.example.', JSON.stringify(w.sent[2].patch.subject));
check('no Cc or Bcc on the copies unless the person said so', w.sent.every((s) => s.patch.cc.length === 0 && s.patch.bcc.length === 0));
check('the draft itself still has its placeholders', w.d.doc.text.includes('{{name|there}}'));
check('the summary: three sent, none failed', shown(M('summary', { sent: 3, failed: 0, left: 0 })));
await clickText(mailEn['cals.done'], () => w.closed > 0);
check('Done closes the sheet', w.closed === 1);

// ---- a failure is kept for Retry, and nobody gets a second copy ----
w = world({ failFor: 'bob@friends.example' });
await show(w);
await toPreview();
await clickText(M('send', { count: 3 }), () => shown(M('confirmTitle', { count: 3 })));
await clickText(mailEn['compose.send'], () => shown(M('summary', { sent: 2, failed: 1, left: 0 })));
check('one failed: the summary says so, with the address and the reason', shown(M('summary', { sent: 2, failed: 1, left: 0 })) && shown('bob@friends.example: offline'));
w.ctx.actions.sendOne = async (patch) => { w.sent.push({ patch, again: true }); return { ok: true }; };
await clickText(M('retry', { count: 1 }), () => w.sent.some((s) => s.again));
await flush();
check('Retry sends only to the one who failed', w.sent.filter((s) => s.again).length === 1 && w.sent.find((s) => s.again).patch.to[0].email === 'bob@friends.example' && shown(M('summary', { sent: 3, failed: 0, left: 0 })));

// ---- a placeholder that would stay empty stops the merge ----
w = world();
w.d.doc = docEdit(emptyDoc(), 0, 0, 'Dear {{name}}, about {{nope}} and {{');
await show(w);
await toPreview();
check('the problems are listed: an unknown field, an empty cell, stray braces', shown(M('unknown', { fields: '{{nope}}' })) && shown(M('raw')) && shown('carol@friends.example (name)') && shown(M('fixFirst')));
await clickText(M('send', { count: 3 }), () => shown(M('confirmTitle', { count: 3 })));
check('and Send does nothing', !shown(M('confirmTitle', { count: 3 })) && w.sent.length === 0);

// ---- no way to send from this window: said, and nothing happens ----
w = world({ sendOne: null });
await show(w);
await toPreview();
check('without sendOne the reason is shown', shown(M('noSend')));
await clickText(M('send', { count: 3 }), () => shown(M('confirmTitle', { count: 3 })));
check('and Send is off', !shown(M('confirmTitle', { count: 3 })));

// ---- Encrypted on: only people with a key, never in clear without asking ----
w = world({ encrypt: true, keys: { 'olga@friends.example': true } });
await show(w);
await toPreview();
check('Encrypted on: the note and the box, off', shown(M('encryptNote')) && shown(M('clearToo')));
await clickText(M('send', { count: 3 }), () => shown(M('confirmTitle', { count: 3 })));
await clickText(mailEn['compose.send'], () => shown(M('summary', { sent: 1, failed: 0, left: 0 })));
await flush();
check('only the person whose key is known gets a copy, encrypted', w.keyAsks === 1 && w.sent.length === 1 && w.sent[0].patch.to[0].email === 'olga@friends.example' && w.sent[0].opts.encrypt === true,
  JSON.stringify(w.sent.map((s) => [s.patch.to[0].email, s.opts])));
check('the others are listed as held back', shown('bob@friends.example, carol@friends.example') && shown(M('summary', { sent: 1, failed: 0, left: 0 })));
w = world({ encrypt: true });
await show(w);
await toPreview();
await clickText(M('send', { count: 3 }), () => shown(M('confirmTitle', { count: 3 })));
await clickText(mailEn['compose.send'], () => shown(M('noKeyCheck')));
check('Encrypted on and no way to check keys: nothing is sent, and it says why', w.sent.length === 0 && shown(M('noKeyCheck')));
process.exit(0);
