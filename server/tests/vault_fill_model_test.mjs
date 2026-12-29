// vault_fill_model_test.mjs — what the Terminal's bars and the 🔑 of a sign-in do with the items of every open vault
// (sdk/vaultfill.js, sdk/loginmodel.js, apps/terminal/secret.js; docs/PASSWORDS-VAULTS.md 6). Made-up data. Run by run_suites.sh.
import { readFill, several, calledOf, openingOf, onlyFirst, itemKey, saveVault, lateNames, saveStep, saveNotes, SAVE_START, NONE_OPEN, WATCHED, NOT_LOOKED, ONE_VAULT } from '../../sdk/vaultfill.js';
import { randomBytes } from 'node:crypto';
import { readFileSync } from 'node:fs';
import { exactMatches, alreadySaved, loginEntry, newItemId } from '../../sdk/loginmodel.js';
import { rankEntries, alreadySaved as savedInTerminal, readSaved, saidOf } from '../../apps/terminal/secret.js';

let n = 0, bad = 0;
const eq = (what, got, want) => { n++; const g = JSON.stringify(got), w = JSON.stringify(want); if (g !== w) { bad++; console.log(`✗ ${what}\n    got  ${g}\n    want ${w}`); } };

const E = (vault, id, title, sub, host, cat = 'ssh') => ({ vault, id, cat, title, sub, host, url: `ssh://${host}` });
const answer = {
  save: 2, late: [],
  vaults: [{ no: 0, name: 'Personal', open: 4 }, { no: 2, name: 'Work', open: 9 }],
  entries: [E(0, 'aa', 'Server', 'ana', '10.0.0.20'), E(0, 'bb', 'Home NAS', 'ana', '192.168.1.10', 'network'),
    E(2, 'aa', 'Server', 'ana', '10.0.0.20'), E(2, 'cc', 'Test server', 'root', '10.0.0.20')],
};
const open = readFill(answer);

// what lord-server said, as it may be used
eq('no answer: as with one vault', [readFill(null), readFill('x'), readFill({})], [null, null, null]);
eq('an item of a vault that isn\'t listed is dropped', readFill({ ...answer, entries: [E(3, 'aa', 'x', 'y', 'h'), E('0', 'aa', 'x', 'y', 'h'), { id: 'aa' }, null] }).entries, []);
eq('nor is one without an id kept', readFill({ ...answer, entries: [{ vault: 0, title: 'x' }] }).entries, []);
eq('a vault said twice is one', readFill({ vaults: [{ no: 1, name: 'A' }, { no: 1, name: 'B' }] }).vaults, [{ no: 1, name: 'A', open: 0 }]);
eq('only what the bars use', Object.keys(readFill({ ...answer, entries: [{ ...answer.entries[0], password: 'no', tags: [] }] }).entries[0]), ['vault', 'id', 'cat', 'title', 'sub', 'url', 'host']);
eq('one that is late and isn\'t listed says nothing', readFill({ ...answer, late: [7, 2] }).late, [2]);

// names
eq('two open: names', [several(open), calledOf(open, 0), calledOf(open, 2)], [true, 'Personal', 'Work']);
eq('and which opening each is', [openingOf(open, 0), openingOf(open, 2), openingOf(open, 5), openingOf(null, 0)], [4, 9, 0, 0]);
const one = readFill({ ...answer, vaults: [{ no: 2, name: 'Work' }] });
eq('one open of several, whichever it is: named', [several(one), calledOf(one, 2)], [true, 'Work']);
eq('none open, or one vault', [several(readFill({ vaults: [] })), several(null), calledOf(null, 0)], [false, false, '']);
eq('only the principal, named', [onlyFirst(open).vaults, onlyFirst(open).entries.map((e) => e.id), onlyFirst(open).save, onlyFirst(one).vaults, onlyFirst(null)], [[{ no: 0, name: 'Personal', open: 4 }], ['aa', 'bb'], 0, [], null]);
const names = (...a) => readFill({ vaults: a.map((name, no) => ({ no, name })) }, 'Personal').vaults.map((v) => v.name);
eq('one that nobody named', names('', 'B'), ['Personal', 'B']);
eq('two with the same name, by their order in the list', names('Work', 'work', 'Work'), ['Work', 'work 2', 'Work 3']);
eq('the one nobody named and one called like that', names('', 'Personal'), ['Personal', 'Personal 2']);
eq('the number never makes it another one\'s name', names('Work', 'Work', 'Work 2'), ['Work', 'Work 3', 'Work 2']);

// the same id in two vaults is two items
eq('told apart', new Set(open.entries.map(itemKey)).size, 4);
eq('an item without a vault is the principal\'s', itemKey({ id: 'aa' }), itemKey({ vault: 0, id: 'aa' }));
eq('the sign-in of a server: every vault\'s, each with its own', exactMatches(open.entries, ['10.0.0.20']).map((e) => [e.vault, e.id]), [[0, 'aa'], [2, 'aa'], [2, 'cc']]);
eq('the Terminal\'s: that host first, then by title, and the vaults in their order', rankEntries(open.entries, '10.0.0.20').map((e) => [e.vault, e.id, e.match]),
  [[0, 'aa', true], [2, 'aa', true], [2, 'cc', true], [0, 'bb', false]]);
