// handseventsmodel.js — what the Text Editor tells Hands' events bus, its pure part
// (server/tests/app_hands_events_test.mjs; docs/HANDS.md "App events"). An agent reads "the file was saved" here instead
// of taking a screenshot to see whether the tab's dot went away.
//
// Nothing here carries content: never a file's name, its folder, its language or its text; a tab is only how many
// there are. lord-server checks every event again against the Editor's closed vocabulary (server/src/hands/handsapp.c
// EDITOR). Every one starts at one of the Editor's own commands, so it says `person` (lord-server records `hands` when
// an agent's input was the last input).
const cap = (n, max) => Math.min(max, Math.max(0, Number.isFinite(n) ? Math.floor(n) : 0));
const by = { by: 'person' };

export const openedEvent = (ok, tabs) => (ok ? { kind: 'file-opened', detail: { tabs: cap(tabs, 999), ...by } } : { kind: 'open-failed', detail: by });
export const savedEvent = (ok) => ({ kind: ok ? 'file-saved' : 'save-failed', detail: by });
export const closedEvent = (tabs) => ({ kind: 'tab-closed', detail: { tabs: cap(tabs, 999), ...by } });
