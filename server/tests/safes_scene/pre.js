// pre.js — goes before the theme bundle in tests/app_scene_headless.sh safes_scene (a test tool, never shipped). Besides
// which text each node shows (as in files_sidebar_headless_scene), it plays what a headless server lacks: this computer's
// keyboard (lord.secret: fields that hold a count and no text), lord-vault (one item, a safe's password) and Passwords
// drawn inside the desktop. The protected fill is off, so the pictures show the sheets: every key and name is made up.
(function () {
  const texts = new Map(), parent = new Map();
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  { const real = lord.createNode; lord.createNode = (...a) => { const id = real(...a); texts.delete(id); parent.delete(id); return id; }; }
  wrap('setText', (id, s) => texts.set(id, String(s).replace(/\u200f/g, '')));
  wrap('appendChild', (p, c) => parent.set(c, p));
  wrap('insertBefore', (p, c) => parent.set(c, p));
  wrap('destroy', (id) => { texts.delete(id); parent.delete(id); });
  wrap('removeChild', (p, c) => { if (parent.get(c) === p) parent.delete(c); });
  { const real = lord.setProp; lord.setProp = (id, k, v) => (k === 'protected' ? undefined : real(id, k, v)); }

  const fields = new Map();
  let next = 1, keys = 0;
  const tell = (h, what) => globalThis.__lordSecret(h, what, fields.get(h) || 0);
  lord.secret = {
    add: () => { fields.set(next, 0); return next++; }, open: () => 0,
    focus: (h) => { keys = h && fields.has(h) ? h : 0; return !h || fields.has(h); },
    close: (h) => { if (keys === h) keys = 0; return fields.delete(h); },
    chars: (h) => fields.get(h) || 0, same: (a, b) => a !== b && fields.has(a) && fields.has(b) && fields.get(a) === fields.get(b),
    check: (h, rule) => (rule === 'strength' && fields.get(h) ? { score: Math.min(4, Math.floor(fields.get(h) / 4)), bits: fields.get(h) * 5, common: false } : null),
    paste: () => false, caps: () => false, usable: () => !globalThis.SCENE_NO_KEYBOARD,
  };
  // the keyboard: n characters into the field that has the keys, or a key of its own ('tab', 'submit', 'cancel')
  const type = (n) => { if (!keys) return false; for (let i = 0; i < n; i++) { fields.set(keys, fields.get(keys) + 1); tell(keys, 'change'); } return true; };
  const word = (what) => { const h = keys; if (h) tell(h, what); return !!h; };

  // made-up sizes: Papers.safe takes 7.1 GB of up to 100, on a disk with room; Keys.safe, 1.9 of 20 on one with 6 GB left. Never this computer's
  const GB = 1024 ** 3, SIZE = { 'Papers.safe': [100 * GB, 7.1 * GB], 'Keys.safe': [20 * GB, 1.9 * GB] };
  const of = (name) => SIZE[String(name).split('/').pop()], big = (e) => (of(e.name) ? { ...e, size: of(e.name)[0], disk: of(e.name)[1] } : e);
  globalThis.__sceneFree = (p) => (/\/Papers(\/|$)/.test(p) ? { total: 97.9 * GB, free: 91 * GB } : /\/Keys(\/|$)/.test(p) ? { total: 19.5 * GB, free: 1.2 * GB } : { total: 500 * GB, free: globalThis.__sceneLow ? 6 * GB : 212 * GB });
  { const real = lord.fs.stat; lord.fs.stat = (p) => big(real(p)); }
  { const real = lord.fs.list; lord.fs.list = (p) => real(p).map(big); }
  lord.fs.free = (p) => globalThis.__sceneFree(p);
  lord.fs.freeAsync = undefined; lord.fs.statAsync = undefined; lord.fs.listAsync = undefined;

  // no disk or name of the computer it runs on in the pictures
  lord.fs.volumes = () => [];
  lord.disks.list = () => [];
  { const real = lord.system.info; lord.system.info = () => ({ ...real(), hostname: 'lordos', user: 'alex' }); }
  const H = lord.fs.home();
  const item = { id: 'i1', cat: 'safe', title: 'Keys', sub: `${H}/Documents/Keys.safe`, modified: 1766480000, created: 1766480000 };
  const said = [];
  let id = 0;
  const reply = (r) => {
    if (r.op === 'status') return { main: { exists: true, unlocked: true, slots: [{ type: 'password' }] }, login: { unlocked: true } };
    if (r.op === 'list') return r.v === 'login' ? { entries: [] } : { entries: [item, { id: 'i2', cat: 'internet', title: 'example.com', sub: 'alex', url: 'https://example.com', modified: 1766400000, created: 1766400000 }], meta: {}, cats: [], tags: [] };
    if (r.op === 'report') return { weak: [], reused: [], old: [] };
    if (r.op === 'get') return { entry: { ...item, f: [{ k: 'password', t: 'hidden', has: true }, { k: 'safe_file', t: 'text', v: item.sub }], hist: [] } };
    return {};
  };
  lord.vault = { available: () => true, pending: () => 0, promptDone: () => true, request: (json) => { const r = JSON.parse(json); said.push({ id: ++id, kind: 'rep', data: reply(r) }); return id; },
    poll: () => (said.length ? JSON.stringify(said.splice(0)) : '[]') };
  lord.apps.launchPackage = () => false;
  globalThis.__appScene = { texts, parent, type, word };
})();
