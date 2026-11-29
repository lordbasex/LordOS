// pre.js — goes before the theme bundle in tests/app_scene_headless.sh settings_appearance_scene (a test tool, never
// shipped): keeps which text each node shows and where it hangs, so driver.js can find and click them, and answers
// lord.themes.catalog with the clean copy setup.sh wrote (lord-server's own path, the signature and the format checks in
// C, is build/themecat-test's), lord.themes.catalogShot with the screenshots it copied.
(function () {
  const texts = new Map(), parent = new Map();
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  wrap('setText', (id, s) => texts.set(id, String(s)));
  wrap('appendChild', (p, c) => parent.set(c, p));
  wrap('insertBefore', (p, c) => parent.set(c, p));
  wrap('destroy', (id) => { texts.delete(id); parent.delete(id); });
  globalThis.__appScene = { texts, parent, refreshes: 0, installs: [] };
  const home = lord.fs.home();
  let clean = null;
  try { clean = JSON.parse(lord.fs.read(`${home}/catalog.json`, 'text')); } catch (e) { clean = null; }
  if (lord.themes) {
    lord.themes.catalog = () => ({ catalog: clean, busy: false, error: null, checked: 1795900000, sequence: clean ? clean.sequence : 0 });
    lord.themes.catalogRefresh = () => { globalThis.__appScene.refreshes++; return false; };
    lord.themes.catalogShot = (id, half) => {
      const p = `${home}/shots/${id}-${half}.png`;
      try { return lord.fs.stat(p) ? p : null; } catch (e) { return null; }
    };
    lord.themes.installFromCatalog = (id) => { globalThis.__appScene.installs.push(id); return 0; };
  }
})();
