// Inbox Care by account, a sender's mail to the Trash and back, an account's servers and the Disk Space page
// (apps/mail/caremodel.js, GitHub #449), from server/: node tests/mail_care_model_test.mjs
import assert from 'node:assert/strict';
import { careGroups, sameSender, wholeFolder, findSender, trashFound, untrash, accountServers, diskRows, PAGE, BATCH } from '../../apps/mail/caremodel.js';

const accounts = [{ id: 'a', kind: 'mail' }, { id: 'd', kind: 'dav' }, { id: 'b', kind: 'mail' }, { id: 'c', kind: 'mail' }];
// the accounts' own order; the same sender in two accounts stays two rows; an account with none, or gone, is not shown
const g = careGroups([{ acct: 'b', email: 'n@x', count: 9 }, { acct: 'a', email: 'n@x', count: 4 }, { acct: 'gone', email: 'q@x' }], accounts);
assert.deepEqual(g.map((x) => [x.acct, x.items.map((i) => i.count)]), [['a', [4]], ['b', [9]]]);
assert.deepEqual(careGroups(null, accounts), []);

assert.ok(sameSender('News@Shop.Example', 'news@shop.example'));
assert.ok(!sameSender('news@shop.example', 'news@shop.example.evil') && !sameSender('', '') && !sameSender(undefined, 'x'));
assert.ok(!sameSender('\u212Ait@x.example', 'kit@x.example'), 'a letter that only folds to k is another address');

// a made-up mailbox that answers "list", "move" and "sync" as lord-maild does (500 rows a page, new numbers after a move)
function box(rows) {
  const st = { msgs: rows.map((m) => ({ ...m })), reqs: [], version: 1, next: 100000, refuse: null, onList: null, lag: 0, hidden: [] };
  st.request = async (op, a) => {
    st.reqs.push({ op, ...a });
    if (op === 'sync') { return { ok: true }; }
    if (op === 'list') {
      st.onList?.(a);
      if (st.lag > 0 && a.folder === 'Trash') st.lag--; else { st.msgs.push(...st.hidden.splice(0)); }
      const l = st.msgs.filter((m) => m.acct === a.acct && m.folder === a.folder);
      return { total: l.length, version: st.version, items: l.slice(a.offset, a.offset + Math.min(500, a.count)) };
    }
    if (op === 'move') {
      if (st.refuse?.(a)) throw Object.assign(new Error('NO full'), { code: 'server' });
      for (const m of st.msgs.filter((x) => x.acct === a.acct && x.folder === a.folder && a.uids.includes(x.uid))) {
        st.msgs.splice(st.msgs.indexOf(m), 1);
        (st.lag ? st.hidden : st.msgs).push({ ...m, folder: a.to, uid: st.next++ });
      }
      st.version++;
      return { ok: true };
    }
    throw new Error(`unexpected ${op}`);
  };
  st.in = (acct, folder, email) => st.msgs.filter((m) => m.acct === acct && m.folder === folder && (!email || m.email.toLowerCase() === email));
  return st;
}
const mk = (acct, folder, uid, email, x = {}) => ({ acct, folder, uid, email, date: uid * 1000, subject: `s${uid}`, seen: false, ...x });
const rows = () => {
  const l = [];
  for (let i = 1; i <= 1300; i++) l.push(mk('a', 'INBOX', i, i % 2 ? 'news@shop.example' : 'olga@friends.example', { seen: i % 10 === 1, flagged: i === 3 }));
  for (let i = 1; i <= 5; i++) l.push(mk('b', 'INBOX', i, 'news@shop.example'));
  l.push(mk('a', 'Kept', 7, 'news@shop.example'), mk('a', 'Trash', 1, 'news@shop.example'), mk('a', 'Trash', 2, 'x@y.example'));
  l.push(mk('a', 'INBOX', 2001, 'NEWS@shop.example'));
  return l;
};
const who = { acct: 'a', folder: 'INBOX', email: 'news@shop.example' };
const quick = { sleep: async () => {} };

