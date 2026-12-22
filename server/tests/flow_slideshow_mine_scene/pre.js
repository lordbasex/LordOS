// pre.js — goes before the theme bundle in tests/app_scene_headless.sh flow_slideshow_mine_scene (a test tool, never
// shipped): keeps every image source set and which text each node shows, and where each node hangs.
(function () {
  const texts = new Map(), parent = new Map(), srcs = new Map();
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  wrap('setText', (id, s) => texts.set(id, String(s)));
  wrap('appendChild', (p, c) => parent.set(c, p));
  wrap('insertBefore', (p, c) => parent.set(c, p));
  wrap('setProp', (id, k, v) => { if (k === 'src') srcs.set(id, v == null ? null : String(v)); });
  wrap('destroy', (id) => { texts.delete(id); parent.delete(id); srcs.delete(id); });
  globalThis.__appScene = { texts, parent, srcs };
})();
