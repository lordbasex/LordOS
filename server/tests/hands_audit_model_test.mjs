// hands_audit_model_test.mjs — sdk/handsauditmodel.js: Hands' audit trail as the person reads it in Logs → "Alma -
// Hands" (docs/HANDS.md "The audit trail"): records checked line by line, the old log's lines, the filters, the sort,
// the time range, and the exported file (JSON Lines and CSV, with no formula in a cell).
//   node tests/hands_audit_model_test.mjs
import * as M from '../../sdk/handsauditmodel.js';

let pass = 0, fail = 0;
const ok = (c, m) => { if (c) pass++; else { fail++; console.log(`FAIL: ${m}`); } };
const eq = (m, a, b) => ok(JSON.stringify(a) === JSON.stringify(b), `${m}: ${JSON.stringify(a)} != ${JSON.stringify(b)}`);

const T0 = Date.UTC(2026, 11, 3, 7, 50, 13, 482);
const line = (o) => JSON.stringify({ v: 1, seq: 1, t: T0, ts: '2026-12-03T07:50:13.482Z', session: 's0a1b2c3d4e5f', ...o });

// ---- a record as lord-server writes it ----
let recs = M.parseAuditText(`${line({ type: 'call', conn: 3, agent: 'claude', agent_name: 'Claude Code', level: 'full', call: 'pointer', action: 'left_click', risk: 'write', mode: 'human',
  win: 'mail#2', app: 'mail', win_kind: 'native', title: 'Inbox', role: 'button', name: 'Guardar', ref: 'ref_12', box: [1, 2, 30, 40], x: 16, y: 22, flags: ['final'], approval: 'yes',
  result: 'ok', ms: 12, ev: [5, 9], why: 'save the draft', input: { kind: 'text', len: 5, text: 'hola\n' } })}\n`);
ok(recs.length === 1, 'one line, one record');
let r = recs[0];
ok(r.seq === 1 && r.t === T0 && r.type === 'call' && r.agent === 'claude' && r.agent_name === 'Claude Code' && r.call === 'pointer' && r.action === 'left_click' && r.win === 'mail#2' &&
  r.name === 'Guardar' && r.ms === 12 && r.why === 'save the draft' && r.input.text === 'hola\n' && r.stream === 'actions', 'its fields');
eq('its box, flags and events', [r.box, r.flags, r.ev], [[1, 2, 30, 40], ['final'], [5, 9]]);
ok(M.actionText(r) === 'pointer left_click' && M.targetText(r) === 'mail · button "Guardar"' && M.agentText(r) === 'Claude Code #3' && M.resultText(r) === 'ok (approved)', `the table's cells: ${M.actionText(r)} | ${M.targetText(r)} | ${M.agentText(r)} | ${M.resultText(r)}`);

// ---- hostile and broken lines ----
ok(M.parseAuditText('not json\n{"v":1}\n[1,2]\n{"v":2,"seq":1,"t":5,"type":"call"}\n{"v":1,"seq":"1","t":5,"type":"call"}\n{"v":1,"seq":1,"t":5,"type":"evil"}\n\n').length === 0, 'what is no record gives no row');
ok(M.parseAuditText(null).length === 0 && M.parseAuditText('').length === 0 && M.cleanRecord(null) === null && M.cleanRecord([]) === null, 'nothing in, nothing out');
r = M.parseAuditText(line({ type: 'call', agent: 'claude', call: 'pointer', result: 'ok', __proto__x: 1, constructor: 'x', evil: { a: 1 }, name: 'a\u202eb\u0007c\nd', title: 'x'.repeat(5000),
  win: 'bad id with spaces', level: 'full; rm -rf', box: [1, 2, 'x', 4], flags: ['final', 'made-up', 7], ms: -5, x: 1e99, input: { kind: 'made-up', len: 3, text: 'x' }, why: 'ok\r\n{"seq":9}' }))[0];
ok(r && !('evil' in r) && !Object.keys(r).includes('constructor') && r.name === 'a b c d' && r.title.length === 160 && !r.win && !r.level && !r.box && r.flags.join() === 'final' &&
  r.ms === undefined && r.x === undefined && !r.input && !/[\r\n]/.test(r.why), `unknown keys dropped, each value checked and cut: ${JSON.stringify(r).slice(0, 300)}`);
