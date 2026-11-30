// Mail's signatures, templates and schedule send (apps/mail/sigmodel.js, schedulemodel.js; Mail roadmap stage 2), from
// server/: node tests/mail_sig_model_test.mjs
import assert from 'node:assert/strict';
import { normalizeSignatures, migrateSignatures, sigFor, addSignature, updateSignature, removeSignature, setSigDefault, normalizeTemplates, addTemplate, removeTemplate, renameTemplate, SIG_MAX } from '../../apps/mail/sigmodel.js';
import { schedulePresets, validWall, scheduleProblem, parseTime, undoDelay, followDue, zoneChoices, zoneCity, utcOffsetLabel, scheduledRows, localMs } from '../../apps/mail/schedulemodel.js';
import { docParse, docFromText, docToText, docFormat, rangeHas } from '../../apps/mail/richdoc.js';

let n = 0;
const eq = (a, b, m) => { assert.deepEqual(a, b, m); n++; };
const ok = (c, m) => { assert.ok(c, m); n++; };
let seed = 1;
const rnd = () => { seed = (seed * 16807) % 2147483647; return seed / 2147483647; };

// version 1 comes from the accounts file's markdown signature
const accts = [{ id: 'w1', name: 'Work', email: 'a@w.example', signature: '**Ana** · [site](https://w.example)' }, { id: 'h1', email: 'a@h.example', signature: '' }, { id: 'x' }];
const m = migrateSignatures(accts);
eq(m.list.length, 1, 'one signature: the account with one');
eq(m.list[0].name, 'Work');
eq(m.defaults, { w1: { new: m.list[0].id, reply: m.list[0].id } }, 'the default for its new messages and replies');
const d0 = docParse(m.list[0].doc);
eq(docToText(d0), 'Ana · site <https://w.example>', 'markdown marks gone');
ok(rangeHas(d0, 0, 3, 'b'), 'the bold kept');
eq(normalizeSignatures(null, accts).list.length, 1, 'no file: migrated');
eq(normalizeSignatures({ v: 1, list: [] }, accts).list.length, 0, 'a file, even empty, wins');
// validation
const raw = { v: 1, place: 'below', list: [{ id: 'a1', name: ' Main\n', doc: { t: 'x', r: [[0, 1]], s: [{}] } }, { id: 'a1', name: 'dup' }, { id: '../x', name: 'bad' }, { id: 'b2', name: '', doc: 7 }],
  defaults: { w1: { new: 'a1', reply: 'zz' }, h1: 'x' } };
const s = normalizeSignatures(raw);
eq(s.list.map((x) => x.id), ['a1', 'b2'], 'bad and repeated ids dropped');
eq(s.list[0].name, 'Main'); eq(s.list[1].name, 'b2', 'no name: its id');
eq(s.defaults, { w1: { new: 'a1', reply: '' } }, 'a default naming no signature is cleared');
eq(s.place, 'below');
eq(normalizeSignatures({ v: 1, place: 'x' }).place, 'above');
// editing
let e = addSignature(s, 'Short', docFromText('A.'), rnd);
const short = e.list[2];
ok(short && short.name === 'Short');
e = setSigDefault(e, 'h1', 'reply', short.id);
eq(sigFor(e, 'h1', 'reply').id, short.id); eq(sigFor(e, 'h1', 'new'), null);
eq(sigFor(e, 'w1', 'new').id, 'a1');
e = setSigDefault(e, 'h1', 'new', 'nope');
eq(e.defaults.h1.new, '', 'only an existing signature');
e = updateSignature(e, short.id, { name: 'Brief', doc: docFormat(docFromText('B.'), 0, 2, { b: true }) });
eq(e.list[2].name, 'Brief'); ok(rangeHas(docParse(e.list[2].doc), 0, 2, 'b'));
e = removeSignature(e, short.id);
eq(e.defaults.h1, { new: '', reply: '' }, 'a removed signature is no account\'s default');
let full = s;
for (let i = 0; i < 60; i++) full = addSignature(full, `s${i}`, docFromText('x'), rnd);
eq(full.list.length, SIG_MAX, 'at most 50');
// templates
let tp = normalizeTemplates({ list: [{ id: 't1', name: 'Invoice', subject: 'Your invoice\r\n', doc: { t: 'Hi', r: [[0, 2]], s: [{}] } }, { id: 'T!' }] });
eq(tp.list.length, 1); eq(tp.list[0].subject, 'Your invoice  ');
tp = addTemplate(tp, { name: '', subject: 'Weekly report', doc: docFromText('Done this week:') }, rnd);
eq(tp.list[1].name, 'Weekly report', 'no name: the subject');
eq(addTemplate(tp, { name: 'x', subject: '', doc: docFromText('  ') }, rnd).list.length, 2, 'an empty body is not kept');
tp = renameTemplate(tp, 't1', 'Bill');
eq(tp.list[0].name, 'Bill');
eq(removeTemplate(tp, 't1').list.length, 1);
eq(normalizeTemplates('junk').list, []);

