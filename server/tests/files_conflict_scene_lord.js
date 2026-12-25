// files_conflict_scene_lord.js — imported first by tests/files_conflict_scene.mjs: lord.fs over menubar_test.mjs's stub
// lord, with a home folder holding a.txt, b.txt and Dest/ (which holds an a.txt and a b.txt of its own). The copies,
// moves and trashings Files asks lord-server for are recorded.
const HOME = '/home/test';
export const fsCalls = [];
const tree = {
  [HOME]: [{ name: 'Dest', dir: true }, { name: 'a.txt', dir: false }, { name: 'b.txt', dir: false }],
  [`${HOME}/Dest`]: [{ name: 'a.txt', dir: false }, { name: 'b.txt', dir: false }],
};
const entry = (e) => ({ size: 10, mtime: 1700000000, ...e });
const api = {
  home: () => HOME,
  statAsync: undefined, trashAsync: undefined, mkdirAsync: undefined, renameAsync: undefined, restoreAsync: undefined,        // no workers here: sdk/fs.js asks stat instead
  list: (p) => (tree[p] || []).map(entry),
  stat: (p) => {
    if (p === HOME || tree[p]) return { name: p.split('/').pop(), path: p, dir: true, size: 0, mtime: 0 };
    const at = p.slice(0, p.lastIndexOf('/')), name = p.slice(p.lastIndexOf('/') + 1);
    const e = (tree[at] || []).find((x) => x.name === name);
    if (!e) throw new Error('ENOENT');
    return { ...entry(e), path: p };
  },
  copy: (from, to, move) => { fsCalls.push(`${move ? 'move' : 'copy'} ${from} ${to}`); return fsCalls.length; },
  trash: (p) => { fsCalls.push(`trash ${p}`); return true; },
  isRemote: () => false,
  volumes: () => [], mounts: () => [{ path: '/', remote: false }], recent: () => [], trashList: () => [], jobs: () => [],
  free: () => ({ free: 1e11, total: 2e11 }),
};
globalThis.lord.getLayout = () => [0, 0, 1100, 700];
globalThis.lord.fs = new Proxy(api, { get: (o, k) => (k in o ? o[k] : () => undefined) });
