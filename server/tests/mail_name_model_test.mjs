// Mail's account names (sdk/mailnamemodel.js), from server/: node tests/mail_name_model_test.mjs
import assert from 'node:assert/strict';
import { accountTitle, accountTitles, accountColor, accountInitials } from '../../sdk/mailnamemodel.js';

const presets = ['Gmail', 'Outlook.com', 'Yahoo', 'iCloud'];
const ms1 = { id: 'a1', kind: 'mail', name: 'Outlook.com', email: 'one@hotmail.com', user: 'one@hotmail.com' };
const ms2 = { id: 'a2', kind: 'mail', name: 'Outlook.com', email: 'two@hotmail.com', user: 'two@hotmail.com' };

// (ws187 QA) two Microsoft accounts saved with the preset's name read as their addresses, never "Outlook.com" twice
assert.equal(accountTitle(ms1, presets), 'one@hotmail.com');
assert.deepEqual([...accountTitles([ms1, ms2], presets).values()], ['one@hotmail.com', 'two@hotmail.com']);
// a preset name in another case is still the preset's
assert.equal(accountTitle({ ...ms1, name: 'outlook.com' }, presets), 'one@hotmail.com');
// no name: the address; no address either: the user
assert.equal(accountTitle({ id: 'x', name: '  ', email: 'a@b.com' }, presets), 'a@b.com');
assert.equal(accountTitle({ id: 'x', name: '', user: 'login' }, presets), 'login');
assert.equal(accountTitle(null, presets), '');
// the person's own label wins
assert.equal(accountTitle({ ...ms1, name: 'Personal' }, presets), 'Personal');
// two labels alike: each gets its address
assert.deepEqual([...accountTitles([{ ...ms1, name: 'Work' }, { ...ms2, name: 'work' }], presets).values()],
  ['Work (one@hotmail.com)', 'work (two@hotmail.com)']);
// a label alike another account's address: the label gets its own address, the address stays
assert.deepEqual([...accountTitles([{ ...ms1, name: 'two@hotmail.com' }, ms2], presets).values()],
  ['two@hotmail.com (one@hotmail.com)', 'two@hotmail.com']);
// a calendar and contacts account keeps its name, even a preset's ("iCloud" there is not an address)
assert.equal(accountTitle({ id: 'd', kind: 'dav', name: 'iCloud', user: 'me@icloud.com' }, presets), 'iCloud');
// no presets given: the name as saved
assert.equal(accountTitle(ms1), 'Outlook.com');
assert.equal(accountTitles(null).size, 0);
// the color dot: only #rrggbb
assert.equal(accountColor({ color: '#ff3b30' }), '#ff3b30');
for (const c of [undefined, '', 'red', '#fff', 'url(x)', '#ff3b30; x', 7]) assert.equal(accountColor({ color: c }), '');
// the account's icon: two words give two letters, an address or one word one, whole characters, upper case
assert.equal(accountInitials('Work Mail'), 'WM');
assert.equal(accountInitials('ana.perez@example.com'), 'A');
assert.equal(accountInitials('personal'), 'P');
assert.equal(accountInitials('  '), '?');
assert.equal(accountInitials(null), '?');
assert.equal(accountInitials('élan vital'), 'ÉV');
assert.equal(accountInitials('e\u0301cole Normale'), 'E\u0301N');      // a letter and its combining accent stay together
assert.equal(accountInitials('🎉 Party'), 'P');                      // a word without letters is skipped
assert.equal(accountInitials('Работа Дом'), 'РД');
console.log('mail-name-model-test: ok');