ok(M.parseAuditText('x'.repeat(20000) + '\n' + line({ type: 'person', agent: 'person', what: 'on' })).length === 1, 'a line too long is skipped, the next one read');
r = M.cleanRecord({ v: 1, seq: 4, t: T0, type: 'call', agent: 'weird agent', call: 'type', result: 'ok', input: { kind: 'text', len: 4, text: 'a\u0000b\tc\nd\u202e' } });
ok(r.agent === 'other' && r.input.text === 'ab\tc\nd', 'an agent kind that is no word is "other"; typed text keeps its line breaks and tabs, loses the rest');

// ---- the old actions.log ----
r = M.parseLegacyLine('2026-12-02T10:11:12Z claude full pointer left_click danger app=settings button "Delete account" final person-only ok', 0);
ok(r && r.legacy && r.v === 0 && r.t === Date.UTC(2026, 11, 2, 10, 11, 12) && r.agent === 'claude' && r.level === 'full' && r.call === 'pointer' && r.action === 'left_click' && r.risk === 'danger' &&
  r.app === 'settings' && r.role === 'button' && r.name === 'Delete account' && r.flags.join() === 'final,person-only' && r.result === 'ok', `an old line: ${JSON.stringify(r)}`);
r = M.parseLegacyLine('2026-12-02T10:11:12Z alma approve type danger app=terminal terminal terminal refused approval approval', 1);
ok(r && r.result === 'refused' && r.refusal === 'approval' && r.refusal_kind === 'approval' && r.role === 'terminal' && r.flags.join() === 'terminal' && M.resultClass(r) === 'refused', `an old refusal: ${JSON.stringify(r)}`);
r = M.parseLegacyLine('2026-12-02T10:11:12Z claude full type danger app=terminal terminal terminal approved ok', 2);
ok(r && r.approval === 'yes' && r.result === 'ok', 'an old approved action');
r = M.parseLegacyLine('2026-12-02T10:11:12Z person hands level claude full', 3);
ok(r && r.type === 'person' && r.agent === 'person' && r.what === 'level' && r.detail === 'claude full', 'the person\'s own line');
r = M.parseLegacyLine('2026-12-02T10:11:12Z claude connect token program=lordos-mcp parent=claude tty=pts/3 ok', 4);
ok(r && r.type === 'connect' && r.what === 'token' && r.detail.includes('parent=claude'), 'a connection');
r = M.parseLegacyLine('2026-12-02T10:11:12Z claude full admin wallpaper-get danger refused', 5);
ok(r && r.type === 'admin' && r.what === 'wallpaper-get' && r.result === 'refused', 'a catalog action');
r = M.parseLegacyLine('2026-12-02T10:11:12Z claude full pointer left_click write app=notes button "refused policy" ok', 6);
ok(r && r.result === 'ok' && r.name === 'refused policy', 'a button named like a refusal is not one');
ok(M.parseLegacyLine('garbage', 0) === null && M.parseLegacyLine('2026-12-02T10:11:12Z root x y', 0) === null && M.parseLegacyLine(7, 0) === null && M.parseLegacyLine('x'.repeat(2000), 0) === null, 'what is no line is no row');
ok(M.rowKey(M.parseLegacyLine('2026-12-02T10:11:12Z person hands on', 9)) === M.rowKey(M.parseLegacyLine('2026-12-02T10:11:12Z person hands on', 9)) &&
  M.rowKey(M.parseLegacyLine('2026-12-02T10:11:12Z person hands on', 9)) !== M.rowKey(M.parseLegacyLine('2026-12-02T10:11:12Z person hands on', 10)), 'an old line has the same key each time it is read');

