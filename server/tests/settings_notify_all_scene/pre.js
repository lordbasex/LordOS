// pre.js — goes before the theme bundle in tests/app_scene_headless.sh settings_notify_all_scene (a test tool, never
// shipped): keeps which text each node shows and where it hangs, so driver.js can find and click them; two made-up web
// apps, one with its own sound; the sounds asked for are kept instead of played; and a made-up account.
(function () {
  const texts = new Map(), parent = new Map();
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  wrap('setText', (id, s) => texts.set(id, String(s)));
  wrap('appendChild', (p, c) => parent.set(c, p));
  wrap('insertBefore', (p, c) => parent.set(c, p));
  const gone = (id) => { texts.delete(id); parent.delete(id); };
  wrap('destroy', gone);
  { const real = lord.createNode; lord.createNode = (...a) => { const id = real(...a); gone(id); return id; }; }
  const web = [{ id: 'chat', name: 'Chat Demo', origin: 'https://chat.example', url: 'https://chat.example/', notifySound: 'auto', profiles: [{ id: 'default', name: '' }] },
    { id: 'radio', name: 'Radio Demo', origin: 'https://radio.example', url: 'https://radio.example/', notifySound: 'app', profiles: [{ id: 'default', name: '' }] }];
  const scene = { texts, parent, web, played: [] };
  globalThis.__appScene = scene;
  try {
    if (!lord.webapps) lord.webapps = {};
    lord.webapps.list = () => web.map((e) => ({ ...e }));
    lord.webapps.setNotifySound = (id, v) => { web.find((e) => e.id === id).notifySound = v; return true; };
    // no disk of this computer in the pictures
    for (const k of ['volumes', 'mounts']) if (lord.fs && typeof lord.fs[k] === 'function') lord.fs[k] = () => [];
    if (lord.sound) lord.sound.play = (name) => { scene.played.push(name); return true; };
    const info = lord.system.info;
    lord.system.info = (...a) => ({ ...info(...a), user: 'demo', fullName: 'Alex Demo', hostname: 'demo-pc', host: 'demo-pc' });
    if (lord.users) lord.users.list = () => ({ users: [{ name: 'demo', full: 'Alex Demo', uid: 1000, admin: true, self: true, color: '', image: null }], autologin: '' });
  } catch (e) { /* an older lord-server */ }
})();
