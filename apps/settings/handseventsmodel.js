// handseventsmodel.js — what Settings tells Hands' events bus, its pure part (server/tests/app_hands_events_test.mjs;
// docs/HANDS.md "App events").
//
// Only the page shown, and only a page an agent may read: the person-only pages (sdk/handsdeny.js PERSON_ONLY_SETTINGS:
// network, sharing, cloud, privacy, users, webapps, flatpak, updates, session) are not told, not even that they opened.
// A search is how many pages it left, never its text. lord-server checks every event again against Settings' closed
// vocabulary (server/src/hands/handsapp.c SETTINGS), which has no word for those pages either.
//
//   pageEvent(section, denied)   the page shown → an event, or null (person-only, or a page outside the list)
//   searchEvent(query, count)    the sidebar's search → an event, or null when the field is empty
export const TOLD_PAGES = Object.freeze(['general', 'appearance', 'wallpaper', 'dock', 'displays', 'bluetooth', 'sound', 'notifications', 'printers',
  'clipboard', 'language', 'datetime', 'keyboard', 'trackpad', 'defaultapps', 'ai', 'battery', 'power', 'cooling', 'firmware', 'gpus']);

export const pageEvent = (section, denied) => (!denied && TOLD_PAGES.includes(section) ? { kind: 'page-changed', detail: { page: section } } : null);
export const searchEvent = (query, count) => (String(query || '').trim()
  ? { kind: 'search-finished', detail: { count: Math.min(99, Math.max(0, Number.isFinite(count) ? Math.floor(count) : 0)) } } : null);
