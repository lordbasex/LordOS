// openwaysmodel.js — which way of opening something is offered first, and the list of the others ("More Options", docs/UNLOCK-METHODS.md 4.4). Pure: no lord.*, no React, no text
// (tests: server/tests/openways_model_test.mjs). sdk/openways.jsx draws it.
//
// ways: what this item opens with, as its own app already reads it before anything is opened: [{ kind, strange }]. Several of a kind (three security keys) are one row.
//   kind      'password', 'key' (a security key), 'both' (the password and the key together, one way), 'keyfile', 'passkey' (a password and a key file) or 'recovery'
//   strange   this computer never saw it, or doesn't answer for it: it's listed, but it's never what is offered first, nor "the one you used last time"

export const KINDS = Object.freeze(['both', 'password', 'passkey', 'keyfile', 'key', 'recovery']);      // the order of the list: the recovery key is always the last one
export const usesKey = (kind) => kind === 'key' || kind === 'both';

export const kindsOf = (ways) => KINDS.filter((k) => (ways || []).some((w) => w?.kind === k));
const known = (ways, kind) => (ways || []).some((w) => w?.kind === kind && !w.strange);

// The way that opened it last on this computer, by the date of each one's last use ("used", in seconds): for an app that keeps those already. '' when none did
export function lastByUse(ways) {
  const used = (ways || []).filter((w) => w && KINDS.includes(w.kind) && w.kind !== 'recovery' && !w.strange && Number(w.used) > 0);
  return used.reduce((a, w) => (!a || Number(w.used) > Number(a.used) ? w : a), null)?.kind || '';
}
// The one it was made with, by the dates they were added: the oldest that stays. Several of the same day and time: the first of KINDS
export function madeWith(ways) {
  const all = (ways || []).filter((w) => w && KINDS.includes(w.kind) && w.kind !== 'recovery' && !w.strange && Number(w.added) > 0);
  return all.reduce((a, w) => (!a || Number(w.added) < Number(a.added) || (Number(w.added) === Number(a.added) && KINDS.indexOf(w.kind) < KINDS.indexOf(a.kind)) ? w : a), null)?.kind || '';
}
// What this computer remembers of the item, when it still counts: a way that it has, that isn't strange, and never the recovery key (who uses it has usually lost the other one, and the
// usual way goes on being first). '' for a word that is missing or isn't one of ours
export const lastOf = (ways, last) => (typeof last === 'string' && last !== 'recovery' && KINDS.includes(last) && known(ways, last) ? last : '');

// The way that is offered first: the last one used; else the one it was made with; else the first of the list. The recovery key only when there is nothing else
export function usualWay(ways, { last = '', made = '' } = {}) {
  const kinds = kindsOf(ways);
  return lastOf(ways, last) || lastOf(ways, made) || kinds.find((k) => k !== 'recovery' && known(ways, k)) || kinds.find((k) => k !== 'recovery') || kinds[0] || '';
}

// The one that was first when the sheet opened stays first while the ways are read again (a change that is under way may write another date of last use), unless it is gone or in doubt
export const staysFirst = (ways, first, opts) => (first !== 'recovery' && kindsOf(ways).includes(first) && known(ways, first) ? first : usualWay(ways, opts));

// The list → [{ kind, line, warn, last }], the usual one first and the recovery key at the end. line: what is said under its name (the last word of its text, safes.how.<line>).
//   key    what is known of the security key that is plugged in (securitykeymodel.js keyAt); nothing is asked of it for this
//   first  the usual one as it was when the sheet opened: what is read again meanwhile doesn't move the list
//   last   it says "the one you used last time", which is only true of the one that is remembered
//   warn   it can't be used as things are now, and the line says why. It is dimmed and can be picked all the same: the key that is plugged in may not be the one that opens this
export function wayRows(ways, { last = '', made = '', key, first = '' } = {}) {
  const usual = first || usualWay(ways, { last, made }), was = lastOf(ways, last);
  return kindsOf(ways).sort((a, b) => (a === 'recovery') - (b === 'recovery') || (b === usual) - (a === usual)).map((kind) => {
    const locked = usesKey(kind) && key?.at === 'one' && key.pin === true && key.tries === 0;
    const line = locked ? 'locked' : kind === was ? 'last' : kind === 'key' && key?.at === 'one' ? 'keyIn' : kind;
    return { kind, line, warn: locked, last: kind === was };
  });
}
