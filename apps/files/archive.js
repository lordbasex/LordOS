// archive.js — archives in Files: browse them like a folder, open or view a file inside
// (only that one is extracted: placeFor), "Extract Here" and "Compress". The work is done by
// the confined helper lord-doc (libarchive), which never writes outside the destination folder
// (see docs/DOCUMENTS.md).
//   location: { type: 'archive', path: '/…/photos.zip', inner: 'folder/sub' }
import { archive, createStore, fs, safes, t } from '@lordos/sdk';
import { bump, freeName } from './ops.js';

const lists = new Map();            // path → { mtime, state: 'loading' | 'ok' | 'error', dirs, info, error }
export const archiveVersion = createStore(0);

export const isArchiveFile = (e) => !e.dir && !e.app && !e.trash && archive.isArchive(e.name);

function load(path) {
  let st;
  try { st = fs.stat(path); } catch (e) { return { state: 'error', error: e.code, message: e.message }; }
  const cur = lists.get(path);
  if (cur && cur.mtime === st.mtime) return cur;
  const entry = { mtime: st.mtime, state: 'loading' };
  lists.set(path, entry);
  archive.list(path).then((r) => {
    entry.state = 'ok';
    entry.info = r;
    entry.dirs = archive.tree(r.entries);
    archiveVersion.set((v) => v + 1);
  }).catch((e) => {
    entry.state = 'error';
    entry.error = e.code;
    entry.message = e.message;       // already translated (sdk/doc.js)
    archiveVersion.set((v) => v + 1);
  });
  return entry;
}

// Entries of the location (synchronous: returns [] while loading and then notifies through archiveVersion).
export function archiveEntries(loc) {
  const a = load(loc.path);
  if (a.state === 'error') throw new Error(a.error === 'invalid' ? 'archive-invalid' : a.message);
  if (a.state !== 'ok') return [];
  const list = a.dirs.get(loc.inner || '') || [];
  const out = list.map((x) => ({ name: x.name, path: `archive:${loc.path}::${x.path}`, dir: x.dir, size: x.size, mtime: x.mtime, arc: { file: loc.path, inner: x.path }, enc: x.enc }));
  out.capped = !!(a.info && a.info.truncated);       // lord-doc listed only part of a very big archive
  return out;
}
export const archiveState = (path) => lists.get(path) || null;

// Where what is looked at inside an archive goes: the archive's own disk when that is a safe (lord-server empties it when the safe opens), or it
// would stay in the home, readable, after the safe closed; the cache otherwise (lord-server empties it when a session starts). null: it has to be
// extracted somewhere chosen. That is: in a safe where that folder can't be (a link was left with its name), or, once a safe has been open, an archive
// that isn't known to be outside one (a network folder, a disk that is gone)
function placeFor(file, name) {
  if (safes.mountHolding(file)) { const dir = safes.seenIn(file, name); return dir ? { dir, to: name, existing: 'safe' } : null; }
  if (safes.names(file)) return null;
  let dir = fs.home();
  for (const p of ['.cache', 'lordos', 'archives', name]) { dir = `${dir}/${p}`; try { fs.mkdir(dir); } catch (e) { /* already there */ } }
  return { dir, to: dir, existing: true };
}
// one folder per archive's path and date
const nameOf = (file) => {
  let h = 2166136261;
  const key = `${file}|${lists.get(file)?.mtime || 0}`;
  for (let i = 0; i < key.length; i++) { h ^= key.charCodeAt(i); h = Math.imul(h, 16777619) >>> 0; }
  return h.toString(16);
};

// Extracts an entry and returns its real path (to open or view it).
export async function extractEntry(e) {
  const place = placeFor(e.arc.file, nameOf(e.arc.file));
  if (!place) throw new Error(t('docs.extractFirst'));
  const real = `${place.dir}/${e.arc.inner}`;
  // there from before; one without its archive's mark (it couldn't be set that time) is as if it weren't
  try { if (fs.stat(real).quarantine || !fs.stat(e.arc.file).quarantine) return real; } catch (err) { /* it has to be extracted */ }
  // in a safe lord-server decides on the folder again, by what it opens: the name goes, not the path
  await archive.extract(e.arc.file, place.to, { only: [e.arc.inner], existing: place.existing });
  return real;
}

// "Extract Here": a new folder named after the archive, next to it.
export function extractHere(e, report, t) {
  const dir = fs.parent(e.path);
  const name = freeName(dir, archive.stem(e.name));
  report(t('docs.extracting', { name: e.name }));
  return archive.extract(e.path, `${dir}/${name}`, {
    onProgress: (p) => report(t('docs.extractProgress', { name: e.name, files: p.files, pct: p.size ? Math.round(100 * p.pos / p.size) : 0 })),
  }).then((r) => {
    bump();
    report(r.skipped ? t('docs.extractedSkipped', { name, count: r.files, skipped: r.skipped }) : t('docs.extracted', { name, count: r.files }));
    return { dir: `${dir}/${name}`, ...r };
  }).catch((err) => {
    bump();
    report(t('docs.extractError', { name: e.name, error: err.message }));
  });
}

// "Compress": a .zip next to it (the item's name, or "Archive.zip" for several).
export function compress(paths, dir, report, t) {
  if (!paths.length) return Promise.resolve(null);
  const base = paths.length === 1 ? fs.basename(paths[0]) : t('docs.archiveName');
  const name = freeName(dir, `${base}.zip`);
  report(t('docs.compressing', { name }));
  return archive.create(paths, `${dir}/${name}`, {
    onProgress: (p) => report(t('docs.compressProgress', { name, files: p.files })),
  }).then((r) => { bump(); report(t('docs.compressed', { name, count: r.files })); return name; })
    .catch((err) => { bump(); report(t('docs.compressError', { name, error: err.message })); });
}
