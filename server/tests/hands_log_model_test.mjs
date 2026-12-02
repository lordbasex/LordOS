// hands_log_model_test.mjs — sdk/handslogmodel.js: the action log's lines as rows for the person.
//   node tests/hands_log_model_test.mjs
import { parseLogLine, filterLogRows } from '../../sdk/handslogmodel.js';

let pass = 0, fail = 0;
const ok = (c, m) => { if (c) pass++; else { fail++; console.log(`FAIL: ${m}`); } };

let r = parseLogLine('2026-12-02T10:11:12Z claude full pointer left write app=notes button "Save" ok');
ok(r && r.who === 'claude' && r.ok && r.what === 'full pointer left write app=notes button "Save" ok' && r.time === Date.UTC(2026, 11, 2, 10, 11, 12), 'an action');
r = parseLogLine('2026-12-02T10:11:12Z lumo approve type danger app=terminal terminal refused approval approval');
ok(r && r.who === 'lumo' && !r.ok, 'a refusal is marked');
r = parseLogLine('2026-12-02T10:11:12Z other safe key write stopped');
ok(r && r.who === 'other' && !r.ok, 'stopped is not ok');
r = parseLogLine('2026-12-02T10:11:12Z person hands on');
r = parseLogLine('2026-12-02T10:11:12Z claude full pointer left write app=notes button "refused" ok');
ok(r && r.ok, 'a button named like a refusal is not one');
r = parseLogLine('2026-12-02T10:11:12Z person hands on');
ok(r && r.who === 'person' && r.what === 'on' && r.ok, 'the person turned Hands on');
r = parseLogLine('2026-12-02T10:11:12Z person hands level claude full');
ok(r && r.what === 'level claude full', 'the person changed a level');
r = parseLogLine('2026-12-02T10:11:12Z person hands stopped panic');
ok(r && r.who === 'person' && r.what === 'stopped panic', 'the person stopped the agents');
ok(parseLogLine('garbage') === null && parseLogLine('') === null && parseLogLine(7) === null && parseLogLine('2026-12-02T10:11:12Z root x y') === null, 'what is no line is no row');
ok(parseLogLine('2026-12-02 claude full read read ok') === null, 'a time that is no time');
ok(parseLogLine('x'.repeat(2000)) === null, 'too long');
const rows = ['2026-12-02T10:00:00Z person hands on', '2026-12-02T10:00:01Z claude full read read ok', '2026-12-02T10:00:02Z lumo approve read read ok', 'junk'].map(parseLogLine);
ok(filterLogRows(rows).length === 3, 'all: every row that parsed');
ok(filterLogRows(rows, 'claude').map((x) => x.who).join(',') === 'person,claude', "one agent's rows keep the person's own");
ok(filterLogRows(rows, 'other').map((x) => x.who).join(',') === 'person', 'no rows of that kind');
ok(filterLogRows(rows, 'nobody').length === 3 && filterLogRows(null).length === 0, 'an unknown filter is all; no rows is none');

console.log(`${pass} passed, ${fail} failed`);
process.exit(fail ? 1 : 0);
