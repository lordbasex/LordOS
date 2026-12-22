// pre.js — goes before the theme bundle in tests/app_scene_headless.sh dock_click_scene (a test tool, never shipped):
// keeps where each node hangs and a few of its styles, so driver.js can find a running app's Dock item by its dot.
(function () {
  const parent = new Map(), styles = new Map();
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  wrap('appendChild', (p, c) => parent.set(c, p));
  wrap('insertBefore', (p, c) => parent.set(c, p));
  wrap('setStyle', (id, k, v) => { if (k === 'borderRadius' || k === 'width' || k === 'height' || k === 'display') { const s = styles.get(id) || {}; s[k] = v; styles.set(id, s); } });
  wrap('removeChild', (p, c) => parent.delete(c));
  wrap('destroy', (id) => { parent.delete(id); styles.delete(id); });
  globalThis.__appScene = { parent, styles };
})();