eq('with one vault nothing more is in a row', [Object.keys(rankEntries([{ id: 'a', cat: 'ssh', title: 't' }], '')[0]), Object.keys(exactMatches([{ id: 'a', host: 'h' }], ['h'])[0])],
  [['id', 'title', 'sub', 'match'], ['id', 'title', 'username', 'host']]);
eq('kept in any open vault: not offered again', [alreadySaved(open.entries, ['10.0.0.20'], 'root'), savedInTerminal(open.entries, { host: '10.0.0.20', user: 'root' })], [true, true]);
eq('kept only in a vault that is closed: offered', alreadySaved(readFill({ ...answer, vaults: [{ no: 0, name: 'Personal' }] }).entries, ['10.0.0.20'], 'root'), false);

// where it is saved
eq('the last one used', saveVault(open), 2);
eq('the one chosen', saveVault(open, 0), 0);
eq('the last one used is closed: the principal', saveVault({ ...open, save: 5 }), 0);
eq('and that one too: the first that is open', saveVault(readFill({ save: 0, vaults: [{ no: 4, name: 'A' }, { no: 2, name: 'B' }] })), 4);
eq('the chosen one closed meanwhile: not that one', saveVault(one, 0), 2);
eq('none open', [saveVault(readFill({ vaults: [] })), saveVault(null), saveVault(null, 0)], [null, null, null]);

eq('who didn\'t answer', lateNames(readFill({ ...answer, late: [2] })), ['Work']);

// ---- what happens while it is saved ----
const run = (...ev) => ev.reduce(saveStep, SAVE_START), look = (vaults) => ({ t: 'look', vaults }), send = { t: 'send' }, said = (no, word) => ({ t: 'said', no, word });
const picked = (s) => [s.to, s.busy && s.busy.no, s.done], said_ = (s) => saveNotes(s);
eq('two open: the last one used is offered', picked(run(look(open))), [2, null, false]);
eq('only one of several open: it is named', [picked(run(look(one))), several(run(look(one)).vaults)], [[2, null, false], true]);
const slow = run(look(open), send, said(2, 'late'));
eq('no answer: it may be saved, not that it isn\'t', [picked(slow), said_(slow)], [[2, null, false], [['mayBeSaved', 'Work']]]);
eq('another one chosen meanwhile: it may be in both', said_(run(look(open), send, said(2, 'late'), { t: 'choose', no: 0 })), [['both', 'Work']]);
eq('whoever watched has gone: the one that may have it, not the last one used', ((s) => [s.to, said_(s)])(run(look(open), { t: 'choose', no: 0 }, send, said(0, 'late'), { t: 'watched' }, look(open))), [0, [['mayBeSaved', 'Personal']]]);
// chosen by the person, or the one offered: somebody comes to look and leaves, and it is the one selected again
eq('whoever watched has gone: the one that was chosen', [run(look(open), { t: 'choose', no: 0 }, { t: 'watched' }, look(WATCHED), look(open)).to, said_(run(look(open), { t: 'choose', no: 0 }, { t: 'watched' }, look(open)))], [0, []]);
eq('the same when it is said by the vault\'s answer, and twice', [run(look(open), { t: 'choose', no: 0 }, send, said(0, 'watched'), { t: 'watched' }, look(open)).to, run(look(open), { t: 'choose', no: 0 }, { t: 'watched' }, look(open), { t: 'watched' }, look(open)).to], [0, 0]);
eq('locked by then: none in its place, and that one when it is open again', [run(look(open), { t: 'choose', no: 0 }, { t: 'watched' }, look(one)).to, run(look(open), { t: 'choose', no: 0 }, { t: 'watched' }, look(one), look(open)).to], [null, 0]);
eq('another one chosen then is the one', run(look(open), { t: 'choose', no: 0 }, { t: 'watched' }, look(one), { t: 'choose', no: 2 }, look(open)).to, 2);
// two in a row without an answer: neither is forgotten
const twice = run(look(open), send, said(2, 'late'), { t: 'choose', no: 0 }, send, said(0, 'late'));
eq('two with no answer: each is said', said_(twice), [['both', 'Work'], ['mayBeSaved', 'Personal']]);
eq('the second one was locked: the first may have it all the same', said_(saveStep(twice, said(0, 'locked'))), [['notSaved', 'Personal'], ['mayBeSaved', 'Work']]);
eq('it is saved when either says so', [saveStep(twice, said(2, 'ok')).done, saveStep(twice, said(0, 'ok')).done], [true, true]);
eq('the same one twice is once', said_(run(look(open), send, said(2, 'late'), send, said(2, 'late'))), [['mayBeSaved', 'Work']]);
eq('the answer that comes later', [run(look(open), send, said(2, 'late'), said(2, 'ok')).done, said_(run(look(open), send, said(2, 'late'), said(2, 'io')))], [true, [['failed']]]);
eq('and when it comes on the way to another', [run(look(open), send, said(2, 'late'), { t: 'choose', no: 0 }, send, said(2, 'ok')).done, picked(run(look(open), send, said(2, 'late'), { t: 'choose', no: 0 }, send, said(2, 'locked')))], [true, [0, 0, false]]);
const shut = run(look(open), send, said(2, 'locked'));
eq('locked: said, and none is chosen for the person', [picked(shut), said_(shut)], [[null, null, false], [['notSaved', 'Work']]]);
const alone = readFill({ ...answer, vaults: [{ no: 0, name: 'Personal', open: 4 }] });
eq('nor when it looks again with another open', [picked(saveStep(shut, look(alone))), picked(saveStep(saveStep(shut, look(alone)), send))], [[null, null, false], [null, null, false]]);
eq('unlocked again: that one', saveStep(shut, look(open)).to, 2);
const seen = run(look(open), send, said(2, 'watched'));
eq('somebody is watching: said as that, and not as locked', [picked(seen), said_(seen), seen.vaults.vaults], [[null, null, false], [['watched']], []]);
eq('and when somebody comes', said_(run(look(open), { t: 'watched' })), [['watched']]);
eq('nothing of that with one vault', run({ t: 'one' }, { t: 'watched' }).vaults, null);
eq('lord-server couldn\'t look: said, nothing is chosen, and nothing is sent', [picked(run(look(NOT_LOOKED))), said_(run(look(NOT_LOOKED))), run(look(NOT_LOOKED), send).busy], [[null, null, false], [['notLooked']], null]);
eq('a look that fails afterwards changes nothing', run(look(open), look(NOT_LOOKED)).vaults === open, true);
eq('none open', [said_(run(look(NONE_OPEN))), said_(run(look(WATCHED)))], [[['locked']], [['watched']]]);
eq('it couldn\'t be saved', [picked(run(look(open), send, said(2, 'io'))), said_(run(look(open), send, said(2, 'io')))], [[2, null, false], [['failed']]]);
eq('a word about one it wasn\'t sent to', run(look(open), send, said(0, 'locked')).busy.no, 2);
eq('nothing is chosen while it is on its way', run(look(open), send, { t: 'choose', no: 0 }).to, 2);
eq('one vault', [said_(run({ t: 'one', locked: true })), said_(run({ t: 'one' }, send, said(ONE_VAULT, 'late'))), said_(run({ t: 'one' }, send, said(ONE_VAULT, 'locked'))), run({ t: 'one' }, send, said(ONE_VAULT, 'late'), said(ONE_VAULT, 'ok')).done], [[['locked']], [['waiting']], [['locked']], true]);

