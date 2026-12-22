// files_tabscroll_scene_lord.js — imported first by tests/files_tabscroll_scene.mjs: the sidebar scene's lord.fs, with
// files in Documents and Images, and a layout where the scrolled content of a view (the box with translateY) is 5000 px
// high in a 700 px view, so a folder's list can be scrolled.
import { calls, kids } from './files_sidebar_scene_lord.js';
const HOME = '/home/test';
const L = globalThis.lord;
const { styles } = globalThis.__lordTest;
const files = (n) => Array.from({ length: n }, (_, i) => ({ name: `file${String(i).padStart(3, '0')}.txt`, dir: false, size: 10, mtime: 1700000000 }));
const fsApi = L.fs;
const list = fsApi.list;
const full = (p) => p === `${HOME}/Documents` || p === `${HOME}/Images`;
let seq = 5000;
const own = {
  list: (p) => (full(p) ? files(40) : list(p)),
  // the workers' listing (big folders, 0.8.10.2): the same files, answered at once
  listAsync: (p, ...rest) => {
    if (!full(p)) return fsApi.listAsync(p, ...rest);
    const req = ++seq;
    setTimeout(() => globalThis.__lordFsReply(req, { entries: files(40), complete: true }), 0);
    return req;
  },
};
L.fs = new Proxy({}, { get: (o, k) => (k in own ? own[k] : fsApi[k]) });
L.getLayout = (id) => [0, 0, 1100, 'translateY' in (styles.get(id) || {}) ? 5000 : 700];
export { calls, kids };
