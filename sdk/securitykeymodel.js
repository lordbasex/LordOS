// securitykeymodel.js — what a sheet says and asks for about the security key that is plugged in (sdk/securitykey.jsx draws it). Pure: no lord.*, no React, no text
// (tests: server/tests/securitykey_model_test.mjs).

// What the native says of the keys that are plugged in (safenative.js keyState) → { at, name, pin, tries, min, always, canPin: false (its model has none), replug: true (it wants to be taken out first) }. at:
//   'off'      it can't be asked: the sheet is as it was before this existed     'asking'   it was asked
//   'none'     no key                                                            'one'      one, and whether it has a PIN
//   'many'     several: which one will be touched isn't known                    'unknown'  one that couldn't be read, or it wasn't allowed to
export function keyAt(r) {
  const n = Number(r?.keys);
  if (n === 0) return { at: 'none' };
  if (n > 1) return { at: 'many' };
  if (n !== 1 || typeof r.pin !== 'boolean') return { at: 'unknown' };
  return { at: 'one', name: String(r.name || '').slice(0, 60), pin: r.pin, tries: Number(r.tries) || 0, min: Number(r.min) || 4, always: r.always === true, ...(r.canPin === false ? { canPin: false } : null), ...(r.replug === true ? { replug: true } : null) };
}

// Do these ways of opening something need the key's PIN? true all of them, false none, undefined it isn't known, or some do
export const wantsPin = (ways) => (!ways?.length ? undefined : ways.every((w) => w.pin === true) ? true : ways.every((w) => w.pin === false) ? false : undefined);

// What is shown of it, whether the PIN is asked for, and whether the sheet may go on: { show, field: '' | 'optional' | 'needed', go }
//   use: 'make', a way in is being added with it; 'open', it is used as one that there is
//   wants (to open): wantsPin of the ways it may be     must (to make): it has to be with its PIN     other: the only key there is the one that was just used, and another one is needed
//   chosen: the person said to go on without a PIN      filled: there is something in the PIN's field
// show: 'plain' as always, when nothing is known; 'asking'; 'insert' plug it in; 'other' plug the other one in; 'pin' it has one; 'bare' it has none, and it will open with a touch; 'touch' nothing to type
export function keyNeeds(key, { use = 'open', wants, must = false, other = false } = {}, { chosen = false, filled = false } = {}) {
  const at = key?.at || 'off';
  if (at === 'asking') return { show: 'asking', field: '', go: false };
  if (at === 'none') return { show: 'insert', field: '', go: false };
  if (at !== 'one') return use === 'open' ? { show: 'plain', field: wants === false ? '' : 'optional', go: true } : { show: 'plain', field: 'optional', go: !must || filled };
  if (other) return { show: 'other', field: '', go: false };
  if (use === 'make') return key.pin ? { show: 'pin', field: 'needed', go: filled } : { show: 'bare', field: '', go: !must && chosen };
  if (!key.pin || wants === false) return { show: 'touch', field: '', go: true };
  return wants === true ? { show: 'pin', field: 'needed', go: filled } : { show: 'pin', field: 'optional', go: true };
}

// a wrong PIN with this many tries left is also told what happens after the last one
export const FEW_TRIES = 3;
export const fewTries = (tries) => tries > 0 && tries <= FEW_TRIES;
