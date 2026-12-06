// fileconflicts.js (apps/files/conflicts.js before the desktop icons, which share it through sdk/fileops.js) — what Files does when an item it copies or moves has the name of one already in the folder (#263): it
// asks, as macOS does, instead of always giving the new one a free name. Pure logic, with no lord.* calls: tests in
// server/tests/files_conflicts_test.mjs.
//
// The answers: Keep Both (the new item gets a free name, "photo 2.png": what Files always did, and the default),
// Skip, Replace (the item there goes to the Trash first, never deleted) and, for a folder copied onto a folder, Merge
// (what the new folder holds goes into the one there, asking again for each name both have). "Do the same for all"
// answers the rest of the operation's conflicts the same way where that answer is offered. Cancel stops the whole
// operation before anything is copied: every answer is collected first, then the copies start.
//
// Not a conflict: a copy into its own folder (Duplicate: a free name, as before), a move into its own folder (nothing to
// do), and a name taken by another item of the same operation (it gets a free name).

// the answers a conflict offers, in the order the dialog draws them after Cancel
export function conflictChoices({ src, dst, srcDir, dstDir, move, canReplace, canMerge }) {
  const holds = src.startsWith(`${dst}/`);            // the item there holds what comes: replacing it would trash it
  const within = dst.startsWith(`${src}/`);           // what comes holds the item there
  const out = ['skip', 'keep'];
  if (srcDir && dstDir && !move && !holds && !within && canMerge) out.push('merge');
  if (!holds && !within && canReplace) out.push('replace');
  return out;
}

// env: { basename(p), parent(p), names(dir) → [names] in the folder now, isDir(p), canReplace(p), canMerge(src, dst),
//        free(taken: Set, name) → a free name }
// ask(conflict) → Promise<{ answer: 'keep' | 'skip' | 'replace' | 'merge' | 'cancel', all }>, conflict being
//   { src, dst, name, dir, srcDir, dstDir, choices, more } (more: other conflicts wait after this one)
// known: the names in destDir when the caller has them (a slow folder's listing)
// → { items: [{ src, dst, move, replace }], errors: [names], cancelled }
export async function planTransfer({ paths, destDir, move, known, env, ask, maxDepth = 64 }) {
  const items = [];
  const errors = [];
  let all = null;                                     // the answer "Do the same for all" keeps
  let cancelled = false;

  async function into(list, dir, depth) {
    const existing = new Set(depth === 0 && known ? known : env.names(dir));
    const planned = new Set();                        // names this operation gives in dir: never asked about
    const steps = [];
    for (const p of list) {
      const name = env.basename(p);
      if (depth === 0 && move && env.parent(p) === dir) continue;                     // already there
      if (depth === 0 && move && (dir === p || dir.startsWith(`${p}/`))) { errors.push(name); continue; }
      const dup = !move && env.parent(p) === dir;                                     // Duplicate
      steps.push({ src: p, name, clash: !dup && existing.has(name) && !planned.has(name) });
      if (!dup) planned.add(name);
    }
    const clashes = steps.filter((s) => s.clash).length;
    let seen = 0;
    for (const s of steps) {
      if (cancelled) return;
      const at = `${dir}/${s.name}`;
      if (!s.clash) {
        const target = existing.has(s.name) || (!move && env.parent(s.src) === dir) ? env.free(existing, s.name) : s.name;
        existing.add(target);
        items.push({ src: s.src, dst: `${dir}/${target}`, move, replace: false });
        continue;
      }
      seen++;
      const srcDir = !!env.isDir(s.src), dstDir = !!env.isDir(at);
      const choices = conflictChoices({ src: s.src, dst: at, srcDir, dstDir, move, canReplace: env.canReplace(at), canMerge: depth < maxDepth && env.canMerge(s.src, at) });
      let answer = all && choices.includes(all) ? all : null;
      if (!answer) {
        const r = await ask({ src: s.src, dst: at, name: s.name, dir, srcDir, dstDir, choices, more: seen < clashes || depth > 0 });
        answer = r && (r.answer === 'cancel' || choices.includes(r.answer)) ? r.answer : 'cancel';
        if (r && r.all && answer !== 'cancel') all = answer;
      }
      if (answer === 'cancel') { cancelled = true; return; }
      if (answer === 'skip') continue;
      if (answer === 'keep') {
        const target = env.free(existing, s.name);
        existing.add(target);
        items.push({ src: s.src, dst: `${dir}/${target}`, move, replace: false });
      } else if (answer === 'replace') {
        items.push({ src: s.src, dst: at, move, replace: true });
      } else if (answer === 'merge') {
        await into(env.names(s.src).map((n) => `${s.src}/${n}`), at, depth + 1);
      }
    }
  }

  await into(paths, destDir, 0);
  return cancelled ? { items: [], errors, cancelled: true } : { items, errors, cancelled: false };
}
