// Mail's profiles and per-account notifications (sdk/mailprofilesmodel.js), from server/: node tests/mail_profiles_model_test.mjs
import assert from 'node:assert/strict';
import { profilesOf, activeProfile, scopeAccounts, addProfile, updateProfile, removeProfile, switchProfile, notifyAllowed, MAX_PROFILES }
  from '../../sdk/mailprofilesmodel.js';

const base = { accounts: [{ id: 'a1', kind: 'mail' }, { id: 'a2', kind: 'mail' }, { id: 'd1', kind: 'dav' }] };

// nothing saved: no profiles, every account, everything notifies
assert.deepEqual(profilesOf(base), []);
assert.equal(activeProfile(base), null);
assert.equal(scopeAccounts(base), null);
assert.equal(notifyAllowed(base, 'a1'), true);

// add two; ids are new, names trimmed, unknown accounts dropped
let { cfg, id: work } = addProfile(base, '  Work ', ['a1', 'zz', 'a1']);
assert.equal(work, 'p1');
assert.deepEqual(profilesOf(cfg), [{ id: 'p1', name: 'Work', accts: ['a1'], notify: true }]);
let home;
({ cfg, id: home } = addProfile(cfg, 'Home', ['a2']));
assert.equal(home, 'p2');

// switching: only its accounts, and only they notify
cfg = switchProfile(cfg, work);
assert.equal(activeProfile(cfg).name, 'Work');
assert.deepEqual(scopeAccounts(cfg), ['a1']);
assert.equal(notifyAllowed(cfg, 'a1'), true);
assert.equal(notifyAllowed(cfg, 'a2'), false);
// the profile's own switch
cfg = updateProfile(cfg, work, { notify: false });
assert.equal(notifyAllowed(cfg, 'a1'), false);
cfg = updateProfile(cfg, work, { notify: true, name: 'Office', accts: ['a1', 'a2', 'nope'] });
assert.deepEqual(profilesOf(cfg)[0], { id: 'p1', name: 'Office', accts: ['a1', 'a2'], notify: true });
// an account's own switch, and Mail's global one, win
assert.equal(notifyAllowed({ ...cfg, accounts: cfg.accounts.map((a) => (a.id === 'a2' ? { ...a, notify: false } : a)) }, 'a2'), false);
assert.equal(notifyAllowed({ ...cfg, notify: false }, 'a1'), false);
// an unknown profile can't be switched to; '' is every account
assert.equal(switchProfile(cfg, 'p9'), cfg);
assert.equal(scopeAccounts(switchProfile(cfg, '')), null);
// a stale active id (removed by hand): every account
assert.equal(activeProfile({ ...cfg, profile: 'p7' }), null);
// removing the active profile goes back to every account
cfg = removeProfile(cfg, work);
assert.equal(cfg.profile, '');
assert.deepEqual(profilesOf(cfg).map((p) => p.id), ['p2']);
// the next new id fills the first free one
assert.equal(addProfile(cfg, 'Again').id, 'p1');

// junk in the file: dropped, never thrown on
const junk = { ...base, profiles: [null, { id: 'BAD ID', name: 'x' }, { id: 'p1', name: 7, accts: 'a1' }, { id: 'p1', name: 'dup' }], profile: 'p1' };
assert.deepEqual(profilesOf(junk), [{ id: 'p1', name: '7', accts: [], notify: true }]);
// a profile without accounts shows none (an empty scope, not every account)
assert.deepEqual(scopeAccounts(junk), []);
assert.equal(notifyAllowed(junk, 'a1'), false);
// at most MAX_PROFILES
let many = base;
for (let i = 0; i < MAX_PROFILES + 3; i++) many = addProfile(many, `P${i}`).cfg;
assert.equal(profilesOf(many).length, MAX_PROFILES);
assert.equal(addProfile(many, 'one more').id, null);
// long names are cut
assert.equal(profilesOf(addProfile(base, 'x'.repeat(200)).cfg)[0].name.length, 60);

console.log('mail-profiles-model-test: ok');
