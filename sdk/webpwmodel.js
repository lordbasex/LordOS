// webpwmodel.js — the browsers' connector of Passwords, the prompts' pure part (sdk/webpwprompt.jsx; tests in
// server/tests/webpw_model_test.mjs).

// What a page or a browser says, on one line of the prompt: no line breaks, control or bidi characters that would move the
// rest of it, and not so long that it pushes the buttons out
export function oneLine(s, max = 200) {
  const c = [...String(s ?? '').replace(/[\u0000-\u001f\u007f-\u009f\u200b-\u200f\u2028-\u202e\u2060-\u2069\ufeff\u061c]/g, ' ').replace(/\s+/g, ' ').trim()];
  return c.length > max ? `${c.slice(0, max - 1).join('')}…` : c.join('');
}

// The end of `host` that makes it another site, when it starts with the login's own address: ".entrar.test"
export function extraOf(host, own) {
  return host.length > own.length && host.startsWith(own) ? host.slice(own.length) : '';
}

// The logins of a question, the ones of the page's own address first; only those with a code where a code is asked for
export function loginRows(q) {
  const list = Array.isArray(q?.logins) ? q.logins : [];
  return list.filter((l) => l && typeof l.id === 'string' && (q.what !== 'code' || l.code === true))
    .map((l) => ({ id: l.id, rev: l.rev || '', title: oneLine(l.title), user: oneLine(l.user), host: oneLine(l.host), other: l.kind !== 'exact' }))
    .sort((a, b) => Number(a.other) - Number(b.other));
}
