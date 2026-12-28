// cloudmodel.js — Cloud without a screen (docs/CLOUD.md): what a file's status draws, the space bars and rings, the
// provider sheet's groups and search, which menu items a cloud path gets, the Files sidebar's order, the menu bar
// glyph and panel lines, and which state changes deserve a notification. Settings → Cloud, Files and the menu bar
// item draw from these; node server/tests/cloud_model_test.mjs checks them.

import { compareNames } from './collate.js';

// ---- status per file (section 7.1) ----

export const STATUSES = ['cloud', 'down', 'here', 'kept', 'up', 'error'];
// the glyph's color: the mock's, one per status; 'dim' is the theme's secondary text. Green is only what is kept: a copy
// that is merely here can go at any time, and in green it read as kept (GitHub #598)
export const STATUS_COLOR = { cloud: 'dim', down: '#0a84ff', here: 'dim', kept: '#30d158', up: '#bf5af2', error: '#ff9f0a' };

// One entry of cloud.status() → what to draw: { kind, pct (0..1, only while moving), key (its label) }; null for nothing.
export function statusGlyph(s) {
  if (!s || !STATUSES.includes(s.st)) return null;
  const moving = s.st === 'down' || s.st === 'up';
  const pct = moving && Number.isFinite(s.pct) ? Math.max(0, Math.min(1, s.pct > 1 ? s.pct / 100 : s.pct)) : null;
  return { kind: s.st, pct, key: `cloud.status.${s.st === 'error' ? 'error' : s.st}` };
}

// The statuses Files keeps for the visible rows: the answer for the paths it asked about replaces theirs (a path
// missing from the answer has no status any more); the rest stays as it was.
export function mergeStatus(prev, answer, asked) {
  const next = { ...(prev || {}) };
  for (const p of asked || []) {
    const s = answer && answer[p];
    if (s && STATUSES.includes(s.st)) next[p] = s; else delete next[p];
  }
  return next;
}

// The same statuses (st, pct, error and the hold's downAt of every path): Files keeps the one it has and draws nothing
// again, as the state is pushed twice a second while anything moves (7.3)
export function sameStatus(a, b) {
  if (a === b) return true;
  const ka = Object.keys(a || {}), kb = Object.keys(b || {});
  if (ka.length !== kb.length) return false;
  for (const k of ka) {
    const x = a[k], y = b[k];
    if (!y || x.st !== y.st || x.pct !== y.pct || x.error !== y.error || x.downAt !== y.downAt) return false;
  }
  return true;
}

// Which of the visible paths to ask about: only those under a cloud account, at most `max` (the rows in sight).
export function pathsToAsk(paths, accounts, max = 400) {
  return (paths || []).filter((p) => !!accountOf(p, accounts)).slice(0, max);
}

// ---- accounts ----

// one color per account, in the order they were added (the mocks' blue, purple, orange, green first)
export const ACCOUNT_COLORS = ['#0a84ff', '#bf5af2', '#ff9f0a', '#30d158', '#ff375f', '#5e5ce6', '#64d2ff', '#ffd60a'];
// The person can choose one in the account's page (Settings → Cloud, settings.cloudColors: { <account id>: '#rrggbb' }, one
// of ACCOUNT_COLORS); otherwise the order rule above, so two accounts of one provider still differ (issue #184).
let chosen = {};
export function setChosenColors(map) {
  const out = {};
  if (map && typeof map === 'object' && !Array.isArray(map)) {
    for (const [id, c] of Object.entries(map)) if (typeof id === 'string' && id.length <= 64 && ACCOUNT_COLORS.includes(c)) out[id] = c;
  }
  chosen = out;
}
export const chosenColor = (id) => chosen[id] || null;
export const accountColor = (accounts, id) => {
  if (chosen[id]) return chosen[id];
  const i = Math.max(0, (accounts || []).findIndex((a) => a.id === id));
  return ACCOUNT_COLORS[i % ACCOUNT_COLORS.length];
};

// Accounts are listed by name (#86), with compareNames (collate.js), then by id so equal names keep one order. The
// colors stay those of the order they were added in (accountColor over the unsorted list).
export { compareNames };
export const sortAccounts = (accounts) => [...(accounts || [])].sort((a, b) => compareNames(a && a.name, b && b.name)
  || (String(a && a.id) < String(b && b.id) ? -1 : String(a && a.id) > String(b && b.id) ? 1 : 0));

const inside = (path, root) => !!root && (path === root || String(path).startsWith(`${root}/`));
export const accountOf = (path, accounts) => (accounts || []).find((a) => inside(path, a.mount)) || null;
// the path inside its account ('' for the account's folder itself)
export const relPath = (path, acc) => (acc && inside(path, acc.mount) ? String(path).slice(acc.mount.length).replace(/^\/+/, '') : '');
// "Work › Projects › 2026": the account's name, then the folders (the file itself left out with file: true)
export function whereLine(path, acc, arrow = '›', file = true) {
  if (!acc) return '';
  const parts = relPath(path, acc).split('/').filter(Boolean);
  if (file) parts.pop();
  return [acc.name, ...parts].join(` ${arrow} `);
}

// A rclone mount under ~/Cloud is one of Cloud's accounts: Files lists it under Cloud, not under Locations.
export const isCloudVolume = (v, home) => !!v && v.fs === 'fuse.rclone' && String(v.path).startsWith(`${home}/Cloud/`);

// account states that need the person: the sidebar dims the account and shows "!"
export const NEEDS_YOU = ['signin', 'error'];
export const DIM_STATES = ['signin', 'error', 'offline', 'locked'];

// ---- space (section 8) ----

// about → { used, total (null without a quota), free, pct (0..1 or null), trashed, other }
export function usage(about) {
  if (!about) return null;
  const used = Math.max(0, Number(about.used) || 0);
  const total = about.total > 0 ? Number(about.total) : about.free != null && about.free >= 0 ? used + Number(about.free) : null;
  return {
    used, total,
    free: total != null ? Math.max(0, about.free != null ? Number(about.free) : total - used) : null,
    pct: total ? Math.min(1, used / total) : null,
    trashed: Math.max(0, Number(about.trashed) || 0),
    other: Math.max(0, Number(about.other) || 0),
  };
}
export const isFull = (about) => { const u = usage(about); return !!u && u.total != null && u.free != null && u.free <= 0; };

// The "All accounts" bar: every account's used share of what all of them hold (their totals; the used space of one
// without a quota), in the account's color.
// total is null unless every account with space has a quota (a measured or reported `used` is never a total); the
// bar's scale still counts what the accounts without a quota use, so their segments show.
export function allAccountsBar(accounts) {
  const list = (accounts || []).map((a) => ({ a, u: usage(a.about) })).filter((x) => x.u);
  const used = list.reduce((s, x) => s + x.u.used, 0);
  const all = list.length > 0 && list.every((x) => x.u.total != null);
  const scale = list.reduce((s, x) => s + (x.u.total != null ? x.u.total : x.u.used), 0);
  const segs = list.filter((x) => x.u.used > 0).map((x) => ({ id: x.a.id, name: x.a.name, used: x.u.used,
    pct: scale ? x.u.used / scale : 0, color: accountColor(accounts, x.a.id) }));
  return { used, total: all ? scale : null, scale, segs };
}
// used is 0 without a quota and nobody measured: nothing is known (WebDAV answers {})
export const notMeasured = (about) => !!about && !(about.total > 0) && !about.measuredAt && !(about.used > 0);

