// files_sidebar_scene_lord.js — imported first by tests/files_sidebar_scene.mjs: lord.fs over menubar_test.mjs's stub
// lord, with a home folder holding the user folders (French names from user-dirs.dirs, as in GitHub #303's report), a
// folder of the person's and two items in the Trash.
const HOME = '/home/test';
const dirs = ['Bureau', 'Documents', 'Téléchargements', 'Images', 'Musique', 'Vidéos', 'Modèles', 'Public', 'Projets', 'Machines'];
const conf = 'XDG_DESKTOP_DIR="$HOME/Bureau"\nXDG_DOCUMENTS_DIR="$HOME/Documents"\nXDG_DOWNLOAD_DIR="$HOME/Téléchargements"\n'
  + 'XDG_PICTURES_DIR="$HOME/Images"\nXDG_MUSIC_DIR="$HOME/Musique"\nXDG_VIDEOS_DIR="$HOME/Vidéos"\nXDG_TEMPLATES_DIR="$HOME/Modèles"\nXDG_PUBLICSHARE_DIR="$HOME/Public"\n';
export const calls = [];
const api = {
  home: () => HOME,
  list: (p) => (p === HOME ? dirs.map((name) => ({ name, dir: true, size: 0, mtime: 1700000000 })) : []),
  read: (p) => { if (p === '.config/user-dirs.dirs' || p === `${HOME}/.config/user-dirs.dirs`) return conf; throw new Error('ENOENT'); },
  stat: (p) => {
    if (p === HOME) return { name: 'test', path: p, dir: true, size: 0, mtime: 0 };
    const name = p.slice(HOME.length + 1);
    if (dirs.includes(name)) return { name, path: p, dir: true, size: 0, mtime: 0 };
    throw new Error('ENOENT');
  },
  volumes: () => [], mounts: () => [], recent: () => [], jobs: () => [],
  trashList: () => { calls.push('trashList'); return [{ id: 't1', name: 'a.txt', original: `${HOME}/a.txt`, deleted: '2026-11-30T10:00:00', dir: false, size: 10 }]; },
  // the menu counts without trashList (#291): the workers' listing and du, here answered at once
  listAsync: (p) => { calls.push(`listAsync:${p}`); const req = calls.length; setTimeout(() => globalThis.__lordFsReply(req, { entries: [{ name: 'a.txt' }, { name: 'b' }] }), 0); return req; },
  duAsync: (p) => { calls.push(`duAsync:${p}`); const req = 1000 + calls.length; setTimeout(() => globalThis.__lordFsReply(req, { size: 2048, files: 3, dirs: 1, complete: true }), 0); return req; },
  trashFullAsync: () => { const req = 2000 + calls.length; setTimeout(() => globalThis.__lordFsReply(req, { full: true }), 0); return req; },
  free: () => ({ free: 1e11, total: 2e11 }),
};
globalThis.lord.getLayout = () => [0, 0, 1100, 700];
globalThis.lord.fs = new Proxy(api, { get: (o, k) => (k in o ? o[k] : () => undefined) });
// each node's children in order (menubar_test.mjs's stub keeps only parents): a reorder moves rows with insertBefore
export const kids = new Map();
const L = globalThis.lord;
const take = (c) => { for (const list of kids.values()) { const i = list.indexOf(c); if (i >= 0) list.splice(i, 1); } };
const app = L.appendChild, ins = L.insertBefore;
L.appendChild = (p, c) => { take(c); if (!kids.has(p)) kids.set(p, []); kids.get(p).push(c); return app(p, c); };
L.insertBefore = (p, c, b) => { take(c); if (!kids.has(p)) kids.set(p, []); const l = kids.get(p); const i = l.indexOf(b); l.splice(i < 0 ? l.length : i, 0, c); return ins(p, c, b); };
