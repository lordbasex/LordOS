// schedulemodel.js — schedule send, undo send and follow-ups, the pure part (Mail roadmap stage 2;
// server/tests/mail_schedule_model_test.mjs; docs/MAIL.md "Schedule send"). Times the person picks are wall times
// ({ y, mo (1–12), d, h, mi }) in a time zone; lord-maild turns them into UTC (its `tz` request), since an isolated app
// has no time-zone database. The preset times are this computer's own.

export const UNDO_CHOICES = [0, 5, 10, 20, 30];          // seconds; 0 = off
export const FOLLOW_DAYS = [1, 2, 3, 5, 7, 14];
export const MIN_AHEAD_MS = 60 * 1000;                    // a scheduled message is at least a minute away
export const MAX_AHEAD_MS = 5 * 365 * 86400000;

export const wallOf = (date) => ({ y: date.getFullYear(), mo: date.getMonth() + 1, d: date.getDate(), h: date.getHours(), mi: date.getMinutes() });
export const localMs = (w) => new Date(w.y, w.mo - 1, w.d, w.h, w.mi, 0, 0).getTime();
const addDays = (date, n) => { const x = new Date(date); x.setDate(x.getDate() + n); return x; };
const at = (date, h, mi = 0) => { const x = new Date(date); x.setHours(h, mi, 0, 0); return x; };

// the presets of the schedule sheet, as wall times: tomorrow morning (8:00), tomorrow afternoon (13:00), next Monday
// morning (8:00; the week's first day when it is set to another, firstDay 0 Sunday … 6 Saturday)
export function schedulePresets(now, firstDay = 1) {
  const d = new Date(now);
  const ahead = ((firstDay - d.getDay() + 7) % 7) || 7;
  return [
    { id: 'tomorrowMorning', wall: wallOf(at(addDays(d, 1), 8)) },
    { id: 'tomorrowAfternoon', wall: wallOf(at(addDays(d, 1), 13)) },
    { id: 'nextWeek', wall: wallOf(at(addDays(d, ahead), 8)) },
  ];
}

export function validWall(w) {
  if (!w || ![w.y, w.mo, w.d, w.h, w.mi].every(Number.isInteger)) return false;
  if (w.mo < 1 || w.mo > 12 || w.d < 1 || w.h < 0 || w.h > 23 || w.mi < 0 || w.mi > 59 || w.y < 2000 || w.y > 2200) return false;
  return new Date(w.y, w.mo - 1, w.d).getDate() === w.d;
}
// 'past' | 'far' | null (fine): the UTC time of a scheduled message
export function scheduleProblem(ms, now) {
  if (!Number.isFinite(ms)) return 'past';
  if (ms < now + MIN_AHEAD_MS) return 'past';
  if (ms > now + MAX_AHEAD_MS) return 'far';
  return null;
}

// "HH:MM" typed → { h, mi } | null
export function parseTime(s) {
  const m = /^\s*(\d{1,2})[:.h]?(\d{2})?\s*$/i.exec(String(s || ''));
  if (!m) return null;
  const h = Number(m[1]), mi = Number(m[2] || 0);
  return h <= 23 && mi <= 59 ? { h, mi } : null;
}
export const pad2 = (n) => String(n).padStart(2, '0');

export const undoDelay = (s) => (UNDO_CHOICES.includes(s) ? s : 10);

// a follow-up's due time: N days after sending, at the same time of day
export const followDue = (now, days) => now + Math.max(1, Math.min(365, Math.round(days))) * 86400000;

// the time zones offered: the computer's first, then the rest in order; a name typed into the filter narrows them
export function zoneChoices(zones, local, query = '') {
  const q = String(query || '').toLowerCase().replace(/\s+/g, '_');
  const all = [...new Set([local, ...(zones || []).slice().sort()].filter(Boolean))];
  return q ? all.filter((z) => z.toLowerCase().includes(q)) : all;
}
// "America/Argentina/Buenos_Aires" → "Buenos Aires"; offset seconds → "UTC−3", "UTC+5:30"
export const zoneCity = (z) => String(z || '').split('/').pop().replace(/_/g, ' ');
export function utcOffsetLabel(sec) {
  if (!Number.isFinite(sec)) return 'UTC';
  const sign = sec < 0 ? '−' : '+';
  const a = Math.abs(sec);
  const h = Math.floor(a / 3600), m = Math.floor((a % 3600) / 60);
  return a === 0 ? 'UTC' : `UTC${sign}${h}${m ? `:${pad2(m)}` : ''}`;
}

// the Scheduled folder's rows, from lord-maild's outbox, soonest first; the ones being held for undo are not shown
export function scheduledRows(items, accounts) {
  const byId = new Map((accounts || []).map((a) => [a.id, a]));
  return (Array.isArray(items) ? items : []).filter((x) => x && !x.hold && Number.isFinite(x.sendAt))
    .map((x) => ({ ...x, account: byId.get(x.acct) || null })).sort((a, b) => a.sendAt - b.sendAt);
}
