// pre.js — goes before the theme bundle in tests/app_scene_headless.sh logs_hands_scene (a test tool, never shipped): keeps
// which text each node shows and where it hangs, so driver.js can find and click them.
(function () {
  const texts = new Map(), parent = new Map(), opacity = new Map(), never = new Set();
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  wrap('setText', (id, s) => texts.set(id, String(s)));
  wrap('appendChild', (p, c) => parent.set(c, p));
  wrap('insertBefore', (p, c) => parent.set(c, p));
  wrap('setStyle', (id, k, v) => { if (k === 'opacity') opacity.set(id, v); });
  wrap('setProp', (id, k, v) => { if (k === 'handsDeny') { if (v === 'never' || v === 2) never.add(id); else never.delete(id); } });
  wrap('destroy', (id) => { texts.delete(id); parent.delete(id); });
  globalThis.__appScene = { texts, parent, opacity, never };
})();
