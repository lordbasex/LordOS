// quickpartsmodel.js — the rules of the compose ribbon's Insert group that need no window: quick parts (pieces of
// formatted text saved once and inserted anywhere, Outlook's "Quick Parts"), the emoji used lately, and the size of
// the table the pointer picks on the grid. One file, ribbon-insert.json (store: quickparts.js), display content only.
import { docParse, docSerialize, docIsEmpty } from './richdoc.js';

export const QP_VERSION = 1;
export const QP_MAX = 100;                 // parts kept
export const QP_BYTES = 200 * 1024;        // one part's serialized piece
export const QP_NAME = 60;
export const RECENT_MAX = 24;
export const TABLE_ROWS = 50, TABLE_COLS = 20;
export const GRID = 10;

const ID = /^[a-z0-9]{6,16}$/;
const cleanName = (s, fallback) => {
  const v = String(s == null ? '' : s).replace(/[\u0000-\u001f\u007f]/g, ' ').replace(/\s+/g, ' ').trim().slice(0, QP_NAME);
  return v || fallback;
};
const newId = (taken, rnd) => {
  for (let i = 0; i < 50; i++) {
    let id = '';
    for (let k = 0; k < 8; k++) id += 'abcdefghijklmnopqrstuvwxyz0123456789'[Math.floor(rnd() * 36) % 36];
    if (!taken.has(id)) return id;
  }
  return null;
};
// the serialized piece, read again through richdoc's own parser (nothing is trusted from the file); null when too big
const cleanDoc = (raw) => {
  let d;
  try { d = docSerialize(docParse(raw)); } catch (e) { return null; }
  let n;
  try { n = JSON.stringify(d).length; } catch (e) { return null; }
  return n <= QP_BYTES ? d : null;
};
// one emoji: a short string with no control character and no ASCII letter or digit on its own
const isEmoji = (s) => typeof s === 'string' && s.length > 0 && s.length <= 16 && !/[\u0000-\u007f]/.test(s.replace(/[#*0-9]️?⃣/g, ''));

export function normalizeInsert(raw) {
  const o = raw && typeof raw === 'object' && !Array.isArray(raw) ? raw : {};
  const seen = new Set();
  const parts = [];
  for (const p of Array.isArray(o.parts) ? o.parts : []) {
    if (parts.length >= QP_MAX) break;
    if (!p || typeof p !== 'object' || !ID.test(p.id) || seen.has(p.id)) continue;
    const doc = cleanDoc(p.doc);
    if (!doc) continue;
    seen.add(p.id);
    parts.push({ id: p.id, name: cleanName(p.name, p.id), doc });
  }
  const recent = [];
  for (const e of Array.isArray(o.recent) ? o.recent : []) {
    if (recent.length >= RECENT_MAX) break;
    if (isEmoji(e) && !recent.includes(e)) recent.push(e);
  }
  return { v: QP_VERSION, parts, recent };
}

// why a piece can't be saved: 'empty' | 'full' | 'big' | null
export function partProblem(st, doc) {
  if (!doc || docIsEmpty(doc)) return 'empty';
  if (st.parts.length >= QP_MAX) return 'full';
  return cleanDoc(docSerialize(doc)) ? null : 'big';
}
export function addPart(st, name, doc, rnd = Math.random) {
  if (partProblem(st, doc)) return st;
  const id = newId(new Set(st.parts.map((p) => p.id)), rnd);
  if (!id) return st;
  const fallback = doc.text.replace(/[\s￼]+/g, ' ').trim().slice(0, 30) || id;
  return { ...st, parts: [...st.parts, { id, name: cleanName(name, fallback), doc: docSerialize(doc) }] };
}
export const renamePart = (st, id, name) => ({ ...st, parts: st.parts.map((p) => (p.id === id ? { ...p, name: cleanName(name, p.name) } : p)) });
export const removePart = (st, id) => ({ ...st, parts: st.parts.filter((p) => p.id !== id) });
export function movePart(st, id, by) {
  const i = st.parts.findIndex((p) => p.id === id), j = i + by;
  if (i < 0 || j < 0 || j >= st.parts.length) return st;
  const parts = st.parts.slice();
  [parts[i], parts[j]] = [parts[j], parts[i]];
  return { ...st, parts };
}
// the piece to insert (richdoc's doc), or null
export const partDoc = (st, id) => { const p = st.parts.find((x) => x.id === id); try { return p ? docParse(p.doc) : null; } catch (e) { return null; } };
export const partPreview = (p, n = 60) => { try { return docParse(p.doc).text.replace(/[\s￼]+/g, ' ').trim().slice(0, n); } catch (e) { return ''; } };

export function pushRecent(st, e) {
  if (!isEmoji(e)) return st;
  return { ...st, recent: [e, ...st.recent.filter((x) => x !== e)].slice(0, RECENT_MAX) };
}

// ---- the table grid ----

// the grid's cells are numbered row by row from 0: the table a cell stands for, and whether a cell is inside the
// table picked so far (pick: { rows, cols } or null)
export const cellTable = (i, n = GRID) => (Number.isInteger(i) && i >= 0 && i < n * n ? { rows: Math.floor(i / n) + 1, cols: (i % n) + 1 } : null);
export const cellLit = (i, pick, n = GRID) => { const c = cellTable(i, n); return !!(c && pick && c.rows <= pick.rows && c.cols <= pick.cols); };
const whole = (v, lo, hi, d) => { const k = Math.floor(Number(v)); return Number.isFinite(k) ? Math.max(lo, Math.min(hi, k)) : d; };
// what the "Insert table…" sheet asks for, kept inside what the editor accepts
export const clampTable = (rows, cols) => ({ rows: whole(rows, 1, TABLE_ROWS, 3), cols: whole(cols, 1, TABLE_COLS, 3) });
// a field's text while it is typed: digits only, at most 2
export const digits = (s) => String(s == null ? '' : s).replace(/\D/g, '').slice(0, 2);
