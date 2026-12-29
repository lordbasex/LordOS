// notifyallmodel.js — Settings → Notifications → All apps at once (GitHub #690), its pure part (server/tests/notify_all_test.mjs;
// docs/SETTINGS.md "Notifications"): what all the apps have now, how many a choice would change, the changes, and the way back.
//
// One setting at a time (allow, style or sound). An app that already has the value isn't touched, and the app's other
// settings never are. Undo puts each app's own entry back, "no entry" included, unless the app was changed again since.
//
// An app here: { id, prefs, raw, perm, web }
//   prefs  appNotifyPrefs(id): allow, style and sound as they apply now
//   raw    its entry in settings.notifications.apps, or {} (what is stored, without the defaults)
//   perm   for a package (.lpk): its "notifications" permission, 'ask' | 'allow' | 'deny' (that is its "allow")
//   web    for a web app: its registry notifySound, 'auto' | 'app' | 'system' | 'none' (whose sound; WEBAPPS.md)
import { toneChoice, prefOfChoice } from '../../sdk/notifytones.js';

export const SETTINGS = Object.freeze(['allow', 'style', 'sound']);

// What an app has for a setting: 'on' | 'off'; the style; the Sound menu's choice, or 'own' for a web app told to use
// the sound its page makes (LordOS's choice isn't heard there).
export function valueOf(app, key) {
  if (key === 'allow') return app.prefs.allow ? 'on' : 'off';
  if (key === 'style') return app.prefs.style;
  if (app.web === 'none') return 'none';
  return app.web === 'app' ? 'own' : toneChoice(app.prefs.sound);
}

// The value every app has, or 'mixed'. A web app with its own sound doesn't count: its row says so.
export function common(apps, key) {
  const seen = new Set(apps.map((a) => valueOf(a, key)));
  seen.delete('own');
  return seen.size === 1 ? [...seen][0] : 'mixed';
}

// What choosing `value` would change: { key, value, ids, total, own }. own: web apps that keep the sound they make
// themselves; None silences those too.
export function plan(apps, key, value) {
  const keeps = (a) => key === 'sound' && value !== 'none' && valueOf(a, key) === 'own';
  return { key, value, total: apps.length, own: apps.filter(keeps).length,
    ids: apps.filter((a) => !keeps(a) && valueOf(a, key) !== value).map((a) => a.id) };
}

// Whether a value keeps an app from showing anything: Deny, or the style None (which keeps it in the centre, unseen).
export const hides = (key, value) => (key === 'allow' && value === 'off') || (key === 'style' && value === 'none');

// The apps LordOS warns with: an address blocked after failed passwords, the firewall, a low battery (settings), updates (store), a
// backup that failed (backup), a safe left open or a file not saved (files), LordOS's own code changed (about).
export const WARNERS = Object.freeze(['settings', 'store', 'backup', 'files', 'about']);
export const warns = (id) => WARNERS.includes(id);
// Said before it is applied: some of those warnings won't be seen, and what still sounds (sdk/alarms.js).
export const warningsHidden = (p) => hides(p.key, p.value) && p.ids.some(warns);
export const alarmsStay = (p) => hides(p.key, p.value) && p.ids.includes('clock');

// The person's to press, never an AI agent's (docs/HANDS.md): what hides warnings, and a package's "allow", which is its
// permission. `value` is what is chosen, or what Undo takes back.
export const finalFor = (apps, key, value) => hides(key, value) || (key === 'allow' && apps.some((a) => a.perm));

// The writes of a plan, one per app: { id, key, from, to } for the stored settings (from/to undefined: no entry),
// { id, perm: { from, to } } for a package's permission, { id, web: { from, to } } for a web app's sound.
export function changesOf(apps, p) {
  const chosen = new Set(p.ids);
  return apps.filter((a) => chosen.has(a.id)).map((a) => {
    const from = Object.hasOwn(a.raw, p.key) ? a.raw[p.key] : undefined;
    if (p.key === 'style') return { id: a.id, key: 'style', from, to: p.value };
    if (p.key === 'allow') {
      const to = p.value === 'on';
      return { id: a.id, key: 'allow', from, to, ...(a.perm ? { perm: { from: a.perm, to: to ? 'allow' : 'deny' } } : null) };
    }
    // a web app is silenced where its row says it, not with LordOS's own sound: its page may play one
    if (a.web && p.value === 'none') return { id: a.id, web: { from: a.web, to: 'none' } };
    return { id: a.id, key: 'sound', from, to: prefOfChoice(p.value), ...(a.web === 'none' ? { web: { from: 'none', to: 'auto' } } : null) };
  });
}

// The way back from `done` (the changes that were made): each one turned round, only where the app still has what it
// was given.
export function undoOf(apps, done) {
  const by = new Map(apps.map((a) => [a.id, a]));
  const turn = (c) => ({ from: c.to, to: c.from });
  return done.map((c) => {
    const a = by.get(c.id);
    if (!a) return null;
    if (c.key && a.raw[c.key] !== c.to) return null;
    if (c.perm && a.perm !== c.perm.to) return null;
    if (c.web && a.web !== c.web.to) return null;
    return { id: c.id, ...(c.key ? { key: c.key, ...turn(c) } : null), ...(c.perm ? { perm: turn(c.perm) } : null), ...(c.web ? { web: turn(c.web) } : null) };
  }).filter(Boolean);
}

// settings.notifications.apps with the changes made; an app left without settings leaves no empty entry.
export function patchApps(all, changes) {
  const out = { ...all };
  for (const c of changes) {
    if (!c.key) continue;
    const e = { ...(out[c.id] || {}) };
    if (c.to === undefined) delete e[c.key]; else e[c.key] = c.to;
    if (Object.keys(e).length) out[c.id] = e; else delete out[c.id];
  }
  return out;
}

// Makes the changes: a permission or a web app's sound first (they may be refused: setPerm returns false or throws), then
// all the settings in one write. Returns the ones that were made.
export function apply(changes, { setPerm, setWeb, setApps }) {
  const done = changes.filter((c) => {
    try {
      if (c.perm && setPerm(c.id, c.perm.to) === false) return false;
      if (c.web) setWeb(c.id, c.web.to);
      return true;
    } catch (e) { return false; }
  });
  if (done.some((c) => c.key)) setApps((all) => patchApps(all, done));
  return done;
}
