// androidsharemodel.js — the plain rules of sharing files with Android apps (LordBridge's docs/proto/android-share-dnd.md,
// S1 and S6, approved by the maintainer on 2026-12-07). No `lord`, no React: node tests in
// server/tests/android_share_model_test.mjs. lord-server checks everything again (droid/droidshare.h): these rules only
// decide what Files offers and what the person is told.
//
//   shareable(list)                   Files' selection may be offered to an Android app: 1..20 plain files
//   androidApps(apps)                 the installed Android apps among the launcher's entries: [{ pkg, name, entry }]
//   targetRows(packages, apps, cmp)   Android's answer (packages whose SEND handlers take the files) joined with them,
//                                     sorted by name; a package that isn't installed is left out
//   whyKey(why)                       the message key of lord-server's refusal word
//   shareNotice(answer, appName, paused)   (paused: Android is frozen, so "off" reads "paused") what to tell after a share or a drop: null (the app's share screen opened), or
//                                     { key, vars }

export const MAX_FILES = 20;              // as lord-server's DSH_MAX_FILES
const PKG_RE = /^[A-Za-z][A-Za-z0-9_]*(\.[A-Za-z][A-Za-z0-9_]*)+$/;
export const packageOk = (s) => typeof s === 'string' && s.length <= 200 && PKG_RE.test(s);
const PREFIX = 'waydroid.';

// a Files entry that is a plain file of this computer's (not a folder, an app, a place, a file in the Trash or an archive)
const plainFile = (e) => !!e && typeof e.path === 'string' && e.path.startsWith('/') && !e.dir && !e.app && !e.arc &&
  !e.trash && !e.netWay && !e.netPlace && !e.netHost;
export function shareable(list) {
  const l = Array.isArray(list) ? list : [];
  return l.length >= 1 && l.length <= MAX_FILES && l.every(plainFile);
}

// a launcher entry's package: the one apps.js marks (`android.pkg`) or the desktop id "waydroid.<package>"
export function packageOfEntry(a) {
  if (!a) return null;
  if (a.android && packageOk(a.android.pkg)) return a.android.pkg;
  const id = String(a.desktopId || '');
  return id.startsWith(PREFIX) && packageOk(id.slice(PREFIX.length)) ? id.slice(PREFIX.length) : null;
}
export function androidApps(apps) {
  const out = [], seen = new Set();
  for (const a of Array.isArray(apps) ? apps : []) {
    const pkg = packageOfEntry(a);
    if (!pkg || seen.has(pkg)) continue;
    seen.add(pkg);
    out.push({ pkg, name: String(a.name || pkg), entry: a });
  }
  return out;
}

export function targetRows(packages, apps, cmp = (a, b) => (a < b ? -1 : a > b ? 1 : 0)) {
  const byPkg = new Map(androidApps(apps).map((r) => [r.pkg, r]));
  const rows = [], seen = new Set();
  for (const p of Array.isArray(packages) ? packages : []) {
    const r = packageOk(p) && !seen.has(p) ? byPkg.get(p) : null;
    if (!r) continue;
    seen.add(p);
    rows.push(r);
  }
  return rows.sort((a, b) => cmp(a.name, b.name) || (a.pkg < b.pkg ? -1 : a.pkg > b.pkg ? 1 : 0));
}

// (QA Round 9 SH-1) firstboot: Android's first start runs without ~/Android (the next start shares it); unshared: it runs
// without it for another reason (Settings → Android says which)
export const WHY = ['agent', 'source', 'none', 'count', 'folder', 'place', 'size', 'space', 'changed', 'app', 'off', 'cant', 'busy', 'failed',
  'firstboot', 'unshared'];
// paused: Android is frozen, not stopped (lord-server's word for both is "off"): the message says which
export const whyKey = (why, paused) => `files.androidShare.why.${why === 'off' && paused ? 'paused' : WHY.includes(why) ? why : 'failed'}`;

// answer: lord-server's ({ ok, why, pkg } from the worker, or { why, pkg } at once)
export function shareNotice(answer, appName, paused) {
  if (!answer || answer.ok === true) return null;
  if (answer.req && !answer.why) return null;            // still copying: the worker answers later
  return { key: whyKey(answer.why, paused), vars: { app: String(appName || answer.pkg || '') } };
}

// (QA Round 8 Z-2) the app the person shared with, whose window then comes to the front: Android opens its share screen
// inside a task that may already have Android's focus (the app open under Files), and then its composer asks for no
// raise. Only for a share that went through (ok); null otherwise.
export const shareRaises = (answer) => (answer && answer.ok === true && typeof answer.pkg === 'string' && answer.pkg ? answer.pkg : null);

// ---- from Android: files an Android app shared with "LordOS" land in ~/Android/Received (lord-droid writes them as the
// person, never overwriting); the shell tells the person once per batch, with "Show in Files" ----
export const RECEIVED_DIR = 'Android/Received';
const plainName = (n) => typeof n === 'string' && n !== '' && n[0] !== '.' && !n.includes('/');

// The names seen in a listing (files only; hidden names are lord-droid's half-written temporaries)
export function receivedNames(entries) {
  const out = new Set();
  for (const e of Array.isArray(entries) ? entries : []) if (e && !e.dir && plainName(e.name)) out.add(e.name);
  return out;
}

// What counts as already there when the folder is first watched: its files when the shell has just started (never
// announced), none when the folder appeared later (the first share ever creates it: its files are the new ones; QA round 2
// of 2026-12-13: the first file Android shared was taken as old and nothing was told)
export function receivedBaseline(entries, appearedLater) {
  return appearedLater ? new Set() : receivedNames(entries);
}

// The names in now that weren't in before, in now's order (at most max)
export function receivedNew(before, now, max = 50) {
  const out = [];
  for (const n of now) { if (!before.has(n)) out.push(n); if (out.length >= max) break; }
  return out;
}

// The notice for a batch: one file by its name, more by their count; null for none
export function receivedNotice(names) {
  if (!Array.isArray(names) || !names.length) return null;
  return names.length === 1
    ? { key: 'files.androidShare.received.one', vars: { name: names[0] }, select: names[0] }
    : { key: 'files.androidShare.received.many', vars: { count: names.length }, select: names[names.length - 1] };
}
