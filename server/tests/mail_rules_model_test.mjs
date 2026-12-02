// Mail roadmap stage 6 (docs/MAIL.md "Rules", "Unsubscribe", "Focus mode"): the rules in the accounts file and a rule in
// plain words (apps/mail/rulesmodel.js), Alma's two new closed commands (apps/mail/commandmodel.js) and focus mode's
// notices (sdk/mailfocusmodel.js). From server/: node tests/mail_rules_model_test.mjs
import assert from 'node:assert/strict';
import { rulesOf, ruleOk, newRule, saveRule, removeRule, moveRule, cleanRule, parseRuleWords, describeRule, isRuleOrder, RULES_MAX } from '../../apps/mail/rulesmodel.js';
import { parseOrder, undoOf, COMMANDS } from '../../apps/mail/commandmodel.js';
import { focusModeOf, focusActive, noticeOf, setFocusMode, cleanFocusMode } from '../../sdk/mailfocusmodel.js';

let n = 0;
const eq = (a, b, m) => { assert.deepEqual(a, b, m); n++; };
const ok = (v, m) => { assert.ok(v, m); n++; };

// ---- rules in the file ----
const r1 = { id: 'r1', name: 'Bills', on: true, acct: '', when: ['new'], match: 'all', if: [{ field: 'from', op: 'domain', value: 'luz.com' }], unless: [], do: { move: 'Bills', read: true } };
ok(ruleOk(r1), 'a rule');
ok(!ruleOk({ ...r1, if: [] }), 'no condition');
ok(!ruleOk({ ...r1, do: {} }), 'no action');
ok(!ruleOk({ ...r1, do: { move: 'A', trash: true } }), 'two places');
ok(!ruleOk({ ...r1, do: { forward: 'x@y.com' } }), 'forwarding is not an action');
ok(!ruleOk({ ...r1, do: { label: 9 } }), 'label 1–6');
ok(!ruleOk({ ...r1, if: [{ field: 'cc', value: 'a' }] }), 'unknown field');
ok(!ruleOk({ ...r1, if: [{ field: 'subject', op: 'domain', value: 'a' }] }), 'domain only for addresses');
ok(!ruleOk({ ...r1, if: [{ field: 'from', value: 'a\u0007' }] }), 'control characters');
ok(!ruleOk({ ...r1, id: 'a b' }), 'id');
ok(!ruleOk({ ...r1, when: ['always'] }), 'when');
ok(ruleOk({ ...r1, if: [{ field: 'att' }], do: { flag: true } }), 'attachments, flag');
const cfg = { accounts: [], rules: [r1, { ...r1 }, { id: 'bad' }, { ...r1, id: 'r2', name: 'Two' }] };
eq(rulesOf(cfg).map((r) => r.id), ['r1', 'r2'], 'duplicates and invalid ones dropped');
eq(newRule(rulesOf(cfg)).id, 'r3', 'a fresh id');
const s1 = saveRule(cfg, { ...newRule(rulesOf(cfg)), if: [{ field: 'subject', op: 'contains', value: '  Promo ' }], do: { junk: true } });
ok(s1.ok && rulesOf(s1.cfg).length === 3 && rulesOf(s1.cfg)[2].if[0].value === 'Promo', 'saved, trimmed');
ok(!saveRule(cfg, { ...r1, id: 'r9', if: [{ field: 'from', op: 'contains', value: '' }] }).ok, 'an empty condition is not saved');
eq(rulesOf(moveRule(cfg, 'r2', -1)).map((r) => r.id), ['r2', 'r1'], 'moved up');
eq(rulesOf(moveRule(cfg, 'r1', -1)).map((r) => r.id), ['r1', 'r2'], 'the first stays first');
eq(rulesOf(removeRule(cfg, 'r1')).map((r) => r.id), ['r2'], 'removed');
eq(cleanRule({ ...r1, do: { move: 'X', trash: true, read: true } }).do, { move: 'X', read: true }, 'one place kept');
ok(!saveRule({ rules: Array.from({ length: RULES_MAX }, (_, i) => ({ ...r1, id: `x${i}` })) }, { ...r1, id: 'new1' }).ok, 'at most RULES_MAX');

