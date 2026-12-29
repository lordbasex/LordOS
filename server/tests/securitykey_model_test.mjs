// securitykey_model_test.mjs — what a sheet asks for about the security key that is plugged in (sdk/securitykeymodel.js).
import { keyAt, wantsPin, addedAt, keyNeeds, fewTries, pinKept, worstKept } from '../../sdk/securitykeymodel.js';
let fails = 0, total = 0;
const eq = (what, got, want) => { total++; if (JSON.stringify(got) !== JSON.stringify(want)) { fails++; console.log(`FAIL ${what}: got ${JSON.stringify(got)}, want ${JSON.stringify(want)}`); } };

// what the native says
eq('none', keyAt({ keys: 0 }), { at: 'none' });
eq('several', keyAt({ keys: 2, pin: true }), { at: 'many' });
eq('one', keyAt({ keys: 1, name: 'A key', pin: true, tries: 8, min: 6, always: true }), { at: 'one', name: 'A key', pin: true, tries: 8, min: 6, always: true });
eq('how many tries are left, and none, and that it didn\'t say', [{ tries: 3 }, { tries: 0 }, {}, { tries: null }, { tries: -1 }, { tries: 'x' }].map((x) => keyAt({ keys: 1, pin: true, ...x }).tries), [3, 0, -1, -1, -1, -1]);
eq('its model has none', keyAt({ keys: 1, pin: false, canPin: false }).canPin, false);
eq('it wants to be taken out', keyAt({ keys: 1, pin: true, replug: true }).replug, true);
for (const r of [null, undefined, {}, { pin: true }, { keys: 1 }, { keys: 1, pin: 'yes' }, { keys: -1, pin: true }, { keys: 'x' }]) eq(`not an answer: ${JSON.stringify(r)}`, keyAt(r), { at: 'unknown' });

// two keys of one model, added the same day: their rows can be told apart
const row = (id, label, created) => ({ id, label, created }), D = (x) => `day ${Math.floor(x / 86400)}`, H = (x, s) => `${Math.floor(x % 86400 / 60)}${s ? `:${x % 60}` : ''}`;
const rows = (l) => l.map((s) => addedAt(s, l, (o) => o.label, D, H));
eq('the day is enough', rows([row(1, 'A', 86400), row(2, 'A', 172800), row(3, 'B', 86400)]), ['day 1', 'day 2', 'day 1']);
eq('the same name and day: the time too', rows([row(1, 'A', 86460), row(2, 'A', 86520), row(3, 'B', 86460)]), ['day 1 1', 'day 1 2', 'day 1']);
eq('and in the same minute, its seconds', rows([row(1, 'A', 86460), row(2, 'A', 86475), row(3, 'A', 86520)]), ['day 1 1:0', 'day 1 1:15', 'day 1 2']);
eq('one with no day', rows([row(1, 'A', 0), row(2, 'A', 86460)]), ['', 'day 1']);

// what is missing is named: each way by its own name
const { ERROR_TEXTS } = await import('../../apps/passwords/errormodel.js'), { readFileSync } = await import('node:fs');
const en = JSON.parse(readFileSync(new URL('../../assets/locales/en/passwords.json', import.meta.url))), text = (w) => en[ERROR_TEXTS[w].replace('passwords.', '')];
eq('what is missing', [/password.*key file.*security key/.test(text('missing-factor')), text('no-password'), text('no-keyfile')], [true, 'The password is missing.', 'The key file is missing.']);

eq('every way needs it', wantsPin([{ pin: true }, { pin: true }]), true);
eq('none does', wantsPin([{ pin: false }]), false);
for (const l of [[], null, [{}], [{ pin: true }, { pin: false }], [{ pin: true }, {}]]) eq(`not known: ${JSON.stringify(l)}`, wantsPin(l), undefined);

