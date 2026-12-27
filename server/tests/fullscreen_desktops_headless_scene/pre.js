// pre.js — goes before the theme bundle in tests/app_scene_headless.sh fullscreen_desktops_headless_scene (a test tool,
// never shipped): keeps which text each node shows, where it hangs and whether it is laid out, so driver.js can tell
// whether a bar is in view; and lets driver.js say what lord.hands.status() answers (a made-up agent), so Hands' banner
// can be looked at over a full-screen desktop without any agent connected.
(function () {
  const texts = new Map(), parent = new Map(), styles = new Map();
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  wrap('setText', (id, s) => texts.set(id, String(s)));
  wrap('appendChild', (p, c) => parent.set(c, p));
  wrap('insertBefore', (p, c) => parent.set(c, p));
  wrap('setStyle', (id, k, v) => { if (k === 'display' || k === 'width' || k === 'height') { const s = styles.get(id) || {}; s[k] = v; styles.set(id, s); } });
  wrap('destroy', (id) => { texts.delete(id); parent.delete(id); styles.delete(id); });
  const scene = { texts, parent, styles, fake: null };
  globalThis.__appScene = scene;
  const h = lord.hands, real = { status: h.status };
  h.status = () => scene.fake || real.status();
  h.serve = () => {};
  h.stop = () => { if (scene.fake) scene.fake = { ...scene.fake, hold: true, clients: [] }; };
})();
