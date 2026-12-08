// pre.js — goes before the theme bundle in tests/app_scene_headless.sh android_ux_scene (a test tool, never shipped):
// keeps which text each node shows and where each node hangs, so driver.js can find what is on screen.
(function () {
  const texts = new Map(), parent = new Map();
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  wrap('setText', (id, s) => texts.set(id, String(s)));
  wrap('appendChild', (p, c) => parent.set(c, p));
  wrap('insertBefore', (p, c) => parent.set(c, p));
  wrap('destroy', (id) => { texts.delete(id); parent.delete(id); });
  globalThis.__appScene = { texts, parent };
  // a made-up Android that is already running with its launcher up (sdk/androidsys.js): launchApp then runs the app's entry at once instead
  // of asking the admin helper to start Android, which a headless session can't do
  // (ws237) driver.js sets __androidReady false to hold the launcher down for a while: no app's entry may run meanwhile
  globalThis.__androidReady = true;
  lord.android = { ...(lord.android || {}), state: () => ({ installed: true, images: true, running: true, frozen: false, ready: globalThis.__androidReady === true, memoryMiB: 0, tasks: 0 }) };
  // every Android entry run (lord.apps.launch), counted
  const launches = globalThis.__androidLaunches = [];
  const realLaunch = lord.apps.launch;
  lord.apps.launch = (id) => { if (String(id).startsWith('waydroid.')) launches.push(String(id)); return realLaunch(id); };
})();
