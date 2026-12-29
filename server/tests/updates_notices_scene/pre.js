// pre.js — goes before the theme bundle in tests/app_scene_headless.sh updates_notices_scene (a test tool, never shipped): a
// computer with no package list yet whose clock is wrong. pkg-update answers what the root helper answers there; nothing
// runs. The waits of twenty seconds or more are a hundred times shorter. No disk or account of this computer in the pictures.
(function () {
  const texts = new Map(), parent = new Map();
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  wrap('setText', (id, s) => texts.set(id, String(s)));
  wrap('appendChild', (p, c) => parent.set(c, p));
  wrap('insertBefore', (p, c) => parent.set(c, p));
  const gone = (id) => { texts.delete(id); parent.delete(id); };
  wrap('destroy', gone);
  { const real = lord.createNode; lord.createNode = (...a) => { const id = real(...a); gone(id); return id; }; }
  const scene = { texts, parent, asked: [], hold: true };
  globalThis.__appScene = scene;
  for (const k of ['setTimeout', 'setInterval']) { const real = globalThis[k]; globalThis[k] = (f, ms, ...a) => real(f, ms >= 20000 ? ms / 100 : ms, ...a); }
  try {
    const load = lord.settings.load;           // a person's first start
    lord.settings.load = () => JSON.stringify({ ...JSON.parse(load() || '{}'), welcomeShown: false });
    lord.pkg.available = () => false;
    let id = 700000;
    const real = lord.admin.request;
    lord.admin.available = () => true;
    lord.admin.request = (action, ...a) => {
      if (action !== 'pkg-update') return real(action, ...a);
      const mine = ++id;
      scene.asked.push(Date.now());
      setTimeout(() => globalThis.__lordAdmin(mine, 'ERR', 'pkg.clockWrong now=2026-01-03%2010:12'), 300);
      return mine;
    };
    for (const k of ['volumes', 'mounts']) if (lord.fs && typeof lord.fs[k] === 'function') lord.fs[k] = () => [];
    const info = lord.system.info;
    lord.system.info = (...a) => ({ ...info(...a), user: 'demo', fullName: 'Alex Demo', hostname: 'demo-pc', host: 'demo-pc' });
    if (lord.users) lord.users.list = () => ({ users: [{ name: 'demo', full: 'Alex Demo', uid: 1000, admin: true, self: true, color: '', image: null }], autologin: '' });
  } catch (e) { /* an older lord-server */ }
})();