// The account page's ring, by what the provider tells: its files, other uses and the trash, then the free part.
// [{ key, bytes, frac, color }] whose fracs add up to the used share; null without a total (no ring, a bar).
export function ringParts(about, color) {
  const u = usage(about);
  if (!u || !u.total) return null;
  const trash = Math.min(u.trashed, u.used), other = Math.min(u.other, u.used - trash);
  const files = Math.max(0, u.used - trash - other);
  return [
    { key: 'files', bytes: files, color },
    { key: 'other', bytes: other, color: '#5e5ce6' },
    { key: 'trash', bytes: trash, color: '#8e8e96' },
  ].filter((p) => p.bytes > 0).map((p) => ({ ...p, frac: p.bytes / u.total }));
}

// What the account's row and the "ready" sheet say about its space: { key, vars } for t().
export function spaceLine(about, fmt) {
  const u = usage(about);
  if (!u) return { key: 'cloud.space.unknown', vars: {} };
  if (notMeasured(about)) return { key: 'cloud.space.notMeasured', vars: {} };
  if (u.total == null) return { key: 'cloud.space.usedOnly', vars: { used: fmt(u.used) } };
  return { key: 'cloud.space.usedOf', vars: { used: fmt(u.used), total: fmt(u.total) } };
}

// ---- on this computer (#184) ----

// What an account's files take on this computer, from lord-server's measure (cf_measure, once a minute): size is every
// cached copy (kept ones included), kept the part of it that is kept, free what Free Up Space can drop (the rest; files
// open or with changes waiting are skipped too, so it is at most this). Turned-off accounts are left out of `here`.
export function hereOf(acc) {
  const size = Math.max(0, Number(acc && acc.cacheBytes) || 0);
  const kept = Math.min(size, Math.max(0, Number(acc && acc.keptBytes) || 0));
  return { size, kept, free: size - kept };
}
// Settings → Cloud's "On this computer": the total and one row per account that has anything here, by name.
export function here(accounts) {
  const rows = sortAccounts(liveAccounts(accounts)).map((a) => ({ id: a.id, name: a.name, ...hereOf(a) })).filter((r) => r.size > 0);
  const total = rows.reduce((t, r) => ({ size: t.size + r.size, kept: t.kept + r.kept, free: t.free + r.free }), { size: 0, kept: 0, free: 0 });
  return { ...total, rows };
}

// "In sync with this computer": the account's whole folder is kept (cloud.keep([mount])), so every folder in it is too.
export const keptAll = (acc) => !!acc && (acc.kept || []).includes(acc.mount);
// Settings → Cloud's "Kept on this computer" rows: { path, bytes }, bytes from lord-server's measure of the VFS cache
// (keptSizes, in kept's order; null until it measured an entry kept since). Never lord.fs.du: on the account's FUSE mount
// it answers size 0 with remote: true, and every row read "0 B" (#206).
export function keptRows(acc) {
  const sizes = Array.isArray(acc && acc.keptSizes) ? acc.keptSizes : [];
  return ((acc && acc.kept) || []).map((path, i) => {
    const b = sizes[i];
    return { path, bytes: typeof b === 'number' && Number.isFinite(b) && b >= 0 ? b : null };
  });
}

// Whether `path` is kept, by the account's own list: itself or through a folder above it. Its status (cloud.status) says
// something else while it, or anything in it, goes up or comes down.
export const isKept = (acc, path) => ((acc && acc.kept) || []).some((k) => inside(path, k));
// The kept folders above `paths` that go on keeping them when they are no longer kept themselves, outermost first; [] when
// nothing does.
export const keptAbove = (acc, paths) => ((acc && acc.kept) || []).filter((k) => !paths.includes(k) && paths.some((p) => inside(p, k)))
  .sort((a, b) => a.length - b.length);
// What stops being kept when `paths` are no longer kept, for the offer to free its space (GitHub #598): { paths, bytes },
// or null when nothing does (a path kept through a folder above it, or not kept) or nothing of it is here. bytes: what the
// copies take, less what stays kept inside; null when lord-server hasn't measured it. sizes: { path: bytes } of files whose
// size is known and whose copy is whole.
export function unkept(acc, paths, sizes = {}) {
  const rows = keptRows(acc);
  const left = rows.filter((r) => !paths.includes(r.path));
  const gone = rows.filter((r) => paths.includes(r.path) && !left.some((k) => inside(r.path, k.path)));
  const top = gone.filter((r) => !gone.some((k) => k !== r && inside(r.path, k.path)));
  if (!top.length) return null;
  const all = [...top.map((r) => r.bytes ?? sizes[r.path] ?? null), ...left.filter((k) => top.some((r) => inside(k.path, r.path))).map((k) => (k.bytes == null ? null : -k.bytes))];
  const bytes = all.some((b) => b == null) ? null : Math.max(0, all.reduce((s, b) => s + b, 0));
  return bytes === 0 ? null : { paths: top.map((r) => r.path), bytes };
}

// ---- on and off ----

// An account turned off (lord-server's `disabled`, state 'off'): not mounted, nothing in Files, the file dialogs, the menu
// bar, its panel or the notifications; only Settings → Cloud lists it, with its switch. Its settings and sign-in are kept,
// so turning it on needs no new sign-in.
export const isOff = (acc) => !!acc && (acc.disabled === true || acc.state === 'off');
export const liveAccounts = (accounts) => (accounts || []).filter((a) => a && !isOff(a));
// Why it is off, in words: { key, vars } or null when the person turned it off. provider: the account's provider name,
// as rclone gives it (data, never in the locale files)
export function offLine(acc) {
  if (!isOff(acc)) return null;
  if (acc.offReason === 'signinAtStart') return { key: 'cloud.off.reasonSignin', vars: { provider: acc.provider || acc.kind || '' } };
  if (acc.offReason === 'parentOff') return { key: 'cloud.off.reasonParent', vars: {} };
  return null;
}
// The answer of cloud.setEnabled(id, false) for a busy account → the sheet's words: { key, vars } (changes waiting to go
// up first, else files open, else transfers), or null when it turned off
export function busyLine(r) {
  if (!r || r.error !== 'busy') return null;
  if (r.files > 0) return { key: 'cloud.off.busyWaiting', vars: { count: r.files } };
  if (r.open > 0) return { key: 'cloud.off.busyOpen', vars: { count: r.open } };
  return { key: 'cloud.off.busyMoving', vars: {} };
}

// ---- the account's state line (Settings rows, the menu bar panel) ----

