// pre.js — goes before the theme bundle in tests/app_scene_headless.sh launcher_terminal_scene (a test tool, never shipped):
// keeps which text each node shows and where each node hangs, so driver.js can tell which app names the launcher shows.
(function () {
  const texts = new Map(), parent = new Map(), styles = new Map();
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  wrap('setText', (id, s) => texts.set(id, String(s)));
  wrap('appendChild', (p, c) => parent.set(c, p));
  wrap('insertBefore', (p, c) => parent.set(c, p));
  wrap('setStyle', (id, k, v) => { if (k === 'borderRadius' || k === 'width' || k === 'height' || k === 'backgroundColor') { const s = styles.get(id) || {}; s[k] = v; styles.set(id, s); } });
  wrap('destroy', (id) => { texts.delete(id); parent.delete(id); styles.delete(id); });
  globalThis.__appScene = { texts, parent, styles };
})();
