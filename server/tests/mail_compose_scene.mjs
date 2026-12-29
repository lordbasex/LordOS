// mail_compose_scene.mjs — a scene of tests/textfield_menu_test.mjs (not run by itself; Mail roadmap stage 2): the compose
// window over the made-up lord-maild of tests/mail_window_scene/pre.js. From as one pop-up with the label and address,
// the account's signature (migrated from the accounts file), typing in the rich text editor with bold and a list and no
// marks in the text, the HTML and plain text that are sent, autocorrect with a replacement and a capital, Undo send (the
// message waits in the outbox and Undo takes it back), schedule send (a preset, the time zone, the outbox entry with its
// src), templates, the Scheduled folder (Edit, Cancel), and the Settings sections Composing, Signatures, Templates and
// Spelling & languages. Prints "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import { enableShellLayers } from '../../sdk/layers.js';
import * as sdk from '@lordos/sdk';
import { AppWindowContext } from '../../sdk/components.jsx';
import { Compose } from '../../apps/mail/Compose.jsx';
import { MailSettings } from '../../apps/mail/Settings.jsx';
import { ScheduledList, useOutbox } from '../../apps/mail/Scheduled.jsx';
import { setMailPref, mailPrefs } from '../../apps/mail/prefs.js';
import { mailTemplates, mailSignatures } from '../../apps/mail/store.js';
import { addTemplate } from '../../apps/mail/sigmodel.js';
import { docFromText } from '../../apps/mail/richdoc.js';
import mailEn from '../../assets/locales/en/mail.json';
import calEn from '../../assets/locales/en/calendar.json';
import remEn from '../../assets/locales/en/reminders.json';
import contactsEn from '../../assets/locales/en/contacts.json';
import filesEn from '../../assets/locales/en/files.json';
import { flush } from './mail_flush.mjs';

const { texts, parents, removed } = globalThis.__lordTest;
const fake = globalThis.__mailFake;
const h = React.createElement;
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const CATS = { mail: mailEn, calendar: calEn, reminders: remEn, contacts: contactsEn, files: filesEn };
const shellCatalog = lord.locale.catalog;
lord.locale.catalog = (lang, ns) => (lang === 'en' && CATS[ns] ? JSON.stringify(CATS[ns]) : shellCatalog(lang, ns));
const tr = (k, v) => { let s = mailEn[k]; if (s && typeof s === 'object') s = (v && v.count === 1 ? s.one : s.other); return String(s || k).replace(/\{(\w+)\}/g, (m, x) => (v && x in v ? v[x] : m)); };

const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const nodes = (s) => [...texts].filter(([id, x]) => String(x) === s && inTree(id)).map(([id]) => id);
const shown = (s) => nodes(s).length > 0;
const allText = () => [...texts].filter(([id]) => inTree(id)).map(([, x]) => String(x)).join('');
const click = async (id) => { __lordEvent('down', id, 2, 2, 0); __lordEvent('up', id, 2, 2, 0); await flush(); };
const clickText = async (s, done, k = 0) => { const l = nodes(s); let n = l[k < 0 ? l.length + k : k]; for (let i = 0; n && i < 6 && !done(); i++, n = parents.get(n)) await click(n); };
const key = async (name, chr = '', flags = 0) => { __lordKey(0, 1, name, chr, (chr || name).toLowerCase(), flags); __lordKey(0, 0, name, '', '', flags); await flush(); };
const type = async (s) => { for (const ch of s) await key(ch === ' ' ? 'space' : ch, ch); };
const ctrl = 2;
const lastOp = (op) => [...fake.reqs].reverse().find((r) => r.op === op);

enableShellLayers();
setMailPref('compose', 'rich');
setMailPref('undoSend', 10);
setMailPref('replacements', [{ from: 'teh', to: 'the' }]);
await flush();
const reply = { acct: 'w1', kind: 'reply', to: [{ name: 'Nimbus Networks', email: 'team@nimbus.example' }], subject: 'Re: Migration proposal',
  quote: { head: 'On Monday Nimbus wrote:', text: 'Can we talk tomorrow?', quoted: true }, inReplyTo: '<m1@nimbus.example>', original: { acct: 'w1', folder: 'INBOX', uid: 1000 } };
