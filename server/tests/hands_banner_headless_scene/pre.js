// pre.js — goes before the theme bundle in tests/app_scene_headless.sh hands_banner_headless_scene (a test tool, never
// shipped): keeps which text each node shows and where it hangs, and lets driver.js say what lord.hands.status()
// answers (a made-up agent, a made-up pause), so the banner's states can be looked at without any agent connected.
(function () {
  const texts = new Map(), parent = new Map();
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  wrap('setText', (id, s) => texts.set(id, String(s)));
  wrap('appendChild', (p, c) => parent.set(c, p));
  wrap('insertBefore', (p, c) => parent.set(c, p));
  wrap('destroy', (id) => { texts.delete(id); parent.delete(id); });
  const scene = { texts, parent, fake: null, unholds: 0, asks: 0 };
  globalThis.__appScene = scene;
  const h = lord.hands, real = { status: h.status };
  // nothing of the scene reaches the real Hands: the session's own stays off
  h.status = () => scene.fake || real.status();
  h.serve = () => {};
  h.stop = () => { if (scene.fake) scene.fake = { ...scene.fake, hold: true, clients: [] }; };
  h.unhold = () => { scene.unholds++; if (scene.fake) scene.fake = { ...scene.fake, hold: false }; return true; };
  h.almaAsk = () => { scene.asks++; return { ok: true, id: 1 }; };
  if (lord.sentinela) { lord.sentinela.available = () => true; lord.sentinela.models = () => [{ id: 'scene-model' }]; lord.sentinela.take = () => ({ ok: true, content: '{"tool":"done","answer":"Notes is open."}' }); }
})();
