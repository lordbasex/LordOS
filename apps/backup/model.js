// model.js — Backups' Settings without a screen (#200): what a folder chosen in the file dialog, or typed, becomes as an
// exclusion. Backups copies the home folder only, so an exclusion is a folder inside it, kept relative to it ("Videos/Large"),
// as lord-server's backup.json stores it (bk_rel_valid: no empty, "." or ".." element).
// node server/tests/backup_model_test.mjs

// The safes the last backup didn't copy because they were open (status.last.safesOpen, docs/ENCRYPTED-DISKS.md section 9)
// → [{ key, name, copied }], key a backup.* text: safeOpen has {name} and {when} (copied, in seconds), safeOpenNever {name}
export function openSafes(last) {
  if (!last || last.ok === 0 || !Array.isArray(last.safesOpen)) return [];
  return last.safesOpen.filter((s) => s && typeof s.name === 'string' && s.name)
    .map((s) => ({ key: s.copied > 0 ? 'backup.safeOpen' : 'backup.safeOpenNever', name: s.name, copied: s.copied > 0 ? s.copied : 0 }));
}

// What the check of the encrypted backups found (status.check, docs/SYSTEM.md "Backups made wrong before 0.8.10.5") → null when
// there is nothing to say, else { running } or { lines: [{ key, count }], ids (the backups, newest first), more }
export function wrongFiles(check) {
  if (!check || typeof check !== 'object') return null;
  if (check.state === 'running') return { running: true, count: check.files || 0 };
  if (check.state !== 'done' || !(check.count > 0)) return null;
  const lines = [['clear', check.clear], ['empty', check.empty], ['broken', check.unknown]].filter(([, n]) => n > 0).map(([k, count]) => ({ key: `backup.check.${k}`, count }));
  const ids = (Array.isArray(check.backups) ? check.backups : []).map((b) => b.id);
  // exposed: whoever has the disk can read them (one that no key opens, nobody can)
  return { lines, ids, exposed: check.clear > 0 || check.empty > 0, more: Math.max(0, check.count - ids.length) };
}
// The same for one backup: its own files, or []
export function wrongIn(check, id) {
  const b = check && check.state === 'done' && Array.isArray(check.backups) ? check.backups.find((x) => x.id === id) : null;
  return b ? [['clear', b.clear], ['empty', b.empty], ['broken', b.unknown]].filter(([, n]) => n > 0).map(([k, count]) => ({ key: `backup.check.${k}`, count })) : [];
}

// Is it one of the last six days, before today? Then its weekday says it best. (sec and now in seconds)
export function lastDays(sec, now) {
  const day = (s) => { const d = new Date(s * 1000); return Math.round(Date.UTC(d.getFullYear(), d.getMonth(), d.getDate()) / 864e5); };
  const n = day(now) - day(sec);
  return n >= 1 && n <= 6;
}

// input: an absolute path (the dialog's), "~/…" or a path relative to the home folder (typed).
// → null (nothing typed) | { rel } | { error } with error a backup.* key:
//   excludeOutside  not inside the home folder (or written with "." or ".."), so not something Backups copies
//   excludeHome     the home folder itself: nothing would be left to back up
export function exclusionFor(input, home) {
  let s = String(input ?? '').trim();
  if (!s) return null;
  const h = String(home || '').replace(/\/+$/, '');
  if (s === '~' || s.startsWith('~/')) s = s.slice(1);
  else if (s.startsWith('/')) {
    const p = s.replace(/\/+$/, '');
    if (!h || (p !== h && !p.startsWith(`${h}/`))) return { error: 'backup.excludeOutside' };
    s = p.slice(h.length);
  }
  const parts = s.split('/').filter(Boolean);
  if (parts.some((p) => p === '.' || p === '..')) return { error: 'backup.excludeOutside' };
  if (!parts.length) return { error: 'backup.excludeHome' };
  return { rel: parts.join('/') };
}

// The exclusions after adding rel: once, in the order added.
export const addExclusion = (list, rel) => {
  const l = Array.isArray(list) ? list.filter((x) => typeof x === 'string' && x) : [];
  return !rel || l.includes(rel) ? l : [...l, rel];
};

// What Restore sends for the rows picked in a folder of a backup (#231): one row → its path (as before), several →
// the list of their paths (lord.backup.restore takes up to MAX_RESTORE at once, each checked as one), none → the
// folder shown (rel), or null at the top (Restore All has its own button and confirmation). Names that can't be a
// path's element ("", ".", "..", with "/") are dropped: lord-server refuses them anyway.
export const MAX_RESTORE = 64;
const okName = (n) => typeof n === 'string' && n !== '' && n !== '.' && n !== '..' && !n.includes('/');
export function restoreTarget(rel, picked) {
  const base = String(rel || '');
  const names = [...new Set((Array.isArray(picked) ? picked : []).filter(okName))];
  const join = (n) => (base ? `${base}/${n}` : n);
  if (names.length === 1) return join(names[0]);
  if (names.length > 1) return names.slice(0, MAX_RESTORE).map(join);
  return base || null;
}

// The last element of a path, for "Restoring 2 of 5: name" and a failed item's line.
export const baseName = (rel) => String(rel || '').split('/').filter(Boolean).pop() || '';

// The Destination box (Settings): is path the folder root or inside it? A '/' boundary, so /media/u/Disk2 is not on
// /media/u/Disk; trailing slashes don't count.
const trim = (p) => { const s = String(p ?? ''); const t = s.replace(/\/+$/, ''); return t || (s ? '/' : ''); };
export function within(path, root) {
  const p = trim(path), r = trim(root);
  if (!p || !r) return false;
  return p === r || p.startsWith(r === '/' ? '/' : `${r}/`);
}

// Where the destination is: on which listed disk (the deepest mount that holds it, for a disk mounted inside another)
// and the path inside it ('' at the disk's root) → { vol, rel } | { vol: null } off every disk | null with no destination.
export function destPlace(dest, vols) {
  const d = trim(dest);
  if (!d) return null;
  let best = null;
  for (const v of Array.isArray(vols) ? vols : []) {
    if (!v || typeof v.path !== 'string' || !within(d, v.path)) continue;
    if (!best || trim(v.path).length > trim(best.path).length) best = v;
  }
  if (!best) return { vol: null, rel: '' };
  const r = trim(best.path);
  return { vol: best, rel: d === r ? '' : d.slice(r === '/' ? 1 : r.length + 1) };
}