let key0 = 0;
// One window at a time, each with an id of its own, and gone when the next one opens, as in LordOS. A rt.render() for each left
// them all alive with the same id (2026-12-29): one that closed itself, 1.4 s after its message was scheduled, closed the window
// being typed in, which made a recipient of half an address; and two that ask for the keys every 3 s wrote "Passwords is
// locked" while another window was being looked at. On a busy computer both fell between two lines of this scene.
let put;
const Stage = () => { const [el, set] = React.useState(null); put = set; return el; };
rt.render(h(Stage));
await flush();
const mount = (el) => put(h(AppWindowContext.Provider, { key: el.key, value: { id: `scene-${el.key}`, focused: true, args: null } }, el));
const Win = ({ draft }) => h(rt.View, { style: { width: 1000, height: 700 } }, h(Compose, { draft }));
const show = async (draft) => { mount(h(Win, { key: ++key0, draft })); await flush(); await flush(); };
await show(reply);

// ---- From, signature ----
check('From: the account\'s label and address in one pop-up', shown('Work') && shown('ana@work.example'));
check('the signature migrated from the accounts file', mailSignatures.get().list.some((s) => s.name === 'Work'), JSON.stringify(mailSignatures.get().list.map((s) => s.name)));
check('the reply starts with the signature and the quote', allText().includes('Ana Pérez · Work') && allText().includes('On Monday Nimbus wrote:') && allText().includes('Can we talk tomorrow?'));
check('no visible marks in the text', !/\*\*|^> /m.test(allText()));
check('the formatting bar', shown('B') && shown('I') && shown('U') && shown(mailEn['fmt.font.sans']));
// (Settings → Security redesign) an account with no key still shows the Signed / Encrypted pills, dimmed, with where to make one
check('no key yet: the pills are there, dimmed, and say how to get one', shown(mailEn['sec.composeNoKey']) && shown(`🔒 ${mailEn['crypto.encryptedPill']}`) && shown(mailEn['crypto.signedPill'].replace('{proto}', 'OpenPGP')));

// ---- typing: autocorrect, bold, list ----
await type('hello teh ');
check('autocorrect: a replacement and a capital at the start', allText().includes('Hello the '), allText().slice(0, 80));
await key('b', '', ctrl);
await type('team');
await key('b', '', ctrl);
await type(' ok');
await key('Enter', '');
await key('8', '', ctrl | 1);
await type('one');
await key('Enter', '');
await type('two');

// ---- the From pop-up opens and Escape closes it, nothing else ----
await clickText('ana@work.example', () => shown('ana@home.example'), -1);
check('the From pop-up lists each account with its address', shown('Personal') && shown('ana@home.example'));
await key('Escape', '');
check('Escape closes it and opens nothing else', !shown('ana@home.example') && !shown(mailEn['fmt.linkTitle']), String(shown(mailEn['fmt.linkTitle'])));

// ---- Undo send ----
await clickText(`➤ ${mailEn['compose.send']}`, () => !!lastOp('send'));
let s1 = lastOp('send');
check('Send asks lord-maild to hold it for Undo', s1 && s1.hold === true && s1.sendAt > Date.now(), JSON.stringify(s1 && { hold: s1.hold, sendAt: s1.sendAt }));
check('the HTML: bold, a list, the quote, escaped, no marks', s1 && /<b>team<\/b>/.test(s1.html) && /<ul[^>]*><li>one<\/li><li>two<\/li><\/ul>/.test(s1.html) && /<blockquote/.test(s1.html) && !/\*\*/.test(s1.html), s1 && s1.html.slice(0, 400));
check('the plain text alternative', s1 && /Hello the team ok\n• one\n• two/.test(s1.text) && /> Can we talk tomorrow\?/.test(s1.text), s1 && JSON.stringify(s1.text.slice(0, 120)));
check('the reply keeps its threading and its src', s1 && s1.inReplyTo === '<m1@nimbus.example>' && s1.src && s1.src.format === 'rich' && s1.src.doc && s1.src.doc.t.includes('Hello the team'));
check('the countdown with Undo', [...texts.values()].some((x) => /^Sending in \d+ seconds?…$/.test(String(x))) && shown(mailEn['compose.undo']));
await clickText(mailEn['compose.undo'], () => !!lastOp('outbox-cancel'));
check('Undo takes it back from the outbox', lastOp('outbox-cancel')?.id === 0 && fake.outbox().length === 0);
check('the window stays to go on writing', shown(mailEn['compose.undone']));