// ---- a rule in plain words ----
const W = (s) => parseRuleWords(s).rule;
eq(W('regla: cuando llegue correo de facturas@luz.com movelo a Facturas').if, [{ field: 'from', op: 'is', value: 'facturas@luz.com' }], 'an address');
eq(W('regla: cuando llegue correo de facturas@luz.com movelo a Facturas').do, { move: 'Facturas' }, 'its folder');
eq(W('rule: mail from @news.com goes to junk').do, { junk: true }, 'junk');
eq(W('rule: mail from @news.com goes to junk').if[0], { field: 'from', op: 'domain', value: 'news.com' }, 'a domain');
eq(W('regra: e-mails de banco.com.br para a pasta Banco').do, { move: 'Banco' }, 'Portuguese folder');
eq(W('regla: lo de Juan Pérez con adjuntos va a la carpeta Juan').if, [{ field: 'from', op: 'contains', value: 'Juan Pérez' }, { field: 'att', op: 'is', value: '' }], 'a name and attachments');
eq(W('regla: lo de Juan Pérez con adjuntos va a la carpeta Juan').do, { move: 'Juan' }, 'the folder after "carpeta"');
eq(W('rule: always move newsletters from shop.com to Promos').if.map((c) => c.field), ['from', 'list'], 'newsletters');
eq(W('regla: si viene de x.com y el asunto dice Oferta, marcalo como leído').if[1], { field: 'subject', op: 'contains', value: 'Oferta' }, 'subject');
eq(W('regla: si viene de x.com y el asunto dice Oferta, marcalo como leído').do, { read: true }, 'mark read');
eq(W('regla: archivá lo de github.com').do, { move: 'Archive' }, 'archive');
eq(parseRuleWords('regla: de juan').error, 'action', 'no action');
eq(parseRuleWords('regla: movelo a Facturas').error, 'condition', 'no condition');
ok(isRuleOrder('rule: x') && isRuleOrder('siempre que llegue') && !isRuleOrder('archive the spam'), 'rule orders');
const tt = (k, v) => `${k}${v ? JSON.stringify(v) : ''}`;
ok(describeRule(W('rule: mail from @news.com goes to junk'), tt).includes('mail.rules.act.junk'), 'described');

// ---- Alma's commands (stage 6) ----
ok(COMMANDS.includes('rule') && COMMANDS.includes('unsubscribe'), 'closed list');
const P = (s) => parseOrder(s);
eq(P('regla: lo de @news.com va a la carpeta Noticias').verb, 'rule', 'rule');
eq(P('regla: reenviá lo de x.com a y@z.com'), { kind: 'never', why: 'send' }, 'a rule that forwards is never made');
eq(P('rule: delete forever everything from x.com'), { kind: 'never', why: 'forever' }, 'nor one that deletes forever');
eq(P('regla: de juan').kind, 'unclear', 'unclear rule');
eq(P('desuscribime de Mercado Libre').where.from, 'mercado libre', 'unsubscribe (es)');
eq(P('unsubscribe from the Amazon newsletter').where.from, 'amazon', 'unsubscribe (en)');
eq(P('quero me descadastrar da loja.com.br').verb, 'unsubscribe', 'unsubscribe (pt)');
eq(P('unsubscribe').kind, 'unclear', 'from whom');
eq(undoOf({ verb: 'rule', ruleId: 'r4' }), [{ op: 'rule-remove', id: 'r4' }], 'a rule is undone by removing it');
eq(undoOf({ verb: 'unsubscribe' }), null, 'an unsubscribe cannot be undone');

// ---- focus mode ----
const mon10 = new Date(2026, 10, 30, 10, 0).getTime();          // a Monday
const mon20 = new Date(2026, 10, 30, 20, 0).getTime();
const sun10 = new Date(2026, 10, 29, 10, 0).getTime();
const tue02 = new Date(2026, 11, 1, 2, 0).getTime();
const work = { on: true, schedule: { days: [1, 2, 3, 4, 5], from: '09:00', to: '18:00' } };
ok(focusActive(work, mon10) && !focusActive(work, mon20) && !focusActive(work, sun10), 'a schedule');
ok(focusActive({ on: true, schedule: null }, sun10), 'always');
ok(!focusActive({ on: false, schedule: null }, sun10), 'off');
const night = { on: true, schedule: { days: [1], from: '22:00', to: '07:00' } };
ok(focusActive(night, tue02) && !focusActive(night, mon10), 'past midnight belongs to the day it started');
eq(cleanFocusMode({ on: true, schedule: { days: [9, 1, 1], from: '25:00', to: '07:00' } }), { on: true, schedule: null }, 'a bad schedule is dropped');
const ev = { ev: 'new', count: 3, focusedCount: 1, msgs: [{ from: 'A', focused: true }, { from: 'News', focused: false }, { from: 'Shop' }] };
eq(noticeOf(ev, { focusMode: { on: false } }, mon10), { count: 3, msgs: ev.msgs }, 'off: every message');
eq(noticeOf(ev, { focusMode: { on: true } }, mon10), { count: 1, msgs: [ev.msgs[0]] }, 'on: only Focused');
eq(noticeOf({ ...ev, focusedCount: 0, msgs: [ev.msgs[1]] }, { focusMode: { on: true } }, mon10).count, 0, 'nothing Focused: no notice');
const c2 = setFocusMode({ profile: 'p1', profiles: [{ id: 'p1' }] }, { on: true }, 'p1');
eq(focusModeOf(c2), { on: true, schedule: null }, "the active profile's");
eq(focusModeOf({ ...c2, profile: '' }), null, 'another profile: Mail\'s own (none)');
eq(focusModeOf(setFocusMode({}, work, '')), work, "Mail's own");

console.log(`mail-rules-model-test: ${n} ok`);
