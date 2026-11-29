// pre.js — goes before the theme bundle in tests/app_scene_headless.sh settings_flatpak_folders_scene (a test tool, never
// shipped): keeps which text each node shows and where it hangs, so driver.js can find and click them; and records the
// Flatpak launches instead of running anything (the scene's apps are fake installations).
(function () {
  const texts = new Map(), parent = new Map(), launched = [];
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  wrap('setText', (id, s) => texts.set(id, String(s)));
  wrap('appendChild', (p, c) => parent.set(c, p));
  wrap('insertBefore', (p, c) => parent.set(c, p));
  wrap('destroy', (id) => { texts.delete(id); parent.delete(id); });
  lord.apps.launchFlatpakWith = (id, path) => { launched.push({ id, path }); return true; };
  lord.apps.launchFlatpak = (id) => { launched.push({ id }); return true; };
  globalThis.__appScene = { texts, parent, launched };
})();
