// caremodel.js — Inbox Care's lists and "Delete Mail…" (GitHub #449, docs/MAIL.md "Unsubscribe"), an account's servers
// and the Disk Space page as data. No drawing and no lord.*: the requests go through the function given, so
// tests/mail_care_model_test.mjs runs all of it over a made-up mailbox.
//
// Deleting a sender's mail uses two requests Mail always had, "list" and "move": the messages of one account's folder
// whose From address is that one are found first and counted, the person confirms that number, and exactly those go to
// the account's Trash. Never "delete": lord-maild's removes for good where there is no Trash (imap.c J_DELETE), while a
// move to a folder that isn't there is refused by the server and changes nothing.
export const PAGE = 500;            // what one "list" answers at most (store.c)
export const BATCH = 200;           // messages of one move: its IMAP line stays short whatever their numbers are

// ASCII only: an address whose letters merely fold to the same ones (the Kelvin sign and k) is another sender
const low = (s) => String(s || '').replace(/[A-Z]/g, (c) => c.toLowerCase());
export const sameSender = (a, b) => !!a && low(a) === low(b);

// the suggestions by account, in the accounts' order; an account with none is left out
export function careGroups(items, accounts) {
  return (accounts || []).filter((a) => a.kind === 'mail')
    .map((a) => ({ acct: a.id, items: (items || []).filter((it) => it.acct === a.id) })).filter((g) => g.items.length);
}

// every message of one folder, each once. A mailbox that changes between two pages is read again from the start, so none
// is missed; the third time it is taken as it comes
export async function wholeFolder(request, acct, folder) {
  let got = new Map();
  for (let turn = 0; turn < 3; turn++) {
    got = new Map();
    let version = null, same = true;
    for (let offset = 0; ; offset += PAGE) {
      const r = await request('list', { acct, folder, threaded: false, filter: 'all', offset, count: PAGE });
      const items = r.items || [];
      if (version === null) version = r.version;
      else if (r.version !== version && turn < 2) { same = false; break; }
      for (const it of items) if (it.acct === acct && it.folder === folder && it.uid > 0) got.set(it.uid, it);
      if (!items.length || offset + items.length >= (r.total || 0)) break;
    }
    if (same) break;
  }
  return [...got.values()];
}

// what the confirmation says: exactly the messages that will go
export async function findSender(request, { acct, folder, email }) {
  const items = (await wholeFolder(request, acct, folder)).filter((it) => sameSender(it.email, email));
  return { items, count: items.length, read: items.filter((it) => it.seen).length, flagged: items.filter((it) => it.flagged || it.pinned).length };
}

async function moveAll(request, { acct, folder, to, items }) {
  const done = [];
  for (let i = 0; i < items.length; i += BATCH) {
    const part = items.slice(i, i + BATCH);
    try { await request('move', { acct, folder, uids: part.map((it) => it.uid), to }); }
    catch (error) { return { done, error }; }
    done.push(...part);
  }
  return { done, error: null };
}

// the found messages to the account's Trash → what Undo needs: { acct, folder, trash, email, moved, total, before, error }
// (error: the server refused some; the ones in `moved` did go)
export async function trashFound(request, { acct, folder, trash, email, items }) {
  if (!trash || trash === folder) throw Object.assign(new Error('no-trash'), { code: 'no-trash' });
  // that sender's messages that were in the Trash already: Undo leaves them there
  const before = (await wholeFolder(request, acct, trash)).filter((it) => sameSender(it.email, email)).map((it) => it.uid);
  const { done, error } = await moveAll(request, { acct, folder, to: trash, items });
  return { acct, folder, trash, email, moved: done.map(keyOf), total: items.length, before, error };
}
const keyOf = (it) => `${it.date}|${low(it.email)}|${it.subject || ''}`;

// Undo: the moved messages have new numbers in the Trash, so they are found by date, sender and subject, each once, and
// moved back. lord-maild reads the Trash again after a move: asked for, and waited for a little.
export async function untrash(request, entry, { tries = 20, pause = 500, sleep = (ms) => new Promise((r) => setTimeout(r, ms)) } = {}) {
  const was = new Set(entry.before);
  let back = [];
  for (let k = 0; k < tries; k++) {
    if (k) await sleep(pause);
    const left = new Map();
    for (const key of entry.moved) left.set(key, (left.get(key) || 0) + 1);
    back = (await wholeFolder(request, entry.acct, entry.trash)).filter((it) => {
      const key = keyOf(it), n = left.get(key) || 0;
      if (!n || was.has(it.uid)) return false;
      left.set(key, n - 1);
      return true;
    });
    if (back.length >= entry.moved.length) break;
    if (!k) await request('sync', { acct: entry.acct, folder: entry.trash }).catch(() => {});
  }
  const { done, error } = await moveAll(request, { acct: entry.acct, folder: entry.trash, to: entry.folder, items: back });
  return { back: done.length, total: entry.moved.length, error };
}

// ---- an account's servers, read-only (Settings → Accounts) ----
// what lord-maild connects to, with its own defaults (maild.c server_from): [{ kind, host, port, security }], security
// 'ssl' | 'starttls' | 'none'. A calendars-and-contacts account: the address's host only, never what else a URL carries.
const SECS = { starttls: 'starttls', none: 'none' };
const server = (kind, s, port) => (s && s.host ? { kind, host: String(s.host), port: s.port > 0 && s.port <= 65535 ? s.port : port, security: SECS[s.security] || 'ssl' } : null);
function webServer(kind, url) {
  const m = /^(https?):\/\/(?:[^/?#]*@)?(\[[^\]/]+\]|[^/?#:]+)(?::(\d+))?(?:[/?#]|$)/i.exec(String(url || '').trim());
  if (!m) return null;
  const tls = m[1].toLowerCase() === 'https';
  return { kind, host: m[2], port: Number(m[3]) || (tls ? 443 : 80), security: tls ? 'ssl' : 'none' };
}
export function accountServers(a) {
  if (!a) return [];
  if (a.kind !== 'dav') return [server('imap', a.imap, 993), server('smtp', a.smtp, 465)].filter(Boolean);
  const cal = webServer('dav', a.url), card = webServer('dav', a.carddav);
  return [cal, card && (!cal || card.host !== cal.host || card.port !== cal.port) ? card : null].filter(Boolean);
}

// ---- Settings → Disk Space: lord-maild's "disk-use" by account, the biggest folder first ----
export function diskRows(answer, accounts) {
  const by = new Map((answer?.accounts || []).map((x) => [x.id, x]));
  const list = (accounts || []).filter((a) => a.kind === 'mail' && by.has(a.id)).map((a) => {
    const x = by.get(a.id);
    return { acct: a.id, bytes: x.bytes || 0, att: x.att || 0, folders: [...(x.folders || [])].filter((f) => f.bytes > 0 || f.n > 0).sort((p, q) => q.bytes - p.bytes) };
  });
  return { list, total: list.reduce((n, x) => n + x.bytes, 0) };
}