const pctOf = (x) => (x && x.bytes > 0 ? Math.round(Math.min(1, (x.done || 0) / x.bytes) * 100) : null);
// service: state.service; while it isn't running every account is shown as not connected (its own state is stale)
export function stateLine(acc, service) {
  if (isOff(acc)) return { key: 'cloud.state.off', vars: {}, tone: 'dim' };
  if (service && service.running === false) return { key: 'cloud.state.serviceDown', vars: {}, tone: 'warn' };
  if (acc.offWaiting) return { key: 'cloud.state.offWaiting', vars: {}, tone: 'busy' };
  const up = acc.up || {}, down = acc.down || {};
  switch (acc.state) {
    case 'syncing':
      if (up.files > 0 && up.name) return { key: 'cloud.state.uploading', vars: { name: up.name, pct: pctOf(up) ?? 0 }, tone: 'busy' };
      if (down.files > 0 && down.name) return { key: 'cloud.state.downloading', vars: { name: down.name, pct: pctOf(down) ?? 0 }, tone: 'busy' };
      return { key: 'cloud.state.syncing', vars: { count: (up.files || 0) + (down.files || 0) }, tone: 'busy' };
    // #297: paused by Pause on battery says so; plain "Paused" after a sleep read as a fault
    case 'paused':
      if (acc.pausedBy === 'battery') return { key: up.files > 0 ? 'cloud.state.pausedBatteryWaiting' : 'cloud.state.pausedBattery', vars: { count: up.files || 0 }, tone: 'dim' };
      return { key: up.files > 0 ? 'cloud.state.pausedWaiting' : 'cloud.state.paused', vars: { count: up.files || 0 }, tone: 'dim' };
    case 'signin': return { key: 'cloud.state.signin', vars: {}, tone: 'warn' };
    case 'offline': return { key: up.files > 0 ? 'cloud.state.offlineWaiting' : 'cloud.state.offline', vars: { count: up.files || 0 }, tone: 'warn' };
    case 'error': return { key: 'cloud.state.error', vars: {}, tone: 'warn' };
    case 'locked': return { key: 'cloud.state.locked', vars: {}, tone: 'warn' };
    default: return { key: 'cloud.state.ok', vars: {}, tone: 'dim' };
  }
}

// Files' header pill and the panel's header: files coming down and going up, in one account or in all.
export function transfers(accounts, id = null) {
  let down = 0, up = 0;
  for (const a of accounts || []) {
    if (id && a.id !== id) continue;
    down += (a.down && a.down.files) || 0;
    up += (a.up && a.up.files) || 0;
  }
  return { down, up };
}

// #244: the panel's "Now moving" rows: each account's moving files (lord-server sends at most four per account, uploads
// first, names already cleaned) with their whole percentage, in the panel's account order, filtered like Recent (only)
// and capped at n; more is how many of the sent ones didn't fit.
export const MOVING_NAME_MAX = 128;
export function movingRows(accounts, only = [], n = 4) {
  const ids = only || [];
  const all = [];
  for (const a of accounts || []) {
    if (!a || isOff(a) || (ids.length && !ids.includes(a.id))) continue;
    for (const m of Array.isArray(a.moving) ? a.moving : []) {
      if (!m || typeof m.name !== 'string' || !m.name) continue;
      const p = Number(m.pct);
      all.push({ name: m.name.slice(0, MOVING_NAME_MAX), pct: Number.isFinite(p) ? Math.max(0, Math.min(100, Math.floor(p))) : 0, dir: m.up === true ? 'up' : 'down', account: a.id });
    }
  }
  return { rows: all.slice(0, Math.max(0, n)), more: Math.max(0, all.length - Math.max(0, n)) };
}

// ---- the provider sheet (section 6.1) ----

export const GROUPS = ['oauth', 'server', 'object'];      // crypt (an encrypted folder) shows with object storage, as in the mock
const SHORT = { oauth: 5, server: 3, object: 2 };
const groupOf = (p) => (p.group === 'crypt' ? 'object' : p.group);
const fold = (s) => String(s || '').toLowerCase().normalize('NFD').replace(/[̀-ͯ]/g, '');

// → [{ group, items, more }]: each group's first few (more = how many "More…" holds), all of a group once expanded,
// and every match while searching (label, hint and kind).
export function groupProviders(list, query = '', expanded = []) {
  const q = fold(query).trim();
  const out = [];
  for (const g of GROUPS) {
    let items = (list || []).filter((p) => groupOf(p) === g);
    if (q) items = items.filter((p) => [p.label, p.description, p.hint, p.kind].some((x) => fold(x).includes(q)));
    if (!items.length) continue;
    // the encrypted folder always last in its group
    items = [...items.filter((p) => p.group !== 'crypt'), ...items.filter((p) => p.group === 'crypt')];
    const n = SHORT[g] + (g === 'object' && items.some((p) => p.group === 'crypt') ? 1 : 0);
    if (q || expanded.includes(g) || items.length <= n + 1) { out.push({ group: g, items, more: 0 }); continue; }
    const crypt = items.filter((p) => p.group === 'crypt');
    const head = [...items.filter((p) => p.group !== 'crypt').slice(0, SHORT[g]), ...crypt];
    out.push({ group: g, items: head, more: items.length - head.length });
  }
  return out;
}

// the provider tile's letter: its label's first letters ("S3", "B2" keep their digits)
export function providerMark(label) {
  const words = String(label || '').trim().split(/\s+/).filter(Boolean);
  if (!words.length) return '?';
  const last = words[words.length - 1];
  if (/^[A-Za-z][0-9]$/.test(last)) return last.toUpperCase();          // "Backblaze B2" → B2
  if (/^[A-Za-z][0-9]/.test(words[0])) return words[0].slice(0, 2).toUpperCase();   // "S3" → S3
  return [...words[0]][0];
}
const MARK_COLORS = ['#0a84ff', '#2f6fd6', '#17a2b8', '#e5484d', '#d9822b', '#30d158', '#5e5ce6', '#8e8e93', '#ff9f0a', '#e0413a', '#bf5af2'];
export const providerColor = (p) => {
  if (p && p.group === 'crypt') return '#3a3a42';
  let h = 0;
  for (const c of String(p && p.kind)) h = (h * 31 + c.charCodeAt(0)) >>> 0;
  return MARK_COLORS[h % MARK_COLORS.length];
};

// ---- account name, credentials ----

export const NAME_MAX = 40;
// what is wrong with a name for a new account (its folder in ~/Cloud), or null
export function nameProblem(name, accounts, self = null) {
  const n = String(name || '').trim();
  if (!n) return 'empty';
  if (n.length > NAME_MAX) return 'long';
  if (/[/\\\x00-\x1f]/.test(n) || n === '.' || n === '..' || n.startsWith('.')) return 'chars';
  if ((accounts || []).some((a) => a.id !== self && a.name.toLowerCase() === n.toLowerCase())) return 'taken';
  return null;
}
// a provider's form: its fields with the defaults filled in
export const formValues = (provider, prev = {}) => Object.fromEntries((provider?.fields || []).map((f0) => { const f = presetField(f0); return [f.name, prev[f.name] ?? (f.default != null ? String(f.default) : '')]; }));
// the first required field still empty, or null
// Where Passwords may keep a provider's login, for the 🔑 beside its password (Settings → Cloud): the provider's sites,
// and for a server of the person's own the address typed in the form. [] when there is none to look under.
const LOGIN_SITES = { iclouddrive: ['icloud.com', 'apple.com'], mega: ['mega.nz', 'mega.io'], filen: ['filen.io'], koofr: ['koofr.net'],
  pcloud: ['pcloud.com'], internetarchive: ['archive.org'], proton: ['proton.me'], protondrive: ['proton.me'], seafile: [], webdav: [], sftp: [], ftp: [], smb: [] };