// ---- spelling warning off here (no checker in the stub); templates ----
mailTemplates.set((t) => addTemplate(t, { name: 'Weekly', subject: 'Weekly report', doc: docFromText('Done this week:') }));
await flush();
check('Templates menu', shown(mailEn['tpl.menu']));

// ---- schedule send (rt.render adds a root: the newest window's nodes are the last ones) ----
await show({ acct: 'h1', to: [{ name: '', email: 'olga@friends.example' }], subject: 'Dinner' });
check('From follows the draft\'s account', shown('Personal') && shown('ana@home.example'));
await clickText(`🕘 ${mailEn['compose.later']}`, () => shown(mailEn['schedule.title']), -1);
check('the schedule sheet: presets, time, zone', shown(mailEn['schedule.title']) && shown(mailEn['schedule.preset.tomorrowMorning']) && shown(mailEn['schedule.time']) && shown(mailEn['schedule.zone']));
check('only the schedule sheet (a string sheet state is no link: String.prototype.link)', !shown(mailEn['fmt.linkTitle']));
check('the time zones come from lord-maild', fake.reqs.some((r) => r.op === 'tz-zones'));
check('the note says who sends it', shown(mailEn['schedule.noteImap']));
await clickText(mailEn['schedule.preset.tomorrowMorning'], () => !!fake.reqs.find((r) => r.op === 'send' && r.subject === 'Dinner'), -1);
const s2 = fake.reqs.find((r) => r.op === 'send' && r.subject === 'Dinner');
const want = new Date(); want.setDate(want.getDate() + 1); want.setHours(8, 0, 0, 0);
check('scheduled for tomorrow at 8:00 through tz', s2 && s2.sendAt === want.getTime() && !s2.hold && fake.reqs.some((r) => r.op === 'tz'), JSON.stringify(s2 && s2.sendAt));
check('the scheduled message keeps its src for Edit', s2 && s2.src && s2.src.subject === 'Dinner' && s2.src.acct === 'h1');
check('the outbox has it', fake.outbox().some((x) => x.subject === 'Dinner'));

// ---- (review 2026-12-05) Send with a typed address only in Cc: committed and sent in the same call ----
await show({ acct: 'w1', to: [], cc: [], subject: 'Cc only', options: { show: { cc: true } } });
{
  // a press in Cc's field gives it the keys (To had them: a new message)
  const kids = new Map();
  for (const [c, p] of parents) if (inTree(c)) { if (!kids.has(p)) kids.set(p, []); kids.get(p).push(c); }
  const under = (n, out = []) => { for (const c of kids.get(n) || []) { out.push(c); under(c, out); } return out; };
  let label = nodes(mailEn['compose.cc']).pop();
  while (label && (kids.get(parents.get(label)) || []).length < 2) label = parents.get(label);
  const row = parents.get(label);
  const inField = under((kids.get(row) || [])[1] || -1);
  for (const n of inField) { __lordEvent('down', n, 2, 2, 0); __lordEvent('up', n, 2, 2, 0); }
  await flush();
  await type('bob@friends.example');
  const before = fake.reqs.filter((r) => r.op === 'send').length;
  await clickText(`➤ ${mailEn['compose.send']}`, () => fake.reqs.filter((r) => r.op === 'send').length > before, -1);
  const s3 = fake.reqs.filter((r) => r.op === 'send')[before];
  check('Send with a typed address only in Cc: sent to it, no "Add at least one recipient"',
    !!s3 && JSON.stringify(s3.cc || []).includes('bob@friends.example') && !shown(mailEn['compose.noRecipients']),
    JSON.stringify(s3 ? { to: s3.to, cc: s3.cc } : { none: true, noRecipients: shown(mailEn['compose.noRecipients']), typed: allText().includes('bob@friends.example') }));
}

