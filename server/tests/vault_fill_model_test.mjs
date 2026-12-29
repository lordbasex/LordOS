// vault_fill_model_test.mjs — what the Terminal's bars and the 🔑 of a sign-in do with the items of every open vault
// (sdk/vaultfill.js, sdk/loginmodel.js, apps/terminal/secret.js; docs/PASSWORDS-VAULTS.md 6). Made-up data. Run by run_suites.sh.
import { readFill, several, nameOf, itemKey, saveVault, lateNames } from '../../sdk/vaultfill.js';
import { exactMatches, alreadySaved } from '../../sdk/loginmodel.js';
import { rankEntries, alreadySaved as savedInTerminal } from '../../apps/terminal/secret.js';

let n = 0, bad = 0;
const eq = (what, got, want) => { n++; const g = JSON.stringify(got), w = JSON.stringify(want); if (g !== w) { bad++; console.log(`✗ ${what}\n    got  ${g}\n    want ${w}`); } };

const E = (vault, id, title, sub, host, cat = 'ssh') => ({ vault, id, cat, title, sub, host, url: `ssh://${host}` });
const answer = {
  save: 2, late: [],
  vaults: [{ no: 0, name: 'Personal' }, { no: 2, name: 'Work' }],
  entries: [E(0, 'aa', 'Server', 'ana', '10.0.0.20'), E(0, 'bb', 'Home NAS', 'ana', '192.168.1.10', 'network'),
    E(2, 'aa', 'Server', 'ana', '10.0.0.20'), E(2, 'cc', 'Test server', 'root', '10.0.0.20')],
};
const open = readFill(answer);

// what lord-server said, as it may be used
eq('no answer: as with one vault', [readFill(null), readFill('x'), readFill({})], [null, null, null]);
eq('an item of a vault that isn\'t listed is dropped', readFill({ ...answer, entries: [E(3, 'aa', 'x', 'y', 'h'), E('0', 'aa', 'x', 'y', 'h'), { id: 'aa' }, null] }).entries, []);
eq('nor is one without an id kept', readFill({ ...answer, entries: [{ vault: 0, title: 'x' }] }).entries, []);
eq('a vault said twice is one', readFill({ vaults: [{ no: 1, name: 'A' }, { no: 1, name: 'B' }] }).vaults, [{ no: 1, name: 'A' }]);
eq('only what the bars use', Object.keys(readFill({ ...answer, entries: [{ ...answer.entries[0], password: 'no', tags: [] }] }).entries[0]), ['vault', 'id', 'cat', 'title', 'sub', 'url', 'host']);
eq('one that is late and isn\'t listed says nothing', readFill({ ...answer, late: [7, 2] }).late, [2]);

// names
eq('two open: names', [several(open), nameOf(open, 0), nameOf(open, 2)], [true, 'Personal', 'Work']);
const one = readFill({ ...answer, vaults: [{ no: 2, name: 'Work' }] });
eq('one open, whichever it is: none', [several(one), nameOf(one, 2)], [false, '']);
eq('none open', [several(readFill({ vaults: [] })), several(null), nameOf(null, 0)], [false, false, '']);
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

console.log(`vault_fill_model_test: ${n - bad}/${n} checks`);
process.exit(bad ? 1 : 0);
