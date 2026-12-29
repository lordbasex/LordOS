// lostfound.js — a safe is an ext4 volume of its own, and at its top there is the folder that ext4 keeps for its repairs: lost+found, root's,
// which nobody else can open. Files shows it only with the hidden items. Only there and only that one: on another disk it is as it
// always was, and a folder of the person's own with that name, in a safe or out of it, is always shown.
import { fs, safeModel } from '@lordos/sdk';

const NAME = 'lost+found';
const found = (list) => list.find((e) => e.name === NAME && e.dir && !e.link);

// the folder is the top of an open safe. safes: path → state (sdk safe.js)
export const isSafeTop = (safes, dir) => Object.values(safes || {}).some((s) => safeModel.isOpenState(s) && !!s.mount && s.mount === dir);

// Whose it is, noted on the entry (e.roots) once for each listing: a listing doesn't say it. One that can't be asked is shown.
export async function noteRoots(list) {
  const e = found(list);
  if (e) try { e.roots = (await fs.statAsync(e.path)).user === 'root'; } catch (err) { /* gone since, or not to be asked */ }
  return list;
}
export function noteRootsNow(list) {
  const e = found(list);
  if (e) try { e.roots = fs.stat(e.path).user === 'root'; } catch (err) { /* the same */ }
  return list;
}

// not shown unless the hidden items are: a name that starts with a dot (46), and that folder at the top of a safe
export const isHidden = (e, top) => e.name.charCodeAt(0) === 46 || (top && e.roots === true && e.name === NAME);