// ---- the Scheduled folder ----
const Sched = () => { const o = useOutbox(); return h(rt.View, { style: { width: 700, height: 500 } }, h(ScheduledList, { outbox: o })); };
mount(h(Sched, { key: ++key0 }));
await flush(); await flush();
check('Scheduled: the message, its time and actions', shown('Dinner') && shown(mailEn['sched.edit']) && shown(mailEn['sched.sendNow']) && shown(mailEn['sched.cancel']));
await clickText(mailEn['sched.cancel'], () => shown(tr('sched.cancelTitle', { subject: 'Dinner' })), -1);
check('Cancel asks first', shown(tr('sched.cancelTitle', { subject: 'Dinner' })));
await clickText(mailEn['sched.cancel'], () => !fake.outbox().some((x) => x.subject === 'Dinner'), -1);
await flush();
check('Cancel removes it', !fake.outbox().some((x) => x.subject === 'Dinner'), JSON.stringify(fake.outbox()));

// ---- Settings ----
mount(h(rt.View, { key: ++key0, style: { width: 1000, height: 700 } }, h(MailSettings, { initial: 'composing' })));
await flush();
check('Settings lists Templates and Spelling & Languages', shown(mailEn['settings.section.templates']) && shown(mailEn['settings.section.spelling']));
check('Composing: Undo send and the spelling warning', shown(mailEn['settings.undoSend']) && shown(mailEn['settings.warnSpelling']));
await clickText(mailEn['settings.section.signatures'], () => shown(mailEn['sig.forNew']), -1);
check('Signatures: the list, the editor, the defaults and where it goes', shown('Work') && shown(mailEn['sig.forNew']) && shown(mailEn['sig.forReply']) && shown(mailEn['sig.place']));
await clickText(mailEn['settings.section.templates'], () => shown('Weekly report'), -1);
check('Templates: the saved one', shown('Weekly report'));
await clickText(mailEn['settings.section.spelling'], () => shown(mailEn['spell.replacements']), -1);
check('Spelling: autocorrect, capitals and the replacements', shown(mailEn['spell.autocorrect']) && shown(mailEn['spell.capitalize']) && shown('teh') && shown('the'));

// ---- a reply to an HTML message keeps the original's look (quotemodel.js) ----
const cell = (x, s) => ({ t: 'td', ...(s ? { s } : {}), c: [{ t: 'x', x }] });
const tree = { v: 1, colors: 1, remote: ['https://img.example/logo.png'], links: [{ h: 'https://example.org/rates' }], stats: { nodes: 9 },
  blocks: [{ t: 'blk', c: [{ t: 'x', x: 'Rates from October', s: { _: 0, b: 1, fs: 18 } }] },
    { t: 'tbl', cp: 4, s: { _: 0, sp: 0 }, c: [{ t: 'tr', c: [cell('Market'), cell('USD')] }, { t: 'tr', c: [cell('Ecuador'), cell('$0.0113')] }] },
    { t: 'blk', c: [{ t: 'x', x: 'See the table', l: 0 }, { t: 'img', src: 'cid:chart', alt: 'Chart' }, { t: 'img', src: 'r:0', w: 80, h: 20, alt: 'Logo' }] }] };
const replyHtml = { ...reply, subject: 'Re: Rates', quote: { head: 'On Tuesday TechXpert wrote:', text: 'Rates from October\nMarket USD\nEcuador $0.0113', quoted: true, html: tree } };
const before = fake.reqs.length;
await show(replyHtml);
check('HTML mode: the original in a block of its own, as it looked', shown(mailEn['compose.original']) && shown(mailEn['compose.original.remove']) && shown('Ecuador') && shown('$0.0113') && shown('Rates from October'));
check('not flattened into the editor as quoted text', !allText().includes('Market USD') && shown(mailEn['compose.rich']) && mailEn['compose.rich'] === 'HTML');
check('a picture that is not sent again shows as its description', shown('[Chart]'));
check('no remote picture is asked for while writing', !fake.reqs.slice(before).some((r) => r.op === 'image' && String(r.src).startsWith('r:')), JSON.stringify(fake.reqs.slice(before).filter((r) => r.op === 'image')));
await type('thanks');
const sentRates = () => [...fake.reqs].reverse().find((r) => r.op === 'send' && r.subject === 'Re: Rates');
await clickText(`➤ ${mailEn['compose.send']}`, () => !!sentRates(), -1);
const s3 = sentRates();
check('the HTML that is sent: own words, the header line, then the original as a table inside a blockquote',
  s3 && /hanks/.test(s3.html) && s3.html.indexOf('hanks') < s3.html.indexOf('On Tuesday TechXpert wrote:') && /<blockquote[^>]*><div[^>]*>.*<table .*<td[^>]*>Ecuador<\/td><td[^>]*>\$0\.0113<\/td>.*<\/blockquote>$/.test(s3.html),
  s3 && s3.html.slice(0, 600));
