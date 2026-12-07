// handseventsmodel.js — what Contacts tells Hands' events bus, its pure part (server/tests/app_hands_events_test.mjs;
// docs/HANDS.md "App events"). An agent reads these instead of taking a screenshot to learn that the list changed or a
// card was saved.
//
// Nothing here carries content: the list is its source as a closed word and a count, a card or a group saved or deleted
// is only that. Never a name, an address, a number, a search's text, or a book's or a group's name. lord-server checks
// every event again against Contacts' closed vocabulary (server/src/hands/handsapp.c CONTACTS).
//
//   listEvent(src, query, list)   the list on the screen: 'all' | 'book:<id>' | 'group:<key>' and the search's text → an event
//   draftEvent(draft, told)       the card's edit mode → an event, or null when nothing changed
//   requestEvents(r)              a finished request of lord-maild ({ op, args, ok, data, by }) → [events]

const BY = new Set(['person', 'rule', 'alma']);
const who = (by) => ({ by: BY.has(by) ? by : 'person' });        // every change in Contacts starts at one of its controls
const cap = (n, max) => Math.min(max, Math.max(0, Number.isFinite(n) ? Math.floor(n) : 0));

export const listView = (src, query) => (String(query || '').trim() ? 'search' : String(src || '').startsWith('book:') ? 'book' : String(src || '').startsWith('group:') ? 'group' : 'all');
export const listEvent = (src, query, list) => (Array.isArray(list) ? { kind: 'list-loaded', detail: { count: cap(list.length, 99999), view: listView(src, query) } } : null);

export const draftMode = (draft) => (!draft ? '' : draft._new ? 'new' : 'edit');
export function draftEvent(draft, told) {
  const mode = draftMode(draft);
  if (mode === (told || '')) return null;
  return mode ? { kind: 'editor-opened', detail: { mode } } : { kind: 'editor-closed' };
}

export function requestEvents(r) {
  if (!r || typeof r.op !== 'string') return [];
  const by = who(r.by);
  if (r.op === 'contact-save') {
    const c = r.args?.contact || {};
    return [r.ok ? { kind: 'contact-saved', detail: { op: c.uid ? 'update' : 'create', kind: c.kind === 'group' ? 'group' : 'contact', ...by } } : { kind: 'change-failed', detail: { op: 'save', ...by } }];
  }
  if (r.op === 'contact-delete') return [r.ok ? { kind: 'contact-deleted', detail: by } : { kind: 'change-failed', detail: { op: 'delete', ...by } }];
  if (r.op === 'contact-import') return [r.ok ? { kind: 'import-finished', detail: { count: cap(Number(r.data?.added), 99999), ...by } } : { kind: 'change-failed', detail: { op: 'import', ...by } }];
  return [];
}
