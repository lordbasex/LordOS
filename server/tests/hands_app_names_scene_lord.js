// hands_app_names_scene_lord.js — imported first by tests/hands_app_names_scene.mjs, after the Terminal's own stub
// (tests/terminal_skin_scene_lord.js: lord.term with made-up sessions): Files gets a small made-up home folder. Every
// other native namespace stays as tests/menubar_test.mjs leaves it (absent: the SDK takes its "not available" path).
import './terminal_skin_scene_lord.js';

const home = '/home/test';
const DIRS = {
  [home]: [{ name: 'Documents', dir: true }, { name: 'report.txt', dir: false, size: 12 }],
  [`${home}/Documents`]: [{ name: 'inside.txt', dir: false, size: 3 }],
};
globalThis.lord.fs = new Proxy({
  home: () => home,
  list: (p) => (DIRS[p] || []).map((e) => ({ ...e, mtime: 1700000000, mode: e.dir ? 0o755 : 0o644 })),
  stat: (p) => (DIRS[p] ? { dir: true, mtime: 1700000000, size: 0 } : null),
  exists: (p) => !!DIRS[p],
}, { get: (o, k) => (k in o ? o[k] : () => undefined) });
globalThis.lord.getLayout = () => [0, 0, 900, 600];
// what an app reads of the computer while it draws its first screen
const fsApi = globalThis.lord.fs;
globalThis.lord.fs = new Proxy({ volumes: () => [], userDirs: () => ({ documents: `${home}/Documents` }) }, { get: (o, k) => (k in o ? o[k] : fsApi[k]) });
const info = globalThis.lord.system.info;
globalThis.lord.system = { ...globalThis.lord.system, info: () => ({ ...info(), cpu: 'Test CPU', hostname: 'test', kernel: '6.12', os: 'LordOS', arch: 'x86_64' }) };
globalThis.lord.themes = new Proxy({ list: () => [{ id: 'default', name: 'Flow', current: true }] }, { get: (o, k) => (k in o ? o[k] : () => undefined) });
globalThis.lord.time = new Proxy({ zone: () => 'UTC', zoneOffset: (zone) => ({ offset: zone === 'Asia/Tokyo' ? 32400 : 3600, abbr: zone === 'Asia/Tokyo' ? 'JST' : 'CET' }) }, { get: (o, k) => (k in o ? o[k] : () => undefined) });
