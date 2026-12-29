// vaultwire_test.mjs — an answer is taken only from the vault that was asked (sdk/vaultwire.js; docs/PASSWORDS-VAULTS.md 10).
import { createWire } from '../../sdk/vaultwire.js';
let n = 0, bad = 0;
const ok = (c, w) => { n++; if (!c) { bad++; console.log(`FAIL: ${w}`); } };
const state = (p) => Promise.race([p.then((v) => ['ok', v], (e) => ['error', e.code]), new Promise((r) => setTimeout(() => r(['waits']), 5))]);

const w = createWire(), heard = [];
w.listeners.add((ev, no) => heard.push([ev, no]));
const a = w.wait(5, 0), b = w.wait(6, 2);
w.take([{ id: 5, kind: 'rep', vault: 2, data: { ok: true, value: 'forged' } }, { id: 6, kind: 'rep', vault: 0, data: { ok: true } }, { id: 6, kind: 'rep', data: { ok: true } }]);
ok((await state(a))[0] === 'waits' && (await state(b))[0] === 'waits', 'another vault’s answer isn’t taken, nor does it end the wait');
w.take([{ id: 5, kind: 'evt', vault: 0, data: { ok: true } }, { id: 5, kind: 'other', vault: 0, data: { ok: true } }]);
ok((await state(a))[0] === 'waits', 'nor what isn’t an answer');
w.take([{ id: 6, kind: 'rep', vault: 2, data: { ok: true, value: 'its own' } }, { id: 5, kind: 'rep', vault: 0, data: { error: 'bad-password' } }]);
ok((await b).value === 'its own' && (await state(a))[1] === 'bad-password' && !w.busy(), 'each its own');
heard.length = 0;
w.take([{ id: 0, kind: 'evt', vault: 2, data: { ev: 'vaults', list: { vaults: [{ no: 0, title: 'forged' }] } } }]);
ok(!heard.length, 'a vault can’t say what the list is');
w.take([{ id: 0, kind: 'vaults', vault: 0, data: { vaults: [] } }]);
ok(heard.length === 1 && heard[0][0].ev === 'vaults' && heard[0][0].list.vaults.length === 0, 'lord-server does');
{
  const was = heard.length;
  w.take([{ id: 0, kind: 'evt', vault: 1, data: { ev: 'key' } }]);
  ok(heard.length === was, 'a vault can\'t say that a security key came');
  w.take([{ id: 0, kind: 'key', vault: 0, data: {} }]);
  ok(heard.length === was + 1 && heard[was][0].ev === 'key', 'lord-server does');
}
{
  const was = heard.length;
  w.take([{ id: 0, kind: 'evt', vault: 1, data: { ev: 'came', place: { token: 4, name: 'Forged.kdbx', folder: '~' } } }]);
  ok(heard.length === was, 'a vault can\'t say that one came from an account');
  w.take([{ id: 0, kind: 'came', vault: 0, data: { error: 'gone' } }]);
  ok(heard.length === was + 1 && heard[was][0].ev === 'came' && heard[was][0].place.error === 'gone', 'lord-server does');
}
const c = w.wait(7, 2), d = w.wait(8, 3);
w.take([{ id: 0, kind: 'evt', vault: 2, data: { ev: 'crash' } }]);
ok((await state(c))[1] === 'crash' && (await state(d))[0] === 'waits', 'one that ends fails only what it was asked');
w.take(null); w.take('x'); w.take([null, 3, {}]);
ok(true, 'nothing breaks it');
console.log(`vaultwire_test: ${n - bad}/${n}`);
process.exit(bad ? 1 : 0);
