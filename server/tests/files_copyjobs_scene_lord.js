// files_copyjobs_scene_lord.js — imported first by tests/files_copyjobs_scene.mjs: a small disk in memory behind lord.fs over
// menubar_test.mjs's stub lord (a home folder with a.txt, b.txt, Dest/ and Stick/, where another disk is mounted), with a
// Trash, and copies that run until the scene ends them (hold). Every call that changes the disk is recorded.
const HOME = '/home/test';
export const fsCalls = [];
export const disk = new Map([[HOME, { dir: true, btime: 1 }], [`${HOME}/Dest`, { dir: true, btime: 2 }],
  [`${HOME}/Stick`, { dir: true, btime: 5 }], [`${HOME}/a.txt`, { dir: false, btime: 3 }], [`${HOME}/b.txt`, { dir: false, btime: 4 }]]);
export const trash = new Map();          // id → { original, moved: [[path, item]] }
let btime = 100, nextTrash = 1, nextJob = 1;
export const jobs = [];
export const hold = { on: false };
const parentOf = (p) => p.slice(0, p.lastIndexOf('/')) || '/';
const nameOf = (p) => p.slice(p.lastIndexOf('/') + 1);
const fail = (code) => Object.assign(new Error(code), { code });
const moveTree = (from, to) => {
  for (const [q, v] of [...disk]) if (q === from || q.startsWith(`${from}/`)) { disk.delete(q); disk.set(to + q.slice(from.length), v); }
};
export const addFile = (p) => disk.set(p, { dir: false, btime: btime++ });
const api = {
  home: () => HOME,
  statAsync: undefined, trashAsync: undefined, mkdirAsync: undefined, renameAsync: undefined, restoreAsync: undefined,        // no workers here: sdk/fs.js asks stat instead
  list: (p) => [...disk].filter(([q]) => q !== p && parentOf(q) === p).map(([q, v]) => ({ name: nameOf(q), dir: v.dir, size: 10, mtime: 1700000000 })),
  stat: (p) => { const v = disk.get(p); if (!v) throw fail('fs.notFound'); return { name: nameOf(p), path: p, dir: v.dir, size: 10, mtime: 1700000000, btime: v.btime }; },
  rename: (a, b) => {
    if (!disk.has(a)) throw fail('fs.notFound');
    if (disk.has(b)) throw fail('fs.exists');
    fsCalls.push(`rename ${a} ${b}`);
    moveTree(a, b);
    return true;
  },
  mkdir: (p) => { if (disk.has(p)) throw fail('fs.exists'); fsCalls.push(`mkdir ${p}`); disk.set(p, { dir: true, btime: btime++ }); return true; },
  copy: (from, to, move) => {
    if (disk.has(to)) throw fail('fs.exists');
    fsCalls.push(`${move ? 'move' : 'copy'} ${from} ${to}`);
    if (hold.on) { const id = nextJob++; jobs.push({ id, src: from, dst: to, move: !!move, done: false, failed: false, cancelling: false, error: '', bytes: 0, total: 0, files: 1 }); return id; }
    if (move) moveTree(from, to); else disk.set(to, { dir: false, btime: btime++ });
    const id = nextJob++;
    jobs.push({ id, src: from, dst: to, move: !!move, done: true, failed: false, error: '', bytes: 10, total: 10, files: 1 });
    return id;
  },
  jobs: () => jobs.map((j) => ({ ...j })),
  jobCancel: (id) => { fsCalls.push(`cancel ${id}`); },       // lord-server's own flag comes later: the bar mustn't wait for it
  jobForget: (id) => { const i = jobs.findIndex((j) => j.id === id); if (i >= 0) jobs.splice(i, 1); },
  trash: (p) => {
    if (!disk.has(p)) throw fail('fs.notFound');
    fsCalls.push(`trash ${p}`);
    const id = `${HOME}/.local/share/Trash/files/${nameOf(p)}.${nextTrash++}`;
    const moved = [...disk].filter(([q]) => q === p || q.startsWith(`${p}/`));
    for (const [q] of moved) disk.delete(q);
    const d = new Date(), z = (n) => String(n).padStart(2, '0');     // local time, whole seconds (fsops.c)
    trash.set(id, { original: p, moved, deleted: `${d.getFullYear()}-${z(d.getMonth() + 1)}-${z(d.getDate())}T${z(d.getHours())}:${z(d.getMinutes())}:${z(d.getSeconds())}` });
    return true;
  },
  trashList: () => [...trash].map(([id, t]) => ({ id, name: nameOf(id), original: t.original, deleted: t.deleted, dir: false, size: 10 })),
  restore: (id) => {
    const t = trash.get(id);
    if (!t) throw fail('fs.notInTrash');
    if (disk.has(t.original)) throw fail('fs.trashRestoreExists');
    fsCalls.push(`restore ${t.original}`);
    for (const [q, v] of t.moved) disk.set(q, v);
    trash.delete(id);
    return true;
  },
  isRemote: () => false,
  volumes: () => [], mounts: () => [{ path: '/', remote: false }, { path: `${HOME}/Stick`, remote: false }], recent: () => [],
  free: () => ({ free: 1e11, total: 2e11 }),
};
globalThis.lord.getLayout = () => [0, 0, 1100, 700];
globalThis.lord.fs = new Proxy(api, { get: (o, k) => (k in o ? o[k] : () => undefined) });