// ---- a session to filter ----
const mk = (seq, dt, o) => M.cleanRecord({ v: 1, seq, t: T0 + dt, session: 's1', type: 'call', agent: 'claude', agent_name: 'Claude Code', conn: 1, level: 'full', result: 'ok', ...o }, o.stream || 'actions');
const rows = [
  mk(1, 0, { type: 'person', agent: 'person', what: 'on', level: undefined, result: undefined, agent_name: undefined, conn: undefined }),
  mk(2, 100, { type: 'connect', what: 'token', detail: 'program=lordos-mcp parent=claude tty=pts/3', result: undefined }),
  mk(3, 200, { call: 'read', risk: 'read', win: 'mail#2', app: 'mail', title: 'Inbox', ms: 4, stream: 'reads', why: 'look for the invoice' }),
  mk(4, 300, { call: 'pointer', action: 'left_click', risk: 'write', win: 'mail#2', app: 'mail', title: 'Inbox', role: 'row', name: 'Invoice 4411', ms: 180 }),
  mk(5, 400, { call: 'type', risk: 'danger', win: 'terminal#1', app: 'terminal', role: 'terminal', flags: ['terminal'], approval: 'yes', ms: 2300, input: { kind: 'text', len: 6, text: 'ls -la' } }),
  mk(6, 500, { call: 'type', risk: 'danger', win: 'terminal#1', app: 'terminal', role: 'terminal', flags: ['terminal'], approval: 'no', result: 'refused', refusal: 'approval', refusal_kind: 'approval', ms: 60000 }),
  mk(7, 600, { call: 'pointer', action: 'left_click', risk: 'write', agent: 'alma', agent_name: 'Alma', conn: 2, level: 'safe', win: 'notes', app: 'notes', result: 'refused', refusal: 'policy', refusal_kind: 'policy' }),
  mk(8, 700, { call: 'set-value', risk: 'write', win: 'notes', app: 'notes', result: 'not-found', refusal_kind: 'not-found', ms: 3 }),
  mk(9, 800, { call: 'pointer', action: 'left_click', risk: 'write', win: 'settings', app: 'settings', result: 'refused', refusal: 'person-only', refusal_kind: 'person-only' }),
  mk(10, 900, { type: 'trail', agent: 'person', what: 'record-input', detail: 'on', level: undefined, result: undefined, agent_name: undefined, conn: undefined, stream: 'control' }),
];
ok(rows.every(Boolean), 'ten records');
const seqs = (f) => M.filterRows(rows, f).map((i) => rows[i].seq);
eq('no filter: every row', seqs({}), [1, 2, 3, 4, 5, 6, 7, 8, 9, 10]);
eq('by agent', seqs({ agent: 'alma' }), [7]);
eq('by agent: the person', seqs({ agent: 'person' }), [1, 10]);
eq('by call', seqs({ call: 'type' }), [5, 6]);
eq('by call and action', seqs({ call: 'pointer left_click' }), [4, 7, 9]);
eq('by a record\'s type', seqs({ call: 'connect' }), [2]);
eq('by app', seqs({ app: 'terminal' }), [5, 6]);
eq('by window', seqs({ win: 'mail#2' }), [3, 4]);
eq('by result: ok', seqs({ result: 'ok' }), [3, 4, 5]);
eq('by result: refused', seqs({ result: 'refused' }), [6, 7, 9]);
eq('by result: refused by kind', seqs({ result: 'refused:policy' }), [7]);
eq('by result: error', seqs({ result: 'error' }), [8]);
eq('by result: an error by its word', seqs({ result: 'error:not-found' }), [8]);
eq('by risk', seqs({ risk: 'danger' }), [5, 6]);
eq('by level', seqs({ level: 'safe' }), [7]);
eq('needed approval', seqs({ approval: 'asked' }), [5, 6]);
eq('approved', seqs({ approval: 'yes' }), [5]);
eq('not approved', seqs({ approval: 'no' }), [6]);
eq('a time range', seqs({ from: T0 + 300, to: T0 + 500 }), [4, 5, 6]);
eq('search: a control\'s name', seqs({ q: 'invoice 4411' }), [4]);
eq('search: every word, any field (the reason too)', seqs({ q: 'INVOICE mail' }), [3, 4]);
eq('search: typed text when it was recorded', seqs({ q: 'ls -la' }), [5]);
eq('search: a refusal\'s kind', seqs({ q: 'person-only' }), [9]);
eq('several filters together', seqs({ app: 'terminal', result: 'refused', q: 'approval' }), [6]);
eq('nothing matches', seqs({ q: 'zzzz' }), []);

