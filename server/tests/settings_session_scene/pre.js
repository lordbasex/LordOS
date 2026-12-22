// pre.js — goes before the theme bundle in tests/app_scene_headless.sh settings_session_scene (a test tool, never shipped):
// keeps which text each node shows and where it hangs, so driver.js can find and click them; and gives lord.stats() a
// startup as a session on a monitor has it (headless, lord-server never shows a session, so it is null there).
(function () {
  const texts = new Map(), parent = new Map();
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  wrap('setText', (id, s) => texts.set(id, String(s)));
  wrap('appendChild', (p, c) => parent.set(c, p));
  wrap('insertBefore', (p, c) => parent.set(c, p));
  wrap('destroy', (id) => { texts.delete(id); parent.delete(id); });
  const stats = lord.stats;
  lord.stats = (...a) => { const o = stats(...a); o.startup = { themeLoadMs: 1459.7, themeCompileMs: 1180.2, shownMs: 1932.4 }; return o; };
  globalThis.__appScene = { texts, parent };
})();
