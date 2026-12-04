// pre.js — goes before the theme bundle in tests/app_scene_headless.sh settings_hands_scene (a test tool, never shipped):
// keeps which text each node shows and where it hangs, lets driver.js say what lord.hands.status() answers (a made-up
// agent, a made-up pause) and records what the page asks of lord.hands, so every control of Settings → AI → Hands can be
// pressed without touching the real Hands (the session's own stays off, nothing is confirmed, stopped or cleared). The
// account shown is the demo identity ("Alex Demo"), never the person's own name or picture.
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
  const scene = { texts, parent, kids, fake: null, calls: [], models: [],
    audit: { ready: true, schema: 1, session: 'scene', lastSeq: 0, bytes: { actions: 4096, reads: 2048, control: 1024 }, dropped: 0, inputs: false, days: 90, mb: 64,
      limits: { daysMin: 1, daysMax: 3650, mbMin: 1, mbMax: 4096 } } };
  globalThis.__appScene = scene;
  const h = lord.hands, real = { status: h.status };
  const note = (name, args) => scene.calls.push([name, ...args]);
  // nothing of the scene reaches the real Hands
  h.status = () => scene.fake || real.status();
  h.serve = (...a) => { note('serve', a); };
  h.stop = (...a) => { note('stop', a); if (scene.fake) scene.fake = { ...scene.fake, hold: true, clients: [] }; };
  h.unhold = (...a) => { note('unhold', a); if (scene.fake) scene.fake = { ...scene.fake, hold: false }; return true; };
  h.confirm = (...a) => { note('confirm', a); return 0; };
  h.confirmCancel = (...a) => { note('confirmCancel', a); };
  h.auditInfo = () => scene.audit;
  h.auditSet = (inputs, days, mb) => { note('auditSet', [inputs, days, mb]); scene.audit = { ...scene.audit, inputs, days, mb }; return true; };
  h.auditClear = (...a) => { note('auditClear', a); return 0; };
  h.auditRead = () => ({ text: '', seg: 0, off: 0, done: true });
  h.almaAsk = (...a) => { note('almaAsk', a); return { ok: true, id: 1 }; };
  if (lord.sentinela) { lord.sentinela.available = () => true; lord.sentinela.models = () => scene.models; }
  // the demo identity: Settings' sidebar and the desktop's account button show the session's account
  try {
    const info = lord.system.info;
    lord.system.info = (...a) => ({ ...info(...a), user: 'demo', fullName: 'Alex Demo', hostname: 'demo-pc', host: 'demo-pc' });
    if (lord.users) lord.users.list = () => ({ users: [{ name: 'demo', full: 'Alex Demo', uid: 1000, admin: true, self: true, color: '', image: null }], autologin: '' });
  } catch (e) { /* an older lord-server */ }
})();
