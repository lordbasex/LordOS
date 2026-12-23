// pre.js — goes before the theme bundle in tests/app_scene_headless.sh settings_appearance_scene (a test tool, never
// shipped): keeps which text each node shows and where it hangs, so driver.js can find and click them, and answers
// lord.themes.catalog with the clean copy setup.sh wrote (lord-server's own path, the signature and the format checks in
// C, is build/themecat-test's), lord.themes.catalogShot with the screenshots it copied. Once driver.js sets
// __appScene.meridianInstalled, lord.themes.list also lists Meridian as installed from the catalog, with the theme.json
// fields of Meridian 1.1.2 that Settings reads (its "supports" above all: 0.8.9.6.3).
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
    const list = lord.themes.list;
    const meridian = { name: 'Meridian', description: 'A dock-free desktop: one floating island at the top.', community: true, author: 'TarsiusDev',
      organization: 'TarsiusDev', license: 'MIT', version: '1.1.2', minLordOS: '0.8.9.6.2', sketch: { menubar: true }, capabilities: ['battery', 'media'],
      supports: ['transparency', 'windowButtonSide', 'windowMenuTiling', 'browserTabs'] };
    lord.themes.list = () => {
      const real = list();
      if (!globalThis.__appScene.meridianInstalled || real.some((x) => x.id === 'meridian')) return real;
      return real.concat([{ id: 'meridian', current: false, meta: JSON.stringify(meridian), user: true, trusted: true, caps: ['battery', 'media'],
        failed: !!globalThis.__appScene.meridianFailed, failedWhy: '', source: 'catalog', installedVersion: '1.1.2', installedAuthor: 'TarsiusDev' }]);
    };
  }
})();
