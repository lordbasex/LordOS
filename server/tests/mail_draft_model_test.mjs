// A draft never loses text (apps/mail/draftmodel.js), from server/: node tests/mail_draft_model_test.mjs
import assert from 'node:assert/strict';
import { dueSaves, recoveryEntry, worthKeeping, pickSlot, recoveryOffers, draftOfEntry, RECOVERY_SLOTS, LOCAL_IDLE_MS, saveReason, LOCAL_MAX_MS, SERVER_IDLE_MS, SERVER_MAX_MS } from '../../apps/mail/draftmodel.js';

let n = 0;
const ok = (c, m) => { assert.ok(c, m); n++; };
const eq = (a, b, m) => { assert.deepEqual(a, b, m); n++; };

// ---- when each save is due ----
const T = 1000000;
const s0 = { changedAt: 0, localAt: 0, serverAt: 0, unsavedSince: 0, unsyncedSince: 0, saving: false };
eq(dueSaves(s0, T), { local: false, server: false }, 'nothing written: nothing to save');
const typed = { ...s0, changedAt: T, unsavedSince: T, unsyncedSince: T };
eq(dueSaves(typed, T + LOCAL_IDLE_MS - 1), { local: false, server: false }, 'still typing');
eq(dueSaves(typed, T + LOCAL_IDLE_MS), { local: true, server: false }, 'a moment after the last key: the copy on this computer');
eq(dueSaves({ ...typed, localAt: T }, T + LOCAL_IDLE_MS), { local: false, server: false }, 'the copy has it');
eq(dueSaves({ ...typed, localAt: T }, T + SERVER_IDLE_MS), { local: false, server: true }, 'a longer pause: the draft on the server');
eq(dueSaves({ ...typed, localAt: T, serverAt: T }, T + SERVER_IDLE_MS * 10), { local: false, server: false }, 'both have it');
// typing without a pause: neither waits for ever
const busy = { ...s0, changedAt: T + 60000, unsavedSince: T, unsyncedSince: T };
ok(dueSaves({ ...busy, changedAt: T + LOCAL_MAX_MS, unsavedSince: T }, T + LOCAL_MAX_MS).local, 'typing on: the copy at least every few seconds');
ok(!dueSaves({ ...busy, changedAt: T + LOCAL_MAX_MS - 1 }, T + LOCAL_MAX_MS - 1).local, 'not before');
ok(dueSaves({ ...busy, changedAt: T + SERVER_MAX_MS }, T + SERVER_MAX_MS).server, 'typing on: the server at least every 30 s');
ok(!dueSaves({ ...busy, changedAt: T + SERVER_MAX_MS, saving: true }, T + SERVER_MAX_MS).server, 'never two server saves at once');
ok(LOCAL_IDLE_MS < SERVER_IDLE_MS && LOCAL_MAX_MS < SERVER_MAX_MS && LOCAL_IDLE_MS <= 2000, 'the copy on this computer always comes first, within 2 s of a pause');
// a change made while a save ran is still unsaved after it
eq(dueSaves({ ...typed, changedAt: T + 500, localAt: T, serverAt: T }, T + 500 + SERVER_IDLE_MS), { local: true, server: true }, 'changed since both saves');

// ---- what is kept ----
const src = { v: 1, format: 'rich', acct: 'w1', to: [{ name: 'Ana', email: 'ana@x.org' }], cc: [], bcc: [], subject: 'Re: Rates', doc: { t: 'Thanks!\n', r: [], s: [] } };
const e = recoveryEntry(src, { at: T, draftUid: 12, draftFolder: 'Drafts', attachments: 2, pictures: 1 });
eq(e, { v: 1, at: T, src, draftUid: 12, draftFolder: 'Drafts', lost: { attachments: 2, pictures: 1 } }, 'the state, the server draft it replaces, and what could not be kept');
eq(recoveryEntry(src, { at: T }), { v: 1, at: T, src }, 'no draft on the server yet, no files');
ok(worthKeeping(e), 'text, a subject and a recipient');
ok(worthKeeping(recoveryEntry({ format: 'plain', body: 'x', to: [] }, { at: 1 })) && worthKeeping(recoveryEntry({ format: 'rich', doc: { t: '' }, subject: 'S' }, { at: 1 }))
  && worthKeeping(recoveryEntry({ format: 'rich', doc: { t: ' \n' }, to: [{ email: 'a@b.c' }] }, { at: 1 })), 'any one of them is enough');
