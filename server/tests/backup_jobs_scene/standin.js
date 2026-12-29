// standin.js — backup_jobs_scene in a headless lord-server: lord.backup, the disks and the home folder are made up
// (../backup_jobs_scene_standin.mjs), before the desktop loads. Nothing of the person who runs it is listed or read.
import cases from '../fixtures/backup-status-jobs.json';
import { makeBackup, HOME_TREE, SIZES, VOLUMES, DISKS } from '../backup_jobs_scene_standin.mjs';

export function installSafeStandin() {
  const files = Object.fromEntries(Object.entries(HOME_TREE).map(([k, l]) => [k, l.filter((e) => !e.name.startsWith('.'))]));
  const b = makeBackup(cases, 'one', { now: Date.now() / 1000, files, push: (st) => globalThis.__lordBackup?.(st) });
  lord.backup = b.api;
  const home = lord.fs.home();
  const rel = (p) => (p === home ? '' : p.startsWith(`${home}/`) ? p.slice(home.length + 1) : null);
  const list = (p) => (HOME_TREE[rel(p)] || b.out.list[p] || (p.startsWith('/media/ana') ? [{ name: 'Old backups', dir: true, size: 0, mtime: 1798300000 }] : [])).map((e) => ({ ...e, mtime: e.mtime * 1000 }));
  // what is outside the home, by its whole path (the driver's set `outside`)
  const out = b.out = { list: {}, size: {} };
  Object.assign(b, { tree: HOME_TREE, sizes: SIZES, disks: DISKS, volumes: VOLUMES, files });
  let n = 9e8;
  const later = (v, ms) => { const id = ++n; setTimeout(() => globalThis.__lordFsReply(id, v), ms); return id; };
  const real = { read: lord.fs.read, stat: lord.fs.stat };
  Object.assign(lord.fs, {
    list, volumes: () => VOLUMES.map((v) => ({ ...v })), mounts: () => VOLUMES.map((v) => ({ path: v.path, fs: v.fs })), recent: () => [],
    free: () => ({ total: 1e12, free: 3e11 }), freeAsync: () => later({ total: 1e12, free: 3e11 }, 5),
    listAsync: (p) => later({ entries: list(p) }, 20), statAsync: (p) => later({ stat: { dir: !/\.\w+$/.test(p), size: 0, mtime: 0, writable: true } }, 5),
    stat: (p) => (p === home || rel(p) === null ? { dir: true, size: 0, mtime: 0, writable: true } : real.stat(p)),
    duAsync: (p) => { const s = SIZES[rel(p)] || b.out.size[p]; return later({ size: s ? s[0] : 1e6, complete: s ? s[1] : true }, 30); }, du: () => ({ size: 1e6, complete: true }),
  });
  lord.disks = { ...(lord.disks || {}), list: () => JSON.parse(JSON.stringify(DISKS)), watch: () => {}, tools: () => ({}) };
  globalThis.__appScene.b = b;
}
