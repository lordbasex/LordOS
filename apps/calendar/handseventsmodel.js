// handseventsmodel.js — what Calendar tells Hands' events bus, its pure part (server/tests/app_hands_events_test.mjs;
// docs/HANDS.md "App events"). An agent reads these instead of taking a screenshot to learn that the grid changed or a
// save ended.
//
// Nothing here carries content: a view is one of three words, the grid is a count, an event or a calendar saved or
// deleted is only that. Never a title, a date, a place, a guest or a calendar's name. lord-server checks every event
// again against Calendar's closed vocabulary (server/src/hands/handsapp.c CALENDAR).
//
//   viewEvent(view)            the grid shows another view
//   loadedEvent(view, events)  the grid's events were read
//   sheetEvent(sheet, told)    the editor's sheet → an event, or null when nothing changed (told: what was last said)
//   requestEvents(r)           a finished request of lord-maild ({ op, args, ok, by }, sdk/mail.js setMailTap) → [events]

const VIEWS = new Set(['day', 'week', 'month']);
const BY = new Set(['person', 'rule', 'alma']);
const who = (by) => ({ by: BY.has(by) ? by : 'person' });        // every change in Calendar starts at one of its controls

export const viewEvent = (view) => (VIEWS.has(view) ? { kind: 'view-changed', detail: { view } } : null);
export const loadedEvent = (view, events) => (VIEWS.has(view) && Array.isArray(events)
  ? { kind: 'events-loaded', detail: { count: Math.min(99999, events.length), view } } : null);

// the sheet as a closed word: '' none, 'new' / 'edit' an event, 'calendar' a calendar's name and color
export const sheetMode = (sheet) => (!sheet ? '' : sheet.ev ? (sheet.isNew ? 'new' : 'edit') : sheet.newCal || sheet.cal ? 'calendar' : '');
export function sheetEvent(sheet, told) {
  const mode = sheetMode(sheet);
  if (mode === (told || '')) return null;
  return mode ? { kind: 'editor-opened', detail: { mode } } : { kind: 'editor-closed' };
}

const CAL_OPS = { 'cal-create': 'create', 'cal-update': 'update', 'cal-delete': 'delete' };
export function requestEvents(r) {
  if (!r || typeof r.op !== 'string') return [];
  const by = who(r.by);
  if (r.op === 'ev-save') return [r.ok ? { kind: 'event-saved', detail: { op: r.args?.event?.uid ? 'update' : 'create', ...by } } : { kind: 'change-failed', detail: { op: 'save', ...by } }];
  if (r.op === 'ev-delete') return [r.ok ? { kind: 'event-deleted', detail: by } : { kind: 'change-failed', detail: { op: 'delete', ...by } }];
  if (CAL_OPS[r.op]) return [r.ok ? { kind: 'calendar-changed', detail: { op: CAL_OPS[r.op], ...by } } : { kind: 'change-failed', detail: { op: 'calendar', ...by } }];
  return [];
}