ok(!worthKeeping(recoveryEntry({ format: 'rich', doc: { t: '\n\n' }, subject: ' ', to: [], cc: [], bcc: [] }, { at: 1 })) && !worthKeeping(null) && !worthKeeping({}), 'an untouched window is not kept');

// ---- slots ----
const it = (slot, at, more = {}) => ({ slot, data: recoveryEntry({ ...src, ...more }, { at }) });
eq(pickSlot([], null), 0, 'the first free slot');
eq(pickSlot([it(0, 5), it(1, 6), it(3, 7)], null), 2, 'a gap is used');
eq(pickSlot([it(0, 5)], 7), 7, 'a window keeps its own slot');
const full = Array.from({ length: RECOVERY_SLOTS }, (_, i) => it(i, 100 + (i === 9 ? -50 : i)));
eq(pickSlot(full, null), 9, 'all taken: the oldest copy gives way');
eq(pickSlot(null, 99), 0, 'junk in: a valid slot out');

// ---- what Mail offers when it opens ----
const offers = recoveryOffers([it(2, 50), it(0, 90, { subject: 'Newest' }), it(5, 70), { slot: 6, data: { v: 2 } }, { slot: 99, data: e }, null,
  { slot: 7, data: recoveryEntry({ format: 'rich', doc: { t: '' }, to: [] }, { at: 99 }) }, { slot: 8, data: e }], [5]);
eq(offers.map((o) => o.slot), [8, 0, 2], 'newest first; an open window\'s own copy, an empty one, another version and a bad slot are left out');
eq([offers[0].subject, offers[0].to, offers[0].lost, offers[1].lost], ['Re: Rates', ['ana@x.org'], true, false], 'what the offer shows');
eq(draftOfEntry(e, 8), { src, recoverSlot: 8, draftUid: 12, draftFolder: 'Drafts' }, 'opened again with its state, its slot and the server draft it replaces');
eq(draftOfEntry(recoveryEntry(src, { at: 1 }), 3), { src, recoverSlot: 3 }, 'never saved on the server');

// (QA ws226, 5.4) why a save failed, as a sentence of the locale files and never lord-maild's code word ("(connect)")
const err = (code, message) => Object.assign(new Error(message || code), { code });
eq(saveReason(err('connect')), { key: 'mail.setup.result.offline' }, 'connect: the server could not be reached');
for (const c of ['dns', 'offline', 'timeout', 'tls', 'greeting', 'denied', 'crash', 'unavailable', 'no-starttls']) eq(saveReason(err(c)), { key: 'mail.setup.result.offline' }, `${c}: not reached`);
for (const c of ['auth', 'no-password', 'need-pass', 'signin', 'oauth']) eq(saveReason(err(c)), { key: 'mail.setup.result.auth' }, `${c}: the password`);
eq(saveReason(err('cert')), { key: 'mail.setup.result.cert' }, 'the certificate');
eq(saveReason(err('hands.refused')), { key: 'mail.crypto.err.hands' }, 'an agent\'s input');
eq(saveReason(err('server', 'Mailbox is over quota')), { text: 'Mailbox is over quota' }, 'what the server itself said, as it said it');
eq(saveReason(err('append', '[OVERQUOTA] Quota exceeded')), { text: '[OVERQUOTA] Quota exceeded' }, 'an APPEND the server refused: its words');
eq(saveReason(err('append', 'append')), { key: 'mail.crypto.err.other', params: { code: 'append' } }, 'no words from the server: the code inside a sentence');
eq(saveReason(err('busy')), { key: 'mail.crypto.err.other', params: { code: 'busy' } }, 'another code: inside a sentence');
eq(saveReason(null), null, 'no error, no reason');
eq(saveReason(err('server', 'x'.repeat(500))).text.length, 200, 'a long answer of the server is cut');
eq(saveReason(err('server', 'line one\r\nline two')), { text: 'line one line two' }, 'one line');

console.log(`mail-draft-model-test: ${n} checks passed`);
