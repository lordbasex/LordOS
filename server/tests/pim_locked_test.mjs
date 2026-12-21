// pim_locked_test.mjs — Calendar and Reminders while the session keyring is locked (sdk/pimlockmodel.js, QA RC2-03):
// lord-maild's status read as locked or not, when the note is drawn (after the grace a login's own unlock needs) and
// the text of a refused save.
//
//   node tests/pim_locked_test.mjs        (from server/; run_suites.sh runs it when node exists)
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const M = await import(path.join(here, '../../sdk/pimlockmodel.js'));

let n = 0, bad = 0;
const eq = (name, got, want) => {
  n++;
  const g = JSON.stringify(got), w = JSON.stringify(want);
  if (g !== w) { bad++; console.log(`✗ ${name}: want ${w}, got ${g}`); }
};

// lord-maild's "status" (maild.c status_json: "cache": cc_state())
eq('locked', M.cacheLocked({ accounts: [], cache: 'locked' }), true);
eq('encrypted (the key came)', M.cacheLocked({ accounts: [], cache: 'encrypted' }), false);
eq('plain (no keyring at all)', M.cacheLocked({ cache: 'plain' }), false);
eq('no answer, an old lord-maild without the field, junk', [M.cacheLocked(null), M.cacheLocked({}), M.cacheLocked('locked'), M.cacheLocked({ cache: 'LOCKED' })], [false, false, false, false]);

// the note: only once locked for the grace (a password login opens the keyring a few seconds in)
const G = M.LOCKED_GRACE_MS;
eq('the grace outlasts lord-server\'s slow key retry (15 s) and stays under a minute', G > 15000 && G <= 60000, true);
eq('not locked', M.lockedShown(0, 1e6), false);
eq('just seen locked: not yet', M.lockedShown(1e6, 1e6 + 100), false);
eq('locked for less than the grace: not yet', M.lockedShown(1e6, 1e6 + G - 1), false);
eq('locked for the grace: shown', M.lockedShown(1e6, 1e6 + G), true);
eq('a grace of 0 shows it at once', M.lockedShown(1e6, 1e6, 0), true);
eq('a bad grace counts as 0', M.lockedShown(1e6, 1e6, 'x'), true);
eq('a bad since is not locked', [M.lockedShown(undefined, 1e6), M.lockedShown(-5, 1e6), M.lockedShown(NaN, 1e6)], [false, false, false]);

// a refused save
eq('locked: the keyring text', M.saveErrorKey('calendar', true), 'calendar.lockedSave');
eq('not locked: the usual one', M.saveErrorKey('calendar', false), 'calendar.saveFailed');
eq('reminders', [M.saveErrorKey('reminders', true), M.saveErrorKey('reminders', false)], ['reminders.lockedSave', 'reminders.saveFailed']);

console.log(`pim-locked-test: ${n} checks, ${bad} failures`);
process.exit(bad ? 1 : 0);
