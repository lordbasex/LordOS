// recipientmodel.js — who a compose window's To, Cc and Bcc really hold (pure; server/tests/mail_recipient_model_test.mjs).
//
// Found by the Hands QA of 0.8.9.6.4~ws206: an address the person typed whole was replaced by a suggestion (the list
// opens over the Subject row, and a click meant for Subject chose its first row), and that suggestion was somebody
// else's address kept with the name "basex <a@b.example>": the chip showed a@b.example and the message went elsewhere.

export const emailOk = (e) => /^[^@\s<>,;"]+@[^@\s<>,;"]+\.[^@\s<>,;"]+$/.test(String(e || ''));

// A name that looks like an address is not a name: it is dropped, and the chip, the suggestion and the To header show
// the address the message really goes to.
export const recipientName = (a) => { const n = String(a?.name || '').trim(); return n && !/[@<>]/.test(n) ? n : ''; };

// what a chip says: the name with the address beside it, or the address alone. Never a name without its address.
export const recipientLabel = (a) => (recipientName(a) ? `${recipientName(a)} <${a.email}>` : String(a?.email || ''));

// The suggestions for what was typed: a complete address typed by the person is always the first one, exactly as
// typed (a suggestion with that same address is merged into it); the others follow. have: the recipients already there.
export function recipientSuggestions(typed, found, have) {
  const q = String(typed || '').trim();
  const taken = new Set((have || []).map((y) => String(y.email || '').toLowerCase()));
  const rest = (found || []).filter((x) => x?.email && emailOk(x.email) && !taken.has(x.email.toLowerCase())).map((x) => ({ ...x, name: recipientName(x) }));
  if (!emailOk(q) || taken.has(q.toLowerCase())) return rest.slice(0, 8);
  const same = rest.find((x) => x.email.toLowerCase() === q.toLowerCase());
  return [same || { name: '', email: q }, ...rest.filter((x) => x !== same)].slice(0, 8);
}

// What was typed into a recipients field: "Name <address>" or an address.
export function parseTyped(s) {
  const m = /^\s*"?([^"<]*?)"?\s*<([^>]+)>\s*$/.exec(String(s || ''));
  if (m) return { name: m[1].trim(), email: m[2].trim() };
  return { name: '', email: String(s || '').trim() };
}

// The text still in a recipients field when the focus leaves it, or when the draft is saved, sent or closed (found by
// the QA of ws226: an address typed and left there, with no Enter or Tab, was in no draft). Every piece of it (pieces
// are parted by commas and semicolons) that is a complete address becomes a recipient, once; what is not an address yet
// stays text for the person to finish. → { list, rest }; list is the same array when nothing was added.
export function commitTyped(list, typed) {
  const have = Array.isArray(list) ? list : [];
  const taken = new Set(have.map((y) => String(y?.email || '').toLowerCase()));
  const added = [], rest = [];
  for (const piece of String(typed || '').split(/[,;]/)) {
    if (!piece.trim()) continue;
    const a = parseTyped(piece);
    if (!emailOk(a.email)) { rest.push(piece.trim()); continue; }
    if (taken.has(a.email.toLowerCase())) continue;
    taken.add(a.email.toLowerCase());
    added.push({ name: recipientName(a), email: a.email });
  }
  return { list: added.length ? [...have, ...added] : have, rest: rest.join(', ') };
}

// A draft with what its three fields still hold as text: → { draft, rest: { to, cc, bcc }, changed, left } (left: the
// first text that is no address, '' when there is none). draft is the same object when nothing was added.
export function mergeTyped(draft, typed) {
  const out = {}, rest = {};
  let changed = false;
  for (const k of ['to', 'cc', 'bcc']) {
    const r = commitTyped(draft?.[k], typed?.[k]);
    out[k] = r.list;
    rest[k] = r.rest;
    if (r.list !== (Array.isArray(draft?.[k]) ? draft[k] : null) && r.list.length !== (draft?.[k] || []).length) changed = true;
  }
  return { draft: changed ? { ...draft, ...out } : draft, rest, changed, left: rest.to || rest.cc || rest.bcc || '' };
}

// What Send checks, on the draft it sends: the one mergeTyped committed in that same call (review 2026-12-05: Send
// re-ran itself a moment later with the draft as it was before the commit, so an address typed only in Cc could be
// dropped or "Add at least one recipient" shown). → { error: '' | 'noRecipients' | 'badAddress', addr }
export function sendCheck(draft) {
  const all = ['to', 'cc', 'bcc'].flatMap((k) => (Array.isArray(draft?.[k]) ? draft[k] : []));
  if (!all.length) return { error: 'noRecipients', addr: '' };
  const bad = all.find((a) => !emailOk(a?.email));
  return bad ? { error: 'badAddress', addr: String(bad?.email || '') } : { error: '', addr: '' };
}
