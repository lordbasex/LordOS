// optionsmodel.js — the compose ribbon's options of a draft (pure; server/tests/mail_ribbon_options_test.mjs).
//
// d.options = { importance: 'high' | 'low' | null, readReceipt, deliveryReceipt, noReactions: bool, replyTo: '',
//               show: { cc, bcc, from, replyTo } }
// lord-maild checks every value again and writes the headers itself (server/src/mail/compose.c options_hdrs); `show`
// is only the compose window's (which fields it draws) and is never sent.

import { utf8Length } from '../../../sdk/utf8.js';

export const IMPORTANCE = ['high', 'low'];
export const FLAGS = ['readReceipt', 'deliveryReceipt', 'noReactions'];
export const FIELDS = ['cc', 'bcc', 'from', 'replyTo'];

// what a draft carries, whatever was stored: only known keys with values of the right kind
export function normalizeOptions(o) {
  const x = o && typeof o === 'object' && !Array.isArray(o) ? o : {};
  const show = x.show && typeof x.show === 'object' && !Array.isArray(x.show) ? x.show : {};
  const out = { importance: IMPORTANCE.includes(x.importance) ? x.importance : null, replyTo: typeof x.replyTo === 'string' ? x.replyTo : '', show: {} };
  for (const k of FLAGS) out[k] = x[k] === true;
  // From is drawn unless the person hid it; the others only when asked for
  for (const k of FIELDS) out.show[k] = k === 'from' ? show[k] !== false : show[k] === true;
  return out;
}

// the same address rule as lord-maild's compose_email_ok: at most 254 bytes, one '@' with something on both sides, no
// space, control character or <>,;"\
export function replyToOk(e) {
  if (typeof e !== 'string' || !e || utf8Length(e) > 254) return false;
  const at = e.indexOf('@');
  if (at <= 0 || at === e.length - 1 || e.indexOf('@', at + 1) >= 0) return false;
  for (const ch of e) { const c = ch.codePointAt(0); if (c <= 0x20 || c === 0x7f || '<>,;"\\'.includes(ch)) return false; }
  return true;
}

// pressing High when it is high clears it; pressing the other one switches
export const toggleImportance = (o, which) => { const n = normalizeOptions(o); return { ...n, importance: n.importance === which ? null : IMPORTANCE.includes(which) ? which : n.importance }; };
export const toggleFlag = (o, k) => { const n = normalizeOptions(o); return FLAGS.includes(k) ? { ...n, [k]: !n[k] } : n; };
// hiding the Reply-To field also drops its address: a field that isn't shown must not change who gets the answers
export function toggleField(o, k) {
  const n = normalizeOptions(o);
  if (!FIELDS.includes(k)) return n;
  const on = !n.show[k];
  return { ...n, show: { ...n.show, [k]: on }, ...(k === 'replyTo' && !on ? { replyTo: '' } : {}) };
}
export const setReplyTo = (o, e) => { const n = normalizeOptions(o); return { ...n, replyTo: typeof e === 'string' ? e.trim() : '' }; };

// what goes in the send and draft requests: nothing that says nothing, no `show`, and no Reply-To that isn't an address
export function requestOptions(o) {
  const n = normalizeOptions(o), out = {};
  if (n.importance) out.importance = n.importance;
  for (const k of FLAGS) if (n[k]) out[k] = true;
  if (replyToOk(n.replyTo)) out.replyTo = n.replyTo;
  return Object.keys(out).length ? out : null;
}

// a line for the status bar or a chip: which options this message carries (keys of mail.ribbon.options.*)
export function activeOptionKeys(o) {
  const n = normalizeOptions(o), out = [];
  if (n.importance) out.push(n.importance === 'high' ? 'importanceHigh' : 'importanceLow');
  if (n.readReceipt) out.push('readReceipt');
  if (n.deliveryReceipt) out.push('deliveryReceipt');
  if (n.noReactions) out.push('noReactions');
  if (replyToOk(n.replyTo)) out.push('replyTo');
  return out;
}