{
  const m = box(rows());
  const f = await findSender(m.request, who);
  assert.equal(f.count, 651);
  assert.equal(f.read, 130);
  assert.equal(f.flagged, 1);
  assert.ok(m.reqs.every((r) => r.op === 'list' && r.acct === 'a' && r.folder === 'INBOX' && r.count === PAGE), 'counting only lists that folder');
  // mail that comes after the count is not taken
  m.msgs.push(mk('a', 'INBOX', 3000, 'news@shop.example'));
  m.reqs.length = 0;
  const e = await trashFound(m.request, { ...who, trash: 'Trash', items: f.items });
  assert.deepEqual([e.moved.length, e.total, e.error, e.before], [651, 651, null, [1]]);
  const moves = m.reqs.filter((r) => r.op === 'move');
  assert.ok(moves.length === Math.ceil(651 / BATCH) && moves.every((r) => r.acct === 'a' && r.folder === 'INBOX' && r.to === 'Trash' && r.uids.length <= BATCH));
  assert.ok(m.reqs.every((r) => r.op !== 'delete' && !('permanent' in r)), 'never a delete');
  assert.deepEqual(m.in('a', 'INBOX', 'news@shop.example').map((x) => x.uid), [3000]);
  assert.equal(m.in('b', 'INBOX').length, 5, 'the other account is untouched');
  assert.equal(m.in('a', 'Kept').length, 1, 'another folder is untouched');
  assert.equal(m.in('a', 'INBOX', 'olga@friends.example').length, 650);
  // and back: only what was moved; what was in the Trash before stays there
  const u = await untrash(m.request, e, quick);
  assert.deepEqual([u.back, u.total, u.error], [651, 651, null]);
  assert.deepEqual(m.in('a', 'Trash').map((x) => x.uid), [1, 2]);
  assert.equal(m.in('a', 'INBOX', 'news@shop.example').length, 652);
}
{ // the server refuses the second batch: said, and Undo takes back the first
  const m = box(rows());
  let k = 0;
  m.refuse = () => ++k === 2;
  const f = await findSender(m.request, who);
  const e = await trashFound(m.request, { ...who, trash: 'Trash', items: f.items });
  assert.deepEqual([e.moved.length, e.total, e.error.code], [BATCH, 651, 'server']);
  m.refuse = null;
  assert.equal((await untrash(m.request, e, quick)).back, BATCH);
}
{ // the Trash is read again a little later; one emptied meanwhile gives back what is left
  const m = box(rows().filter((x) => x.uid < 20));
  m.lag = 4;
  const f = await findSender(m.request, who);
  const e = await trashFound(m.request, { ...who, trash: 'Trash', items: f.items });
  const u = await untrash(m.request, e, quick);
  assert.equal(u.back, f.count);
  assert.ok(m.reqs.some((r) => r.op === 'sync' && r.acct === 'a' && r.folder === 'Trash'));
  const f2 = await findSender(m.request, who), e2 = await trashFound(m.request, { ...who, trash: 'Trash', items: f2.items });
  m.msgs.splice(m.msgs.findIndex((x) => x.folder === 'Trash' && x.uid >= 100000), 1);
  const u2 = await untrash(m.request, e2, { ...quick, tries: 3 });
  assert.deepEqual([u2.back, u2.total], [f2.count - 1, f2.count]);
}
{ // no Trash folder: nothing is asked of the server
  const m = box(rows());
  await assert.rejects(trashFound(m.request, { ...who, trash: '', items: [] }), { code: 'no-trash' });
  await assert.rejects(trashFound(m.request, { ...who, trash: 'INBOX', items: [] }), { code: 'no-trash' });
  assert.equal(m.reqs.length, 0);
}
{ // a mailbox that changes between two pages is read again; one that never stops changing still ends
  const m = box(rows());
  let once = false;
  m.onList = (a) => { if (a.offset === PAGE && !once) { once = true; m.msgs.splice(0, 1); m.version++; } };
  const all = await wholeFolder(m.request, 'a', 'INBOX');
  assert.equal(all.length, 1300);
  assert.equal(new Set(all.map((x) => x.uid)).size, 1300);
  m.onList = () => { m.version++; };
  assert.equal((await wholeFolder(m.request, 'a', 'INBOX')).length, 1300);
}

// ---- servers: what lord-maild connects to, its defaults included, and nothing else of a URL ----
assert.deepEqual(accountServers({ kind: 'mail', imap: { host: 'i.x', port: 143, security: 'starttls' }, smtp: { host: 's.x' } }),
  [{ kind: 'imap', host: 'i.x', port: 143, security: 'starttls' }, { kind: 'smtp', host: 's.x', port: 465, security: 'ssl' }]);
assert.deepEqual(accountServers({ kind: 'mail', imap: { host: 'i.x', port: 70000, security: 'none' } }), [{ kind: 'imap', host: 'i.x', port: 993, security: 'none' }]);
assert.deepEqual(accountServers({ kind: 'dav', url: 'https://ana:secret@dav.x:8443/a?token=1', carddav: 'https://dav.x:8443/b' }), [{ kind: 'dav', host: 'dav.x', port: 8443, security: 'ssl' }]);
assert.deepEqual(accountServers({ kind: 'dav', url: 'http://[::1]/', carddav: 'https://cards.x/' }).map((s) => [s.host, s.port, s.security]), [['[::1]', 80, 'none'], ['cards.x', 443, 'ssl']]);
assert.deepEqual([accountServers(null), accountServers({ kind: 'dav', url: 'nonsense' }), accountServers({ kind: 'mail' })], [[], [], []]);

// ---- disk space ----
const dr = diskRows({ accounts: [{ id: 'b', bytes: 100, att: 10, folders: [{ name: 'INBOX', n: 2, bytes: 30 }, { name: 'Big', n: 1, bytes: 60 }, { name: 'Empty', n: 0, bytes: 0 }] }, { id: 'a', bytes: 5, folders: [] }, { id: 'old', bytes: 9 }] }, accounts);
assert.deepEqual(dr.list.map((x) => [x.acct, x.bytes, x.att, x.folders.map((f) => f.name)]), [['a', 5, 0, []], ['b', 100, 10, ['Big', 'INBOX']]]);
assert.equal(dr.total, 105);
assert.deepEqual(diskRows(null, accounts), { list: [], total: 0 });
console.log('mail-care-model-test: ok');
