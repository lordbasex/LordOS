// pre.js — goes before the theme bundle in tests/app_scene_headless.sh dock_other_display_scene (a test tool, never
// shipped): the headless frame is two monitors side by side, the main one on the right; and which text and which style
// each node has and where it hangs, so driver.js finds the Dock's nodes.
(function () {
  const W = lord.screen.width, H = lord.screen.height, w = Math.floor(W / 2);
  const d = (id, x, main) => ({ id, name: `LordOS ${id}`, connector: `LORD-${id}`, x, y: 0, w, h: H, pw: w, ph: H, scale: 100, main });
  lord.screen.displays = [d(1, 0, false), d(2, w, true)];
  const texts = new Map(), parent = new Map(), styles = new Map();
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  wrap('setText', (id, s) => texts.set(id, String(s)));
  wrap('appendChild', (p, c) => parent.set(c, p));
  wrap('insertBefore', (p, c) => parent.set(c, p));
  wrap('setStyle', (id, k, v) => { if (k === 'display' || k === 'zIndex') { const s = styles.get(id) || {}; s[k] = v; styles.set(id, s); } });
  wrap('removeChild', (p, c) => parent.delete(c));
  wrap('destroy', (id) => { texts.delete(id); parent.delete(id); styles.delete(id); });
  globalThis.__appScene = { texts, parent, styles };
})();