check('its link is the cleaned one, its remote picture keeps its address, the inline one is its description',
  s3 && s3.html.includes('<a href="https://example.org/rates">See the table</a>') && s3.html.includes('<img src="https://img.example/logo.png" alt="Logo" width="80" height="20"') && s3.html.includes('[Chart]') && !s3.html.includes('cid:chart'));
check('the plain text alternative quotes it as before', s3 && /hanks/.test(s3.text) && /On Tuesday TechXpert wrote:\n> Rates from October\n> Market USD\n> Ecuador \$0\.0113/.test(s3.text), s3 && JSON.stringify(s3.text));
check('Undo send keeps the original with the message (its src, for Edit)', s3 && s3.src && s3.src.orig && typeof s3.src.orig.tree === 'string' && JSON.parse(s3.src.orig.tree).blocks.length === 3 && s3.src.orig.head === 'On Tuesday TechXpert wrote:');
// a scheduled message opened again (Edit) brings its original back
await show({ src: JSON.parse(JSON.stringify(s3.src)) });
check('Edit of a held or scheduled message shows the original again', nodes('Ecuador').length === 1, `${nodes('Ecuador').length}`);
// folded away, then taken out of the message (texts of the windows shown before stay in the test's table: counted)
const count = (x) => nodes(x).length;
const O = mailEn['compose.original'];
let c0 = count('Ecuador'), c1 = count(mailEn['compose.original.show']);
await clickText(mailEn['compose.original.hide'], () => count('Ecuador') < c0, -1);
check('Hide folds it away', count('Ecuador') === c0 - 1 && count(mailEn['compose.original.show']) === c1 + 1, `${count('Ecuador')} ${c0}`);
c0 = count(O);
await clickText(mailEn['compose.original.remove'], () => count(O) < c0, -1);
check('Remove takes the original out', count(O) === c0 - 1, `${count(O)} ${c0}`);
// Markdown and plain text keep the plain quote; leaving HTML mode moves the original into the text
await show(replyHtml);
c0 = count(O);
await clickText(mailEn['compose.plain'], () => count(O) < c0, -1);
check('leaving HTML mode: the original becomes quoted text', count(O) === c0 - 1 && allText().includes('> Ecuador $0.0113'), `${count(O)} ${c0}`);
setMailPref('compose', 'plain');
await flush();
await show({ ...replyHtml, body: `\n\nOn Tuesday TechXpert wrote:\n> Only as plain text` });
check('a reply started in plain text is quoted as text', !shown(O) && allText().includes('> Only as plain text'));
setMailPref('compose', 'rich');
await flush();
// a message with no HTML is quoted in the editor, as before
await show(reply);
check('no HTML in the original: quoted in the editor as before', !shown(O) && shown('Can we talk tomorrow?'), `${count(O)}`);

