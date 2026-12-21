// carrymodel.js — what a PDF Viewer window carries across a theme switch or a change of language (the TL-1 follow-up of
// QA Round 15). Pure logic, no lord.*.
//
// The annotations and form values live in lord-doc's copy of the document, which goes with the window: a theme switch
// discards the JS context and a change of language remounts every window (sdk/index.js carryAcrossRemount). So the
// window keeps a journal of what it did (each annotation as it was sent, the last value of each form field) and hands it
// over (wm.setUnsavedWork carry); the window that opens again takes it back (takeCarried) and plays it on the same file.
// Never the document's password: a protected file asks again, and the work waits until it is open. A value typed into
// a password field of the form (secret) never goes through the theme-carry file: hasSecret() tells the window to keep
// that state in memory only (a change of language) and carry nothing, so a theme switch asks first.

const MAX_ANNOTS = 2000;
const MAX_FIELDS = 2000;
const ANNOT_TYPES = new Set(['highlight', 'note', 'ink']);

const page = (v) => (Number.isInteger(v) && v >= 0 && v < 100000 ? v : -1);

// One annotation as lord-doc took it ({ page, type, … } with numbers, strings and arrays of them), or null.
function annotOk(a) {
  if (!a || typeof a !== 'object' || Array.isArray(a) || page(a.page) < 0 || !ANNOT_TYPES.has(a.type)) return null;
  return a;
}

// A note being typed ({ page, x, y, text }) or a stroke not finished ({ page, strokes }), or null.
function noteOk(n) {
  if (!n || typeof n !== 'object' || page(n.page) < 0 || typeof n.text !== 'string' || !Number.isFinite(n.x) || !Number.isFinite(n.y)) return null;
  return { page: n.page, x: n.x, y: n.y, text: n.text.slice(0, 65535) };
}
function inkOk(k) {
  if (!k || typeof k !== 'object' || page(k.page) < 0 || !Array.isArray(k.strokes)) return null;
  const strokes = k.strokes.filter((s) => Array.isArray(s) && s.every(Number.isFinite)).slice(0, 500);
  return strokes.length ? { page: k.page, strokes } : null;
}

// One form value: { id (lord-doc's field number), value (text, a choice's index, a box's state), secret (a password
// field) }, or null.
function fieldOk(f, allowSecret) {
  if (!f || typeof f !== 'object' || !Number.isInteger(f.id) || f.id < 0 || f.id > 999999) return null;
  const v = f.value;
  if (!(typeof v === 'boolean' || Number.isFinite(v) || (typeof v === 'string' && v.length < 65536))) return null;
  if (f.secret && !allowSecret) return null;
  return f.secret ? { id: f.id, value: v, secret: true } : { id: f.id, value: v };
}

// The form values in the order they were set, with field id's last value: set again, it goes to the end.
export function setFieldIn(fields, id, value, secret = false) {
  return [...fields.filter((f) => f.id !== id), secret ? { id, value, secret: true } : { id, value }];
}
export const hasSecret = (s) => !!s && Array.isArray(s.fields) && s.fields.some((f) => f && f.secret);

// The window's state → what it carries, or null when there is nothing (no document, nothing done to it).
// { path, annots: [annot], fields: [{ id, value, secret }], saved (a copy holds all of it), note, ink }
export function pdfCarry({ path, annots, fields, saved, note, ink }) {
  if (typeof path !== 'string' || !path) return null;
  const a = Array.isArray(annots) ? annots.filter(annotOk) : [];
  const f = Array.isArray(fields) ? fields.map((x) => fieldOk(x, true)).filter(Boolean) : [];
  const n = noteOk(note), k = inkOk(ink);
  if (!a.length && !f.length && !n && !k) return null;
  return { v: 1, path, annots: a, fields: f, saved: !!saved, note: n, ink: k };
}

// What a window took back (takeCarried) → the same shape checked, or null for anything else. allowSecret only for the
// state kept in memory (never what came through the file).
export function readPdfCarry(s, allowSecret = false) {
  if (!s || typeof s !== 'object' || s.v !== 1 || typeof s.path !== 'string' || !s.path.startsWith('/')) return null;
  const annots = Array.isArray(s.annots) ? s.annots.slice(0, MAX_ANNOTS).filter(annotOk) : [];
  const fields = Array.isArray(s.fields) ? s.fields.slice(0, MAX_FIELDS).map((f) => fieldOk(f, allowSecret)).filter(Boolean) : [];
  const note = noteOk(s.note), ink = inkOk(s.ink);
  if (!annots.length && !fields.length && !note && !ink) return null;
  return { v: 1, path: s.path, annots, fields, saved: !!s.saved, note, ink };
}

// Undo on a page took back that page's last annotation (lord-doc's undo): the journal drops the same one.
export function dropLastOnPage(annots, p) {
  for (let i = annots.length - 1; i >= 0; i--) if (annots[i].page === p) return [...annots.slice(0, i), ...annots.slice(i + 1)];
  return annots;
}
