// files_conflicts_test.mjs — Files asks when a name is taken where items are copied or moved (apps/files/conflicts.js,
// #263): which answers each conflict offers, Keep Both, Skip, Replace, Merge, "Do the same for all", Cancel, and what is
// never a conflict (Duplicate, a move into its own folder, two items of one operation with one name).
import { conflictChoices, planTransfer } from '../../apps/files/conflicts.js';
import { freeNameOf } from '../../apps/files/names.js';

let ok = 0, bad = 0;
const eq = (label, got, want) => {
  if (JSON.stringify(got) === JSON.stringify(want)) ok++;
  else { bad++; console.log(`FAIL ${label}: ${JSON.stringify(got)} != ${JSON.stringify(want)}`); }
};

// a made-up disk: path → 'dir' | 'file'
function disk(paths) {
  const kind = new Map(Object.entries(paths));
  const names = (dir) => [...kind.keys()].filter((p) => p.slice(0, p.lastIndexOf('/')) === dir).map((p) => p.slice(p.lastIndexOf('/') + 1));
  return {
    basename: (p) => p.slice(p.lastIndexOf('/') + 1),
    parent: (p) => p.slice(0, p.lastIndexOf('/')),
    names, isDir: (p) => kind.get(p) === 'dir',
    canReplace: (p) => !p.startsWith('/cloud/'),
    canMerge: (s, d) => !s.startsWith('/net/') && !d.startsWith('/net/'),
    free: (taken, n) => freeNameOf(taken, n),
  };
}
// the person's answers, in order; the conflicts asked are kept
function person(answers) {
  const asked = [];
  return { asked, ask: async (c) => { asked.push(c); const a = answers.shift(); return typeof a === 'string' ? { answer: a, all: false } : a; } };
}
const brief = (r) => r.items.map((i) => `${i.src}>${i.dst}${i.move ? ' move' : ''}${i.replace ? ' replace' : ''}`);

const D = disk({
  '/h/a': 'dir', '/h/a/x.txt': 'file', '/h/a/y.txt': 'file', '/h/a/Pics': 'dir', '/h/a/Pics/1.png': 'file', '/h/a/Pics/2.png': 'file', '/h/a/new.txt': 'file',
  '/h/b': 'dir', '/h/b/x.txt': 'file', '/h/b/y.txt': 'file', '/h/b/Pics': 'dir', '/h/b/Pics/1.png': 'file', '/h/b/Pics/old.png': 'file',
  '/h/c': 'dir', '/h/c/x.txt': 'file',
});

// the answers offered
eq('choices: two files', conflictChoices({ src: '/h/a/x.txt', dst: '/h/b/x.txt', srcDir: false, dstDir: false, move: false, canReplace: true, canMerge: true }), ['skip', 'keep', 'replace']);
eq('choices: a folder copied onto a folder', conflictChoices({ src: '/h/a/Pics', dst: '/h/b/Pics', srcDir: true, dstDir: true, move: false, canReplace: true, canMerge: true }), ['skip', 'keep', 'merge', 'replace']);
eq('choices: a folder moved onto a folder (no merge)', conflictChoices({ src: '/h/a/Pics', dst: '/h/b/Pics', srcDir: true, dstDir: true, move: true, canReplace: true, canMerge: true }), ['skip', 'keep', 'replace']);
eq('choices: a folder onto a file (no merge)', conflictChoices({ src: '/h/a/Pics', dst: '/h/b/Pics', srcDir: true, dstDir: false, move: false, canReplace: true, canMerge: true }), ['skip', 'keep', 'replace']);
eq('choices: where the Trash would delete (no replace)', conflictChoices({ src: '/h/a/x.txt', dst: '/cloud/x.txt', srcDir: false, dstDir: false, move: false, canReplace: false, canMerge: true }), ['skip', 'keep']);
eq('choices: the item there holds what comes (no replace)', conflictChoices({ src: '/h/x/x', dst: '/h/x', srcDir: true, dstDir: true, move: true, canReplace: true, canMerge: true }), ['skip', 'keep']);
eq('choices: what comes holds the item there (no replace, no merge)', conflictChoices({ src: '/h/a', dst: '/h/a/q/a', srcDir: true, dstDir: true, move: false, canReplace: true, canMerge: true }), ['skip', 'keep']);

const run = async (label, args, answers, want) => {
  const p = person(answers);
  const r = await planTransfer({ env: D, ask: p.ask, ...args });
  eq(`${label}: items`, brief(r), want.items);
  eq(`${label}: asked`, p.asked.map((c) => `${c.name}:${c.choices.join(',')}${c.more ? ' more' : ''}`), want.asked);
  if (want.cancelled !== undefined) eq(`${label}: cancelled`, r.cancelled, want.cancelled);
  if (want.errors) eq(`${label}: errors`, r.errors, want.errors);
  return r;
};

