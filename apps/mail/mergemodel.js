// mergemodel.js — mail merge (the ribbon's Options → Mail merge): one message written once, sent as separate personal
// copies. Pure logic, no UI and no I/O (server/tests/mail_merge_model_test.mjs).
//
// The people come as a table: pasted or read CSV / TSV text (parseTable) or the draft's own To field (fromRecipients).
// One column holds the address. The subject and the body carry placeholders, {{field}} or {{field|fallback}}; a copy is
// made per row (copyFor). What a row brings is DATA, never markup: it goes in as text (the rich document's characters,
// Markdown with its marks escaped, a subject with no control character or line break), so a cell can't add a header,
// a link, a recipient or formatting. A placeholder that would stay empty is a problem listed before sending
// (mergeProblems): nothing is ever sent with a raw {{…}} in it.
import { docEdit } from './richdoc.js';

export const MERGE_MAX_ROWS = 500;
export const MERGE_MAX_COLS = 30;
export const MERGE_MAX_BYTES = 64 * 1024;
export const MERGE_MAX_CELL = 2000;
export const MERGE_MAX_FIELD_NAME = 40;

const emailOk = (e) => /^[^@\s<>,;"'()\\[\]]+@[^@\s<>,;"'()\\[\]]+\.[^@\s<>,;"'()\\[\]]+$/.test(e) && e.length <= 254;
export const mergeEmailOk = emailOk;

// UTF-8 length without TextEncoder (QuickJS and node agree)
function byteLen(s) {
  let n = 0;
  for (let i = 0; i < s.length; i++) {
    const c = s.charCodeAt(i);
    if (c < 0x80) n += 1; else if (c < 0x800) n += 2; else if (c >= 0xd800 && c < 0xdc00) { n += 4; i++; } else n += 3;
  }
  return n;
}

// Control characters never go into a message from a cell: C0 (but a tab and a line break in the body), DEL, C1, the
// line and paragraph separators and the bidi overrides and isolates (a cell must not reorder the text around it).
const CTRL_BODY = /[\u0000-\u0008\u000b-\u001f\u007f-\u009f\u2028\u2029\u202a-\u202e\u2066-\u2069\ufeff\ufffc]/g;
const CTRL_LINE = /[\u0000-\u001f\u007f-\u009f\u2028\u2029\u202a-\u202e\u2066-\u2069\ufeff\ufffc]+/g;
export function cleanValue(v, { line = false } = {}) {
  let s = String(v == null ? '' : v).replace(/\r\n?/g, '\n');
  s = line ? s.replace(CTRL_LINE, ' ').replace(/ {2,}/g, ' ').trim() : s.replace(CTRL_BODY, '');
  return s.length > MERGE_MAX_CELL ? s.slice(0, MERGE_MAX_CELL) : s;
}

// A column's name as a placeholder can carry it: no braces, bar, control character or line break; at most 40 characters
export function fieldName(s, i) {
  const n = cleanValue(s, { line: true }).replace(/[{}|]/g, '').trim().slice(0, MERGE_MAX_FIELD_NAME).trim();
  return n || `col${i + 1}`;
}
const keyOf = (s) => String(s).trim().toLowerCase();

// ---- the table ----

function detectSep(text) {
  // the first record's separators outside quotes
  const n = { '\t': 0, ';': 0, ',': 0 };
  let q = false;
  for (let i = 0; i < text.length; i++) {
    const c = text[i];
    if (c === '"') q = !q;
    else if (!q && (c === '\n' || c === '\r')) break;
    else if (!q && c in n) n[c]++;
  }
  if (n['\t'] && n['\t'] >= n[';'] && n['\t'] >= n[',']) return '\t';
  return n[';'] > n[','] ? ';' : ',';
}