const fa = M.facets(rows);
eq('facets: agents', fa.agent.map((e) => `${e.value}:${e.n}`), ['alma:1', 'claude:7', 'person:2']);
ok(fa.call.some((e) => e.value === 'pointer' && e.n === 3) && fa.call.some((e) => e.value === 'pointer left_click' && e.n === 3) && fa.call.some((e) => e.value === 'trail'), 'facets: calls, calls with their action, record types');
ok(fa.result.map((e) => e.value).join() === 'error,error:not-found,ok,refused,refused:approval,refused:person-only,refused:policy', `facets: results by class and kind (${fa.result.map((e) => e.value).join()})`);
ok(fa.win.find((e) => e.value === 'mail#2').label === 'Inbox (mail#2)', 'facets: a window by its title');
eq('counters', M.counts(rows, M.filterRows(rows, {})), { total: 10, refused: 3, errors: 1 });

const all = M.filterRows(rows, {});
eq('sort by duration, longest first', M.sortIndex(all, rows, 'ms', -1).slice(0, 3).map((i) => rows[i].seq), [6, 5, 4]);
eq('sort by time, newest first', M.sortIndex(all, rows, 'time', -1).map((i) => rows[i].seq), [10, 9, 8, 7, 6, 5, 4, 3, 2, 1]);
eq('sort by result keeps the order of time among equals', M.sortIndex(all, rows, 'result', 1).filter((i) => M.resultText(rows[i]) === 'ok').map((i) => rows[i].seq), [3, 4]);
eq('an unknown column sorts by time', M.sortIndex(all, rows, 'nope', 1).map((i) => rows[i].seq), [1, 2, 3, 4, 5, 6, 7, 8, 9, 10]);

// pages that overlap (a rotation between two reads) give each record once; the cap keeps the newest
const merged = M.mergeRows(rows.slice(0, 6), rows.slice(3));
eq('merge: each record once, in order', merged.map((x) => x.seq), [1, 2, 3, 4, 5, 6, 7, 8, 9, 10]);
eq('merge: the cap keeps the newest', M.mergeRows(rows.slice(0, 6), rows.slice(3), 4).map((x) => x.seq), [7, 8, 9, 10]);

// ---- 100 000 records: filtered and sorted in the time a person waits for ----
{
  const big = [];
  const apps = ['mail', 'notes', 'files', 'terminal', 'settings'];
  for (let i = 0; i < 100000; i++) {
    big.push(mk(100 + i, i * 37, i % 11 === 0 ? { call: 'pointer', action: 'left_click', risk: 'write', app: apps[i % 5], win: `${apps[i % 5]}#${i % 3}`, role: 'button', name: `Button ${i % 97}`, result: i % 13 === 0 ? 'refused' : 'ok', refusal_kind: 'policy', ms: i % 400 }
      : { call: 'read', risk: 'read', app: apps[i % 5], win: `${apps[i % 5]}#${i % 3}`, title: `Window ${i % 31}`, ms: i % 9, stream: 'reads' }));
  }
  let t0 = Date.now();
  const idx = M.filterRows(big, { app: 'mail', q: 'button 42' });
  const tFilter = Date.now() - t0;
  t0 = Date.now();
  const srt = M.sortIndex(M.filterRows(big, {}), big, 'ms', -1);
  const tSort = Date.now() - t0;
  t0 = Date.now();
  const fc = M.facets(big);
  const tFacets = Date.now() - t0;
  ok(idx.length > 0 && idx.every((i) => big[i].app === 'mail' && big[i].name === 'Button 42'), 'a filter and a search over 100 000 records');
  ok(srt.length === 100000 && big[srt[0]].ms === 399, 'a sort of 100 000 records');
  ok(fc.app.length === 5 && fc.win.length === 15, 'their facets');
  ok(tFilter < 2000 && tSort < 4000 && tFacets < 2000, `in time (filter ${tFilter} ms, sort ${tSort} ms, facets ${tFacets} ms)`);
  console.log(`  100000 records: filter+search ${tFilter} ms, sort ${tSort} ms, facets ${tFacets} ms`);
}

