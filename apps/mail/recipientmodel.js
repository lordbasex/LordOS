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
