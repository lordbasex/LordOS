// webpwmodel.js — the browsers' connector of Passwords, the prompts' pure part (sdk/webpwprompt.jsx; tests in
// server/tests/webpw_model_test.mjs).
import { VAULT_CATS } from './vaultcats.js';

// What a page or a browser says, on one line of the prompt: no line breaks, control or bidi characters that would move the
// rest of it, and not so long that it pushes the buttons out
export function oneLine(s, max = 200) {
  const c = [...String(s ?? '').replace(/[\u0000-\u001f\u007f-\u009f\u00ad\u061c\u200b-\u200f\u2028-\u202e\u2060-\u206f\ufeff]/g, ' ').replace(/\s+/g, ' ').trim()];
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
    .map((l) => ({ id: l.id, rev: l.rev || '', title: oneLine(l.title), user: oneLine(l.user), host: oneLine(l.host), other: l.kind !== 'exact', cat: typeof l.cat === 'string' ? l.cat : '' }))
    .sort((a, b) => Number(a.other) - Number(b.other));
}

// The vaults of a question, as lord-server's list names them: only when Passwords has more than one. first: what the first one is called
// when it has no name. Two of the same name say their file too
export function vaultFaces(q, first) {
  const list = (Array.isArray(q?.vaults) ? q.vaults : []).filter((v) => v && Number.isInteger(v.no)).map((v) => ({ no: v.no, name: oneLine(v.title, 60) || first, where: oneLine(v.where, 80), color: /^#[0-9a-f]{6}$/i.test(v.color) ? v.color : '' }));
  return list.map((v) => ({ no: v.no, color: v.color, name: v.where && list.some((o) => o.no !== v.no && o.name.toLowerCase() === v.name.toLowerCase()) ? `${v.name} · ${v.where}` : v.name }));
}

// The categories a new account may go to, as Passwords lists them: the built-in ones and the person's own (cats: lord-vault's,
// { id, name, icon, color, parent }), each under the one it belongs to. nameOf(id): a built-in one's name. A vault from somebody
// else can put odd names here and nothing more: one line each, a colour or none, never the id of a built-in one
export function catRows(cats, nameOf) {
  const all = Object.values(VAULT_CATS).map((c) => ({ ...c, name: nameOf(c.id), parent: '' })), have = new Set(all.map((c) => c.id));
  for (const c of Array.isArray(cats) ? cats : []) {
    if (!c || typeof c.id !== 'string' || !c.id || have.has(c.id)) continue;
    have.add(c.id);
    all.push({ id: c.id, icon: c.icon, color: /^#[0-9a-f]{6}$/i.test(c.color) ? c.color : '#8e8e93', name: oneLine(c.name, 60) || '?', parent: typeof c.parent === 'string' ? c.parent : '' });
  }
  const out = [], done = new Set();
  const walk = (list, depth) => list.forEach((c) => {
    if (done.has(c.id)) return;
    done.add(c.id);
    out.push({ ...c, depth });
    walk(all.filter((x) => x.parent === c.id), Math.min(depth + 1, 4));
  });
  walk(all.filter((c) => !c.parent || !have.has(c.parent)), 0);
  walk(all, 0);                          // two that say they are inside each other
  return out;
}