// RFC 4180 records: quoted fields, "" for a quote, line breaks inside quotes. → { records, unclosed }
function splitRecords(text, sep, maxRecords) {
  const records = [];
  let rec = [], cell = '', q = false, started = false, i = 0;
  const endCell = () => { rec.push(cell); cell = ''; started = false; };
  const endRec = () => { endCell(); if (rec.some((c) => c.trim() !== '')) records.push(rec); rec = []; };     // a row of empty cells is no one
  for (; i < text.length; i++) {
    const c = text[i];
    if (q) {
      if (c === '"') { if (text[i + 1] === '"') { cell += '"'; i++; } else q = false; } else cell += c;
      continue;
    }
    if (c === '"' && !started && cell.trim() === '') { q = true; started = true; cell = ''; continue; }
    if (c === sep) { endCell(); continue; }
    if (c === '\r') { if (text[i + 1] === '\n') i++; endRec(); if (records.length > maxRecords) break; continue; }
    if (c === '\n') { endRec(); if (records.length > maxRecords) break; continue; }
    cell += c;
  }
  if (i >= text.length && (cell !== '' || rec.length)) endRec();
  return { records, unclosed: q };
}

// text → { fields: [name], rows: [{ name: value }], error: null | 'empty' | 'too-big' | 'too-many-rows' |
// 'too-many-columns' | 'unclosed-quote', sep, header }. Over a limit nothing is taken (no silent cut).
export function parseTable(input) {
  const none = (error) => ({ fields: [], rows: [], error, sep: ',', header: false });
  let text = String(input == null ? '' : input);
  if (text.charCodeAt(0) === 0xfeff) text = text.slice(1);
  if (!text.trim()) return none('empty');
  if (text.length > MERGE_MAX_BYTES || byteLen(text) > MERGE_MAX_BYTES) return none('too-big');
  const sep = detectSep(text);
  const { records, unclosed } = splitRecords(text, sep, MERGE_MAX_ROWS + 1);
  if (unclosed) return none('unclosed-quote');
  if (!records.length) return none('empty');
  if (records.some((r) => r.length > MERGE_MAX_COLS)) return none('too-many-columns');
  const cols = records.reduce((m, r) => Math.max(m, r.length), 0);
  // a first row with an address in it is a person, not the header
  const header = !records[0].some((c) => emailOk(c.trim()));
  if (records.length - (header ? 1 : 0) > MERGE_MAX_ROWS) return none('too-many-rows');
  let fields;
  if (header) fields = Array.from({ length: cols }, (_, i) => fieldName(records[0][i] || '', i));
  else {
    const at = records[0].findIndex((c) => emailOk(c.trim()));
    fields = Array.from({ length: cols }, (_, i) => (i === at ? 'email' : `col${i + 1}`));
  }
  // two columns with the same name: the later ones get a number
  const seen = new Map();
  fields = fields.map((f) => {
    const k = keyOf(f), n = (seen.get(k) || 0) + 1;
    seen.set(k, n);
    return n > 1 ? `${f.slice(0, MERGE_MAX_FIELD_NAME - 3)} ${n}` : f;
  });
  const rows = records.slice(header ? 1 : 0).map((r) => {
    const o = {};
    fields.forEach((f, i) => { o[f] = cleanValue(String(r[i] == null ? '' : r[i]).trim()); });
    return o;
  });
  if (!rows.length) return none('empty');
  return { fields, rows, error: null, sep, header };
}

// the draft's To field as a table
export function fromRecipients(list) {
  const rows = (list || []).filter((a) => a && a.email).slice(0, MERGE_MAX_ROWS)
    .map((a) => ({ name: cleanValue(a.name || '', { line: true }), email: String(a.email).trim() }));
  return { fields: ['name', 'email'], rows, error: rows.length ? null : 'empty', sep: ',', header: true };
}

// the column that holds the addresses: the one with the most valid ones (a name that says so wins a tie); '' if none
export function addressField(table) {
  let best = '', score = 0;
  for (const f of table.fields || []) {
    let n = 0;
    for (const r of table.rows) if (emailOk(String(r[f] || '').trim())) n++;
    const s = n * 2 + (n && /mail|correo|address|adresse|direcci|endere|indirizzo|почт|邮|メール/i.test(f) ? 1 : 0);
    if (s > score) { score = s; best = f; }
  }
  return best;
}
// the column with the person's name, for the To line: exact well-known names only; '' if none
export function nameField(table, addr) {
  const names = ['name', 'full name', 'fullname', 'nombre', 'nombre completo', 'nome', 'nom', 'naam', 'имя'];
  return (table.fields || []).find((f) => f !== addr && names.includes(keyOf(f))) || '';
}

