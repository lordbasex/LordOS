// pre.js — goes before the theme bundle in tests/app_scene_headless.sh menubar_autohide_headless_scene (a test tool,
// never shipped): keeps which text each node shows, where each node hangs and a few of its styles, so driver.js can
// find the bar's items and the clipboard icon, and tell a node that is not laid out (display: none: the hidden bar stays
// mounted, and lord.getLayout may still answer its last box).
(function () {
  const texts = new Map(), parent = new Map(), styles = new Map();
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  wrap('setText', (id, s) => texts.set(id, String(s)));
  wrap('appendChild', (p, c) => parent.set(c, p));
  wrap('insertBefore', (p, c) => parent.set(c, p));
  wrap('setStyle', (id, k, v) => { if (k === 'borderRadius' || k === 'width' || k === 'height' || k === 'backgroundColor' || k === 'display') { const s = styles.get(id) || {}; s[k] = v; styles.set(id, s); } });
  wrap('destroy', (id) => { texts.delete(id); parent.delete(id); styles.delete(id); });
  globalThis.__appScene = { texts, parent, styles };
})();
