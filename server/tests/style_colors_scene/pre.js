// pre.js — goes before the theme bundle in tests/app_scene_headless.sh style_colors_scene (a test tool, never shipped):
// keeps which text each node shows, where each node hangs and its border and fill, so driver.js can find the active
// window's accent border, the widgets' cards and Settings' rows.
(function () {
  const texts = new Map(), parent = new Map(), styles = new Map();
  const KEEP = new Set(['borderWidth', 'borderColor', 'borderRadius', 'backgroundColor', 'width', 'height']);
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  wrap('setText', (id, t) => texts.set(id, String(t)));
  wrap('appendChild', (p, c) => parent.set(c, p));
  wrap('insertBefore', (p, c) => parent.set(c, p));
  wrap('setStyle', (id, k, v) => { if (KEEP.has(k)) { const s = styles.get(id) || {}; s[k] = v; styles.set(id, s); } });
  wrap('removeChild', (p, c) => parent.delete(c));      // a removed subtree no longer reaches the root
  wrap('destroy', (id) => { texts.delete(id); parent.delete(id); styles.delete(id); });
  globalThis.__appScene = { texts, parent, styles };
})();