// ---- a key that lost its private part (LordOS before 0.8.10.4 didn't save it) ----
{
  const SEND = `➤ ${mailEn['compose.send']}`, press = (x) => click(parents.get(nodes(x).pop()));
  const LOST = mailEn['crypto.err.key-lost'], SIGNED = 'OpenPGP', sends = () => fake.reqs.filter((r) => r.op === 'send').length;
  const pillS = tr('crypto.signedPill', { proto: SIGNED }), pillE = `🔒 ${mailEn['crypto.encryptedPill']}`;
  const lostKey = { eid: 'L1', kind: 'pgp', id: 'F'.repeat(40), email: 'ana@work.example', created: 1900000001, expires: 0, revoked: false, trash: false, lost: true, pub: '-----BEGIN PGP PUBLIC KEY BLOCK-----\n\nTE9TVA==\n-----END PGP PUBLIC KEY BLOCK-----' };
  fake.cryptoKeys.length = 0; fake.cryptoKeys.push(lostKey);
  setMailPref('undoSend', 0); setMailPref('signAll', true); setMailPref('encryptWhenAll', true); setMailPref('attachKey', true);
  await flush();
  let c;
  await show(reply);
  check('Compose says that the key was lost', count(LOST) === 1, `${count(LOST)}`);
  let k = sends();
  c = count(LOST);
  await clickText(SEND, () => count(LOST) > c, -1);
  check('set to sign and encrypt always: nothing is sent, and why is said', sends() === k && count(LOST) > c, `${sends()} ${k}`);
  await press(pillS);
  await clickText(SEND, () => sends() > k, -1);
  check('Signed taken off: Encrypted still holds it', sends() === k, `${sends()} ${k}`);
  await press(pillE);
  await clickText(SEND, () => sends() > k, -1);
  check('both taken off by the person: it goes, with no key in it', sends() === k + 1 && !lastOp('send').crypto && !JSON.stringify(lastOp('send')).includes('TE9TVA'), `${sends()} ${k} ${JSON.stringify(lastOp('send')).slice(0, 300)}`);
  mount(h(rt.View, { key: ++key0, style: { width: 1000, height: 700 } }, h(MailSettings, { initial: 'security' })));
  await flush();
  check('Settings → Security: not ready, said, and a new one can be made', !shown(mailEn['sec.state.ready']) && shown(LOST) && shown(mailEn['crypto.create']));
  // ---- Passwords is locked, as it does by itself after some minutes: the account's keys can't be read ----
  const LOCKED = mailEn['crypto.err.locked'];
  const whole = { ...lostKey, eid: 'W1', lost: false, pub: lostKey.pub.replace('TE9TVA==', 'V0hPTEU=') };
  fake.cryptoKeys.length = 0; fake.cryptoKeys.push(whole);
  setMailPref('attachKey', false);
  fake.fail.keys = 'locked'; fake.fail.knows = ['team@nimbus.example'];
  await flush();
  await show(reply);
  check('Passwords locked, set to sign and encrypt: said in the window', count(LOCKED) === 1, `${count(LOCKED)}`);
  k = sends(); c = count(LOCKED);
  await clickText(SEND, () => count(LOCKED) > c || sends() > k, -1);
  check('Send sends nothing in clear, and says why', sends() === k && count(LOCKED) > c, `${sends()} ${k}`);
  await key('return', '', ctrl);
  check('nor does Ctrl+Return', sends() === k, `${sends()} ${k}`);
  fake.fail.keys = '';                                    // unlocked: Mail finds out by itself
  for (let i = 0; i < 40 && count(LOCKED) > c - 1; i++) await new Promise((res) => setTimeout(res, 100));
  await flush();
  check('unlocked: the window clears by itself', count(LOCKED) === c - 1, `${count(LOCKED)} ${c}`);
  await clickText(SEND, () => sends() > k, -1);
  check('and it goes signed and encrypted', sends() === k + 1 && lastOp('send').crypto?.sign === 'pgp' && lastOp('send').crypto?.encrypt === true, JSON.stringify(lastOp('send').crypto));
  fake.fail.keys = 'helper';
  await flush(); await show(reply);
  k = sends();
  await clickText(SEND, () => sends() > k, -1);
  check('any other failure holds it too', sends() === k, `${sends()} ${k}`);
  // there is a vault and it can't be read now (too many files open, its permissions): that isn't "there never was a key"
  const UNREAD = sdk.t('passwords.unlock.unreadable');
  fake.fail.keys = 'vault-unreadable';
  await flush(); await show(reply);
  k = sends();
  check('Passwords can\'t be read: said in the window', count(UNREAD) === 1, `${count(UNREAD)}`);
  await clickText(SEND, () => sends() > k || count(UNREAD) > 1, -1);
  check('and nothing is sent', sends() === k && count(UNREAD) > 1, `${sends()} ${k}`);
  const kept = ++key0;
  mount(h(rt.View, { key: kept, style: { width: 1000, height: 700 } }, h(MailSettings, { initial: 'security' })));
  await flush(); await flush();
  check('Settings → Security says it too, never that the account has no key', shown(UNREAD) && !shown(mailEn['sec.state.none']), `${count(UNREAD)} ${count(mailEn['sec.state.none'])}`);
  await show(reply);
  k = sends();
  await press(pillS); await press(pillE);
  await clickText(SEND, () => sends() > k, -1);
  check('the person takes both off: it goes', sends() === k + 1 && !lastOp('send').crypto, JSON.stringify(lastOp('send').crypto));
  // pressed before the answer about the keys: it is said, and it never goes by itself later (an agent's press would pass for
  // the person's)
  fake.fail.keys = ''; fake.fail.hold = ['crypto-keys'];
  await flush(); await show(reply);
  k = sends();
  await clickText(SEND, () => sends() > k, -1);
  check('Send before the keys are known sends nothing', sends() === k && shown(mailEn['crypto.err.no-grant']), `${sends()} ${k}`);
  fake.fail.hold = [];
  while (fake.release()) await flush();
  await flush(); await flush();
  check('nor by itself when they are, and the note goes', sends() === k && !shown(mailEn['crypto.err.no-grant']), `${sends()} ${k}`);
  await clickText(SEND, () => sends() > k, -1);
  check('pressed again it goes signed and encrypted', sends() === k + 1 && lastOp('send').crypto?.sign === 'pgp' && lastOp('send').crypto?.encrypt === true, JSON.stringify(lastOp('send').crypto));
  // the recipients' keys can't be looked up: Encrypted doesn't become clear
  fake.fail.lookup = 'helper';
  await flush(); await show(reply);
  k = sends();
  await clickText(SEND, () => sends() > k, -1);
  check('the recipients\' keys can\'t be looked up: nothing goes in clear', sends() === k, `${sends()} ${k}`);
  fake.fail.lookup = '';
  // nobody who didn't ask for it is asked anything
  setMailPref('signAll', false); setMailPref('encryptWhenAll', false);
  fake.fail.keys = 'locked';
  await flush();
  await show(reply);
  k = sends();
  await clickText(SEND, () => sends() > k, -1);
  check('with neither choice on, a locked Passwords changes nothing', sends() === k + 1 && !shown(LOCKED) && !lastOp('send').crypto, `${sends()} ${k} ${count(LOCKED)} ${JSON.stringify(lastOp('send').crypto)}`);
  setMailPref('signAll', true); setMailPref('encryptWhenAll', true);
  fake.fail.keys = 'no-vault';
  await flush();
  await show(reply);
  k = sends();
  await clickText(SEND, () => sends() > k, -1);
  check('without Passwords set up there never was a key: it goes as always', sends() === k + 1 && !shown(mailEn['crypto.err.no-vault']), `${sends()} ${k}`);
  fake.fail.keys = ''; fake.cryptoKeys.length = 0;
  await flush(); await show(reply);
  k = sends();
  await clickText(SEND, () => sends() > k, -1);
  check('nor with an account that has no key', sends() === k + 1 && !lastOp('send').crypto, `${sends()} ${k}`);
  fake.fail.knows = [];
  setMailPref('signAll', false); setMailPref('encryptWhenAll', false); setMailPref('attachKey', false); setMailPref('undoSend', 10);
  await flush();
}