// schedule send
const now = new Date(2026, 10, 30, 15, 20).getTime();         // a Monday
const pre = schedulePresets(now, 1);
eq(pre.map((p) => p.id), ['tomorrowMorning', 'tomorrowAfternoon', 'nextWeek']);
eq(pre[0].wall, { y: 2026, mo: 12, d: 1, h: 8, mi: 0 });
eq(pre[1].wall.h, 13);
eq(pre[2].wall, { y: 2026, mo: 12, d: 7, h: 8, mi: 0 }, 'next Monday, a week ahead on a Monday');
eq(schedulePresets(new Date(2026, 11, 3).getTime(), 1)[2].wall.d, 7, 'from a Thursday: the coming Monday');
eq(schedulePresets(new Date(2026, 11, 3).getTime(), 0)[2].wall.d, 6, 'the week starts on Sunday');
ok(validWall({ y: 2026, mo: 2, d: 28, h: 23, mi: 59 })); ok(!validWall({ y: 2026, mo: 2, d: 30, h: 1, mi: 0 }), 'no February 30');
ok(!validWall({ y: 2026, mo: 1, d: 1, h: 24, mi: 0 })); ok(!validWall({ y: 2026, mo: 1, d: 1, h: 1.5, mi: 0 })); ok(!validWall(null));
eq(scheduleProblem(now + 30000, now), 'past', 'at least a minute ahead');
eq(scheduleProblem(now + 3600000, now), null);
eq(scheduleProblem(now + 6 * 365 * 86400000, now), 'far');
eq(scheduleProblem(NaN, now), 'past');
eq(parseTime('9:30'), { h: 9, mi: 30 }); eq(parseTime('09.05'), { h: 9, mi: 5 }); eq(parseTime('17'), { h: 17, mi: 0 }); eq(parseTime('25:00'), null); eq(parseTime('9:75'), null); eq(parseTime('x'), null);
eq(undoDelay(20), 20); eq(undoDelay(7), 10);
eq(followDue(now, 3), now + 3 * 86400000); eq(followDue(now, 0), now + 86400000); eq(followDue(now, 9999), now + 365 * 86400000);
eq(zoneChoices(['Europe/Madrid', 'America/Argentina/Buenos_Aires', 'Asia/Tokyo'], 'America/Argentina/Buenos_Aires'), ['America/Argentina/Buenos_Aires', 'Asia/Tokyo', 'Europe/Madrid'], 'the computer\'s first');
eq(zoneChoices(['Europe/Madrid', 'Asia/Tokyo'], '', 'mad'), ['Europe/Madrid']);
eq(zoneCity('America/Argentina/Buenos_Aires'), 'Buenos Aires');
eq(utcOffsetLabel(-10800), 'UTC−3'); eq(utcOffsetLabel(19800), 'UTC+5:30'); eq(utcOffsetLabel(0), 'UTC');
eq(localMs({ y: 2026, mo: 12, d: 7, h: 9, mi: 30 }), new Date(2026, 11, 7, 9, 30).getTime());
const rows = scheduledRows([{ id: 2, acct: 'w1', sendAt: 300 }, { id: 1, acct: 'h1', sendAt: 100 }, { id: 3, acct: 'w1', sendAt: 50, hold: true }, { id: 4 }, null], [{ id: 'w1', email: 'a@w' }]);
eq(rows.map((r) => r.id), [1, 2], 'soonest first; the ones held for Undo are not shown');
eq(rows[1].account.email, 'a@w');
console.log(`mail_sig_model_test: ${n} checks passed`);
