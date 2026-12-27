// files_selection_scene_lord.js — imported first by tests/files_selection_scene.mjs: a small disk in memory behind lord.fs
// over menubar_test.mjs's stub lord: the home folder with Docs/, Soft/ (one.txt … four.txt), Videos/ and zeta.txt. What
// goes to the Trash is recorded, as is every copy.
const HOME = '/home/test';
export const fsCalls = [];
const files = (dir, ...names) => names.map((n) => [`${dir}/${n}`, false]);
const START = [[HOME, true], [`${HOME}/Docs`, true], ...files(`${HOME}/Docs`, 'd1.txt', 'd2.txt'), [`${HOME}/Soft`, true],
  ...files(`${HOME}/Soft`, '1one.txt', '2two.txt', '3three.txt', '4four.txt'), [`${HOME}/Videos`, true], [`${HOME}/zeta.txt`, false]];
const disk = new Map(START);
export const resetDisk = () => { disk.clear(); for (const [p, d] of START) disk.set(p, d); fsCalls.length = 0; };
export const addFile = (p) => disk.set(p, false);
const parentOf = (p) => p.slice(0, p.lastIndexOf('/')) || '/';
const nameOf = (p) => p.slice(p.lastIndexOf('/') + 1);
const fail = (code) => Object.assign(new Error(code), { code });
let lists = [];
export const listed = () => { const l = lists; lists = []; return l; };
const api = {
  home: () => HOME,
  statAsync: undefined,
  list: (p) => { lists.push(p); return [...disk].filter(([q]) => q !== p && parentOf(q) === p).map(([q, dir]) => ({ name: nameOf(q), dir, size: 10, mtime: 1700000000000 })); },
  stat: (p) => { if (!disk.has(p)) throw fail('fs.notFound'); return { name: nameOf(p), path: p, dir: disk.get(p), size: 10, mtime: 1700000000000, writable: true }; },
  trash: (p) => {
    if (!disk.has(p)) throw fail('fs.notFound');
    fsCalls.push(`trash ${p.slice(HOME.length + 1)}`);
    for (const q of [...disk.keys()]) if (q === p || q.startsWith(`${p}/`)) disk.delete(q);
    return true;
  },
  copy: (from, to, move) => { fsCalls.push(`${move ? 'move' : 'copy'} ${from.slice(HOME.length + 1)}`); return fsCalls.length; },
  isRemote: () => false,
  volumes: () => [], mounts: () => [], recent: () => [], trashList: () => [], jobs: () => [],
  free: () => ({ free: 1e11, total: 2e11 }),
};
globalThis.lord.getLayout = () => [0, 0, 1100, 700];
globalThis.lord.fs = new Proxy(api, { get: (o, k) => (k in o ? o[k] : () => undefined) });