// The sites a provider's login may be kept under in Passwords (matched loosely, as a web login), and the servers typed in
// the form (matched exactly: a typed name must never pull another site's password, so 'bank' finds no bank login).
export const loginSites = (kind) => [...(LOGIN_SITES[kind] || [])];
export function typedHosts(values = {}) {
  return [...new Set(['url', 'host', 'endpoint'].map((k) => String(values[k] || '').trim()).filter(Boolean)
    .map((v) => v.replace(/^[a-z][a-z0-9+.-]*:\/\//i, '').replace(/[/:].*$/, '').toLowerCase()).filter((h) => /^[a-z0-9.-]+$/.test(h)))];
}
// the form's user and password fields, for filling both from one Passwords entry
export function loginFields(provider) {
  const names = (provider?.fields || []).map((f) => f.name);
  const user = ['apple_id', 'user', 'username', 'email', 'login'].find((n) => names.includes(n)) || null;
  const pass = ['password', 'pass'].find((n) => names.includes(n)) || null;
  return { user, pass };
}

// again: Sign In Again, where a secret left empty keeps the one in the keyring (rclone's config/update keeps what
// isn't given), so only the fields that aren't secret are required
export const missingField = (provider, values, { again = false } = {}) => (provider?.fields || [])
  .find((f) => f.required && !(again && f.secret) && !String(values[f.name] ?? '').trim())?.name || null;
// only the fields the provider has, without control characters (lord-server checks again)
export const cleanFields = (provider, values) => Object.fromEntries((provider?.fields || []).filter((f) => String(values[f.name] ?? '') !== '')
  .map((f) => [f.name, String(values[f.name]).replace(/[\x00-\x1f\x7f]/g, '')]));

// ---- sign-in in the browser (section 6.2) ----

export const toMs = (t) => (!t ? 0 : t < 1e12 ? t * 1000 : t);
export function countdown(expiresAt, now = Date.now()) {
  const s = Math.max(0, Math.ceil((toMs(expiresAt) - now) / 1000));
  return `${Math.floor(s / 60)}:${String(s % 60).padStart(2, '0')}`;
}

// ---- sharing (section 9) ----

export const EXPIRY = ['1d', '7d', '30d', 'never'];
// what a provider's links can last: S3's presigned links at most 7 days (17.2 item 29)
export const expiryChoices = (acc) => (acc && (acc.kind === 's3' || acc.group === 'object') ? ['1d', '7d'] : EXPIRY);
export const DEFAULT_EXPIRY = '7d';
export const linkOf = (links, path) => (links || []).find((l) => l.path === path) || null;
// a link's line: { key, vars }; expires is a time (s or ms), 0/null for never
export function expiryLine(link, fmtDate) {
  if (!link || !link.expires) return { key: 'cloud.link.never', vars: {} };
  return { key: 'cloud.link.expires', vars: { date: fmtDate(new Date(toMs(link.expires))) } };
}

// ---- the context menu (section 7.1) ----

// What Files adds for files and folders of an account. sel: [{ st, dir, kept }] (st may be undefined; kept: isKept()), opts: { single,
// linksSupported, shared, website }. → [{ id, checked?, disabled? }] in the mock's order; 'sep' between groups.
export function cloudMenu(sel, { single = false, linksSupported = false, shared = false, website = false } = {}) {
  const list = sel || [];
  if (!list.length) return [];
  const allKept = list.every((x) => x.kept ?? x.st === 'kept');
  const nothingHere = list.every((x) => !x.dir && x.st === 'cloud');
  const out = [{ id: 'keep', checked: allKept }, { id: 'free', disabled: nothingHere }];
  const share = [];
  if (single && linksSupported) share.push({ id: 'copyLink' }, { id: 'shareLink' });
  if (single && website) share.push({ id: 'openWebsite' });
  if (single && shared) share.push({ id: 'stopSharing' });
  return share.length ? [...out, 'sep', ...share] : out;
}

// ---- Files' sidebar ----

export const SIDE_SECTIONS = ['favorites', 'cloud', 'locations', 'tags'];
export const sideSections = (accounts) => SIDE_SECTIONS.filter((s) => s !== 'cloud' || liveAccounts(accounts).length > 0);
// the Cloud section's rows: the accounts by name (#86); hidden: ids the person took out of Files
export function cloudSideItems(accounts, hidden = [], service = null) {
  const down = !!service && service.running === false;
  return sortAccounts(liveAccounts(accounts)).filter((a) => !hidden.includes(a.id)).map((a) => {
    const u = usage(a.about);
    return { id: a.id, name: a.name, path: a.mount, color: accountColor(accounts, a.id), pct: u && u.pct != null ? u.pct : null,
      alert: down || NEEDS_YOU.includes(a.state), dim: down || DIM_STATES.includes(a.state) };
  });
}

// ---- the menu bar item (section 11) ----

// { arrow: 'up' | 'down' | null, badge: '!' | count | null }: an arrow while files move, "!" when an account needs
// the person, else how many changes wait (offline or paused).
export function menuGlyph(state) {
  const accs = liveAccounts(state && state.accounts);
  const t = transfers(accs.filter((a) => a.state === 'syncing'));
  const arrow = t.up > 0 ? 'up' : t.down > 0 ? 'down' : null;
  if (accs.some((a) => NEEDS_YOU.includes(a.state) || isFull(a.about) && a.up && a.up.files > 0)) return { arrow, badge: '!' };
  const waiting = accs.filter((a) => a.state === 'offline' || a.state === 'paused').reduce((s, a) => s + ((a.up && a.up.files) || 0), 0);
  return { arrow, badge: waiting > 0 ? waiting : null };
}
// Pause All took (#71): lord-server's own pauseAll, or every account paused. An account's state shows an error or a
// sign-in before "paused", so the states alone kept the button on Pause All while it had worked.
export const allPaused = (state) => {
  const a = liveAccounts(state && state.accounts);
  return a.length > 0 && (!!(state.options && state.options.pauseAll) || a.every((x) => x.state === 'paused' || x.paused === true));
};

// how long ago, as the panel says it: now, minutes, hours, days
export function ago(at, now = Date.now()) {
  const s = Math.max(0, (now - toMs(at)) / 1000);
  if (s < 45) return { key: 'cloud.ago.now', vars: {} };
  if (s < 3600) return { key: 'cloud.ago.min', vars: { count: Math.max(1, Math.round(s / 60)) } };
  if (s < 86400) return { key: 'cloud.ago.h', vars: { count: Math.round(s / 3600) } };
  return { key: 'cloud.ago.d', vars: { count: Math.round(s / 86400) } };
}
// Opening a file only in the cloud can't work: its account is offline, locked or not mounted (17.2 item 19, cloud.offline)
export const cantOpen = (acc, s) => !!acc && !!s && s.st === 'cloud' && (acc.state === 'offline' || acc.state === 'locked' || acc.mounted === false || acc.error === 'cloud.offline');

// The panel's Recent rows: [{ path, name, where, dir, ago, account }] newest first, at most n. only: the ids of the
// accounts clicked in the panel (#83), [] for every account; lord-server keeps the last 20, so a narrowed list still fills.
export function recentRows(recent, accounts, now = Date.now(), n = 5, only = []) {
  const ids = only || [];
  return (recent || []).map((r) => ({ r, acc: (accounts || []).find((a) => a.id === r.account) || accountOf(r.path, accounts) }))
    .filter((x) => !ids.length || (!!x.acc && ids.includes(x.acc.id))).slice(0, n)
    .map(({ r, acc }) => ({ path: r.path, name: String(r.path).split('/').pop(), where: whereLine(r.path, acc), dir: r.dir === 'up' ? 'up' : 'down', ago: ago(r.at, now),
      account: acc ? acc.id : null }));
}
// #83: clicking an account in the panel adds it to the Recent filter, clicking it again takes it out; ids of accounts
// that are gone drop out (liveOnly).
export const toggleOnly = (only, id) => ((only || []).includes(id) ? (only || []).filter((x) => x !== id) : [...(only || []), id]);
export const liveOnly = (only, accounts) => (only || []).filter((id) => (accounts || []).some((a) => a.id === id));
// #83: the small button on an account's row in the panel. A locked keyring: unlock; a sign-in: Sign In Again (Settings);
// its own pause: resume; paused by Pause All, the battery or a metered network: none (Resume All, or nothing to do);
// otherwise pause.
export function panelAction(acc) {
  if (!acc || isOff(acc)) return null;
  if (acc.error === 'cloud.keyringLocked' || acc.state === 'locked') return 'unlock';
  if (acc.state === 'signin') return 'signin';
  if (acc.paused === true) return 'resume';
  return acc.state === 'paused' ? null : 'pause';
}

// ---- notifications (the States mock) ----

// What changed between two pushed states that the person should hear about:
//   { type: 'signin', id, name }   an account started to need a new sign-in
//   { type: 'full', id, name, waiting }   an account filled up with changes waiting to go up
//   { type: 'conflict', id, name, path, kept }   a file changed here and in the cloud (state.conflicts, newest first)
export function transitions(prev, next) {
  const out = [];
  if (!prev || !next) return out;
  const before = new Map((prev.accounts || []).map((a) => [a.id, a]));
  for (const a of next.accounts || []) {
    const b = before.get(a.id);
    if (!b || isOff(a)) continue;                       // turned off (or by itself): nothing to hear about
    if (a.state === 'signin' && b.state !== 'signin') out.push({ type: 'signin', id: a.id, name: a.name });
    const waiting = (a.up && a.up.files) || 0;
    if (isFull(a.about) && waiting > 0 && !(isFull(b.about) && ((b.up && b.up.files) || 0) > 0)) out.push({ type: 'full', id: a.id, name: a.name, waiting });
  }
  const seen = new Set((prev.conflicts || []).map((c) => `${c.path}|${c.at}`));
  for (const c of next.conflicts || []) {
    if (seen.has(`${c.path}|${c.at}`)) continue;
    const acc = (next.accounts || []).find((a) => a.id === c.account) || accountOf(c.path, next.accounts);
    out.push({ type: 'conflict', id: acc ? acc.id : null, name: acc ? acc.name : '', path: c.path, kept: c.kept });
  }
  return out;
}

// "a.txt, b.txt, +3": the first files moved, and how many more
export function recoveredNames(r) {
  const n = (Array.isArray(r.names) ? r.names : []).filter((x) => typeof x === 'string' && x);
  return [...n, ...(r.files > n.length ? [`+${r.files - n.length}`] : [])].join(', ');
}

// state.recovered { files, incomplete, empty, encrypted, bytes, at, path, names }, when it is newer than the last one told; or null
export function newRecovered(st, told) {
  const r = st && st.recovered;
  return r && r.files > 0 && r.at > told && typeof r.path === 'string' ? r : null;
}

// "Proposal v3.odt" → "Proposal v3 (this computer).odt", with the translated words
export function conflictName(name, words) {
  const i = name.lastIndexOf('.');
  return i > 0 ? `${name.slice(0, i)} (${words})${name.slice(i)}` : `${name} (${words})`;
}

// ---- transfer speed (Get Info while a file comes down) ----

// samples [{ at (ms), done (bytes) }] → { rate (bytes/s), left (s) } over the last few seconds, or null
export function rateOf(samples, total) {
  const s = (samples || []).filter((x) => Number.isFinite(x.done));
  if (s.length < 2) return null;
  const a = s[0], b = s[s.length - 1];
  const dt = (b.at - a.at) / 1000;
  if (dt <= 0 || b.done <= a.done) return null;
  const rate = (b.done - a.done) / dt;
  return { rate, left: total > b.done ? Math.ceil((total - b.done) / rate) : 0 };
}

// ---- verified providers (docs/CLOUD.md 19, assets/cloud/providers.json) ----

// data: the file's object; → its entry for a kind ({ since, date, evidence }) or null
export const verifiedInfo = (kind, data) => ((data && data.verified) || {})[kind] || null;
export const isVerified = (kind, data) => !!verifiedInfo(kind, data);
// a provider item: its own `verified` (17.2, from lord-server's overlay) or else the file's
const verifiedItem = (p, data) => (p && typeof p.verified === 'boolean' ? p.verified : isVerified(p && p.kind, data));
// The sheet's two parts: { verified: groups (groupProviders), unverified: groups, unverifiedCount, open }. While searching
// both are searched and the Not verified part opens by itself when it has matches.
export function splitProviders(list, data, query = '', expanded = [], showUnverified = false) {
  const v = (list || []).filter((p) => verifiedItem(p, data));
  const u = (list || []).filter((p) => !verifiedItem(p, data));
  const q = String(query || '').trim();
  const unverified = groupProviders(u, q, ['oauth', 'server', 'object']);
  return { verified: groupProviders(v, q, expanded), unverified, unverifiedCount: unverified.reduce((s, g) => s + g.items.length, 0),
    open: showUnverified || (!!q && unverified.length > 0) };
}
// a browser sign-in provider not verified yet: the add sheet offers the person's own app right away
export const ownAppOffered = (p, data) => !!p && p.group === 'oauth' && !verifiedItem(p, data);
// rclone's page for a backend (How to make one): its kind, but a few pages have their own names
const DOC_PAGE = { gcs: 'googlecloudstorage', 'google cloud storage': 'googlecloudstorage', nextcloud: 'webdav', owncloud: 'webdav' };
export const rcloneDocsUrl = (kind) => {
  const k = String(kind || '').toLowerCase();
  const page = DOC_PAGE[k] || (/^[a-z0-9]+$/.test(k) ? k : '');
  return page ? `https://rclone.org/${page}/` : 'https://rclone.org/overview/';
};
export const OAUTH_REDIRECT = 'http://127.0.0.1:53682/';

// ---- 17.2: rclone's questions, notes before a provider, Measure, delete in the cloud ----

// How to ask one of rclone's questions ({ state, name, help, type, examples, isPassword, required, default }):
// { input: 'bool' | 'choice' | 'number' | 'password' | 'text', options: [[value, label]], value: the starting value }
export function questionInput(q) {
  const qq = q || {};
  const type = String(qq.type || '').toLowerCase();
  const ex = (qq.examples || []).map((e) => (e && typeof e === 'object' ? [String(e.value ?? e.Value ?? ''), String(e.help ?? e.Help ?? e.value ?? e.Value ?? '')] : [String(e), String(e)]))
    .filter(([v]) => v !== '');
  const def = qq.default == null ? '' : String(qq.default);
  if (type === 'bool') return { input: 'bool', options: [], value: def === 'true' ? 'true' : 'false' };
  if (qq.isPassword) return { input: 'password', options: [], value: '' };
  if (ex.length >= 2 && ex.length <= 12 && !/^(int|sizesuffix|duration)/.test(type)) return { input: 'choice', options: ex, value: ex.some(([v]) => v === def) ? def : ex[0][0] };
  if (/^(int|uint|float|sizesuffix)/.test(type)) return { input: 'number', options: [], value: def };
  return { input: 'text', options: ex, value: def };
}
// the answer as rclone takes it, or null while it can't be sent (required and empty, a number that isn't one)
export function questionAnswer(q, raw) {
  const how = questionInput(q);
  const v = raw == null ? '' : String(raw).trim();
  if (how.input === 'bool') return v === 'true' ? 'true' : 'false';
  if (how.input === 'number' && v && !/^-?\d+(\.\d+)?[a-zA-Z]?$/.test(v)) return null;
  if (!v && q && q.required) return null;
  return how.input === 'password' ? String(raw ?? '') : v;
}

// What some providers need said before their sign-in starts (from rclone's documentation, in our words): keys of cloud.json
const NOTES = { iclouddrive: ['cloud.notes.iclouddrive.password', 'cloud.notes.iclouddrive.adp', 'cloud.notes.iclouddrive.web', 'cloud.notes.iclouddrive.code'] };
export const notesFor = (kind) => NOTES[String(kind || '')] || [];
// a refused password said again under the error where the provider wants a particular one (#65: rclone takes the phone
// maker's account password with a code, never an app-specific password)
const AUTH_HINT = { iclouddrive: 'cloud.notes.iclouddrive.password' };
export const errorHint = (kind, r) => {
  const code = r && (typeof r.error === 'string' ? r.error : r.error && r.error.code);
  return code === 'cloud.authFailed' || code === 'cloud.badPassword' ? AUTH_HINT[String(kind || '')] || null : null;
};

// A known problem in rclone's backend for a provider, said where its account waits for a sign-in, with rclone's issue so
// people can follow it and add their log there: { key (cloud.json), url } or null. The password-and-code provider asks
// for the code again each time rclone starts (rclone issues 9658 and 9966).
const KNOWN_ISSUES = { iclouddrive: 'https://github.com/rclone/rclone/issues/9966' };
export const knownIssue = (kind) => (KNOWN_ISSUES[String(kind || '')] ? { key: `cloud.known.${kind}`, url: KNOWN_ISSUES[kind] } : null);
// The lines of rclone's log about one kind of provider, to paste in rclone's issue: the last `max` lines that name it
// (or, for the password-and-code provider, its sign-in steps), under a header. Nothing personal: e-mail addresses, the
// home folder, query strings and long tokens are replaced, and `own` (the account's names, its user) are taken out.
export function rcloneLogExcerpt(text, { kind, header = [], own = [], home = '', max = 40 } = {}) {
  const k = String(kind || '');
  if (!k) return '';
  const signin = k === 'iclouddrive' ? /authSRP|signin|2fa|trust|escrow|requestPCS|webauth/i : null;
  const lines = String(text || '').split('\n').filter((l) => l.includes(k) || (signin && signin.test(l))).slice(-max);
  const words = own.map((w) => String(w || '').trim()).filter((w) => w.length >= 3).sort((a, b) => b.length - a.length);
  const clean = (l) => {
    let s = l;
    for (const w of words) s = s.split(w).join('[account]');
    if (home && home.length > 1) s = s.split(home).join('~');
    return s.replace(/[A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\.[A-Za-z]{2,}/g, '[e-mail]')
      .replace(/(https?:\/\/[^\s"?\\]+)\?[^\s"\\]*/g, '$1?[…]')
      .replace(/[A-Za-z0-9+/_=-]{32,}/g, '[token]');
  };
  return [...header, '', ...(lines.length ? lines.map(clean) : ['(no lines about this provider)'])].join('\n');
}

// Measure (17.2): a provider without a quota can be measured; the line once it was
// only when the provider answered without a total (not when there was no answer: the account isn't connected)
export const canMeasure = (about) => !!about && !(about.total > 0);
export function measuredLine(about, fmt, fmtTime) {
  if (!about || !about.measuredAt) return null;
  return { key: 'cloud.measure.done', vars: { used: fmt(about.used || 0), when: fmtTime(new Date(toMs(about.measuredAt))) } };
}

// Move to Trash in Files (17.2): paths in a cloud account are deleted there through cloud.delete, never moved into a
// .Trash-<uid> folder of the cloud. → { local: [paths], cloud: [{ acc, paths }] }; an account's own folder never goes.
export function splitTrash(paths, accounts) {
  const local = [], by = new Map();
  for (const p of paths || []) {
    const a = accountOf(p, accounts);
    if (!a) { local.push(p); continue; }
    if (p === a.mount) continue;
    if (!by.has(a.id)) by.set(a.id, { acc: a, paths: [] });
    by.get(a.id).paths.push(p);
  }
  return { local, cloud: [...by.values()] };
}
// the confirmation for one account's paths: { title, detail } keys and vars
export const deletePrompt = (acc, count) => ({
  title: { key: 'cloud.delete.title', vars: { provider: providerName(acc), count } },
  detail: { key: acc && acc.trashSupported ? 'cloud.delete.toTrash' : 'cloud.delete.final', vars: { provider: providerName(acc) } },
});

// ---- the credentials form (Pi test, 2026-11-06): the essential fields first, the rest under Advanced options ----

// the fields each kind needs, in order; sftp's sign-in is a choice (password, or a key from a file)
const ESSENTIAL = {
  sftp: ['host', 'port', 'user'],
  webdav: ['url', 'vendor', 'user', 'pass'],
  nextcloud: ['url', 'user', 'pass'], owncloud: ['url', 'user', 'pass'],
  s3: ['provider', 'endpoint', 'region', 'access_key_id', 'secret_access_key'],
  ftp: ['host', 'port', 'user', 'pass'],
  smb: ['host', 'port', 'user', 'pass', 'domain'],
};
const SFTP_AUTH = { password: 'pass', key: 'key_pem', passphrase: 'key_file_pass' };
// "Raw PEM-encoded private key. If specified…" → "Raw PEM-encoded private key"
export function shortLabel(help, name) {
  const first = String(help || '').split('\n')[0].trim();
  let s = first.split(/(?<=[a-z0-9)])[.;:](\s|$)/i)[0].replace(/\s*\(.*$/, '').replace(/[.:]+$/, '').trim();
  if (s.length > 48) s = `${s.slice(0, 46).replace(/\s+\S*$/, '')}…`;
  return s || String(name || '');
}
const BOOLS = ['true', 'false'];
// The options rclone marks Sensitive that only name where and who (a server, a port, a user or an Apple ID, a Windows
// domain): plain text the person reads back. Every other secret one (IsPassword or Sensitive: S3's secret_access_key
// and access_key_id, B2's and Azure's keys, WebDAV's bearer_token…) is a masked field, so neither Hands' reader nor its
// screenshots show it to an AI agent in a lent window (Claude Security, 0.8.9.6.3 F3; sdk/handsmodel.js valueOf).
export const PLAIN_SENSITIVE = new Set(['host', 'port', 'user', 'username', 'email', 'login', 'apple_id', 'domain']);
// how a field is asked: { input: 'password' | 'bool' | 'choice' | 'number' | 'text', options }
export function fieldInput(f) {
  const type = String((f && f.type) || '').toLowerCase();
  const pw = !!f && (f.isPassword === true || (!!f.secret && !PLAIN_SENSITIVE.has(String(f.name || ''))));
  if (pw) return { input: 'password', options: [] };
  if (type === 'bool' || (!type && BOOLS.includes(String(f && f.default)))) return { input: 'bool', options: [] };
  const ex = ((f && f.examples) || []).map(String).filter(Boolean);
  if (ex.length >= 2) return { input: 'choice', options: ex };
  if (/^(int|uint|float|sizesuffix)/.test(type)) return { input: 'number', options: [] };
  return { input: 'text', options: [] };
}
// → { main: [field], auth: null | { password, key, passphrase } (field names), advanced: [field] }
export function formLayout(p) {
  const fields = ((p && p.fields) || []).map(presetField);
  const by = new Map(fields.map((f) => [f.name, f]));
  const kind = p && p.kind;
  const auth = kind === 'sftp' && by.has(SFTP_AUTH.password) ? { ...SFTP_AUTH } : null;
  const authNames = auth ? Object.values(auth) : [];
  let main;
  if (ESSENTIAL[kind]) main = ESSENTIAL[kind].filter((n) => by.has(n) && !authNames.includes(n)).map((n) => by.get(n));
  else main = fields.filter((f) => f.required || (f.default == null || f.default === '') && fieldInput(f).input !== 'bool');
  const taken = new Set([...main.map((f) => f.name), ...authNames.filter((n) => by.has(n))]);
  return { main, auth, advanced: fields.filter((f) => !taken.has(f.name)) };
}
// a private key file as rclone's key_pem takes it: one line, its line ends written as \n
export const pemForRclone = (text) => String(text || '').replace(/\r/g, '').trim().split('\n').join('\\n');

// ---- an account that isn't connected (keyring locked…) ----

export const needsUnlock = (acc) => !!acc && (acc.error === 'cloud.keyringLocked' || acc.state === 'locked');
// The text to show for an error code: "the service isn't running" only when it isn't; otherwise the account's own
// reason, or that the account isn't connected yet.
export function explainError(code, st, acc) {
  if (!code) return null;
  if ((code === 'cloud.notRunning' || code === 'cloud.unavailable') && st && st.service && st.service.running) return (acc && acc.error) || 'cloud.notConnected';
  return code;
}
// What the space box shows: 'quota' (a total), 'noQuota' (the provider answered without a total: Measure), 'reason'
// (no answer because the account isn't connected: its error), 'unknown' (no answer yet)
export function spaceState(acc) {
  const ab = acc && acc.about;
  if (ab && ab.total > 0) return 'quota';
  if (acc && (acc.error || acc.state === 'locked')) return 'reason';
  if (ab) return 'noQuota';
  // connected, and the provider told nothing (S3's about is null): Measure is how to know
  return acc && acc.mounted ? 'noQuota' : 'unknown';
}

// ---- e2e findings (2026-11-06): provider names, trust prompts, errors with their details, where an error belongs ----

// An account's provider line: rclone's short name (the provider list's label), never its long description
export function providerName(acc, list) {
  const p = (list || []).find((x) => x.kind === (acc && acc.kind));
  if (p && p.label) return p.label;
  const s = String((acc && (acc.providerLabel || acc.provider)) || (acc && acc.kind) || '');
  // "Amazon S3 Compliant Storage Providers including AWS, …" → "Amazon S3 Compliant Storage Providers"
  const cut = s.split(/\s+including\s+|,\s|\s\(|\s—\s/)[0].trim();
  return cut.length > 40 ? `${cut.slice(0, 38).replace(/\s+\S*$/, '')}…` : cut;
}
// An account's Details box in Settings → Cloud (GitHub #115): only what the state already carries, never a secret.
// → [{ label, value | key }] (label and key are locale keys, value is shown as it is): the provider, rclone's backend type, how it signs in, the server (host:port)
// for a server kind. The user or email isn't among them: rclone marks those options sensitive, so they live in the
// keyring with the password and JavaScript never sees them (docs/CLOUD.md).
const SIGN_IN = { oauth: 'cloud.group.oauth', server: 'cloud.group.server', object: 'cloud.group.object' };
export function accountDetails(acc, list, accounts = []) {
  if (!acc) return [];
  const p = (list || []).find((x) => x.kind === acc.kind);
  const rows = [{ label: 'cloud.details.provider', value: providerName(acc, list) }];
  if (acc.kind) rows.push({ label: 'cloud.details.backend', value: String(acc.kind) });
  const group = (p && p.group) || acc.group;
  if (SIGN_IN[group]) rows.push({ label: 'cloud.details.signIn', key: SIGN_IN[group] });
  if (acc.host) rows.push({ label: 'cloud.details.server', value: acc.port ? `${acc.host}:${acc.port}` : String(acc.host) });
  if (acc.ownClient) rows.push({ label: 'cloud.details.app', key: 'cloud.details.ownApp' });
  if (isCrypt(acc)) {
    const parent = parentOf(acc, accounts);
    if (acc.cryptFolder) rows.push({ label: 'cloud.crypt.details.stored', value: parent ? `${parent.name} › ${acc.cryptFolder}` : String(acc.cryptFolder) });
    rows.push({ label: 'cloud.crypt.details.names', key: CRYPT_NAMES[acc.cryptNames] || CRYPT_NAMES.standard });
  }
  return rows;
}

// ---- Encrypted folders (docs/design/CLOUD-ENCRYPTION.md, #265) ----
// An encrypted folder is an account of kind 'crypt' over a folder of another account (its `parent`). Its key never
// reaches JS: lord-server makes it, keeps it in the keyring and writes the recovery kit itself.
export const CRYPT_NAMES = Object.freeze({ standard: 'cloud.crypt.names.standard', obfuscate: 'cloud.crypt.names.obfuscate', off: 'cloud.crypt.names.off' });
export const CRYPT_ENCODINGS = Object.freeze(['base32', 'base64', 'base32768']);
export const CRYPT_PASS_MIN = 12;
export const isCrypt = (acc) => !!acc && acc.kind === 'crypt';
// the account an encrypted folder is in, or null
export const parentOf = (acc, accounts) => (isCrypt(acc) && acc.parent ? (accounts || []).find((a) => a && a.id === acc.parent) || null : null);
// the encrypted folders in an account
export const cryptChildren = (acc, accounts) => (acc ? (accounts || []).filter((a) => isCrypt(a) && a.parent === acc.id) : []);
// "New Encrypted Folder…" is offered on an account that is on, mounted and not an encrypted folder itself
export const encryptOffered = (acc) => !!acc && !isCrypt(acc) && !isOff(acc) && acc.mounted !== false && !acc.paused;
// the folder's default name in Files: "<Account> (Encrypted)", or with a number when taken (names compared as nameProblem does)
export function cryptDefaultName(acc, accounts, tr) {
  const base = tr('cloud.crypt.defaultName', { name: acc ? acc.name : '' }).slice(0, NAME_MAX);
  const taken = (n) => (accounts || []).some((a) => a && String(a.name).toLowerCase() === n.toLowerCase());
  if (!taken(base)) return base;
  for (let i = 2; i < 100; i++) { const n = `${base.slice(0, NAME_MAX - 4)} ${i}`; if (!taken(n)) return n; }
  return base;
}
// the folder in the account: one or more names without '..', '.', a leading or trailing slash or a control character
export function cryptFolderProblem(folder) {
  const f = String(folder || '').trim();
  if (!f) return 'empty';
  if (f.length > 512 || f.startsWith('/') || f.endsWith('/') || f.includes('//') || /[\u0000-\u001f\u007f]/.test(f)) return 'bad';
  if (f.split('/').some((p) => p === '.' || p === '..')) return 'bad';
  return null;
}
// a person's own passphrase: 'short' under 12 characters, 'mismatch' when the two don't match, else null
export function passProblem(pass, again) {
  if ([...String(pass || '')].length < CRYPT_PASS_MIN) return 'short';
  if (again != null && pass !== again) return 'mismatch';
  return null;
}
// a rough strength, 0..4, for the line under a passphrase (length and kinds of characters; the made key is always 4)
export function passStrength(pass) {
  const p = String(pass || '');
  const n = [...p].length;
  const kinds = [/[a-z]/, /[A-Z]/, /[0-9]/, /[^A-Za-z0-9]/].filter((r) => r.test(p)).length;
  if (n < CRYPT_PASS_MIN) return 0;
  if (n >= 24 || (n >= 16 && kinds >= 3)) return 4;
  if (n >= 16 || kinds >= 3) return 3;
  return kinds >= 2 ? 2 : 1;
}
// An encrypted name's length in bytes (rclone crypt: PKCS#7 to 16-byte blocks, then the encoding; base32768 is 3 UTF-8
// bytes a character), as server/src/cloud/cloud_pure.c cloud_crypt_name_len
export function cryptNameLen(enc, bytes) {
  const padded = (Math.floor(bytes / 16) + 1) * 16;
  if (enc === 'base64') return Math.ceil((padded * 4) / 3);
  if (enc === 'base32768') return Math.ceil((padded * 8) / 15) * 3;
  return Math.ceil((padded * 8) / 5);
}
const utf8Len = (s) => { let n = 0; for (const ch of String(s)) { const c = ch.codePointAt(0); n += c < 0x80 ? 1 : c < 0x800 ? 2 : c < 0x10000 ? 3 : 4; } return n; };
// a name fits in an encrypted folder whose provider takes limit bytes a name (255 for most)
export const cryptNameFits = (name, enc = 'base32', limit = 255) => cryptNameLen(enc, utf8Len(name)) <= limit;
// the longest name in bytes that fits
export function cryptNameMax(enc = 'base32', limit = 255) { let n = 0; while (n < 4096 && cryptNameLen(enc, n + 1) <= limit) n++; return n; }
// a trust question from add/answer: 'hostKey' | 'certificate' | null (an ordinary question of rclone's)
export const trustKind = (q) => (q && ['hostKey', 'certificate', 'hostKeyChanged'].includes(q.kind) ? q.kind : null);
// The fingerprints behind a changed key or certificate: the answer's old and new, else the account's message (the new one)
export function changedPrints(r, acc) {
  const code = r && (typeof r.error === 'string' ? r.error : r.error && r.error.code);
  const src = { ...(r || {}), ...(r && typeof r.error === 'object' ? r.error : {}) };
  if (!['cloud.hostKeyChanged', 'cloud.certChanged'].includes(code || (acc && acc.error))) return null;
  const old = src.old || src.oldFingerprint || (acc && acc.old) || null;
  let nw = src.new || src.fingerprint || (acc && acc.new) || null;
  if (!nw && acc && /SHA256:|([0-9A-F]{2}:){8}/i.test(String(acc.message || ''))) nw = String(acc.message).match(/SHA256:[A-Za-z0-9+/=]+|([0-9A-F]{2}:){15,}[0-9A-F]{2}/i)[0];
  return old || nw ? { old, new: nw } : null;
}
// an error answer → { code, vars } for errors.<code>: its details (fingerprints, a date) come as fields of the answer
export function errorVars(r, fmtDate) {
  const code = r && (typeof r.error === 'string' ? r.error : r.error && r.error.code) || '';
  const src = { ...(r || {}), ...(r && typeof r.error === 'object' ? r.error : {}) };
  const vars = {};
  if (src.old || src.oldFingerprint) vars.old = src.old || src.oldFingerprint;
  if (src.new || src.fingerprint) vars.new = src.new || src.fingerprint;
  if (src.expires != null || src.until != null) vars.date = fmtDate(new Date(toMs(src.expires ?? src.until)));
  if (src.host) vars.host = src.host;
  return { code, vars };
}
// the field an add error belongs to: lord-server's own `field`, else by the code
const ERROR_FIELD = { 'cloud.unreachable': ['host', 'url', 'endpoint'], 'cloud.badAddress': ['host', 'url', 'endpoint'],
  'cloud.authFailed': ['pass', 'password', 'secret_access_key', 'key_pem'], 'cloud.badPassword': ['pass', 'password', 'secret_access_key', 'key_pem'] };
export function errorField(r, p) {
  if (r && r.field) return r.field;
  const names = ((p && p.fields) || []).map((f) => f.name);
  return (ERROR_FIELD[r && r.error] || []).find((n) => names.includes(n)) || null;
}
// an account that is connected (mounted, no error) and whose provider gives no total can be measured
export const measurable = (acc) => !!acc && !acc.error && acc.state !== 'locked' && acc.mounted !== false && !(acc.about && acc.about.total > 0);

// N4: the other accounts on the same server; the account being updated (its id, or its name for a new one) isn't counted
// (41a35ac1) each account carries host and port: the same host:port counts; an account whose host is hidden (a locked
// keyring) or that has none counts by the old fingerprint
export function othersWithKey(accounts, q, self = {}) {
  if (!q) return 0;
  const port = (x) => Number(x) || 22;
  const host = q.host ? String(q.host).toLowerCase() : '';
  return (accounts || []).filter((a) => a.id !== self.id && String(a.name || '').toLowerCase() !== String(self.name || '').toLowerCase()
    && (host && a.host ? String(a.host).toLowerCase() === host && port(a.port) === port(q.port) : !!q.old && a.old === q.old)).length;
}

// cloud.search's hits as Files' entries (17.2 item 31)
export const searchEntries = (hits) => (hits || []).map((h) => ({ name: String(h.path).split('/').pop(), path: h.path, dir: !!h.dir, size: h.size || 0, mtime: h.mtime || 0 }));

// ---- after the e2e first pass (U3, U6) ----

// U3: a file that was coming down isn't shown as only in the cloud again for a moment (a stale answer between the end of
// the download and the cache's own word): 'cloud' right after 'down' keeps 'down' for up to holdMs.
// prev: { path: status } with `downAt` (ms) kept on 'down' entries
export function mergeStatusHeld(prev, answer, asked, now, holdMs = 8000) {
  const next = mergeStatus(prev, answer, asked);
  for (const p of asked || []) {
    const was = prev && prev[p];
    const s = next[p];
    if (s && s.st === 'down') next[p] = { ...s, downAt: now };
    else if (was && was.st === 'down' && (!s || s.st === 'cloud') && now - (was.downAt || now) < holdMs) next[p] = { ...was, pct: 1 };
  }
  return next;
}
// U6: WebDAV's presets with the plain one ('other') first and chosen by default
export function presetField(f) {
  if (!f || f.name !== 'vendor' || !(f.examples || []).map(String).includes('other')) return f;
  const ex = (f.examples || []).map(String);
  return { ...f, default: 'other', examples: ['other', ...ex.filter((x) => x !== 'other')] };
}
