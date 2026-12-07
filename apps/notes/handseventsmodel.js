// handseventsmodel.js — what Notes tells Hands' events bus, its pure part (server/tests/app_hands_events_test.mjs;
// docs/HANDS.md "App events"). An agent reads these instead of taking a screenshot to learn that a note was made, shown
// or written to the disk.
//
// Nothing here carries content: never a title, a text, a file's name, a folder or a note's id. lord-server checks every
// event again against Notes' closed vocabulary (server/src/hands/handsapp.c NOTES).
//
//   storeEvent(what)          what store.js tells its observer (setNotesTap): { op: 'created' | 'deleted' | 'saved' |
//                             'save-failed', ok } → an event or null. A save runs by itself: nobody is said to cause it
//   listEvent(list)           how many notes there are
//   openedEvent(slug, mode)   the window shows a note
//   importEvent(paths, made)  an import ended: how many files became notes and how many did not

const cap = (n, max) => Math.min(max, Math.max(0, Number.isFinite(n) ? Math.floor(n) : 0));

export function storeEvent(what) {
  switch (what && what.op) {
    case 'created': return { kind: 'note-created', detail: { by: 'person' } };
    case 'deleted': return { kind: 'note-deleted', detail: { result: what.ok ? 'ok' : 'failed', by: 'person' } };
    case 'saved': return { kind: 'note-saved' };
    case 'save-failed': return { kind: 'save-failed' };
    default: return null;
  }
}
export const listEvent = (list) => (Array.isArray(list) ? { kind: 'list-loaded', detail: { count: cap(list.length, 99999) } } : null);
export const openedEvent = (slug, mode) => (slug ? { kind: 'note-opened', detail: { mode: mode === 'edit' ? 'edit' : 'read' } } : null);
export function importEvent(paths, made) {
  const n = Array.isArray(paths) ? paths.length : 0;
  if (!n) return null;
  const ok = cap(made, n);
  return { kind: 'import-finished', detail: { count: cap(ok, 999), failed: cap(n - ok, 999), by: 'person' } };
}
