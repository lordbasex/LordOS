// model.js — Backups' window without a screen: what each destination of a job says (docs/BACKUP-JOBS.md 7.2, 16.5), the
// changes that are sent to lord.backup.configure, the marks of the tree of what a destination takes, and (#200) what a
// folder chosen in the file dialog, or typed, becomes as a source or an exclusion. What is in the home folder is kept
// relative to it ("Videos/Large"), as lord-server stores it (bk_rel_valid: no empty, "." or ".." element); a source on another disk is
// { n, path, empty } (17.1), and what is in it ".lordos-places/<n>/…", in the marks and the exclusions as in the backup.
// node server/tests/backup_model_test.mjs
import { isCopying, phaseOf, wasStopped, madeAt } from '../../sdk/backupstatusmodel.js';
export { isCopying, phaseOf, madeAt };

// The safes the last backup didn't copy because they were open (status.last.safesOpen, docs/ENCRYPTED-DISKS.md section 9)
// → [{ key, name, copied }], key a backup.* text: safeOpen has {name} and {when} (copied, in seconds), safeOpenNever {name}
export function openSafes(last) {
  if (!last || last.ok === 0 || !Array.isArray(last.safesOpen)) return [];
  return last.safesOpen.filter((s) => s && typeof s.name === 'string' && s.name)
    .map((s) => ({ key: s.copied > 0 ? 'backup.safeOpen' : 'backup.safeOpenNever', name: s.name, copied: s.copied > 0 ? s.copied : 0 }));
}

// The disk itself refused to write: exFAT after a power cut (docs/BACKUP-KEYS.md 8), a disk that fails or one that only lets itself be read. What it has can still be read
export const takesNoMore = (line) => /^backup\.\S+ (.* )?errno=(EROFS|EIO)( |$)/.test(String(line || ''));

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

