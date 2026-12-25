// handsauditmodel.js — Hands' audit trail as the person reads it in Logs → "Alma - Hands" (docs/HANDS.md "The audit
// trail"; asked for by the maintainer on 2026-12-03). Pure: no lord.*, tested by server/tests/hands_audit_model_test.mjs.
//
// A record is one JSON line lord-server wrote (server/src/hands/handsaudit.h, hands.c hands_rec_json). Nothing here
// trusts a line: the files are the person's own and a program of theirs could have rewritten them, so each record is
// rebuilt from the closed keys below, each value checked for its type and cut to its bound; anything else is dropped.
//
//   parseAuditText(text, stream) → records            cleanRecord(obj, stream) → a record or null
//   parseLegacyLine(line)        → a record of the old actions.log ("older entries", v 0) or null
//   resultClass(r) → 'ok' | 'refused' | 'error' | ''  resultKey(r) → 'ok' | 'refused:policy' | 'error:not-found' | ''
//   actionText(r), targetText(r), agentText(r)        the table's cells (closed words and names, never translated)
//   filterRows(rows, f) → indexes                     f: { q, agent, call, app, win, result, risk, level, approval, from, to }
//   facets(rows)                                      the values each filter offers, with how many rows have each
//   sortIndex(idx, rows, key, dir), counts(rows, idx)
//   quickRange(kind, now) → { from, to }              parseWhen('2026-12-03 07:50') → ms | null, formatWhen(ms)
//   exportHeader(info), toJsonl(rows, header, sys), toCsv(rows, header), sysToCsv(sys, header), csvCell(v)
//   systemRows(parsed, source), linesAfter(sys, t, ms)

