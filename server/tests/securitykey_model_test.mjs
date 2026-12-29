// securitykey_model_test.mjs — what a sheet asks for about the security key that is plugged in (sdk/securitykeymodel.js).
import { keyAt, wantsPin, keyNeeds, fewTries } from '../../sdk/securitykeymodel.js';
let fails = 0, total = 0;
const eq = (what, got, want) => { total++; if (JSON.stringify(got) !== JSON.stringify(want)) { fails++; console.log(`FAIL ${what}: got ${JSON.stringify(got)}, want ${JSON.stringify(want)}`); } };

// what the native says
eq('none', keyAt({ keys: 0 }), { at: 'none' });
eq('several', keyAt({ keys: 2, pin: true }), { at: 'many' });
eq('one', keyAt({ keys: 1, name: 'A key', pin: true, tries: 8, min: 6, always: true }), { at: 'one', name: 'A key', pin: true, tries: 8, min: 6, always: true });
eq('its model has none', keyAt({ keys: 1, pin: false, canPin: false }).canPin, false);
eq('it wants to be taken out', keyAt({ keys: 1, pin: true, replug: true }).replug, true);
for (const r of [null, undefined, {}, { pin: true }, { keys: 1 }, { keys: 1, pin: 'yes' }, { keys: -1, pin: true }, { keys: 'x' }]) eq(`not an answer: ${JSON.stringify(r)}`, keyAt(r), { at: 'unknown' });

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
// a sheet never goes on without the PIN when it is known that it is needed, nor asks a key that has none
for (const key of [pin, bare]) for (const use of ['make', 'open']) for (const wants of [true, false, undefined]) for (const must of [true, false]) for (const chosen of [true, false]) {
  const n = keyNeeds(key, { use, wants, must }, { chosen, filled: false });
  eq(`${use} ${key.pin} ${wants} ${must} ${chosen}`, [n.field === 'needed' && n.go, !key.pin && !!n.field], [false, false]);
}
eq('few', [0, 1, 3, 4, 8].map(fewTries), [false, true, true, false, false]);
console.log(`securitykey-model-test: ${total - fails} passed, ${fails} failed`);
process.exit(fails ? 1 : 0);
