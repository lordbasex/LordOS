// mail_ms_model_test.mjs — apps/mail/msmodel.js (Mail roadmap stage 5, Microsoft accounts in full): which accounts use
// Graph, the services patch, the automatic replies form, server rules' forms (no forwarding can be expressed), errors.
import assert from 'node:assert/strict';
import {
  isMsAccount, msAccounts, graphServices, graphPatch, parseLocal, replyForm, replyProblem, replyObject, words, ruleForm, ruleProblem, ruleObject, msErrorKey,
} from '../../apps/mail/msmodel.js';

let n = 0;
const ok = (c, m) => { assert.ok(c, m); n++; };
const eq = (a, b, m) => { assert.deepEqual(a, b, m); n++; };

const ms = { id: 'a1', kind: 'mail', auth: 'oauth2', oauth: 'microsoft', email: 'ana@outlook.com' };
const pw = { id: 'a2', kind: 'mail', auth: 'password' };
const dav = { id: 'a3', kind: 'dav' };
ok(isMsAccount(ms) && !isMsAccount(pw) && !isMsAccount(dav) && !isMsAccount(null), 'microsoft accounts');
eq(msAccounts([ms, pw, dav, null]).map((a) => a.id), ['a1'], 'only the Microsoft ones');
eq(graphServices(ms), { on: false, cal: true, card: true, tasks: true }, 'off by default, every service when on');
eq(graphServices({ ...ms, graph: true, card: false }), { on: true, cal: true, card: false, tasks: true }, 'a service turned off');
eq(graphPatch(ms, true), { graph: true, cal: true, card: true, tasks: true }, 'turning it on');
eq(graphPatch(ms, false), { graph: false }, 'turning it off');
eq(graphPatch(pw, true), null, 'never for another account');

// dates
const t0 = new Date(2026, 11, 20, 9, 30).getTime();
eq(parseLocal('2026-12-20', '9:30'), t0, 'a local time');
ok(Number.isNaN(parseLocal('2026-02-30', '10:00')), 'no such day');
ok(Number.isNaN(parseLocal('2026-12-20', '24:00')), 'no such hour');
ok(Number.isNaN(parseLocal('20/12/2026', '10:00')), 'the form only');

// automatic replies
const now = new Date(2026, 11, 1, 12, 0).getTime();
const f = replyForm({ status: 'scheduled', audience: 'contacts', start: t0, end: t0 + 86400000 * 3, internal: 'Away', external: 'Out' }, now);
eq([f.status, f.audience, f.startDate, f.startTime, f.endDate], ['scheduled', 'contacts', '2026-12-20', '09:30', '2026-12-23'], 'form from the server');
eq(replyProblem(f, now), '', 'a good scheduled reply');
eq(replyObject(f).start, t0, 'back to ms');
eq(replyProblem({ ...f, endDate: '2026-12-19' }, now), 'mail.ms.reply.endBeforeStart', 'end before start');
eq(replyProblem({ ...f, startDate: '2026-1-1' }, now), 'mail.ms.reply.badDate', 'a bad date');
eq(replyProblem({ ...f, endDate: '2026-11-01', startDate: '2026-10-01' }, now), 'mail.ms.reply.past', 'already over');
eq(replyProblem({ ...f, status: 'on', internal: '  ' }, now), 'mail.ms.reply.empty', 'an empty reply');
eq(replyProblem({ ...f, status: 'off', internal: '' }, now), '', 'off needs no text');
eq(replyProblem({ ...f, internal: 'x'.repeat(70000) }, now), 'mail.ms.reply.tooLong', 'too long');
eq(replyObject({ ...f, status: 'on', audience: 'none' }).external, '', 'no outside reply when nobody outside gets one');
ok(!('start' in replyObject({ ...f, status: 'on' })), 'only a scheduled reply has dates');
eq(replyForm(null, now).status, 'off', 'nothing from the server: off');
eq(replyForm({ status: 'weird', audience: 'world' }, now).audience, 'all', 'unknown values');

// rules
eq(words('a, b ,, c;d\ne'), ['a', 'b', 'c', 'd', 'e'], 'words');
eq(words('x'.repeat(300)), [], 'a word too long');
eq(words(Array.from({ length: 30 }, (_, i) => `w${i}`).join(',')).length, 16, 'at most 16');
const rf = ruleForm({ id: 'R=', name: 'Invoices', enabled: true, from: ['billing@'], subject: [], body: [], moveTo: 'F=', markRead: true, importance: 0, category: '', delete: false, stop: true, locked: false });
eq([rf.from, rf.moveTo, rf.markRead, rf.stop], ['billing@', 'F=', true, true], 'form from a rule');
eq(ruleProblem(rf), '', 'a good rule');
const ro = ruleObject(rf);
eq(ro, { name: 'Invoices', enabled: true, from: ['billing@'], subject: [], body: [], moveTo: 'F=', markRead: true, importance: 0, category: '', delete: false, stop: true }, 'object');
ok(!Object.keys(ro).some((k) => /forward|redirect/i.test(k)), 'a rule can never forward');
eq(ruleProblem({ ...rf, name: ' ' }), 'mail.ms.rule.noName', 'no name');
eq(ruleProblem({ ...rf, from: '', subject: '', body: '' }), 'mail.ms.rule.noCondition', 'no condition');
eq(ruleProblem({ ...rf, moveTo: '', markRead: false }), 'mail.ms.rule.noAction', 'no action');
eq(ruleProblem({ ...rf, del: true }), 'mail.ms.rule.moveAndDelete', 'move and delete');
eq(ruleProblem({ ...rf, name: 'a\nb' }), 'mail.ms.rule.badName', 'a control character');
eq(ruleObject({ ...rf, del: true }).moveTo, '', 'delete drops the folder');
eq(ruleObject({ ...rf, importance: 9 }).importance, 0, 'importance out of range');

// errors
eq(msErrorKey('graph-consent'), 'mail.ms.err.consent', 'consent');
eq(msErrorKey('hands.refused'), 'mail.ms.err.hands', 'an agent');
eq(msErrorKey('whatever'), 'mail.ms.err.server', 'anything else');

console.log(`mail-ms-model-test: ${n} checks passed`);
