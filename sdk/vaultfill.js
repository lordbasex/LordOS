// vaultfill.js — the Terminal's password bars, <AutofillButton> and <SaveLoginOffer> over every vault that is open
// (docs/PASSWORDS-VAULTS.md 6, V6), the pure part. server/tests/vault_fill_model_test.mjs.
//
// What lord.vault.fillList() answers (server/src/vault/vfill.c), when the person has several vaults:
//   { save, vaults: [{ no, name }], entries: [{ vault, id, cat, title, sub, url, host }], late: [no] }
//   only the open ones, in the list's order; no secret. save: the vault the last sign-in was saved in from outside
//   Passwords. late: open, and it didn't answer in time.
// The same item may be in two vaults under the same id (an item that another program copied), with another password in each: an
// item is its vault AND its id, everywhere here.
//
//   readFill(answer, first)     that answer as it may be used, or null: anything about a vault it didn't list is dropped. first: what a
//                               vault without a name is called. Two with the same name are told apart by a number ("Work", "Work 2")
//   several(open)               is there more than one open? Only then is a vault's name shown, or where to save asked
//   nameOf(open, no)            a vault's name to show beside an item; '' with only one open
//   calledOf(open, no)          its name, with one or several open (what is said when it locks); '' when it isn't open
//   saveOrder(open)             the vaults to choose from when saving: the last one used first, then the list's order
//   itemKey(e)                  what tells an item from every other
//   saveVault(open, chosen)     where a sign-in is saved: the chosen one while it is open, else the last one used, else the principal, else the
//                               first that is open; null when none is
//   lateNames(open)             the names of those that didn't answer

const num = (n) => Number.isInteger(n) && n >= 0;
const text = (s) => (typeof s === 'string' ? s : '');

export function readFill(answer, first = '') {
  if (!answer || typeof answer !== 'object' || !Array.isArray(answer.vaults)) return null;
  const vaults = [];
  for (const v of answer.vaults) if (v && num(v.no) && !vaults.some((x) => x.no === v.no)) vaults.push({ no: v.no, name: text(v.name) || first });
  const own = new Set(vaults.map((v) => v.name.toLowerCase())), used = new Set();
  for (const v of vaults) {
    let name = v.name;
    // the second one of the same name, and never a number that makes it another vault's name
    for (let i = 2; used.has(name.toLowerCase()) || (name !== v.name && own.has(name.toLowerCase())); i++) name = `${v.name} ${i}`;
    used.add(name.toLowerCase());
    v.name = name;
  }
  const listed = (no) => vaults.some((v) => v.no === no);
  const entries = (Array.isArray(answer.entries) ? answer.entries : []).filter((e) => e && num(e.vault) && listed(e.vault) && typeof e.id === 'string' && e.id)
    .map((e) => ({ vault: e.vault, id: e.id, cat: text(e.cat), title: text(e.title), sub: text(e.sub), url: text(e.url), host: text(e.host) }));
  return { save: num(answer.save) ? answer.save : 0, vaults, entries, late: (Array.isArray(answer.late) ? answer.late : []).filter(listed) };
}

// none is open that can be asked (all locked, or somebody else sees the screen by now): what a form that already had several
// goes on with, so it never turns into the one-vault form, which would save in the first
export const NONE_OPEN = Object.freeze({ save: 0, vaults: [], entries: [], late: [] });
export const several = (open) => !!open && open.vaults.length > 1;
export const nameOf = (open, no) => (several(open) && open.vaults.find((v) => v.no === no)?.name) || '';
export const calledOf = (open, no) => (open && open.vaults.find((v) => v.no === no)?.name) || '';
export const saveOrder = (open) => { const first = saveVault(open); return open ? [...open.vaults.filter((v) => v.no === first), ...open.vaults.filter((v) => v.no !== first)] : []; };
export const itemKey = (e) => `${e.vault || 0}:${e.id}`;

export function saveVault(open, chosen) {
  const has = (no) => !!open && open.vaults.some((v) => v.no === no);
  if (chosen !== undefined && chosen !== null && has(chosen)) return chosen;
  if (!open || !open.vaults.length) return null;
  return has(open.save) ? open.save : has(0) ? 0 : open.vaults[0].no;
}

export const lateNames = (open) => (open ? open.late.map((no) => open.vaults.find((v) => v.no === no).name) : []);
