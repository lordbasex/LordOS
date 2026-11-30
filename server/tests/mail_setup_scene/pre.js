// pre.js — goes before the theme bundle in tests/app_scene_headless.sh mail_setup_scene (a test tool, never shipped): keeps
// which text each node shows and where it hangs, so driver.js can find and click them. Mail runs in the theme's process
// here (lord.apps.launchPackage says no, as when the isolated host is missing), so the driver can type into its sheet,
// and lord.apps.launchUri only records the address (no browser starts).
(function () {
  const texts = new Map(), parent = new Map(), opened = [];
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  wrap('setText', (id, s) => texts.set(id, String(s)));
  wrap('appendChild', (p, c) => parent.set(c, p));
  wrap('insertBefore', (p, c) => parent.set(c, p));
  wrap('destroy', (id) => { texts.delete(id); parent.delete(id); });
  if (lord.apps) {
    lord.apps.launchPackage = () => false;
    lord.apps.launchUri = (app, url) => { opened.push(`${app} ${url}`); return true; };
  }
  globalThis.__appScene = { texts, parent, opened };
})();