const pin = { at: 'one', pin: true }, bare = { at: 'one', pin: false }, show = (...a) => { const n = keyNeeds(...a); return [n.show, n.field, n.go]; };
// making a way
for (const at of ['off', 'many', 'unknown']) eq(`make, ${at}: as always`, show({ at }, { use: 'make' }), ['plain', 'optional', true]);
eq('make, no key: to plug it in, and it waits', show({ at: 'none' }, { use: 'make' }), ['insert', '', false]);
eq('make, a PIN: it waits for it', [show(pin, { use: 'make' }), show(pin, { use: 'make' }, { filled: true })], [['pin', 'needed', false], ['pin', 'needed', true]]);
eq('make, none: it waits for the person to say so', [show(bare, { use: 'make' }), show(bare, { use: 'make' }, { chosen: true })], [['bare', '', false], ['bare', '', true]]);
eq('make, and it must have one', [show(bare, { use: 'make', must: true }, { chosen: true }), show(pin, { use: 'make', must: true }, { filled: true }), show({ at: 'many' }, { use: 'make', must: true }), show({ at: 'many' }, { use: 'make', must: true }, { filled: true })],
  [['bare', '', false], ['pin', 'needed', true], ['plain', 'optional', false], ['plain', 'optional', true]]);
eq('make, the only one is the one that was just used', [show(pin, { use: 'make', other: true }, { filled: true }), show({ at: 'many' }, { use: 'make', other: true })], [['other', '', false], ['plain', 'optional', true]]);
// opening
for (const at of ['off', 'many', 'unknown']) eq(`open, ${at}: as always`, [true, false, undefined].map((wants) => show({ at }, { wants })), [['plain', 'optional', true], ['plain', '', true], ['plain', 'optional', true]]);
eq('open, no key', show({ at: 'none' }, { wants: false }), ['insert', '', false]);
eq('open, a way that needs the PIN', [show(pin, { wants: true }), show(pin, { wants: true }, { filled: true })], [['pin', 'needed', false], ['pin', 'needed', true]]);
eq('open, a way that doesn\'t: only the touch, though the key has one', show(pin, { wants: false }), ['touch', '', true]);
eq('open, a key without one: only the touch', [true, false, undefined].map((wants) => show(bare, { wants })), [['touch', '', true], ['touch', '', true], ['touch', '', true]]);
eq('open, some need it: it may be left out', show(pin, {}), ['pin', 'optional', true]);
eq('while it is asked, nothing', show({ at: 'asking' }, { use: 'make' }), ['asking', '', false]);
// locked for good: said before anything is typed. A key that didn't say how many tries are left isn't locked
const gone = { at: 'one', pin: true, tries: 0 }, silent = { at: 'one', pin: true, tries: -1 };
eq('make, locked: another key', [show(gone, { use: 'make' }), show(gone, { use: 'make', must: true }, { filled: true }), show(gone, { use: 'make', wants: false })], Array(3).fill(['locked', '', false]));
eq('make, locked, but another one is wanted anyway', show(gone, { use: 'make', other: true }), ['other', '', false]);
eq('open, locked: only a way that asks for a touch may open', [true, false, undefined].map((wants) => show(gone, { wants })), [['locked', '', false], ['touch', '', true], ['locked', '', true]]);
eq('not known is not locked', [show(silent, { use: 'make' }), show(silent, { wants: true })], [['pin', 'needed', false], ['pin', 'needed', false]]);
eq('a key without a PIN is never locked', show({ at: 'one', pin: false, tries: 0 }, { use: 'make' }), ['bare', '', false]);
// a sheet never goes on without the PIN when it is known that it is needed, nor asks a key that has none
for (const key of [pin, bare]) for (const use of ['make', 'open']) for (const wants of [true, false, undefined]) for (const must of [true, false]) for (const chosen of [true, false]) {
  const n = keyNeeds(key, { use, wants, must }, { chosen, filled: false });
  eq(`${use} ${key.pin} ${wants} ${must} ${chosen}`, [n.field === 'needed' && n.go, !key.pin && !!n.field], [false, false]);
}
eq('few, and never a number that isn\'t known', [0, 1, 3, 4, 8, -1].map(fewTries), [false, true, true, false, false, false]);
// asked once more without its PIN: only a yes, or not having been asked, says nothing; what isn't known is never taken as good news
eq('does it demand its PIN', [undefined, null, '', 'yes', true, 'no', false, 'unknown', 'other', 1, {}].map(pinKept), ['', '', '', '', '', 'no', 'no', 'unknown', 'unknown', 'unknown', 'unknown']);
eq('of several keys, the worst', [worstKept('', ''), worstKept('', 'unknown'), worstKept('unknown', 'no'), worstKept('no', ''), worstKept()], ['', 'unknown', 'no', 'no', '']);
console.log(`securitykey-model-test: ${total - fails} passed, ${fails} failed`);
process.exit(fails ? 1 : 0);
