// handseventmodel.js — an app's event for Hands' events bus, its pure part (server/tests/hands_event_model_test.mjs;
// docs/HANDS.md "App events"). An event says what happened, never what it was about: a kind of the app's closed
// vocabulary and a detail of small numbers and closed words. lord-server holds the vocabulary and checks every event
// against it (server/src/hands/handsapp.c); this only shapes what is sent, so a mistake here is refused there.
//
//   eventWord(v)            v when it is a word of the bus's alphabet ([a-z0-9._:-], 1 to 31 bytes), '' otherwise
//   eventDetail(obj)        { count: 3, to: 'trash' } → 'count=3,to=trash'; a number is floored and kept in 0..999999, a
//                           value that is neither a number nor a word drops its key; at most four keys
//   isNews(memo, key)       true (and remembered in memo.key) when key is not what memo was last told: an event says
//                           something happened, so a list read again that holds the same as before is not one. The
//                           caller keeps `memo` ({}); it calls forget(memo) when the event was not recorded
//   backoff(state, res, now)  the sender's pause after lord-server said Hands isn't recording: → the time until which
//                           nothing is sent (so an app costs the session nothing while Hands is off)

const WORD = /^[a-z0-9._:-]{1,31}$/;
export const EVENT_KEYS_MAX = 4;
export const EVENT_OFF_MS = 2000;

export const eventWord = (v) => (typeof v === 'string' && WORD.test(v) ? v : '');

export function eventDetail(obj) {
  if (!obj || typeof obj !== 'object') return '';
  const out = [];
  for (const k of Object.keys(obj)) {
    if (out.length >= EVENT_KEYS_MAX) break;
    if (!eventWord(k)) continue;
    const v = obj[k];
    if (typeof v === 'number' && Number.isFinite(v)) out.push(`${k}=${Math.min(999999, Math.max(0, Math.floor(v)))}`);
    else if (eventWord(v)) out.push(`${k}=${v}`);
  }
  return out.join(',');
}

export function isNews(memo, key) {
  if (!memo || memo.key === key) return false;
  memo.key = key;
  return true;
}
export const forget = (memo) => { if (memo) delete memo.key; };

// res: the native's answer (0 recorded, 1 Hands isn't recording, -1 refused, -2 too many)
export const backoff = (until, res, now) => (res === 1 ? now + EVENT_OFF_MS : until);
