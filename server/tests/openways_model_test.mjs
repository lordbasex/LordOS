// openways_model_test.mjs — sdk/openwaysmodel.js: the way that is offered first and the list of the others (docs/UNLOCK-METHODS.md 4.4)
import { KINDS, kindsOf, lastByUse, lastOf, madeWith, staysFirst, usualWay, wayRows } from '../../sdk/openwaysmodel.js';

let ok = 0, bad = 0;
const eq = (what, got, want) => { const a = JSON.stringify(got), b = JSON.stringify(want); if (a === b) ok++; else { bad++; console.log(`FAIL ${what}: ${a}, not ${b}`); } };
const W = (...k) => k.map((kind) => ({ kind }));
const order = (ways, o) => wayRows(ways, o).map((r) => r.kind);
const line = (ways, kind, o) => wayRows(ways, o).find((r) => r.kind === kind)?.line;

// what is first
const three = W('password', 'key', 'recovery');
eq('nothing is remembered: the way it was made with', usualWay(three, { made: 'key' }), 'key');
eq('nothing at all: the first of the list', usualWay(three), 'password');
eq('the last one used', usualWay(three, { last: 'key', made: 'password' }), 'key');
eq('the recovery key, used last, is not first', usualWay(three, { last: 'recovery', made: 'key' }), 'key');
eq('nor when it is all that is said', usualWay(three, { last: 'recovery', made: 'recovery' }), 'password');
eq('it is when there is nothing else', usualWay(W('recovery')), 'recovery');
for (const strange of ['fido', 'PASSWORD', 'password ', '', null, undefined, 7, {}, ['key'], '__proto__', 'constructor', 'x'.repeat(5000)]) {
  eq(`a strange word (${String(strange).slice(0, 12)})`, usualWay(three, { last: strange, made: 'key' }), 'key');
  eq(`  and in both places (${String(strange).slice(0, 12)})`, usualWay(three, { last: strange, made: strange }), 'password');
}
eq('one that it no longer has', usualWay(three, { last: 'both', made: 'password' }), 'password');
eq('no ways', [usualWay([]), usualWay(null), wayRows(undefined), kindsOf([null, {}, { kind: 'odd' }])], ['', '', [], []]);

// a way that somebody else put
const added = [{ kind: 'both' }, { kind: 'password', strange: true }, { kind: 'recovery' }];
eq('a strange way is not first, though it was the last word', usualWay(added, { last: 'password', made: 'password' }), 'both');
eq('  nor "the one you used last time"', wayRows(added, { last: 'password' }).some((r) => r.last || r.line === 'last'), false);
eq('  and it is listed', order(added), ['both', 'password', 'recovery']);
eq('only a strange one and the recovery key: it is offered, the recovery key never', usualWay([{ kind: 'password', strange: true }, { kind: 'recovery' }]), 'password');
eq('one of a kind that is known is enough', usualWay([{ kind: 'key', strange: true }, { kind: 'key' }, { kind: 'password' }], { last: 'key' }), 'key');

// by the dates that a safe keeps
eq('the newest use', lastByUse([{ kind: 'password', used: 10 }, { kind: 'key', used: 30 }, { kind: 'key', used: 20 }]), 'key');
eq('  never the recovery key', lastByUse([{ kind: 'password', used: 10 }, { kind: 'recovery', used: 99 }]), 'password');
eq('  nor a strange one', lastByUse([{ kind: 'password', used: 10 }, { kind: 'key', used: 99, strange: true }]), 'password');
eq('  none was used', lastByUse([{ kind: 'password' }, { kind: 'key', used: 0 }, { kind: 'both', used: 'x' }, null]), '');

eq('made with the oldest', madeWith([{ kind: 'key', added: 5 }, { kind: 'password', added: 9 }, { kind: 'recovery', added: 1 }]), 'key');
eq('  made at once: the first of the list', madeWith([{ kind: 'key', added: 5 }, { kind: 'password', added: 5 }]), 'password');
eq('  nothing is known', [madeWith([{ kind: 'key' }, { kind: 'password', added: 3, strange: true }, null]), madeWith(null)], ['', '']);

// the list
eq('one way: no list to open', wayRows(W('password')).length, 1);
eq('several keys are one row', order(W('key', 'key', 'key', 'recovery')), ['key', 'recovery']);
eq('both together are one row', order(W('recovery', 'both')), ['both', 'recovery']);
eq('the usual one first', order(three, { last: 'key' }), ['key', 'password', 'recovery']);
eq('a vault of Passwords with everything', order(W('recovery', 'keyfile', 'passkey', 'key', 'password'), { last: 'keyfile' }), ['keyfile', 'password', 'passkey', 'key', 'recovery']);
for (const last of [...KINDS, '']) for (const made of [...KINDS, '']) eq(`the recovery key is the last one (${last}, ${made})`, order(W(...KINDS), { last, made }).at(-1), 'recovery');
eq('only the remembered one says so', wayRows(three, { last: 'key' }).map((r) => r.line), ['last', 'password', 'recovery']);
eq('  the one it was made with doesn\'t', wayRows(three, { made: 'key' }).map((r) => r.line), ['key', 'password', 'recovery']);

eq('first, while the ways are read again', [staysFirst(three, '', { last: 'key' }), staysFirst(three, 'key', { last: 'password' }), staysFirst([{ kind: 'password' }, { kind: 'recovery' }], 'key', {}), staysFirst([], 'key', {})], ['key', 'key', 'password', '']);
eq('one that is in doubt now doesn\'t stay first', staysFirst([{ kind: 'password', strange: true }, { kind: 'both' }], 'password', { last: 'password' }), 'both');
eq('nor the recovery key, when there is another way now', staysFirst(three, 'recovery', { made: 'key' }), 'key');
eq('what was first stays there', order(three, { last: 'password', first: 'key' }), ['key', 'password', 'recovery']);

// the security key
const one = (o) => ({ at: 'one', pin: true, tries: 8, ...o });
eq('not plugged in: plug it in', line(three, 'key', { key: { at: 'none' } }), 'key');
eq('plugged in', line(three, 'key', { key: one() }), 'keyIn');
eq('several, or one that can\'t be read: nothing is claimed', ['many', 'unknown', 'asking', 'off'].map((at) => line(three, 'key', { key: { at } })), ['key', 'key', 'key', 'key']);
eq('its PIN is locked: why', wayRows(three, { key: one({ tries: 0 }), last: 'key' })[0], { kind: 'key', line: 'locked', warn: true, last: true });
eq('  with both together too', line(W('both', 'recovery'), 'both', { key: one({ tries: 0 }) }), 'locked');
eq('  and only what uses the key', wayRows(three, { key: one({ tries: 0 }) }).filter((r) => r.warn).map((r) => r.kind), ['key']);
eq('it didn\'t say how many are left: not locked', line(three, 'key', { key: one({ tries: -1 }) }), 'keyIn');
eq('a key without a PIN is never locked', line(three, 'key', { key: one({ pin: false, tries: 0 }) }), 'keyIn');
eq('what is remembered', [lastOf(three, 'key'), lastOf(three, 'recovery'), lastOf(three, 'both'), lastOf(added, 'password')], ['key', '', '', '']);

console.log(`openways-model-test: ${ok} passed, ${bad} failed`);
process.exit(bad ? 1 : 0);