// ---- the time range ----
{
  const now = new Date(2026, 11, 3, 15, 30, 0).getTime();
  const day0 = new Date(2026, 11, 3).getTime();
  eq('last hour', M.quickRange('hour', now), { from: now - 3600e3, to: 0 });
  eq('today', M.quickRange('today', now), { from: day0, to: 0 });
  eq('yesterday', M.quickRange('yesterday', now), { from: new Date(2026, 11, 2).getTime(), to: day0 - 1 });
  eq('last 7 days', M.quickRange('week', now), { from: new Date(2026, 10, 27).getTime(), to: 0 });
  eq('all', M.quickRange('all', now), { from: 0, to: 0 });
  ok(M.parseWhen('2026-12-03 07:50') === new Date(2026, 11, 3, 7, 50).getTime() && M.parseWhen('2026-12-03T07:50:13') === new Date(2026, 11, 3, 7, 50, 13).getTime(), 'a date and a time');
  ok(M.parseWhen('2026-12-03') === day0 && M.parseWhen('2026-12-03', true) === new Date(2026, 11, 3, 23, 59, 59, 999).getTime(), 'a date alone: its first moment as "from", its last as "to"');
  ok(M.parseWhen('2026-13-01') === null && M.parseWhen('2026-02-30') === null && M.parseWhen('yesterday') === null && M.parseWhen('') === null && M.parseWhen('2026-12-03 25:00') === null, 'what is no date');
  ok(M.formatWhen(new Date(2026, 11, 3, 7, 5).getTime()) === '2026-12-03 07:05' && M.formatWhen(0) === '', 'a moment as the field shows it');
}