// ---- Settings → Appearance ----
mount(h(rt.View, { key: ++key0, style: { width: 1000, height: 700 } }, h(MailSettings, { initial: 'appearance' })));
await flush();
check('Settings → Appearance with System, Light and Dark', shown(mailEn['settings.appearance']) && shown(mailEn['settings.appearance.system']) && shown(mailEn['settings.appearance.light']) && shown(mailEn['settings.appearance.dark']));
await clickText(mailEn['settings.appearance.light'], () => mailPrefs.get().appearance === 'light', -1);
check('choosing Light is kept', mailPrefs.get().appearance === 'light', mailPrefs.get().appearance);
// the SDK's AppAppearance (what Mail's windows are wrapped in, index.jsx): the tokens a window draws with
const Probe = ({ tag }) => { const th = sdk.useTheme(); return h(rt.Text, null, `${tag}:${th.mode}:${th.windowBg}:${th.accent}`); };
const outer = sdk.DEFAULT_TOKENS;
mount(h(rt.View, { key: ++key0 }, ['system', 'light', 'dark'].map((a) => h(sdk.AppAppearance, { key: a, appearance: a }, h(Probe, { tag: a })))));
await flush();
check('AppAppearance: system keeps the theme, light and dark draw in their own mode with the theme\'s accent',
  shown(`system:${outer.mode}:${outer.windowBg}:${outer.accent}`) && shown(`light:light:#ffffff:${outer.accent}`) && shown(`dark:dark:${outer.windowBg}:${outer.accent}`),
  [...texts.values()].filter((x) => /^(system|light|dark):/.test(String(x))).join(' '));
setMailPref('appearance', 'system');
process.exit(0);
