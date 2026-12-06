// pre.js — goes before the theme bundle in tests/app_scene_headless.sh settings_language_scene (a test tool, never
// shipped): keeps which text each node shows and where it hangs, so driver.js can find and click them, and keeps the
// web address the page asks to open instead of starting a browser (lord.apps.launchUri is only recorded). The account
// shown is the demo identity ("Alex Demo"), never the person's own name or picture.
(function () {
  const texts = new Map(), parent = new Map(), kids = new Map();
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  const hang = (p, c) => { const old = parent.get(c); if (old != null && kids.has(old)) kids.get(old).delete(c); parent.set(c, p); if (!kids.has(p)) kids.set(p, new Set()); kids.get(p).add(c); };
  wrap('setText', (id, s) => texts.set(id, String(s)));
  wrap('appendChild', hang);
  wrap('insertBefore', hang);
  // a node goes with everything under it (lord.destroy takes the children), and ids are used again: a new node starts
  // with nothing of the one that had its id before
  const purge = (id, d) => { if (d < 400) for (const c of [...(kids.get(id) || [])]) purge(c, d + 1); texts.delete(id); parent.delete(id); kids.delete(id); };
  const drop = (id) => { const p = parent.get(id); if (p != null && kids.has(p)) kids.get(p).delete(id); purge(id, 0); };
  wrap('destroy', drop);
  { const real = lord.createNode; lord.createNode = (...a) => { const id = real(...a); drop(id); return id; }; }
  const scene = { texts, parent, kids, uris: [] };
  globalThis.__appScene = scene;
  // no browser is started: the address is kept, and the page is told it opened
  lord.apps.launchUri = (id, uri) => { scene.uris.push([String(id), String(uri)]); return true; };
  // the demo identity: Settings' sidebar and the desktop's account button show the session's account, never the person's
  try {
    const info = lord.system.info;
    lord.system.info = (...a) => ({ ...info(...a), user: 'demo', fullName: 'Alex Demo', hostname: 'demo-pc', host: 'demo-pc' });
    if (lord.users) lord.users.list = () => ({ users: [{ name: 'demo', full: 'Alex Demo', uid: 1000, admin: true, self: true, color: '', image: null }], autologin: '' });
  } catch (e) { /* an older lord-server */ }
})();
