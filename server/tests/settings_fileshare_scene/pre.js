// pre.js — goes before the theme bundle in tests/app_scene_headless.sh settings_fileshare_scene (a test tool, never
// shipped): keeps which text each node shows, and a made-up root side of folder sharing (lord.fileshare and the
// fileshare-* requests), so nothing is installed, shared or asked of a real administrator.
(function () {
  const texts = new Map(), parent = new Map(), kids = new Map();
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  const hang = (p, c) => { const old = parent.get(c); if (old != null && kids.has(old)) kids.get(old).delete(c); parent.set(c, p); if (!kids.has(p)) kids.set(p, new Set()); kids.get(p).add(c); };
  wrap('setText', (id, s) => texts.set(id, String(s)));
  wrap('appendChild', hang);
  wrap('insertBefore', hang);
  // a node goes with everything under it (lord.destroy takes the children), and ids are used again: a new node starts
  // with nothing of the one that had its id before, nor of what hung from that one
  const purge = (id, d) => { if (d < 400) for (const c of [...(kids.get(id) || [])]) purge(c, d + 1); texts.delete(id); parent.delete(id); kids.delete(id); };
  const drop = (id) => { const p = parent.get(id); if (p != null && kids.has(p)) kids.get(p).delete(id); purge(id, 0); };
  wrap('destroy', drop);
  { const real = lord.createNode; lord.createNode = (...a) => { const id = real(...a); drop(id); return id; }; }
  const scene = { texts, parent, kids, asked: [], net: null,
    root: { installed: false, on: false, active: false, broken: false, devices: 'recent', passwords: [], shares: [] }, clients: [] };
  const answer = (id, lines, last) => setTimeout(() => {
    for (const l of lines) globalThis.__lordAdmin(id, 'LOG', l);
    globalThis.__lordAdmin(id, last[0], last[1]);
  }, 60);
  let next = 90000;
  lord.fileshare = {
    status: () => ({ installed: scene.root.installed, on: scene.root.on, listening: scene.root.on, clients: scene.clients, ...(scene.net ? { net: scene.net } : {}) }),
    setPassword: () => 0,
  };
  const real = lord.admin.request;
  lord.admin.available = () => true;
  lord.admin.request = (action, arg = '') => {
    const r = scene.root, id = ++next;
    if (action.startsWith('fileshare-') || action.startsWith('pkg-')) scene.asked.push(`${action} ${String(arg).replace(/\n/g, '|')}`.trim());
    if (action === 'pkg-install') { r.installed = true; answer(id, [], ['OK', 'pkg.done']); return id; }
    if (action === 'fileshare-status') {
      const { shares, ...head } = r;
      answer(id, [`fileshare ${JSON.stringify(head)}`, ...shares.map((s) => `share ${JSON.stringify(s)}`)], ['OK', 'fileshare.saved']);
      return id;
    }
    if (action === 'fileshare-set') { r.on = /^on(\n[0-9a-f]{32})*$/.test(arg); r.active = r.on; answer(id, [], ['OK', r.on ? 'fileshare.on' : 'fileshare.off']); return id; }
    if (action.startsWith('fileshare-')) { answer(id, [], ['OK', 'fileshare.saved']); return id; }
    return real(action, arg);
  };
  const boot = setInterval(() => {
    if (!lord.users) return;
    clearInterval(boot);
    lord.users.list = () => ({ users: [{ name: 'demo', full: 'Alex Demo', uid: 1000, admin: true, self: true, color: '', image: null },
      { name: 'bob', full: 'Bob', uid: 1001, admin: false, self: false, color: '', image: null }], autologin: '' });
  }, 0);
  const sys = lord.system && lord.system.info;
  if (sys) lord.system.info = (...a) => ({ ...sys(...a), user: 'demo', hostname: 'demo-pc', admin: true });
  globalThis.__appScene = scene;
})();
