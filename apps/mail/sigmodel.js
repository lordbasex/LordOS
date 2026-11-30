// sigmodel.js — signatures and templates, the pure part (Mail roadmap stage 2; server/tests/mail_sig_model_test.mjs;
// docs/MAIL.md "Signatures and templates"). Both live in Mail's own data folder (store.js), versioned; a signature or
// template body is a serialized richdoc.js document, validated when read.
//
// signatures.json  { v, list: [{ id, name, doc }], defaults: { <account id>: { new, reply } }, place: 'above' | 'below' }
// templates.json   { v, list: [{ id, name, subject, doc }] }
//
// Version 1 of signatures.json is made from the accounts file's one markdown `signature` per account (before stage 2):
// each becomes a signature named after the account, the default for its new messages and its replies.
import { docParse, docSerialize, docFromMarkdown, docIsEmpty } from './richdoc.js';

export const SIG_VERSION = 1;
export const TPL_VERSION = 1;
export const SIG_MAX = 50;
export const TPL_MAX = 200;
export const NAME_MAX = 80;
const ID = /^[a-z0-9]{1,24}$/;

export const newId = (taken, rnd = Math.random) => {
  for (;;) { const id = Math.floor(rnd() * 2 ** 40).toString(36).padStart(4, '0').slice(0, 12); if (!taken.has(id)) return id; }
};
const cleanName = (s, dflt) => (typeof s === 'string' && s.trim() ? s.replace(/[\r\n\t]/g, ' ').trim().slice(0, NAME_MAX) : dflt);

export function normalizeSignatures(raw, accounts = []) {
  const o = raw && typeof raw === 'object' && !Array.isArray(raw) ? raw : null;
  if (!o || !Number.isInteger(o.v)) return migrateSignatures(accounts);
  const seen = new Set();
  const list = [];
  for (const s of Array.isArray(o.list) ? o.list : []) {
    if (!s || !ID.test(s.id) || seen.has(s.id)) continue;
    seen.add(s.id);
    list.push({ id: s.id, name: cleanName(s.name, s.id), doc: docSerialize(docParse(s.doc)) });
    if (list.length >= SIG_MAX) break;
  }
  const defaults = {};
  if (o.defaults && typeof o.defaults === 'object') {
    for (const [acct, d] of Object.entries(o.defaults)) {
      if (typeof acct !== 'string' || acct.length > 200 || !d || typeof d !== 'object') continue;
      const pick = (x) => (typeof x === 'string' && seen.has(x) ? x : '');
      defaults[acct] = { new: pick(d.new), reply: pick(d.reply) };
    }
  }
  return { v: SIG_VERSION, list, defaults, place: o.place === 'below' ? 'below' : 'above' };
}

// accounts: the accounts file's mail accounts ({ id, name, email, signature })
export function migrateSignatures(accounts = []) {
  const list = [];
  const defaults = {};
  const taken = new Set();
  let n = 0;
  for (const a of accounts) {
    if (!a || typeof a.id !== 'string' || typeof a.signature !== 'string' || !a.signature.trim()) continue;
    const id = `m${(n++).toString(36)}`;
    taken.add(id);
    list.push({ id, name: cleanName(a.name || a.email, id), doc: docSerialize(docFromMarkdown(a.signature)) });
    defaults[a.id] = { new: id, reply: id };
  }
  return { v: SIG_VERSION, list, defaults, place: 'above' };
}

export const sigById = (sigs, id) => (id ? sigs.list.find((s) => s.id === id) || null : null);
// the signature an account's new message (kind 'new') or reply / forward (kind 'reply') starts with, or null
export function sigFor(sigs, acct, kind) {
  const d = sigs.defaults[acct];
  return sigById(sigs, d ? d[kind === 'reply' ? 'reply' : 'new'] : '');
}

export function addSignature(sigs, name, doc, rnd) {
  if (sigs.list.length >= SIG_MAX) return sigs;
  const id = newId(new Set(sigs.list.map((s) => s.id)), rnd);
  return { ...sigs, list: [...sigs.list, { id, name: cleanName(name, id), doc: docSerialize(doc) }] };
}
export function updateSignature(sigs, id, patch) {
  return {
    ...sigs,
    list: sigs.list.map((s) => (s.id !== id ? s : { ...s, ...(patch.name !== undefined ? { name: cleanName(patch.name, s.name) } : {}), ...(patch.doc ? { doc: docSerialize(patch.doc) } : {}) })),
  };
}
export function removeSignature(sigs, id) {
  const defaults = {};
  for (const [a, d] of Object.entries(sigs.defaults)) defaults[a] = { new: d.new === id ? '' : d.new, reply: d.reply === id ? '' : d.reply };
  return { ...sigs, list: sigs.list.filter((s) => s.id !== id), defaults };
}
export function setSigDefault(sigs, acct, kind, id) {
  const cur = sigs.defaults[acct] || { new: '', reply: '' };
  const v = id && sigById(sigs, id) ? id : '';
  return { ...sigs, defaults: { ...sigs.defaults, [acct]: { ...cur, [kind === 'reply' ? 'reply' : 'new']: v } } };
}

// ---- templates ----

export function normalizeTemplates(raw) {
  const o = raw && typeof raw === 'object' && !Array.isArray(raw) ? raw : {};
  const seen = new Set();
  const list = [];
  for (const s of Array.isArray(o.list) ? o.list : []) {
    if (!s || !ID.test(s.id) || seen.has(s.id)) continue;
    seen.add(s.id);
    list.push({ id: s.id, name: cleanName(s.name, s.id), subject: typeof s.subject === 'string' ? s.subject.replace(/[\r\n]/g, ' ').slice(0, 300) : '', doc: docSerialize(docParse(s.doc)) });
    if (list.length >= TPL_MAX) break;
  }
  return { v: TPL_VERSION, list };
}
// a template from a message being written: its subject and body (empty bodies are not kept)
export function addTemplate(tpls, { name, subject, doc }, rnd) {
  if (tpls.list.length >= TPL_MAX || docIsEmpty(doc)) return tpls;
  const id = newId(new Set(tpls.list.map((s) => s.id)), rnd);
  return { ...tpls, list: [...tpls.list, { id, name: cleanName(name, subject || id), subject: String(subject || '').replace(/[\r\n]/g, ' ').slice(0, 300), doc: docSerialize(doc) }] };
}
export const removeTemplate = (tpls, id) => ({ ...tpls, list: tpls.list.filter((s) => s.id !== id) });
export const renameTemplate = (tpls, id, name) => ({ ...tpls, list: tpls.list.map((s) => (s.id === id ? { ...s, name: cleanName(name, s.name) } : s)) });
