// pre.js — goes before the theme bundle in tests/app_scene_headless.sh ws_desk_icons_scene (a test tool, never shipped):
// keeps which text each node shows, where it hangs and which nodes are display: none, so driver.js can find the icons
// and Lord Workspaces' empty-activity card and tell whether they are shown.
(function () {
  const texts = new Map(), parent = new Map(), hidden = new Set();
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  wrap('setText', (id, s) => texts.set(id, String(s)));
  wrap('appendChild', (p, c) => parent.set(c, p));
  wrap('insertBefore', (p, c) => parent.set(c, p));
  wrap('setStyle', (id, k, v) => { if (k === 'display') { if (v === 'none') hidden.add(id); else hidden.delete(id); } });
  wrap('destroy', (id) => { texts.delete(id); parent.delete(id); hidden.delete(id); });
  globalThis.__appScene = { texts, parent, hidden };
})();