await run('no conflict', { paths: ['/h/a/new.txt'], destDir: '/h/b', move: false }, [], { items: ['/h/a/new.txt>/h/b/new.txt'], asked: [] });
await run('keep both', { paths: ['/h/a/x.txt'], destDir: '/h/b', move: false }, ['keep'], { items: ['/h/a/x.txt>/h/b/x 2.txt'], asked: ['x.txt:skip,keep,replace'] });
await run('skip', { paths: ['/h/a/x.txt', '/h/a/new.txt'], destDir: '/h/b', move: true }, ['skip'], { items: ['/h/a/new.txt>/h/b/new.txt move'], asked: ['x.txt:skip,keep,replace'] });
await run('replace', { paths: ['/h/a/x.txt'], destDir: '/h/b', move: true }, ['replace'], { items: ['/h/a/x.txt>/h/b/x.txt move replace'], asked: ['x.txt:skip,keep,replace'] });
await run('one answer each', { paths: ['/h/a/x.txt', '/h/a/y.txt'], destDir: '/h/b', move: false }, ['replace', 'keep'],
  { items: ['/h/a/x.txt>/h/b/x.txt replace', '/h/a/y.txt>/h/b/y 2.txt'], asked: ['x.txt:skip,keep,replace more', 'y.txt:skip,keep,replace'] });
await run('do the same for all', { paths: ['/h/a/x.txt', '/h/a/y.txt', '/h/a/Pics'], destDir: '/h/b', move: false }, [{ answer: 'replace', all: true }],
  { items: ['/h/a/x.txt>/h/b/x.txt replace', '/h/a/y.txt>/h/b/y.txt replace', '/h/a/Pics>/h/b/Pics replace'], asked: ['x.txt:skip,keep,replace more'] });
// "the same for all" with Merge: files still asked (Merge isn't theirs); folders merged
await run('the same for all, merge', { paths: ['/h/a/Pics', '/h/a/x.txt'], destDir: '/h/b', move: false }, [{ answer: 'merge', all: true }, 'skip', 'keep'],
  { items: ['/h/a/Pics/2.png>/h/b/Pics/2.png', '/h/a/x.txt>/h/b/x 2.txt'], asked: ['Pics:skip,keep,merge,replace more', '1.png:skip,keep,replace more', 'x.txt:skip,keep,replace'] });
await run('merge, inner replace', { paths: ['/h/a/Pics'], destDir: '/h/b', move: false }, ['merge', 'replace'],
  { items: ['/h/a/Pics/1.png>/h/b/Pics/1.png replace', '/h/a/Pics/2.png>/h/b/Pics/2.png'], asked: ['Pics:skip,keep,merge,replace', '1.png:skip,keep,replace more'] });
await run('cancel: nothing at all', { paths: ['/h/a/new.txt', '/h/a/x.txt', '/h/a/y.txt'], destDir: '/h/b', move: true }, ['keep', 'cancel'],
  { items: [], asked: ['x.txt:skip,keep,replace more', 'y.txt:skip,keep,replace'], cancelled: true });
await run('no answer is cancel', { paths: ['/h/a/x.txt'], destDir: '/h/b', move: false }, [null], { items: [], asked: ['x.txt:skip,keep,replace'], cancelled: true });
await run('an answer not offered is cancel', { paths: ['/h/a/x.txt'], destDir: '/h/b', move: false }, ['merge'], { items: [], asked: ['x.txt:skip,keep,replace'], cancelled: true });
// never conflicts
await run('duplicate (a copy into its own folder)', { paths: ['/h/a/x.txt'], destDir: '/h/a', move: false }, [], { items: ['/h/a/x.txt>/h/a/x 2.txt'], asked: [] });
await run('a move into its own folder: nothing', { paths: ['/h/a/x.txt'], destDir: '/h/a', move: true }, [], { items: [], asked: [] });
await run('a folder into itself: refused', { paths: ['/h/a'], destDir: '/h/a/Pics', move: true }, [], { items: [], asked: [], errors: ['a'] });
await run('two items of one operation, one name', { paths: ['/h/a/new.txt', '/h/c/new.txt'].map((p) => p), destDir: '/h/b', move: false }, [],
  { items: ['/h/a/new.txt>/h/b/new.txt', '/h/c/new.txt>/h/b/new 2.txt'], asked: [] });
await run('two of one name over one there: asked once', { paths: ['/h/a/x.txt', '/h/c/x.txt'], destDir: '/h/b', move: false }, ['replace'],
  { items: ['/h/a/x.txt>/h/b/x.txt replace', '/h/c/x.txt>/h/b/x 2.txt'], asked: ['x.txt:skip,keep,replace'] });
// a slow folder: the names the caller knows, no merge with it
await run('known names of a slow folder', { paths: ['/h/a/Pics'], destDir: '/net/s', move: false, known: ['Pics'] }, ['keep'],
  { items: ['/h/a/Pics>/net/s/Pics 2'], asked: ['Pics:skip,keep,replace'] });

console.log(`files-conflicts: ${ok} ok, ${bad} failed`);
process.exit(bad ? 1 : 0);