// ---- the system's log lines next to an action ----
{
  const sys = M.systemRows([{ t: (T0 + 450) * 1000, p: 3, id: 'app:mail', m: 'TypeError: x is undefined' }, { t: (T0 + 9000) * 1000, p: 6, id: 'shell', m: 'later' },
    { t: 0, p: 6, id: 'x', m: 'no time' }, { t: (T0 - 50) * 1000, p: 4, id: 'shell', m: 'before' }], 'apps/mail.log');
  eq('rows with a time, in ms, with a level', sys.map((e) => `${e.t - T0}:${e.level}`), ['450:error', '9000:info', '-50:warning']);
  eq('the lines of the 5 seconds after an action', M.linesAfter(sys, T0 + 400, 5000).map((e) => e.m), ['TypeError: x is undefined']);
  eq('none before it', M.linesAfter(sys, T0 + 500, 5000).map((e) => e.m), []);

  // ---- export ----
  const header = M.exportHeader({ lordos: '0.8.9.6.4', build: 'ws217', exported: T0 + 5000, from: T0, to: 0, filters: { agent: 'claude', q: 'x', bogus: 1 }, records: rows.length, typed: true, system: true });
  ok(header.type === 'header' && header.format === 'lordos-hands-audit' && header.schema === 1 && header.lordos === '0.8.9.6.4' && header.build === 'ws217' && header.records === 10 &&
    header.typed_text === 'recorded' && header.system_log === true && header.filters.agent === 'claude' && !('bogus' in header.filters) && header.fields.why.includes('AGENT'), 'the header: the format, its schema, the versions, what was filtered, what the fields mean');
  const sentence = (x) => (x.refusal === 'policy' ? 'Refused (policy): the level…' : '');
  const jl = M.toJsonl(rows, header, sys.filter((e) => e.t >= T0), sentence).trim().split('\n').map((l) => JSON.parse(l));
  ok(jl[0].type === 'header' && jl.length === 1 + 10 + 2, 'JSON Lines: the header, the actions, the system\'s lines');
  eq('all in the order things happened', jl.slice(1).map((o) => (o.type === 'log' ? 'log' : o.seq)), [1, 2, 3, 4, 5, 'log', 6, 7, 8, 9, 10, 'log']);
  const a5 = jl.find((o) => o.seq === 5), a7 = jl.find((o) => o.seq === 7), lg = jl.find((o) => o.type === 'log');
  ok(a5.type === 'action' && a5.kind === 'call' && a5.input.text === 'ls -la' && a5.approval === 'yes' && a5.ts === new Date(T0 + 400).toISOString() && !('_x' in a5), 'an action: its own type as "kind", the typed text that was recorded');
  ok(a7.refusal_text === 'Refused (policy): the level…' && !('refusal_text' in a5), 'a refusal with what the agent was told');
  ok(lg.level === 'error' && lg.source === 'apps/mail.log' && lg.message === 'TypeError: x is undefined' && lg.ts, 'a system line: when, its level, its file, the message');
  ok(M.toJsonl(rows, header, null).trim().split('\n').length === 11, 'without the system\'s lines');

  // CSV: never a formula
  eq('a plain cell', M.csvCell('mail'), 'mail');
  eq('a cell with a comma and a quote', M.csvCell('a, "b"'), '"a, ""b"""');
  eq('a cell with a line break', M.csvCell('a\nb'), '"a\nb"');
  for (const bad of ['=cmd|\' /C calc\'!A0', '+1+1', '-2+3', '@SUM(A1:A9)', '\t=1', '=HYPERLINK("http://x","y")']) {
    const c = M.csvCell(bad);
    ok(/^"?'/.test(c), `a cell that would be a formula is text: ${c}`);
  }
  eq('a number stays a number, a negative one too', [M.csvCell(-5), M.csvCell(12), M.csvCell(true)], ['-5', '12', 'true']);
  eq('nothing is an empty cell', [M.csvCell(undefined), M.csvCell(null), M.csvCell('')], ['', '', '']);
  ok(!/[\u0000-\u0008\u200e\u202e]/.test(M.csvCell('a\u0001b\u202ec')), 'control and direction characters are gone from a cell');
  const evil = rows.concat([mk(11, 950, { call: 'pointer', action: 'left_click', app: 'notes', name: '=1+1', title: '@title', why: '+why,"x"\nsecond line', input: { kind: 'text', len: 4, text: '-rm\n=x' } })]);
  const csv = M.toCsv(evil, { ...header, file: 'csv' }, sentence);
  const csvLines = csv.split('\n');
  ok(csvLines[0].startsWith('# lordos-hands-audit schema=1 file=csv lordos=0.8.9.6.4 build=ws217') && !/[",]/.test(csvLines[0]), `CSV: the first line says the schema and the versions, as one cell: ${csvLines[0]}`);
  ok(csvLines[1].startsWith('seq,ts,session,conn,kind,agent,') && csvLines[1].split(',').length === 43, 'then the column names');
  ok(csv.includes(',\'=1+1,') && csv.includes(',\'@title,') && csv.includes('"\'+why,""x"" second line"') && csv.includes('"\'-rm\n=x"'), 'names, titles, reasons and typed text that start like a formula are text');
  // a small CSV reader: every record has as many cells as there are columns
  const parseCsv = (text) => {
    const out = []; let row = [], cell = '', q = false;
    for (let i = 0; i < text.length; i++) {
      const c = text[i];
      if (q) { if (c === '"' && text[i + 1] === '"') { cell += '"'; i++; } else if (c === '"') q = false; else cell += c; }
      else if (c === '"') q = true;
      else if (c === ',') { row.push(cell); cell = ''; }
      else if (c === '\n') { row.push(cell); out.push(row); row = []; cell = ''; }
      else cell += c;
    }
    return out;
  };
  const table = parseCsv(csv).slice(1);
  ok(table.length === 12 && table.every((x) => x.length === 43), `CSV: ${table.length - 1} records, each with every column`);
  const col = (name) => table[0].indexOf(name);
  ok(table[5][col('input_text')] === 'ls -la' && table[5][col('approval')] === 'yes' && table[7][col('refusal_text')] === 'Refused (policy): the level…' && table[11][col('why')] === '\'+why,"x" second line', 'CSV: the cells read back');
  const scsv = M.sysToCsv(sys, header).split('\n');
  ok(scsv[0].includes('records=3') && scsv[1] === 'ts,level,source,id,message' && scsv.length === 6, 'the system\'s lines as a CSV of their own');
  ok(M.systemCsvPath('/home/u/Documents/alma-hands.csv') === '/home/u/Documents/alma-hands-system.csv', 'and its file next to the first');
  ok(/^alma-hands-\d{8}-\d{6}\.jsonl$/.test(M.exportName(T0)) && M.exportName(T0, 'csv').endsWith('.csv'), 'the name the export suggests');
  // typed text that was not recorded is not in the file
  const noText = M.toJsonl([mk(12, 0, { call: 'type', input: { kind: 'text', len: 9 } })], M.exportHeader({ typed: false })).trim().split('\n').map((l) => JSON.parse(l));
  ok(noText[0].typed_text === 'not-recorded' && noText[1].input.len === 9 && !('text' in noText[1].input), 'typed text that was not recorded: only its kind and length');
}

console.log(`hands-audit-model: ${pass} passed, ${fail} failed`);
process.exit(fail ? 1 : 0);