export const AUDIT_SCHEMA = 1;
export const AUDIT_FORMAT = 'lordos-hands-audit';
export const MAX_ROWS = 200000;            // rows the viewer holds at once (the newest of the range)
const TYPES = new Set(['call', 'connect', 'person', 'admin', 'trail']);
const WORD = /^[A-Za-z0-9._:#@+-]{1,128}$/;
const FLAGS = new Set(['terminal', 'final', 'person-only', 'admin', 'lent', 'android']);
const INPUT_KINDS = new Set(['text', 'keys', 'value', 'path', 'query', 'pattern', 'message']);

// control characters (but a line break and a tab where kept), and the characters that turn a line's direction around or
// hide in it: a name or a reason must not be able to draw another record's line
const CTRL = /[\u0000-\u0008\u000b-\u001f\u007f-\u009f\u200b-\u200f\u2028-\u202e\u2060-\u206f\ufeff]/g;
const CTRL_LINE = /[\u0000-\u001f\u007f-\u009f\u200b-\u200f\u2028-\u202e\u2060-\u206f\ufeff]/g;

const str = (v, max, lines = false) => (typeof v === 'string' ? v.replace(lines ? CTRL : CTRL_LINE, lines ? '' : ' ').slice(0, max) : '');
const word = (v) => (typeof v === 'string' && WORD.test(v) ? v : '');
const num = (v, lo, hi) => (typeof v === 'number' && Number.isFinite(v) && v >= lo && v <= hi ? v : null);

export function cleanRecord(o, stream = 'actions') {
  if (!o || typeof o !== 'object' || Array.isArray(o)) return null;
  const seq = num(o.seq, 1, 9e15), t = num(o.t, 1, 9e15);
  if (o.v !== AUDIT_SCHEMA || seq === null || t === null || !TYPES.has(o.type)) return null;
  const r = { v: AUDIT_SCHEMA, seq, t, ts: str(o.ts, 32), session: word(o.session).slice(0, 20), type: o.type, stream };
  const conn = num(o.conn, 1, 4294967295);
  if (conn !== null) r.conn = conn;
  r.agent = word(o.agent).slice(0, 16) || 'other';
  const w = (k, max = 128) => { const v = word(o[k]).slice(0, max); if (v) r[k] = v; };
  const s = (k, max) => { const v = str(o[k], max); if (v) r[k] = v; };
  s('agent_name', 60); w('level', 16); w('call', 24); w('action', 24); w('what', 24); s('detail', 160); w('risk', 12); w('mode', 12);
  const amount = num(o.amount, 1, 1000);
  if (amount !== null) r.amount = amount;
  w('win'); s('app', 128); w('win_kind', 16); s('title', 160); w('role', 24); s('name', 120); w('ref', 16);
  if (Array.isArray(o.box) && o.box.length === 4 && o.box.every((v) => num(v, -1e6, 1e6) !== null)) r.box = o.box.slice(0, 4);
  for (const k of ['x', 'y', 'x2', 'y2']) { const v = num(o[k], -1e6, 1e6); if (v !== null) r[k] = v; }
  if (Array.isArray(o.flags)) { const fl = o.flags.filter((x) => FLAGS.has(x)).slice(0, 6); if (fl.length) r.flags = fl; }
  w('approval', 12); w('result', 24); w('refusal', 32); w('refusal_kind', 32);
  const ms = num(o.ms, 0, 9e9);
  if (ms !== null) r.ms = ms;
  if (Array.isArray(o.ev) && o.ev.length === 2 && num(o.ev[0], 0, 9e15) !== null && num(o.ev[1], 0, 9e15) !== null) r.ev = [o.ev[0], o.ev[1]];
  s('why', 220);
  if (o.input && typeof o.input === 'object' && INPUT_KINDS.has(o.input.kind)) {
    const inp = { kind: o.input.kind, len: num(o.input.len, 0, 1e6) || 0 };
    const rep = num(o.input.repeat, 2, 100);
    if (rep !== null) inp.repeat = rep;
    if (typeof o.input.text === 'string') inp.text = str(o.input.text, 4096, true);
    r.input = inp;
  }
  const sup = num(o.suppressed, 1, 2e9);
  if (sup !== null) r.suppressed = sup;
  return r;
}

export function parseAuditText(text, stream = 'actions') {
  const out = [];
  if (typeof text !== 'string' || !text) return out;
  let i = 0;
  while (i < text.length) {
    let e = text.indexOf('\n', i);
    if (e < 0) e = text.length;
    if (e > i && e - i <= 16384 && text.charCodeAt(i) === 123) {
      let o = null;
      try { o = JSON.parse(text.slice(i, e)); } catch (err) { o = null; }
      const r = cleanRecord(o, stream);
      if (r) out.push(r);
    }
    i = e + 1;
  }
  return out;
}

// ---- the old actions.log's lines ("older entries") ----
//   "<UTC time> <kind> <level> <call>[ <action>] <risk> [app=<id>] [<role>[ "<name>"]] [terminal] [final] [person-only]
//    [approved] <result>[ <why> <kind>]", "<UTC time> person hands on|off|stopped <why>|level <agent> <level>",
//   "<UTC time> <kind> connect token|prompt program=… parent=… tty=… ok", "<UTC time> <kind> <level> admin <action> danger ok|refused"
const L_TIME = /^(\d{4})-(\d{2})-(\d{2})T(\d{2}):(\d{2}):(\d{2})Z$/;
const L_KINDS = new Set(['claude', 'alma', 'other']);
const L_LEVELS = new Set(['readonly', 'safe', 'approve', 'full']);
const L_RISKS = new Set(['read', 'write', 'danger']);
const L_RESULTS = new Set(['ok', 'off', 'asking', 'denied', 'stopped', 'user-active', 'refused', 'rate-limited', 'not-found', 'bad-arguments', 'busy', 'persons-turn', 'failed']);
// n: the line's place in the old file (it is no longer written, so the place is the line's own): its key
export function parseLegacyLine(line, n = 0) {
  if (typeof line !== 'string' || line.length > 1024) return null;
  const sp = line.indexOf(' ');
  const m = sp > 0 ? L_TIME.exec(line.slice(0, sp)) : null;
  if (!m) return null;
  const t = Date.UTC(+m[1], +m[2] - 1, +m[3], +m[4], +m[5], +m[6]);
  const rest = str(line.slice(sp + 1), 900).trim();
  const r = { v: 0, seq: 0, key: `L${n}:${t}`, t, ts: line.slice(0, sp), session: '', type: 'call', stream: 'legacy', legacy: true };
  // the name, the one part that isn't a closed word
  let name = '';
  const q1 = rest.indexOf(' "'), q2 = rest.lastIndexOf('"');
  let words = rest;
  if (q1 >= 0 && q2 > q1 + 1) { name = rest.slice(q1 + 2, q2); words = `${rest.slice(0, q1)}${rest.slice(q2 + 1)}`; }
  const w = words.split(' ').filter(Boolean);
  if (w[0] === 'person') {
    r.type = 'person'; r.agent = 'person';
    r.what = word(w[2]).slice(0, 24);
    r.detail = w.slice(3).map(word).filter(Boolean).join(' ').slice(0, 160);
    return r.what ? r : null;
  }
  if (!L_KINDS.has(w[0])) return null;
  r.agent = w[0];
  if (w[1] === 'connect') { r.type = 'connect'; r.what = word(w[2]).slice(0, 24); r.detail = str(w.slice(3, -1).join(' '), 160); return r; }
  if (!L_LEVELS.has(w[1])) return null;
  r.level = w[1];
  let i = 2;
  if (w[i] === 'admin') {
    r.type = 'admin'; r.what = word(w[i + 1]).slice(0, 24); r.risk = 'danger';
    r.result = w[w.length - 1] === 'ok' ? 'ok' : 'refused';
    return r;
  }
  r.call = word(w[i++]).slice(0, 24);
  if (!r.call) return null;
  if (w[i] && !L_RISKS.has(w[i])) r.action = word(w[i++]).slice(0, 24);
  if (L_RISKS.has(w[i])) r.risk = w[i++];
  if (w[i] && w[i].startsWith('app=')) { const a = word(w[i].slice(4)); if (a) r.app = a; i++; }
  const flags = [];
  for (; i < w.length; i++) {
    const x = w[i];
    if (L_RESULTS.has(x)) {
      r.result = x;
      if (x === 'refused') { const y = word(w[i + 1] || '').slice(0, 32), k = word(w[i + 2] || '').slice(0, 32); if (y) r.refusal = y; if (k || y) r.refusal_kind = k || y; }
      else if (x !== 'ok') r.refusal_kind = x;
      break;
    }
    if (x === 'approved') r.approval = 'yes';
    else if (!r.role && !flags.length && x === 'terminal' && w[i + 1] === 'terminal') r.role = x;     /* "terminal terminal": the role, then the mark */
    else if (FLAGS.has(x)) flags.push(x);
    else if (!r.role && !flags.length && /^[a-z]{1,23}$/.test(x)) r.role = x;
  }
  if (flags.length) r.flags = flags;
  if (name) r.name = str(name, 120);
  return r.result ? r : null;
}

// ---- what a row says ----

export function resultClass(r) {
  if (!r || (r.type !== 'call' && r.type !== 'admin') || !r.result) return '';
  return r.result === 'ok' ? 'ok' : r.result === 'refused' ? 'refused' : 'error';
}
export function resultKey(r) {
  const c = resultClass(r);
  if (!c || c === 'ok') return c;
  return `${c}:${c === 'refused' ? r.refusal_kind || r.refusal || 'refused' : r.result}`;
}
export const rowKey = (r) => (r.seq ? r.seq : r.key);
export function actionText(r) {
  if (r.type === 'call') return [r.call, r.action, r.amount ? `×${r.amount}` : ''].filter(Boolean).join(' ');
  return [r.type, r.what, r.type === 'person' || r.type === 'trail' || r.type === 'admin' ? r.detail : ''].filter(Boolean).join(' ');
}
export function controlText(r) {
  if (!r.role && !r.name) return '';
  return r.name ? `${r.role || 'control'} "${r.name}"` : r.role;
}
export function targetText(r) {
  const parts = [];
  if (r.app) parts.push(r.app);
  const c = controlText(r);
  if (c) parts.push(c);
  else if (r.title) parts.push(r.title);
  else if (r.win && !r.app) parts.push(r.win);
  if (r.type === 'connect' && r.detail) parts.push(r.detail);
  return parts.join(' · ');
}
export const agentText = (r) => (r.agent_name && r.agent !== 'person' ? `${r.agent_name}${r.conn ? ` #${r.conn}` : ''}` : r.agent || '');
export function resultText(r) {
  const c = resultClass(r);
  if (!c) return '';
  if (c === 'ok') return r.approval === 'yes' ? 'ok (approved)' : 'ok';
  return c === 'refused' ? `refused: ${r.refusal_kind || r.refusal || ''}`.replace(/: $/, '') : r.result;
}

// ---- filters ----

const low = (s) => (s ? String(s).toLowerCase() : '');
function matches(r, q) {
  return low(r.name).includes(q) || low(r.title).includes(q) || low(r.why).includes(q) || low(r.app).includes(q) ||
    low(r.agent_name).includes(q) || low(r.refusal).includes(q) || low(r.refusal_kind).includes(q) || low(r.call).includes(q) ||
    low(r.action).includes(q) || low(r.role).includes(q) || low(r.what).includes(q) || low(r.detail).includes(q) ||
    low(r.win).includes(q) || low(r.result).includes(q) || (!!r.input && low(r.input.text).includes(q));
}
// the words of the search box: every one must be somewhere in the row
export function filterRows(rows, f = {}) {
  const out = [];
  const qs = low(f.q).split(/\s+/).filter(Boolean).slice(0, 8);
  const from = f.from || 0, to = f.to || 0;
  for (let i = 0; i < rows.length; i++) {
    const r = rows[i];
    if (from && r.t < from) continue;
    if (to && r.t > to) continue;
    if (f.agent && r.agent !== f.agent) continue;
    if (f.call && (r.type === 'call' ? r.call + (r.action ? ` ${r.action}` : '') !== f.call && r.call !== f.call : r.type !== f.call)) continue;
    if (f.app && r.app !== f.app) continue;
    if (f.win && r.win !== f.win) continue;
    if (f.risk && r.risk !== f.risk) continue;
    if (f.level && r.level !== f.level) continue;
    if (f.result) {
      const c = resultClass(r);
      if (f.result.includes(':') ? resultKey(r) !== f.result : c !== f.result) continue;
    }
    if (f.approval) {
      if (f.approval === 'asked' ? !r.approval || r.approval === 'qa' || r.approval === 'app' : r.approval !== f.approval) continue;
    }
    if (f.session && r.session !== f.session) continue;
    if (qs.length && !qs.every((q) => matches(r, q))) continue;
    out.push(i);
  }
  return out;
}

export function facets(rows) {
  const mk = () => new Map();
  const m = { agent: mk(), call: mk(), app: mk(), win: mk(), result: mk(), risk: mk(), level: mk() };
  const add = (map, k, label) => { if (!k) return; const e = map.get(k); if (e) e.n++; else map.set(k, { value: k, label: label || k, n: 1 }); };
  for (const r of rows) {
    add(m.agent, r.agent);
    if (r.type === 'call') { add(m.call, r.call); if (r.action) add(m.call, `${r.call} ${r.action}`); } else add(m.call, r.type);
    add(m.app, r.app);
    if (r.win) add(m.win, r.win, r.title ? `${r.title} (${r.win})` : r.app ? `${r.app} (${r.win})` : r.win);
    const c = resultClass(r);
    if (c) { add(m.result, c); if (c !== 'ok') add(m.result, resultKey(r)); }
    add(m.risk, r.risk);
    add(m.level, r.level);
  }
  const list = (map, max = 200) => [...map.values()].sort((a, b) => (a.value < b.value ? -1 : a.value > b.value ? 1 : 0)).slice(0, max);
  return { agent: list(m.agent), call: list(m.call), app: list(m.app), win: list(m.win), result: list(m.result), risk: list(m.risk), level: list(m.level) };
}

const SORT = {
  time: (r) => r.t, agent: (r) => agentText(r), action: (r) => actionText(r), target: (r) => targetText(r),
  result: (r) => resultText(r), ms: (r) => (typeof r.ms === 'number' ? r.ms : -1),
};
// by a column; rows that compare equal stay in the order things happened (their time, then their seq)
export function sortIndex(idx, rows, key = 'time', dir = 1) {
  const get = SORT[key] || SORT.time;
  const d = dir < 0 ? -1 : 1;
  const keys = new Map();
  for (const i of idx) keys.set(i, get(rows[i]));
  return [...idx].sort((a, b) => {
    const x = keys.get(a), y = keys.get(b);
    if (x < y) return -d;
    if (x > y) return d;
    const ra = rows[a], rb = rows[b];
    return (ra.t - rb.t || (ra.seq || 0) - (rb.seq || 0)) * (key === 'time' ? d : 1);
  });
}

export function counts(rows, idx) {
  let refused = 0, errors = 0;
  for (const i of idx) { const c = resultClass(rows[i]); if (c === 'refused') refused++; else if (c === 'error') errors++; }
  return { total: idx.length, refused, errors };
}

// one list from several pages and streams: a record once (its seq), in the order things happened; at most max, the newest
export function mergeRows(have, more, max = MAX_ROWS) {
  if (!more.length) return have;
  const seen = new Set(have.map(rowKey));
  const all = have.slice();
  for (const r of more) { const k = rowKey(r); if (!seen.has(k)) { seen.add(k); all.push(r); } }
  all.sort((a, b) => a.t - b.t || (a.seq || 0) - (b.seq || 0));
  return all.length > max ? all.slice(all.length - max) : all;
}

// ---- the time range ----

export function quickRange(kind, now = Date.now()) {
  const d = new Date(now);
  const day0 = new Date(d.getFullYear(), d.getMonth(), d.getDate()).getTime();
  if (kind === 'hour') return { from: now - 3600e3, to: 0 };
  if (kind === 'today') return { from: day0, to: 0 };
  if (kind === 'yesterday') return { from: new Date(d.getFullYear(), d.getMonth(), d.getDate() - 1).getTime(), to: day0 - 1 };
  if (kind === 'week') return { from: new Date(d.getFullYear(), d.getMonth(), d.getDate() - 6).getTime(), to: 0 };
  return { from: 0, to: 0 };
}
const p2 = (n) => String(n).padStart(2, '0');
// "2026-12-03", "2026-12-03 07:50" or "2026-12-03 07:50:13" in local time → ms; end: a date alone means its last moment
export function parseWhen(s, end = false) {
  const m = /^\s*(\d{4})-(\d{1,2})-(\d{1,2})(?:[ T](\d{1,2}):(\d{2})(?::(\d{2}))?)?\s*$/.exec(String(s || ''));
  if (!m) return null;
  const hasTime = m[4] !== undefined;
  const y = +m[1], mo = +m[2], d = +m[3], h = hasTime ? +m[4] : end ? 23 : 0, mi = hasTime ? +m[5] : end ? 59 : 0;
  const se = m[6] !== undefined ? +m[6] : end ? 59 : 0;
  if (mo < 1 || mo > 12 || d < 1 || d > 31 || h > 23 || mi > 59 || se > 59 || y < 2000 || y > 2200) return null;
  const dt = new Date(y, mo - 1, d, h, mi, se, end ? 999 : 0);
  return dt.getMonth() === mo - 1 && dt.getDate() === d ? dt.getTime() : null;
}
export function formatWhen(ms) {
  if (!ms) return '';
  const d = new Date(ms);
  return `${d.getFullYear()}-${p2(d.getMonth() + 1)}-${p2(d.getDate())} ${p2(d.getHours())}:${p2(d.getMinutes())}`;
}
export function clockText(ms) {
  const d = new Date(ms);
  return `${p2(d.getHours())}:${p2(d.getMinutes())}:${p2(d.getSeconds())}.${String(d.getMilliseconds()).padStart(3, '0')}`;
}
export const dayText = (ms) => { const d = new Date(ms); return `${d.getFullYear()}-${p2(d.getMonth() + 1)}-${p2(d.getDate())}`; };

// ---- the system's log lines next to the actions ----

// rows of sdk/logfile.js parseLordLog (t in µs) or of the journal, as { t (ms), level, source, id, m }; unstamped lines are left out
export function systemRows(parsed, source) {
  const out = [];
  for (const e of parsed || []) {
    if (!e || !e.t) continue;
    const p = typeof e.p === 'number' ? e.p : 6;
    out.push({ t: Math.floor(e.t / 1000), level: p <= 3 ? 'error' : p === 4 ? 'warning' : p === 7 ? 'debug' : 'info', source: str(source, 80),
      id: str(e.id, 80), m: str(e.m, 2000) });
  }
  return out;
}
// the lines from t to t + ms, in order (at most max)
export function linesAfter(sys, t, ms = 5000, max = 200) {
  const out = [];
  for (const e of sys || []) if (e.t >= t && e.t <= t + ms) out.push(e);
  out.sort((a, b) => a.t - b.t);
  return out.slice(0, max);
}

// ---- export ----

export const FIELD_NOTES = {
  type: 'action: one Hands record; log: one line of the system\'s own logs of the same period',
  seq: 'grows by one per record over the whole trail; a gap is a record that is missing (cleared, rotated out or deleted)',
  t: 'milliseconds since 1970-01-01 UTC', ts: 'the same as ISO 8601 UTC',
  session: 'one run of lord-server', conn: 'the agent\'s connection within the session',
  kind: 'call: an agent\'s call; connect: a connection let in (Alma: `order`, an order taken; `asked`, that order ended with Alma\'s question for a detail it lacked); person: the person\'s own doing; admin: a catalog action; trail: a change to the trail itself',
  agent: 'claude | alma | other | person (what lord-server verified, not the name)', agent_name: 'the name the connection reported',
  level: 'the level in force: readonly | safe | approve | full', call: 'the Hands call', action: 'its action (a click\'s kind, a scroll\'s direction…)',
  risk: 'read | write | danger, with what it landed on', mode: 'human | machine',
  win: 'window id', app: 'app id', win_kind: 'native | isolated | package | linux | web | machine', title: 'window title (never of a person-only window)',
  role: 'the control\'s role', name: 'its accessible name, cut', ref: 'the ref the agent used', box: 'the control\'s box [x, y, w, h] in desktop points',
  x: 'the point given, desktop points', flags: 'terminal | final | person-only | admin | lent',
  approval: 'the person was asked: yes | no | timeout | stopped; app: an Android app they had allowed (qa: the private QA desktop approved it)',
  result: 'ok, or why not', refusal: 'the refusal\'s word', refusal_kind: 'its kind for a program', refusal_text: 'what the agent was told (this LordOS version\'s sentence)',
  ms: 'how long the call took', ev: 'the desktop events it produced, first and last sequence number',
  why: 'the reason the AGENT stated for the call; not verified, used for nothing else',
  input: 'what was given: kind and length in bytes; text only if the person had "Record what agents type" on',
  suppressed: 'refusals at the door not written before this record (their rate limit)',
  legacy: 'true for a line of the older actions.log, which had fewer fields',
};

export function exportHeader({ lordos = '', build = '', exported = Date.now(), from = 0, to = 0, filters = {}, records = 0, typed = false, system = false, format = 'jsonl' } = {}) {
  const f = {};
  for (const k of ['q', 'agent', 'call', 'app', 'win', 'result', 'risk', 'level', 'approval']) if (filters[k]) f[k] = str(String(filters[k]), 200);
  return { type: 'header', format: AUDIT_FORMAT, schema: AUDIT_SCHEMA, file: format, lordos: str(lordos, 40), build: str(build, 80),
    exported: new Date(exported).toISOString(), from: from ? new Date(from).toISOString() : null, to: to ? new Date(to).toISOString() : null,
    filters: f, records, typed_text: typed ? 'recorded' : 'not-recorded', system_log: !!system, fields: FIELD_NOTES };
}

// a record as it is exported: the closed keys, in one order; "type" says action, the record's own type goes to "kind"
const ORDER = ['seq', 't', 'ts', 'session', 'conn', 'agent', 'agent_name', 'level', 'call', 'action', 'amount', 'what', 'detail', 'risk', 'mode',
  'win', 'app', 'win_kind', 'title', 'role', 'name', 'ref', 'box', 'x', 'y', 'x2', 'y2', 'flags', 'approval', 'result', 'refusal', 'refusal_kind',
  'refusal_text', 'ms', 'ev', 'why', 'input', 'suppressed', 'legacy'];
export function exportRecord(r, sentence) {
  const o = { type: 'action', kind: r.type, stream: r.stream };
  for (const k of ORDER) if (r[k] !== undefined && r[k] !== '' && r[k] !== null) o[k] = r[k];
  if (!o.ts) o.ts = new Date(r.t).toISOString();
  if (!r.seq) delete o.seq;
  if (sentence && resultClass(r) && resultClass(r) !== 'ok') { const t = sentence(r); if (t) o.refusal_text = str(t, 1200); }
  return o;
}

// JSON Lines: the header, then the actions and (when asked) the system's lines, all in the order they happened
export function toJsonl(rows, header, sys = null, sentence = null) {
  const items = rows.map((r) => ({ t: r.t, s: r.seq || 0, o: exportRecord(r, sentence) }));
  if (sys) for (const e of sys) items.push({ t: e.t, s: Infinity, o: { type: 'log', t: e.t, ts: new Date(e.t).toISOString(), level: e.level, source: e.source, id: e.id, message: e.m } });
  items.sort((a, b) => a.t - b.t || a.s - b.s);
  const out = [JSON.stringify(header)];
  for (const it of items) out.push(JSON.stringify(it.o));
  return `${out.join('\n')}\n`;
}

// a CSV cell: quoted when it must be, and never a formula: a cell that starts with = + - @ (or a tab or a line break)
// gets a ' in front, so a spreadsheet shows it as text (a name or a reason is an agent's or an app's own words)
export function csvCell(v) {
  if (v === undefined || v === null) return '';
  let s = typeof v === 'string' ? v : typeof v === 'number' || typeof v === 'boolean' ? String(v) : JSON.stringify(v);
  s = s.replace(/\r\n?/g, '\n').replace(CTRL, '');
  if (typeof v === 'string' && /^[=+\-@\t\n]/.test(s)) s = `'${s}`;
  return /[",\n]/.test(s) || s !== s.trim() ? `"${s.replace(/"/g, '""')}"` : s;
}
const CSV_COLS = ['seq', 'ts', 'session', 'conn', 'kind', 'agent', 'agent_name', 'level', 'call', 'action', 'amount', 'what', 'detail', 'risk', 'mode', 'win', 'app',
  'win_kind', 'title', 'role', 'name', 'ref', 'box', 'x', 'y', 'x2', 'y2', 'flags', 'approval', 'result', 'refusal', 'refusal_kind', 'refusal_text',
  'ms', 'ev_first', 'ev_last', 'why', 'input_kind', 'input_len', 'input_repeat', 'input_text', 'suppressed', 'stream'];
const headLine = (h) => `# ${AUDIT_FORMAT} schema=${h.schema} file=${h.file} lordos=${h.lordos || '-'} build=${h.build || '-'} exported=${h.exported} records=${h.records} typed_text=${h.typed_text} system_log=${h.system_log}`
  .replace(/[\r\n,"]/g, ' ');
export function toCsv(rows, header, sentence = null) {
  const out = [headLine(header), CSV_COLS.join(',')];
  for (const r of rows) {
    const o = exportRecord(r, sentence);
    const flat = { ...o, box: o.box ? o.box.join(' ') : '', flags: o.flags ? o.flags.join(' ') : '', ev_first: o.ev ? o.ev[0] : '', ev_last: o.ev ? o.ev[1] : '',
      input_kind: o.input ? o.input.kind : '', input_len: o.input ? o.input.len : '', input_repeat: o.input && o.input.repeat ? o.input.repeat : '',
      input_text: o.input && typeof o.input.text === 'string' ? o.input.text : '' };
    out.push(CSV_COLS.map((k) => csvCell(flat[k])).join(','));
  }
  return `${out.join('\n')}\n`;
}
export function sysToCsv(sys, header) {
  const out = [headLine({ ...header, records: (sys || []).length }), 'ts,level,source,id,message'];
  for (const e of sys || []) out.push([new Date(e.t).toISOString(), e.level, e.source, e.id, e.m].map(csvCell).join(','));
  return `${out.join('\n')}\n`;
}
// the name the export suggests, and the system lines' file next to a CSV
export function exportName(now = Date.now(), format = 'jsonl') {
  const d = new Date(now);
  return `alma-hands-${d.getFullYear()}${p2(d.getMonth() + 1)}${p2(d.getDate())}-${p2(d.getHours())}${p2(d.getMinutes())}${p2(d.getSeconds())}.${format === 'csv' ? 'csv' : 'jsonl'}`;
}
export const systemCsvPath = (path) => String(path).replace(/(\.csv)?$/i, '') + '-system.csv';