// an offer is one item
eq('without lord-server\'s number there is none: lord-vault makes one', [newItemId(), 'id' in loginEntry({ kind: 'smb', host: 'h', password: 'p', id: newItemId() })], ['', false]);
globalThis.lord = { vault: { itemId: () => randomBytes(16).toString('hex') } };      // server/src/ui/js_vault.c's
const chance = Math.random;
Math.random = () => { throw new Error('not from here'); };
const ids = new Set(Array.from({ length: 2000 }, newItemId));
eq('an id as lord-vault\'s', [ids.size, [...ids].every((x) => /^[0-9a-f]{32}$/.test(x))], [2000, true]);
Math.random = chance;
globalThis.lord.vault.itemId = () => 'x"y';
eq('anything else isn\'t one', newItemId(), '');
eq('goes with the entry', [loginEntry({ kind: 'smb', host: 'h', password: 'p', id: 'ab' }).id, 'id' in loginEntry({ kind: 'smb', host: 'h', password: 'p' })], ['ab', false]);
// lord-server's number is the desktop's: an isolated app's own list of calls (Passwords is the only one that has lord.vault) doesn't have it; Linux apps have no lord.*
const calls = (table) => { const src = readFileSync(new URL('../src/ui/js_vault.c', import.meta.url), 'utf8'), at = src.indexOf(`JSCFunctionListEntry ${table}[]`); return [...src.slice(at, src.indexOf('\n};', at)).matchAll(/JS_CFUNC_DEF\("(\w+)"/g)].map((m) => m[1]); };
eq('itemId is the desktop\'s alone', ['vault_funcs', 'vault_app_funcs', 'keyring_app_funcs'].map((x) => [calls(x).includes('request'), calls(x).includes('itemId')]), [[true, true], [true, false], [true, false]]);
// the Terminal's: which offer an answer is about
eq('the answers to a save', readSaved('7 2 late;8 -1 ok;x;0 -1 over;9 1 "'), [{ token: 7, no: 2, word: 'late' }, { token: 8, no: -1, word: 'ok' }, { token: 0, no: -1, word: 'over' }]);
eq('another offer\'s isn\'t this one\'s', [saidOf({ token: 8 }, { token: 7 }), saidOf({ token: 8 }, { token: 8 }), saidOf({ token: 8 }, { token: 0 }), saidOf(null, { token: 7 })], [false, true, true, false]);

console.log(`vault_fill_model_test: ${n - bad}/${n} checks`);
process.exit(bad ? 1 : 0);