// → { ok: [{ index, email, row }], invalid: [{ index, value }], duplicate: [{ index, email }] }; index is the row's
// position in the table (0-based). The first of two rows with the same address stays.
export function mergeRecipients(table, addr) {
  const ok = [], invalid = [], duplicate = [];
  const seen = new Set();
  (table.rows || []).forEach((row, index) => {
    const value = String(row[addr] == null ? '' : row[addr]).trim();
    if (!addr || !emailOk(value)) { invalid.push({ index, value }); return; }
    const k = value.toLowerCase();
    if (seen.has(k)) { duplicate.push({ index, email: value }); return; }
    seen.add(k);
    ok.push({ index, email: value, row });
  });
  return { ok, invalid, duplicate };
}

// ---- placeholders ----

const PH = /\{\{\s*([^{}|\n]{1,60}?)\s*(?:\|([^{}\n]{0,200}))?\}\}/g;
// braces Mail can't read as a placeholder (an unknown shape, braces left open), looked for in what the person wrote
const RAW = /\{\{|\}\}/;
const rawIn = (s) => { PH.lastIndex = 0; return RAW.test(String(s || '').replace(PH, '')); };

// [{ a, b, field, fallback }] in text, in order
export function placeholders(text) {
  const out = [];
  const s = String(text || '');
  PH.lastIndex = 0;
  let m;
  while ((m = PH.exec(s))) out.push({ a: m.index, b: m.index + m[0].length, field: m[1].trim(), fallback: m[2] == null ? null : m[2] });
  return out;
}

const bodyText = (draft) => (draft.format === 'rich' ? (draft.doc ? draft.doc.text : '') : String(draft.body || ''));

export const templateRaw = (draft) => rawIn(draft.subject) || rawIn(bodyText(draft));

// the fields the subject and the body use: [name as written], each once
export function usedFields(draft) {
  const seen = new Set(), out = [];
  for (const p of [...placeholders(draft.subject), ...placeholders(bodyText(draft))]) {
    const k = keyOf(p.field);
    if (!seen.has(k)) { seen.add(k); out.push(p.field); }
  }
  return out;
}

function lookup(table) {
  const m = new Map();
  for (const f of table.fields || []) m.set(keyOf(f), f);
  return m;
}
// the value of one placeholder for a row: { value } or { missing: 'unknown' | 'empty' }
function valueOf(p, row, fields) {
  const f = fields.get(keyOf(p.field));
  const raw = f == null ? '' : String(row[f] == null ? '' : row[f]);
  if (raw.trim() !== '') return { value: raw };
  if (p.fallback != null && p.fallback.trim() !== '') return { value: p.fallback };
  return { missing: f == null ? 'unknown' : 'empty' };
}

