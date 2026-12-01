// mail_tools_model_test.mjs — Mail's stage 7 tools (apps/mail/toolsmodel.js)
import { linkTarget } from '../../apps/notes/links.js';
import { normalizeTools, normEmail, addAddr, dropAddr, isReceipt, arrivalAction, snoozePresets, dueSnoozes, quickStepOk, paletteMatch, MAX_ADDRS, prepText } from '../../apps/mail/toolsmodel.js';

let n = 0, bad = 0;
const ok = (c, m) => { n++; if (!c) { bad++; console.log(`FAIL ${m}`); } };

const d = normalizeTools(null);
ok(d.screener === false && d.approved.length === 0 && d.steps.length === 0, 'defaults');
ok(normalizeTools('junk').receipts === false && normalizeTools([1]).vip.length === 0, 'junk → defaults');
ok(normEmail(' Ana@Example.ORG ') === 'ana@example.org' && normEmail('a b@c') === '' && normEmail('<a@b>') === '' && normEmail(5) === '', 'normEmail');
const t1 = normalizeTools({ approved: ['A@b.c', 'a@b.c', 'bad', 7], vip: ['v@x.y'], blocked: ['spam@x.y'],
  snoozed: [{ acct: 'a', folder: 'INBOX', uid: 4, until: 10 }, { acct: 'a', folder: 'INBOX', uid: -1, until: 10 }, { acct: 'a', folder: 'INBOX', uid: 5 }],
  later: [{ acct: 'a', folder: 'INBOX', uid: 9, subject: 's' }],
  steps: [{ name: 'Invoices', actions: [{ do: 'move', folder: 'Invoices' }, { do: 'read' }] }, { name: 'bad', actions: [{ do: 'rm' }] }, { name: '', actions: [{ do: 'read' }] }],
  folders: { a: { screen: 'Por aprobar', bogus: 'x' }, ['x'.repeat(50)]: { screen: 'y' } } });
ok(t1.approved.length === 1 && t1.approved[0] === 'a@b.c', 'addresses deduplicated and checked');
ok(t1.snoozed.length === 1 && t1.snoozed[0].uid === 4, 'snoozed entries checked');
ok(t1.later.length === 1 && t1.steps.length === 1 && t1.steps[0].actions.length === 2, 'later and quick steps checked');
ok(t1.folders.a.screen === 'Por aprobar' && !t1.folders.a.bogus && !t1.folders['x'.repeat(50)], 'folders checked');
let l = [];
for (let i = 0; i < MAX_ADDRS + 10; i++) l = addAddr(l, `u${i}@x.y`);
ok(l.length === MAX_ADDRS && l[0] === 'u10@x.y', 'address list bounded');
ok(dropAddr(['a@b.c'], 'A@B.C').length === 0, 'drop');
ok(isReceipt({ subject: 'Tu factura de noviembre' }) && isReceipt({ subject: 'Your receipt from Example' }) && isReceipt({ subject: 'x', email: 'billing@shop.com' }), 'receipts');
ok(!isReceipt({ subject: 'Meeting tomorrow', email: 'ana@x.y' }), 'not a receipt');
const tools = normalizeTools({ screener: true, receipts: true, approved: ['known@x.y'], blocked: ['spam@x.y'], vip: ['boss@x.y'] });
ok(arrivalAction(tools, { email: 'spam@x.y' }) === 'block', 'blocked');
ok(arrivalAction(tools, { email: 'new@x.y' }) === 'screen', 'screened');
ok(arrivalAction(tools, { email: 'boss@x.y' }) === null, 'VIP passes');
ok(arrivalAction(tools, { email: 'known@x.y', subject: 'Invoice 42' }) === 'receipt', 'receipt from a known sender');
ok(arrivalAction(tools, { email: 'known@x.y', subject: 'hi' }) === null, 'known sender');
ok(arrivalAction(tools, { email: '' }) === null, 'no address');
const now = new Date(2026, 10, 30, 15, 0).getTime();     // a Monday
const p = snoozePresets(now);
ok(p.later === now + 3 * 3600e3 && new Date(p.tomorrow).getHours() === 8 && new Date(p.weekend).getDay() === 6 && new Date(p.nextWeek).getDay() === 1 && p.nextWeek > now, 'snooze presets');
ok(dueSnoozes(normalizeTools({ snoozed: [{ acct: 'a', folder: 'S', uid: 1, until: 5 }, { acct: 'a', folder: 'S', uid: 2, until: 50 }] }), 10).length === 1, 'due snoozes');
ok(quickStepOk({ name: 'x', actions: [{ do: 'archive' }] }) && !quickStepOk({ name: 'x', actions: [{ do: 'move' }] }) && !quickStepOk({ name: 'x', actions: [] }), 'quick step check');
const items = [{ label: 'Archive' }, { label: 'Go to Inbox' }, { label: 'New message' }, { label: 'Move to Invoices' }];
ok(paletteMatch(items, 'inbo')[0].label === 'Go to Inbox' && paletteMatch(items, 'mo inv').length === 1 && paletteMatch(items, '').length === 4, 'palette');
// Mail ↔ Notes: a note's link back to a message opens only Mail, and only a well-formed one
const lk = linkTarget('lordos-mail:a1/42/INBOX%2FWork');
ok(lk.kind === 'mail' && lk.acct === 'a1' && lk.uid === 42 && lk.folder === 'INBOX/Work', 'mail link parsed');
ok(linkTarget('lordos-mail:a1/0/INBOX').kind === 'blocked' && linkTarget('lordos-mail:../42/x').kind === 'blocked' && linkTarget('lordos-mail:a/1/%0a').kind === 'blocked', 'bad mail links blocked');
ok(quickStepOk({ name: 'x', actions: [{ do: 'task' }] }), 'task action');
// meeting prep's text: the meeting, its mail and only the ticked files, one line each, bounded
{
  const txt = prepText({ title: 'Budget\nreview' }, [{ from: 'Ana', subject: 'Numbers', preview: 'see\u0007 attached' }], [{ path: 'Notes/plan/nota.md', excerpt: 'Q3 budget' }]);
  ok(txt.split('\n').length === 3 && txt.startsWith('Meeting: Budget review') && txt.includes('File Notes/plan/nota.md: Q3 budget') && !txt.includes('\u0007'), 'prep text');
  const big = prepText({ title: 'x' }, Array.from({ length: 50 }, () => ({ subject: 's'.repeat(500) })), Array.from({ length: 50 }, () => ({ path: 'p', excerpt: 'e'.repeat(500) })));
  ok(big.length <= 12000 && (big.match(/^Mail:/gm) || []).length === 12, 'prep text bounded');
}
console.log(`mail-tools-model-test: ${n - bad}/${n} ok`);
process.exit(bad ? 1 : 0);
