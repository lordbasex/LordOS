// mailfocusmodel.js — Mail's focus mode (Mail roadmap stage 6, docs/MAIL.md "Focus mode"), the pure part
// (server/tests/mail_focus_mode_test.mjs): while it is on, only Focused mail notifies (Other stays in the list, silent).
// It lives in Mail's accounts file (display data, no secret): cfg.focusMode for every account and cfg.focusProfiles[id]
// for a profile (sdk/mailprofilesmodel.js), which wins while that profile is active. Each one:
//
//   { on: true, schedule: null }                                         always
//   { on: true, schedule: { days: [1,2,3,4,5], from: '09:00', to: '18:00' } }   only then (to < from: past midnight)
//
// lord-maild marks each new message's notice Focused or not (imap.c: the fixed rules against the people the person
// knows; what the person taught Lumo stays in Mail's own list).
//
//   focusModeOf(cfg)               the one in force (the active profile's, else Mail's), cleaned, or null
//   focusActive(fm, now)           is it on right now?
//   noticeOf(ev, cfg, now)         { count, msgs } of a "new" event that should notify (count 0: none)
//   setFocusMode(cfg, fm, profile) the accounts file with it set ('' or no profile: Mail's own)

const hhmm = (s) => (typeof s === 'string' && /^([01]\d|2[0-3]):[0-5]\d$/.test(s) ? s : null);
const mins = (s) => Number(s.slice(0, 2)) * 60 + Number(s.slice(3));

export function cleanFocusMode(fm) {
  if (!fm || typeof fm !== 'object') return null;
  const out = { on: fm.on === true, schedule: null };
  const sc = fm.schedule;
  if (sc && typeof sc === 'object') {
    const days = [...new Set((Array.isArray(sc.days) ? sc.days : []).filter((d) => Number.isInteger(d) && d >= 0 && d <= 6))].sort();
    const from = hhmm(sc.from), to = hhmm(sc.to);
    if (days.length && from && to && from !== to) out.schedule = { days, from, to };
  }
  return out;
}

export function focusModeOf(cfg) {
  const p = cfg?.profile;
  const own = p && cfg?.focusProfiles && typeof cfg.focusProfiles === 'object' ? cleanFocusMode(cfg.focusProfiles[p]) : null;
  return own || cleanFocusMode(cfg?.focusMode);
}

export function focusActive(fm, now = Date.now()) {
  if (!fm?.on) return false;
  if (!fm.schedule) return true;
  const d = new Date(now);
  const m = d.getHours() * 60 + d.getMinutes();
  const a = mins(fm.schedule.from), b = mins(fm.schedule.to);
  if (a < b) return fm.schedule.days.includes(d.getDay()) && m >= a && m < b;
  // past midnight: from on its day to the morning after
  if (m >= a) return fm.schedule.days.includes(d.getDay());
  return m < b && fm.schedule.days.includes((d.getDay() + 6) % 7);
}

export function noticeOf(ev, cfg, now = Date.now()) {
  const msgs = Array.isArray(ev?.msgs) ? ev.msgs : [];
  const count = Number(ev?.count) || 0;
  if (!focusActive(focusModeOf(cfg), now)) return { count, msgs };
  const kept = msgs.filter((m) => m && m.focused === true);
  const n = Number.isFinite(ev?.focusedCount) ? Math.min(ev.focusedCount, count) : kept.length;
  return { count: n, msgs: kept };
}

export function setFocusMode(cfg, fm, profile) {
  const v = cleanFocusMode(fm);
  if (!profile) return { ...cfg, focusMode: v };
  const map = { ...(cfg?.focusProfiles && typeof cfg.focusProfiles === 'object' ? cfg.focusProfiles : {}) };
  if (v) map[profile] = v; else delete map[profile];
  return { ...cfg, focusProfiles: map };
}
