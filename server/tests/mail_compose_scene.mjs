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
import { Compose } from '../../apps/mail/Compose.jsx';
import { MailSettings } from '../../apps/mail/Settings.jsx';
import { ScheduledList, useOutbox } from '../../apps/mail/Scheduled.jsx';
import { setMailPref } from '../../apps/mail/prefs.js';
import { mailTemplates, mailSignatures } from '../../apps/mail/store.js';
import { addTemplate } from '../../apps/mail/sigmodel.js';
import { docFromText } from '../../apps/mail/richdoc.js';
import mailEn from '../../assets/locales/en/mail.json';
import calEn from '../../assets/locales/en/calendar.json';
import remEn from '../../assets/locales/en/reminders.json';
import contactsEn from '../../assets/locales/en/contacts.json';
import filesEn from '../../assets/locales/en/files.json';

const { texts, parents, removed } = globalThis.__lordTest;
const fake = globalThis.__mailFake;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 30)); for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); };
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
const Win = ({ draft }) => h(rt.View, { style: { width: 1000, height: 700 } }, h(Compose, { draft }));
const show = async (draft) => { rt.render(h(Win, { key: ++key0, draft })); await flush(); await flush(); };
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

// ---- the Scheduled folder ----
const Sched = () => { const o = useOutbox(); return h(rt.View, { style: { width: 700, height: 500 } }, h(ScheduledList, { outbox: o })); };
rt.render(h(Sched, { key: ++key0 }));
await flush(); await flush();
check('Scheduled: the message, its time and actions', shown('Dinner') && shown(mailEn['sched.edit']) && shown(mailEn['sched.sendNow']) && shown(mailEn['sched.cancel']));
await clickText(mailEn['sched.cancel'], () => shown(tr('sched.cancelTitle', { subject: 'Dinner' })), -1);
check('Cancel asks first', shown(tr('sched.cancelTitle', { subject: 'Dinner' })));
await clickText(mailEn['sched.cancel'], () => !fake.outbox().some((x) => x.subject === 'Dinner'), -1);
await flush();
check('Cancel removes it', !fake.outbox().some((x) => x.subject === 'Dinner'), JSON.stringify(fake.outbox()));

// ---- Settings ----
rt.render(h(rt.View, { key: ++key0, style: { width: 1000, height: 700 } }, h(MailSettings, { initial: 'composing' })));
await flush();
check('Settings lists Templates and Spelling & Languages', shown(mailEn['settings.section.templates']) && shown(mailEn['settings.section.spelling']));
check('Composing: Undo send and the spelling warning', shown(mailEn['settings.undoSend']) && shown(mailEn['settings.warnSpelling']));
await clickText(mailEn['settings.section.signatures'], () => shown(mailEn['sig.forNew']), -1);
check('Signatures: the list, the editor, the defaults and where it goes', shown('Work') && shown(mailEn['sig.forNew']) && shown(mailEn['sig.forReply']) && shown(mailEn['sig.place']));
await clickText(mailEn['settings.section.templates'], () => shown('Weekly report'), -1);
check('Templates: the saved one', shown('Weekly report'));
await clickText(mailEn['settings.section.spelling'], () => shown(mailEn['spell.replacements']), -1);
check('Spelling: autocorrect, capitals and the replacements', shown(mailEn['spell.autocorrect']) && shown(mailEn['spell.capitalize']) && shown('teh') && shown('the'));
process.exit(0);