// ---- what isn't in the home (17) ----
export const PLACES = '.lordos-places';
export const isPlace = (s) => !!s && typeof s === 'object';
export const relOf = (s) => (isPlace(s) ? `${PLACES}/${s.n}` : s);
// ".lordos-places/12/a/b" → { n: 12, rest: 'a/b' }, or null
export const placeOfRel = (rel) => { const m = /^\.lordos-places\/(\d+)(?:\/(.*))?$/.exec(String(rel ?? '')); return m ? { n: +m[1], rest: m[2] || '' } : null; };
export const placeIn = (sources, n) => (sources || []).find((s) => isPlace(s) && s.n === n) || null;
export const placeName = (s) => (s ? s.name || baseName(s.path) || s.path : '');
// Where a path of a job is on this computer
export function diskPath(rel, sources, home) {
  const p = placeOfRel(rel);
  if (!p) return rel ? `${home}/${rel}` : home;
  const s = placeIn(sources, p.n);
  return s ? (p.rest ? `${s.path}/${p.rest}` : s.path) : '';
}
// A new one gets a number of this window's own, under a million, which lord-server changes for the one that it draws
export function addPlace(list, path) {
  if (list.some((s) => isPlace(s) && trim(s.path) === trim(path))) return list;
  const n = list.reduce((m, s) => (isPlace(s) && s.n < 1e6 ? Math.max(m, s.n) : m), 0) + 1;
  return [...list, { n, path: trim(path) }];
}
// What the last backup of a destination says of the places that it didn't copy: [{ source, state, why, error, copied }]
export const placesLeft = (d, job) => (Array.isArray(d?.places) ? d.places : []).filter((p) => p.why).map((p) => ({ ...p, source: placeIn(job?.sources, p.n) })).filter((p) => p.source);
// …and of a job, for the row of each place: the worst of its destinations. n → 'empty' | 'refused' | 'away'
export function placeTrouble(job, st) {
  const rank = { away: 1, lost: 1, refused: 2, empty: 3 }, m = new Map();
  for (const c of job?.dests || []) for (const p of placesLeft(statusOf(st, job.id, c.id), job)) if ((rank[p.why] || 0) > (rank[m.get(p.n)?.why] || 0)) m.set(p.n, p);
  return m;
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
const okName = (n) => typeof n === 'string' && n !== '' && n !== '.' && n !== '..' && (!n.includes('/') || /^\.lordos-places\/\d+$/.test(n));      // (what was on another disk is one thing of the list)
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

// ---- jobs and destinations ----
export const FIRST = '00000000';
export const LIMITS = { jobs: 16, dests: 8, sources: 64, marks: 256, excludes: 56, name: 64 };
export const statusOf = (st, job, dest) => (st?.jobs || []).find((j) => j.id === job)?.dests?.find((d) => d.id === dest) || null;
export const jobOf = (cfg, id) => (cfg?.jobs || []).find((j) => j.id === id) || null;
const workOf = (st, dest) => (Array.isArray(st?.now) ? st.now : []).find((n) => n.dest === dest) || null;

// The words of an error that names what to do is a state of its own: no room.
const FULL = ['backup.noSpace'];

// What a destination says → { key, tone, … }. key: backup.state.<key> (the badge) and backup.line.<key> (the job's line);
// tone: 'ok' | 'busy' | 'warn' | 'bad' | 'off'. c: it in the settings, d: it in the status (null: not known yet).
//   days   how long the disk has been away (null: less than one, or not known)
//   setup  it must be encrypted and nobody has given it a passphrase yet: nothing is copied there
//   what a backup does besides copying ('counting', 'cleaning', 'saving', 'stopping'), and 'stopped', are sdk/backupstatusmodel.js's
//   silent its disk hasn't answered for a minute, and with one thread the others wait for it (7.1)
export function destView(c, d, st, now) {
  const v = (key, tone, more) => ({ key, tone, pct: null, days: null, setup: false, silent: false, ...more });
  if (!d || c?.pending) return v('checking', 'off');
  if (d.unreadable) return v('refused', 'bad');
  const work = workOf(st, d.id), p = d.progress;
  const pct = p && p.totalBytes > 0 && isCopying(d) ? Math.max(0, Math.min(100, Math.floor((p.bytes * 100) / p.totalBytes))) : null;
  const silent = !!(work && work.silent);
  const phase = silent ? null : phaseOf(d);
  if (phase) return v(phase, phase === 'stopping' ? 'warn' : 'busy');
  switch (d.state) {
    case 'running': return v(silent ? 'silent' : 'copying', silent ? 'bad' : 'busy', { pct, silent });
    case 'restoring': return v(silent ? 'silent' : 'restoring', silent ? 'bad' : 'busy', { silent });
    case 'deleting': return v(silent ? 'silent' : 'deleting', silent ? 'bad' : 'busy', { silent });
    case 'paused': return v(d.why === 'battery' ? 'battery' : 'paused', 'warn', { pct });
    case 'waiting': return v('waiting', 'busy');
    case 'unlocking': return v('unlocking', 'busy');
    case 'refused': return v('refused', 'bad');
    default:
  }
  if (placesLeft(d, c?.job).some((p) => p.why === 'empty')) return v('asks', 'warn');
  if (d.checking) return v('checking', 'off');
  if (d.state === 'nodest' || d.available === false) {
    const days = d.seen > 0 ? Math.floor((now - d.seen) / 86400) : 0;
    return v('away', d.late ? 'warn' : 'off', { days: days >= 1 ? days : null });
  }
  if (c?.restoreOnly) return v('only', 'off');
  if (needsSetup(c, d)) return v('setup', 'warn', { setup: true });
  if (d.state === 'locked' || d.locked) return v('locked', 'warn');
  if (d.state === 'failed') return FULL.includes(d.last?.error) ? v('full', 'bad') : v('failed', 'bad');
  if (d.state === 'nosource') return v('nosource', 'warn');
  if (wasStopped(d)) return v('stopped', 'off');
  // the first of all may lack a folder of a disk that isn't there: there is one, and it isn't a complete one
  const less = placesLeft(d, c?.job).length > 0 && madeAt(d) > 0;
  if (!d.lastOk && !less) return v('never', 'off');
  if (d.late && d.lastOk) return v('late', 'warn');
  if (less || (d.last && d.last.when && (d.last.errors > 0 || (d.last.missing || []).length || (d.last.machinesStarted || []).length || placesLeft(d, c?.job).length))) return v('partial', 'warn');
  return v('ok', 'ok');
}

// It has to be encrypted, and there is no passphrase there yet. (lord-server answers backup.notEncrypted to a passphrase
// that has nothing to open.)
export const needsSetup = (c, d) => !!(c && !c.restoreOnly && c.encrypt && !c.keys && d && (!d.encrypted || d.unlock?.error === 'backup.notEncrypted'));

// …and there are backups without one there, so none can be set: nothing is copied nor restored until the person says which
export const asksPlain = (c, d) => !!(c && !c.restoreOnly && c.encrypt && !c.keys && d && !d.encrypted && !d.unreadable && d.count > 0);

// ---- the backups on a disk that no job here makes (16.3) ----
export const foundAt = (st, dest) => (Array.isArray(st?.found) ? st.found : []).filter((f) => f.dest === dest);
// Are they what the person is probably looking for? In a destination that has none of its own, or only of the last day: a job
// that was made again. (Two computers on one disk see each other's for ever, and the first job is still right when the list of
// jobs is lost: then it is only a line)
export const foundFirst = (c, d, st, now) => !!d && !d.checking && !c?.pending && !c?.folder && foundAt(st, d.id).length > 0 && (!d.count || d.oldest > now - 86400);
// "old-laptop-ana~9b1d22f7" → "old-laptop-ana": the computer and the person they are of
export const folderOwner = (folder) => String(folder || '').split('~')[0];

// Backups that a disk brought, to restore them (rescue.jsx): lord-server never writes among them nor deletes one, whoever asks. A job of only those copies nothing
export const onlyRestores = (job) => !!job?.dests?.length && job.dests.every((c) => c.restoreOnly);

// What is said once for the whole window: { jobs, dests, running, stopping, waiting, paused (by the person), next, silent }
export function summary(cfg, st) {
  const jobs = (cfg?.jobs || []).filter((j) => !onlyRestores(j));
  const only = (cfg?.jobs || []).filter(onlyRestores).flatMap((j) => j.dests.map((c) => statusOf(st, j.id, c.id))).filter(Boolean);
  const all = jobs.flatMap((j) => (j.dests || []).filter((c) => !c.restoreOnly).map((c) => ({ job: j.id, c, d: statusOf(st, j.id, c.id) })));
  const known = all.filter((x) => x.d);
  const is = (...s) => known.filter((x) => s.includes(x.d.state));
  const next = known.map((x) => x.d.next).filter((n) => n > 0);
  const hang = (Array.isArray(st?.now) ? st.now : []).find((n) => n.silent) || null;
  return {
    jobs: jobs.length, dests: all.length, running: is('running').filter((x) => phaseOf(x.d) !== 'stopping').length, waiting: is('waiting').length, stopping: known.filter((x) => phaseOf(x.d) === 'stopping').length, restoring: is('restoring').length + only.filter((d) => d.state === 'restoring').length,
    paused: is('paused').filter((x) => x.d.why !== 'battery').length, battery: is('paused').filter((x) => x.d.why === 'battery').length,
    trouble: known.filter((x) => ['failed', 'refused'].includes(x.d.state) || x.d.unreadable).length,
    next: next.length ? Math.min(...next) : 0, silent: hang,
  };
}

// The warning of a job about where it is kept: 'none' (no destination), 'same' (all of them on the disk of the source), 'one'
// (a single one), or null. What the disk said, never a guess.
export function jobRisk(job, st) {
  const dests = (job?.dests || []).filter((c) => !c.restoreOnly);       // (what is only restored from keeps nothing of this computer)
  if (!dests.length) return 'none';
  if (dests.every((c) => statusOf(st, job.id, c.id)?.sameDisk)) return 'same';
  return dests.length === 1 ? 'one' : null;
}

// Is what is on the volume at `path` on the disk of the home folder? true, or false, or null when it can't be told from
// lord.disks.list() (two disks of the system, a mount of the home's own): then nothing is said. mounts: every mount point
export function onHomeDisk(list, path, home, mounts = []) {
  if ((mounts || []).some((m) => within(m?.path ?? m, home) && trim(m?.path ?? m) === trim(home))) return null;
  const sys = (Array.isArray(list) ? list : []).filter((d) => d && d.system);
  if (sys.length !== 1) return null;
  const parts = (d) => (Array.isArray(d.partitions) && d.partitions.length ? d.partitions : [d]);
  const holder = list.find((d) => parts(d).some((p) => p.mountpoint && trim(p.mountpoint) === trim(path)));
  return holder ? holder === sys[0] : null;
}

// The name of the place a destination is in: { name, rel }, also when its disk isn't there (/media/<user>/<disk>/…).
export function placeOf(path, vols, home) {
  const at = destPlace(path, vols);
  if (at && at.vol) return { name: at.vol.name || baseName(at.vol.path), rel: at.rel, vol: at.vol };
  const m = /^\/(?:run\/)?media\/[^/]+\/([^/]+)\/?(.*)$/.exec(trim(path));
  if (m) return { name: m[1], rel: m[2], vol: null };
  const p = trim(path);
  return { name: home && within(p, home) ? `~${p.slice(trim(home).length)}` : p, rel: '', vol: null };
}

// ---- what is sent ----
// A change of the settings: always over the ones there are now (their rev goes back, so lord-server refuses it when they
// changed meanwhile), with what is being checked as it came.
const swap = (cfg, id, fn) => ({ ...cfg, jobs: cfg.jobs.map((j) => (j.id === id ? fn(j) : j)) });
export const putJob = (cfg, id, patch) => (id ? swap(cfg, id, (j) => ({ ...j, ...patch })) : { ...cfg, jobs: [...cfg.jobs, { name: '', icon: 'folder', sources: [], exclude: [], dests: [], ...patch }] });
export const dropJob = (cfg, id) => ({ ...cfg, jobs: cfg.jobs.filter((j) => j.id !== id) });
// (folder: the backups on that disk it goes on with, foundAt. Of another place it says nothing; '' is its own, which isn't written)
const placed = (d, patch) => {
  const { folder, ...r } = { ...d, ...(patch.path !== undefined && patch.path !== d.path ? { folder: '' } : null), ...patch };
  return folder ? { ...r, folder } : r;
};
export const putDest = (cfg, job, id, patch) => swap(cfg, job, (j) => ({ ...j,
  dests: id ? j.dests.map((d) => (d.id === id ? placed(d, patch) : d)) : [...j.dests, { include: null, interval: 'daily', at: null, encrypt: false, ...patch }] }));
// The new encryption beside a destination that has another, or none: a second destination in the same place, as often and with the same of the job. The one there is
// keeps everything it has, and is made by hand from now on
export const moveDest = (cfg, job, id, keys) => swap(cfg, job, (j) => ({ ...j, dests: j.dests.flatMap((d) => (d.id !== id ? [d]
  : [{ path: d.path, include: d.include, interval: d.interval, at: d.at, encrypt: true, keys }, { ...d, interval: 'manual', at: null }])) }));
// …and which is which, when there are both in one place: true for the one from before
export const isBefore = (job, c) => !c.keys && !!job?.dests?.some((d) => d.keys && d.path === c.path);
export const dropDest = (cfg, job, id) => swap(cfg, job, (j) => ({ ...j, dests: j.dests.filter((d) => d.id !== id) }));
// What a configure made that wasn't there: { job, dest, newJob }, by the ids lord-server gave (a place that is still being
// looked at has its id too). dest: '' when no destination of that job is new. Never by path: the path may be another's.
export function madeBy(before, after, job = '') {
  const ids = (c) => new Set((c?.jobs || []).flatMap((j) => j.dests.map((d) => d.id)));
  const jobs = new Set((before?.jobs || []).map((j) => j.id)), dests = ids(before);
  const j = job ? jobOf(after, job) : (after?.jobs || []).find((x) => !jobs.has(x.id));
  return { job: j?.id || '', dest: j?.dests.find((d) => d.id && !dests.has(d.id))?.id || '', newJob: !!j && !job };
}
// The settings without what a sheet had made (madeBy), or null when there is nothing of it to take back. A job that has
// got a destination of somebody else since then stays.
export function takeBack(cfg, made) {
  const j = made?.job ? jobOf(cfg, made.job) : null;
  if (!j) return null;
  if (made.newJob && j.dests.every((d) => d.id === made.dest)) return dropJob(cfg, j.id);
  return made.dest && j.dests.some((d) => d.id === made.dest) ? dropDest(cfg, j.id, made.dest) : null;
}
// Is it still what it was when it was opened? (what is being checked, and what is only of the check, doesn't count)
const plain = (x) => JSON.stringify(x, (k, v) => (k === 'pending' ? undefined : v));
export const sameItem = (a, b) => plain(a ?? null) === plain(b ?? null);

// The answer about what was just sent: 'wait', or { errors: [{ path, source, error }] } (none: all taken).
// asked: [{ path, source }]; a path that isn't in the list was there already.
export function choicesOf(st, job, asked) {
  const mine = asked.map((a) => (st?.choices || []).find((c) => c.job === job && c.path === a.path && !!c.source === !!a.source)).filter(Boolean);
  if (mine.some((c) => c.pending)) return 'wait';
  return { errors: mine.filter((c) => !c.ok).map((c) => ({ path: c.path, source: !!c.source, error: c.error })) };
}

// "3:5" → "03:05"; "" → null (at any time); anything else → undefined
export function parseAt(s) {
  const t = String(s ?? '').trim();
  if (!t) return null;
  const m = /^(\d{1,2})[:.](\d{1,2})$/.exec(t);
  if (!m || +m[1] > 23 || +m[2] > 59) return undefined;
  return `${m[1].padStart(2, '0')}:${m[2].padStart(2, '0')}`;
}
export const validJobName = (s) => { const n = [...String(s ?? '').trim()]; return n.length >= 1 && n.length <= LIMITS.name && !n.some((ch) => ch < ' ' || (ch >= '\u007f' && ch < '\u00a0')); };

// A chosen source: as an exclusion, but the home folder itself is one ({ rel: '' }), and so is what isn't in it ({ path }):
// lord-server looks at it, and says why when it can't be copied
export function sourceFor(input, home) {
  const r = exclusionFor(input, home), s = String(input ?? '').trim();
  if (r && r.error === 'backup.excludeHome') return { rel: '' };
  if (!r || !r.error) return r;
  return s.startsWith('/') && !s.split('/').some((p) => p === '.' || p === '..') ? { path: trim(s) } : { error: 'backup.sourceOutside' };
}
// What isn't copied, chosen in the dialog or typed: of the home, or of one of the job's places
export function leaveOut(input, home, sources) {
  const p = trim(String(input ?? '').trim());
  const s = (sources || []).find((x) => isPlace(x) && p !== trim(x.path) && within(p, x.path));
  if (!s || p.split('/').some((e) => e === '.' || e === '..')) return exclusionFor(input, home);
  return { rel: `${relOf(s)}/${p.slice(trim(s.path).length).replace(/^\/+/, '')}` };
}
// ('' is the home, and no place is in it)
const under = (rel, dir) => rel === dir || (dir === '' ? !placeOfRel(rel) : rel.startsWith(`${dir}/`));
// one inside another adds nothing: kept once, by the outer one (lord-server drops it too)
export function addSource(list, rel) {
  if (list.some((s) => !isPlace(s) && under(rel, s))) return list;
  return [...list.filter((s) => isPlace(s) || !under(s, rel)), rel];
}

// ---- the marks of the tree: what a destination takes of its job (16.2 include) ----
export const markOf = (inc, rel) => (inc.some((i) => under(rel, i)) ? 'all' : inc.some((i) => i !== rel && under(i, rel)) ? 'part' : 'none');
const up = (rel) => rel.split('/').slice(0, -1).join('/');
// Marks or clears one. Clearing one inside a marked folder marks what is beside it instead, so what is in each folder on
// the way must be known: kids(dir) → names, or null (not read yet; then the answer is null and nothing changes).
export function setMark(inc, rel, on, kids) {
  if (on) return markOf(inc, rel) === 'all' ? inc : [...inc.filter((i) => !under(i, rel)), rel];
  const top = inc.find((i) => under(rel, i));
  const out = inc.filter((i) => i !== top && !under(i, rel));
  if (top === undefined || top === rel) return out;
  for (let at = rel; at !== top; at = up(at)) {
    const dir = up(at), names = kids(dir);
    if (!names) return null;
    for (const n of names) { const r = dir ? `${dir}/${n}` : n; if (r !== at) out.push(r); }
  }
  return out;
}
// What is saved: null (everything, also what the job gets later) when each source is marked whole
export const includeOf = (inc, sources) => (sources.length && sources.every((s) => markOf(inc, s) === 'all') ? null : inc);
// The marks once the job's sources are others: what both cover (a source that was taken out takes its marks with it)
export const keepMarks = (inc, sources) => (inc === null ? null
  : [...new Set(inc.flatMap((i) => sources.map((s) => (under(i, s) ? i : under(s, i) ? s : null)).filter((x) => x !== null)))]);
// How much the marked things take: { size, more } (more: at least one wasn't counted to the end), null while none is known.
// sizes: rel → { size, complete }
export function totalOf(inc, sizes) {
  let size = 0, more = false, known = 0;
  for (const i of inc) { const s = sizes.get(i); if (s) { known++; size += s.size; if (!s.complete) more = true; } else more = true; }
  return known || !inc.length ? { size, more } : null;
}