// Markdown's own marks in a cell are text, not formatting: the inline marks anywhere, the block marks at a line's start
// (sdk/markdown.jsx reads a backslash before a mark as the mark itself; the text/plain part keeps the backslash).
const mdEscape = (s) => s.replace(/([\\`*_[\]<~!|])/g, '\\$1').replace(/^(\s*)([#>+-]|\d+[.)])/gm, (m, sp, mark) => `${sp}\\${mark}`);

// one string (the subject, a Markdown or plain body) for a row → { text, missing: [{ field, why }] }
export function renderText(text, row, table, { mode = 'plain' } = {}) {
  const fields = lookup(table);
  const s = String(text || '');
  const missing = [];
  let out = '', at = 0;
  for (const p of placeholders(s)) {
    const v = valueOf(p, row, fields);
    out += s.slice(at, p.a);
    at = p.b;
    if (v.missing) { missing.push({ field: p.field, why: v.missing }); continue; }
    const clean = cleanValue(v.value, { line: mode === 'subject' });
    out += mode === 'markdown' ? mdEscape(clean) : clean;
  }
  out += s.slice(at);
  if (mode === 'subject') out = cleanValue(out, { line: true });
  return { text: out, missing };
}

// a rich document for a row: each placeholder replaced by its value in the style of the placeholder's first character
export function renderDoc(doc, row, table) {
  const fields = lookup(table);
  const missing = [];
  let d = doc;
  const list = placeholders(doc.text);
  for (let i = list.length - 1; i >= 0; i--) {
    const p = list[i];
    const v = valueOf(p, row, fields);
    if (v.missing) { missing.unshift({ field: p.field, why: v.missing }); d = docEdit(d, p.a, p.b, '', d.sty[p.a] || 0); continue; }
    d = docEdit(d, p.a, p.b, cleanValue(v.value), d.sty[p.a] || 0);
  }
  return { doc: d, missing };
}

// One person's copy: { to: [{ name, email }], subject, doc | body, missing: [{ field, why, where }], raw: bool }.
// raw: what the person wrote has braces Mail can't read as a placeholder: such a message is never sent.
export function copyFor(draft, rcpt, table, { name = '' } = {}) {
  const row = rcpt.row;
  const subj = renderText(draft.subject, row, table, { mode: 'subject' });
  const missing = subj.missing.map((m) => ({ ...m, where: 'subject' }));
  const to = [{ name: name ? cleanValue(row[name] || '', { line: true }).replace(/[<>"]/g, '') : '', email: rcpt.email }];
  const out = { to, subject: subj.text, missing, raw: templateRaw(draft) };
  if (draft.format === 'rich') {
    const r = renderDoc(draft.doc, row, table);
    out.doc = r.doc;
    missing.push(...r.missing.map((m) => ({ ...m, where: 'body' })));
  } else {
    const r = renderText(draft.body, row, table, { mode: draft.format === 'markdown' ? 'markdown' : 'plain' });
    out.body = r.text;
    missing.push(...r.missing.map((m) => ({ ...m, where: 'body' })));
  }
  return out;
}

// Everything that stops the merge, before anything is sent:
//   { unknown: [field], rows: [{ index, email, fields: [field] }], raw: bool, noFields: bool }
// unknown: placeholders that name no column and have no fallback; rows: people for whom a placeholder would be empty;
// raw: braces Mail can't read as a placeholder; noFields: the message has no placeholder at all (allowed, but said).
export function mergeProblems(draft, table, recipients, opts = {}) {
  const fields = lookup(table);
  const all = [...placeholders(draft.subject), ...placeholders(bodyText(draft))];
  const unknown = [];
  for (const p of all) {
    if (!fields.has(keyOf(p.field)) && !(p.fallback != null && p.fallback.trim() !== '') && !unknown.some((u) => keyOf(u) === keyOf(p.field))) unknown.push(p.field);
  }
  const rows = [];
  for (const r of recipients) {
    const c = copyFor(draft, r, table, opts);
    const empty = [...new Set(c.missing.filter((m) => m.why === 'empty').map((m) => m.field))];
    if (empty.length) rows.push({ index: r.index, email: r.email, fields: empty });
  }
  const raw = templateRaw(draft);
  return { unknown, rows, raw, noFields: !all.length };
}
export const mergeReady = (p, n) => n > 0 && !p.unknown.length && !p.rows.length && !p.raw;

// the token a field button inserts
export const fieldToken = (f) => `{{${f}}}`;

// ---- the run ----

// The outcome of a run, kept for the summary and for Retry: { sent: [index], failed: [{ index, email, error }],
// skipped: [{ index, email, why }] }.
export const emptyRun = () => ({ sent: [], failed: [], skipped: [] });
export function runNote(run, rcpt, result) {
  if (result.ok) return { ...run, sent: [...run.sent, rcpt.index] };
  if (result.skipped) return { ...run, skipped: [...run.skipped, { index: rcpt.index, email: rcpt.email, why: result.skipped }] };
  return { ...run, failed: [...run.failed, { index: rcpt.index, email: rcpt.email, error: String(result.error || 'error') }] };
}
// who is still to be sent to after a run (the failed ones, and whoever a Stop left out); never someone already sent
export function retryList(recipients, run) {
  const done = new Set([...run.sent, ...run.skipped.map((s) => s.index)]);
  return recipients.filter((r) => !done.has(r.index));
}

// Encrypting: the people whose key is known get an encrypted copy; the others are listed, and go signed-only ONLY when
// the person said so (clearToo). states: { lowercase address: bool } → { encrypt: [rcpt], clear: [rcpt], held: [rcpt] }
export function splitByKey(recipients, states, clearToo) {
  const encrypt = [], clear = [], held = [];
  for (const r of recipients) {
    if (states && states[r.email.toLowerCase()]) encrypt.push(r);
    else if (clearToo) clear.push(r);
    else held.push(r);
  }
  return { encrypt, clear, held };
}
