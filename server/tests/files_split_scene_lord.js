// files_split_scene_lord.js — imported first by tests/files_split_scene.mjs: lord.fs over menubar_test.mjs's stub lord,
// with a home folder holding Dest/, notes.txt and photo.png, and Dest/ holding inside.txt. The copies and moves Files
// asks lord-server for are recorded.
const HOME = '/home/test';
export const fsCalls = [];
const tree = {
  [HOME]: [{ name: 'Dest', dir: true }, { name: 'notes.txt', dir: false }, { name: 'photo.png', dir: false }],
  [`${HOME}/Dest`]: [{ name: 'inside.txt', dir: false }],
};
const entry = (e) => ({ size: 10, mtime: 1700000000, ...e });
const api = {
  home: () => HOME,
  list: (p) => (tree[p] || []).map(entry),
  stat: (p) => {
    if (p === HOME || tree[p]) return { name: p.split('/').pop(), path: p, dir: true, size: 0, mtime: 0, writable: true };
    const at = p.slice(0, p.lastIndexOf('/')), name = p.slice(p.lastIndexOf('/') + 1);
    const e = (tree[at] || []).find((x) => x.name === name);
    if (!e) throw new Error('ENOENT');
    return { ...entry(e), path: p };
  },
  copy: (from, to, move) => { fsCalls.push(`${move ? 'move' : 'copy'} ${from} ${to}`); return fsCalls.length; },
  isRemote: () => false,
  volumes: () => [], mounts: () => [], recent: () => [], trashList: () => [], jobs: () => [],
  free: () => ({ free: 1e11, total: 2e11 }),
};
globalThis.lord.getLayout = () => [0, 0, 1100, 700];
globalThis.lord.fs = new Proxy(api, { get: (o, k) => (k in o ? o[k] : () => undefined) });
