// pimlockmodel.js — Calendar and Reminders while the session keyring is locked (QA RC2-03, 2026-12-21). lord-maild keeps
// the local calendars and reminders encrypted with a key from the session keyring (docs/MAIL.md, AGENTS.md "mail cache");
// after an automatic login whose keyring prompt was cancelled it can neither read them nor write anything (its
// fs_write refuses plain text), so the apps looked empty and a save said only "try again". lord-maild's "status" answers
// cache: 'locked' | 'encrypted' | 'plain' (server/src/mail/cachecrypt.c cc_state); these say what the apps show.
// Pure logic (node tests: server/tests/pim_locked_test.mjs); sdk/calendar.js usePimLocked reads the state.
//
//   cacheLocked(status)                 lord-maild's status says the cache is waiting for the keyring
//   lockedShown(since, now, graceMs)    the locked note is drawn: locked since `since` (ms, 0 = not locked) for graceMs
//   saveErrorKey(ns, locked)            the text of a refused save: '<ns>.lockedSave' while locked, '<ns>.saveFailed'

// A login with the password, or a prompt answered right away, opens the keyring a few seconds after the desktop starts
// and lord-maild gets its key on its next try (mailc.c cache_key_loop, every 2 s at first): the note waits this long,
// so an app opened at login doesn't flash it.
export const LOCKED_GRACE_MS = 6000;

export const cacheLocked = (status) => !!status && typeof status === 'object' && status.cache === 'locked';

export function lockedShown(since, now, graceMs = LOCKED_GRACE_MS) {
  if (!(since > 0)) return false;
  return now - since >= Math.max(0, Number(graceMs) || 0);
}

export const saveErrorKey = (ns, locked) => `${ns}.${locked ? 'lockedSave' : 'saveFailed'}`;
